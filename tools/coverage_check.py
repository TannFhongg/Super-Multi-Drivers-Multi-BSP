"""Enforce coverage floors, timing-math branches, and baseline ratchet.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §5.4:
- Portable scope: src/core/** + src/<periph>/** (mandatory phase floors)
- Port scope: src/port/** (tracked separately)
- Timing/bitrate math: exact branch count gate requiring verifiable non-empty
  function-level coverage data in P1+ (rejects files-only summaries such as
  `gcovr --json-summary` without a `functions` section).
- Ratchet: fail if overall or per-module coverage drops more than 0.2 percentage points.
"""

from __future__ import annotations

import argparse
import json
import re
import sys
from collections.abc import Mapping
from fractions import Fraction
from pathlib import Path
from typing import TypedDict

from _mdrv_common import EXIT_ERROR, EXIT_FAIL, EXIT_OK, resolve_repo_root

DEFAULT_TIMING_FUNC_PATTERN = (
    r"(?:timeout|baud|bitrate|brr|presc|timing|clock_div|ccr|btr|nbtp)"
)
TIMEOUT_FUNC_PATTERN = r"timeout"
UART_MATH_FUNC_PATTERN = r"(?:baud|bitrate|brr|presc|timing|clock_div)"


class BucketMetrics(TypedDict):
    """Coverage counters and percentages for one bucket."""

    line_pct: float
    branch_pct: float
    line_covered: int
    line_total: int
    branch_covered: int
    branch_total: int


class FunctionBranchMetric(TypedDict):
    """Per-function branch/line coverage record used for timing-math gating."""

    name: str
    filename: str
    line_covered: int
    line_total: int
    branch_covered: int
    branch_total: int
    branch_pct: float


class CoverageSummary(TypedDict):
    """Structured gcovr/collect_gcov aggregation across portable, port, modules, and functions."""

    portable: BucketMetrics
    port: BucketMetrics
    modules: dict[str, BucketMetrics]
    functions: list[FunctionBranchMetric]
    has_functions: bool
    portable_files: list[str]


def _classify_module(file_path: str) -> tuple[str, str] | None:
    norm = file_path.replace("\\", "/")
    if norm.startswith("src/core/"):
        return ("portable", "core")
    for periph in ("i2c", "spi", "uart", "dma", "can"):
        if norm.startswith(f"src/{periph}/"):
            return ("portable", periph)
    if norm.startswith("src/port/"):
        return ("port", "port")
    return None


def _pct(cov: int, tot: int) -> float:
    return round((100.0 * cov / tot), 2) if tot > 0 else 0.0


def _meets_pct(covered: int, total: int, min_pct: float) -> bool:
    if total <= 0:
        return False
    return Fraction(covered, total) * 100 >= Fraction(str(min_pct))


def _require_non_empty_str(entry: Mapping[str, object], key: str, ctx: str) -> str:
    if key not in entry:
        raise ValueError(f"{ctx} missing required field '{key}'")
    val = entry[key]
    if not isinstance(val, str) or not val.strip():
        raise ValueError(f"{ctx} field '{key}' must be a non-empty string")
    return val


def _require_non_neg_int(entry: Mapping[str, object], key: str, ctx: str) -> int:
    if key not in entry:
        raise ValueError(f"{ctx} missing required field '{key}'")
    val = entry[key]
    if isinstance(val, bool) or not isinstance(val, int) or val < 0:
        raise ValueError(f"{ctx} field '{key}' must be a non-negative integer")
    return val


def _validate_counts(entry: Mapping[str, object], ctx: str) -> tuple[int, int, int, int]:
    lc = _require_non_neg_int(entry, "line_covered", ctx)
    lt = _require_non_neg_int(entry, "line_total", ctx)
    bc = _require_non_neg_int(entry, "branch_covered", ctx)
    bt = _require_non_neg_int(entry, "branch_total", ctx)
    if lc > lt:
        raise ValueError(f"{ctx} has line_covered ({lc}) > line_total ({lt})")
    if bc > bt:
        raise ValueError(f"{ctx} has branch_covered ({bc}) > branch_total ({bt})")
    return lc, lt, bc, bt


