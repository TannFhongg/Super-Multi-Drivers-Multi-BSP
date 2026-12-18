# 05 · PROJECT RULES — Bộ quy tắc dự án `mdrv` (bản tổng hợp)

> **Trạng thái hiện tại**: bộ quy tắc **đã được định nghĩa** trong `00_SHARED_CONTEXT.md` → `04_AGENT_PROMPTS.md`, và được tổng hợp lại trong file này để tra cứu nhanh. **Chưa có** file thực thi trong codebase (`AGENTS.md`, `CODEOWNERS`, cấu hình lint/CI…) — các file đó là deliverable Phase P0 của A1/A3.
>
> **Thứ tự ưu tiên khi mâu thuẫn**: `00_SHARED_CONTEXT.md` > ADR `Accepted` > `01/02/03_AGENT_*.md` > `04_AGENT_PROMPTS.md` > file này. File này không tạo ra luật mới; nếu thấy khác biệt, `00_SHARED_CONTEXT.md` thắng.

---

## 1. Quy tắc về phạm vi & mục tiêu

- Repo `mdrv`: thư viện driver bare-metal đa ngoại vi cho `I2C · SPI · UART · DMA · CAN`.
- Board/MCU mục tiêu: **BluePill** (STM32F103C8T6, Cortex-M3, không FPU), **BlackPill** (STM32F411CEU6, Cortex-M4F, **không có CAN**), **H743VIT6** (STM32H743VIT6, **Cortex-M7**, FPU + cache).
- Chỉ truy cập **thanh ghi trực tiếp** qua CMSIS-Core + CMSIS Device header (định nghĩa thanh ghi/bitmask/IRQn). **Cấm** HAL, LL, StdPeriph, code CubeMX.
- **IP-version quyết định file port, không phải tên chip**: F1/F4 dùng chung `i2c_v1`/`spi_v1`/`uart_v1`; H7 dùng `*_v2`; DMA có `dma_f1`/`dma_f4`/`dma_h7`; CAN có `can_bxcan` (F1) và `can_fdcan` (H7).
- Một public API duy nhất, binding lúc build, **không vtable ở production**.
- Tính năng không hỗ trợ ở family/board/part → `MDRV_ERR_UNSUPPORTED` (hoặc lỗi compile theo `caps.h`), **không lặng lẽ bỏ qua** và không emulate trái ngữ nghĩa API.
- Chất lượng (static analysis, test, CI) là **deliverable ngang hàng** với driver.

---

## 2. Quy tắc về ownership & cộng tác

| Vùng | Owner |
|---|---|
| `include/`, `src/core/`, `boards/`, `third_party/`, `CMakeLists.txt`, `CMakePresets.json`, `cmake/{toolchain,boards}*.cmake`, `docs/adr`, `docs/design`, `AGENTS.md`, `CODEOWNERS` | **A1 Architect** |
| `src/{i2c,spi,uart,dma,can}/`, `src/port/**`, `examples/`, `docs/hw/`, `tests/unit/drivers/**` | **A2 Drivers** |
| `tests/` hạ tầng (support, mocks, models, static, fuzz, hil, unit/core, unit/tools), `tools/`, `ci/`, `.github/`, cấu hình lint/format, `cmake/{warnings,sanitizers,coverage}.cmake`, `docs/quality/` | **A3 Quality** |

- **Chỉ sửa file trong vùng ownership của mình**; kể cả sửa 1 dòng ngoài vùng cũng phải hỏi qua REQ.
- Cần thay đổi ngoài vùng → tạo `docs/requests/REQ-<from>-<to>-NNN.md` (lý do, thay đổi mong muốn, ảnh hưởng, ưu tiên). Owner trả lời trong cùng file ở commit kế tiếp: `Status: Accepted | Rejected + lý do`.
- A2 viết test driver (`tests/unit/drivers/**`); A3 cung cấp hạ tầng và **review & gate**; A3 không tự sửa test của A2, A2 không tự sửa tool của A3.
- Không dừng để hỏi người dùng trừ blocker thật. Giả định → ADR `Proposed` (A2/A3 đề xuất A1 qua REQ) hoặc `docs/quality/decisions-pending.md` (A3) rồi làm tiếp.
- **Không bịa** thanh ghi/bit/địa chỉ/hành vi/errata; **không bịa** kết quả test/CI/HIL.
- Không tuyên bố "đã chạy trên phần cứng thật" khi chưa có log HIL. Trạng thái phần cứng: `UNTESTED-HW` / `SIM-OK` / `HIL-OK` (chỉ A2 cập nhật `docs/hw/status.md`; A3 cung cấp bằng chứng HIL).
- Ngôn ngữ: code, comment, commit, tài liệu trong repo = **English**; báo cáo/handoff gửi người dùng = **tiếng Việt**, ≤ 25 dòng.

