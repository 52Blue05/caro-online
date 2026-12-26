# BÁO CÁO KỸ THUẬT TỔNG KẾT ĐỒ ÁN (FINAL TECHNICAL REPORT)
## DỰ ÁN: HỆ THỐNG CỜ CARO TRỰC TUYẾN BẰNG C/LINUX (NHÓM 8)

- **Học phần:** Thực hành Lập trình mạng (IT4062)
- **Nhóm thực hiện:** Nhóm 8
  - **Trịnh Ngọc Hoàng Nam (MSSV: 20235793)** — Server Core (`poll()`, RX/TX non-blocking, fairness/DoS), Async SQLite Worker & `self-pipe`, Schema & Transaction quyết toán, Bảo mật xác thực (`SHA-256` + salt + lockout), Telemetry & Sanitizer/Valgrind.
  - **Đào Nhật Hưng (MSSV: 20235737)** — Đặc tả giao thức & Parser 4-byte Big-Endian, Bộ máy luật Caro 15×15, Client CLI bất đồng bộ (`poll()`), Máy trạng thái `pending_*` (Commit-Before-Confirm), Kiểm thử tải & E2E (G1–G5).
- **Ngôn ngữ & Chuẩn biên dịch:** C11 (`gcc -Wall -Wextra -std=c11 -pedantic -O2 -D_POSIX_C_SOURCE=200809L`), 0 cảnh báo biên dịch.
- **Thư viện liên kết:** POSIX Sockets / `poll()`, `pthread`, `libsqlite3`.

---

## 1. TỔNG QUAN & KIẾN TRÚC HỆ THỐNG

Hệ thống Cờ Caro trực tuyến cho phép tối đa **64 kết nối TCP đồng thời** (`SERVER_MAX_CLIENTS`) và **32 ván cờ song song** (`CARO_MAX_GAMES`), hỗ trợ đăng ký/đăng nhập bảo mật, sảnh chờ trực tuyến, thách đấu thời gian thực, chơi cờ Caro 15×15 bằng chuột hoặc bàn phím, đầu hàng, xin hòa, xử thua khi hết giờ hoặc mất kết nối, bảng xếp hạng phân trang và nhật ký ván đấu bền vững qua sự cố.

### 1.1. Sơ đồ kiến trúc tổng thể

```mermaid
flowchart LR
    subgraph Clients["Client TUI và CLI (src/client/interactive.c)"]
        CLI1["Client 1 (poll: stdin + sock_fd)"]
        CLI2["Client N (poll: stdin + sock_fd)"]
    end

    subgraph ServerMain["Server Main Thread (Single-Threaded poll())"]
        LFD["listen_fd (poll_fds[0])"]
        CFD["client_fds (poll_fds[2..65])\nrx_buf[64KB] / tx_buf[64KB]"]
        FSM["State Machine\n(client_state_t, game_slot_t,\ninvite, 6-step move validation)"]
        LOG["File Logs\nlogs/game_<id>.log"]
    end

    subgraph AsyncDB["Async SQLite Worker (pthread)"]
        RQ["db_req_queue[64]\n(mutex + cond)"]
        WK["server_db_worker_thread\n(SHA-256 + SQLite WAL)"]
        SP["db_pipe[2] (self-pipe)\npoll_fds[1]"]
    end

    DB[("SQLite DB\ncaro.db (WAL)")]

    CLI1 <-->|"TCP 4B Big-Endian + \\t/\\n"| CFD
    CLI2 <-->|"TCP 4B Big-Endian + \\t/\\n"| CFD
    LFD --> CFD
    CFD <--> FSM
    FSM --> LOG
    FSM -->|"Enqueue (non-blocking,\nERR 500 if full)"| RQ
    RQ --> WK
    WK <-->|"BEGIN IMMEDIATE"| DB
    WK -->|"db_resp_queue[64]\n+ write 1B self-pipe"| SP
    SP -->|"POLLIN wakeup"| FSM
```

