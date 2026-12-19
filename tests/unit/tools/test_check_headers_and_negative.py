"""Unit tests for tools/check_headers.py and tools/check_negative_compile.py."""

from __future__ import annotations

import shutil
import subprocess
from pathlib import Path

import pytest
from _mdrv_common import EXIT_ERROR, EXIT_FAIL, EXIT_OK
from check_headers import check_headers
from check_negative_compile import (
    extract_error_diagnostics,
    run_negative_compile_tests,
)


def _copy_real_negative_suite(dst_neg_dir: Path) -> None:
    real_neg = Path(__file__).resolve().parents[2] / "static" / "negative"
    if dst_neg_dir.exists():
        shutil.rmtree(dst_neg_dir)
    shutil.copytree(real_neg, dst_neg_dir)


def _setup_per_family_caps(
    fake_repo: Path,
    tmp_path: Path,
    *,
    f4_can_header: str | None = None,
) -> tuple[Path, Path]:
    (fake_repo / "include" / "mdrv" / "can.h").write_text("#pragma once\n", encoding="utf-8")
    (fake_repo / "include" / "mdrv" / "uart.h").write_text("#pragma once\n", encoding="utf-8")

    f1_inc = tmp_path / "gen_f1"
    f4_inc = tmp_path / "gen_f4"
    (f1_inc / "mdrv").mkdir(parents=True)
    (f4_inc / "mdrv").mkdir(parents=True)
    (f1_inc / "mdrv" / "caps.h").write_text(
        "#pragma once\n"
        "#define MDRV_HAS_CAN 1\n"
        "#define MDRV_CAN1 0\n"
        "#define MDRV_UART1 0\n",
        encoding="utf-8",
    )
    (f4_inc / "mdrv" / "caps.h").write_text(
        "#pragma once\n"
        "#define MDRV_HAS_CAN 0\n"
        "#define MDRV_UART1 0\n",
        encoding="utf-8",
    )
    if f4_can_header is not None:
        (f4_inc / "mdrv" / "can.h").write_text(f4_can_header, encoding="utf-8")
    return f1_inc, f4_inc


def test_check_headers_passes_clean_c11_and_cpp17(fake_repo: Path) -> None:
    (fake_repo / "include" / "mdrv" / "status.h").write_text(
        "#ifndef MDRV_STATUS_H\n"
        "#define MDRV_STATUS_H\n"
        "#include <stdint.h>\n"
        "#ifdef __cplusplus\n"
        'extern "C" {\n'
        "#endif\n"
        "typedef enum { MDRV_OK = 0, MDRV_ERR_ARG = 1 } mdrv_status_t;\n"
        "uint32_t mdrv_status_code(mdrv_status_t s);\n"
        "#ifdef __cplusplus\n"
        "}\n"
        "#endif\n"
        "#endif\n",
        encoding="utf-8",
    )
    code, results = check_headers(fake_repo, include_root=fake_repo / "include")
    assert code == EXIT_OK
    assert all(r.passed for r in results)


def test_check_headers_fails_on_non_idempotent_or_cmsis_leak(fake_repo: Path) -> None:
    (fake_repo / "include" / "mdrv" / "bad.h").write_text(
        "/* Missing include guard -> redefinition on double include */\n"
        "#include <stdint.h>\n"
        "typedef struct { uint32_t x; } mdrv_bad_t;\n",
        encoding="utf-8",
    )
    code, results = check_headers(fake_repo)
    assert code == EXIT_FAIL
    assert any(not r.passed for r in results)


def test_check_headers_fails_missing_dir_by_default(fake_repo: Path) -> None:
    (fake_repo / "include" / "mdrv").rmdir()
    code, _ = check_headers(fake_repo, allow_empty=False)
    assert code == EXIT_ERROR
    code_ok, _ = check_headers(fake_repo, allow_empty=True)
    assert code_ok == EXIT_OK