---

## 3. Quy tắc kiến trúc & layering

```
examples ──► include/mdrv/*.h (public, chỉ stdint/stddef/stdbool)
                  ▲
src/<periph>/ (portable logic) ──► src/<periph>/<periph>_port.h (private)
                  │
                  ▼
src/port/<family>/ (mức thanh ghi) ──► CMSIS device header + src/port/common
boards/<board>/ ──► include/mdrv/board.h + src/port/common
```

- Public header `include/mdrv/**`: không lộ CMSIS, không lộ port private.
- `src/<periph>/` (portable): **cấm** CMSIS, `src/port/**`, `boards/**`, private header khác; không gọi `board_*` trực tiếp.
- `src/port/<family>/`: **cấm** include family khác, `boards/**`, private của ngoại vi khác.
- `boards/**`: chỉ dùng `board.h` + `src/port/common` + CMSIS; không gọi driver.
- `examples/**`: chỉ dùng public API (`mdrv/*`, `board.h`).
- **Cấm `#ifdef BOARD_*` / giá trị board trong `src/`**; chỉ phân nhánh theo family / IP-version / capability (`MDRV_FAMILY_*`, `MDRV_IP_*`, `MDRV_HAS_*`).
- Handle do caller cấp (`static mdrv_uart_t u;`), không `malloc`; config là `const struct` + designated initializer; driver copy config vào handle khi `init`.
- Buffer async là **borrowed** của caller, phải sống tới khi có callback `COMPLETE/ERROR/ABORTED`.
- Không thêm abstraction "cho tương lai"; rule of three mới trích helper dùng chung.

---

## 4. Quy tắc về sự thật phần cứng & tài liệu

- Thanh ghi/bit/địa chỉ/IRQn: lấy từ **CMSIS device header đúng part**.
- Hành vi, trình tự clear flag, điều kiện bật/tắt, giới hạn tần số: lấy từ **Reference Manual đúng family/part**.
- Errata: lấy từ **errata sheet đúng part number + revision**; ghi nguồn (RM/PM/DS/ES + revision) vào `docs/hw/sources.md`.
- Mọi block trình tự đặc biệt phải comment kèm mục RM, ví dụ `/* RM0008 §<mục> — ... */`.
- Không chắc → ghi vào `docs/hw/open-questions.md` kèm giả định tạm và ảnh hưởng; **không đoán**.
- `docs/hw/` (A2 sở hữu): `sources.md`, register notes, `capability-matrix.md`, `dma-map.md`, `timing-<periph>.md`, `clock-requirements.md`, `pinmap-<board>.md`, `open-questions.md`, `status.md`.
- Quyết định thiết kế có đánh đổi → ADR (MADR) trong `docs/adr/`; A2/A3 không tự ghi, gửi REQ cho A1.

---

## 5. Quy tắc lập trình C11 (bắt buộc trong `src/` và `include/`)

### 5.1 Ngôn ngữ & bộ nhớ

- Chuẩn C11 (`-std=c11`); header public include được từ C++17 (`extern "C"`).
- Dùng `<stdint.h>`/`<stddef.h>`/`<stdbool.h>`; kích thước thanh ghi `uint32_t`, độ dài `size_t`; không dùng `int` trần cho dữ liệu thanh ghi/độ dài.
- **Cấm**: `malloc/calloc/realloc/free`, VLA, đệ quy, `stdio`/`printf`/`snprintf`, `float/double` (kể cả hằng số thực), `setjmp/longjmp`, `alloca`.
- `<string.h>` chỉ dùng `memset/memcpy/memmove/memcmp`; không dùng họ `str*`.
- Cấm biến `static` mutable ẩn (state phải nằm trong handle); chỉ cho phép `static const` bảng tra.
- Inline assembly tùy tiện bị cấm; chỉ `__NOP/__DMB/__DSB/__ISB` qua CMSIS-Core/helper.
- Mọi phép tính timing dùng số nguyên, trung gian `uint64_t` khi cần tránh tràn, có làm tròn và kiểm tra range.
- Không mảng lớn trên stack, đặc biệt trong ISR; `_Static_assert` cho kích thước handle priv vs public, alignment DMA, layout Message RAM.

