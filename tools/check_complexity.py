"""Enforce structural and cyclomatic complexity thresholds for C code.

Owned by Agent 3 (Quality). Thresholds come from ci/quality-thresholds.json:
  CCN <= 10, function lines <= 60, file lines <= 600, params <= 5, nesting <= 3.
Supports `lizard` backend (required in CI) and deterministic stdlib `builtin`
C analyzer for nesting depth, parameter count, line count, and CCN.
"""

from __future__ import annotations

import argparse
import csv
import io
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
    iter_repo_files,
    resolve_repo_root,
    run_cmd,
    scan_c_lines,
    to_posix_rel,
)

_BRANCH_KW_RE = re.compile(r"\b(?:if|for|while|case)\b|&&|\|\||\?")
_FUNC_SIG_RE = re.compile(
    r"^\s*(?:[A-Za-z_][A-Za-z0-9_\s\*()]*?)\b([A-Za-z_][A-Za-z0-9_]*)\s*\(([^;{}]*)\)\s*\{?\s*$"
)
_CTRL_HEAD_RE = re.compile(r"^\s*(?:if|for|while|switch|else|do)\b")
_ADR_WAIVER_RE = re.compile(r"COMPLEXITY-WAIVER:\s*[^—\r\n]+?\s+—\s+(?:ADR-\d+|ISSUE-\d+)")


@dataclass(frozen=True)
class FunctionMetric:
    """Measured structural metrics for one C function."""

    path: str
    name: str
    start_line: int
    lines: int
    ccn: int
    params: int
    max_nesting: int
    waived: bool


@dataclass(frozen=True)
class ComplexityViolation:
    """Threshold violation record."""

    path: str
    line: int
    subject: str
    rule: str
    actual: int
    limit: int


def _count_params(param_str: str) -> int:
    cleaned = param_str.strip()
    if not cleaned or cleaned == "void":
        return 0
    depth = 0
    count = 1
    for ch in cleaned:
        if ch in "([":
            depth += 1
        elif ch in ")]":
            depth = max(0, depth - 1)
        elif ch == "," and depth == 0:
            count += 1
    return count


def _analyze_c_builtin(fpath: Path, root: Path) -> tuple[int, list[FunctionMetric]]:
    rel = to_posix_rel(fpath, root)
    text = fpath.read_text(encoding="utf-8", errors="replace")
    scanned = scan_c_lines(text)
    file_lines = len(scanned)
    metrics: list[FunctionMetric] = []

    brace_depth = 0
    in_func = False
    func_name = ""
    func_start = 0
    func_params = 0
    func_ccn = 1
    func_max_nest = 0
    func_waived = False
    pending_sig: tuple[str, int, int, bool] | None = None
    sig_buf: list[str] = []
    sig_start = 0

    for item in scanned:
        code = item.code_only.strip()
        raw = item.raw

        if not in_func:
            if not code or code.startswith("#"):
                continue

            if brace_depth == 0:
                if not sig_buf:
                    sig_start = item.line_no
                sig_buf.append(code)
                joined = " ".join(sig_buf)

                if ";" in joined or ("=" in joined and "(" not in joined.split("=", 1)[0]):
                    sig_buf.clear()
                    pending_sig = None
                    brace_depth += code.count("{") - code.count("}")
                    brace_depth = max(0, brace_depth)
                    continue

                if "{" in joined:
                    head = joined.split("{", 1)[0].strip()
                    m_fn = _FUNC_SIG_RE.match(head)
                    if m_fn and not _CTRL_HEAD_RE.match(head):
                        fn = m_fn.group(1)
                        params = _count_params(m_fn.group(2))
                        waived = bool(_ADR_WAIVER_RE.search(raw))
                        in_func = True
                        func_name = fn
                        func_start = sig_start
                        func_params = params
                        func_ccn = 1
                        func_max_nest = 0
                        func_waived = waived
                        sig_buf.clear()
                        pending_sig = None
                        after_brace = joined.split("{", 1)[1]
                        brace_depth = 1 + after_brace.count("{") - after_brace.count("}")
                        func_ccn += len(_BRANCH_KW_RE.findall(after_brace))
                        func_max_nest = max(func_max_nest, max(0, brace_depth - 1))
                        if brace_depth <= 0:
                            in_func = False
                            brace_depth = 0
                            metrics.append(
                                FunctionMetric(
                                    rel,
                                    func_name,
                                    func_start,
                                    item.line_no - func_start + 1,
                                    func_ccn,
                                    func_params,
                                    func_max_nest,
                                    func_waived,
                                )
                            )
                        continue
                    sig_buf.clear()
                    brace_depth += code.count("{") - code.count("}")
                    brace_depth = max(0, brace_depth)
                else:
                    # Handle K&R / multi-line signature before `{` on next line
                    m_fn = _FUNC_SIG_RE.match(joined)
                    if m_fn and ")" in joined and not _CTRL_HEAD_RE.match(joined):
                        pending_sig = (
                            m_fn.group(1),
                            sig_start,
                            _count_params(m_fn.group(2)),
                            bool(_ADR_WAIVER_RE.search(raw)),
                        )
            else:
                if code == "{" and pending_sig is not None:
                    func_name, func_start, func_params, func_waived = pending_sig
                    pending_sig = None
                    sig_buf.clear()
                    in_func = True
                    func_ccn = 1
                    func_max_nest = 0
                    brace_depth = 1
                else:
                    brace_depth += code.count("{") - code.count("}")
                    brace_depth = max(0, brace_depth)
            continue

        # Inside function body
        if _ADR_WAIVER_RE.search(raw):
            func_waived = True
        func_ccn += len(_BRANCH_KW_RE.findall(code))
        for ch in code:
            if ch == "{":
                brace_depth += 1
                func_max_nest = max(func_max_nest, max(0, brace_depth - 1))
            elif ch == "}":
                brace_depth -= 1
                if brace_depth <= 0:
                    in_func = False
                    brace_depth = 0
                    metrics.append(
                        FunctionMetric(
                            rel,
                            func_name,
                            func_start,
                            item.line_no - func_start + 1,
                            func_ccn,
                            func_params,
                            func_max_nest,
                            func_waived,
                        )
                    )
                    break

    return file_lines, metrics