def test_extract_error_diagnostics_ignores_warnings_paths_source_and_notes() -> None:
    raw = (
        "D:\\temp\\MDRV_UART8_bad.c: In function 'fn':\n"
        "D:\\temp\\MDRV_UART8_bad.c:5:5: warning: 'MDRV_UART8' undeclared [-Wunused]\n"
        "D:\\temp\\MDRV_UART8_bad.c:8:17: error: expected ';' before 'return'\n"
        "    8 |     int x = (int)MDRV_UART8\n"
        "      |                  ^~~~~~~~~~\n"
        "D:\\temp\\MDRV_UART8_bad.c:8:17: note: each undeclared identifier\n"
    )
    msgs = extract_error_diagnostics(raw)
    assert msgs == ["expected ';' before 'return'"]


def test_negative_compile_rejects_f4_specific_error_alongside_expected(
    fake_repo: Path,
    tmp_path: Path,
) -> None:
    """Reproduce coordinator blocker: F4 can.h emits #error alongside MDRV_CAN1 undeclared."""
    _copy_real_negative_suite(fake_repo / "tests" / "static" / "negative")
    f1_inc, f4_inc = _setup_per_family_caps(
        fake_repo,
        tmp_path,
        f4_can_header="#error broken_config_for_board\n",
    )

    code, results = run_negative_compile_tests(
        fake_repo,
        family_includes={"f1": f1_inc, "f4": f4_inc},
        pre_skeleton=False,
    )
    assert code == EXIT_FAIL
    by_name = {Path(r.file).name: r for r in results}
    assert by_name["neg_blackpill_can_unavailable.c"].status == "fail"
    assert "broken_config_for_board" in by_name["neg_blackpill_can_unavailable.c"].detail


@pytest.mark.parametrize(
    ("header_snippet", "post_error"),
    [
        ("#error unrelated_header_failure\n", False),
        ("#error another_arbitrary_failure_123\n", False),
        ("typedef unknown_type_t broken_decl;\n", False),
        ("#pragma once\n", True),
    ],
)
def test_negative_compile_rejects_varied_unrelated_errors_both_orders(
    fake_repo: Path,
    tmp_path: Path,
    header_snippet: str,
    post_error: bool,
) -> None:
    """Unrelated errors BEFORE or AFTER expected diagnostic must always FAIL."""
    _copy_real_negative_suite(fake_repo / "tests" / "static" / "negative")
    f1_inc, f4_inc = _setup_per_family_caps(
        fake_repo,
        tmp_path,
        f4_can_header=header_snippet,
    )
    if post_error:
        neg_can = fake_repo / "tests" / "static" / "negative" / "neg_blackpill_can_unavailable.c"
        text = neg_can.read_text(encoding="utf-8")
        # Add an unrelated error AFTER MDRV_CAN1 so expected error arrives first
        neg_can.write_text(
            text.replace(
                "return (int)MDRV_CAN1;",
                "int x = (int)MDRV_CAN1;\n    return missing_after;",
            ),
            encoding="utf-8",
        )

    code, results = run_negative_compile_tests(
        fake_repo,
        family_includes={"f1": f1_inc, "f4": f4_inc},
        pre_skeleton=False,
    )
    assert code == EXIT_FAIL
    by_name = {Path(r.file).name: r for r in results}
    assert by_name["neg_blackpill_can_unavailable.c"].status == "fail"


def test_negative_compile_requires_actual_error_not_warning_only(
    fake_repo: Path,
    monkeypatch: pytest.MonkeyPatch,
) -> None:
    neg_dir = fake_repo / "tests" / "static" / "negative"
    (neg_dir / "warn_only.c").write_text(
        "// EXPECT_FAIL: 'MDRV_UART8'\\s+undeclared\n"
        "// EXPECT_IDENT: MDRV_UART8\n"
        "int f(void) { return 0; }\n",
        encoding="utf-8",
    )

    monkeypatch.setattr(
        "check_negative_compile._compile_case",
        lambda *_args, **_kwargs: (
            1,
            "warn_only.c:3:1: warning: 'MDRV_UART8' undeclared [-Wcustom]",
        ),
    )
    code, results = run_negative_compile_tests(fake_repo)
    assert code == EXIT_FAIL
    assert results[0].status == "fail"


