"""Execute negative-compile test snippets and verify expected compiler failures.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §4.7.
Each test file in tests/static/negative/ must contain metadata comments:
  // EXPECT_FAIL: <regex matching compiler diagnostic>
Optional directives:
  // STD: c11|c++17
  // FLAGS: <space-separated extra compiler flags>
  // REQUIRE_HEADER: <relative path under include/mdrv, skipped only if --allow-missing-headers>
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
_STD_RE = re.compile(r"^\s*//\s*STD:\s*(c11|c\+\+17)\s*$")
_FLAGS_RE = re.compile(r"^\s*//\s*FLAGS:\s*(.+)$")
_REQ_HDR_RE = re.compile(r"^\s*//\s*REQUIRE_HEADER:\s*(.+)$")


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


def _parse_directives(path: Path) -> tuple[str | None, str, list[str], list[str]]:
    expect: str | None = None
    std = "c++17" if path.suffix.lower() in {".cpp", ".cc", ".cxx"} else "c11"
    extra_flags: list[str] = []
    req_headers: list[str] = []

    for line in path.read_text(encoding="utf-8", errors="replace").splitlines()[:30]:
        if m := _EXPECT_RE.match(line):
            expect = m.group(1).strip()
        elif m := _STD_RE.match(line):
            std = m.group(1).strip()
        elif m := _FLAGS_RE.match(line):
            extra_flags.extend(shlex.split(m.group(1).strip()))
        elif m := _REQ_HDR_RE.match(line):
            req_headers.append(m.group(1).strip())

    return expect, std, extra_flags, req_headers


def run_negative_compile_tests(
    root: Path,
    neg_dir: Path | None = None,
    include_dirs: list[Path] | None = None,
    cc: str | None = None,
    cxx: str | None = None,
    allow_missing_headers: bool = False,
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

    cases = sorted(
        [*target_dir.rglob("*.c"), *target_dir.rglob("*.cpp")],
        key=lambda p: p.as_posix(),
    )
    if not cases:
        return EXIT_ERROR, [
            NegativeCaseResult(
                to_posix_rel(target_dir, root),
                "error",
                f"No .c/.cpp negative compile test files found under {target_dir}",
            )
        ]

    inc_dirs = [root / "include", root / "tests", *(include_dirs or [])]
    results: list[NegativeCaseResult] = []
    exit_code = EXIT_OK

    for case_path in cases:
        rel = to_posix_rel(case_path, root)
        expect, std, extra_flags, req_headers = _parse_directives(case_path)
        if not expect:
            results.append(
                NegativeCaseResult(
                    rel, "error", "Missing required '// EXPECT_FAIL: <regex>' header"
                )
            )
            exit_code = EXIT_ERROR
            continue

        missing_hdrs = [
            h for h in req_headers if not any((d / h).is_file() for d in inc_dirs)
        ]
        if missing_hdrs:
            if allow_missing_headers:
                results.append(
                    NegativeCaseResult(
                        rel,
                        "skipped",
                        f"Waiting for headers not yet present: {', '.join(missing_hdrs)}",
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

        compiler = _resolve_compiler(std, cc, cxx)
        if compiler is None:
            results.append(
                NegativeCaseResult(rel, "error", f"No compiler found for std={std}")
            )
            exit_code = EXIT_ERROR
            continue

        cmd = [
            compiler,
            f"-std={std}",
            "-fsyntax-only",
            "-Wall",
            "-Wextra",
            "-Wpedantic",
            "-Werror",
        ]
        for inc in inc_dirs:
            if inc.exists():
                cmd.extend(["-I", str(inc)])
        cmd.extend(extra_flags)
        cmd.append(str(case_path))

        proc = run_cmd(cmd, timeout_s=30)
        combined = (proc.stdout + "\n" + proc.stderr).strip()

        if proc.returncode == 0:
            results.append(
                NegativeCaseResult(
                    rel,
                    "fail",
                    f"Compilation succeeded unexpectedly; expected failure matching /{expect}/",
                )
            )
            exit_code = EXIT_FAIL
            continue

        try:
            pattern = re.compile(expect, re.IGNORECASE | re.MULTILINE)
        except re.error as exc:
            results.append(
                NegativeCaseResult(rel, "error", f"Invalid EXPECT_FAIL regex {expect!r}: {exc}")
            )
            exit_code = EXIT_ERROR
            continue

        if not pattern.search(combined):
            results.append(
                NegativeCaseResult(
                    rel,
                    "fail",
                    f"Compilation failed, but diagnostic did not match /{expect}/:\n{combined}",
                )
            )
            exit_code = EXIT_FAIL
            continue

        results.append(NegativeCaseResult(rel, "pass", f"Matched /{expect}/"))

    return exit_code, results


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
    parser.add_argument("--cc", default=None, help="C compiler executable")
    parser.add_argument("--cxx", default=None, help="C++ compiler executable")
    parser.add_argument(
        "--allow-missing-headers",
        action="store_true",
        help="Skip cases whose REQUIRE_HEADER target does not exist yet (P0 pre-skeleton)",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    code, results = run_negative_compile_tests(
        root=root,
        neg_dir=args.dir,
        include_dirs=args.include_dir,
        cc=args.cc,
        cxx=args.cxx,
        allow_missing_headers=args.allow_missing_headers,
    )
    if args.json:
        print(json.dumps({"exit_code": code, "results": [asdict(r) for r in results]}, indent=2))
    else:
        for res in results:
            print(f"[{res.status.upper()}] {res.file}: {res.detail}")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
