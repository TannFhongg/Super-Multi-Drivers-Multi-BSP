"""Generate FLASH/RAM size and GCC .su stack usage reports for firmware builds.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §4.7.
Parses `arm-none-eabi-size` output, GNU ld `.map` sections, and `-fstack-usage` `.su` files,
and compares against ci/size-baseline.json and ci/quality-thresholds.json.
"""

from __future__ import annotations

import argparse
import json
import re
import shutil
import sys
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

# GNU size Berkeley format: text data bss dec hex filename
_BERKELEY_RE = re.compile(r"^\s*(\d+)\s+(\d+)\s+(\d+)\s+(\d+)\s+[0-9a-fA-F]+\s+(\S+)")
# GCC -fstack-usage line: file:line:col:func_name <tab> bytes <tab> qualifier
_SU_RE = re.compile(r"^(.+?):(\d+):(\d+):([^\t]+)\t(\d+)\t(\S+)\s*$")


@dataclass(frozen=True)
class StackEntry:
    """Single function entry from GCC .su stack-usage output."""

    file: str
    line: int
    function: str
    bytes: int
    kind: str


@dataclass(frozen=True)
class ElfSize:
    """FLASH and RAM footprint derived from size output."""

    name: str
    text: int
    data: int
    bss: int
    flash_bytes: int
    ram_bytes: int


def parse_size_berkeley(text: str) -> list[ElfSize]:
    """Parse `arm-none-eabi-size -B` stdout."""
    results: list[ElfSize] = []
    for line in text.splitlines():
        m = _BERKELEY_RE.match(line)
        if not m:
            continue
        t_sz, d_sz, b_sz = int(m.group(1)), int(m.group(2)), int(m.group(3))
        results.append(
            ElfSize(
                name=Path(m.group(5)).name,
                text=t_sz,
                data=d_sz,
                bss=b_sz,
                flash_bytes=t_sz + d_sz,
                ram_bytes=d_sz + b_sz,
            )
        )
    return results


def parse_su_files(su_files: list[Path], root: Path) -> list[StackEntry]:
    """Parse GCC `-fstack-usage` `.su` files."""
    entries: list[StackEntry] = []
    for su in sorted(su_files, key=lambda p: p.as_posix()):
        for raw in su.read_text(encoding="utf-8", errors="replace").splitlines():
            m = _SU_RE.match(raw)
            if not m:
                continue
            src_path = Path(m.group(1))
            entries.append(
                StackEntry(
                    file=to_posix_rel(src_path, root) if src_path.is_absolute() else m.group(1),
                    line=int(m.group(2)),
                    function=m.group(4).strip(),
                    bytes=int(m.group(5)),
                    kind=m.group(6).strip(),
                )
            )
    return entries


