"""Unit tests for tools/collect_gcov.py and timing-math branch gating."""

from __future__ import annotations

import json
from pathlib import Path

from collect_gcov import merge_gcov_documents, parse_gcov_json_stream
from coverage_check import evaluate_coverage, summarize_gcovr


def test_merge_gcov_deduplicates_header_lines_and_branches(tmp_path: Path) -> None:
    (tmp_path / "src" / "core").mkdir(parents=True)
    (tmp_path / "src" / "core" / "timeout.h").write_text("", encoding="utf-8")
    (tmp_path / "tests").mkdir(parents=True)
    (tmp_path / "tests" / "t.c").write_text("", encoding="utf-8")

    doc_a = {
        "current_working_directory": str(tmp_path),
        "files": [
            {
                "file": "src/core/timeout.h",
                "lines": [
                    {
                        "line_number": 55,
                        "function_name": "mdrv_timeout_remaining",
                        "count": 2,
                        "branches": [
                            {"count": 2, "fallthrough": True, "throw": False},
                            {"count": 0, "fallthrough": False, "throw": False},
                        ],
                    }
                ],
            },
            {
                "file": "tests/t.c",
                "lines": [{"line_number": 1, "function_name": "main", "count": 1, "branches": []}],
            },
        ],
    }
    doc_b = {
        "current_working_directory": str(tmp_path),
        "files": [
            {
                "file": "src/core/timeout.h",
                "lines": [
                    {
                        "line_number": 55,
                        "function_name": "mdrv_timeout_remaining",
                        "count": 1,
                        "branches": [
                            {"count": 0, "fallthrough": True, "throw": False},
                            {"count": 1, "fallthrough": False, "throw": False},
                        ],
                    }
                ],
            }
        ],
    }
    stream = json.dumps(doc_a) + "\n" + json.dumps(doc_b)
    docs = parse_gcov_json_stream(stream)
    assert len(docs) == 2

    merged = merge_gcov_documents(docs, tmp_path)
    assert len(merged["files"]) == 1
    f = merged["files"][0]
    assert f["filename"] == "src/core/timeout.h"
    assert f["line_covered"] == 1
    assert f["line_total"] == 1
    assert f["branch_covered"] == 2
    assert f["branch_total"] == 2
    assert len(merged["functions"]) == 1
    assert merged["functions"][0]["name"] == "mdrv_timeout_remaining"


def test_coverage_check_enforces_timing_math_100_pct_branches(fake_repo: Path) -> None:
    thresholds = json.loads((fake_repo / "ci" / "quality-thresholds.json").read_text("utf-8"))
    baseline = {"phase": "P1", "overall": {"line_pct": 80.0, "branch_pct": 0.0}, "modules": {}}

    raw_fail = {
        "files": [
            {
                "filename": "src/uart/uart.c",
                "line_covered": 90,
                "line_total": 100,
                "branch_covered": 10,
                "branch_total": 12,
            }
        ],
        "functions": [
            {
                "name": "uart_compute_brr",
                "filename": "src/uart/uart.c",
                "line_covered": 10,
                "line_total": 10,
                "branch_covered": 7,
                "branch_total": 8,
            }
        ],
    }
    rc_fail, failures = evaluate_coverage(summarize_gcovr(raw_fail), thresholds, baseline, "P1")
    assert rc_fail == 1
    assert any("uart_compute_brr" in msg for msg in failures)

    raw_pass = dict(raw_fail)
    raw_pass["functions"] = [
        {
            "name": "uart_compute_brr",
            "filename": "src/uart/uart.c",
            "line_covered": 10,
            "line_total": 10,
            "branch_covered": 8,
            "branch_total": 8,
        }
    ]
    rc_pass, failures_pass = evaluate_coverage(
        summarize_gcovr(raw_pass), thresholds, baseline, "P1"
    )
    assert rc_pass == 0
    assert failures_pass == []
