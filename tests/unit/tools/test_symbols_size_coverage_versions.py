"""Unit tests for check_symbols, size_report, coverage_check, and check_tool_versions."""

from __future__ import annotations

import json
import shutil
import subprocess
from pathlib import Path

import pytest
from _mdrv_common import parse_env_file
from check_symbols import audit_nm_output, check_symbols
from check_tool_versions import check_versions
from coverage_check import evaluate_coverage, summarize_gcovr
from size_report import generate_size_report, parse_size_berkeley, parse_su_files


def test_audit_nm_output_detects_forbidden_and_cross_family() -> None:
    nm_out = (
        "libmdrv.a:uart.c.obj:\n"
        "00000000 T mdrv_uart_init\n"
        "         U malloc\n"
        "         U __aeabi_dadd\n"
        "libmdrv.a:src/port/f4/dma_f4.c.obj: 00000000 T dma_init_f4\n"
    )
    violations = audit_nm_output(nm_out, "libmdrv.a", family="f1")
    rules = {v.rule for v in violations}
    assert "symbol-forbidden" in rules
    assert "symbol-soft-float" in rules
    assert "symbol-cross-family" in rules


def test_arm_nm_integration_when_available(tmp_path: Path) -> None:
    arm_gcc = shutil.which("arm-none-eabi-gcc")
    arm_nm = shutil.which("arm-none-eabi-nm")
    if not arm_gcc or not arm_nm:
        pytest.skip("Missing required ARM tools: arm-none-eabi-gcc / arm-none-eabi-nm")

    clean_c = tmp_path / "clean.c"
    clean_o = tmp_path / "clean.o"
    clean_c.write_text("int mdrv_add(int a, int b) { return a + b; }\n", encoding="utf-8")
    subprocess.run(
        [arm_gcc, "-mcpu=cortex-m3", "-mthumb", "-c", str(clean_c), "-o", str(clean_o)],
        check=True,
    )
    code_ok, v_ok = check_symbols([clean_o], nm_bin=arm_nm, family="f1")
    assert code_ok == 0
    assert v_ok == []

    bad_c = tmp_path / "bad.c"
    bad_o = tmp_path / "bad.o"
    bad_c.write_text(
        "extern void *malloc(unsigned int);\n"
        "void *leak(void) { return malloc(4U); }\n",
        encoding="utf-8",
    )
    subprocess.run(
        [arm_gcc, "-mcpu=cortex-m3", "-mthumb", "-c", str(bad_c), "-o", str(bad_o)],
        check=True,
    )
    code_bad, v_bad = check_symbols([bad_o], nm_bin=arm_nm, family="f1")
    assert code_bad == 1
    assert any(v.symbol == "malloc" for v in v_bad)


def test_size_report_parses_berkeley_and_su(fake_repo: Path) -> None:
    elves = parse_size_berkeley(
        "   text    data     bss     dec     hex filename\n"
        "   1024      16     256    1296     510 build/app.elf\n"
    )
    assert len(elves) == 1
    assert elves[0].flash_bytes == 1040
    assert elves[0].ram_bytes == 272

    bdir = fake_repo / "build-bluepill"
    bdir.mkdir()
    su_file = bdir / "uart.c.su"
    su_file.write_text("src/uart/uart.c:10:5:mdrv_uart_init\t64\tstatic\n", encoding="utf-8")
    parsed_su = parse_su_files([su_file], fake_repo)
    assert len(parsed_su) == 1
    assert parsed_su[0].bytes == 64

    code, report, md = generate_size_report(fake_repo, bdir, board="bluepill", build_type="Debug")
    assert code == 0
    assert report["su_file_count"] == 1
    assert "mdrv_uart_init" in md

    # Dynamic stack allocation must fail
    (bdir / "bad.c.su").write_text("src/uart/bad.c:3:5:bad\t32\tdynamic\n", encoding="utf-8")
    code_fail, _, _ = generate_size_report(fake_repo, bdir, board="bluepill", build_type="Debug")
    assert code_fail == 1


def test_coverage_check_floor_and_ratchet(fake_repo: Path) -> None:
    thresholds = json.loads((fake_repo / "ci" / "quality-thresholds.json").read_text("utf-8"))
    baseline = {
        "phase": "P1",
        "overall": {"line_pct": 80.0, "branch_pct": 50.0},
        "modules": {"uart": {"line_pct": 80.0, "branch_pct": 50.0}},
    }
    raw_ok = {
        "files": [
            {
                "filename": "src/uart/uart.c",
                "line_covered": 80,
                "line_total": 100,
                "branch_covered": 20,
                "branch_total": 40,
            },
            {
                "filename": "src/port/f1/uart_v1.c",
                "line_covered": 10,
                "line_total": 100,
                "branch_covered": 0,
                "branch_total": 20,
            },
        ]
    }
    sum_ok = summarize_gcovr(raw_ok)
    code_ok, failures_ok = evaluate_coverage(sum_ok, thresholds, baseline, "P1")
    assert code_ok == 0
    assert failures_ok == []

    # Drop portable coverage below P1 floor and baseline
    raw_low = {
        "files": [
            {
                "filename": "src/uart/uart.c",
                "line_covered": 70,
                "line_total": 100,
                "branch_covered": 10,
                "branch_total": 40,
            }
        ]
    }
    sum_low = summarize_gcovr(raw_low)
    code_fail, failures_fail = evaluate_coverage(sum_low, thresholds, baseline, "P1")
    assert code_fail == 1
    assert len(failures_fail) >= 2


def test_check_versions_detects_drift(fake_repo: Path) -> None:
    env = parse_env_file(fake_repo / "ci" / "toolchain-versions.env")
    fake_outputs: dict[str, str | None] = {
        "python": "Python 3.12.2",
        "cmake": "cmake version 3.24.0",  # Below CMAKE_MIN_VERSION=3.25.0
        "ninja": "1.12.1",
        "arm-none-eabi-gcc": "arm-none-eabi-gcc 15.2.1",
        "gcc": "gcc (Ubuntu) 13.3.0",
        "clang": None,
        "clang-tidy": None,
        "clang-format": None,
        "cppcheck": None,
        "doxygen": None,
        "pytest": f"pytest {env['PYTEST_VERSION']}",
        "ruff": f"ruff {env['RUFF_VERSION']}",
        "mypy": f"mypy {env['MYPY_VERSION']}",
        "lizard": None,
        "gcovr": None,
    }
    code, results = check_versions(env, mode="local", override_outputs=fake_outputs)
    assert code == 1
    cmake_res = next(r for r in results if r.name == "cmake")
    assert cmake_res.status == "mismatch"