def generate_size_report(
    root: Path,
    build_dir: Path,
    board: str | None = None,
    build_type: str | None = None,
    size_bin: str | None = None,
    enforce_budget: bool = False,
) -> tuple[int, dict[str, object], str]:
    """Analyze ELF binaries and .su stack files inside `build_dir`."""
    if not build_dir.is_dir():
        return EXIT_ERROR, {"error": f"Build directory not found: {build_dir}"}, ""

    thresh_path = root / "ci" / "quality-thresholds.json"
    baseline_path = root / "ci" / "size-baseline.json"
    max_frame_bytes = 512
    if thresh_path.is_file():
        t_data = json.loads(thresh_path.read_text(encoding="utf-8"))
        max_frame_bytes = int(t_data.get("stack", {}).get("max_frame_limit_bytes", 512))

    baseline: dict[str, object] = {}
    if baseline_path.is_file():
        baseline = json.loads(baseline_path.read_text(encoding="utf-8"))

    elf_files = sorted(build_dir.rglob("*.elf"), key=lambda p: p.as_posix())
    su_files = sorted(build_dir.rglob("*.su"), key=lambda p: p.as_posix())

    elf_sizes: list[ElfSize] = []
    if elf_files:
        resolved_size = size_bin or shutil.which("arm-none-eabi-size") or shutil.which("size")
        if not resolved_size:
            return EXIT_ERROR, {"error": "arm-none-eabi-size/size not found"}, ""
        proc = run_cmd([resolved_size, "-B", *(str(e) for e in elf_files)], timeout_s=30)
        if proc.returncode != 0:
            return EXIT_ERROR, {"error": f"size failed: {proc.stderr.strip()}"}, ""
        elf_sizes = parse_size_berkeley(proc.stdout)

    stack_entries = parse_su_files(su_files, root)
    top_stack = sorted(stack_entries, key=lambda s: s.bytes, reverse=True)[:15]
    dynamic_stack = [s for s in stack_entries if "dynamic" in s.kind]
    over_frame_limit = [s for s in stack_entries if s.bytes > max_frame_bytes]

    violations: list[str] = []
    if dynamic_stack:
        violations.extend(
            f"Dynamic stack allocation in {s.file}:{s.line} {s.function} ({s.kind})"
            for s in dynamic_stack
        )
    if enforce_budget and over_frame_limit:
        violations.extend(
            f"Stack frame {s.bytes}B > {max_frame_bytes}B in {s.file}:{s.line} {s.function}"
            for s in over_frame_limit
        )

    boards_cfg = baseline.get("boards", {})
    board_key = {"h743vit6": "h743"}.get(board or "", board or "")
    if isinstance(boards_cfg, dict) and board_key and board_key in boards_cfg:
        b_cfg = boards_cfg[board_key]
        if isinstance(b_cfg, dict):
            flash_budget = int(b_cfg.get("flash_budget_bytes", 0))
            ram_budget = int(b_cfg.get("ram_budget_bytes", 0))
            for elf in elf_sizes:
                if flash_budget and elf.flash_bytes > flash_budget:
                    violations.append(
                        f"{elf.name} FLASH {elf.flash_bytes}B exceeds "
                        f"{board_key} budget {flash_budget}B"
                    )
                if ram_budget and elf.ram_bytes > ram_budget:
                    violations.append(
                        f"{elf.name} RAM {elf.ram_bytes}B exceeds {board_key} budget {ram_budget}B"
                    )

    md_lines = [
        f"### Size & Stack Report ({board or 'generic'} / {build_type or build_dir.name})",
        "",
    ]
    if elf_sizes:
        md_lines.extend(
            [
                "| Binary | .text | .data | .bss | FLASH (text+data) | RAM (data+bss) |",
                "|---|---:|---:|---:|---:|---:|",
            ]
        )
        for e in elf_sizes:
            md_lines.append(
                f"| `{e.name}` | {e.text} | {e.data} | {e.bss} | {e.flash_bytes} | {e.ram_bytes} |"
            )
    else:
        md_lines.append("_No `.elf` binaries found in build directory._")

    md_lines.extend(["", "#### Top Stack Frames (.su)", ""])
    if top_stack:
        md_lines.extend(
            [
                "| Function | Location | Bytes | Kind |",
                "|---|---|---:|---|",
            ]
        )
        for s in top_stack:
            md_lines.append(f"| `{s.function}` | `{s.file}:{s.line}` | {s.bytes} | {s.kind} |")
    else:
        md_lines.append("_No `.su` stack-usage files found._")

    if violations:
        md_lines.extend(["", "#### Violations / Budget Alerts", ""])
        md_lines.extend(f"- {v}" for v in violations)

    report: dict[str, object] = {
        "board": board,
        "build_type": build_type,
        "elf_count": len(elf_sizes),
        "su_file_count": len(su_files),
        "elves": [asdict(e) for e in elf_sizes],
        "top_stack": [asdict(s) for s in top_stack],
        "dynamic_stack": [asdict(s) for s in dynamic_stack],
        "over_frame_limit": [asdict(s) for s in over_frame_limit],
        "violations": violations,
    }
    should_fail = bool(dynamic_stack) or (enforce_budget and bool(violations))
    return (EXIT_FAIL if should_fail else EXIT_OK), report, "\n".join(md_lines)


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Generate FLASH/RAM and stack usage reports from .elf and .su files."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--build-dir", type=Path, required=True, help="CMake build directory")
    parser.add_argument("--board", default=None, help="Board key (bluepill|blackpill|h743)")
    parser.add_argument("--build-type", default=None, help="Build configuration (Debug|Release)")
    parser.add_argument("--size-bin", default=None, help="Override size executable")
    parser.add_argument("--out-json", type=Path, default=None, help="Write JSON report to file")
    parser.add_argument("--out-md", type=Path, default=None, help="Write Markdown report to file")
    parser.add_argument(
        "--enforce-budget",
        action="store_true",
        help="Fail with exit 1 if FLASH/RAM/stack exceeds budgets",
    )
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    code, report, md = generate_size_report(
        root=root,
        build_dir=args.build_dir,
        board=args.board,
        build_type=args.build_type,
        size_bin=args.size_bin,
        enforce_budget=args.enforce_budget,
    )
    if code == EXIT_ERROR:
        print(f"error: {report.get('error', 'unknown error')}", file=sys.stderr)
        return EXIT_ERROR

    if args.out_json is not None:
        args.out_json.parent.mkdir(parents=True, exist_ok=True)
        args.out_json.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    if args.out_md is not None:
        args.out_md.parent.mkdir(parents=True, exist_ok=True)
        args.out_md.write_text(md + "\n", encoding="utf-8")
    print(md)
    return code


if __name__ == "__main__":
    raise SystemExit(main())
