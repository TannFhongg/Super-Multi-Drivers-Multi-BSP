"""Ensure every C source file in src/ and boards/ appears in compile_commands.json.

Owned by Agent 3 (Quality). Prevents static-analysis blind spots (03 §3.3, §4.4).
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path

from _mdrv_common import (
    CROSS_DEBUG_PRESETS,
    EXIT_ERROR,
    EXIT_FAIL,
    EXIT_OK,
    iter_repo_files,
    resolve_preset_binary_dir,
    resolve_repo_root,
    to_posix_rel,
)


def _norm_key(p: Path) -> str:
    resolved = p.resolve().as_posix()
    return resolved.lower() if os.name == "nt" else resolved


def check_analyzed_files(
    root: Path,
    compile_dbs: list[Path],
    subdirs: tuple[str, ...] = ("src", "boards"),
) -> tuple[int, list[str], int]:
    """Verify every `.c` file under `subdirs` is listed in at least one compile DB."""
    if not compile_dbs:
        return EXIT_ERROR, ["No --compile-db path specified"], 0

    analyzed: set[str] = set()
    for db_path in compile_dbs:
        if not db_path.is_file():
            return EXIT_ERROR, [f"compile_commands.json not found: {db_path}"], 0
        try:
            entries = json.loads(db_path.read_text(encoding="utf-8"))
        except json.JSONDecodeError as exc:
            return EXIT_ERROR, [f"Invalid JSON in {db_path}: {exc}"], 0
        if not isinstance(entries, list):
            return EXIT_ERROR, [f"Expected list in {db_path}"], 0

        for entry in entries:
            if not isinstance(entry, dict) or "file" not in entry:
                continue
            raw_file = Path(str(entry["file"]))
            if not raw_file.is_absolute() and "directory" in entry:
                raw_file = Path(str(entry["directory"])) / raw_file
            analyzed.add(_norm_key(raw_file))

    sources = iter_repo_files(root, subdirs, (".c",))
    missing: list[str] = []
    for src in sources:
        if _norm_key(src) not in analyzed:
            missing.append(to_posix_rel(src, root))

    return (EXIT_FAIL if missing else EXIT_OK), missing, len(sources)


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Verify all src/ and boards/ C files are present in compile_commands.json."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--compile-db",
        action="append",
        type=Path,
        default=[],
        help="Path(s) to compile_commands.json (repeatable)",
    )
    parser.add_argument(
        "--preset",
        action="append",
        default=[],
        help="CMake configure preset(s) whose <binaryDir>/compile_commands.json to include",
    )
    parser.add_argument(
        "--ci-presets",
        action="store_true",
        help="Resolve compile_commands.json for host-test plus bluepill/blackpill/h743 debug",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON output")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    compile_dbs: list[Path] = list(args.compile_db)
    selected_presets: list[str] = list(args.preset)
    if args.ci_presets:
        for preset_name in ("host-test", *CROSS_DEBUG_PRESETS):
            if preset_name not in selected_presets:
                selected_presets.append(preset_name)
    for preset_name in selected_presets:
        compile_dbs.append(resolve_preset_binary_dir(root, preset_name) / "compile_commands.json")

    code, details, total = check_analyzed_files(root, compile_dbs)
    if code == EXIT_ERROR:
        for msg in details:
            print(f"error: {msg}", file=sys.stderr)
        return EXIT_ERROR

    if args.json:
        print(
            json.dumps(
                {"exit_code": code, "total_sources": total, "unanalyzed": details},
                indent=2,
            )
        )
    else:
        for path in details:
            print(f"unanalyzed-source: {path}")
        if not details:
            print(f"check_analyzed_files: OK ({total} source files covered)")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
