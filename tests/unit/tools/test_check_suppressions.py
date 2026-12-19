"""Unit tests for tools/check_suppressions.py."""

from __future__ import annotations

from pathlib import Path

from check_suppressions import check_suppressions, main


def test_valid_suppressions_pass_and_count(fake_repo: Path) -> None:
    (fake_repo / "src" / "uart" / "ok.c").write_text(
        "int x = 1; // NOLINT(bugprone-branch-clone): HW errata wait — ADR-0003\n"
        "// cppcheck-suppress unusedFunction // public hook — ISSUE-42\n"
        "void hook(void) {}\n",
        encoding="utf-8",
    )
    findings, counts = check_suppressions(fake_repo)
    assert findings == []
    assert counts["src/uart/ok.c"] == 2
    assert main(["--root", str(fake_repo)]) == 0


def test_invalid_nolint_block_and_wno_fail(fake_repo: Path) -> None:
    (fake_repo / "src" / "uart" / "bad.c").write_text(
        "// NOLINTBEGIN\n"
        "int a = 0; // NOLINT\n"
        "int b = 0; // NOLINT(bugprone-*): lazy — ADR-0001\n"
        "#pragma GCC diagnostic ignored \"-Wshadow\"\n"
        "// cppcheck-suppress *\n",
        encoding="utf-8",
    )
    (fake_repo / "cmake").mkdir(exist_ok=True)
    (fake_repo / "cmake" / "bad.cmake").write_text(
        "add_compile_options(-Wno-conversion)\n",
        encoding="utf-8",
    )
    findings, _ = check_suppressions(fake_repo)
    rules = {f.rule for f in findings}
    assert "suppression-block-disable" in rules
    assert "suppression-invalid-nolint" in rules
    assert "suppression-wildcard-nolint" in rules
    assert "suppression-pragma-no-adr" in rules
    assert "suppression-invalid-cppcheck" in rules
    assert "suppression-wno-no-adr" in rules
    assert main(["--root", str(fake_repo)]) == 1
