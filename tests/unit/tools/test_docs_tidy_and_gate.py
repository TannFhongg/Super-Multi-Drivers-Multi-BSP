"""Unit tests for check_docs_links, run_clang_tidy, and quality_gate."""

from __future__ import annotations

import json
import subprocess
from collections.abc import Sequence
from pathlib import Path

import pytest
from _mdrv_common import EXIT_ERROR, EXIT_FAIL, EXIT_OK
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


def test_quality_gate_host_test_fast_lists_and_enforces_ctest(
    fake_repo: Path,
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    real_root = Path(__file__).resolve().parents[3]
    steps_ci = build_steps(real_root, "ci")
    assert any(s.name == "build-bluepill-debug" for s in steps_ci)
    assert qgate_main(["--root", str(real_root), "--list", "--fast"]) == EXIT_OK

    # host-test --fast MUST list cmake configure, build, and ctest
    fast_host_steps = [s for s in build_steps(real_root, "host-test") if s.fast]
    names = [s.name for s in fast_host_steps]
    assert "cmake-host-configure" in names
    assert "cmake-host-build" in names
    assert "ctest-host" in names
    assert "negative-compile" in names
    neg_step = next(s for s in fast_host_steps if s.name == "negative-compile")
    assert "--pre-skeleton" not in neg_step.cmd

    # Without CMakeLists.txt / CMakePresets.json, host-test --fast MUST NOT return 0
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast"]) == EXIT_ERROR
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test"]) == EXIT_ERROR

    # With skeleton files present, host-test --fast runs CMake & CTest and propagates fail
    (fake_repo / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\n", "utf-8")
    (fake_repo / "CMakePresets.json").write_text("{}\n", "utf-8")

    executed: list[tuple[str, ...]] = []

    def fake_run_fail(
        cmd: Sequence[str],
        cwd: Path | None = None,
        timeout_s: int = 300,
    ) -> subprocess.CompletedProcess[str]:
        executed.append(tuple(cmd))
        rc = 1 if list(cmd[:2]) == ["ctest", "--preset"] else 0
        return subprocess.CompletedProcess(list(cmd), rc, "", "ctest failed" if rc else "")

    monkeypatch.setattr("quality_gate.run_cmd", fake_run_fail)
    rc_fail = qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast", "--json"])
    assert rc_fail == EXIT_FAIL
    assert any(c[:3] == ("cmake", "--preset", "host-test") for c in executed)
    assert any(c[:3] == ("cmake", "--build", "--preset") for c in executed)
    assert any(c[:3] == ("ctest", "--preset", "host-test") for c in executed)

    def fake_run_ok(
        cmd: Sequence[str],
        cwd: Path | None = None,
        timeout_s: int = 300,
    ) -> subprocess.CompletedProcess[str]:
        return subprocess.CompletedProcess(list(cmd), 0, "ok", "")

    monkeypatch.setattr("quality_gate.run_cmd", fake_run_ok)
    rc_ok = qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast", "--json"])
    assert rc_ok == EXIT_OK
