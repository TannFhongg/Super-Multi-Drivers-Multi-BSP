"""Enforce gcovr coverage floors and ratchet baseline against ci/coverage-baseline.json.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §5.4:
- Portable scope: src/core/** + src/<periph>/** (mandatory phase floors)
- Port scope: src/port/** (tracked separately)
- Ratchet: fail if overall or per-module coverage drops more than 0.2 percentage points.
"""

from __future__ import annotations

import argparse
import json
import sys
from collections.abc import Mapping
from pathlib import Path
from typing import TypedDict

from _mdrv_common import EXIT_ERROR, EXIT_FAIL, EXIT_OK, resolve_repo_root


class BucketMetrics(TypedDict):
    """Coverage counters and percentages for one bucket."""

    line_pct: float
    branch_pct: float
    line_covered: int
    line_total: int
    branch_covered: int
    branch_total: int


class CoverageSummary(TypedDict):
    """Structured gcovr aggregation across portable, port, and modules."""

    portable: BucketMetrics
    port: BucketMetrics
    modules: dict[str, BucketMetrics]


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


def _to_bucket(raw: dict[str, int]) -> BucketMetrics:
    return {
        "line_pct": _pct(raw["line_covered"], raw["line_total"]),
        "branch_pct": _pct(raw["branch_covered"], raw["branch_total"]),
        "line_covered": raw["line_covered"],
        "line_total": raw["line_total"],
        "branch_covered": raw["branch_covered"],
        "branch_total": raw["branch_total"],
    }


def summarize_gcovr(summary_data: Mapping[str, object]) -> CoverageSummary:
    """Compute portable and port aggregate metrics from `gcovr --json-summary`."""
    files = summary_data.get("files", [])
    if not isinstance(files, list):
        raise ValueError("gcovr summary JSON missing 'files' list")

    buckets: dict[str, dict[str, int]] = {}
    port_totals = {"line_covered": 0, "line_total": 0, "branch_covered": 0, "branch_total": 0}
    portable_totals = {"line_covered": 0, "line_total": 0, "branch_covered": 0, "branch_total": 0}

    for entry in files:
        if not isinstance(entry, dict):
            continue
        fname = str(entry.get("filename", ""))
        classified = _classify_module(fname)
        if classified is None:
            continue
        scope, mod = classified
        lc = int(entry.get("line_covered", 0))
        lt = int(entry.get("line_total", 0))
        bc = int(entry.get("branch_covered", 0))
        bt = int(entry.get("branch_total", 0))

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

    return {
        "portable": _to_bucket(portable_totals),
        "port": _to_bucket(port_totals),
        "modules": {mod: _to_bucket(v) for mod, v in sorted(buckets.items())},
    }


def evaluate_coverage(
    summary: CoverageSummary,
    thresholds: Mapping[str, object],
    baseline: Mapping[str, object],
    phase: str,
) -> tuple[int, list[str]]:
    """Evaluate phase floor and ratchet regression constraints."""
    cov_cfg = thresholds.get("coverage", {})
    if not isinstance(cov_cfg, dict):
        return EXIT_ERROR, ["Invalid coverage thresholds config"]
    phases = cov_cfg.get("phases", {})
    if not isinstance(phases, dict) or phase not in phases:
        return EXIT_ERROR, [f"Unknown phase '{phase}' in quality-thresholds.json"]

    phase_cfg = phases[phase]
    if not isinstance(phase_cfg, dict):
        return EXIT_ERROR, [f"Invalid phase config for '{phase}'"]

    min_line = float(phase_cfg.get("min_line_pct", 0.0))
    min_branch = float(phase_cfg.get("min_branch_pct", 0.0))
    max_drop = float(cov_cfg.get("ratchet_max_drop_pct", 0.2))

    portable = summary["portable"]
    line_total = portable["line_total"]
    line_pct = portable["line_pct"]
    branch_pct = portable["branch_pct"]

    failures: list[str] = []
    if phase != "P0" and line_total == 0:
        failures.append(f"Phase {phase} requires portable C coverage, but line_total=0")
    if line_pct < min_line:
        failures.append(
            f"Portable line coverage {line_pct:.2f}% < {phase} floor {min_line:.2f}%"
        )
    if branch_pct < min_branch:
        failures.append(
            f"Portable branch coverage {branch_pct:.2f}% < {phase} floor {min_branch:.2f}%"
        )

    base_overall = baseline.get("overall", {})
    if isinstance(base_overall, dict):
        base_line = float(base_overall.get("line_pct", 0.0))
        base_branch = float(base_overall.get("branch_pct", 0.0))
        if line_pct + max_drop < base_line:
            failures.append(
                f"Coverage ratchet regression: line {line_pct:.2f}% dropped > "
                f"{max_drop:.2f}% below baseline {base_line:.2f}%"
            )
        if branch_pct + max_drop < base_branch and min_branch > 0.0:
            failures.append(
                f"Coverage ratchet regression: branch {branch_pct:.2f}% dropped > "
                f"{max_drop:.2f}% below baseline {base_branch:.2f}%"
            )

    base_mods = baseline.get("modules", {})
    cur_mods = summary["modules"]
    if isinstance(base_mods, dict):
        for mod, b_vals in base_mods.items():
            if mod not in cur_mods or not isinstance(b_vals, dict):
                continue
            cur_line = cur_mods[mod]["line_pct"]
            base_mod_line = float(b_vals.get("line_pct", 0.0))
            if cur_line + max_drop < base_mod_line:
                failures.append(
                    f"Module '{mod}' line coverage {cur_line:.2f}% dropped > "
                    f"{max_drop:.2f}% below baseline {base_mod_line:.2f}%"
                )

    return (EXIT_FAIL if failures else EXIT_OK), failures


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint."""
    parser = argparse.ArgumentParser(description="Check gcovr summary against floors and ratchet.")
    parser.add_argument("--root", type=Path, default=None, help="Repository root override")
    parser.add_argument("--summary", type=Path, required=True, help="gcovr --json-summary file")
    parser.add_argument("--phase", default=None, help="Override phase (P0|P1|P2|P3|P4)")
    parser.add_argument("--json", action="store_true", help="Emit JSON output")
    args = parser.parse_args(argv)

    root = resolve_repo_root(args.root)
    thresh_path = root / "ci" / "quality-thresholds.json"
    base_path = root / "ci" / "coverage-baseline.json"
    if not args.summary.is_file() or not thresh_path.is_file() or not base_path.is_file():
        print("error: missing summary, thresholds, or baseline JSON file", file=sys.stderr)
        return EXIT_ERROR

    summary_raw = json.loads(args.summary.read_text(encoding="utf-8"))
    thresholds = json.loads(thresh_path.read_text(encoding="utf-8"))
    baseline = json.loads(base_path.read_text(encoding="utf-8"))

    phase = args.phase or str(baseline.get("phase", "P0"))
    summary = summarize_gcovr(summary_raw)
    code, failures = evaluate_coverage(summary, thresholds, baseline, phase)

    if args.json:
        print(
            json.dumps(
                {"exit_code": code, "phase": phase, "summary": summary, "failures": failures},
                indent=2,
            )
        )
    else:
        p = summary["portable"]
        print(
            f"Portable coverage ({phase}): line={p['line_pct']}% branch={p['branch_pct']}%"
        )
        for f in failures:
            print(f"FAIL: {f}")
    return code


if __name__ == "__main__":
    raise SystemExit(main())
