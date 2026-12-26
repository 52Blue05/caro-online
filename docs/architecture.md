# Đọc mã nguồn theo một nước đi

Nam cầm X, Hưng cầm O, ván 12 vừa bắt đầu. Nam bấm ô **H8** trên terminal VS Code hoặc gõ `move H8` ở chế độ dòng lệnh. Tọa độ trên màn hình đếm từ 1, còn chỉ số mảng đếm từ 0. H là cột thứ 8 nên H8 tương ứng với `board[7][7]`.

## 1. Ai có quyền sửa bàn cờ?

Client giữ một bản sao để vẽ. Luồng chính trên server quản lý phiên và bàn cờ của từng ván. Luồng SQLite nhận một bản sao yêu cầu, ghi dữ liệu rồi báo kết quả cho luồng chính. Vì thế server vẫn nhận được lệnh của Hưng trong lúc chờ lưu nước đi của Nam.

```mermaid
sequenceDiagram
    participant X as Nam · X
    participant S as Server · poll
    participant W as Luồng SQLite
    participant O as Hưng · O
    X->>S: MOVE 12 1 7 7
    S->>S: Kiểm tra ván, giờ, lượt, seq, ô
    S->>W: DB_REQ_RECORD_MOVE
    Note over X,O: CLOCK báo dừng cả hai quỹ trong lúc ván 12 chờ ghi.
    W-->>S: Kết quả qua hàng đợi và tín hiệu đánh thức
    alt Ghi thành công
        S->>S: Đặt X, kiểm tra kết quả
        S-->>X: MOVE_ACK 12 1 7 7
        S-->>O: MOVE_BROADCAST 12 1 7 7
        Note over X,O: CLOCK chuyển sang O nếu ván còn tiếp diễn
    else Ghi thất bại
        S-->>X: ERR 501
        Note over S: Giữ nguyên ô, lượt và seq. CLOCK chạy lại cho X nếu bàn vẫn hoạt động.
    end
```

Xem [cách tính giờ từng bên](clock_mouse.md) trong [match_clock.c](../src/server/game/match_clock.c). Sơ đồ lược bớt phần đóng khung. Trên TCP, payload thực là `MOVE\t12\t1\t7\t7\n`, dài **14 byte**. Trước payload là 4 byte `00 00 00 0E` theo thứ tự big-endian. Bốn byte này không được tính vào độ dài payload.

## 2. Đặt điểm dừng ở đâu?

- **Dùng chuột.** Trong [tui.c](../src/client/tui/tui.c), `click()` lấy vị trí con trỏ từ ncursesw, trừ vị trí góc bàn và đổi sang hàng, cột. `place()` kiểm tra lượt rồi chuyển chuỗi `7 7` cho `client_move()`.
- **Gõ lệnh.** [commands.c](../src/client/commands/commands.c) chuyển lệnh cho [match_commands.c](../src/client/commands/match_commands.c). `client_move()` nhận `H8` và gọi `client_parse_coordinates()` trong [board.c](../src/client/board.c).

Hai cách nhập dùng chung đường gửi và nhận dưới đây.

| Bước | File và hàm | Dữ liệu cần xem |
|---|---|---|
| 1. Tạo lệnh | [match_commands.c](../src/client/commands/match_commands.c), `client_move` | `current_game_id = 12`, `expected_seq = 1`. Client chờ xác nhận trước khi đặt quân |
| 2. Gửi | [client/net.c](../src/client/net.c), `client_send_msg` → [common/frame.c](../src/common/frame.c), `protocol_pack_frame` | Header chứa số byte payload. `send` có thể chỉ gửi được một phần |
| 3. Nhận | [server/network/io.c](../src/server/network/io.c), `server_process_pending_frames` | Một lần `recv` có thể chứa nửa khung hoặc nhiều khung. Thiếu byte thì giữ lại trong `rx_buf` |
| 4. Đọc lệnh | [server/commands.c](../src/server/commands.c), `server_handle_client_payload` → [common/decode.c](../src/common/decode.c), `protocol_parse_msg` | Nhánh `CMD_MOVE` lấy mã ván, số thứ tự, hàng và cột |
| 5. Kiểm tra | [server/game/match_move.c](../src/server/game/match_move.c), `game_manager_handle_move` | Đúng phiên, người chơi, lượt, `seq`, phạm vi và ô trống. Đánh dấu `pending_move` |
| 6. Ghi | [server/db/db_queue.c](../src/server/db/db_queue.c) → [server/db/db_jobs.c](../src/server/db/db_jobs.c) → [storage/games.c](../src/storage/games.c) | `storage_record_move` thực hiện SQL. Worker không truy cập trực tiếp bàn cờ |
| 7. Xác nhận | [server/game/match_move.c](../src/server/game/match_move.c), `move_recorded` → [server/game/game.c](../src/server/game/game.c), `game_make_move` | Ghi thành công mới đặt X và gửi hai phản hồi khác nhau |
| 8. Cập nhật | [match_events.c](../src/client/events/match_events.c) → [board.c](../src/client/board.c) | Nam nhận `MOVE_ACK`. Hưng nhận `MOVE_BROADCAST`. Cả hai gọi `client_board_apply_move()` |
| 9. Vẽ | [interactive.c](../src/client/interactive.c) → [tui_draw.c](../src/client/tui/tui_draw.c) | `tui_draw()` vẽ quân X ở H8 và hiển thị lượt của O |

