"""Deterministic generator for independent RM-derived UART baud & DMA conflict vectors.

Owned by Agent 3 (Quality). Implements 03_AGENT_QUALITY.md §5.3 and REQ-DRV-QA-001 §6.
Sources:
  - RM0008 Rev 21 §27.3.4 / §27.6.3 (F1 USART v1), §13.3.7 Table 78 (DMA1)
  - RM0383 Rev 4 §19.3.4 / §19.6.3 (F4 USART v1, OVER8), §9.3.3 Tables 27/28 (DMA1/2)
  - RM0433 Rev 9 §48.5.7 / §48.8.5 / §48.8.14 (H7 USART v2, PRESC), §17.3.2 Table 124 (DMAMUX1)

Usage:
  python tests/models/gen_uart_vectors.py --write
  python tests/models/gen_uart_vectors.py --check
"""

from __future__ import annotations

import argparse
import json
import sys
from dataclasses import asdict, dataclass
from pathlib import Path

H7_PRESCALERS: tuple[tuple[int, int], ...] = (
    (0, 1),
    (1, 2),
    (2, 4),
    (3, 6),
    (4, 8),
    (5, 10),
    (6, 12),
    (7, 16),
    (8, 32),
    (9, 64),
    (10, 128),
    (11, 256),
)

MAX_UINT64 = (1 << 64) - 1


@dataclass(frozen=True)
class UartBaudVector:
    """Single RM-derived UART baud/BRR test vector."""

    label: str
    family: str  # "F1" | "F4" | "H7"
    f_ck_hz: int
    baud: int
    over8: bool
    expected_valid: bool
    expected_presc_code: int
    expected_presc_div: int
    expected_divisor_d: int
    expected_brr: int
    expected_actual_baud_floor: int
    expected_err_permille_floor: int
    note: str


@dataclass(frozen=True)
class DmaConflictVector:
    """DMA channel/stream/DMAMUX mapping and conflict expectation."""

    label: str
    family: str  # "F1" | "F4" | "H7"
    ctrl_a: int
    stream_or_ch_a: int
    req_a: int
    ctrl_b: int
    stream_or_ch_b: int
    req_b: int
    expected_conflict: bool
    note: str