def _to_bucket(raw: dict[str, int]) -> BucketMetrics:
    return {
        "line_pct": _pct(raw["line_covered"], raw["line_total"]),
        "branch_pct": _pct(raw["branch_covered"], raw["branch_total"]),
        "line_covered": raw["line_covered"],
        "line_total": raw["line_total"],
        "branch_covered": raw["branch_covered"],
        "branch_total": raw["branch_total"],
    }


def _parse_functions(
    summary_data: Mapping[str, object],
    file_counts: Mapping[str, tuple[int, int, int, int]],
) -> tuple[bool, list[FunctionBranchMetric]]:
    if "functions" not in summary_data:
        return False, []
    raw_funcs = summary_data["functions"]
    if not isinstance(raw_funcs, list):
        raise ValueError("coverage summary JSON 'functions' must be a list")

    parsed: list[FunctionBranchMetric] = []
    seen_keys: set[tuple[str, str]] = set()
    func_sums: dict[str, list[int]] = {}

    for idx, entry in enumerate(raw_funcs):
        ctx = f"functions[{idx}]"
        if not isinstance(entry, Mapping):
            raise ValueError(f"{ctx} must be a JSON object")
        name = _require_non_empty_str(entry, "name", ctx).strip()
        fname = _require_non_empty_str(entry, "filename", ctx).replace("\\", "/")
        lc, lt, bc, bt = _validate_counts(entry, ctx)
        key = (fname, name)
        if key in seen_keys:
            raise ValueError(f"{ctx} duplicates function '{name}' in '{fname}'")
        seen_keys.add(key)

        classified = _classify_module(fname)
        if classified is None:
            continue
        if classified[0] == "portable":
            if fname not in file_counts:
                raise ValueError(f"{ctx} references portable file '{fname}' missing from 'files'")
            acc = func_sums.setdefault(fname, [0, 0, 0, 0])
            acc[0] += lc
            acc[1] += lt
            acc[2] += bc
            acc[3] += bt
        parsed.append(
            {
                "name": name,
                "filename": fname,
                "line_covered": lc,
                "line_total": lt,
                "branch_covered": bc,
                "branch_total": bt,
                "branch_pct": _pct(bc, bt) if bt > 0 else 100.0,
            }
        )

    for fname, (flc, flt, fbc, fbt) in func_sums.items():
        lc, lt, bc, bt = file_counts[fname]
        if flc > lc or flt > lt or fbc > bc or fbt > bt:
            raise ValueError(
                f"function totals for '{fname}' ({flc}/{flt} lines, {fbc}/{fbt} branches) "
                f"exceed file totals ({lc}/{lt} lines, {bc}/{bt} branches)"
            )
    return True, parsed


def summarize_gcovr(summary_data: Mapping[str, object]) -> CoverageSummary:
    """Compute portable, port, module, and function metrics from gcovr or collect_gcov JSON."""
    if not isinstance(summary_data, Mapping):
        raise ValueError("coverage summary JSON root must be an object")
    if "files" not in summary_data:
        raise ValueError("coverage summary JSON missing required 'files' list")
    files = summary_data["files"]
    if not isinstance(files, list):
        raise ValueError("coverage summary JSON 'files' must be a list")

    buckets: dict[str, dict[str, int]] = {}
    file_counts: dict[str, tuple[int, int, int, int]] = {}
    port_totals = {"line_covered": 0, "line_total": 0, "branch_covered": 0, "branch_total": 0}
    portable_totals = {"line_covered": 0, "line_total": 0, "branch_covered": 0, "branch_total": 0}

    for idx, entry in enumerate(files):
        ctx = f"files[{idx}]"
        if not isinstance(entry, Mapping):
            raise ValueError(f"{ctx} must be a JSON object")
        fname = _require_non_empty_str(entry, "filename", ctx).replace("\\", "/")
        lc, lt, bc, bt = _validate_counts(entry, ctx)
        classified = _classify_module(fname)
        if classified is None:
            continue
        if fname in file_counts:
            raise ValueError(f"{ctx} duplicates file '{fname}'")
        file_counts[fname] = (lc, lt, bc, bt)

        scope, mod = classified
        target = portable_totals if scope == "portable" else port_totals
        target["line_covered"] += lc
        target["line_total"] += lt
        target["branch_covered"] += bc
        target["branch_total"] += bt

        if scope == "portable":
            b = buckets.setdefault(
                mod, {"line_covered": 0, "line_total": 0, "branch_covered": 0, "branch_total": 0}
            )
            b["line_covered"] += lc
            b["line_total"] += lt
            b["branch_covered"] += bc
            b["branch_total"] += bt

    has_functions, functions = _parse_functions(summary_data, file_counts)
    portable_files = sorted(
        fname
        for fname in file_counts
        if (cls := _classify_module(fname)) is not None and cls[0] == "portable"
    )
    return {
        "portable": _to_bucket(portable_totals),
        "port": _to_bucket(port_totals),
        "modules": {mod: _to_bucket(v) for mod, v in sorted(buckets.items())},
        "functions": functions,
        "has_functions": has_functions,
        "portable_files": portable_files,
    }


