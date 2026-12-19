"""Unit tests for check_symbols, size_report, coverage_check, and check_tool_versions."""

from __future__ import annotations

import json
import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest
from _mdrv_common import parse_env_file, parse_version_tuple
from check_symbols import audit_nm_output, check_symbols
from check_symbols import main as symbols_main
from check_tool_versions import TOOL_SPECS, check_versions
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

    # --build-dir discovers .a/.elf artifacts recursively and fails on empty dir
    empty_bdir = tmp_path / "empty_build"
    empty_bdir.mkdir()
    assert symbols_main(["--build-dir", str(empty_bdir), "--nm", arm_nm]) == 2

    art_bdir = tmp_path / "art_build"
    art_bdir.mkdir()
    lib_a = art_bdir / "libmdrv.a"
    arm_ar = shutil.which("arm-none-eabi-ar")
    if arm_ar:
        subprocess.run([arm_ar, "rcs", str(lib_a), str(clean_o)], check=True)
        assert (
            symbols_main(["--build-dir", str(art_bdir), "--nm", arm_nm, "--family", "f1"]) == 0
        )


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

    # h743vit6 alias resolves to h743 budget in ci/size-baseline.json
    (fake_repo / "ci" / "size-baseline.json").write_text(
        json.dumps(
            {
                "schema_version": 1,
                "boards": {"h743": {"flash_budget_bytes": 1000, "ram_budget_bytes": 500}},
            }
        ),
        "utf-8",
    )
    h7_dir = fake_repo / "build-h7"
    h7_dir.mkdir()
    code_h7, _, _ = generate_size_report(
        fake_repo,
        h7_dir,
        board="h743vit6",
        build_type="Release",
        enforce_budget=True,
    )
    assert code_h7 == 0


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
    sum_low = summarize_gcovr(raw_low)
    code_fail, failures_fail = evaluate_coverage(sum_low, thresholds, baseline, "P1")
    assert code_fail == 1
    assert len(failures_fail) >= 2


def _base_tool_outputs(
    env: dict[str, str],
    *,
    include_compilers: bool = True,
    include_optional: bool = True,
) -> dict[str, str | None]:
    outputs: dict[str, str | None] = {
        "python": f"Python {env['PYTHON_MIN_VERSION']}",
        "cmake": f"cmake version {env['CMAKE_MIN_VERSION']}",
        "ninja": env["NINJA_MIN_VERSION"],
        "clang": f"Ubuntu clang version {env['LLVM_MAJOR']}.1.0" if include_optional else None,
        "clang-tidy": f"LLVM version {env['LLVM_MAJOR']}.1.0" if include_optional else None,
        "clang-format": (
            f"Ubuntu clang-format version {env['LLVM_MAJOR']}.1.0" if include_optional else None
        ),
        "cppcheck": f"Cppcheck {env['CPPCHECK_MIN_VERSION']}" if include_optional else None,
        "doxygen": env["DOXYGEN_MIN_VERSION"] if include_optional else None,
        "pytest": f"pytest {env['PYTEST_VERSION']}",
        "ruff": f"ruff {env['RUFF_VERSION']}",
        "mypy": f"mypy {env['MYPY_VERSION']}",
        "lizard": env["LIZARD_VERSION"] if include_optional else None,
        "gcovr": f"gcovr {env['GCOVR_VERSION']}" if include_optional else None,
    }
    if include_compilers:
        outputs["arm-none-eabi-gcc"] = env["ARM_GCC_VERSION"]
        outputs["gcc"] = f"{env['HOST_GCC_CONTAINER_MAJOR']}.3.0"
    return outputs


def test_check_versions_detects_drift(fake_repo: Path) -> None:
    env = parse_env_file(fake_repo / "ci" / "toolchain-versions.env")
    fake_outputs = _base_tool_outputs(env, include_optional=False)
    fake_outputs["cmake"] = "cmake version 3.24.0"  # Below CMAKE_MIN_VERSION=3.25.0
    fake_outputs["gcc"] = "gcc (Ubuntu) 13.3.0"
    code, results = check_versions(env, mode="local", override_outputs=fake_outputs)
    assert code == 1
    cmake_res = next(r for r in results if r.name == "cmake")
    assert cmake_res.status == "mismatch"


