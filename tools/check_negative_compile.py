"""Execute negative-compile test snippets and verify expected compiler failures.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §4.7.
Each test file in tests/static/negative/ must contain metadata comments:
  // EXPECT_FAIL: <regex matching EVERY extracted compiler error diagnostic>
Optional directives:
  // EXPECT_IDENT: <comma-separated exact identifier(s) required on every error line>
  // FORBID_DIAG: <regex of forbidden diagnostics>
  // POSITIVE_CONTROL: <relative path to valid counterpart compiled as sanity control>
  //                   (repeatable)
  // FAMILY: f1|f4|h7 (selects MDRV_FAMILY_* + per-family generated caps dir)
  // STD: c11|c++17
  // FLAGS: <space-separated extra compiler flags>
  // REQUIRE_HEADER: <relative path under include/, skipped ONLY in --pre-skeleton mode
  //                  when <root>/include/mdrv does not exist yet>
"""

from __future__ import annotations

import argparse
import json
import re
import shlex
import shutil
from dataclasses import asdict, dataclass
from pathlib import Path

from _mdrv_common import (
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    resolve_repo_root,
    run_cmd,
    to_posix_rel,
)

_EXPECT_RE = re.compile(r"^\s*//\s*EXPECT_FAIL:\s*(.+)$")
_IDENT_RE = re.compile(
    r"^\s*//\s*EXPECT_IDENT:\s*([A-Za-z_][A-Za-z0-9_]*(?:\s*,\s*[A-Za-z_][A-Za-z0-9_]*)*)\s*$"
)
_FORBID_RE = re.compile(r"^\s*//\s*FORBID_DIAG:\s*(.+)$")
_POS_CTRL_RE = re.compile(r"^\s*//\s*POSITIVE_CONTROL:\s*(.+)$")
_FAMILY_RE = re.compile(r"^\s*//\s*FAMILY:\s*(f1|f4|h7)\s*$")
_STD_RE = re.compile(r"^\s*//\s*STD:\s*(c11|c\+\+17)\s*$")
_FLAGS_RE = re.compile(r"^\s*//\s*FLAGS:\s*(.+)$")
_REQ_HDR_RE = re.compile(r"^\s*//\s*REQUIRE_HEADER:\s*(.+)$")

# Extracts ONLY actual compiler error payloads (`fatal error:` or `error:`),
# excluding `warning:`, `note:`, file paths, line/col numbers, and echoed source lines.
_DIAG_ERROR_RE = re.compile(
    r"^(?:[A-Za-z]:)?[^:\r\n]+:\d+:(?:\d+:)?\s*(?:fatal\s+error|error):\s*(?P<msg>.+)$"
)

_DISALLOWED_GENERIC_ALTS = frozenset({"error", "warning", "failed", "fail", ".*", ".+"})


@dataclass(frozen=True)
class CaseDirectives:
    """Parsed metadata directives for a negative or positive control source file."""

    expect_fail: str | None
    expect_ident: str | None
    forbid_diag: str | None
    positive_controls: list[str]
    family: str | None
    std: str
    extra_flags: list[str]
    req_headers: list[str]


@dataclass(frozen=True)
class NegativeCaseResult:
    """Result for one negative-compile case."""

    file: str
    status: str  # "pass" | "fail" | "skipped" | "error"
    detail: str


def _resolve_compiler(std: str, cc: str | None, cxx: str | None) -> str | None:
    if std == "c++17":
        candidates = (cxx,) if cxx else ("g++", "clang++", "c++")
    else:
        candidates = (cc,) if cc else ("gcc", "clang", "cc")
    for cand in candidates:
        if cand and (shutil.which(cand) or Path(cand).is_file()):
            return cand
    return None


def _parse_directives(path: Path) -> CaseDirectives:
    expect_fail: str | None = None
    expect_ident: str | None = None
    forbid_diag: str | None = None
    positive_controls: list[str] = []
    family: str | None = None
    std = "c++17" if path.suffix.lower() in {".cpp", ".cc", ".cxx"} else "c11"
    extra_flags: list[str] = []
    req_headers: list[str] = []

    for line in path.read_text(encoding="utf-8", errors="replace").splitlines()[:45]:
        if m := _EXPECT_RE.match(line):
            expect_fail = m.group(1).strip()
        elif m := _IDENT_RE.match(line):
            expect_ident = m.group(1).strip()
        elif m := _FORBID_RE.match(line):
            forbid_diag = m.group(1).strip()
        elif m := _POS_CTRL_RE.match(line):
            positive_controls.append(m.group(1).strip())
        elif m := _FAMILY_RE.match(line):
            family = m.group(1).strip()
        elif m := _STD_RE.match(line):
            std = m.group(1).strip()
        elif m := _FLAGS_RE.match(line):
            extra_flags.extend(shlex.split(m.group(1).strip()))
        elif m := _REQ_HDR_RE.match(line):
            req_headers.append(m.group(1).strip())

    return CaseDirectives(
        expect_fail=expect_fail,
        expect_ident=expect_ident,
        forbid_diag=forbid_diag,
        positive_controls=positive_controls,
        family=family,
        std=std,
        extra_flags=extra_flags,
        req_headers=req_headers,
    )