def _check_timing_functions(
    summary: CoverageSummary,
    phase: str,
    timing_min_branch: float,
    timing_re: re.Pattern[str],
    *,
    require_timeout: bool | None,
    require_uart_math: bool | None,
) -> list[str]:
    failures: list[str] = []
    if not summary["has_functions"]:
        failures.append(
            f"Phase {phase} requires function-level coverage data ('functions' list is missing)"
        )
        return failures

    portable_funcs = [
        fn
        for fn in summary["functions"]
        if (cls := _classify_module(fn["filename"])) is not None and cls[0] == "portable"
    ]
    if not portable_funcs:
        failures.append(f"Phase {phase} requires non-empty portable 'functions' coverage evidence")
        return failures

    portable_files = summary["portable_files"]
    need_timeout = (
        require_timeout
        if require_timeout is not None
        else any(f.startswith("src/core/timeout.") for f in portable_files)
    )
    need_uart = (
        require_uart_math
        if require_uart_math is not None
        else any(f.startswith("src/uart/") for f in portable_files)
    )

    timeout_re = re.compile(TIMEOUT_FUNC_PATTERN, re.IGNORECASE)
    uart_re = re.compile(UART_MATH_FUNC_PATTERN, re.IGNORECASE)

    matched_with_branches = [
        fn for fn in portable_funcs if timing_re.search(fn["name"]) and fn["branch_total"] > 0
    ]
    if not matched_with_branches:
        failures.append(
            f"Phase {phase} requires at least one portable timing function matching "
            f"'{timing_re.pattern}' with branch_total > 0"
        )

    checked: set[tuple[str, str]] = set()
    to_enforce: list[FunctionBranchMetric] = []
    for fn in portable_funcs:
        is_timeout_fn = fn["filename"].startswith("src/core/timeout.") and bool(
            timeout_re.search(fn["name"])
        )
        is_uart_math_fn = fn["filename"].startswith("src/uart/") and bool(
            uart_re.search(fn["name"])
        )
        if timing_re.search(fn["name"]) or is_timeout_fn or is_uart_math_fn:
            key = (fn["filename"], fn["name"])
            if key not in checked:
                checked.add(key)
                to_enforce.append(fn)

    for fn in to_enforce:
        if fn["branch_total"] > 0 and not _meets_pct(
            fn["branch_covered"], fn["branch_total"], timing_min_branch
        ):
            failures.append(
                f"Timing math function '{fn['name']}' ({fn['filename']}) branch coverage "
                f"{fn['branch_covered']}/{fn['branch_total']} ({fn['branch_pct']:.2f}%) "
                f"< {timing_min_branch:.2f}%"
            )

    if need_timeout and not any(
        fn["filename"].startswith("src/core/timeout.")
        and timeout_re.search(fn["name"])
        and fn["branch_total"] > 0
        for fn in portable_funcs
    ):
        failures.append(
            f"Phase {phase} requires verifiable timeout branch evidence under "
            "src/core/timeout.* with branch_total > 0"
        )

    if need_uart and not any(
        fn["filename"].startswith("src/uart/")
        and uart_re.search(fn["name"])
        and fn["branch_total"] > 0
        for fn in portable_funcs
    ):
        failures.append(
            f"Phase {phase} requires verifiable UART timing/baud math branch evidence under "
            "src/uart/ with branch_total > 0"
        )
    return failures


