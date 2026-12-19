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
from run_clang_tidy import select_target_files, select_target_files_multi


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


def test_quality_gate_host_test_runs_configured_ctest_and_rejects_stale_or_zero(
    fake_repo: Path,
    tmp_path: Path,
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    real_root = Path(__file__).resolve().parents[3]
    steps_ci = build_steps(real_root, "ci")
    assert any(s.name == "build-bluepill-debug" for s in steps_ci)
    assert qgate_main(["--root", str(real_root), "--list", "--fast"]) == EXIT_OK

    # host-test --fast runs configured CMake+CTest and MUST NOT run standalone
    # negative-compile/headers before configure
    fast_host_steps = [s for s in build_steps(real_root, "host-test") if s.fast]
    names = [s.name for s in fast_host_steps]
    assert "negative-compile" not in names
    assert "headers" not in names
    assert names.index("cmake-host-configure") < names.index("cmake-host-build")
    assert names.index("cmake-host-build") < names.index("ctest-host")
    ctest_step = next(s for s in fast_host_steps if s.name == "ctest-host")
    assert "--no-tests=error" in ctest_step.cmd

    # Without skeleton, host-test and host-test --fast MUST fail
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast"]) == EXIT_ERROR
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test"]) == EXIT_ERROR

    (fake_repo / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\n", "utf-8")
    (fake_repo / "CMakePresets.json").write_text(
        json.dumps(
            {
                "version": 4,
                "configurePresets": [
                    {"name": "host-test", "binaryDir": "${sourceDir}/build/host-test"}
                ],
            }
        ),
        "utf-8",
    )

    host_build = fake_repo / "build" / "host-test"
    host_build.mkdir(parents=True)

    # Stale CMakeCache.txt pointing to wrong repo root must FAIL
    other_dir = tmp_path / "wrong_repo"
    other_dir.mkdir()
    (host_build / "CMakeCache.txt").write_text(
        f"CMAKE_HOME_DIRECTORY:INTERNAL={other_dir.as_posix()}\n",
        encoding="utf-8",
    )
    monkeypatch.setattr(
        "quality_gate.run_cmd",
        lambda cmd, cwd=None, timeout_s=300: subprocess.CompletedProcess(list(cmd), 0, "ok", ""),
    )
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast"]) == EXIT_ERROR

    # Fix cache home, then verify CTest reporting zero tests fails even if exit code was 0
    (host_build / "CMakeCache.txt").write_text(
        f"CMAKE_HOME_DIRECTORY:INTERNAL={fake_repo.resolve().as_posix()}\n",
        encoding="utf-8",
    )

    def fake_zero_tests(
        cmd: Sequence[str],
        cwd: Path | None = None,
        timeout_s: int = 300,
    ) -> subprocess.CompletedProcess[str]:
        out = "No tests were found!!!" if list(cmd[:2]) == ["ctest", "--preset"] else "ok"
        return subprocess.CompletedProcess(list(cmd), 0, out, "")

    monkeypatch.setattr("quality_gate.run_cmd", fake_zero_tests)
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast"]) == EXIT_FAIL

    # Propagate real CTest failure and pass when configure + build + non-empty CTest pass
    def fake_ctest_fail(
        cmd: Sequence[str],
        cwd: Path | None = None,
        timeout_s: int = 300,
    ) -> subprocess.CompletedProcess[str]:
        rc = 1 if list(cmd[:2]) == ["ctest", "--preset"] else 0
        return subprocess.CompletedProcess(list(cmd), rc, "1/1 Test #1: neg ... Failed", "")

    monkeypatch.setattr("quality_gate.run_cmd", fake_ctest_fail)
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast"]) == EXIT_FAIL

    def fake_all_ok(
        cmd: Sequence[str],
        cwd: Path | None = None,
        timeout_s: int = 300,
    ) -> subprocess.CompletedProcess[str]:
        out = "4/4 Test #4: static_public_headers ... Passed" if cmd[0] == "ctest" else "ok"
        return subprocess.CompletedProcess(list(cmd), 0, out, "")

    monkeypatch.setattr("quality_gate.run_cmd", fake_all_ok)
    assert qgate_main(["--root", str(fake_repo), "--preset", "host-test", "--fast"]) == EXIT_OK


def test_run_clang_tidy_multi_db_deduplicates_and_tracks_owner(fake_repo: Path) -> None:
    core_c = fake_repo / "src" / "core" / "ringbuf.c"
    bp_c = fake_repo / "boards" / "bluepill" / "board.c"
    core_c.write_text("int rb(void) { return 0; }\n", encoding="utf-8")
    bp_c.write_text("int bp(void) { return 0; }\n", encoding="utf-8")

    db_host = fake_repo / "b-host" / "compile_commands.json"
    db_bp = fake_repo / "b-bp" / "compile_commands.json"
    db_host.parent.mkdir()
    db_bp.parent.mkdir()
    db_host.write_text(json.dumps([{"directory": str(fake_repo), "file": str(core_c)}]), "utf-8")
    db_bp.write_text(
        json.dumps(
            [
                {"directory": str(fake_repo), "file": str(core_c)},
                {"directory": str(fake_repo), "file": str(bp_c)},
            ]
        ),
        "utf-8",
    )
    selected = select_target_files_multi([db_host, db_bp], fake_repo)
    assert [(b.name, p.name) for b, p in selected] == [
        ("b-bp", "board.c"),
        ("b-host", "ringbuf.c"),
    ]


def test_quality_gate_static_analysis_ci_and_p0_generated_caps(fake_repo: Path) -> None:
    real_root = Path(__file__).resolve().parents[3]

    # static-analysis preset must refuse pre-skeleton repo
    assert (
        qgate_main(["--root", str(fake_repo), "--preset", "static-analysis"]) == EXIT_ERROR
    )

    static_steps = build_steps(real_root, "static-analysis")
    static_names = [s.name for s in static_steps]
    for expected in (
        "cmake-build-bluepill-debug",
        "cmake-build-blackpill-debug",
        "cmake-build-h743-debug",
        "cmake-host-configure",
        "analyzed-files",
    ):
        assert expected in static_names
    analyzed_step = next(s for s in static_steps if s.name == "analyzed-files")
    cmd_str = " ".join(analyzed_step.cmd)
    for pname in ("host-test", "bluepill-debug", "blackpill-debug", "h743-debug"):
        assert pname in cmd_str

    ci_steps = build_steps(real_root, "ci")
    ci_names = [s.name for s in ci_steps]
    assert "analyzed-files" in ci_names
    for pname in (
        "bluepill-debug",
        "bluepill-release",
        "blackpill-debug",
        "blackpill-release",
        "h743-debug",
        "h743-release",
    ):
        assert f"check-symbols-{pname}" in ci_names
        assert f"size-report-{pname}" in ci_names

    # p0-tooling auto-discovers generated per-family caps dirs when present on integrated repo
    (fake_repo / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\n", "utf-8")
    (fake_repo / "CMakePresets.json").write_text(
        json.dumps(
            {
                "version": 6,
                "configurePresets": [
                    {"name": "host-test", "binaryDir": "${sourceDir}/build/host-test"}
                ],
            }
        ),
        "utf-8",
    )
    for fam in ("f1", "f4", "h7"):
        caps_p = (
            fake_repo / "build" / "host-test" / "generated" / fam / "include" / "mdrv" / "caps.h"
        )
        caps_p.parent.mkdir(parents=True)
        caps_p.write_text("#ifndef MDRV_CAPS_H\n#define MDRV_CAPS_H\n#endif\n", "utf-8")
    p0_steps = build_steps(fake_repo, "p0-tooling")
    p0_names = [s.name for s in p0_steps]
    assert p0_names[-3:] == ["headers-f1", "headers-f4", "headers-h7"]
    neg_step = next(s for s in p0_steps if s.name == "negative-compile")
    assert "--family-include" in neg_step.cmd
    assert "--pre-skeleton" not in neg_step.cmd
