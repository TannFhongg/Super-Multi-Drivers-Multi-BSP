"""Collect real line, branch, and per-function coverage via GCC `gcov -j -t -b`.

Owned by Agent 3 (Quality). Provides a stdlib-only local coverage collector when
`gcovr` is unavailable (e.g. Windows MSYS2 UCRT64 with GCC `gcov` JSON format v2),
emitting `gcovr --json-summary`-compatible JSON plus a `"functions"` section for
timing-math 100% branch enforcement in `tools/coverage_check.py`.
"""

from __future__ import annotations

import argparse
import json
import shutil
import sys
from pathlib import Path
from typing import Any

from _mdrv_common import EXIT_ERROR, EXIT_OK, resolve_repo_root, run_cmd

_EXCLUDED_PREFIXES = ("tests/", "third_party/", "examples/")


def _normalize_source_path(raw_file: str, cwd_hint: str, root: Path) -> str | None:
    cand = Path(raw_file)
    if not cand.is_absolute():
        base = Path(cwd_hint) if cwd_hint else root
        cand = base / cand
    try:
        rel = cand.resolve().relative_to(root.resolve()).as_posix()
    except ValueError:
        return None
    if rel.startswith(_EXCLUDED_PREFIXES):
        return None
    if not rel.startswith("src/"):
        return None
    return rel


def parse_gcov_json_stream(text: str) -> list[dict[str, Any]]:
    """Parse one or more JSON objects emitted by `gcov -j -t -b`."""
    decoder = json.JSONDecoder()
    objs: list[dict[str, Any]] = []
    idx = 0
    length = len(text)
    while idx < length:
        while idx < length and text[idx].isspace():
            idx += 1
        if idx >= length:
            break
        obj, end = decoder.raw_decode(text, idx)
        if isinstance(obj, dict):
            objs.append(obj)
        idx = end
    return objs


def merge_gcov_documents(docs: list[dict[str, Any]], root: Path) -> dict[str, Any]:
    """Aggregate line, branch, and per-function counts across gcov JSON v2 docs."""
    file_lines: dict[str, dict[int, int]] = {}
    file_branches: dict[str, dict[tuple[int, int], bool]] = {}
    func_lines: dict[tuple[str, str], dict[int, int]] = {}
    func_branches: dict[tuple[str, str], dict[tuple[int, int], bool]] = {}

    for doc in docs:
        cwd_hint = str(doc.get("current_working_directory", ""))
        files = doc.get("files", [])
        if not isinstance(files, list):
            continue
        for fobj in files:
            if not isinstance(fobj, dict):
                continue
            rel = _normalize_source_path(str(fobj.get("file", "")), cwd_hint, root)
            if rel is None:
                continue
            lines_map = file_lines.setdefault(rel, {})
            br_map = file_branches.setdefault(rel, {})

            raw_lines = fobj.get("lines", [])
            if not isinstance(raw_lines, list):
                continue
            for lobj in raw_lines:
                if not isinstance(lobj, dict):
                    continue
                line_no = int(lobj.get("line_number", 0))
                if line_no <= 0:
                    continue
                count = int(lobj.get("count", 0))
                lines_map[line_no] = max(lines_map.get(line_no, 0), count)

                fname = str(lobj.get("function_name", "")).strip()
                if fname:
                    fl_map = func_lines.setdefault((rel, fname), {})
                    fl_map[line_no] = max(fl_map.get(line_no, 0), count)

                raw_branches = lobj.get("branches", [])
                if not isinstance(raw_branches, list):
                    continue
                for b_idx, bobj in enumerate(raw_branches):
                    if not isinstance(bobj, dict) or bool(bobj.get("throw", False)):
                        continue
                    taken = int(bobj.get("count", 0)) > 0
                    key = (line_no, b_idx)
                    br_map[key] = br_map.get(key, False) or taken
                    if fname:
                        fb_map = func_branches.setdefault((rel, fname), {})
                        fb_map[key] = fb_map.get(key, False) or taken

    file_entries: list[dict[str, Any]] = []
    for rel in sorted(file_lines):
        lmap = file_lines[rel]
        bmap = file_branches.get(rel, {})
        line_total = len(lmap)
        line_cov = sum(1 for v in lmap.values() if v > 0)
        br_total = len(bmap)
        br_cov = sum(1 for v in bmap.values() if v)
        file_entries.append(
            {
                "filename": rel,
                "line_covered": line_cov,
                "line_total": line_total,
                "branch_covered": br_cov,
                "branch_total": br_total,
            }
        )

    func_entries: list[dict[str, Any]] = []
    for rel, fname in sorted(func_lines):
        fl_map = func_lines[(rel, fname)]
        fb_map = func_branches.get((rel, fname), {})
        func_entries.append(
            {
                "name": fname,
                "filename": rel,
                "line_covered": sum(1 for v in fl_map.values() if v > 0),
                "line_total": len(fl_map),
                "branch_covered": sum(1 for v in fb_map.values() if v),
                "branch_total": len(fb_map),
            }
        )

    return {
        "files": file_entries,
        "functions": func_entries,
    }