def test_check_versions_gcc_specs_and_banner_safety(fake_repo: Path) -> None:
    specs = {spec.name: spec for spec in TOOL_SPECS}
    assert specs["gcc"].cmd == ("gcc", "-dumpfullversion", "-dumpversion")
    assert specs["arm-none-eabi-gcc"].cmd == (
        "arm-none-eabi-gcc",
        "-dumpfullversion",
        "-dumpversion",
    )

    # Document why banner parsing via `--version` fails on MSYS2 / Arm GNU Toolchain.
    assert parse_version_tuple("gcc.exe (Rev5, Built by MSYS2 project) 16.1.0") == (5,)
    assert parse_version_tuple("16.1.0") == (16, 1, 0)
    assert parse_version_tuple(
        "arm-none-eabi-gcc.exe (Arm GNU Toolchain 15.2.Rel1) 15.2.1"
    ) == (15, 2)
    assert parse_version_tuple("15.2.1") == (15, 2, 1)

    env = parse_env_file(fake_repo / "ci" / "toolchain-versions.env")
    ok_outputs = _base_tool_outputs(env)
    ok_outputs["gcc"] = "16.1.0"
    ok_outputs["arm-none-eabi-gcc"] = "15.2.1"
    code_local, local_results = check_versions(env, mode="local", override_outputs=ok_outputs)
    assert code_local == 0
    assert next(r for r in local_results if r.name == "gcc").actual == "16.1.0"
    assert next(r for r in local_results if r.name == "arm-none-eabi-gcc").actual == "15.2.1"

    container_outputs = _base_tool_outputs(env)
    container_outputs["cmake"] = f"cmake version {env['CMAKE_VERSION']}"
    code_ctr, ctr_results = check_versions(
        env, mode="container", override_outputs=container_outputs
    )
    assert code_ctr == 0
    assert next(r for r in ctr_results if r.name == "arm-none-eabi-gcc").actual == env[
        "ARM_GCC_VERSION"
    ]

    container_outputs["arm-none-eabi-gcc"] = "15.2.0"
    code_bad_arm, bad_ctr = check_versions(
        env, mode="container", override_outputs=container_outputs
    )
    assert code_bad_arm == 1
    assert next(r for r in bad_ctr if r.name == "arm-none-eabi-gcc").status == "mismatch"


def test_check_versions_rejects_low_compiler_versions(fake_repo: Path) -> None:
    env = parse_env_file(fake_repo / "ci" / "toolchain-versions.env")

    low_host = _base_tool_outputs(env)
    low_host["gcc"] = "10.3.0"
    code_host, res_host = check_versions(env, mode="local", override_outputs=low_host)
    assert code_host == 1
    assert next(r for r in res_host if r.name == "gcc").status == "mismatch"

    low_arm = _base_tool_outputs(env)
    low_arm["arm-none-eabi-gcc"] = "11.3.1"
    code_arm, res_arm = check_versions(env, mode="local", override_outputs=low_arm)
    assert code_arm == 1
    assert next(r for r in res_arm if r.name == "arm-none-eabi-gcc").status == "mismatch"


def test_check_versions_real_gcc_and_arm_gcc_probes(
    fake_repo: Path,
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    gcc_bin = shutil.which("gcc")
    arm_bin = shutil.which("arm-none-eabi-gcc")
    if gcc_bin is None or arm_bin is None:
        pytest.skip("Missing required GCC / Arm GCC toolchain")

    env = parse_env_file(fake_repo / "ci" / "toolchain-versions.env")
    stubbed_others = _base_tool_outputs(env, include_compilers=False)

    gcc_raw = subprocess.run(
        [gcc_bin, "-dumpfullversion", "-dumpversion"],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()
    arm_raw = subprocess.run(
        [arm_bin, "-dumpfullversion", "-dumpversion"],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()
    assert re.fullmatch(r"\d+\.\d+(?:\.\d+)?", gcc_raw)
    assert re.fullmatch(r"\d+\.\d+\.\d+", arm_raw)
    gcc_tuple = parse_version_tuple(gcc_raw)
    arm_tuple = parse_version_tuple(arm_raw)
    assert gcc_tuple is not None and gcc_tuple[0] >= int(env["HOST_GCC_MIN_MAJOR"])
    assert arm_tuple is not None and arm_tuple[0] >= int(env["ARM_GCC_MIN_MAJOR"])

    code, results = check_versions(env, mode="local", override_outputs=stubbed_others)
    assert code == 0
    gcc_res = next(r for r in results if r.name == "gcc")
    arm_res = next(r for r in results if r.name == "arm-none-eabi-gcc")
    assert gcc_res.status == "ok"
    assert gcc_res.actual == ".".join(str(x) for x in gcc_tuple)
    assert arm_res.status == "ok"
    assert arm_res.actual == ".".join(str(x) for x in arm_tuple)

    msys2_bin = Path("C:/msys64/ucrt64/bin")
    msys2_gcc = msys2_bin / "gcc.exe"
    if msys2_gcc.is_file():
        monkeypatch.setenv("PATH", f"{msys2_bin}{os.pathsep}{os.environ.get('PATH', '')}")
        msys_raw = subprocess.run(
            [str(msys2_gcc), "-dumpfullversion", "-dumpversion"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
        assert re.fullmatch(r"\d+\.\d+\.\d+", msys_raw)
        msys_tuple = parse_version_tuple(msys_raw)
        assert msys_tuple is not None and msys_tuple[0] >= int(env["HOST_GCC_MIN_MAJOR"])

        msys_code, msys_results = check_versions(
            env, mode="local", override_outputs=stubbed_others
        )
        assert msys_code == 0
        msys_gcc = next(r for r in msys_results if r.name == "gcc")
        assert msys_gcc.status == "ok"
        assert msys_gcc.actual == ".".join(str(x) for x in msys_tuple)
