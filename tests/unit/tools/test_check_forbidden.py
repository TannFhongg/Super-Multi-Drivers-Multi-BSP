"""Unit tests for tools/check_forbidden.py."""

from __future__ import annotations

from pathlib import Path

from check_forbidden import check_forbidden, main


def test_clean_embedded_c11_passes(fake_repo: Path) -> None:
    (fake_repo / "src" / "core" / "ringbuf.c").write_text(
        "#include <stdint.h>\n"
        "#include <string.h>\n"
        "/* Safe mention of malloc/float/printf in comment only. */\n"
        'const char *msg = "1.0 malloc printf";\n'
        "void copy_bytes(uint8_t *dst, const uint8_t *src, size_t len) {\n"
        "    (void)memcpy(dst, src, len);\n"
        "}\n",
        encoding="utf-8",
    )
    assert check_forbidden(fake_repo) == []
    assert main(["--root", str(fake_repo)]) == 0


def test_catches_alloc_stdio_float_string_hal_todo(fake_repo: Path) -> None:
    (fake_repo / "src" / "uart" / "bad.c").write_text(
        "#include <stdio.h>\n"
        '#include "stm32f1xx_hal.h"\n'
        "void bad_fn(void) {\n"
        "    void *p = malloc(16U);\n"
        "    float f = 1.5f;\n"
        '    printf("hi");\n'
        "    (void)strcpy(p, p);\n"
        "    /* TODO: fix later */\n"
        "}\n",
        encoding="utf-8",
    )
    findings = check_forbidden(fake_repo)
    rules = {f.rule for f in findings}
    assert "forbidden-stdio-header" in rules
    assert "forbidden-vendor-hal" in rules
    assert "forbidden-alloc-jump" in rules
    assert "forbidden-float-type" in rules
    assert "forbidden-float-literal" in rules
    assert "forbidden-stdio" in rules
    assert "forbidden-str-fn" in rules
    assert "forbidden-untracked-todo" in rules
    assert main(["--root", str(fake_repo)]) == 1


def test_allows_tracked_todo_with_issue_or_adr(fake_repo: Path) -> None:
    (fake_repo / "src" / "core" / "tracked.c").write_text(
        "/* TODO: optimize ringbuf wrap — ISSUE-12 */\n"
        "#warning temporary note /* FORBIDDEN-ALLOW: reason — ADR-0001 */\n",
        encoding="utf-8",
    )
    assert check_forbidden(fake_repo) == []
