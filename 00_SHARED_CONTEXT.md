# 00 · SHARED CONTEXT — `mdrv` (STM32 bare-metal multi-driver)

> **Mọi agent đọc file này TRƯỚC khi làm bất cứ việc gì.**
> Nếu prompt riêng của agent mâu thuẫn với file này, file này thắng — trừ khi đã có ADR (đã Accepted) ghi đè.

---

## 1. Mục tiêu

Một repo driver ngoại vi dùng chung cho 3 board, truy cập **thanh ghi trực tiếp (bare-metal register)**, không HAL/LL:

`I2C · SPI · UART · DMA · CAN`

- **Một public API duy nhất**, nhiều backend theo họ chip, chọn lúc build (zero-cost, không vtable ở production).
- Thêm board/MCU mới phải là việc của < 1 ngày (có porting guide).
- Chất lượng là tính năng: static analysis, test, CI là deliverable ngang hàng với driver.

## 2. Board & MCU

| Board | MCU (mặc định) | Core | Clock tối đa | Family dir | Ghi chú |
|---|---|---|---|---|---|
| BluePill | STM32F103C8T6 | Cortex-M3 (không FPU) | 72 MHz (HSE 8 MHz + PLL) | `f1` | 64 KB flash (nhiều board thật 128 KB), 20 KB RAM. GPIO kiểu CRL/CRH + AFIO remap |
| BlackPill | STM32F411CEU6 (biến thể F401CC) | Cortex-M4F | 100 MHz (F401: 84 MHz) | `f4` | HSE 25 MHz trên board WeAct. **KHÔNG có peripheral CAN** |
| H743VIT6 | STM32H743VIT6 | **Cortex-M7** (FPU, I/D-cache) | 480 MHz | `h7` | LQFP100, DMAMUX, cache, SRAM nhiều domain |

> ⚠️ "H7" là **Cortex-M7**, không phải M4. BlackPill (F4x1) **không có CAN** → CAN chỉ cho BluePill và H743.
> Nếu board thật của bạn là biến thể khác (vd. F407 "Black"), đổi qua ADR.

## 3. Ma trận IP ngoại vi (điểm xuất phát — agent PHẢI xác minh lại bằng datasheet/RM của đúng part number)

| Peripheral | F1 (BluePill) | F4 (BlackPill) | H7 (H743) |
|---|---|---|---|
| I2C | IP **v1** (SR1/SR2/CCR/TRISE), I2C1–2 | IP **v1**, I2C1–3 | IP **v2** (TIMINGR/ISR/ICR/TXDR/RXDR), I2C1–4 |
| SPI | v1 (CR1/CR2/SR/DR), SPI1–2 | v1, SPI1–5 | v2 (CFG1/CFG2/CR2.TSIZE/CSTART, FIFO), SPI1–6 |
| UART | USART v1, USART1–3 | USART v1 (OVER8/16), USART1/2/6 | USART v2 (ISR/ICR/RDR/TDR, PRESC, FIFO), USART1–3,6 + UART4,5,7,8 |
| DMA | DMA1, kênh cố định, **không DMAMUX** | DMA1/2, stream × channel-select, FIFO | DMA1/2 (stream) + **DMAMUX1**, BDMA + DMAMUX2 (stretch) |
| CAN | bxCAN `CAN1` (chung SRAM với USB) | **N/A** | FDCAN1/2 (Message RAM) |

Hệ quả thiết kế: **IP-version quyết định file port**, không phải tên chip.
`i2c_v1.c` / `spi_v1.c` / `uart_v1.c` dùng chung F1+F4; `*_v2.c` cho H7; DMA có 3 backend (`dma_f1`, `dma_f4`, `dma_h7`).

## 4. Quyết định kỹ thuật đã chốt (đổi bằng ADR)