### 1.2. Tổ chức mã nguồn
| Thành phần | Tệp nguồn | Vai trò chính |
|---|---|---|
| **Giao thức & Băm** | `include/protocol.h`, `src/common/protocol.c`, `src/common/frame.c`, `src/common/decode.c`, `include/sha256.h`, `src/common/sha256.c` | Đóng khung 4-byte Big-Endian, tách token `\t`, parser lệnh/lỗi, SHA-256 thuần C11 (FIPS 180-4). |
| **Luật cờ Caro** | `include/game.h`, `src/server/game/game.c` | Bàn cờ 15×15 độc lập mạng/SQL: đặt quân, kiểm tra thắng 4 hướng (`>= 5` quân, hỗ trợ overline), hòa 225 ô. |
| **Lưu trữ & Bảo mật** | `include/storage.h`, `schema.sql`, `src/storage/`, `include/auth.h`, `src/server/lobby/auth.c` | SQLite WAL, schema `users`/`games`/`moves`, `BEGIN IMMEDIATE` quyết toán, crash recovery, salt 16B + so sánh constant-time. |
| **Server Core** | `include/server.h`, `src/server/network/event_loop.c`, `src/server/network/io.c`, `src/server/game/match_move.c`, `src/server/db/db_queue.c` | Vòng lặp `poll()`, I/O non-blocking, budget chống starvation, quản lý lời mời/ván đấu, DB worker & telemetry `[DIAG]`. |
| **Client TUI và CLI** | `src/client/interactive.c`, `src/client/tui/`, `src/client/ansi/` | `poll()` theo dõi terminal và socket. Chọn ô bằng chuột hoặc phím. Dùng `--cli` để gõ lệnh. |
| **Đồng hồ** | `src/server/game/match_clock.c`, `src/client/clock.c` | Server cấp 300 giây mỗi người, dừng khi ghi nước đi hoặc chờ xử lý mất kết nối. Client chỉ hiển thị. [Quy tắc và kiểm thử](../clock_mouse.md). |

---

## 2. GIAO THỨC TẦNG ỨNG DỤNG (4-BYTE BIG-ENDIAN & `\t`/`\n`)

Giao thức được đặc tả chi tiết tại [`docs/protocol.md`](../protocol.md) và đã được đối chiếu khớp 100% với `include/protocol.h` và `src/common/protocol.c`, `src/common/frame.c`, `src/common/decode.c`.

### 2.1. Định dạng khung nhị phân (Binary Framing)
```text
+-----------------------------------+------------------------------------------+
| Length Header (4 bytes, uint32_t) | Payload Body (N bytes, ASCII/UTF-8)      |
| Network Byte Order (htonl/ntohl)  | <CMD>\t<ARG1>\t...\t<ARGN>\n             |
+-----------------------------------+------------------------------------------+
```
- **Length Header:** Cố định 4 byte (`PROTO_HEADER_SIZE = 4`), chỉ tính độ dài phần Payload (không gồm 4 byte header). Chuyển đổi bằng `htonl()` khi gửi (`protocol_pack_frame`) và `ntohl()` khi nhận (`protocol_unpack_frame`).
- **Giới hạn an toàn:**
  - `PROTO_MAX_PAYLOAD_SIZE = 4096` bytes cho mỗi khung đơn lẻ.
  - `PROTO_MAX_FRAME_BUFFER = 65536` bytes cho bộ đệm tích lũy `rx_buf`/`tx_buf`.
  - `PROTO_MAX_TOKENS = 80`, `PROTO_MAX_TOKEN_LEN = 256`.
  - Khung có `payload_len == 0`, `payload_len > 4096`, hoặc thiếu `\n` cuối payload bị từ chối ngay (`PROTO_ERR_INVALID_FRAME` / `PROTO_ERR_PAYLOAD_TOO_LARGE`) và server đóng socket.