def evaluate_coverage(
    summary: CoverageSummary,
    thresholds: Mapping[str, object],
    baseline: Mapping[str, object],
    phase: str,
    timing_pattern: str = DEFAULT_TIMING_FUNC_PATTERN,
    *,
    require_timeout: bool | None = None,
    require_uart_math: bool | None = None,
) -> tuple[int, list[str]]:
    """Evaluate phase floor, timing-math branch floor, and ratchet regression constraints."""
    cov_cfg = thresholds.get("coverage", {})
    if not isinstance(cov_cfg, dict):
        return EXIT_ERROR, ["Invalid coverage thresholds config"]
    phases = cov_cfg.get("phases", {})
    if not isinstance(phases, dict) or phase not in phases:
        return EXIT_ERROR, [f"Unknown phase '{phase}' in quality-thresholds.json"]

    phase_cfg = phases[phase]
    if not isinstance(phase_cfg, dict):
        return EXIT_ERROR, [f"Invalid phase config for '{phase}'"]

    try:
        timing_re = re.compile(timing_pattern, re.IGNORECASE)
    except re.error as exc:
        return EXIT_ERROR, [f"Invalid timing pattern regex '{timing_pattern}': {exc}"]

    min_line = float(phase_cfg.get("min_line_pct", 0.0))
    min_branch = float(phase_cfg.get("min_branch_pct", 0.0))
    max_drop = float(cov_cfg.get("ratchet_max_drop_pct", 0.2))
    timing_min_branch = float(cov_cfg.get("timing_math_min_branch_pct", 100.0))

    portable = summary["portable"]
    line_cov = portable["line_covered"]
    line_total = portable["line_total"]
    branch_cov = portable["branch_covered"]
    branch_total = portable["branch_total"]
    line_pct = portable["line_pct"]
    branch_pct = portable["branch_pct"]

    failures: list[str] = []
    if phase != "P0" and line_total == 0:
        failures.append(f"Phase {phase} requires portable C coverage, but line_total=0")
    if min_line > 0.0 and not _meets_pct(line_cov, line_total, min_line):
        failures.append(
            f"Portable line coverage {line_cov}/{line_total} ({line_pct:.2f}%) "
            f"< {phase} floor {min_line:.2f}%"
        )
    if min_branch > 0.0 and not _meets_pct(branch_cov, branch_total, min_branch):
        failures.append(
            f"Portable branch coverage {branch_cov}/{branch_total} ({branch_pct:.2f}%) "
            f"< {phase} floor {min_branch:.2f}%"
        )

    if phase != "P0":
        failures.extend(
            _check_timing_functions(
                summary,
                phase,
                timing_min_branch,
                timing_re,
                require_timeout=require_timeout,
                require_uart_math=require_uart_math,
            )
        )

    base_overall = baseline.get("overall", {})
    if isinstance(base_overall, dict):
        base_line = float(base_overall.get("line_pct", 0.0))
        base_branch = float(base_overall.get("branch_pct", 0.0))
        if line_total > 0 and Fraction(line_cov, line_total) * 100 + Fraction(
            str(max_drop)
        ) < Fraction(str(base_line)):
            failures.append(
                f"Coverage ratchet regression: line {line_cov}/{line_total} ({line_pct:.2f}%) "
                f"dropped > {max_drop:.2f}% below baseline {base_line:.2f}%"
            )
        elif line_total == 0 and base_line > max_drop:
            failures.append(
                f"Coverage ratchet regression: line 0/0 (0.00%) dropped > "
                f"{max_drop:.2f}% below baseline {base_line:.2f}%"
            )
        if min_branch > 0.0:
            if branch_total > 0 and Fraction(branch_cov, branch_total) * 100 + Fraction(
                str(max_drop)
            ) < Fraction(str(base_branch)):
                failures.append(
                    f"Coverage ratchet regression: branch {branch_cov}/{branch_total} "
                    f"({branch_pct:.2f}%) dropped > {max_drop:.2f}% below "
                    f"baseline {base_branch:.2f}%"
                )
            elif branch_total == 0 and base_branch > max_drop:
                failures.append(
                    f"Coverage ratchet regression: branch 0/0 (0.00%) dropped > "
                    f"{max_drop:.2f}% below baseline {base_branch:.2f}%"
                )

    base_mods = baseline.get("modules", {})
    cur_mods = summary["modules"]
    if isinstance(base_mods, dict):
        for mod, b_vals in base_mods.items():
            if mod not in cur_mods or not isinstance(b_vals, dict):
                continue
            cur_lc = cur_mods[mod]["line_covered"]
            cur_lt = cur_mods[mod]["line_total"]
            cur_line = cur_mods[mod]["line_pct"]
            base_mod_line = float(b_vals.get("line_pct", 0.0))
            if cur_lt > 0 and Fraction(cur_lc, cur_lt) * 100 + Fraction(
                str(max_drop)
            ) < Fraction(str(base_mod_line)):
                failures.append(
                    f"Module '{mod}' line coverage {cur_lc}/{cur_lt} ({cur_line:.2f}%) "
                    f"dropped > {max_drop:.2f}% below baseline {base_mod_line:.2f}%"
                )

    return (EXIT_FAIL if failures else EXIT_OK), failures


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(
        description="Check coverage summary JSON against phase floors, timing math, and ratchet."
    )
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument(
        "--summary",
        type=Path,
        required=True,
        help="Function-aware summary JSON (from tools/collect_gcov.py)",
    )
    parser.add_argument("--phase", default=None, help="Override phase (P0|P1|P2|P3|P4)")
    parser.add_argument(
        "--timing-pattern",
        default=DEFAULT_TIMING_FUNC_PATTERN,
        help="Regex matching portable timing/bitrate math functions requiring 100%% branches",
    )
    parser.add_argument("--json", action="store_true", help="Emit JSON output")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    thresh_path = root / "ci" / "quality-thresholds.json"
    base_path = root / "ci" / "coverage-baseline.json"
    if not args.summary.is_file() or not thresh_path.is_file() or not base_path.is_file():
        print("error: missing summary, thresholds, or baseline JSON file", file=sys.stderr)
        return EXIT_ERROR

    try:
        summary_raw = json.loads(args.summary.read_text(encoding="utf-8"))
        thresholds = json.loads(thresh_path.read_text(encoding="utf-8"))
        baseline = json.loads(base_path.read_text(encoding="utf-8"))
        summary = summarize_gcovr(summary_raw)
    except (json.JSONDecodeError, ValueError) as exc:
        print(f"error: invalid coverage input JSON: {exc}", file=sys.stderr)
        return EXIT_ERROR

    phase = args.phase or str(baseline.get("phase", "P0"))
    has_repo_timeout = (root / "src" / "core" / "timeout.h").is_file() or (
        root / "src" / "core" / "timeout.c"
    ).is_file()
    has_repo_uart = (root / "src" / "uart").is_dir() and any(
        (root / "src" / "uart").rglob("*.c")
    )
    code, failures = evaluate_coverage(
        summary,
        thresholds,
        baseline,
        phase,
        timing_pattern=args.timing_pattern,
        require_timeout=True if has_repo_timeout else None,
        require_uart_math=True if has_repo_uart else None,
    )

    if args.json:
        print(
            json.dumps(
                {"exit_code": code, "phase": phase, "summary": summary, "failures": failures},
                indent=2,
            )
        )
    else:
        p = summary["portable"]
        pt = summary["port"]
        print(
            f"Portable coverage ({phase}): line={p['line_pct']}% "
            f"({p['line_covered']}/{p['line_total']}) "
            f"branch={p['branch_pct']}% ({p['branch_covered']}/{p['branch_total']})"
        )
        if pt["line_total"] > 0:
            print(
                f"Port coverage (separate): line={pt['line_pct']}% "
                f"({pt['line_covered']}/{pt['line_total']}) "
                f"branch={pt['branch_pct']}% ({pt['branch_covered']}/{pt['branch_total']})"
            )
        for f in failures:
            print(f"FAIL: {f}")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
