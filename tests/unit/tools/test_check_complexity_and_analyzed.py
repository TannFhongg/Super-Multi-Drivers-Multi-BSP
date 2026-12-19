"""Unit tests for tools/check_complexity.py and tools/check_analyzed_files.py."""

from __future__ import annotations

import json
from pathlib import Path

from check_analyzed_files import check_analyzed_files
from check_complexity import check_complexity


def test_complexity_passes_simple_function(fake_repo: Path) -> None:
    (fake_repo / "src" / "core" / "ok.c").write_text(
        "int add_u32(int a, int b) {\n"
        "    if (a > 0) {\n"
        "        return a + b;\n"
        "    }\n"
        "    return b;\n"
        "}\n",
        encoding="utf-8",
    )
    code, metrics, violations = check_complexity(fake_repo, backend="builtin")
    assert code == 0
    assert len(metrics) == 1
    assert violations == []


def test_complexity_catches_ccn_params_nesting_and_file_len(fake_repo: Path) -> None:
    (fake_repo / "src" / "uart" / "complex.c").write_text(
        "int bad_fn(int a, int b, int c, int d, int e, int f) {\n"
        "    if (a) {\n"
        "        if (b) {\n"
        "            if (c) {\n"
        "                if (d) {\n"
        "                    return e + f;\n"
        "                }\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "    if (a && b && c && d && e && f) { return 1; }\n"
        "    if (a || b || c || d) { return 2; }\n"
        "    return 0;\n"
        "}\n",
        encoding="utf-8",
    )
    code, _, violations = check_complexity(fake_repo, backend="builtin")
    assert code == 1
    rules = {v.rule for v in violations}
    assert "max-parameters" in rules
    assert "max-nesting-depth" in rules
    assert "max-ccn" in rules


def test_analyzed_files_detects_missing_and_present_sources(fake_repo: Path) -> None:
    c1 = fake_repo / "src" / "core" / "a.c"
    c2 = fake_repo / "boards" / "bluepill" / "b.c"
    c1.write_text("int a(void) { return 0; }\n", encoding="utf-8")
    c2.write_text("int b(void) { return 0; }\n", encoding="utf-8")

    db1 = fake_repo / "db1.json"
    db1.write_text(
        json.dumps([{"directory": str(fake_repo), "file": "src/core/a.c"}]),
        encoding="utf-8",
    )
    code_miss, missing, total = check_analyzed_files(fake_repo, [db1])
    assert code_miss == 1
    assert total == 2
    assert missing == ["boards/bluepill/b.c"]

    db2 = fake_repo / "db2.json"
    db2.write_text(
        json.dumps([{"directory": str(fake_repo), "file": str(c2)}]),
        encoding="utf-8",
    )
    code_ok, missing2, _ = check_analyzed_files(fake_repo, [db1, db2])
    assert code_ok == 0
    assert missing2 == []