def test_negative_compile_rejects_unexpected_success_on_valid_headers(
    fake_repo: Path,
    tmp_path: Path,
) -> None:
    _copy_real_negative_suite(fake_repo / "tests" / "static" / "negative")
    (fake_repo / "include" / "mdrv" / "can.h").write_text("#pragma once\n", encoding="utf-8")
    (fake_repo / "include" / "mdrv" / "uart.h").write_text("#pragma once\n", encoding="utf-8")

    f1_inc = tmp_path / "gen_f1_bad"
    f4_inc = tmp_path / "gen_f4_bad"
    (f1_inc / "mdrv").mkdir(parents=True)
    (f4_inc / "mdrv").mkdir(parents=True)
    # F1 accidentally defines MDRV_UART8; F4 sets MDRV_HAS_CAN=0 yet accidentally defines MDRV_CAN1
    (f1_inc / "mdrv" / "caps.h").write_text(
        "#pragma once\n"
        "#define MDRV_HAS_CAN 1\n"
        "#define MDRV_CAN1 0\n"
        "#define MDRV_UART1 0\n"
        "#define MDRV_UART8 7\n",
        encoding="utf-8",
    )
    (f4_inc / "mdrv" / "caps.h").write_text(
        "#pragma once\n"
        "#define MDRV_HAS_CAN 0\n"
        "#define MDRV_CAN1 0\n"
        "#define MDRV_UART1 0\n",
        encoding="utf-8",
    )

    code, results = run_negative_compile_tests(
        fake_repo,
        family_includes={"f1": f1_inc, "f4": f4_inc},
        pre_skeleton=False,
    )
    assert code == EXIT_FAIL
    by_name = {Path(r.file).name: r for r in results}
    assert by_name["neg_blackpill_can_unavailable.c"].status == "fail"
    assert "succeeded unexpectedly" in by_name["neg_blackpill_can_unavailable.c"].detail
    assert by_name["neg_invalid_uart_instance.c"].status == "fail"
    assert "succeeded unexpectedly" in by_name["neg_invalid_uart_instance.c"].detail


def test_negative_compile_passes_correct_per_family_caps_and_controls(
    fake_repo: Path,
    tmp_path: Path,
) -> None:
    _copy_real_negative_suite(fake_repo / "tests" / "static" / "negative")
    f1_inc, f4_inc = _setup_per_family_caps(fake_repo, tmp_path)

    code, results = run_negative_compile_tests(
        fake_repo,
        family_includes={"f1": f1_inc, "f4": f4_inc},
        pre_skeleton=False,
    )
    assert code == EXIT_OK
    assert all(r.status == "pass" for r in results)


def test_negative_compile_rejects_missing_or_stale_family_include_paths(
    fake_repo: Path,
    tmp_path: Path,
) -> None:
    missing_dir = tmp_path / "does_not_exist"
    code_miss, _ = run_negative_compile_tests(
        fake_repo,
        family_includes={"f4": missing_dir},
    )
    assert code_miss == EXIT_ERROR

    empty_dir = tmp_path / "no_caps"
    empty_dir.mkdir()
    code_empty, _ = run_negative_compile_tests(
        fake_repo,
        family_includes={"f4": empty_dir},
    )
    assert code_empty == EXIT_ERROR


