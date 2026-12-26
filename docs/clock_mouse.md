# Chơi bằng chuột và tính thời gian từng người

## Demo trong ba cửa sổ

Sau khi [biên dịch](../README.md), mở ba terminal tại thư mục có Makefile. Dùng Linux hoặc Ubuntu trong Windows Terminal (WSL).

| Cửa sổ | Lệnh | Thao tác |
|---|---|---|
| Server | `./bin/caro_server -h 127.0.0.1 -p 8888 --time 15 -d demo.db` | Giữ tiến trình chạy. |
| Nam | `./bin/caro_client --tui` | Nhập tên và mật khẩu, đăng ký lần đầu, đăng nhập. Bấm tên Hưng khi thấy trong sảnh. |
| Hưng | `./bin/caro_client --tui` | Dùng tài khoản riêng. Bấm **Chấp nhận** (bản ANSI ghi **Nhận lời**). |

**Thử trước lớp:** Nam (X) chờ khoảng 3 giây rồi bấm H8. Đồng hồ X dừng gần 00:12, O bắt đầu từ 00:15. Hưng (O) bấm H9. Đồng hồ X chạy tiếp từ phần còn lại và chuyển đỏ ở 10 giây cuối. Nam không đi tiếp. Khi X hết giờ, Nam thấy **Bạn thua**, Hưng thấy **Bạn thắng**. Bản ncursesw tự về sảnh, bấm **Xếp hạng** để xem điểm. Trên bản ANSI, bấm **Về sảnh** rồi **Top 10**. Ván mới cấp lại đủ thời gian.

- `--time` nhận số giây cho mỗi bên trong **cả ván**, từ 1 đến 86400. Bỏ tham số để dùng 300 giây. Đây là cài đặt của server, áp dụng cho mọi ván mới trong lần chạy đó.
- Bấm trái, không giữ Shift. Dùng `Tab` chuyển ô nhập. Trong ván có thể chọn ô bằng mũi tên rồi nhấn `Enter` hoặc dấu cách. Xin hòa và mở xác nhận đầu hàng không dừng giờ.
- Bản ncursesw mặc định cần tối thiểu 52 cột × 23 dòng và có mục **Lịch sử** ngay trong sảnh.
- Bản ANSI dùng `make clean && make TUI=ansi all` trên Linux/WSL. Màn hình từ 78 cột có bảng bên phải; 54–77 cột dùng bố cục gọn. Cần ít nhất 23 dòng. Nếu cửa sổ quá nhỏ, hãy mở rộng ngay: server vẫn tính giờ.
- Terminal cần hỗ trợ ANSI, UTF-8 và chuột SGR. Nếu bấm chỉ chọn văn bản, mở terminal thật, không dùng khung Output hoặc cửa sổ chuyển hướng đầu vào. Windows native và pipe dùng CLI. Có thể chọn `--cli` để dùng `log <mã_ván>`; chế độ này chỉ in mốc giờ khi đổi lượt.

## Server quyết định kết quả

Nếu một bên ngắt kết nối khi vẫn còn giờ, cả hai đồng hồ dừng trong cửa sổ 3 giây. Người ở lại thắng với lý do `DISCONNECT`. Nếu cả hai cùng rời trong hạn, ván bị hủy. Khi có nước đi đang ghi, server đợi kết quả lưu trước khi quyết định. Một nước đi thắng đã được ghi thành công vẫn được tính.

`CLOCK_MONOTONIC` đo khoảng thời gian, không phụ thuộc việc người dùng đổi giờ hệ thống. Mỗi ván giữ hai quỹ mili giây. Quỹ đang chạy bằng **quỹ đầu lượt − thời gian đã trôi từ đầu lượt**. Không có phần cộng thêm sau mỗi nước.

```mermaid
flowchart TD
    A["Đến lượt X hoặc O"] --> B{"Đã hết giờ?"}
    B -->|Có| C["Chốt thắng cho đối thủ: TIMEOUT"]
    B -->|Chưa| D{"Nước đi hợp lệ?"}
    D -->|Sai hoặc chưa đi| B
    D -->|Đúng| E["Dừng hai đồng hồ trong lúc ghi SQLite"]
    E -->|Lỗi| F["Chạy tiếp giờ của bên vừa đi"]
    F --> B
    E -->|Thành công| G{"Đã thắng hoặc hòa?"}
    G -->|Chưa| H["Chuyển lượt"]
    H --> A
    G -->|Rồi| I["Chốt kết quả theo luật"]
    C --> J["Lưu điểm rồi gửi GAME_OVER"]
    I --> J
```

## Khi thầy hỏi

**Nếu hai client không gửi gì, vì sao vẫn xử thua?** Trước `poll()`, [match_clock.c](../src/server/game/match_clock.c) tìm hạn gần nhất trong các ván đang chạy. Khi thức dậy, [event_loop.c](../src/server/network/event_loop.c) kiểm tra mọi ván trước khi đọc nước mới. Không cần tạo luồng đếm riêng cho từng người.

**Nếu người chơi sửa đồng hồ trên máy mình?** [Client](../src/client/clock.c) chỉ nội suy để vẽ số giây giữa các bản tin [CLOCK](protocol.md). Màn hình có thể chênh nhẹ do mạng. Server xét giờ lúc xử lý nước đi. Client không tự tuyên bố thắng. [match_end.c](../src/server/game/match_end.c) dùng cùng cơ chế ghi điểm như khi thắng bằng năm quân.

**Bấm H8 có làm thay đổi giao thức MOVE không?** Bản ncursesw dùng [click và place](../src/client/tui/tui.c). Trên bản ANSI, [tui_input.c](../src/client/ansi/tui_input.c) lấy vị trí chuột, trừ lề của bàn, chia cột cho độ rộng một ô (3 ký tự). H8 trở thành hàng 7, cột 7. [tui_actions.c](../src/client/ansi/tui_actions.c) gọi [client_move](../src/client/commands/match_commands.c) giống CLI. [tui_board.c](../src/client/ansi/tui_board.c) vẽ quân sau khi server xác nhận.

**Chứng minh 10 ván độc lập thế nào?** Chạy `python3 tests/test_clock.py` sau khi build. Bài thử tạo 20 tài khoản trong cơ sở dữ liệu tạm, xác nhận cả 10 ván hoạt động, để 5 bên X và 5 bên O hết giờ rồi đối chiếu từng kết quả và điểm. Chạy `make test_tui` (hoặc `make TUI=ansi test_tui` trên bản ANSI) để kiểm tra riêng các thao tác trên hai terminal mô phỏng. [Xem kết quả kiểm thử](verification.md).