### 2.2. Các trường mở rộng & Bộ lệnh chuẩn hóa
- **Ba trường định danh cốt lõi:**
  1. `request_id` (`uint32_t`): Ghép nối phản hồi `OK`/`ERR`/`ONLINE_LIST`/`LEADERBOARD_*`/`GAME_LOG_*` với yêu cầu của client trong môi trường bất đồng bộ (`req_id = 0` cho bản tin đẩy chủ động từ server).
  2. `game_id` (`uint32_t`): Cô lập các trận đấu đồng thời (`GAME_START`, `MOVE`, `MOVE_ACK`, `MOVE_BROADCAST`, `RESIGN`, `OFFER_DRAW`, `DRAW_RESP`, `GAME_OVER`, `GAME_LOG_*`).
  3. `seq` / `expected_seq` (`uint32_t`, bắt đầu từ `1`): Phát hiện mất đồng bộ thứ tự nước đi hoặc gói tin lặp (`ERR 403 ERR_SEQ_MISMATCH`).
- **Tập lệnh & Mã lỗi:** Gồm **28 loại lệnh** (`CMD_PING`..`CMD_STATS_UPDATE` trong `CMD_TABLE`) và **19 mã lỗi** chuẩn hóa (`100–103` Framing/Syntax, `200–203` Auth, `300–303` Lobby/Invite, `400–404` Gameplay, `500–501` Internal/DB). Các phản hồi lớn (`ONLINE_LIST`, `LEADERBOARD_*`, `GAME_LOG_*`) được truyền theo luồng nhiều khung `<= 4096` bytes.

---

## 3. VÒNG LẶP SỰ KIỆN ĐƠN LUỒNG `poll()`, BỘ ĐỆM RX/TX & NGÂN SÁCH TÀI NGUYÊN

### 3.1. Bố trí `poll_fds` trong `server_run()`
Server sử dụng một luồng chính duy nhất gọi `caro_poll(srv->poll_fds, srv->poll_count, poll_timeout)` (`src/server/network/event_loop.c`):
- `poll_fds[0]`: `listen_fd` (`POLLIN`) — `server_accept_new_client()` chấp nhận toàn bộ kết nối đang chờ tới khi gặp `EAGAIN`/`EWOULDBLOCK`.
- `poll_fds[1]`: `db_pipe[0]` (`POLLIN`) — `server_handle_db_responses()` nhận kết quả hoàn tất từ SQLite Worker.
- `poll_fds[2 .. poll_count-1]`: Các socket client đang mở (`POLLIN`, và chỉ bật `POLLOUT` khi `c->tx_len > c->tx_offset` để triệt tiêu busy-loop CPU 100%).

### 3.2. Xử lý Partial `recv()`/`send()` & Bảo vệ công bằng (Fairness)
- **RX (`server_handle_client_read` + `server_process_pending_frames`):**
  - Đọc non-blocking vào `c->rx_buf + c->rx_len` với trần `SERVER_READ_BUDGET_BYTES = 32768` bytes mỗi lượt `POLLIN`.
  - Giải đóng khung tối đa `SERVER_FRAME_BUDGET = 16` khung/lượt, dịch phần byte dư bằng `memmove()` (xử lý *fragmented* và *coalesced frames*).
  - Nếu trong `rx_buf` vẫn còn khung hoàn chỉnh (kiểm tra nhẹ bằng `server_client_has_pending_frame()` không tốn 4KB stack), `server_run()` đặt `poll_timeout = 0` và xử lý nốt ở bước 4 của vòng lặp để tránh đói khung (*frame starvation*).