def _solve_single_presc(
    family: str, f_ck_hz: int, baud: int, over8: bool, presc_code: int, presc_div: int
) -> tuple[bool, int, int, int, int]:
    """Return (valid, divisor_d, brr, actual_baud_floor, err_permille_floor)."""
    if f_ck_hz <= 0 or baud <= 0:
        return (False, 0, 0, 0, 0)
    if family == "F1" and over8:
        return (False, 0, 0, 0, 0)
    if baud > MAX_UINT64 // presc_div:
        return (False, 0, 0, 0, 0)

    denom_unit = baud * presc_div
    divisor_d = (f_ck_hz + denom_unit // 2) // denom_unit

    if over8:
        if divisor_d < 8 or divisor_d > 0x7FFF:
            return (False, divisor_d, 0, 0, 0)
        brr = ((divisor_d >> 3) << 4) | (divisor_d & 0x7)
    else:
        if divisor_d < 16 or divisor_d > 0xFFFF:
            return (False, divisor_d, 0, 0, 0)
        brr = divisor_d

    if brr < 0x10 or brr > 0xFFFF:
        return (False, divisor_d, brr, 0, 0)

    den = denom_unit * divisor_d
    num = abs(f_ck_hz - den)
    err_permille_floor = (num * 1000) // den
    actual_baud_floor = f_ck_hz // (presc_div * divisor_d)
    # Exact 2.000% check via cross-multiplication (no floor truncation).
    if num * 50 > den:
        return (False, divisor_d, brr, actual_baud_floor, err_permille_floor)
    return (True, divisor_d, brr, actual_baud_floor, err_permille_floor)


def compute_uart_vector(
    label: str, family: str, f_ck_hz: int, baud: int, over8: bool, note: str
) -> UartBaudVector:
    """Compute a golden UART baud vector using independent RM integer math."""
    presc_table = H7_PRESCALERS if family == "H7" else ((0, 1),)
    last_d = 0
    last_brr = 0
    last_actual = 0
    last_err = 0

    for code, div in presc_table:
        valid, d_val, brr, actual, err_pm = _solve_single_presc(
            family, f_ck_hz, baud, over8, code, div
        )
        if valid:
            return UartBaudVector(
                label=label,
                family=family,
                f_ck_hz=f_ck_hz,
                baud=baud,
                over8=over8,
                expected_valid=True,
                expected_presc_code=code,
                expected_presc_div=div,
                expected_divisor_d=d_val,
                expected_brr=brr,
                expected_actual_baud_floor=actual,
                expected_err_permille_floor=err_pm,
                note=note,
            )
        if code == 0:
            last_d = d_val
            last_brr = brr
            last_actual = actual
            last_err = err_pm

    return UartBaudVector(
        label=label,
        family=family,
        f_ck_hz=f_ck_hz,
        baud=baud,
        over8=over8,
        expected_valid=False,
        expected_presc_code=0,
        expected_presc_div=1,
        expected_divisor_d=last_d,
        expected_brr=last_brr,
        expected_actual_baud_floor=last_actual,
        expected_err_permille_floor=last_err,
        note=note,
    )


def build_uart_vectors() -> list[UartBaudVector]:
    """Return the curated P1 UART baud/BRR vector set covering RM examples and edge cases."""
    specs: list[tuple[str, str, int, int, bool, str]] = [
        ("f1_72m_115200", "F1", 72_000_000, 115_200, False, "BluePill USART1 exact division"),
        ("f1_36m_115200", "F1", 36_000_000, 115_200, False, "BluePill USART2/3 round up"),
        ("f1_72m_9600", "F1", 72_000_000, 9_600, False, "BluePill USART1 standard low baud"),
        ("f1_36m_9600", "F1", 36_000_000, 9_600, False, "BluePill USART2/3 standard low baud"),
        ("f1_72m_921600", "F1", 72_000_000, 921_600, False, "BluePill USART1 high speed"),
        ("f1_72m_4m5_max", "F1", 72_000_000, 4_500_000, False, "F1 exact max f_CK/16"),
        ("f1_72m_5m_too_fast", "F1", 72_000_000, 5_000_000, False, "F1 rejected D<16"),
        ("f1_72m_1000_too_slow", "F1", 72_000_000, 1_000, False, "F1 rejected BRR>0xFFFF"),
        ("f1_72m_over8_invalid", "F1", 72_000_000, 115_200, True, "F103 lacks OVER8"),
        ("f1_zero_clock", "F1", 0, 115_200, False, "Zero clock rejected"),
        ("f1_zero_baud", "F1", 72_000_000, 0, False, "Zero baud rejected"),
        ("f4_50m_115200_o16", "F4", 50_000_000, 115_200, False, "BlackPill PCLK1 OVER16"),
        ("f4_100m_115200_o16", "F4", 100_000_000, 115_200, False, "BlackPill PCLK2 OVER16"),
        ("f4_100m_921600_o16", "F4", 100_000_000, 921_600, False, "BlackPill PCLK2 921600 OVER16"),
        (
            "f4_50m_3062500_exact_err_fail",
            "F4",
            50_000_000,
            3_062_500,
            False,
            "2.0408% error fails exact check despite floor permille=20",
        ),
        (
            "f4_50m99_carry_o16",
            "F4",
            815_840,
            1_000,
            False,
            "RM0383 fraction overflow carry USARTDIV=50.99 -> BRR=0x0330",
        ),
        (
            "f4_25m62_o16",
            "F4",
            409_920,
            1_000,
            False,
            "RM0383 §19.3.4 example USARTDIV=25.62 OVER16 -> 0x019A",
        ),
        (
            "f4_25m62_o8",
            "F4",
            204_960,
            1_000,
            True,
            "RM0383 §19.3.4 example USARTDIV=25.62 OVER8 -> 0x0195",
        ),
        ("f4_50m_115200_o8", "F4", 50_000_000, 115_200, True, "BlackPill PCLK1 OVER8"),
        (
            "f4_100m_921600_o8_direct_round",
            "F4",
            100_000_000,
            921_600,
            True,
            "Direct D=109 -> BRR=0x00D5 (not shifted 0x00D4)",
        ),
        ("f4_72m_9m_o8_max", "F4", 72_000_000, 9_000_000, True, "F4 exact max f_CK/8"),
        ("f4_100m_6m_o8_pass", "F4", 100_000_000, 6_000_000, True, "1.9608% <= 2% passes"),
        ("f4_50m_6m_o8_fail", "F4", 50_000_000, 6_000_000, True, "4.1667% > 2% fails"),
        ("f4_100m_1500_o8_overflow", "F4", 100_000_000, 1_500, True, "OVER8 D>0x7FFF rejected"),
        ("h7_8m_9600_o16_rm", "H7", 8_000_000, 9_600, False, "RM0433 §48.5.7 example 0x0341"),
        ("h7_8m_9600_o8_rm", "H7", 8_000_000, 9_600, True, "RM0433 §48.5.7 example 0x0681"),
        ("h7_48m_921600_o16_rm", "H7", 48_000_000, 921_600, False, "RM0433 §48.5.7 example 0x0034"),
        ("h7_48m_921600_o8_rm", "H7", 48_000_000, 921_600, True, "RM0433 §48.5.7 example 0x0064"),
        ("h7_120m_115200_o16", "H7", 120_000_000, 115_200, False, "H7 120 MHz kernel /1"),
        ("h7_120m_115200_o8", "H7", 120_000_000, 115_200, True, "H7 120 MHz kernel OVER8"),
        ("h7_120m_921600_o16", "H7", 120_000_000, 921_600, False, "H7 120 MHz 921600 OVER16"),
        ("h7_120m_7m5_o16_max", "H7", 120_000_000, 7_500_000, False, "H7 max f_pres/16"),
        ("h7_120m_15m_o8_max", "H7", 120_000_000, 15_000_000, True, "H7 max f_pres/8"),
        ("h7_120m_9m6_o16_fail", "H7", 120_000_000, 9_600_000, False, "H7 raw BRR<16 fails"),
        ("h7_120m_9m6_o8_fail", "H7", 120_000_000, 9_600_000, True, "H7 3.8462% > 2% fails"),
        (
            "h7_120m_1200_presc_div2",
            "H7",
            120_000_000,
            1_200,
            False,
            "Needs PRESC=/2 (D=100000 > 65535 at /1)",
        ),
        (
            "h7_120m_300_presc_div8",
            "H7",
            120_000_000,
            300,
            False,
            "Needs PRESC=/8 (D=50000 fits 16-bit BRR)",
        ),
        (
            "h7_120m_5_too_slow_all_presc",
            "H7",
            120_000_000,
            5,
            False,
            "Even PRESC=/256 exceeds 16-bit BRR",
        ),
    ]
    return [compute_uart_vector(*spec) for spec in specs]


def build_dma_conflict_vectors() -> list[DmaConflictVector]:
    """Return RM-derived DMA channel/stream conflict vectors for F1, F4, and H7."""
    return [
        DmaConflictVector(
            "f1_usart1_tx_vs_rx_ok",
            "F1",
            1,
            4,
            0,
            1,
            5,
            0,
            False,
            "RM0008 Table 78: USART1_TX ch4, USART1_RX ch5 do not conflict",
        ),
        DmaConflictVector(
            "f1_usart1_tx_vs_i2c2_tx_conflict",
            "F1",
            1,
            4,
            0,
            1,
            4,
            0,
            True,
            "RM0008 Table 78: both mapped to DMA1 channel 4",
        ),
        DmaConflictVector(
            "f1_usart3_rx_vs_spi1_tx_conflict",
            "F1",
            1,
            3,
            0,
            1,
            3,
            0,
            True,
            "RM0008 Table 78: both mapped to DMA1 channel 3",
        ),
        DmaConflictVector(
            "f4_same_stream_diff_chsel_conflict",
            "F4",
            2,
            2,
            2,
            2,
            2,
            3,
            True,
            "RM0383 Table 28: SPI1_TX (s2,ch2) and SPI1_RX (s2,ch3) share stream 2",
        ),
        DmaConflictVector(
            "f4_same_ctrl_diff_stream_ok",
            "F4",
            2,
            7,
            4,
            2,
            2,
            4,
            False,
            "RM0383 Table 28: USART1_TX (s7,ch4) and USART1_RX (s2,ch4) are independent",
        ),
        DmaConflictVector(
            "f4_diff_ctrl_same_stream_ok",
            "F4",
            1,
            5,
            4,
            2,
            5,
            4,
            False,
            "RM0383 Tables 27/28: DMA1 s5 and DMA2 s5 are independent controllers",
        ),
        DmaConflictVector(
            "h7_same_stream_diff_dmamux_req_conflict",
            "H7",
            1,
            0,
            42,
            1,
            0,
            41,
            True,
            "RM0433 Table 124: stream 0 owns one DMAMUX1 channel regardless of DMAREQ_ID",
        ),
        DmaConflictVector(
            "h7_diff_stream_usart1_tx_rx_ok",
            "H7",
            1,
            0,
            42,
            1,
            1,
            41,
            False,
            "RM0433 Table 124: usart1_tx_dma=42 on s0, usart1_rx_dma=41 on s1",
        ),
        DmaConflictVector(
            "h7_diff_ctrl_same_stream_ok",
            "H7",
            1,
            3,
            63,
            2,
            3,
            64,
            False,
            "RM0433 Table 124: DMA1 s3 (uart4_rx=63) vs DMA2 s3 (uart4_tx=64)",
        ),
    ]


def render_json_payload(
    uart_vecs: list[UartBaudVector], dma_vecs: list[DmaConflictVector]
) -> str:
    """Serialize golden vectors deterministically as UTF-8 JSON."""
    payload = {
        "schema_version": 1,
        "generator": "tests/models/gen_uart_vectors.py",
        "sources": [
            "RM0008 Rev 21 §27.3.4, §13.3.7 Table 78",
            "RM0383 Rev 4 §19.3.4, §9.3.3 Tables 27/28",
            "RM0433 Rev 9 §48.5.7, §48.8.14, §17.3.2 Table 124",
        ],
        "uart_baud_vectors": [asdict(v) for v in uart_vecs],
        "dma_conflict_vectors": [asdict(v) for v in dma_vecs],
    }
    return json.dumps(payload, indent=2) + "\n"


def render_c_header(
    uart_vecs: list[UartBaudVector], dma_vecs: list[DmaConflictVector]
) -> str:
    """Render pure C11 header containing static const golden vectors."""
    lines = [
        "/* AUTO-GENERATED by tests/models/gen_uart_vectors.py — DO NOT EDIT BY HAND. */",
        "#ifndef MDRV_TEST_UART_BAUD_VECTORS_H",
        "#define MDRV_TEST_UART_BAUD_VECTORS_H",
        "",
        "#include <stdbool.h>",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        "typedef enum {",
        "    MDRV_VEC_FAM_F1 = 0,",
        "    MDRV_VEC_FAM_F4 = 1,",
        "    MDRV_VEC_FAM_H7 = 2",
        "} mdrv_vec_family_t;",
        "",
        "typedef struct {",
        "    const char *label;",
        "    mdrv_vec_family_t family;",
        "    uint32_t f_ck_hz;",
        "    uint32_t baud;",
        "    bool over8;",
        "    bool expected_valid;",
        "    uint8_t expected_presc_code;",
        "    uint16_t expected_presc_div;",
        "    uint32_t expected_divisor_d;",
        "    uint16_t expected_brr;",
        "    uint32_t expected_actual_baud_floor;",
        "    uint32_t expected_err_permille_floor;",
        "} mdrv_uart_baud_vec_t;",
        "",
        "typedef struct {",
        "    const char *label;",
        "    mdrv_vec_family_t family;",
        "    uint8_t ctrl_a;",
        "    uint8_t stream_or_ch_a;",
        "    uint8_t req_a;",
        "    uint8_t ctrl_b;",
        "    uint8_t stream_or_ch_b;",
        "    uint8_t req_b;",
        "    bool expected_conflict;",
        "} mdrv_dma_conflict_vec_t;",
        "",
        "static const mdrv_uart_baud_vec_t k_mdrv_uart_baud_vectors[] = {",
    ]
    fam_enum = {"F1": "MDRV_VEC_FAM_F1", "F4": "MDRV_VEC_FAM_F4", "H7": "MDRV_VEC_FAM_H7"}
    for v in uart_vecs:
        lines.append(
            f'    {{"{v.label}", {fam_enum[v.family]}, {v.f_ck_hz}U, {v.baud}U, '
            f'{"true" if v.over8 else "false"}, {"true" if v.expected_valid else "false"}, '
            f"{v.expected_presc_code}U, {v.expected_presc_div}U, {v.expected_divisor_d}U, "
            f"0x{v.expected_brr:04X}U, {v.expected_actual_baud_floor}U, "
            f"{v.expected_err_permille_floor}U}},"
        )
    lines.extend(
        [
            "};",
            "",
            "static const size_t k_mdrv_uart_baud_vector_count =",
            "    sizeof(k_mdrv_uart_baud_vectors) / sizeof(k_mdrv_uart_baud_vectors[0]);",
            "",
            "static const mdrv_dma_conflict_vec_t k_mdrv_dma_conflict_vectors[] = {",
        ]
    )
    for d in dma_vecs:
        lines.append(
            f'    {{"{d.label}", {fam_enum[d.family]}, {d.ctrl_a}U, {d.stream_or_ch_a}U, '
            f"{d.req_a}U, {d.ctrl_b}U, {d.stream_or_ch_b}U, {d.req_b}U, "
            f'{"true" if d.expected_conflict else "false"}}},'
        )
    lines.extend(
        [
            "};",
            "",
            "static const size_t k_mdrv_dma_conflict_vector_count =",
            "    sizeof(k_mdrv_dma_conflict_vectors) / sizeof(k_mdrv_dma_conflict_vectors[0]);",
            "",
            "#endif /* MDRV_TEST_UART_BAUD_VECTORS_H */",
            "",
        ]
    )
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    """CLI entrypoint supporting --write and --check."""
    parser = argparse.ArgumentParser(description="Generate or verify UART/DMA golden vectors.")
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", action="store_true", help="Write golden vector JSON and C header")
    mode.add_argument("--check", action="store_true", help="Verify committed files match generator")
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=Path(__file__).resolve().parent / "vectors",
        help="Output directory for vector artifacts",
    )
    args = parser.parse_args(argv)

    uart_vecs = build_uart_vectors()
    dma_vecs = build_dma_conflict_vectors()
    json_text = render_json_payload(uart_vecs, dma_vecs)
    hdr_text = render_c_header(uart_vecs, dma_vecs)

    json_path = args.out_dir / "uart_baud_vectors.json"
    hdr_path = args.out_dir / "uart_baud_vectors.h"

    if args.write:
        args.out_dir.mkdir(parents=True, exist_ok=True)
        json_path.write_text(json_text, encoding="utf-8", newline="\n")
        hdr_path.write_text(hdr_text, encoding="utf-8", newline="\n")
        print(
            f"Wrote {len(uart_vecs)} UART vectors and {len(dma_vecs)} DMA vectors "
            f"to {args.out_dir}"
        )
        return 0

    mismatches: list[str] = []
    if not json_path.is_file() or json_path.read_text(encoding="utf-8") != json_text:
        mismatches.append(str(json_path))
    if not hdr_path.is_file() or hdr_path.read_text(encoding="utf-8") != hdr_text:
        mismatches.append(str(hdr_path))

    if mismatches:
        print(
            "error: generated vector drift detected in: " + ", ".join(mismatches),
            file=sys.stderr,
        )
        return 1
    print(f"gen_uart_vectors: OK ({len(uart_vecs)} UART, {len(dma_vecs)} DMA)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
