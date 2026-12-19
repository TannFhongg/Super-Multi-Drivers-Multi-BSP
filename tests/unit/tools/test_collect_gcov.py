"""Unit tests for tools/collect_gcov.py and timing-math branch gating."""

from __future__ import annotations

import json
from pathlib import Path

import pytest
from collect_gcov import merge_gcov_documents, parse_gcov_json_stream
from coverage_check import evaluate_coverage, summarize_gcovr
from coverage_check import main as coverage_main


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


def test_coverage_check_rejects_missing_empty_nomatch_and_port_only_functions(
    fake_repo: Path,
) -> None:
    thresholds = json.loads((fake_repo / "ci" / "quality-thresholds.json").read_text("utf-8"))
    baseline = {"phase": "P1", "overall": {"line_pct": 80.0, "branch_pct": 0.0}, "modules": {}}

    # Coordinator repro: aggregate 99.9% branches with uart_baud 1/2 fails,
    # AND deleting "functions" (files-only summary) must ALSO fail.
    with_bad_baud = {
        "files": [
            {
                "filename": "src/uart/uart.c",
                "line_covered": 999,
                "line_total": 1000,
                "branch_covered": 999,
                "branch_total": 1000,
            }
        ],
        "functions": [
            {
                "name": "uart_baud",
                "filename": "src/uart/uart.c",
                "line_covered": 10,
                "line_total": 10,
                "branch_covered": 1,
                "branch_total": 2,
            }
        ],
    }
    rc_bad, fails_bad = evaluate_coverage(
        summarize_gcovr(with_bad_baud), thresholds, baseline, "P1"
    )
    assert rc_bad == 1
    assert any("uart_baud" in msg and "1/2" in msg for msg in fails_bad)

    files_only = {"files": with_bad_baud["files"]}
    rc_missing, fails_missing = evaluate_coverage(
        summarize_gcovr(files_only), thresholds, baseline, "P1"
    )
    assert rc_missing == 1
    assert any("functions" in msg for msg in fails_missing)

    empty_funcs = {"files": with_bad_baud["files"], "functions": []}
    rc_empty, fails_empty = evaluate_coverage(
        summarize_gcovr(empty_funcs), thresholds, baseline, "P1"
    )
    assert rc_empty == 1
    assert any("non-empty" in msg for msg in fails_empty)

    no_match = {
        "files": [
            {
                "filename": "src/core/ringbuf.c",
                "line_covered": 90,
                "line_total": 100,
                "branch_covered": 10,
                "branch_total": 10,
            }
        ],
        "functions": [
            {
                "name": "mdrv_ringbuf_push",
                "filename": "src/core/ringbuf.c",
                "line_covered": 10,
                "line_total": 10,
                "branch_covered": 4,
                "branch_total": 4,
            }
        ],
    }
    rc_nomatch, fails_nomatch = evaluate_coverage(
        summarize_gcovr(no_match), thresholds, baseline, "P1"
    )
    assert rc_nomatch == 1
    assert any("branch_total > 0" in msg for msg in fails_nomatch)

    zero_branch_timing = {
        "files": [
            {
                "filename": "src/core/timeout.h",
                "line_covered": 90,
                "line_total": 100,
                "branch_covered": 0,
                "branch_total": 0,
            }
        ],
        "functions": [
            {
                "name": "mdrv_timeout_start",
                "filename": "src/core/timeout.h",
                "line_covered": 2,
                "line_total": 2,
                "branch_covered": 0,
                "branch_total": 0,
            }
        ],
    }
    rc_zero, fails_zero = evaluate_coverage(
        summarize_gcovr(zero_branch_timing), thresholds, baseline, "P1"
    )
    assert rc_zero == 1
    assert any("branch_total > 0" in msg for msg in fails_zero)

    port_only = {
        "files": [
            {
                "filename": "src/core/ringbuf.c",
                "line_covered": 90,
                "line_total": 100,
                "branch_covered": 10,
                "branch_total": 10,
            },
            {
                "filename": "src/port/f1/uart_v1.c",
                "line_covered": 10,
                "line_total": 10,
                "branch_covered": 4,
                "branch_total": 4,
            },
        ],
        "functions": [
            {
                "name": "uart_baud",
                "filename": "src/port/f1/uart_v1.c",
                "line_covered": 10,
                "line_total": 10,
                "branch_covered": 4,
                "branch_total": 4,
            }
        ],
    }
    rc_port, fails_port = evaluate_coverage(summarize_gcovr(port_only), thresholds, baseline, "P1")
    assert rc_port == 1
    assert any("portable" in msg for msg in fails_port)