- **TX (`server_queue_send` + `server_handle_client_write`):**
  - Đóng gói khung vào `c->tx_buf` (`65536` bytes), tự động compact bằng `memmove()` khi có khoảng trống đã gửi trước `tx_offset`.
  - Nếu `tx_buf` đầy (peer đọc chậm / *slow peer*), server tăng `diag_tx_overflow_drops`, ghi log `TX_OVERFLOW` và ngắt kết nối peer chậm mà không ảnh hưởng các trận khác.
  - Gửi non-blocking với `MSG_NOSIGNAL` (kết hợp `SIGPIPE` bị bỏ qua) và cập nhật `tx_offset`.
- **Chống Slowloris:** Client giữ khung dở dang (`rx_len > 0 && !server_client_has_pending_frame(c)`) quá `SERVER_FRAME_TIMEOUT_SEC = 10` giây sẽ bị ngắt kết nối kèm log `TIMEOUT`.

---

## 4. MÁY TRẠNG THÁI (STATE MACHINES)

### 4.1. Vòng đời phiên kết nối (`client_state_t`)
```mermaid
stateDiagram-v2
    [*] --> STATE_DISCONNECTED
    STATE_DISCONNECTED --> STATE_UNAUTHENTICATED: accept()
    STATE_UNAUTHENTICATED --> STATE_IN_LOBBY: LOGIN OK
    STATE_IN_LOBBY --> STATE_IN_INVITE: CHALLENGE / CHALLENGE_REQ
    STATE_IN_INVITE --> STATE_IN_LOBBY: DECLINE / ERR 302 (30s)
    STATE_IN_INVITE --> STATE_IN_GAME: ACCEPT -> DB_REQ_CREATE_GAME OK
    STATE_IN_GAME --> STATE_IN_LOBBY: GAME_OVER (COMMIT xong)
    STATE_UNAUTHENTICATED --> STATE_DISCONNECTED: EOF / Timeout / Error
    STATE_IN_LOBBY --> STATE_DISCONNECTED: EOF / Error
    STATE_IN_INVITE --> STATE_DISCONNECTED: EOF / Error
    STATE_IN_GAME --> STATE_DISCONNECTED: EOF -> Forfeit & Settle
```

### 4.2. Máy trạng thái ván đấu Commit-Before-Confirm (`game_slot_t`)
Để đảm bảo tính nhất quán tuyệt đối giữa RAM và SQLite (không bao giờ phát `GAME_START`, `MOVE_ACK` hay `GAME_OVER` giả khi ghi DB thất bại), `game_slot_t` sử dụng 3 pha `pending_*`:
1. **`pending_create`:** Khi người nhận chấp nhận thách đấu, slot được cấp phát với `pending_create = true` và đẩy `DB_REQ_CREATE_GAME`. Chỉ khi worker trả `STORAGE_OK`, server mới gán `game_id`, chuyển 2 client sang `STATE_IN_GAME` và gửi `GAME_START`. Nếu một bên ngắt kết nối trong lúc chờ, server gửi `DB_REQ_ABORT_GAME` (`DISCONNECT_PENDING`) và giải phóng người còn lại về `STATE_IN_LOBBY`.
2. **`pending_move`:** Khi nhận `MOVE`, `game_manager_handle_move()` thực hiện **6 bước kiểm duyệt** (trạng thái phiên/ván, quyền người chơi X/O, đúng lượt `current_turn`, đúng `seq == expected_seq`, tọa độ `0..14`, ô trống `CELL_EMPTY`). Sau đó server **giữ nguyên bàn cờ/lượt/seq trong RAM** và đẩy `DB_REQ_RECORD_MOVE`. Chỉ khi nhận `STORAGE_OK` từ `db_pipe`, luồng chính mới gọi `game_make_move()`, gửi `MOVE_ACK` + `MOVE_BROADCAST` và ghi `logs/game_<id>.log`. Server xử lý yêu cầu đầu hàng sau khi ghi xong nước đi đang chờ. Khi phát hiện ngắt kết nối, server khóa riêng bàn đó và tính hạn 3 giây theo đồng hồ đơn điệu. Nếu nước đi đã gửi kết thúc ván thì kết quả nước đi được ưu tiên. Nếu cả hai ngắt trong hạn, server hủy ván và giữ nguyên điểm. Nếu chỉ một người ngắt, đối phương thắng khi hết hạn.
3. **`pending_settle` & `settled`:** Khi ván kết thúc (5 quân/overline, hòa 225 ô, xin hòa, đầu hàng, rớt mạng), server đặt `pending_settle = true` và gửi `DB_REQ_SETTLE_GAME`. Sau khi transaction commit thành công, server đặt `settled = true`, gửi `GAME_OVER`, `STATS_UPDATE`, luồng `GAME_LOG_*` (`req_id = 0`), mở khóa 2 client về `STATE_IN_LOBBY` và giải phóng slot.

