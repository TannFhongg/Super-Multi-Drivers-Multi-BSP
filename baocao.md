# Biên bản nghiệm thu P0 ngày 19/12/2026

**Chưa đạt nghiệm thu.** Bản tích hợp `ff960ed` trên nhánh `integration/p0` build được cả ba board. Lỗi xác nhận clock khiến firmware có thể quay về HSI ngay khi PLL đã hoạt động. Chưa thể chốt API v0.1. P1 chưa được duyệt.

## Kết quả kiểm tra cục bộ

| Board | Debug / Release | Flash Release | RAM tĩnh theo linker | Clock mục tiêu |
|---|---|---:|---:|---:|
| BluePill F103 | Đạt / Đạt | 1.748 B | 1.056 B | 72 MHz |
| BlackPill F411 | Đạt / Đạt, CAN tắt | 2.320 B | 1.056 B | 100 MHz |
| H743VIT6 | Đạt / Đạt | 3.228 B | 1.056 B DTCM | 480 MHz |

- Đã ghép [A1](docs/handoff/A1-P0.md) `973eb35`, [A2](docs/handoff/A2-P0.md) `18b2cfa` và [Agy](docs/handoff/A3-P0.md) `d6bda6e`. Đã đối chiếu 9 yêu cầu giữa các agent. Mỗi preset firmware tạo đủ ELF, BIN, HEX và MAP cho ví dụ nháy LED.
- CMake với `MDRV_WERROR=ON` cho 6 preset firmware và `host-test` cho kết quả 74/74 lệnh có `-Werror`, 0 cảnh báo. CTest đạt 15/15 trên host, gồm core, hook giả lập, header C11/C++17 và các ca phải bị từ chối khi biên dịch.
- Kiểm tra symbol đạt 12/12 tệp Release. Các kiểm tra phân lớp, hàm cấm, ngoại lệ, liên kết tài liệu và độ phức tạp của 113 hàm đều đạt. Chưa chạy Docker hoặc CI từ xa theo phạm vi kiểm tra cục bộ.

## Phần phải sửa và rủi ro

1. **A1 · Clock** — [F1](boards/bluepill/board.c#L218) và [F4](boards/blackpill/board.c#L253) đợi `0x0C` dù PLL trả `0x08`. [H7](boards/h743vit6/board.c#L328) đợi `0x38` dù PLL1 trả `0x18`. Cần so khớp đúng trường SWS, xác nhận HSI trước khi hạ độ trễ Flash và kiểm tra clock ngoại vi khi chuyển dự phòng.
2. **A1 · CMake và API** — Chạy lại `cmake --preset host-test` báo board `host` không hợp lệ. Dùng `--fresh` tạm khắc phục. Khởi tạo bằng `MDRV_UART_CONFIG_DEFAULT` bị C++17 nghiêm ngặt từ chối vì dùng cú pháp C++20. Cần kiểm tra cả 7 macro mặc định và hoàn tất [bảng review API](docs/design/api-review-checklist.md).
3. **Agy · Phân tích mã** — Lệnh trong [workflow](.github/workflows/ci.yml#L345) chỉ đọc dữ liệu build host nên bỏ sót 9 file board và `libc_min.c`. Chạy lại với dữ liệu của 3 bản Debug bao phủ 15/15 file. Cần cập nhật workflow và kiểm tra lại lệnh trên máy.
4. **Phần cứng** — Cả ba board ở trạng thái `UNTESTED-HW`. Chưa đo clock, SysTick hay chu kỳ LED. Cần xác nhận biến thể board, HSE và chân LED theo ADR-0010. Phạm vi CAN Classic theo ADR-0008 còn chờ quyết định.

**Đề xuất P1 sau khi nghiệm thu lại và được bạn đồng ý.** Ưu tiên DMA core và UART polling, IRQ, DMA trên cả ba board. Kiểm tra địa chỉ bộ đệm và cache H7, mô phỏng thanh ghi và lỗi UART, build ví dụ echo cho 3 board, đạt tối thiểu 75% độ phủ dòng phần logic dùng chung. Trước đó cần review các bản sửa P0, chạy lại toàn bộ ma trận build và test, rồi cập nhật biên bản này để bạn duyệt.
