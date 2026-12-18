"""Unit tests for check_docs_links, run_clang_tidy, and quality_gate."""

from __future__ import annotations

import json
from pathlib import Path

from check_docs_links import check_docs_links
from quality_gate import build_steps
from quality_gate import main as qgate_main
from run_clang_tidy import select_target_files


def test_check_docs_links_valid_and_broken(fake_repo: Path) -> None:
    (fake_repo / "docs" / "target.md").write_text("# Target Heading\n", encoding="utf-8")
    (fake_repo / "docs" / "index.md").write_text(
        "[good](target.md#target-heading)\n",
        encoding="utf-8",
    )
    assert check_docs_links(fake_repo) == []

    (fake_repo / "docs" / "broken.md").write_text(
        "[missing](nonexistent.md)\n[bad_anchor](target.md#nope)\n",
        encoding="utf-8",
    )
    findings = check_docs_links(fake_repo)
    rules = {f.rule for f in findings}
    assert "docs-broken-link" in rules
    assert "docs-broken-anchor" in rules


def test_run_clang_tidy_filters_third_party_and_tests(fake_repo: Path) -> None:
    (fake_repo / "third_party" / "cmsis").mkdir(parents=True)
    tp = fake_repo / "third_party" / "cmsis" / "vendor.c"
    tp.write_text("int v(void) { return 0; }\n", encoding="utf-8")
    src = fake_repo / "src" / "core" / "core.c"
    src.write_text("int c(void) { return 0; }\n", encoding="utf-8")
    tst = fake_repo / "tests" / "t.c"
    tst.write_text("int t(void) { return 0; }\n", encoding="utf-8")

    db = fake_repo / "compile_commands.json"
    db.write_text(
        json.dumps(
            [
                {"directory": str(fake_repo), "file": str(tp)},
                {"directory": str(fake_repo), "file": str(src)},
                {"directory": str(fake_repo), "file": str(tst)},
            ]
        ),
        encoding="utf-8",
    )
    selected = select_target_files(db, fake_repo, include_tests=False)
    assert [p.resolve() for p in selected] == [src.resolve()]


def test_quality_gate_list_mode() -> None:
    real_root = Path(__file__).resolve().parents[3]
    steps = build_steps(real_root, "ci")
    assert any(s.name == "build-bluepill-debug" for s in steps)
    assert qgate_main(["--root", str(real_root), "--list", "--fast"]) == 0