### 5.2 Thanh ghi & phần cứng

- Mọi truy cập thanh ghi qua helper trong `src/port/common/reg.h` (có `volatile`, RMW tên rõ ràng).
- Không tự định nghĩa địa chỉ peripheral; không dùng struct overlay/bitfield C cho layout thanh ghi; không dereference con trỏ thanh ghi trong logic portable.
- Mọi block trình tự đặc biệt phải trích RM trong comment.
- Không có vòng chờ phần cứng không timeout: mọi wait/poll dùng helper timeout của `src/core` + `timeout_ms` của API; hết hạn → `MDRV_ERR_TIMEOUT` và dọn flag/trạng thái phần cứng an toàn.
- Không hardcode tần số clock; lấy qua `board_periph_clock_hz(periph, instance)` tại `init`; H7 dùng đúng kernel clock sau mux.
- Bật/tắt/reset clock ngoại vi qua `src/port/common/rcc_periph.h`; pinmux/AF/GPIO do BSP (A1) làm. Ngoại lệ duy nhất: hook bus-recovery I2C của BSP.
- Nếu clock hiện tại không cho cấu hình hợp lệ (vượt range, baud error quá ngưỡng, bitrate vô nghiệm) → trả lỗi trước khi bật peripheral.
- `deinit` đưa ngoại vi về trạng thái an toàn, tắt DMA/IRQ/peripheral, reset state handle; idempotent theo đặc tả API.

### 5.3 ISR, callback & đồng thời

- Biến chia sẻ ISR/task phải `volatile` đúng chỗ; state transition trong critical section ngắn, **không chờ phần cứng/không gọi hàm blocking trong critical section**.
- Callback chạy trong **ISR context**; đúng **1 lần** cho mỗi async transfer; không gọi callback đồng bộ trong hàm API trừ khi API ghi rõ.
- `abort` phải an toàn khi race với ISR: dừng phần cứng, dọn flag, callback `ABORTED` tối đa 1 lần.
- IRQ glue nằm trong `src/port/<fam>/irq_*.c`, bọc `MDRV_<P>_DEFINE_IRQ_HANDLERS` (mặc định ON, tắt được); handler vector dùng chung phải kiểm tra flag từng instance.
- Public API phải ghi nhãn `ISR-safe / task-safe / not-reentrant`.

### 5.4 DMA & cache (đặc biệt H7)

- Dùng chung lớp DMA `src/dma/` + backend family; driver không tự cấu hình kênh DMA riêng.
- Bảng map request/channel/stream/DMAMUX tĩnh, có nguồn RM; xung đột kênh/stream → `MDRV_ERR_BUSY` (theo status đã chốt), không ghi đè cấu hình đang dùng.
- H7: DMA1/DMA2 **không** truy cập DTCM/ITCM; BDMA chỉ SRAM4; buffer DMA đặt trong `.dma_buffer` (linker A1), align 32 B, non-cacheable bằng MPU (A1). Kiểm tra bằng `mdrv_dma_buf_check`.
- TX: clean D-cache trước khi bật DMA. RX: invalidate sau khi DMA xong (trước khi đọc). `mdrv_dma_cache_*` là no-op trên M3/M4, clean/invalidate trên M7.
- Disable DMA đúng trình tự RM (clear EN, chờ EN=0, clear flags); abort/error flush đúng cách, không để kênh treo.

### 5.5 Chất lượng code

- Ngưỡng cấu trúc (A3 enforce): **CCN ≤ 10, hàm ≤ 60 dòng, file ≤ 600 dòng, tham số ≤ 5, lồng ≤ 3 cấp**. Ngoại lệ phải có ADR.
- Naming: public `mdrv_*` / `MDRV_*` / `mdrv_*_t`; static/local `snake_case`; macro/hằng `UPPER_SNAKE`; file `snake_case`.
- Comment giải thích **why**, không kể lại code; không để `TODO/FIXME` không gắn issue/ADR.
- Refactor tách commit/PR khỏi feature, hành vi không đổi, test chỉ thêm; trước khi refactor lớn phải có characterization test.

---

## 6. Quy tắc thiết kế public API (A1 chốt, freeze v0.1 ở P0)