def _discover_gcno_files(build_dir: Path) -> list[Path]:
    found: list[Path] = []
    for path in sorted(build_dir.rglob("*.gcno"), key=lambda p: p.as_posix()):
        posix = path.as_posix()
        if "/CompilerId" in posix or "/CMakeScratch/" in posix:
            continue
        found.append(path)
    return found


def render_markdown(summary: dict[str, Any]) -> str:
    """Render concise Markdown coverage table for docs/quality or CI summaries."""
    lines = [
        "| File | Lines | Line % | Branches | Branch % |",
        "|---|---:|---:|---:|---:|",
    ]
    for f in summary.get("files", []):
        lt = int(f["line_total"])
        lc = int(f["line_covered"])
        bt = int(f["branch_total"])
        bc = int(f["branch_covered"])
        lp = (100.0 * lc / lt) if lt > 0 else 0.0
        bp = (100.0 * bc / bt) if bt > 0 else 0.0
        lines.append(f"| `{f['filename']}` | {lc}/{lt} | {lp:.2f}% | {bc}/{bt} | {bp:.2f}% |")
    return "\n".join(lines) + "\n"


def collect_from_build_dir(
    root: Path, build_dir: Path, gcov_bin: str
) -> tuple[int, dict[str, Any], str]:
    """Run `gcov -j -t -b` over all `.gcno` files in `build_dir` and aggregate JSON v2."""
    gcno_files = _discover_gcno_files(build_dir)
    if not gcno_files:
        return EXIT_ERROR, {}, f"No .gcno files found under {build_dir}"

    docs: list[dict[str, Any]] = []
    for gcno in gcno_files:
        proc = run_cmd([gcov_bin, "-j", "-t", "-b", str(gcno)], cwd=build_dir, timeout_s=30)
        if proc.returncode != 0:
            detail = (proc.stderr or proc.stdout).strip()
            return EXIT_ERROR, {}, f"gcov failed on {gcno}: {detail}"
        if proc.stdout.strip():
            docs.extend(parse_gcov_json_stream(proc.stdout))

    ver_proc = run_cmd([gcov_bin, "--version"], cwd=build_dir, timeout_s=10)
    ver_line = ver_proc.stdout.splitlines()[0].strip() if ver_proc.stdout else gcov_bin

    merged = merge_gcov_documents(docs, root)
    merged["gcov_tool"] = ver_line
    merged["gcno_count"] = len(gcno_files)
    return EXIT_OK, merged, ""


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Collect gcov JSON v2 coverage summary compatible with coverage_check.py."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--build-dir", type=Path, required=True, help="Coverage build directory")
    parser.add_argument("--gcov", default="gcov", help="gcov executable (default: gcov)")
    parser.add_argument("--output", type=Path, required=True, help="Output summary JSON path")
    parser.add_argument("--markdown", type=Path, default=None, help="Optional Markdown report path")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    build_dir = args.build_dir if args.build_dir.is_absolute() else (root / args.build_dir)
    if not build_dir.is_dir():
        print(f"error: coverage build directory not found: {build_dir}", file=sys.stderr)
        return EXIT_ERROR

    gcov_bin = shutil.which(args.gcov) or (args.gcov if Path(args.gcov).is_file() else None)
    if gcov_bin is None:
        print(f"error: gcov executable not found: {args.gcov}", file=sys.stderr)
        return EXIT_ERROR

    rc, summary, err = collect_from_build_dir(root, build_dir, gcov_bin)
    if rc != EXIT_OK:
        print(f"error: {err}", file=sys.stderr)
        return rc

    out_path = args.output if args.output.is_absolute() else (root / args.output)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")

    if args.markdown is not None:
        md_path = args.markdown if args.markdown.is_absolute() else (root / args.markdown)
        md_path.parent.mkdir(parents=True, exist_ok=True)
        md_path.write_text(render_markdown(summary), encoding="utf-8")

    print(
        f"collect_gcov: OK ({summary['gcno_count']} .gcno, "
        f"{len(summary['files'])} src files, {len(summary['functions'])} functions)"
    )
    return EXIT_OK


if __name__ == "__main__":
    raise SystemExit(main())