def _validate_expect_pattern(expect: str) -> str | None:
    """Reject overly generic patterns like bare `error` or `.*`."""
    alts: list[str] = []
    buf: list[str] = []
    depth = 0
    escaped = False
    for ch in expect:
        if escaped:
            buf.append(ch)
            escaped = False
            continue
        if ch == "\\":
            buf.append(ch)
            escaped = True
            continue
        if ch == "(":
            depth += 1
        elif ch == ")" and depth > 0:
            depth -= 1
        if ch == "|" and depth == 0:
            alts.append("".join(buf).strip().lower())
            buf.clear()
        else:
            buf.append(ch)
    alts.append("".join(buf).strip().lower())

    for alt in alts:
        if not alt or alt in _DISALLOWED_GENERIC_ALTS:
            return f"Overly generic EXPECT_FAIL alternative {alt!r} is forbidden"
    return None


def extract_error_diagnostics(compiler_output: str) -> list[str]:
    """Extract only actual compiler error message bodies (not warnings, paths, or source)."""
    messages: list[str] = []
    for raw in compiler_output.splitlines():
        m = _DIAG_ERROR_RE.match(raw.strip())
        if m:
            msg = (
                m.group("msg")
                .strip()
                .replace("\u2018", "'")
                .replace("\u2019", "'")
                .replace("\u201c", '"')
                .replace("\u201d", '"')
            )
            messages.append(msg)
    return messages


def _build_include_dirs(
    family: str | None,
    family_includes: dict[str, Path],
    base_inc_dirs: list[Path],
) -> list[Path]:
    dirs: list[Path] = []
    if family and family in family_includes:
        dirs.append(family_includes[family])
    dirs.extend(base_inc_dirs)
    return dirs


def _compile_case(
    compiler: str,
    std: str,
    inc_dirs: list[Path],
    family: str | None,
    extra_flags: list[str],
    source_path: Path,
) -> tuple[int, str]:
    cmd = [
        compiler,
        f"-std={std}",
        "-fsyntax-only",
        "-Wall",
        "-Wextra",
        "-Wpedantic",
        "-Werror",
    ]
    if std == "c11":
        cmd.extend(["-Wstrict-prototypes", "-Wmissing-prototypes"])
    for inc in inc_dirs:
        if inc.exists():
            cmd.extend(["-I", str(inc)])
    if family:
        cmd.append(f"-DMDRV_FAMILY_{family.upper()}=1")
    cmd.extend(extra_flags)
    cmd.append(str(source_path))
    proc = run_cmd(cmd, timeout_s=30)
    combined = (proc.stdout + "\n" + proc.stderr).strip()
    return proc.returncode, combined


def _missing_required_headers(req_headers: list[str], inc_dirs: list[Path]) -> list[str]:
    return [h for h in req_headers if not any((d / h).is_file() for d in inc_dirs)]


def _validate_include_paths(
    include_dirs: list[Path],
    family_includes: dict[str, Path],
    root: Path,
) -> str | None:
    for inc in include_dirs:
        if not inc.is_dir():
            return f"Configured -I include directory does not exist: {inc}"
    for fam, inc in sorted(family_includes.items()):
        if not inc.is_dir():
            return f"Configured --family-include directory for '{fam}' does not exist: {inc}"
        if not (inc / "mdrv" / "caps.h").is_file():
            return f"Configured --family-include '{fam}' missing mdrv/caps.h: {inc}"
    if family_includes:
        generic_candidates = [*include_dirs, root / "include"]
        for gen in generic_candidates:
            gen_caps = gen / "mdrv" / "caps.h"
            if gen_caps.is_file():
                fam_resolved = {p.resolve() for p in family_includes.values()}
                if gen.resolve() not in fam_resolved:
                    return (
                        f"Shadowed generic mdrv/caps.h detected at {gen_caps} "
                        "while per-family --family-include paths are active"
                    )
    return None


