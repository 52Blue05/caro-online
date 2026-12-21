# TÀI LIỆU ÔN TẬP BẢO VỆ ĐỒ ÁN (DEFENSE Q&A & LIVE-CODING DRILLS)
## DỰ ÁN: CỜ CARO TRỰC TUYẾN BẰNG C/LINUX (NHÓM 8)

- **Thành viên:**
  - **Trịnh Ngọc Hoàng Nam (MSSV: 20235793)** — Kiến trúc Server `poll()`, Async SQLite Worker & `self-pipe`, Transaction quyết toán, Bảo mật xác thực (`SHA-256` + salt + lockout), Telemetry & Sanitizer/Valgrind.
  - **Đào Nhật Hưng (MSSV: 20235737)** — Giao thức nhị phân 4-byte Big-Endian, Bộ máy luật cờ Caro 15×15, Client CLI bất đồng bộ (`poll()` `stdin` + `socket`), Máy trạng thái `pending_*` (Commit-Before-Confirm), Kiểm thử tải & E2E.

---

## PHẦN 1: 7 CHỦ ĐỀ CỐT LÕI & CÂU HỎI PHẢN BIỆN THƯỜNG GẶP

### 1. Partial `recv()` / `send()` trên TCP Byte Stream
**Câu hỏi mẫu:** *Tại sao gọi `recv()` một lần không chắc nhận đủ 1 gói tin, và gọi `send()` một lần không chắc gửi hết? Nhóm xử lý như thế nào?*

**Trả lời chuẩn:**
- TCP là **luồng byte liên tục (byte stream)**, không bảo toàn ranh giới thông điệp (*message boundary*). Một lệnh `send()` có thể bị phân mảnh (*fragmented*) thành nhiều lần `recv()`, hoặc nhiều gói nhỏ có thể bị gộp (*coalesced*) vào cùng một lần `recv()`. Trên socket non-blocking, `send()` cũng có thể chỉ ghi được một phần dữ liệu vào kernel buffer rồi trả về số byte thực gửi (`< len`) hoặc `EAGAIN`/`EWOULDBLOCK`.
- **Cách xử lý phía nhận (`RX` — `server_handle_client_read()` trong `src/server/network/io.c`):**
  1. Mỗi kết nối `client_conn_t` có bộ đệm `rx_buf[65536]` (`PROTO_MAX_FRAME_BUFFER`) và biến `rx_len`.
  2. Khi `POLLIN` kích hoạt, server đọc non-blocking nối tiếp vào `c->rx_buf + c->rx_len` cho tới khi gặp `EAGAIN`/`EWOULDBLOCK` hoặc chạm ngưỡng `SERVER_READ_BUDGET_BYTES` (32768 bytes/lượt).
  3. Sau đó `server_process_pending_frames()` gọi `protocol_unpack_frame()` trong vòng lặp (tối đa `SERVER_FRAME_BUDGET = 16` khung/lượt):
     - Nếu `rx_len < 4` hoặc `rx_len < 4 + payload_len`: trả `PROTO_NEED_MORE_DATA` và giữ nguyên phần chưa đủ để chờ lần `recv()` sau.
     - Nếu đủ khung: giải mã payload, xử lý lệnh, rồi dùng `memmove(c->rx_buf, c->rx_buf + consumed, c->rx_len - consumed)` để dồn phần dư (xử lý *coalesced frames*).
- **Cách xử lý phía gửi (`TX` — `server_queue_send()` & `server_handle_client_write()`):**
  1. Không gọi `send()` trực tiếp khi tạo phản hồi; mọi khung được đóng gói qua `protocol_pack_frame()` và nối vào `c->tx_buf` (`tx_len`).
  2. Vòng lặp `poll()` chỉ bật cờ `POLLOUT` cho client khi `c->tx_len > c->tx_offset`. Nếu `tx_buf` đầy (`tx_len + len > 65536`, kể cả sau khi compact bằng `memmove`), server tăng `diag_tx_overflow_drops` và ngắt kết nối peer chậm để không làm treo server.
  3. Khi `POLLOUT` kích hoạt, `server_handle_client_write()` gửi từ `c->tx_buf + c->tx_offset` (với cờ `MSG_NOSIGNAL` trên Linux để tránh `SIGPIPE`), cộng `tx_offset += sent`. Khi `tx_offset >= tx_len`, reset `tx_len = tx_offset = 0` và tắt `POLLOUT` ở lượt `poll()` kế tiếp (tránh busy-loop 100% CPU).