---

## 5. LƯU TRỮ SQLITE, GIAO DỊCH QUYẾT TOÁN & ASYNC DB WORKER

### 5.1. Lược đồ SQLite (`src/storage/`)
Server bật `PRAGMA foreign_keys = ON;`, `PRAGMA journal_mode = WAL;` (cho file DB trên đĩa), và `sqlite3_busy_timeout(2000)` (cấu hình được qua `CARO_DB_BUSY_TIMEOUT`).
- **`users`**: `id` (PK), `username` (`UNIQUE COLLATE NOCASE`), `salt`, `password_hash`, `points` (`>= 0`), `wins`, `draws`, `losses`, `created_at`.
- **`games`**: `id` (PK), `player_x_id` (FK), `player_o_id` (FK, `CHECK (player_x_id <> player_o_id)`), `status` (`'ONGOING' | 'FINISHED' | 'INTERRUPTED'`), `outcome`, `reason`, `winner_id` (FK), `created_at`, `settled_at`.
- **`moves`**: `id` (PK), `game_id` (FK `ON DELETE CASCADE`), `seq` (`1..225`), `user_id` (FK), `stone` (`'X'|'O'`), `row` (`0..14`), `col` (`0..14`), `created_at`, `UNIQUE (game_id, seq)`, `UNIQUE (game_id, row, col)`.
- **Chỉ mục (Indexes):** `idx_users_username`, `idx_users_ranking (points DESC, wins DESC, username ASC)`, `idx_games_players`, `idx_games_status`, `idx_moves_game_seq`.

### 5.2. Quyết toán nguyên tử (`BEGIN IMMEDIATE`) & Phục hồi sau sự cố
- **`storage_settle_game()`:** Mở giao dịch `BEGIN IMMEDIATE;`, kiểm tra `SELECT status, player_x_id, player_o_id FROM games WHERE id = ?;`. Nếu `status != 'ONGOING'`, lập tức `ROLLBACK` và trả `STORAGE_ERR_INVALID` (chống cộng điểm đúp ở tầng DB). Nếu hợp lệ, cập nhật `games.status = 'FINISHED'` và cộng điểm nguyên tử cho `users` (`WIN: +3 points, +1 wins`; `LOSS: +1 losses`; `DRAW: +1 points, +1 draws` cho cả 2) rồi `COMMIT;`.
- **`storage_recover_crashed_games()`:** Gọi khi server khởi động, chuyển toàn bộ ván `ONGOING` còn sót do `SIGKILL`/crash thành `INTERRUPTED` (`reason = 'SERVER_CRASH'`, 0 điểm), giữ nguyên dữ liệu các ván `FINISHED`.