1. **Dễ dùng đúng, khó dùng sai**: id riêng từng ngoại vi, enum thay số thô, `const` mọi con trỏ đọc, `MDRV_NODISCARD` trên hàm trả status.
2. **Nhất quán 5 ngoại vi**: cùng pattern `init/deinit/transfer(blocking)/transfer_async/abort/callback`; thứ tự tham số `(handle, …, buf, len, timeout_ms)`.
3. **Caller-owned memory**: handle là storage caller cấp, `_Static_assert` port state ≤ public storage.
4. **Config tách khỏi handle**, có `MDRV_<P>_CONFIG_DEFAULT`.
5. **Một error model**: mọi hàm trả `mdrv_status_t`; validate tham số ở biên API; `MDRV_ASSERT` cấu hình được.
6. **Transfer mode là dữ liệu**: `MDRV_XFER_POLL | IRQ | DMA`; DMA bind bằng `mdrv_dma_t *` trong config.
7. **Callback trong ISR** được ghi rõ trong Doxygen; nhãn `ISR-safe/task-safe/not-reentrant`.
8. **Ownership buffer**: buffer async sống tới complete/abort; ràng buộc DMA (align, vùng nhớ) kiểm tra và trả `MDRV_ERR_ARG`.
9. **Capability-driven**: không hỗ trợ → `MDRV_ERR_UNSUPPORTED`.
10. **SemVer + deprecation**: `mdrv/version.h`, `CHANGELOG.md`, `MDRV_DEPRECATED` tồn tại ≥ 1 minor.
11. **Bus + device split** cho SPI/I2C: cấu hình bus tách cấu hình thiết bị (mode, tốc độ, CS hook).

Ngữ nghĩa **bắt buộc** được chốt trong P0 và test: thứ tự ưu tiên lỗi; `timeout_ms = 0`; zero-length transfer; gọi khi busy; `abort` khi idle; `deinit` khi đang async; callback đúng 1 lần + thứ tự event; `cb == NULL`; mức đồng bộ của `abort`; trạng thái handle sau lỗi.

Không sửa public header để chiều theo chi tiết thanh ghi một family; không tự thêm status/API trong `src/`. Thiếu gì → REQ cho A1.

---

## 7. Quy tắc static analysis, compiler & tooling

- Toolchain pin một nguồn (`ci/toolchain-versions.env`), container pin digest, GitHub Actions pin full SHA; mọi tool Python chạy được trên Windows/Linux, ưu tiên stdlib, không `shell=True`.
- **Compiler matrix**: 3 board × {Debug, Release} với `arm-none-eabi-gcc`; host test với GCC + Clang; **0 warning** với `-Werror`; `-Wconversion -Wsign-conversion -Werror=implicit-function-declaration -Werror=int-conversion -Werror=incompatible-pointer-types`.
- `mdrv_warnings` (A3 cung cấp qua `cmake/warnings.cmake`) link vào mọi target; `third_party/` include dạng SYSTEM nhưng không che warning từ code của repo.
- **clang-tidy** + **cppcheck** + **GCC `-fanalyzer`** (phạm vi define trong docs/quality): **0 finding mới**; CI chạy warnings-as-errors; không auto-apply fixes.
- Header public phải **self-contained**: compile riêng từng header bằng C11 và C++17, `-Werror -pedantic-errors`, include 2 lần idempotent, không kéo CMSIS.
- Negative compile tests cho các bất biến compile (instance không tồn tại, CAN trên BlackPill, kiểu sai bị API cấm).
- Script enforce: `check_layers.py`, `check_forbidden.py`, `check_suppressions.py`, `check_headers.py`, `check_negative_compile.py`, `check_complexity.py`, `check_analyzed_files.py`, `check_symbols.py` (không undefined `malloc/free/printf/__aeabi_d*/__aeabi_f*/_sbrk`, không lẫn port family khác).
- **Suppression policy**: mọi suppression phải đúng format `NOLINT(check): reason — ADR/ISSUE-id`; cấm file-level disable, cấm tắt nhóm check rộng, cấm `-Wno-*` toàn cục, cấm `// NOLINT` không lý do.
- **Cấm nới gate để merge**: `-w`, `-Wno-error`, `|| true`, `continue-on-error`, exclude file khỏi coverage không ADR.
- Mỗi file `src/**/*.c` phải có trong ít nhất một compile DB được phân tích.

---