def test_negative_compile_rejects_generic_expect_and_missing_header_without_preskeleton(
    fake_repo: Path,
) -> None:
    neg_dir = fake_repo / "tests" / "static" / "negative"
    (neg_dir / "generic.c").write_text(
        "// EXPECT_FAIL: undeclared|error\n"
        "int f(void) { return missing_sym; }\n",
        encoding="utf-8",
    )
    code_gen, res_gen = run_negative_compile_tests(fake_repo)
    assert code_gen == EXIT_ERROR
    assert res_gen[0].status == "error"

    (neg_dir / "generic.c").unlink()
    (neg_dir / "MDRV_UART8_trap.c").write_text(
        "// EXPECT_FAIL: 'MDRV_UART8'\\s+undeclared\n"
        "// EXPECT_IDENT: MDRV_UART8\n"
        "int f(void) {\n"
        "    int ok = 1 /* MDRV_UART8 in comment */\n"
        "    return ok;\n"
        "}\n",
        encoding="utf-8",
    )
    code_trap, res_trap = run_negative_compile_tests(fake_repo)
    assert code_trap == EXIT_FAIL
    assert res_trap[0].status == "fail"

    (neg_dir / "MDRV_UART8_trap.c").unlink()
    (neg_dir / "needs_hdr.c").write_text(
        "// EXPECT_FAIL: 'MDRV_UART8'\\s+undeclared\n"
        "// REQUIRE_HEADER: mdrv/caps.h\n"
        "int f(void) { return 0; }\n",
        encoding="utf-8",
    )
    (fake_repo / "include" / "mdrv").rmdir()
    code_strict, res_strict = run_negative_compile_tests(fake_repo, pre_skeleton=False)
    assert code_strict == EXIT_FAIL
    assert res_strict[0].status == "fail"

    code_pre, res_pre = run_negative_compile_tests(fake_repo, pre_skeleton=True)
    assert code_pre == EXIT_OK
    assert res_pre[0].status == "skipped"


def _create_all_family_caps(
    fake_repo: Path,
    tmp_path: Path,
    broken_fam: str | None = None,
    broken_snippet: str = "",
) -> dict[str, Path]:
    (fake_repo / "include" / "mdrv" / "uart.h").write_text(
        '#ifndef MDRV_UART_H\n#define MDRV_UART_H\n#include "mdrv/caps.h"\n#endif\n',
        encoding="utf-8",
    )
    (fake_repo / "include" / "mdrv" / "can.h").write_text(
        '#ifndef MDRV_CAN_H\n#define MDRV_CAN_H\n#include "mdrv/caps.h"\n#endif\n',
        encoding="utf-8",
    )
    dirs: dict[str, Path] = {}
    for fam in ("f1", "f4", "h7"):
        d = tmp_path / f"caps_{fam}"
        (d / "mdrv").mkdir(parents=True, exist_ok=True)
        has_can = 0 if fam == "f4" else 1
        base_caps = (
            "#ifndef MDRV_CAPS_H\n"
            "#define MDRV_CAPS_H\n"
            f"#define MDRV_HAS_CAN {has_can}\n"
            "typedef enum { MDRV_UART1 = 0 } mdrv_uart_id_t;\n"
            + ("typedef enum { MDRV_CAN1 = 0 } mdrv_can_id_t;\n" if has_can else "")
            + "#endif\n"
        )
        content = broken_snippet if fam == broken_fam else base_caps
        (d / "mdrv" / "caps.h").write_text(content, encoding="utf-8")
        dirs[fam] = d
    return dirs


@pytest.mark.parametrize("broken_fam", ["f1", "f4", "h7"])
def test_check_headers_per_family_fails_independently(
    fake_repo: Path,
    tmp_path: Path,
    broken_fam: str,
) -> None:
    dirs = _create_all_family_caps(
        fake_repo,
        tmp_path,
        broken_fam=broken_fam,
        broken_snippet=f"#error only_{broken_fam}_has_broken_header\n",
    )
    for fam, d in dirs.items():
        code, _res = check_headers(
            fake_repo,
            include_root=fake_repo / "include",
            extra_includes=[d],
            defines=[f"MDRV_FAMILY_{fam.upper()}=1"],
        )
        if fam == broken_fam:
            assert code == EXIT_FAIL
        else:
            assert code == EXIT_OK