def _run_positive_controls(
    case_path: Path,
    case_rel: str,
    d: CaseDirectives,
    fam_incs: dict[str, Path],
    base_inc_dirs: list[Path],
    cc: str | None,
    cxx: str | None,
) -> NegativeCaseResult | None:
    for pos_rel in d.positive_controls:
        pos_path = (case_path.parent / pos_rel).resolve()
        if not pos_path.is_file():
            return NegativeCaseResult(
                case_rel, "error", f"Missing POSITIVE_CONTROL file: {pos_rel}"
            )
        pos_d = _parse_directives(pos_path)
        pos_fam = pos_d.family or d.family
        pos_inc_dirs = _build_include_dirs(pos_fam, fam_incs, base_inc_dirs)
        pos_compiler = _resolve_compiler(pos_d.std, cc, cxx)
        if pos_compiler is None:
            return NegativeCaseResult(
                case_rel, "error", f"No compiler found for positive control std={pos_d.std}"
            )
        pos_rc, pos_out = _compile_case(
            pos_compiler,
            pos_d.std,
            pos_inc_dirs,
            pos_fam,
            pos_d.extra_flags,
            pos_path,
        )
        if pos_rc != 0:
            return NegativeCaseResult(
                case_rel,
                "fail",
                f"Positive control '{pos_rel}' failed to compile:\n{pos_out}",
            )
    return None


def run_negative_compile_tests(
    root: Path,
    neg_dir: Path | None = None,
    include_dirs: list[Path] | None = None,
    family_includes: dict[str, Path] | None = None,
    cc: str | None = None,
    cxx: str | None = None,
    pre_skeleton: bool = False,
) -> tuple[int, list[NegativeCaseResult]]:
    """Run all negative compile cases under `neg_dir`."""
    target_dir = neg_dir if neg_dir is not None else root / "tests" / "static" / "negative"
    if not target_dir.is_dir():
        return EXIT_ERROR, [
            NegativeCaseResult(
                to_posix_rel(target_dir, root),
                "error",
                f"Negative compile test directory not found: {target_dir}",
            )
        ]

    explicit_incs = list(include_dirs or [])
    fam_incs = dict(family_includes or {})
    path_err = _validate_include_paths(explicit_incs, fam_incs, root)
    if path_err is not None:
        return EXIT_ERROR, [NegativeCaseResult("config", "error", path_err)]

    all_sources = sorted(
        [*target_dir.rglob("*.c"), *target_dir.rglob("*.cpp")],
        key=lambda p: p.as_posix(),
    )
    cases = [
        p for p in all_sources if "positive" not in p.relative_to(target_dir).parts
    ]
    if not cases:
        return EXIT_ERROR, [
            NegativeCaseResult(
                to_posix_rel(target_dir, root),
                "error",
                f"No .c/.cpp negative compile test files found under {target_dir}",
            )
        ]

    base_inc_dirs = [*explicit_incs, root / "include", root / "tests"]
    mdrv_skeleton_exists = (root / "include" / "mdrv").is_dir()
    results: list[NegativeCaseResult] = []
    exit_code = EXIT_OK

    for case_path in cases:
        rel = to_posix_rel(case_path, root)
        d = _parse_directives(case_path)

        if not d.expect_fail:
            results.append(
                NegativeCaseResult(
                    rel, "error", "Missing required '// EXPECT_FAIL: <regex>' header"
                )
            )
            exit_code = EXIT_ERROR
            continue

        generic_err = _validate_expect_pattern(d.expect_fail)
        if generic_err is not None:
            results.append(NegativeCaseResult(rel, "error", generic_err))
            exit_code = EXIT_ERROR
            continue

        case_inc_dirs = _build_include_dirs(d.family, fam_incs, base_inc_dirs)
        missing_hdrs = _missing_required_headers(d.req_headers, case_inc_dirs)
        if missing_hdrs:
            if pre_skeleton and not mdrv_skeleton_exists:
                results.append(
                    NegativeCaseResult(
                        rel,
                        "skipped",
                        f"Pre-skeleton skip (include/mdrv absent): {', '.join(missing_hdrs)}",
                    )
                )
                continue
            results.append(
                NegativeCaseResult(
                    rel,
                    "fail",
                    f"Required headers missing: {', '.join(missing_hdrs)}",
                )
            )
            exit_code = EXIT_FAIL
            continue

        compiler = _resolve_compiler(d.std, cc, cxx)
        if compiler is None:
            results.append(
                NegativeCaseResult(rel, "error", f"No compiler found for std={d.std}")
            )
            exit_code = EXIT_ERROR
            continue

        pos_err = _run_positive_controls(
            case_path, rel, d, fam_incs, base_inc_dirs, cc, cxx
        )
        if pos_err is not None:
            results.append(pos_err)
            exit_code = EXIT_ERROR if pos_err.status == "error" else EXIT_FAIL
            continue

        rc, combined = _compile_case(
            compiler,
            d.std,
            case_inc_dirs,
            d.family,
            d.extra_flags,
            case_path,
        )
        if rc == 0:
            results.append(
                NegativeCaseResult(
                    rel,
                    "fail",
                    f"Compilation succeeded unexpectedly; expected /{d.expect_fail}/",
                )
            )
            exit_code = EXIT_FAIL
            continue

        diag_errors = extract_error_diagnostics(combined)
        if not diag_errors:
            results.append(
                NegativeCaseResult(
                    rel,
                    "fail",
                    f"Compilation failed with no actual error diagnostics:\n{combined}",
                )
            )
            exit_code = EXIT_FAIL
            continue

        try:
            expect_pat = re.compile(d.expect_fail, re.IGNORECASE)
            forbid_pat = re.compile(d.forbid_diag, re.IGNORECASE) if d.forbid_diag else None
        except re.error as exc:
            results.append(
                NegativeCaseResult(rel, "error", f"Invalid regex in directives: {exc}")
            )
            exit_code = EXIT_ERROR
            continue

        if forbid_pat is not None and any(forbid_pat.search(msg) for msg in diag_errors):
            results.append(
                NegativeCaseResult(
                    rel,
                    "fail",
                    f"Diagnostic matched FORBID_DIAG /{d.forbid_diag}/: {diag_errors}",
                )
            )
            exit_code = EXIT_FAIL
            continue

        ident_pats = (
            [
                re.compile(rf"(?<![A-Za-z0-9_]){re.escape(tok.strip())}(?![A-Za-z0-9_])")
                for tok in d.expect_ident.split(",")
                if tok.strip()
            ]
            if d.expect_ident
            else []
        )

        # EVERY extracted error diagnostic must match the expected pattern and identifier.
        # Unrelated errors (before or after the expected error) cause immediate failure.
        unmatched = [
            msg
            for msg in diag_errors
            if not (
                expect_pat.search(msg)
                and (not ident_pats or any(ip.search(msg) for ip in ident_pats))
            )
        ]
        if unmatched:
            results.append(
                NegativeCaseResult(
                    rel,
                    "fail",
                    f"Unrelated or unexpected error diagnostics rejected: {unmatched} "
                    f"(all errors: {diag_errors})",
                )
            )
            exit_code = EXIT_FAIL
            continue

        results.append(
            NegativeCaseResult(rel, "pass", f"All errors matched: {diag_errors}")
        )

    return exit_code, results