def _run_lizard(files: list[Path], root: Path) -> dict[tuple[str, str], tuple[int, int, int, int]]:
    """Run lizard --csv and return `(rel_path, fn_name) -> (nloc, ccn, params, start_line)`."""
    lizard_bin = shutil.which("lizard")
    cmd = (
        [lizard_bin, "--csv"]
        if lizard_bin
        else [sys.executable, "-m", "lizard", "--csv"]
    )
    cmd.extend(str(f) for f in files)
    proc = run_cmd(cmd, cwd=root, timeout_s=60)
    if proc.returncode not in (0, 1) or not proc.stdout.strip():
        raise RuntimeError(f"lizard execution failed: {proc.stderr.strip()}")

    parsed: dict[tuple[str, str], tuple[int, int, int, int]] = {}
    reader = csv.reader(io.StringIO(proc.stdout))
    for row in reader:
        # lizard csv: NLOC, CCN, token, PARAM, length, loc, file, fn, sig, start, end
        if len(row) < 11 or not row[0].isdigit():
            continue
        nloc = int(row[4])
        ccn = int(row[1])
        params = int(row[3])
        rel = to_posix_rel(Path(row[6]), root)
        fn = row[7]
        start_line = int(row[9])
        parsed[(rel, fn)] = (nloc, ccn, params, start_line)
    return parsed


