"""Unit tests for tools/check_headers.py and tools/check_negative_compile.py."""

from __future__ import annotations

import shutil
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
