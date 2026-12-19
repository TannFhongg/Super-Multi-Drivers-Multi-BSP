"""Verify every public header in include/mdrv/*.h compiles standalone in C11 and C++17.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §4.7:
- Standalone compile for each header (included twice for guard idempotency),
  including generated headers such as per-family `mdrv/caps.h` in `-I` paths
- Both C11 and C++17 with `-fsyntax-only -Wall -Wextra -Wpedantic -Werror -pedantic-errors`
  plus strict type/prototype/conversion flags
- Combined `all_headers.c` and `all_headers.cpp` compile check for name collisions
- Fails on shadowed headers (e.g. generic `caps.h` shadowing per-family `caps.h`)
- Checks against CMSIS / private symbol leakage
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import tempfile
from dataclasses import asdict, dataclass
from pathlib import Path

from _mdrv_common import (
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    resolve_repo_root,
    run_cmd,
    scan_c_lines,
    to_posix_rel,
)

_FORBIDDEN_LEAK_RE = re.compile(
    r"\b(?:stm32[a-z0-9_]+|core_cm[0-9a-z_]+|__IO|__I|__O|USART_TypeDef|SPI_TypeDef|I2C_TypeDef|DMA_TypeDef|CAN_TypeDef|FDCAN_GlobalTypeDef)\b",
    re.IGNORECASE,
)


@dataclass(frozen=True)
class HeaderCheckResult:
    """Single compiler check outcome for a header or combined bundle."""

    target: str
    lang: str
    passed: bool
    detail: str


def _resolve_compiler(explicit: str | None, candidates: tuple[str, ...]) -> str | None:
    if explicit:
        return explicit if shutil.which(explicit) or Path(explicit).is_file() else None
    for cand in candidates:
        found = shutil.which(cand)
        if found:
            return found
    return None


def _compile_snippet(
    compiler: str,
    std_flag: str,
    source_path: Path,
    include_dirs: list[Path],
    defines: list[str],
) -> tuple[bool, str]:
    cmd = [
        compiler,
        std_flag,
        "-fsyntax-only",
        "-Wall",
        "-Wextra",
        "-Wpedantic",
        "-Werror",
        "-pedantic-errors",
        "-Wshadow",
        "-Wconversion",
        "-Wsign-conversion",
        "-Wcast-qual",
        "-Wundef",
        "-Wdouble-promotion",
        "-Wfloat-equal",
        "-Wswitch-enum",
    ]
    if std_flag == "-std=c11":
        cmd.extend(["-Wstrict-prototypes", "-Wmissing-prototypes"])
    for inc in include_dirs:
        cmd.extend(["-I", str(inc)])
    for d in defines:
        cmd.extend(["-D", d])
    cmd.append(str(source_path))
    proc = run_cmd(cmd, timeout_s=30)
    output = (proc.stdout + "\n" + proc.stderr).strip()
    return proc.returncode == 0, output


def check_headers(
    root: Path,
    include_root: Path | None = None,
    extra_includes: list[Path] | None = None,
    defines: list[str] | None = None,
    cc: str | None = None,
    cxx: str | None = None,
    allow_empty: bool = False,
) -> tuple[int, list[HeaderCheckResult]]:
    """Run C11 + C++17 standalone and combined checks on all public and generated headers."""
    if include_root is None:
        inc_base = root / "include"
        mdrv_inc_dir = inc_base / "mdrv"
    else:
        resolved_inc = include_root if include_root.is_absolute() else (root / include_root)
        if (resolved_inc / "mdrv").is_dir():
            inc_base = resolved_inc
            mdrv_inc_dir = resolved_inc / "mdrv"
        else:
            mdrv_inc_dir = resolved_inc
            inc_base = resolved_inc.parent

    if not mdrv_inc_dir.is_dir():
        if allow_empty:
            return EXIT_OK, [
                HeaderCheckResult(
                    to_posix_rel(mdrv_inc_dir, root),
                    "none",
                    True,
                    "include/mdrv missing (allowed in P0 pre-skeleton mode)",
                )
            ]
        return EXIT_ERROR, [
            HeaderCheckResult(
                to_posix_rel(mdrv_inc_dir, root),
                "none",
                False,
                f"Public header directory does not exist: {mdrv_inc_dir}",
            )
        ]

    resolved_extras: list[Path] = []
    for extra in extra_includes or []:
        extra_resolved = extra if extra.is_absolute() else (root / extra)
        if not extra_resolved.is_dir():
            return EXIT_ERROR, [
                HeaderCheckResult(
                    str(extra),
                    "none",
                    False,
                    f"Configured -I include directory does not exist: {extra_resolved}",
                )
            ]
        resolved_extras.append(extra_resolved)

    # Collect headers from include/mdrv AND any generated mdrv/*.h inside -I extra dirs
    # while checking for shadowed duplicates (e.g. generic caps.h shadowing family caps.h).
    header_locations: dict[str, list[Path]] = {}
    for hdr in sorted(mdrv_inc_dir.rglob("*.h"), key=lambda p: p.as_posix()):
        rel_from_inc = hdr.relative_to(inc_base).as_posix()
        header_locations.setdefault(rel_from_inc, []).append(hdr)

    for extra_base in resolved_extras:
        extra_mdrv = extra_base / "mdrv"
        if extra_mdrv.is_dir():
            for hdr in sorted(extra_mdrv.rglob("*.h"), key=lambda p: p.as_posix()):
                rel_from_inc = hdr.relative_to(extra_base).as_posix()
                header_locations.setdefault(rel_from_inc, []).append(hdr)

    shadowed = {
        rel: paths
        for rel, paths in header_locations.items()
        if len({p.resolve() for p in paths}) > 1
    }
    if shadowed:
        shadow_results = [
            HeaderCheckResult(
                rel,
                "shadow",
                False,
                "Shadowed header present in multiple include roots: "
                + ", ".join(str(p) for p in paths),
            )
            for rel, paths in sorted(shadowed.items())
        ]
        return EXIT_FAIL, shadow_results

    headers = [paths[0] for _rel, paths in sorted(header_locations.items())]
    if not headers:
        if allow_empty:
            return EXIT_OK, [
                HeaderCheckResult(
                    to_posix_rel(mdrv_inc_dir, root),
                    "none",
                    True,
                    "No headers found under include/mdrv (allowed in P0 pre-skeleton mode)",
                )
            ]
        return EXIT_ERROR, [
            HeaderCheckResult(
                to_posix_rel(mdrv_inc_dir, root),
                "none",
                False,
                f"No public .h headers found under {mdrv_inc_dir}",
            )
        ]

    cc_bin = _resolve_compiler(cc, ("gcc", "clang", "cc"))
    cxx_bin = _resolve_compiler(cxx, ("g++", "clang++", "c++"))
    if cc_bin is None or cxx_bin is None:
        return EXIT_ERROR, [
            HeaderCheckResult(
                "toolchain",
                "none",
                False,
                f"Missing host C/C++ compiler (cc={cc_bin}, cxx={cxx_bin})",
            )
        ]

    all_inc_dirs = [*resolved_extras, inc_base]
    defs = defines or []
    results: list[HeaderCheckResult] = []
    any_fail = False

    with tempfile.TemporaryDirectory(prefix="mdrv_hdr_") as tmpdir_str:
        tmpdir = Path(tmpdir_str)
        rel_headers: list[str] = []

        for rel_from_inc, hdr_list in sorted(header_locations.items()):
            hdr = hdr_list[0]
            rel_repo = to_posix_rel(hdr, root)
            rel_headers.append(rel_from_inc)
            safe_stem = rel_from_inc.replace("/", "_").replace(".", "_")

            text = hdr.read_text(encoding="utf-8", errors="replace")
            leak_lines: list[str] = []
            for scanned in scan_c_lines(text):
                m = _FORBIDDEN_LEAK_RE.search(scanned.code_only)
                if m:
                    leak_lines.append(f"line {scanned.line_no}: {m.group(0)}")
            if leak_lines:
                any_fail = True
                results.append(
                    HeaderCheckResult(
                        rel_repo,
                        "lint",
                        False,
                        "CMSIS/private symbol leak: " + "; ".join(leak_lines),
                    )
                )

            c_file = tmpdir / f"{safe_stem}_c11.c"
            c_file.write_text(
                f'#include "{rel_from_inc}"\n'
                f'#include "{rel_from_inc}"\n'
                "int mdrv_hdr_ok(void);\n"
                "int mdrv_hdr_ok(void) { return 0; }\n",
                encoding="utf-8",
            )
            ok_c, out_c = _compile_snippet(cc_bin, "-std=c11", c_file, all_inc_dirs, defs)
            if not ok_c:
                any_fail = True
            results.append(HeaderCheckResult(rel_repo, "c11", ok_c, out_c or "OK"))

            cpp_file = tmpdir / f"{safe_stem}_cpp17.cpp"
            cpp_file.write_text(
                f'#include "{rel_from_inc}"\n'
                f'#include "{rel_from_inc}"\n'
                "int mdrv_hdr_ok();\n"
                "int mdrv_hdr_ok() { return 0; }\n",
                encoding="utf-8",
            )
            ok_cpp, out_cpp = _compile_snippet(cxx_bin, "-std=c++17", cpp_file, all_inc_dirs, defs)
            if not ok_cpp:
                any_fail = True
            results.append(HeaderCheckResult(rel_repo, "c++17", ok_cpp, out_cpp or "OK"))

        includes_block = "\n".join(f'#include "{h}"' for h in rel_headers)
        all_c = tmpdir / "all_headers.c"
        all_c.write_text(
            f"{includes_block}\n"
            "int mdrv_all_hdr_c_ok(void);\n"
            "int mdrv_all_hdr_c_ok(void) { return 0; }\n",
            encoding="utf-8",
        )
        ok_all_c, out_all_c = _compile_snippet(cc_bin, "-std=c11", all_c, all_inc_dirs, defs)
        if not ok_all_c:
            any_fail = True
        results.append(HeaderCheckResult("all_headers.c", "c11", ok_all_c, out_all_c or "OK"))

        all_cpp = tmpdir / "all_headers.cpp"
        all_cpp.write_text(
            f"{includes_block}\n"
            "int mdrv_all_hdr_cpp_ok();\n"
            "int mdrv_all_hdr_cpp_ok() { return 0; }\n",
            encoding="utf-8",
        )
        ok_all_cpp, out_all_cpp = _compile_snippet(
            cxx_bin, "-std=c++17", all_cpp, all_inc_dirs, defs
        )
        if not ok_all_cpp:
            any_fail = True
        results.append(
            HeaderCheckResult("all_headers.cpp", "c++17", ok_all_cpp, out_all_cpp or "OK")
        )

    return (EXIT_FAIL if any_fail else EXIT_OK), results


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Verify public headers compile standalone in C11 and C++17 without CMSIS leaks."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--include-dir",
        type=Path,
        default=None,
        help="Override path to public mdrv headers (default: <root>/include/mdrv)",
    )
    parser.add_argument(
        "-I",
        "--extra-include",
        action="append",
        type=Path,
        default=[],
        help="Additional include directories (e.g., per-family generated caps.h directory)",
    )
    parser.add_argument(
        "-D",
        "--define",
        action="append",
        default=[],
        help="Preprocessor macro definitions",
    )
    parser.add_argument("--cc", default=None, help="C compiler executable")
    parser.add_argument("--cxx", default=None, help="C++ compiler executable")
    parser.add_argument(
        "--allow-empty",
        action="store_true",
        help="Allow missing/empty include/mdrv (only for P0 pre-skeleton checks)",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON output")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    code, results = check_headers(
        root=root,
        include_root=args.include_dir,
        extra_includes=args.extra_include,
        defines=args.define,
        cc=args.cc,
        cxx=args.cxx,
        allow_empty=args.allow_empty,
    )
    if args.json:
        print(json.dumps({"exit_code": code, "results": [asdict(r) for r in results]}, indent=2))
    else:
        for res in results:
            status = "PASS" if res.passed else "FAIL"
            print(f"[{status}] {res.target} ({res.lang})")
            if not res.passed and res.detail:
                print(res.detail)
    return code


if __name__ == "__main__":
    raise SystemExit(main())