def _parse_family_includes(raw_items: list[str]) -> dict[str, Path]:
    mapping: dict[str, Path] = {}
    for item in raw_items:
        if "=" not in item:
            raise ValueError(f"Expected <family>=<path>, got {item!r}")
        fam, path_str = item.split("=", 1)
        fam_clean = fam.strip().lower()
        if fam_clean not in {"f1", "f4", "h7"}:
            raise ValueError(f"Unsupported family {fam!r}; expected f1|f4|h7")
        mapping[fam_clean] = Path(path_str)
    return mapping


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Run negative compile tests and verify compiler diagnostic reasons."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--dir", type=Path, default=None, help="Negative tests directory")
    parser.add_argument(
        "-I",
        "--include-dir",
        action="append",
        type=Path,
        default=[],
        help="Additional include directories",
    )
    parser.add_argument(
        "--family-include",
        action="append",
        default=[],
        help="Per-family generated caps include dir in '<f1|f4|h7>=<path>' form",
    )
    parser.add_argument("--cc", default=None, help="C compiler executable")
    parser.add_argument("--cxx", default=None, help="C++ compiler executable")
    parser.add_argument(
        "--pre-skeleton",
        action="store_true",
        help="Explicit P0 pre-skeleton mode: skip REQUIRE_HEADER only if include/mdrv absent",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    args = parser.parse_args(argv)

    try:
        fam_incs = _parse_family_includes(args.family_include)
    except ValueError as exc:
        print(json.dumps({"error": str(exc)}) if args.json else f"error: {exc}")
        return EXIT_ERROR

    root = resolve_repo_root(args.root)
    code, results = run_negative_compile_tests(
        root=root,
        neg_dir=args.dir,
        include_dirs=args.include_dir,
        family_includes=fam_incs,
        cc=args.cc,
        cxx=args.cxx,
        pre_skeleton=args.pre_skeleton,
    )
    if args.json:
        print(json.dumps({"exit_code": code, "results": [asdict(r) for r in results]}, indent=2))
    else:
        for res in results:
            print(f"[{res.status.upper()}] {res.file}: {res.detail}")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