## 8. Quy tắc test, coverage & bằng chứng

- Test tầng: unit portable (fake port) → port/register-level (register shim) → static/negative compile → protocol/component model → fuzz → HIL.
- Test phải **tất định**, độc lập thứ tự, không `sleep`/wall-clock, seed cố định, fake tick tiến theo bước; fail message đủ debug (file:line, expected/actual, seed).
- Test **hành vi theo RM**, không test implementation; không mock chính hàm đang test; fake/model không được viết theo code driver.
- Golden vector (baud/BRR, I2C CCR/TIMINGR, SPI prescaler, CAN bit timing, filter mask/id) sinh độc lập từ công thức RM bằng Python/script, lưu provenance.
- Mọi happy path + error path + arg sai + state sai + busy + timeout + unsupported + abort giữa transfer + callback đúng 1 lần phải được test.
- **Sanitizer** ASan + UBSan (`-fno-sanitize-recover=all`) sạch trên host; finding = fail, không suppress.
- **Coverage** đo `src/core` + `src/<periph>` (portable): P1 ≥ 75% line; P2 ≥ 85% line; P3+ ≥ 90% line **và** ≥ 80% branch; 100% nhánh hàm timing/bitrate; có ratchet baseline, không giảm.
- Fuzz smoke mỗi PR, nightly dài; mutation ≥ 70% ở P4 hoặc checklist thủ công có log (không tuyên bố số nếu chưa chạy).
- HIL: script + wiring rõ ràng, không chạy trên GitHub-hosted mặc định; chỉ chuyển `HIL-OK` khi có log thật đúng commit/board; skipped không phải pass.
- Báo cáo size/stack (`-fstack-usage`, map, `.su`) theo board/build/module; vượt budget phải có ADR.

---

## 9. Quy tắc CI/CD & release

- Một required check duy nhất: `ci-required` (depend on mọi job gate; fail nếu bất kỳ job bắt buộc fail, không tính skipped là pass).
- Workflow `ci.yml` chạy tối thiểu: format/hygiene, python-tools, build-boards (3×2), host-tests (GCC/Clang, sanitizer, coverage), static-analysis, size-and-stack, docs, `ci-required`.
- `nightly.yml`: fuzz dài, scan-build/`-fanalyzer` sâu, mutation, coverage trend, HIL self-hosted optional.
- `release.yml`: chỉ chạy từ tag `v*` sau khi gate xanh trên đúng tag; artifact `.elf .bin .hex .map` + `SHA256SUMS` + size report + release note; kiểm tra version khớp `version.h`/`CHANGELOG`; không publish nếu gate fail.
- GitHub Actions: permissions tối thiểu, `timeout-minutes`, concurrency hủy run PR cũ; không chạy code PR không tin cậy với quyền ghi/secret (`pull_request_target` + checkout PR bị cấm).
- Branch protection: chỉ merge qua `ci-required`; bypass khẩn cấp phải có ghi chú + follow-up.
- PR template có mô tả, loại thay đổi, ảnh hưởng API/ABI, lệnh đã chạy + kết quả, size/coverage diff, ghi chú `UNTESTED-HW`, checklist DoD.
- Không che flake bằng retry; tìm nguyên nhân (time, race, path, locale) và sửa harness/test.

---

## 10. Quy tắc Git, commit & handoff

- Mỗi agent làm trên nhánh riêng (`agent/a<n>-p<k>`); không làm trên `master`/`main`, không push trừ khi được yêu cầu.
- Commit nhỏ, **Conventional Commits**, mỗi commit build được, 1 mối quan tâm/commit; refactor tách khỏi feature; PR gợi ý < 400 dòng diff.
- Không commit secret, build artifact, file rác; chỉ stage file trong ownership của mình.
- Kết thúc mỗi phase tạo `docs/handoff/A<n>-P<k>.md`: **Done / Not done / Decisions (ADR ids) / Risks / Requests cho agent khác / Metrics (size, coverage, warnings, tests...)**.
- Phase chỉ đóng khi DoD đạt **và** có handoff; báo cáo cuối phase gửi người dùng bằng tiếng Việt, ≤ 25 dòng.

### Definition of Done (mọi thay đổi)