---

### 2. Thứ tự Byte (Byte Order) & Đóng khung nhị phân (Framing)
**Câu hỏi mẫu:** *Tại sao phải dùng `htonl()` / `ntohl()` cho 4 byte độ dài? Vì sao không gửi thẳng `struct` C qua socket?*

**Trả lời chuẩn:**
- Kiến trúc CPU phổ biến (x86_64) dùng **Little-Endian** (byte thấp đứng trước), trong khi chuẩn mạng TCP/IP quy định **Network Byte Order là Big-Endian** (byte cao đứng trước). Dùng `htonl()` khi đóng gói (`protocol_pack_frame`) và `ntohl()` khi giải mã (`protocol_unpack_frame`) giúp Client và Server giao tiếp đúng ngay cả khi chạy trên các kiến trúc CPU khác nhau.
- **Không gửi thẳng `struct` C** vì:
  1. **Struct padding / alignment** khác nhau giữa các compiler/kiến trúc (32-bit vs 64-bit).
  2. **Endianness** của các trường số nguyên.
  3. **Kích thước con trỏ/kiểu dữ liệu** không cố định và tốn băng thông cho các trường cố định rỗng.
- **Định dạng khung của dự án (`docs/protocol.md`, `src/common/frame.c`):**
  - `4 bytes uint32_t (Big-Endian)` = độ dài phần payload (`1 .. 4096`, không tính 4 byte header).
  - `N bytes payload` = văn bản ASCII/UTF-8 phân tách trường bằng `\t`, kết thúc bắt buộc bằng `\n`.
  - Nếu `payload_len == 0`, `payload_len > PROTO_MAX_PAYLOAD_SIZE` (`4096`), hoặc thiếu `\n` ở cuối: coi là khung lỗi (`PROTO_ERR_INVALID_FRAME` / `PROTO_ERR_PAYLOAD_TOO_LARGE`) và đóng kết nối ngay.

---

### 3. Vòng lặp sự kiện `poll()` đơn luồng (Single-threaded Event Loop)
**Câu hỏi mẫu:** *Tại sao chọn 1 luồng `poll()` thay vì mô hình 1 thread/client? Làm sao tránh một client làm treo toàn bộ các trận khác?*

**Trả lời chuẩn:**
- **Ưu điểm của single-threaded `poll()`:**
  - Không cần mutex bảo vệ trạng thái `clients[]`, `games[]`, `invites[]` trên luồng chính → **không có race condition hay deadlock** giữa các trận đấu.
  - Tiết kiệm bộ nhớ (không tốn stack ~8MB/thread cho 64 kết nối) và tránh chi phí context-switch.
  - Phù hợp với cả Client CLI (`src/client/interactive.c` dùng `poll()` trên `STDIN_FILENO` và `sock_fd` để nhận lời mời/nước cờ bất đồng bộ ngay cả khi đang chờ người dùng gõ lệnh).
- **Cấu trúc `poll_fds` trong `server_run()` (`src/server/network/event_loop.c`):**
  - `poll_fds[0]`: `listen_fd` (`POLLIN`) — nhận kết nối TCP mới (`server_accept_new_client()`).
  - `poll_fds[1]`: `db_pipe[0]` (`POLLIN`) — nhận tín hiệu hoàn tất từ SQLite Worker Thread (`server_handle_db_responses()`).
  - `poll_fds[2 .. poll_count - 1]`: các socket client đang hoạt động (`POLLIN`, và chỉ thêm `POLLOUT` khi `tx_len > tx_offset`).
- **Cơ chế đảm bảo công bằng (Fairness & DoS mitigation):**
  1. **Read budget (`SERVER_READ_BUDGET_BYTES = 32768`)** và **Frame budget (`SERVER_FRAME_BUDGET = 16`)**: một client gửi dồn dập không thể chiếm dụng toàn bộ vòng lặp; nếu vẫn còn khung hoàn chỉnh trong `rx_buf`, `server_run()` đặt `poll_timeout = 0` và xử lý tiếp ở bước 4 / vòng kế tiếp.
  2. **Slowloris mitigation (`SERVER_FRAME_TIMEOUT_SEC = 10`)**: nếu client giữ khung dở dang (`rx_len > 0 && !server_client_has_pending_frame(c)`) quá 10 giây không gửi thêm, server chủ động ngắt kết nối.
  3. **Slow-peer TX cap**: nếu peer không đọc làm `tx_buf` (64KB) đầy, server ngắt kết nối peer đó, không chặn bất kỳ `send()` nào của trận khác.

