# Biên bản nghiệm thu P0 ngày 19/12/2026

**P0 còn chờ nghiệm thu phần A3.** Bản `9f83b5a` trên nhánh `integration/p0` đã qua kiểm tra lại các lỗi A1 về clock, CMake và C++17. Cần review bản sửa quy trình phân tích mã của A3 và chốt phạm vi API v0.1. P1 chưa được duyệt.

## Kết quả kiểm tra cục bộ

| Board | Debug / Release | Flash Release | RAM tĩnh theo linker | Clock mục tiêu |
|---|---|---:|---:|---:|
| BluePill F103 | Đạt / Đạt | 1.932 B | 1.056 B | 72 MHz |
| BlackPill F411 | Đạt / Đạt, CAN tắt | 2.404 B | 1.056 B | 100 MHz |
| H743VIT6 | Đạt / Đạt | 3.376 B | 1.056 B DTCM | 480 MHz |

- Đã ghép [A1](docs/handoff/A1-P0.md) `973eb35` và bản sửa của Agy A1 đến `9f83b5a`, [A2](docs/handoff/A2-P0.md) `18b2cfa` và [A3](docs/handoff/A3-P0.md) `d6bda6e`. Đã đối chiếu 9 yêu cầu giữa các agent. Mỗi preset firmware tạo đủ ELF, BIN, HEX và MAP cho ví dụ nháy LED.
- CMake với `MDRV_WERROR=ON` cho 6 preset firmware và `host-test` cho kết quả 74/74 lệnh có `-Werror`, 0 cảnh báo. CTest đạt 15/15 trên host, gồm core, hook giả lập, header C11/C++17 và các ca phải bị từ chối khi biên dịch.
- Kiểm tra symbol đạt 12/12 tệp Release. Các kiểm tra phân lớp, hàm cấm, ngoại lệ, liên kết tài liệu và độ phức tạp của 115 hàm đều đạt. Chưa chạy Docker hoặc CI từ xa. ASan/UBSan chưa chạy được với bộ công cụ MinGW hiện tại.

## Kết quả review và rủi ro còn lại

1. **A1 · Clock đã sửa** — [F1](boards/bluepill/board.c#L250), [F4](boards/blackpill/board.c#L273) và [H7](boards/h743vit6/board.c#L362) so khớp đúng SWS và xác nhận HSI trước khi hạ độ trễ Flash. Hàm chờ trích từ mỗi board đạt 512/512 ca mô phỏng PLL và HSI. H7 báo 0 Hz khi PLL1_Q không khả dụng.
2. **A1 · CMake và API đã sửa** — Cấu hình `host-test` hai lần liên tiếp thành công với cùng cache. Đã khởi tạo đủ 7 macro mặc định trên F1, F4, H7 bằng C11 và C++17 với cờ nghiêm ngặt. [Bảng review API](docs/design/api-review-checklist.md) đã điền đủ 5 ngoại vi × 11 tiêu chí. Hành vi driver khi chạy cần kiểm chứng ở các phase triển khai.
3. **Agy · Phân tích mã** — Lệnh trong [workflow](.github/workflows/ci.yml#L345) chỉ đọc dữ liệu build host nên bỏ sót 9 file board và `libc_min.c`. Chạy lại với dữ liệu của 3 bản Debug bao phủ 15/15 file. Cần cập nhật workflow và kiểm tra lại lệnh trên máy.
4. **Phần cứng** — Cả ba board ở trạng thái `UNTESTED-HW`. Chưa đo clock, SysTick hay chu kỳ LED. Cần xác nhận biến thể board, HSE và chân LED theo ADR-0010. Phạm vi CAN Classic theo ADR-0008 còn chờ quyết định.

**Đề xuất P1 sau khi nghiệm thu lại và được bạn đồng ý.** Ưu tiên DMA core và UART polling, IRQ, DMA trên cả ba board. Kiểm tra địa chỉ bộ đệm và cache H7, mô phỏng thanh ghi và lỗi UART, build ví dụ echo cho 3 board, đạt tối thiểu 75% độ phủ dòng phần logic dùng chung. Trước đó cần review các bản sửa P0, chạy lại toàn bộ ma trận build và test, rồi cập nhật biên bản này để bạn duyệt.
