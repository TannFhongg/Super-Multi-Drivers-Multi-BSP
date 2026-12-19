# Biên bản nghiệm thu P0 ngày 19/12/2026

**P0 đạt 37/37 bước kiểm tra cục bộ, còn chờ xác nhận preset C++17.** Đã chạy `python tools/quality_gate.py --preset ci --json` trên nhánh `integration/p0` tại `6598cb9`. Bản kế tiếp `b55d313` chỉ sửa ngưỡng trong một test MSYS2, đã kiểm tra lại 8/8 test liên quan. Đã chốt API v0.1 tại `e2bb573`. P1 chưa được duyệt.

## Kết quả kiểm tra cục bộ

| Board | Debug / Release | Flash Release | RAM tĩnh theo linker | Clock mục tiêu |
|---|---|---:|---:|---:|
| BluePill F103 | Đạt / Đạt | 1.932 B | 1.056 B | 72 MHz |
| BlackPill F411 | Đạt / Đạt, CAN tắt | 2.404 B | 1.056 B | 100 MHz |
| H743VIT6 | Đạt / Đạt | 3.376 B | 1.056 B DTCM | 480 MHz |

- Đã ghép [A1](docs/handoff/A1-P0.md) `973eb35` và bản sửa của Agy A1 đến `9f83b5a`, [A2](docs/handoff/A2-P0.md) `18b2cfa` và [A3](docs/handoff/A3-P0.md) đến `1b06fdd`. Đã đối chiếu 9 yêu cầu giữa các agent. Mỗi preset firmware tạo đủ ELF, BIN, HEX và MAP cho ví dụ nháy LED.
- CMake với `MDRV_WERROR=ON` cho 6 preset firmware và `host-test` cho kết quả 74/74 lệnh có `-Werror`, 0 cảnh báo. CTest đạt 15/15 trên host, gồm core, hook giả lập, header C11/C++17 và các ca phải bị từ chối khi biên dịch.
- Kiểm tra symbol và kích thước đạt trên 6 cấu hình. Build host với GCC `-fanalyzer -Werror` đạt 35/35 bước. Các kiểm tra phân lớp, hàm cấm, ngoại lệ, liên kết tài liệu và độ phức tạp của 115 hàm đều đạt. Chưa chạy Docker, CI từ xa, clang-tidy, cppcheck, Doxygen, lizard hoặc gcovr. MinGW hiện tại chưa chạy được ASan/UBSan.

## Kết quả review và rủi ro còn lại

1. **A1 · Clock đã sửa** — [F1](boards/bluepill/board.c#L250), [F4](boards/blackpill/board.c#L273) và [H7](boards/h743vit6/board.c#L362) so khớp đúng SWS và xác nhận HSI trước khi hạ độ trễ Flash. Hàm chờ trích từ mỗi board đạt 512/512 ca mô phỏng PLL và HSI. H7 báo 0 Hz khi PLL1_Q không khả dụng.
2. **A1 · CMake và API đã sửa** — Cấu hình `host-test` hai lần liên tiếp thành công với cùng cache. Đã khởi tạo đủ 7 macro mặc định trên F1, F4, H7 bằng C11 và C++17 với cờ nghiêm ngặt. [Bảng review API](docs/design/api-review-checklist.md) đã điền đủ 5 ngoại vi × 11 tiêu chí. Hành vi driver khi chạy cần kiểm chứng ở các phase triển khai.
3. **A3 · Đã sửa kiểm tra danh sách mã nguồn** — [Workflow](.github/workflows/ci.yml) dùng dữ liệu biên dịch của host và 3 bản Debug. `check_analyzed_files.py --ci-presets` xác nhận đủ 15/15 file. Khi lần lượt bỏ từng board, công cụ báo thiếu đúng 3 file tương ứng.
4. **A3 · Đã sửa nhận diện GCC** — [Công cụ kiểm tra](tools/check_tool_versions.py) dùng `-dumpfullversion -dumpversion`, nhận đúng GCC 16.1.0 và Arm GCC 15.2.1. Ngưỡng tối thiểu vẫn là GCC 11 và Arm GCC 12.
5. **A1 · Cần sửa preset C++17** — CMake bật C++ sau khi kiểm tra cờ nên 4 lệnh C++ chỉ có `-Werror` trong nhóm cờ cảnh báo. Khi truyền đủ cờ từ `cmake/warnings.cmake` qua `CMAKE_CXX_FLAGS` trong thư mục build riêng, 35/35 bước build và 15/15 CTest đạt. Cần xác nhận preset mặc định tự bật đủ cờ.
6. **Phạm vi và phần cứng** — [ADR-0008](docs/adr/ADR-0008-can-scope-v01.md) chốt CAN Classic trên F1 và H7, tắt CAN trên F411 theo mục 4.5 của tài liệu driver. Cả ba board vẫn `UNTESTED-HW`. Chưa đo clock, SysTick hay chu kỳ LED. Cần xác nhận biến thể board, HSE và chân LED theo ADR-0010.

**Đề xuất P1 sau khi nghiệm thu lại và được bạn đồng ý.** Ưu tiên DMA core và UART polling, IRQ, DMA trên cả ba board. Kiểm tra địa chỉ bộ đệm và cache H7, mô phỏng thanh ghi và lỗi UART, build ví dụ echo cho 3 board, đạt tối thiểu 75% độ phủ dòng phần logic dùng chung. Trước đó cần review các bản sửa P0, chạy lại toàn bộ ma trận build và test, rồi cập nhật biên bản này để bạn duyệt.