---

### 4. SQLite Worker Thread bất đồng bộ & Cơ chế `self-pipe`
**Câu hỏi mẫu:** *Tại sao phải tách SQLite ra một thread riêng? `self-pipe` hoạt động thế nào để đánh thức `poll()`?*

**Trả lời chuẩn:**
- **Vấn đề:** Ghi ổ đĩa (`fsync` trong SQLite transaction) hoặc băm mật khẩu (`auth_hash_password` / `auth_verify_password`) có độ trễ hàng mili-giây (hoặc cao hơn khi đĩa bận). Nếu chạy trực tiếp trên luồng `poll()`, toàn bộ 10 trận cờ đang chơi sẽ bị khựng lại.
- **Kiến trúc Producer–Consumer (`server_db_worker_thread` trong `src/server/db/db_queue.c`):**
  - **Request queue:** Hàng đợi vòng giới hạn `db_req_queue[DB_QUEUE_CAPACITY]` (`64` phần tử), bảo vệ bởi `db_queue_mutex` và `db_queue_cond`. Khi đầy, `server_queue_db_request()` **không chặn** mà từ chối ngay và trả `ERR 500` (`ERR_INTERNAL_SERVER`).
  - **Worker thread:** Chỉ có duy nhất 1 SQLite worker thread lấy yêu cầu ra xử lý ngoài lock (băm mật khẩu, `storage_*` SQLite), rồi đẩy kết quả vào `db_resp_queue[64]`.
  - **Self-pipe (`srv->db_pipe[2]`):** Sau khi đẩy `db_response_t` vào hàng đợi phản hồi, worker ghi 1 byte (`'1'`) vào `db_pipe[1]`. Vì `db_pipe[0]` nằm ở `poll_fds[1]` với `POLLIN`, hàm `caro_poll()` thức dậy **ngay lập tức** mà không cần polling tốn CPU.
  - **Nguyên tắc sở hữu dữ liệu:** Worker **không bao giờ** đọc/ghi trực tiếp mảng `srv->clients[]` hay `srv->games[]`. Mọi cập nhật trạng thái RAM đều do luồng chính thực hiện trong `server_handle_db_responses()`.

---

### 5. Giao dịch quyết toán (`BEGIN IMMEDIATE`) & Chống cộng đúp (Idempotency)
**Câu hỏi mẫu:** *Làm thế nào đảm bảo không bị cộng điểm 2 lần (ví dụ khi 2 người cùng đầu hàng hoặc ngắt kết nối cùng lúc) và đảm bảo dữ liệu không mất khi server crash?*

**Trả lời chuẩn:**
- **Transaction `BEGIN IMMEDIATE` trong `storage_settle_game()` (`src/storage/settlement.c`):**
  1. Mở giao dịch với `BEGIN IMMEDIATE;` (xin write-lock ngay từ đầu, kết hợp `PRAGMA journal_mode = WAL;` và `sqlite3_busy_timeout = 2000ms`).
  2. Truy vấn `SELECT status, player_x_id, player_o_id FROM games WHERE id = ?;`. Nếu `status != 'ONGOING'`, lập tức `ROLLBACK;` và trả `STORAGE_ERR_INVALID` — đây là lớp khóa cứng ở tầng DB chống quyết toán 2 lần.
  3. Cập nhật `games`: `status = 'FINISHED'`, `outcome`, `reason`, `winner_id`, `settled_at = CURRENT_TIMESTAMP`.
  4. Cập nhật `users`: Thắng (`+3 points, +1 wins`), Thua (`+0 points, +1 losses`), Hòa (`+1 points, +1 draws` cho cả 2).
  5. `COMMIT;` — mọi thay đổi điểm và trạng thái ván đấu thành công hoặc thất bại **cùng một lúc (atomic)**.
- **Chống cộng đúp ở tầng RAM (`game_slot_t`):**
  - Cờ `slot->settled` và `slot->pending_settle` ngăn gửi 2 lệnh `DB_REQ_SETTLE_GAME` cho cùng 1 ván (ví dụ khi nhận 2 gói `DRAW_RESP` gộp liên tiếp hoặc `RESIGN` đồng thời với `DISCONNECT`).