def test_coverage_check_exact_counts_and_timeout_uart_presence(fake_repo: Path) -> None:
    thresholds = json.loads((fake_repo / "ci" / "quality-thresholds.json").read_text("utf-8"))
    baseline = {"phase": "P1", "overall": {"line_pct": 0.0, "branch_pct": 0.0}, "modules": {}}

    # 99999/100000 rounds to 100.00% under 2-decimal rounding, but must still fail exact check.
    rounded_100 = {
        "files": [
            {
                "filename": "src/uart/uart.c",
                "line_covered": 75000,
                "line_total": 100000,
                "branch_covered": 99999,
                "branch_total": 100000,
            }
        ],
        "functions": [
            {
                "name": "uart_baud",
                "filename": "src/uart/uart.c",
                "line_covered": 100,
                "line_total": 100,
                "branch_covered": 99999,
                "branch_total": 100000,
            }
        ],
    }
    rc_round, fails_round = evaluate_coverage(
        summarize_gcovr(rounded_100), thresholds, baseline, "P1"
    )
    assert rc_round == 1
    assert any("99999/100000" in msg for msg in fails_round)

    # 74999/100000 rounds to 75.00% but is strictly below 75.0% floor.
    rounded_floor = {
        "files": [
            {
                "filename": "src/core/timeout.h",
                "line_covered": 74999,
                "line_total": 100000,
                "branch_covered": 2,
                "branch_total": 2,
            }
        ],
        "functions": [
            {
                "name": "mdrv_timeout_remaining",
                "filename": "src/core/timeout.h",
                "line_covered": 5,
                "line_total": 5,
                "branch_covered": 2,
                "branch_total": 2,
            }
        ],
    }
    rc_floor, fails_floor = evaluate_coverage(
        summarize_gcovr(rounded_floor), thresholds, baseline, "P1"
    )
    assert rc_floor == 1
    assert any("74999/100000" in msg for msg in fails_floor)

    # src/uart/ present without UART math evidence must fail even if timeout passes.
    timeout_ok_no_uart = {
        "files": [
            {
                "filename": "src/core/timeout.h",
                "line_covered": 9,
                "line_total": 9,
                "branch_covered": 2,
                "branch_total": 2,
            },
            {
                "filename": "src/uart/uart.c",
                "line_covered": 90,
                "line_total": 100,
                "branch_covered": 10,
                "branch_total": 10,
            },
        ],
        "functions": [
            {
                "name": "mdrv_timeout_remaining",
                "filename": "src/core/timeout.h",
                "line_covered": 5,
                "line_total": 5,
                "branch_covered": 2,
                "branch_total": 2,
            }
        ],
    }
    rc_nouart, fails_nouart = evaluate_coverage(
        summarize_gcovr(timeout_ok_no_uart), thresholds, baseline, "P1"
    )
    assert rc_nouart == 1
    assert any("UART timing/baud math" in msg for msg in fails_nouart)

    # src/core/timeout.h present without timeout evidence must fail even if UART math passes.
    uart_ok_no_timeout = {
        "files": timeout_ok_no_uart["files"],
        "functions": [
            {
                "name": "uart_compute_brr",
                "filename": "src/uart/uart.c",
                "line_covered": 10,
                "line_total": 10,
                "branch_covered": 4,
                "branch_total": 4,
            }
        ],
    }
    rc_notimeout, fails_notimeout = evaluate_coverage(
        summarize_gcovr(uart_ok_no_timeout), thresholds, baseline, "P1"
    )
    assert rc_notimeout == 1
    assert any("timeout branch evidence" in msg for msg in fails_notimeout)


def _file_rec(fname: str, lc: int | bool, lt: int, bc: int, bt: int) -> dict[str, object]:
    return {
        "filename": fname,
        "line_covered": lc,
        "line_total": lt,
        "branch_covered": bc,
        "branch_total": bt,
    }


def _func_rec(name: str, fname: str, lc: int, lt: int, bc: int, bt: int) -> dict[str, object]:
    return {
        "name": name,
        "filename": fname,
        "line_covered": lc,
        "line_total": lt,
        "branch_covered": bc,
        "branch_total": bt,
    }