- **Ngôn ngữ**: C11 (`-std=c11`) cho thư viện. Header phải include được từ C++17 (`extern "C"`).
- **Toolchain**: Arm GNU Toolchain `arm-none-eabi-gcc` (pin version, ≥ 12). CMake ≥ 3.25 + Ninja + `CMakePresets.json`. Clang là compiler phụ (diagnostics + clang-tidy).
- **CPU flags**:
  - F1: `-mcpu=cortex-m3 -mthumb`
  - F4: `-mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard`
  - H7: `-mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard`
- **Header thanh ghi**: được dùng **CMSIS-Core + CMSIS Device header** (chỉ là định nghĩa thanh ghi/bitmask/IRQn), vendored hoặc submodule, pin commit + ghi license. **Cấm**: STM32 HAL, LL, StdPeriph, code CubeMX.
- **Cấm trong `src/`**: `malloc/free`, đệ quy, VLA, `printf/stdio`, `float/double`, vòng chờ phần cứng không timeout, global mutable ẩn (state nằm trong handle do caller cấp), `#ifdef` theo *board* (chỉ được theo family / IP-version / caps).
- **Register access** chỉ qua helper trong `src/port/common/reg.h` (có `volatile`, RMW đặt tên rõ ràng).
- **Clock**: driver không hardcode tần số; hỏi board qua `board_periph_clock_hz()`.
- **Pinmux**: do BSP làm; driver không đụng GPIO (ngoại lệ: hook bus-recovery I2C).
- **RTOS-agnostic**: hook tuỳ chọn cho critical-section, tick, wait.
- **Ngôn ngữ văn bản**: code, comment, commit, docs trong repo = English. Báo cáo/handoff gửi người dùng = tiếng Việt.

## 5. Layout repo mục tiêu

```
mdrv/
├─ include/mdrv/              # PUBLIC API (portable, không lộ CMSIS)
│  ├─ status.h types.h board.h caps.h(generated)
│  └─ i2c.h spi.h uart.h dma.h can.h
├─ src/
│  ├─ core/                   # ringbuf, timeout, status_str, critical section
│  ├─ i2c/ spi/ uart/ dma/ can/   # logic portable + *_port.h (private)
│  └─ port/
│     ├─ common/              # reg.h, rcc_periph.h, nvic.h, cache.h
│     ├─ f1/ f4/ h7/          # backend mức thanh ghi
├─ boards/{bluepill,blackpill,h743vit6}/   # startup, .ld, clock, pinmux, board_config.h, openocd cfg
├─ third_party/               # cmsis_core, cmsis_device_{f1,f4,h7}
├─ examples/  tests/{unit,component,static,mocks,models,hil}  tools/  ci/
├─ docs/{adr,design,hw,handoff,requests,quality}
├─ cmake/  CMakeLists.txt  CMakePresets.json
├─ .github/workflows/  .clang-format  .clang-tidy  .pre-commit-config.yaml  .editorconfig
└─ AGENTS.md  CODEOWNERS  CHANGELOG.md
```

## 6. Ownership (tránh conflict)

| Khu vực | Owner |
|---|---|
| `include/`, `src/core/`, `boards/`, `third_party/`, `CMakeLists.txt`, `CMakePresets.json`, `cmake/{toolchain,boards}*.cmake`, `docs/adr`, `docs/design`, `AGENTS.md` | **A1 Architect** |
| `src/{i2c,spi,uart,dma,can}/`, `src/port/**`, `examples/`, `docs/hw/`, `tests/unit/drivers/**` | **A2 Drivers** |
| `tests/` (hạ tầng, mocks, models, static, hil), `tools/`, `ci/`, `.github/`, mọi file cấu hình lint/format, `cmake/{warnings,sanitizers,coverage}.cmake`, `docs/quality` | **A3 Quality** |

- `tests/unit/drivers/**`: A2 **viết** test, A3 **review & gate**.
- Cần sửa ngoài vùng của mình → tạo `docs/requests/REQ-<from>-<to>-NNN.md` (lý do, thay đổi mong muốn, ảnh hưởng, ưu tiên). Owner trả lời trong cùng file (`Status: Accepted | Rejected + lý do`) ở commit kế tiếp. **Không tự sửa file của agent khác.**

