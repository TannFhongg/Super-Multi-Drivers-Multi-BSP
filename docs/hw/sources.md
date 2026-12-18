# Hardware sources — reference manuals, datasheets and errata sheets

All documents were downloaded from `https://www.st.com/resource/en/<type>/<slug>.pdf`
on 2026-12-18 and converted to text locally for section lookup. Register/bit names were
cross-checked against the CMSIS device headers vendored by A1 in `third_party/`
(`cmsis_device_f1`, `cmsis_device_f4`, `cmsis_device_h7`, `cmsis_core`).

| Family / Part | Document | Revision / date | Used for |
|---|---|---|---|
| STM32F103C8T6 (BluePill, medium-density, 64 KB flash) | **RM0008** Reference manual — STM32F101xx…F107xx | Rev 21, February 2021 | I2C v1, SPI v1, USART v1, DMA1, bxCAN, RCC, AFIO remap |
| STM32F103C8T6 | **DS5319** Datasheet — STM32F103x8/xB medium-density | Rev 20 | Pin definitions / alternate functions (Table 5), package pins |
| STM32F103C8T6 | **ES096** Errata sheet — STM32F101x8/B, F102x8/B, F103x8/B medium-density | Rev 15, March 2022 | Device limitations & workarounds for medium-density parts |
| STM32F103 (other densities, cross-check only) | ES0340 (high-density, Rev 17), ES0348 (low-density, Rev 10), ES0346 (XL-density, Rev 7) | June 2022 / June 2022 / July 2022 | Not applicable to C8; listed only to avoid mixing densities |
| STM32F411CEU6 (BlackPill, F411xC/xE) | **RM0383** Reference manual — STM32F411xC/E | Rev 4, May 2025 | I2C v1 + FLTR, SPI v1, USART v1 with OVER8, DMA1/DMA2 stream×CHSEL, RCC |
| STM32F411CEU6 | **DS10314** Datasheet — STM32F411xC/xE | Rev 8 | Pin definitions / AF mapping (Table 8/9) |
| STM32F411CEU6 | **ES0287** Errata sheet — STM32F411xC/xE | Rev 6, February 2025 | Device limitations & workarounds |
| STM32F401 (variant noted in 00 §2, cross-check only) | RM0368 Reference manual — STM32F401xB/C, F401xD/E | Rev 6, January 2025 | Cross-check of I2C FLTR / OVER8 presence; not a target board |
| STM32H743VIT6 (LQFP100) | **RM0433** Reference manual — STM32H742, H743/753, H750 value line | Rev 9, October 2026 | I2C v2, SPI v2, USART v2, DMA1/2 + DMAMUX1, BDMA + DMAMUX2, FDCAN, RCC kernel clocks, memory map |
| STM32H743VIT6 | **DS12110** Datasheet — STM32H742xI/G, H743xI/G, H750xB, H753xI | Rev 11 | Pin definitions / AF mapping (Table 10) |
| STM32H743VIT6 | **ES0392** Errata sheet — STM32H742xI/G, H743xI/G, H750xB, H753xI | Rev 16, October 2026 | Device limitations & workarounds |

## Revision / silicon notes

- **Silicon revision of the physical boards is unknown** in this environment. Errata
  items are recorded in `docs/hw/errata-f1.md`, `errata-f4.md`, `errata-h7.md` with the
  revision applicability from the errata summary tables; no board has been run (status
  `UNTESTED-HW`). When a board is available, read `DBGMCU_IDCODE.REV_ID` and record it
  in `docs/hw/open-questions.md` (OQ-01).
- **F103C8T6** is covered by ES096 (STM32F103x8/B). ES0340/ES0348/ES0346 cover other
  densities and must not be applied to the BluePill part.
- **F411CEU6** is covered by ES0287. The F401 variant (00 §2) would use RM0368 and its
  own errata; the BlackPill target is F411CEU6.
- **RM0433 Rev 9** (October 2026) is the revision available from st.com at the time of
  writing; earlier revisions have different section numbers for some RCC registers. All
  section references in `docs/hw/` are to the revisions in the table above.

## Programming manuals

- PM0214 (STM32F3/F4/F7 Cortex-M4 programming manual) and the Armv7-M Architecture
  Reference Manual for NVIC/SCB/D-cache semantics (cache maintenance by address is
  described in CMSIS-Core `mprofile/armv7m_cachel1.h`, used via `src/port/common/cache.h`).
- PM0075 / PM0068 (F1 flash programming) — only relevant to BSP flash latency; owned by
  A1 (`docs/design/clock-tree-*.md`).

## Local working copies

The PDFs and extracted text used during P0 are in a scratch directory outside the repo
(not committed). Only the references above are recorded here; no vendor file is copied
into the repository.
