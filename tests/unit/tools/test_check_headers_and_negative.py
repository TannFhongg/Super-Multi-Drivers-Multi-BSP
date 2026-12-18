"""Unit tests for tools/check_headers.py and tools/check_negative_compile.py."""

from __future__ import annotations

from pathlib import Path

from check_headers import check_headers
from check_negative_compile import run_negative_compile_tests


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
    assert code == 0
    assert all(r.passed for r in results)


def test_check_headers_fails_on_non_idempotent_or_cmsis_leak(fake_repo: Path) -> None:
    (fake_repo / "include" / "mdrv" / "bad.h").write_text(
        "/* Missing include guard -> redefinition on double include */\n"
        "#include <stdint.h>\n"
        "typedef struct { uint32_t x; } mdrv_bad_t;\n",
        encoding="utf-8",
    )
    code, results = check_headers(fake_repo)
    assert code == 1
    assert any(not r.passed for r in results)


def test_check_headers_fails_missing_dir_by_default(fake_repo: Path) -> None:
    (fake_repo / "include" / "mdrv").rmdir()
    code, _ = check_headers(fake_repo, allow_empty=False)
    assert code == 2
    code_ok, _ = check_headers(fake_repo, allow_empty=True)
    assert code_ok == 0


def test_negative_compile_pass_and_unexpected_success_fail(fake_repo: Path) -> None:
    neg_dir = fake_repo / "tests" / "static" / "negative"
    (neg_dir / "bad_type.c").write_text(
        "// EXPECT_FAIL: incompatible|conversion|pointer\n"
        "// STD: c11\n"
        "void takes_ptr(int *p);\n"
        "void test(void) { takes_ptr(123); }\n",
        encoding="utf-8",
    )
    code_pass, res_pass = run_negative_compile_tests(fake_repo)
    assert code_pass == 0
    assert res_pass[0].status == "pass"

    (neg_dir / "actually_valid.c").write_text(
        "// EXPECT_FAIL: error\n"
        "int valid_fn(void) { return 0; }\n",
        encoding="utf-8",
    )
    code_fail, res_fail = run_negative_compile_tests(fake_repo)
    assert code_fail == 1
    assert any(r.status == "fail" for r in res_fail)