@pytest.mark.parametrize("broken_fam", ["f1", "f4", "h7"])
def test_check_headers_cpp_only_breakage_in_generated_caps_fails(
    fake_repo: Path,
    tmp_path: Path,
    broken_fam: str,
) -> None:
    cpp_only_broken = (
        "#ifndef MDRV_CAPS_H\n"
        "#define MDRV_CAPS_H\n"
        "#ifdef __cplusplus\n"
        f"#error {broken_fam}_cpp_only_breakage\n"
        "#endif\n"
        "#define MDRV_HAS_CAN 1\n"
        "#endif\n"
    )
    dirs = _create_all_family_caps(
        fake_repo,
        tmp_path,
        broken_fam=broken_fam,
        broken_snippet=cpp_only_broken,
    )
    for fam, d in dirs.items():
        code, results = check_headers(
            fake_repo,
            include_root=fake_repo / "include",
            extra_includes=[d],
            defines=[f"MDRV_FAMILY_{fam.upper()}=1"],
        )
        if fam == broken_fam:
            assert code == EXIT_FAIL
            cpp_fails = [r for r in results if r.lang == "c++17" and not r.passed]
            assert cpp_fails
        else:
            assert code == EXIT_OK


def test_check_headers_and_neg_reject_generic_caps_shadowing(
    fake_repo: Path,
    tmp_path: Path,
) -> None:
    dirs = _create_all_family_caps(fake_repo, tmp_path)
    (fake_repo / "include" / "mdrv" / "caps.h").write_text(
        "#ifndef MDRV_CAPS_H\n#define MDRV_CAPS_H\n#define MDRV_HAS_CAN 1\n#endif\n",
        encoding="utf-8",
    )
    code_hdr, res_hdr = check_headers(
        fake_repo,
        include_root=fake_repo / "include",
        extra_includes=[dirs["h7"]],
    )
    assert code_hdr == EXIT_FAIL
    assert any(r.lang == "shadow" and not r.passed for r in res_hdr)

    _copy_real_negative_suite(fake_repo / "tests" / "static" / "negative")
    code_neg, _ = run_negative_compile_tests(
        fake_repo,
        family_includes=dirs,
        pre_skeleton=False,
    )
    assert code_neg == EXIT_ERROR


def test_check_headers_checks_generated_caps_double_include_standalone(
    fake_repo: Path,
    tmp_path: Path,
) -> None:
    # Public header does NOT include caps.h; unguarded caps.h must still fail double-include
    (fake_repo / "include" / "mdrv" / "status.h").write_text(
        "#ifndef MDRV_STATUS_H\n#define MDRV_STATUS_H\ntypedef int mdrv_st_t;\n#endif\n",
        encoding="utf-8",
    )
    gen_inc = tmp_path / "gen_caps"
    (gen_inc / "mdrv").mkdir(parents=True)
    (gen_inc / "mdrv" / "caps.h").write_text(
        "/* Missing include guard */\ntypedef struct { int v; } mdrv_caps_dup_t;\n",
        encoding="utf-8",
    )
    code, results = check_headers(
        fake_repo,
        include_root=fake_repo / "include",
        extra_includes=[gen_inc],
    )
    assert code == EXIT_FAIL
    assert any("caps.h" in r.target and not r.passed for r in results)


def _resolve_cmake_tools() -> tuple[str, str, str, str, str]:
    cmake_bin = shutil.which("cmake")
    ctest_bin = shutil.which("ctest")
    ninja_bin = shutil.which("ninja")
    msys_gcc = Path("C:/msys64/ucrt64/bin/gcc.exe")
    msys_gxx = Path("C:/msys64/ucrt64/bin/g++.exe")
    cc_bin = str(msys_gcc) if msys_gcc.is_file() else shutil.which("gcc")
    cxx_bin = str(msys_gxx) if msys_gxx.is_file() else shutil.which("g++")
    missing = [
        name
        for name, path in (
            ("cmake", cmake_bin),
            ("ctest", ctest_bin),
            ("ninja", ninja_bin),
            ("gcc", cc_bin),
            ("g++", cxx_bin),
        )
        if path is None
    ]
    if missing:
        pytest.skip(f"Missing required build tools for CMake probe: {', '.join(missing)}")
    assert cmake_bin is not None
    assert ctest_bin is not None
    assert ninja_bin is not None
    assert cc_bin is not None
    assert cxx_bin is not None
    return (cmake_bin, ctest_bin, ninja_bin, cc_bin, cxx_bin)