- **Commit-Before-Confirm & Crash Recovery:**
  - Server chỉ gửi `MOVE_ACK` / `MOVE_BROADCAST` sau khi `DB_REQ_RECORD_MOVE` commit, và chỉ gửi `GAME_OVER` / `STATS_UPDATE` sau khi `DB_REQ_SETTLE_GAME` commit.
  - Khi server khởi động lại sau crash (`SIGKILL`), `storage_recover_crashed_games()` chuyển mọi ván còn `status = 'ONGOING'` thành `'INTERRUPTED'` (`reason = 'SERVER_CRASH'`, không cộng điểm), trong khi các ván `'FINISHED'` trước đó vẫn nguyên vẹn.

---

### 6. Kiểm soát thứ tự nước đi (`expected_seq`)
**Câu hỏi mẫu:** *Vai trò của `expected_seq` trong gói `MOVE` là gì? Nếu client gửi sai `seq` hoặc gửi lặp gói tin thì sao?*

**Trả lời chuẩn:**
- Mỗi ván đấu `game_t` khởi tạo `expected_seq = 1` (quân `X` đi nước 1, quân `O` đi nước 2, ..., tối đa `225`).
- Trong `game_manager_handle_move()` (`src/server/game/match_move.c`), server kiểm tra tuần tự 6 bước:
  1. Trạng thái phiên (`STATE_IN_GAME`, `current_game_id == game_id`, ván không `pending_create`/`settled`/`pending_settle`/`pending_move`).
  2. Quyền sở hữu ván (người gửi phải khớp `player_x_idx/gen` hoặc `player_o_idx/gen`).
  3. Đúng lượt (`slot->game.current_turn == mover_stone`, sai trả `ERR 401`).
  4. **Khớp số thứ tự (`seq == slot->game.expected_seq`, sai trả `ERR 403 ERR_SEQ_MISMATCH`)**.
  5. Tọa độ hợp lệ (`0 <= row, col < 15`, sai trả `ERR 402`).
  6. Ô trống (`board[row][col] == CELL_EMPTY`, sai trả `ERR 402`).
- **Tác dụng:** Chống gửi lặp gói tin (*replay / duplicate packet*), phát hiện mất đồng bộ giữa client và server ngay lập tức mà không làm hỏng bàn cờ. Với `pending_move`, `expected_seq` chỉ tăng trong `game_make_move()` **sau khi** SQLite Worker xác nhận `STORAGE_OK` qua `db_pipe`.

---

### 7. Cô lập trận đấu (Match Isolation) & `generation` Counter
**Câu hỏi mẫu:** *Làm sao 10 trận đấu chạy song song không bị lẫn nước đi sang bàn khác? Biến `generation` trong `client_conn_t` dùng để làm gì?*

**Trả lời chuẩn:**
- **Cô lập trận đấu:**
  - Mỗi trận nằm trong một `game_slot_t` riêng thuộc mảng `srv->games[CARO_MAX_GAMES]` (`32` bàn tối đa), định danh bởi `game_id` duy nhất.
  - Mọi lệnh trận đấu (`MOVE`, `RESIGN`, `OFFER_DRAW`, `DRAW_RESP`) đều mang `game_id`. Server đối chiếu `c->current_game_id == game_id` và kiểm tra người gửi có đúng là `player_x` hoặc `player_o` của `slot` đó không trước khi xử lý. Phản hồi `MOVE_ACK`/`MOVE_BROADCAST`/`GAME_OVER` chỉ gửi tới đúng 2 socket của bàn đó.
- **Vai trò của `generation` counter:**
  - Do mảng `srv->clients[64]` tái sử dụng slot theo index (`0..63`), giả sử Client A (slot 3, `generation = 1`) vừa gửi `DB_REQ_LOGIN` hoặc `DB_REQ_RECORD_MOVE` vào worker, rồi ngắt kết nối ngay. Ngay lập tức Client B kết nối vào đúng slot 3 (`generation = 2`).
  - Khi worker trả về `db_response_t` có `client_idx = 3, generation = 1`, luồng chính kiểm tra `srv->clients[idx].generation == resp.generation`. Vì `2 != 1`, kết quả cũ bị hủy bỏ an toàn — **loại bỏ hoàn toàn lỗi rò rỉ phiên/dữ liệu chéo do tái sử dụng slot/FD**.