### 5.3. Async DB Worker, `self-pipe` & `generation` Counter
- **Hàng đợi giới hạn:** `db_req_queue[DB_QUEUE_CAPACITY]` và `db_resp_queue[DB_QUEUE_CAPACITY]` (`64` phần tử), đồng bộ bằng `db_queue_mutex` + `db_queue_cond`. Khi hàng đợi đầy, `server_queue_db_request()` không chặn mà trả `ERR 500` (`ERR_INTERNAL_SERVER`).
- **Thông báo `self-pipe`:** Worker xử lý xong ghi 1 byte vào `db_pipe[1]`, đánh thức `poll_fds[1]` (`db_pipe[0]`) trên luồng chính ngay lập tức. Worker không bao giờ truy cập trực tiếp `srv->clients[]` hay `srv->games[]`.
- **`generation` Counter:** Mỗi `client_conn_t` mang bộ đếm `generation` tăng đơn điệu khi ngắt kết nối. Mọi `db_request_t` và `challenge_invite_t` đều sao chép `generation`. Khi nhận kết quả từ worker, luồng chính đối chiếu `c->generation == resp.generation`; nếu khác (slot đã đóng hoặc bị tái sử dụng cho client mới), kết quả cũ bị hủy bỏ an toàn.

### 5.4. Bảo mật xác thực (`src/server/lobby/auth.c`, `src/common/sha256.c`)
- Mật khẩu được băm bằng `SHA-256` kèm 16-byte random salt đọc từ `/dev/urandom`; kiểm tra bằng hàm so sánh hằng số thời gian (*constant-time*) chống timing attack.
- Chống brute-force: `auth_throttle_entry_t` khóa tài khoản `30` giây (`AUTH_LOCKOUT_DURATION_SEC`) bằng `ERR 201` sau `5` lần sai liên tiếp (`AUTH_MAX_FAILED_ATTEMPTS`).
- Telemetry (`server_log_event`, `server_log_diagnostics`) tuyệt đối không ghi mật khẩu, salt hay password hash.

---

## 6. KẾT QUẢ KIỂM THỬ & THÔNG SỐ ĐO THỰC TẾ (G1 – G5)

### 6.1. Bảng tổng hợp kiểm thử hồi quy chức năng (G1 – G5)
| Hạng mục kiểm thử | Lệnh thực thi | Kết quả | Ghi chú |
|---|---|---|---|
| **Biên dịch chuẩn C11** | `make clean && make all` | **0 warnings** | `-Wall -Wextra -std=c11 -pedantic` |
| **C Unit Tests** | `make test` | **699 / 699 PASS** | `test_protocol` (187), `test_game` (134), `test_storage` (326), `test_auth` (52) |
| **Client Self-Tests** | `./bin/caro_client --test` | **13 / 13 PASS** | Framing, parser, `rank`, `log`, `STATS_UPDATE` |
| **Mốc G2 (Mạng & Luật)** | `bash tests/test_g2.sh` | **26 / 26 PASS** | 20 kết nối đồng thời, fragmented/coalesced, FD leak = 0 |
| **Mốc G3 (Auth & Match)** | `bash tests/test_g3.sh --invite-timeout 1.0` | **28 / 28 PASS** | SHA-256, lockout, 6-step move validation, 2 trận song song |
| **Mốc G4 (DB & E2E)** | `bash tests/test_e2e_g4.sh --invite-timeout 1.0` | **81 / 81 PASS** | 10c/5m & 20c/10m, `SIGKILL` recovery, `SQLITE_BUSY`/`READONLY`, log >4KB |
| **Mốc G5 (Load & Contention)** | `bash tests/test_g5.sh` | **7 / 7 PASS** | 20 tài khoản / 10 trận đồng thời, slow-peer, TCP RST, 2-CLI + `ss -tan` |

### 6.2. Kết quả trên bản đã tách module

Bài thử 15 giây trên Linux, địa chỉ loopback: 48 vòng, mỗi vòng 10 trận đồng thời, tổng cộng 480 ván và 4.320 nước đi. Độ trễ trung vị 2,30 ms, phân vị thứ 95 là 8,72 ms. Số file descriptor của server trước và sau bài tải đều là 9.

Xem [cách chạy và phạm vi kiểm chứng](../verification.md) và [sơ đồ mã nguồn](../architecture.md).
