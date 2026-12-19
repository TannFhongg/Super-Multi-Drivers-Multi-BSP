# Biên bản nghiệm thu P0 · 19/12/2026

**P0 đạt kiểm tra cục bộ. Đang xác minh clock trên BlackPill và DevEBox H743.** Bản `2fdf614` trên nhánh `integration/p0` đạt **37/37 bước** khi chạy `python tools/quality_gate.py --preset ci --json`. API v0.1 đã chốt tại `e2bb573`. **P1 chưa triển khai và chờ bạn phê duyệt.**

## Kết quả kiểm tra

| Board | Debug / Release | Flash Release | RAM theo linker | Clock mục tiêu |
|---|---|---:|---:|---:|
| BluePill F103 | Đạt / Đạt | 1.932 B | 1.056 B | 72 MHz |
| BlackPill F411 | Đạt / Đạt, CAN tắt, bản sửa `b776058` | 2.488 B | 1.056 B | 100 MHz |
| H743VIT6 | Đạt / Đạt | 3.376 B | 1.056 B DTCM | 480 MHz |

- Đã tích hợp và review [A1](docs/handoff/A1-P0.md) đến `ab8eeb4`, [A2](docs/handoff/A2-P0.md) đến `18b2cfa` và [A3](docs/handoff/A3-P0.md) đến `1b06fdd`. Đã đối chiếu 9 yêu cầu giữa các agent. Sáu cấu hình nháy LED tạo đủ 24 tệp ELF, BIN, HEX và MAP. Cả 6 bảng vector đều khớp với ELF về đỉnh stack, Reset và SysTick.
- **C11 và C++17** — 74/74 lệnh biên dịch bật các cờ cảnh báo chính và `-Werror`. Đã cấu hình `host-test` hai lần liên tiếp trên cùng cache. Cả 4 file C++17 tự nhận đủ 23 cờ cảnh báo. Build mới đạt 35/35 bước, 0 cảnh báo và 15/15 CTest đạt. Cả 7 macro mặc định đều khởi tạo được trên F1, F4 và H7 bằng hai ngôn ngữ.
- **Chất lượng mã** — Kiểm tra symbol và kích thước đạt ở cả 6 cấu hình. GCC `-fanalyzer` trên host hoàn tất 35/35 bước. Đã sửa lỗi nhận diện GCC 16.1.0 và Arm GCC 15.2.1. Công cụ đối chiếu đủ 15/15 file nguồn với dữ liệu biên dịch và phát hiện đúng 3 file thiếu khi lần lượt bỏ từng board.

## Phần còn thiếu và rủi ro

- **Phần cứng** — BluePill đạt theo người dùng. DevEBox H743 có `HSEON=HSERDY=1`. Cần xác nhận nguồn SYSCLK, đầu vào PLL, revision và chân LED vì board khác [giả định WeAct](docs/adr/ADR-0010-board-identity-assumptions.md). Chưa gắn nhãn HIL-OK khi thiếu log theo commit.
- **BlackPill F411** — Người dùng báo vẫn chạy HSI trên bản trước. Bản `b776058` chuyển bước chờ VOSRDY đến sau khi bật PLL. Debug và Release đã build lại với `-Werror` và qua kiểm tra symbol. Kết quả 37/37 ở trên thuộc bản trước. Cần thử lại trên board và ghi giá trị thực của RCC_CR, RCC_PLLCFGR, RCC_CFGR và SysTick LOAD trong cùng lần chạy.
- **Phạm vi API** — [Bảng review](docs/design/api-review-checklist.md) bao gồm 5 ngoại vi × 11 tiêu chí. [ADR-0008](docs/adr/ADR-0008-can-scope-v01.md) chốt CAN Classic trên F1 và H7, tắt CAN trên F411. Các driver ngoại vi mới có hợp đồng API và tài liệu nền. Hành vi truyền nhận, timeout, ngắt và DMA cần kiểm chứng khi triển khai.
- **Giới hạn kiểm tra** — Theo phạm vi cục bộ, chưa chạy Docker hoặc CI từ xa. Chưa có kết quả clang-tidy, clang-format, cppcheck, Doxygen, lizard hay gcovr. MinGW hiện tại chưa chạy được ASan/UBSan.

## Đề xuất P1 sau khi bạn đồng ý

Triển khai DMA core trước, sau đó UART polling, IRQ và DMA trên cả ba board. Ưu tiên kiểm tra vùng nhớ và cache H7, mô phỏng thanh ghi, lỗi UART, timeout và hủy truyền. Tiêu chí nghiệm thu gồm ví dụ UART echo build được trên 3 board, test đạt, độ phủ dòng của logic dùng chung ≥ 75% và hoàn thành đợt rà soát, tái cấu trúc đầu tiên.
