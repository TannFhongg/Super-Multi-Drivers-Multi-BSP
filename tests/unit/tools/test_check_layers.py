"""Unit tests for tools/check_layers.py."""

from __future__ import annotations

from pathlib import Path

from check_layers import check_layers, main


def test_clean_layers_pass(fake_repo: Path) -> None:
    (fake_repo / "include" / "mdrv" / "uart.h").write_text(
        "#pragma once\n#include <stdint.h>\n#include <stdbool.h>\n",
        encoding="utf-8",
    )
    (fake_repo / "src" / "uart" / "uart_port.h").write_text(
        "#pragma once\n#include \"mdrv/uart.h\"\n",
        encoding="utf-8",
    )
    (fake_repo / "src" / "uart" / "uart.c").write_text(
        '#include "mdrv/uart.h"\n#include "uart_port.h"\n#ifdef MDRV_FAMILY_F1\n#endif\n',
        encoding="utf-8",
    )
    (fake_repo / "src" / "port" / "f1" / "uart_v1.c").write_text(
        '#include "stm32f103xb.h"\n#include "port/common/reg.h"\n#include "uart/uart_port.h"\n',
        encoding="utf-8",
    )
    (fake_repo / "boards" / "bluepill" / "board.c").write_text(
        '#include "mdrv/board.h"\n#include "port/common/rcc_periph.h"\n#include "stm32f103xb.h"\n',
        encoding="utf-8",
    )
    (fake_repo / "examples" / "uart_echo" / "main.c").write_text(
        '#include "mdrv/uart.h"\n#include "mdrv/board.h"\n',
        encoding="utf-8",
    )

    assert check_layers(fake_repo) == []
    assert main(["--root", str(fake_repo)]) == 0


def test_detects_cmsis_in_public_and_portable(fake_repo: Path) -> None:
    (fake_repo / "include" / "mdrv" / "bad.h").write_text(
        '#include "stm32f103xb.h"\n',
        encoding="utf-8",
    )
    (fake_repo / "src" / "uart" / "bad_uart.c").write_text(
        '#include "core_cm3.h"\n',
        encoding="utf-8",
    )

    findings = check_layers(fake_repo)
    rules = {f.rule for f in findings}
    assert "layer-public-private-include" in rules or "layer-public-cmsis" in rules
    assert "layer-portable-cmsis" in rules
    assert main(["--root", str(fake_repo)]) == 1


def test_detects_board_ifdef_and_cross_family_include(fake_repo: Path) -> None:
    (fake_repo / "src" / "uart" / "uart.c").write_text(
        "#ifdef BOARD_BLUEPILL\nint x;\n#endif\n",
        encoding="utf-8",
    )
    (fake_repo / "src" / "port" / "f1" / "bad_port.c").write_text(
        '#include "stm32h743xx.h"\n#include "port/f4/dma_f4.h"\n',
        encoding="utf-8",
    )
    (fake_repo / "boards" / "blackpill" / "bad_board.c").write_text(
        '#include "uart/uart_port.h"\n#include "../bluepill/board_config.h"\n',
        encoding="utf-8",
    )

    findings = check_layers(fake_repo)
    rules = {f.rule for f in findings}
    assert "layer-board-ifdef-in-src" in rules
    assert "layer-cross-family-cmsis" in rules
    assert "layer-cross-family" in rules
    assert "layer-board-driver" in rules
    assert "layer-relative-escape" in rules


def test_ignores_commented_out_includes(fake_repo: Path) -> None:
    (fake_repo / "src" / "uart" / "uart.c").write_text(
        '/* #include "stm32f103xb.h" */\n// #ifdef BOARD_BLUEPILL\nint ok = 1;\n',
        encoding="utf-8",
    )
    assert check_layers(fake_repo) == []