1. Build sạch 3 board × {Debug, Release} (trừ CAN theo `MDRV_HAS_CAN`), **0 warning** (`-Werror`).
2. clang-tidy + cppcheck (+ `-fanalyzer` theo phạm vi): **0 finding mới**; suppression hợp lệ.
3. Unit/port test pass; coverage không giảm; sanitizer host sạch.
4. Public API dùng đúng hợp đồng, có Doxygen; example build được; size diff được báo cáo.
5. Không vi phạm layering (`tools/check_layers.py` = 0); không sửa file ngoài ownership.
6. Quyết định thiết kế đáng kể có ADR; mọi hằng/thanh ghi/trình tự có nguồn RM/DS/ES; `docs/hw/status.md` trung thực.

---

## 11. Quy tắc theo phase

| Phase | Mục tiêu chính | Gate đóng phase |
|---|---|---|
| **P0 Foundation** | Skeleton, CMake/presets, 3 board boot (clock/SysTick/LED), API v0.1 freeze, ADR nền, tooling/CI trên skeleton, `docs/hw` nền, DMA map draft | API v0.1 freeze; CI xanh trên skeleton 3 board; handoff A1/A2/A3-P0 |
| **P1 Vertical slice** | DMA core + UART (poll/IRQ/DMA) 3 board; register fakes + UART model; Refactor #1 cuối phase | UART echo build 3 board; test xanh; coverage P1 ≥ 75% line; handoff |
| **P2** | SPI + I2C 3 board; model/golden vectors; coverage P2 ≥ 85% | Build + test xanh; gate coverage; handoff |
| **P3** | CAN: bxCAN F1 + FDCAN H7 (BlackPill N/A); CAN model; Refactor #2 cuối phase | Build BluePill/H743 + BlackPill CAN off rõ ràng; test xanh; coverage P3 ≥ 90% line/≥ 80% branch; handoff |
| **P4 Hardening** | Errata pass, `docs/hw/status.md`, deep analysis, fuzz dài, mutation, size/stack budget, HIL scripts, release pipeline, Refactor #final, `v1.0.0` | Handoff; errata có bằng chứng; release artifact đầy đủ; không finding mở |

---

## 12. Những điều cấm tuyệt đối (anti-pattern)

- Bịa thanh ghi/bit/địa chỉ/hành vi/errata; chép RM từ trí nhớ; copy HAL/LL/StdPeriph.
- Hardcode clock, timing theo board, `#ifdef BOARD_*` trong driver; nhân bản driver vì khác chip thay vì dùng IP-version.
- Vòng chờ vô hạn, delay đoán, timeout không dọn flag, bỏ qua lỗi phần cứng, nuốt `UNSUPPORTED`.
- `malloc/free`, VLA, đệ quy, `stdio`, `float/double`, global mutable ẩn trong `src/`/`include/`.
- Bitfield/struct overlay cho thanh ghi; cast bỏ `volatile`; magic number; dùng `int` trần cho thanh ghi/độ dài.
- DMA: quên cache clean/invalidate H7; buffer trên stack/DTCM; quên clear flag; ghi đè kênh DMA đang dùng.
- Callback gọi 2 lần, gọi API không ISR-safe từ callback, race abort/ISR, giữ lock khi chờ phần cứng.
- Test flaky, `sleep` thật, mock luôn thành công, model viết theo driver, chỉ test happy path, coverage exclusion gian lận.
- Nới gate (`-w`, `|| true`, `continue-on-error`, `NOLINT` không lý do), sửa file agent khác để CI xanh, che flake bằng retry.
- Tuyên bố đã test phần cứng/HIL khi chưa có log; "MISRA compliant" khi chưa đánh giá đầy đủ.
- Chạy workflow PR không tin cậy với quyền ghi/secret; dùng action `@main`, image `latest`, tool không pin.

---

## 13. Cách thay đổi luật

- Muốn đổi quy tắc kỹ thuật → ADR (MADR) với `Status: Proposed` gửi A1 qua REQ; khi `Accepted` mới có hiệu lực và phải cập nhật `00_SHARED_CONTEXT.md`/file liên quan trong cùng đợt.
- Ngoại lệ cục bộ (suppression, vượt ngưỡng complexity/coverage/size/stack, bỏ qua một check) phải có **ADR hoặc ISSUE-id + lý do + phạm vi hẹp + thời hạn/follow-up**, không được âm thầm.
- `AGENTS.md` (A1 tạo ở P0) là bản rút gọn thực thi cho coding agent trong repo; nội dung lấy từ file này và `00_SHARED_CONTEXT.md`, không được mâu thuẫn với chúng.