**Thử tự kiểm tra.** Xem [bài test chuột](../tests/test_tui.py) để đối chiếu tọa độ trên màn hình với bản ghi trong SQLite. Nếu bước 6 thất bại, `move_recorded()` trả lỗi, bàn cờ và số thứ tự nước đi giữ nguyên.

## 3. Tại sao 20 client chơi được 10 trận cùng lúc?

- **Mỗi kết nối có bộ đệm riêng.** [session.h](../include/session.h) định nghĩa `client_conn_t`. `rx_buf` giữ phần chưa giải mã, `tx_buf` giữ phần chưa gửi hết. `generation` phân biệt người cũ và người mới khi một vị trí được dùng lại.
- **Mỗi trận có trạng thái riêng.** `game_slot_t` giữ hai vị trí người chơi, số thế hệ của họ, bàn cờ và các thao tác đang chờ. Mã ván dùng để tra cứu. Server kiểm tra cả tư cách thành viên trước khi nhận nước đi.
- **Một vòng lặp phục vụ nhiều socket.** [event_loop.c](../src/server/network/event_loop.c) dùng `poll_fds[0]` cho socket lắng nghe, `[1]` cho thông báo SQLite, từ `[2]` cho các client. `client_map` ánh xạ từ chỉ số trong mảng `poll` sang phiên. Kết nối có dữ liệu chờ gửi mới cần theo dõi `POLLOUT`.
- **Mỗi lượt có giới hạn xử lý.** [server.h](../include/server.h) đặt ngân sách đọc 32 KiB và tối đa 16 khung mỗi lần xử lý một client. Nếu còn khung hoàn chỉnh, lần `poll` kế tiếp có thời gian chờ bằng 0.
- **Có thể kiểm chứng sự đồng thời.** [tests/g5/concurrency.py](../tests/g5/concurrency.py) chờ đủ 20 thông báo `GAME_START` của cả 10 cặp rồi mới cho 10 trận đi quân song song. Cấu hình có chỗ cho 64 kết nối và 32 ván. Tải thực nghiệm được báo cáo ở mức 20 kết nối, 10 ván.

## 4. Tra nhanh chức năng khác

| Muốn tìm | Mở file |
|---|---|
| Khởi động, dừng, nhận kết nối | [main.c](../src/server/main.c), [server.c](../src/server/server.c), [connections.c](../src/server/network/connections.c) |
| Đăng nhập, kiểm tra mật khẩu và cập nhật phiên | [auth.c](../src/server/lobby/auth.c), [users.c](../src/storage/users.c), [account_results.c](../src/server/lobby/account_results.c) |
| Danh sách online, lời mời, tạo trận | [presence.c](../src/server/lobby/presence.c), [challenge.c](../src/server/lobby/challenge.c), [match_start.c](../src/server/game/match_start.c) |
| Thắng, hòa, đầu hàng, mất kết nối | [match_end.c](../src/server/game/match_end.c) quyết định kết quả. [settlement.c](../src/storage/settlement.c) ghi kết quả và điểm trong một giao dịch |
| Lịch sử và xếp hạng | [queries.c](../src/storage/queries.c) đọc SQLite. [responses.c](../src/server/responses.c) gửi theo từng khung. [match_log.c](../src/server/game/match_log.c) ghi nhật ký dạng văn bản |
| Ván bị gián đoạn khi server dừng đột ngột | [connection.c](../src/storage/connection.c), `storage_recover_crashed_games`. Xem [ca kiểm thử](../tests/g4/t3_transactions.py) |
| Client vừa nhận tin vừa chờ gõ lệnh | [interactive.c](../src/client/interactive.c), [events.c](../src/client/events/events.c), [query_events.c](../src/client/events/query_events.c) |

[Quay lại hướng dẫn chạy](../README.md) · [Đặc tả giao thức](protocol.md) · [Chạy các bài kiểm thử](verification.md)