## 7. Phases & gates

| Phase | A1 Architect | A2 Drivers | A3 Quality | Gate |
|---|---|---|---|---|
| **P0 Foundation** | skeleton, CMake, 3 board boot (clock, SysTick, LED), **API v0.1 freeze**, ADR nền | đọc RM, `docs/hw/*` register notes, capability matrix, bảng DMA map (draft) | warnings, format, tidy, cppcheck, scripts, Docker image, CI chạy trên skeleton | API v0.1 freeze; CI xanh trên skeleton cho 3 board |
| **P1 Vertical slice** | review API usage, **Refactor #1** | **UART (poll/IRQ/DMA) + DMA core** cho 3 board | register fakes + UART model, bật coverage gate | UART echo example build 3 board; test xanh |
| **P2** | review | **SPI, I2C** | models SPI/I2C, golden vectors | idem |
| **P3** | review, **Refactor #2** | **CAN** (F1 bxCAN, H7 FDCAN; BlackPill = N/A) | CAN model, loopback tests | idem |
| **P4 Hardening** | **Refactor #final**, ARCHITECTURE.md, porting guide, v1.0 | errata pass, `docs/hw/status.md` | deep analysis, mutation, size/stack budget, release pipeline | tag `v1.0.0` |

Phase chỉ đóng khi: DoD (mục 8) đạt **và** có file handoff.

## 8. Definition of Done (mọi thay đổi)

1. Build sạch 3 board × {Debug, Release}, **0 warning** (`-Werror`).
2. clang-tidy + cppcheck: **0 finding mới**. Mọi suppression có comment `NOLINT(check): lý do — ADR/ISSUE-id`.
3. Unit/component test pass; coverage không giảm; sanitizer host sạch.
4. Public API có Doxygen; có example build được; size diff được báo cáo.
5. Không vi phạm layering (`tools/check_layers.py`).
6. Quyết định thiết kế đáng kể có ADR.

## 9. Quy tắc làm việc

1. **Không bịa thanh ghi/bit/địa chỉ.** Lấy từ CMSIS device header; hành vi lấy từ RM. Trình tự đặc biệt phải comment kèm mục RM (vd. `/* RM0008 §26.x */`). Không chắc → ghi vào `docs/hw/open-questions.md`, không đoán.
2. **Không có phần cứng thật trong môi trường agent.** Code chưa chạy trên chip phải đánh dấu `UNTESTED-HW` trong `docs/hw/status.md` (bảng periph × board × mode × {UNTESTED-HW, SIM-OK, HIL-OK}). Không tuyên bố "đã chạy được trên board".
3. **Không dừng để hỏi người dùng** trừ blocker thật. Ghi giả định thành ADR (`Status: Proposed`) rồi làm tiếp.
4. Commit nhỏ, Conventional Commits, mỗi commit build được, 1 mối quan tâm/commit (PR gợi ý < 400 dòng diff).
5. Khi kết thúc phase tạo `docs/handoff/A<n>-P<k>.md`: **Done / Not done / Decisions (ADR ids) / Risks / Requests cho agent khác / Metrics (size, coverage, warnings)**.
6. Báo cáo cuối phase gửi người dùng bằng tiếng Việt, ≤ 25 dòng.

## 10. Tài liệu tham chiếu (agent tự tra số hiệu đúng, không dùng từ trí nhớ cho errata)

- Reference manual: RM0008 (F103), RM0383 (F411) / RM0368 (F401), RM0433 (H743).
- Programming manual: PM0056 (Cortex-M3), PM0214 (Cortex-M4/M7). Arm ARMv7-M Architecture Reference Manual.
- Datasheet + **errata sheet** của *đúng* part number — tra trên st.com, ghi số hiệu vào `docs/hw/sources.md`.