@pytest.mark.parametrize(
    "payload",
    [
        {},
        {"files": "not-a-list"},
        {"files": [123]},
        {"files": [_file_rec("", 0, 0, 0, 0)]},
        {"files": [_file_rec("src/core/a.c", True, 1, 0, 0)]},
        {"files": [_file_rec("src/core/a.c", -1, 1, 0, 0)]},
        {"files": [_file_rec("src/core/a.c", 2, 1, 0, 0)]},
        {"files": [], "functions": None},
        {"files": [], "functions": {}},
        {"files": [], "functions": ["bad"]},
        {
            "files": [],
            "functions": [_func_rec("mdrv_timeout_remaining", "src/core/timeout.h", 1, 1, 1, 1)],
        },
        {
            "files": [_file_rec("src/core/timeout.h", 1, 1, 0, 0)],
            "functions": [_func_rec("mdrv_timeout_remaining", "src/core/timeout.h", 1, 1, 2, 2)],
        },
        {
            "files": [_file_rec("src/core/timeout.h", 5, 5, 2, 2)],
            "functions": [
                _func_rec("mdrv_timeout_remaining", "src/core/timeout.h", 2, 2, 1, 1),
                _func_rec("mdrv_timeout_remaining", "src/core/timeout.h", 2, 2, 1, 1),
            ],
        },
    ],
)
def test_summarize_gcovr_rejects_malformed_inputs(payload: dict[str, object]) -> None:
    with pytest.raises(ValueError):
        summarize_gcovr(payload)


def test_coverage_check_cli_rejects_invalid_json_and_missing_repo_timeout(
    fake_repo: Path, tmp_path: Path
) -> None:
    bad_json = tmp_path / "bad.json"
    bad_json.write_text("{not valid json", encoding="utf-8")
    assert coverage_main(["--root", str(fake_repo), "--summary", str(bad_json)]) == 2

    bad_root = tmp_path / "list.json"
    bad_root.write_text("[]", encoding="utf-8")
    assert coverage_main(["--root", str(fake_repo), "--summary", str(bad_root)]) == 2

    bad_regex = tmp_path / "ok.json"
    bad_regex.write_text(
        json.dumps({"files": [], "functions": []}),
        encoding="utf-8",
    )
    assert (
        coverage_main(
            ["--root", str(fake_repo), "--summary", str(bad_regex), "--timing-pattern", "["]
        )
        == 2
    )

    (fake_repo / "src" / "core").mkdir(parents=True, exist_ok=True)
    (fake_repo / "src" / "core" / "timeout.h").write_text("", encoding="utf-8")
    missing_timeout = tmp_path / "no-timeout.json"
    missing_timeout.write_text(
        json.dumps(
            {
                "files": [
                    {
                        "filename": "src/uart/uart.c",
                        "line_covered": 90,
                        "line_total": 100,
                        "branch_covered": 4,
                        "branch_total": 4,
                    }
                ],
                "functions": [
                    {
                        "name": "uart_compute_brr",
                        "filename": "src/uart/uart.c",
                        "line_covered": 10,
                        "line_total": 10,
                        "branch_covered": 4,
                        "branch_total": 4,
                    }
                ],
            }
        ),
        encoding="utf-8",
    )
    assert (
        coverage_main(
            ["--root", str(fake_repo), "--summary", str(missing_timeout), "--phase", "P1"]
        )
        == 1
    )


def test_ci_workflow_gates_on_function_aware_coverage_summary() -> None:
    repo_root = Path(__file__).resolve().parents[3]
    wf_text = (repo_root / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")
    marker = "- name: Collect and gate coverage"
    assert marker in wf_text
    section = wf_text.split(marker, maxsplit=1)[1].split("- name:", maxsplit=1)[0]
    assert "--json-summary reports/coverage/summary.json" in section
    assert "--xml reports/coverage/coverage.xml" in section
    assert "--html-details reports/coverage/index.html" in section
    assert "--print-summary" in section
    assert "tools/collect_gcov.py" in section
    assert "--output reports/coverage/function-summary.json" in section
    assert "tools/coverage_check.py" in section
    assert "--summary reports/coverage/function-summary.json" in section
    assert "coverage_check.py --summary reports/coverage/summary.json" not in section
