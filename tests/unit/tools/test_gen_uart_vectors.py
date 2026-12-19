"""Unit tests for tests/models/gen_uart_vectors.py."""

from __future__ import annotations

import importlib.util
import sys
from pathlib import Path
from types import ModuleType

from _mdrv_common import resolve_repo_root


def _load_generator() -> ModuleType:
    script = resolve_repo_root() / "tests" / "models" / "gen_uart_vectors.py"
    spec = importlib.util.spec_from_file_location("gen_uart_vectors", script)
    assert spec is not None and spec.loader is not None
    mod = importlib.util.module_from_spec(spec)
    sys.modules["gen_uart_vectors"] = mod
    spec.loader.exec_module(mod)
    return mod


def test_committed_uart_and_dma_vectors_match_generator() -> None:
    mod = _load_generator()
    assert mod.main(["--check"]) == 0


def test_uart_rm_edge_cases_and_exact_error_check() -> None:
    mod = _load_generator()
    # F4 100 MHz / 921600 OVER8 direct rounding -> D=109, BRR=0x00D5 (not 0x00D4).
    v_o8 = mod.compute_uart_vector("o8", "F4", 100_000_000, 921_600, True, "direct round")
    assert v_o8.expected_valid is True
    assert v_o8.expected_divisor_d == 109
    assert v_o8.expected_brr == 0x00D5

    # F4 50 MHz / 3 062 500 OVER16: floor permille is 20, yet true error is 2.0408% -> FAIL.
    v_exact = mod.compute_uart_vector("exact", "F4", 50_000_000, 3_062_500, False, "exact trap")
    assert v_exact.expected_err_permille_floor == 20
    assert v_exact.expected_valid is False

    # H7 RM0433 §48.5.7 worked examples.
    assert (
        mod.compute_uart_vector("h7_8m", "H7", 8_000_000, 9_600, False, "rm").expected_brr
        == 0x0341
    )
    assert (
        mod.compute_uart_vector("h7_8m8", "H7", 8_000_000, 9_600, True, "rm").expected_brr
        == 0x0681
    )
    assert (
        mod.compute_uart_vector("h7_48m", "H7", 48_000_000, 921_600, False, "rm").expected_brr
        == 0x0034
    )
    assert (
        mod.compute_uart_vector("h7_48m8", "H7", 48_000_000, 921_600, True, "rm").expected_brr
        == 0x0064
    )

    # F1 rejects OVER8.
    f1_o8 = mod.compute_uart_vector("f1_o8", "F1", 72_000_000, 115_200, True, "invalid")
    assert f1_o8.expected_valid is False


def test_generator_check_detects_tampered_vector(tmp_path: Path) -> None:
    mod = _load_generator()
    assert mod.main(["--write", "--out-dir", str(tmp_path)]) == 0
    hdr = tmp_path / "uart_baud_vectors.h"
    tampered = hdr.read_text(encoding="utf-8").replace("0x0271U", "0x0272U", 1)
    hdr.write_text(tampered, encoding="utf-8")
    assert mod.main(["--check", "--out-dir", str(tmp_path)]) == 1