---

## PHẦN 2: PHÂN CÔNG CÂU HỎI GỢI Ý THEO VAI TRÒ

| Thành viên | Trọng tâm bảo vệ |
|---|---|
| **Trịnh Ngọc Hoàng Nam (20235793)** | Kiến trúc `server_run()` (`poll()`), non-blocking I/O & `tx_buf`/`rx_buf` budget, Async DB Worker + `self-pipe`, `generation` counter, SQLite schema + `BEGIN IMMEDIATE` + crash recovery, Auth (`SHA-256` + salt + lockout 30s), Telemetry `[DIAG]` & Valgrind/ASan/UBSan. |
| **Đào Nhật Hưng (20235737)** | Giao thức nhị phân 4B Big-Endian + `\t`/`\n`, `protocol_pack_frame`/`protocol_unpack_frame`, luật Caro 15×15 (`game_check_win`), máy trạng thái `pending_create`/`pending_move`/`pending_settle`, Client CLI `poll()` (`stdin` + `socket`), bộ kiểm thử tải 20 client / 10 trận & E2E. |

---

## PHẦN 3: 2 BÀI TẬP LIVE-CODING SỬA NHANH (MODIFICATION DRILLS)

### Drill 1: Thay đổi ngưỡng khóa đăng nhập sai hoặc thời gian hết hạn lời mời (Cấu hình & Logic Server)
- **Đề bài giả định từ hội đồng:** *"Hãy sửa server để giảm số lần đăng nhập sai tối đa từ 5 xuống 3 lần (hoặc đổi thời gian hết hạn lời mời mặc định từ 30s xuống 15s) và kiểm chứng lại bằng test."*
- **Vị trí cần sửa:**
  - Mở `include/server.h` (đăng nhập) và `include/session.h` (lời mời):
    - `AUTH_MAX_FAILED_ATTEMPTS` (dòng 58): đổi `5` → `3` (hoặc `DEFAULT_INVITE_TIMEOUT_SEC` dòng 83: đổi `30` → `15`).
  - Kiểm tra `src/server/commands.c` xem thông báo lỗi `ERR_AUTH_FAILED` có hardcode số lần hay không (tìm `AUTH_MAX_FAILED_ATTEMPTS` để đảm bảo nhất quán).
- **Bước kiểm chứng trên WSL Ubuntu:**
  ```bash
  make clean && make all
  make test
  # Kiểm tra nhanh kịch bản lockout bằng E2E hoặc Python/CLI
  bash tests/test_g3.sh
  ```
- **Tiêu chí đạt:** Biên dịch 0 warning (`-Wall -Wextra -std=c11 -pedantic`), unit tests và regression test liên quan PASS 100%.

### Drill 2: Bổ sung thêm thông tin vào thông điệp `PONG` hoặc log sự kiện `MOVE` (Giao thức & Kiểm thử)
- **Đề bài giả định từ hội đồng:** *"Hãy thêm một trường hoặc tiền tố vào phản hồi `PONG` (ví dụ trả `PONG\t<payload_str>\n` thành có kiểm tra độ dài hoặc thêm log `[PING]` khi nhận `PING`), hoặc thêm kiểm tra mới vào `tests/unit/protocol/protocol_parsing.c` và chạy lại toàn bộ unit test."*
- **Ví dụ thao tác cụ thể (thêm log sự kiện `PING` có cấu trúc bằng `server_log_event`):**
  1. Mở `src/server/commands.c`, tìm nhánh xử lý `CMD_PING` trong `server_handle_client_payload()`.
  2. Gọi `server_log_event(stdout, "PING", "client=%d user=%s", idx, c->username[0] ? c->username : "guest");` trước khi gửi `PONG`.
  3. (Nếu thêm test case) Mở `tests/unit/protocol/protocol_parsing.c`, thêm 1 assertion kiểm tra `protocol_pack_frame` / `protocol_parse_msg` với payload `PING\thello\n`.
- **Bước kiểm chứng trên WSL Ubuntu:**
  ```bash
  make clean && make all && make test
  ./bin/caro_client --test
  bash tests/test_g2.sh
  ```
- **Tiêu chí đạt:** `make all` đạt 0 warning, `bin/test_protocol` tăng số test PASS và toàn bộ `make test` + `test_g2.sh` đạt 100%.