def check_complexity(
    root: Path,
    thresholds_path: Path | None = None,
    subdirs: tuple[str, ...] = ("src", "boards", "include"),
    backend: str = "auto",
) -> tuple[int, list[FunctionMetric], list[ComplexityViolation]]:
    """Measure structural metrics and evaluate against ci/quality-thresholds.json."""
    tpath = (
        thresholds_path
        if thresholds_path is not None
        else root / "ci" / "quality-thresholds.json"
    )
    if not tpath.is_file():
        return EXIT_ERROR, [], [
            ComplexityViolation(to_posix_rel(tpath, root), 1, "config", "missing-thresholds", 0, 0)
        ]

    cfg = json.loads(tpath.read_text(encoding="utf-8")).get("complexity", {})
    max_ccn = int(cfg.get("max_ccn", 10))
    max_fn_lines = int(cfg.get("max_function_lines", 60))
    max_file_lines = int(cfg.get("max_file_lines", 600))
    max_params = int(cfg.get("max_parameters", 5))
    max_nesting = int(cfg.get("max_nesting_depth", 3))

    files = iter_repo_files(root, subdirs, (".c", ".h"))
    if not files:
        return EXIT_OK, [], []

    use_lizard = False
    if backend == "lizard":
        use_lizard = True
    elif backend == "auto":
        if shutil.which("lizard"):
            use_lizard = True
        else:
            probe = run_cmd([sys.executable, "-m", "lizard", "--version"], timeout_s=10)
            use_lizard = probe.returncode == 0

    lizard_data: dict[tuple[str, str], tuple[int, int, int, int]] = {}
    if use_lizard:
        try:
            lizard_data = _run_lizard(files, root)
        except RuntimeError as exc:
            if backend == "lizard":
                return EXIT_ERROR, [], [
                    ComplexityViolation("lizard", 1, "lizard", str(exc), 0, 0)
                ]
            use_lizard = False

    all_metrics: list[FunctionMetric] = []
    violations: list[ComplexityViolation] = []

    for fpath in files:
        rel = to_posix_rel(fpath, root)
        file_lines, fn_metrics = _analyze_c_builtin(fpath, root)
        if file_lines > max_file_lines:
            violations.append(
                ComplexityViolation(
                    rel, 1, rel, "max-file-lines", file_lines, max_file_lines
                )
            )
        for m in fn_metrics:
            merged = m
            if use_lizard and (m.path, m.name) in lizard_data:
                l_lines, l_ccn, l_params, l_start = lizard_data[(m.path, m.name)]
                merged = FunctionMetric(
                    path=m.path,
                    name=m.name,
                    start_line=l_start,
                    lines=l_lines,
                    ccn=l_ccn,
                    params=l_params,
                    max_nesting=m.max_nesting,
                    waived=m.waived,
                )
            all_metrics.append(merged)
            if merged.waived:
                continue
            checks = (
                ("max-ccn", merged.ccn, max_ccn),
                ("max-function-lines", merged.lines, max_fn_lines),
                ("max-parameters", merged.params, max_params),
                ("max-nesting-depth", merged.max_nesting, max_nesting),
            )
            for rule, actual, limit in checks:
                if actual > limit:
                    violations.append(
                        ComplexityViolation(
                            merged.path, merged.start_line, merged.name, rule, actual, limit
                        )
                    )

    return (EXIT_FAIL if violations else EXIT_OK), all_metrics, violations


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Check C function/file structural and cyclomatic complexity thresholds."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--thresholds",
        type=Path,
        default=None,
        help="Path to quality-thresholds.json",
    )
    parser.add_argument(
        "--backend",
        choices=("auto", "lizard", "builtin"),
        default="auto",
        help="Complexity analyzer backend (CI sets lizard)",
    )
    parser.add_argument("--top", type=int, default=10, help="Show top N worst functions")
    parser.add_argument("--json", action="store_true", help="Emit JSON report")
    parser.add_argument("--markdown", action="store_true", help="Emit Markdown summary table")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    code, metrics, violations = check_complexity(
        root=root,
        thresholds_path=args.thresholds,
        backend=args.backend,
    )

    worst = sorted(
        metrics,
        key=lambda m: (m.ccn, m.lines, m.max_nesting, m.params),
        reverse=True,
    )[: max(0, args.top)]

    if args.json:
        print(
            json.dumps(
                {
                    "exit_code": code,
                    "top_functions": [asdict(m) for m in worst],
                    "violations": [asdict(v) for v in violations],
                },
                indent=2,
            )
        )
    elif args.markdown:
        print("## Complexity Top Functions")
        print("| Function | File:Line | CCN | Lines | Params | Nesting |")
        print("|---|---|---:|---:|---:|---:|")
        for m in worst:
            print(
                f"| `{m.name}` | `{m.path}:{m.start_line}` "
                f"| {m.ccn} | {m.lines} | {m.params} | {m.max_nesting} |"
            )
        if violations:
            print("\n### Violations")
            for v in violations:
                print(f"- `{v.path}:{v.line}` `{v.subject}`: `{v.rule}` = {v.actual} > {v.limit}")
    else:
        for v in violations:
            print(f"{v.path}:{v.line}: {v.rule}: {v.subject} ({v.actual} > {v.limit})")
        if not violations:
            print(f"check_complexity: OK ({len(metrics)} functions analyzed, 0 violations)")

    return code


if __name__ == "__main__":
    raise SystemExit(main())