def test_ctest_per_family_headers_and_missing_or_shadowed_caps_cmake(tmp_path: Path) -> None:
    cmake_bin, ctest_bin, _ninja_bin, cc_bin, cxx_bin = _resolve_cmake_tools()

    real_root = Path(__file__).resolve().parents[3]
    repo = tmp_path / "synth"
    for sub in ("cmake", "ci", "tools", "tests"):
        shutil.copytree(real_root / sub, repo / sub)
    (repo / "include" / "mdrv").mkdir(parents=True)
    (repo / "include" / "mdrv" / "uart.h").write_text(
        '#ifndef MDRV_UART_H\n#define MDRV_UART_H\n#include "mdrv/caps.h"\n#endif\n',
        encoding="utf-8",
    )
    (repo / "include" / "mdrv" / "can.h").write_text(
        '#ifndef MDRV_CAN_H\n#define MDRV_CAN_H\n#include "mdrv/caps.h"\n#endif\n',
        encoding="utf-8",
    )
    caps_dirs = _create_all_family_caps(repo, tmp_path / "caps_root")
    (repo / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\n"
        "project(mdrv_ctest_integ LANGUAGES C CXX)\n"
        "set(CMAKE_C_STANDARD 11)\nset(CMAKE_C_STANDARD_REQUIRED ON)\n"
        "set(CMAKE_CXX_STANDARD 17)\nset(CMAKE_CXX_STANDARD_REQUIRED ON)\n"
        "include(cmake/warnings.cmake)\ninclude(cmake/sanitizers.cmake)\n"
        "include(cmake/coverage.cmake)\n"
        "enable_testing()\ninclude(CTest)\n"
        "add_subdirectory(tests)\n",
        encoding="utf-8",
    )

    bdir = tmp_path / "build"
    cfg_cmd = [
        cmake_bin,
        "-S",
        str(repo),
        "-B",
        str(bdir),
        "-G",
        "Ninja",
        f"-DCMAKE_C_COMPILER={cc_bin}",
        f"-DCMAKE_CXX_COMPILER={cxx_bin}",
        f"-DMDRV_CAPS_F1_INCLUDE_DIR={caps_dirs['f1']}",
        f"-DMDRV_CAPS_F4_INCLUDE_DIR={caps_dirs['f4']}",
        f"-DMDRV_CAPS_H7_INCLUDE_DIR={caps_dirs['h7']}",
    ]
    subprocess.run(cfg_cmd, check=True)
    ctest_ok = subprocess.run(
        [
            ctest_bin,
            "--test-dir",
            str(bdir),
            "--output-on-failure",
            "--no-tests=error",
            "-R",
            "static_public_headers",
        ],
        check=False,
    )
    assert ctest_ok.returncode == 0

    # Inject #error ONLY into H7 caps.h; ctest -R static_public_headers must FAIL
    (caps_dirs["h7"] / "mdrv" / "caps.h").write_text(
        "#error only_h7_has_broken_header\n",
        encoding="utf-8",
    )
    ctest_h7_fail = subprocess.run(
        [ctest_bin, "--test-dir", str(bdir), "--output-on-failure", "-R", "static_public_headers"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert ctest_h7_fail.returncode != 0
    assert "static_public_headers_h7" in ctest_h7_fail.stdout

    # Inject C++-only error into F4 caps.h (restore H7) -> ctest must FAIL on f4
    (caps_dirs["h7"] / "mdrv" / "caps.h").write_text(
        "#ifndef MDRV_CAPS_H\n#define MDRV_CAPS_H\n#define MDRV_HAS_CAN 1\n#endif\n",
        encoding="utf-8",
    )
    (caps_dirs["f4"] / "mdrv" / "caps.h").write_text(
        "#ifndef MDRV_CAPS_H\n#define MDRV_CAPS_H\n#ifdef __cplusplus\n"
        "#error f4_cpp_only_broken\n#endif\n#define MDRV_HAS_CAN 0\n#endif\n",
        encoding="utf-8",
    )
    ctest_f4_fail = subprocess.run(
        [ctest_bin, "--test-dir", str(bdir), "--output-on-failure", "-R", "static_public_headers"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert ctest_f4_fail.returncode != 0
    assert "static_public_headers_f4" in ctest_f4_fail.stdout

    # Missing H7 caps dir in integrated mode must fail configure
    bdir_miss = tmp_path / "build_miss"
    cfg_miss = subprocess.run(
        [
            cmake_bin,
            "-S",
            str(repo),
            "-B",
            str(bdir_miss),
            "-G",
            "Ninja",
            f"-DCMAKE_C_COMPILER={cc_bin}",
            f"-DCMAKE_CXX_COMPILER={cxx_bin}",
            f"-DMDRV_CAPS_F1_INCLUDE_DIR={caps_dirs['f1']}",
            f"-DMDRV_CAPS_F4_INCLUDE_DIR={caps_dirs['f4']}",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert cfg_miss.returncode != 0

    # Generic include/mdrv/caps.h shadowing must fail configure
    (repo / "include" / "mdrv" / "caps.h").write_text("#pragma once\n", encoding="utf-8")
    bdir_shadow = tmp_path / "build_shadow"
    cfg_shadow = subprocess.run(
        [
            cmake_bin,
            "-S",
            str(repo),
            "-B",
            str(bdir_shadow),
            "-G",
            "Ninja",
            f"-DCMAKE_C_COMPILER={cc_bin}",
            f"-DCMAKE_CXX_COMPILER={cxx_bin}",
            f"-DMDRV_CAPS_F1_INCLUDE_DIR={caps_dirs['f1']}",
            f"-DMDRV_CAPS_F4_INCLUDE_DIR={caps_dirs['f4']}",
            f"-DMDRV_CAPS_H7_INCLUDE_DIR={caps_dirs['h7']}",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert cfg_shadow.returncode != 0


def test_mdrv_add_port_test_family_macros_and_errors(tmp_path: Path) -> None:
    cmake_bin, ctest_bin, _ninja_bin, cc_bin, _cxx_bin = _resolve_cmake_tools()

    real_root = Path(__file__).resolve().parents[3]
    probe_dir = tmp_path / "port_probes"
    probe_dir.mkdir(parents=True)
    for fam in ("F1", "F4", "H7"):
        others = [o for o in ("F1", "F4", "H7") if o != fam]
        (probe_dir / f"probe_{fam.lower()}.c").write_text(
            f'#include "mdrv_host_hooks.h"\n'
            f'#include "mdrv_test.h"\n'
            f"#if !defined(MDRV_FAMILY_{fam}) || (MDRV_FAMILY_{fam} != 1)\n"
            f'#error "Missing MDRV_FAMILY_{fam}"\n'
            f"#endif\n"
            f"#if !defined(MDRV_HOST_TEST) || (MDRV_HOST_TEST != 1)\n"
            f'#error "Missing MDRV_HOST_TEST"\n'
            f"#endif\n"
            f"#if defined(MDRV_FAMILY_{others[0]}) || defined(MDRV_FAMILY_{others[1]})\n"
            f'#error "Unexpected sibling family macro"\n'
            f"#endif\n"
            f"static void test_family_macro(void) {{\n"
            f"    mdrv_host_hooks_reset();\n"
            f"    mdrv_host_nvic_enable_irq(1U);\n"
            f"    MDRV_TEST_ASSERT_EQ_U32(1U, mdrv_host_hooks_total_count());\n"
            f"}}\n"
            f"int main(void) {{\n"
            f"    const mdrv_test_case_t cases[] = {{{{\"family_macro\", test_family_macro}}}};\n"
            f"    return mdrv_test_run_all(cases, 1U, \"probe_{fam.lower()}\");\n"
            f"}}\n",
            encoding="utf-8",
        )

    caps_args: list[str] = []
    for fam in ("f1", "f4", "h7"):
        cdir = tmp_path / f"caps_{fam}"
        (cdir / "mdrv").mkdir(parents=True)
        (cdir / "mdrv" / "caps.h").write_text(
            "#ifndef MDRV_CAPS_H\n#define MDRV_CAPS_H\n#endif\n",
            encoding="utf-8",
        )
        caps_args.append(f"-DMDRV_CAPS_{fam.upper()}_INCLUDE_DIR={cdir.as_posix()}")

    driver_dir = tmp_path / "cmake_driver"
    driver_dir.mkdir(parents=True)
    cmakelists = driver_dir / "CMakeLists.txt"
    base_cmake = (
        "cmake_minimum_required(VERSION 3.25)\n"
        "project(mdrv_port_helper_test LANGUAGES C)\n"
        "set(CMAKE_C_STANDARD 11)\nset(CMAKE_C_STANDARD_REQUIRED ON)\n"
        "set(CMAKE_C_EXTENSIONS OFF)\n"
        f'include("{real_root.as_posix()}/cmake/warnings.cmake")\n'
        "enable_testing()\ninclude(CTest)\n"
        f'add_subdirectory("{ (real_root / "tests").as_posix() }" tests_build)\n'
        f'mdrv_add_port_test(probe_f1 f1 SOURCES "{ (probe_dir / "probe_f1.c").as_posix() }")\n'
        f'mdrv_add_port_test(probe_f4 F4 SOURCES "{ (probe_dir / "probe_f4.c").as_posix() }")\n'
        f'mdrv_add_port_test(probe_h7 h7 SOURCES "{ (probe_dir / "probe_h7.c").as_posix() }")\n'
    )
    cmakelists.write_text(base_cmake, encoding="utf-8")

    bdir = tmp_path / "build_ok"
    subprocess.run(
        [
            cmake_bin,
            "-S",
            str(driver_dir),
            "-B",
            str(bdir),
            "-G",
            "Ninja",
            f"-DCMAKE_C_COMPILER={cc_bin}",
            *caps_args,
        ],
        check=True,
    )
    subprocess.run(
        [cmake_bin, "--build", str(bdir), "--target", "probe_f1", "probe_f4", "probe_h7"],
        check=True,
    )
    ctest_res = subprocess.run(
        [
            ctest_bin,
            "--test-dir",
            str(bdir),
            "--output-on-failure",
            "--no-tests=error",
            "-R",
            "^probe_(f1|f4|h7)$",
        ],
        check=False,
    )
    assert ctest_res.returncode == 0

    # Invalid family must fail configure loudly
    bad_dir = tmp_path / "cmake_bad_fam"
    bad_dir.mkdir(parents=True)
    (bad_dir / "CMakeLists.txt").write_text(
        base_cmake
        + f'mdrv_add_port_test(probe_bad F2 SOURCES "{ (probe_dir / "probe_f1.c").as_posix() }")\n',
        encoding="utf-8",
    )
    bad_res = subprocess.run(
        [
            cmake_bin,
            "-S",
            str(bad_dir),
            "-B",
            str(tmp_path / "build_bad_fam"),
            "-G",
            "Ninja",
            f"-DCMAKE_C_COMPILER={cc_bin}",
            *caps_args,
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert bad_res.returncode != 0
    assert "unsupported family" in bad_res.stderr.lower()

    # Nonexistent MDRV_PORT_COMMON_DIR must fail configure loudly
    bad_port_res = subprocess.run(
        [
            cmake_bin,
            "-S",
            str(real_root / "tests"),
            "-B",
            str(tmp_path / "build_bad_port"),
            "-G",
            "Ninja",
            f"-DCMAKE_C_COMPILER={cc_bin}",
            f"-DMDRV_PORT_COMMON_DIR={(tmp_path / 'missing_port_common').as_posix()}",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert bad_port_res.returncode != 0
    assert "MDRV_PORT_COMMON_DIR" in bad_port_res.stderr


def test_cmake_probe_skips_when_prerequisite_missing(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setattr(shutil, "which", lambda _cmd: None)
    with pytest.raises(pytest.skip.Exception, match="Missing required build tools"):
        _resolve_cmake_tools()
