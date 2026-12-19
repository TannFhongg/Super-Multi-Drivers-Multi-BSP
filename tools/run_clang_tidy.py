"""Cross-platform clang-tidy runner driven by compile_commands.json.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §4.4:
- Filters out third_party/ and tests/ by default
- Supports --warnings-as-errors (CI mode) and --export-fixes (read-only triage)
- Never auto-applies fixes
"""

from __future__ import annotations

import argparse
import concurrent.futures
import json
import os
import shutil
import sys
from pathlib import Path

from _mdrv_common import (
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    resolve_repo_root,
    run_cmd,
    to_posix_rel,
)


def select_target_files(
    compile_db_path: Path,
    root: Path,
    include_tests: bool = False,
) -> list[Path]:
    """Return sorted list of project C files from `compile_commands.json`."""
    entries = json.loads(compile_db_path.read_text(encoding="utf-8"))
    if not isinstance(entries, list):
        raise ValueError(f"Expected JSON list in {compile_db_path}")

    seen: dict[str, Path] = {}
    for entry in entries:
        if not isinstance(entry, dict) or "file" not in entry:
            continue
        raw = Path(str(entry["file"]))
        if not raw.is_absolute() and "directory" in entry:
            raw = Path(str(entry["directory"])) / raw
        resolved = raw.resolve()
        rel = to_posix_rel(resolved, root)
        if not rel.endswith((".c", ".cpp")):
            continue
        if rel.startswith("third_party/"):
            continue
        if not include_tests and rel.startswith("tests/"):
            continue
        if not rel.startswith(("src/", "boards/", "include/", "examples/", "tests/")):
            continue
        key = rel.lower() if os.name == "nt" else rel
        if key not in seen and resolved.is_file():
            seen[key] = resolved
    return sorted(seen.values(), key=lambda p: p.as_posix())


def _run_single_file(
    tidy_bin: str,
    build_dir: Path,
    src: Path,
    warnings_as_errors: bool,
    fixes_dir: Path | None,
) -> tuple[Path, int, str]:
    cmd = [tidy_bin, "-p", str(build_dir)]
    if warnings_as_errors:
        cmd.append("--warnings-as-errors=*")
    if fixes_dir is not None:
        fixes_dir.mkdir(parents=True, exist_ok=True)
        cmd.extend(["--export-fixes", str(fixes_dir / f"{src.stem}.fixes.yaml")])
    cmd.append(str(src))
    proc = run_cmd(cmd, timeout_s=120)
    combined = (proc.stdout + "\n" + proc.stderr).strip()
    return src, proc.returncode, combined


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Run clang-tidy across project C sources using compile_commands.json."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--compile-db",
        type=Path,
        required=True,
        help="Path to compile_commands.json",
    )
    parser.add_argument("--clang-tidy", default="clang-tidy", help="clang-tidy executable")
    parser.add_argument(
        "--warnings-as-errors",
        action="store_true",
        help="Pass --warnings-as-errors=* (required in CI)",
    )
    parser.add_argument(
        "--export-fixes-dir",
        type=Path,
        default=None,
        help="Optional directory to write YAML fix reports (never auto-applied)",
    )
    parser.add_argument("--include-tests", action="store_true", help="Also analyze tests/")
    parser.add_argument("--jobs", type=int, default=4, help="Parallel worker count")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    if not args.compile_db.is_file():
        print(f"error: compile DB not found: {args.compile_db}", file=sys.stderr)
        return EXIT_ERROR

    tidy_bin = shutil.which(args.clang_tidy) or (
        args.clang_tidy if Path(args.clang_tidy).is_file() else None
    )
    if tidy_bin is None:
        print(f"error: clang-tidy executable not found: {args.clang_tidy}", file=sys.stderr)
        return EXIT_ERROR

    try:
        files = select_target_files(args.compile_db, root, include_tests=args.include_tests)
    except (ValueError, json.JSONDecodeError) as exc:
        print(f"error: invalid compile DB: {exc}", file=sys.stderr)
        return EXIT_ERROR

    if not files:
        print("error: no project source files found in compile DB", file=sys.stderr)
        return EXIT_ERROR

    build_dir = args.compile_db.resolve().parent
    failed = False
    with concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
        futures = [
            pool.submit(
                _run_single_file,
                tidy_bin,
                build_dir,
                src,
                args.warnings_as_errors,
                args.export_fixes_dir,
            )
            for src in files
        ]
        for fut in concurrent.futures.as_completed(futures):
            src, rc, output = fut.result()
            rel = to_posix_rel(src, root)
            if rc != 0:
                failed = True
                print(f"[FAIL] clang-tidy: {rel}")
                if output:
                    print(output)
            else:
                print(f"[OK] clang-tidy: {rel}")

    return EXIT_FAIL if failed else EXIT_OK


if __name__ == "__main__":
    raise SystemExit(main())
