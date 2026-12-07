# BỘ SLIDE BÁO CÁO ĐỒ ÁN MÔN LẬP TRÌNH MẠNG (NHÓM 8)
## Đề Tài: Cờ Caro Trực Tuyến Bằng C / Linux (Non-blocking Socket & `poll()`)

---

## Slide 1: Trang Bìa & Tổng Quan Đề Tài

- **Tên đề tài:** Xây dựng hệ thống trò chơi Cờ Caro (Gomoku 15×15) trực tuyến theo mô hình Client–Server bằng ngôn ngữ **POSIX C11 / Linux**
- **Nhóm thực hiện:** Nhóm 8
  - **Trịnh Ngọc Hoàng Nam** — MSSV: `20235793`
  - **Đào Nhật Hưng** — MSSV: `20235737`
- **Công nghệ cốt lõi:**
  - TCP Socket không chặn (`O_NONBLOCK`) + Dồn kênh I/O đơn luồng `poll()`
  - Giao thức nhị phân tự thiết kế: `[4B Big-Endian Length][TAB-delimited Payload\n]`
  - Luồng ngầm **SQLite3 Worker** giao tiếp bất đồng bộ qua `self-pipe`
  - Bảo mật mật khẩu **SHA-256 + 16-byte Salt** (chuẩn FIPS 180-4, so sánh constant-time)

---

## Slide 2: Bài Toán & Mục Tiêu Thiết Kế

### Yêu cầu cốt lõi
1. **Đa người chơi đồng thời:** Phục vụ nhiều kết nối và nhiều ván cờ song song (mục tiêu ≥ 20 client / 10 trận đồng thời) trên một luồng mạng duy nhất.
2. **Chống gian lận (Server-Authoritative):** Toàn bộ luật cờ 15×15, lượt đi, số thứ tự nước đi `expected_seq` và tính điểm được kiểm duyệt tập trung trên Server.
3. **Không chặn (Non-blocking) & Công bằng:** Một peer đọc chậm (*slow peer*) hoặc gửi gói tin lỗi/phân mảnh không được làm treo các trận đấu khác.
4. **Bền vững dữ liệu (Persistence):** Lưu trữ tài khoản, ván đấu, nước đi và bảng xếp hạng bằng SQLite; không mất dữ liệu khi tắt/crash server.
5. **An toàn bộ nhớ & Tài nguyên:** Biên dịch `0 warnings` (`-Wall -Wextra -std=c11 -pedantic`), `0` rò rỉ bộ nhớ (Valgrind / ASan) và `0` rò rỉ File Descriptor.

---

## Slide 3: Kiến Trúc Tổng Thể Hệ Thống

```mermaid
flowchart LR
    subgraph Clients["Client CLI (poll: stdin + socket)"]
        C1["Client A (X)"]
        C2["Client B (O)"]
        CN["Client N ..."]
    end

    subgraph Server["Caro Server (Single-Thread Event Loop)"]
        POLL["poll() Event Loop\nRX/TX 64KB Buffers"]
        SESS["Session & Presence\n(generation counter)"]
        GAME["Game & Challenge\nManager (game_slot_t)"]
        RULES["Rules Engine\n(15x15 Gomoku)"]
        Q["Bounded DB Queue\n(Capacity = 64)"]
        DBW["Async SQLite Worker\nThread (BEGIN IMMEDIATE)"]
        PIPE["self-pipe\n(wakeup poll)"]
    end

    DB[("SQLite3\ncaro.db")]
    LOGS[("Match Logs\nlogs/game_id.log")]

    C1 <-->|"4B Len + Payload\nTCP Stream"| POLL
    C2 <-->|"4B Len + Payload\nTCP Stream"| POLL
    CN <-->|"4B Len + Payload\nTCP Stream"| POLL

    POLL --> SESS
    POLL --> GAME
    GAME --> RULES
    GAME -->|"Enqueue Job"| Q
    Q --> DBW
    DBW <--> DB
    DBW -->|"Completion"| PIPE
    PIPE -->|"POLLIN"| POLL
    GAME -->|"After COMMIT"| LOGS
```

- **Nguyên tắc phân tách:** Chỉ **luồng chính `poll()`** được quyền sửa đổi trạng thái `Client` và `Game` trong RAM; Worker chỉ thao tác SQLite và báo kết quả qua `self-pipe`.

---

## Slide 4: Thiết Kế Giao Thức & Xử Lý Dòng Byte TCP

### Cấu trúc Khung Nhị Phân (Binary Framing)
```text
+-----------------------------------+------------------------------------------+
| Length Header (4 bytes)           | Payload Body (N bytes, UTF-8/ASCII)      |
| uint32_t Network Order (htonl)    | <CMD>\t<ARG1>\t<ARG2>\t...\n             |
+-----------------------------------+------------------------------------------+
```

- **An toàn luồng TCP:**
  - Giải quyết **Partial `recv`/`send`**: Duy trì bộ đệm tích lũy `rx_buf` / `tx_buf` (64 KB) và `tx_offset` cho từng kết nối; chỉ bật `POLLOUT` khi `tx_len > tx_offset`.
  - Giải quyết **Coalesced Frames**: Vòng lặp bóc tách tối đa `16` khung/tick (*budget*) để chống *starvation* cho các client khác.
  - **Chống tấn công khung lỗi / Slowloris:** Từ chối ngay `len == 0`, `len > 4096` hoặc thiếu `\n` cuối khung; đóng socket không hoạt động quá 30s.
- **Định danh mở rộng:**
  - `request_id` (>0): Ghép nối phản hồi bất đồng bộ với đúng yêu cầu client (`0` cho push từ server).
  - `game_id` & `seq`: Cô lập tuyệt đối giữa các ván cờ và chống đánh sai thứ tự / gửi lặp (`ERR 403`).

---

## Slide 5: Luồng Nghiệp Vụ & Cơ Chế Commit-Before-Confirm

```mermaid
sequenceDiagram
    participant A as Client A (X)
    participant S as Server poll()
    participant W as SQLite Worker
    participant B as Client B (O)

    A->>S: CHALLENGE\treq\tbob
    S->>B: INVITE\tinvite_id\talice
    B->>S: ACCEPT\treq\tinvite_id
    Note over S: pending_create = true
    S->>W: DB_REQ_CREATE_GAME
    W-->>S: self-pipe (STORAGE_OK, game_id)
    S->>A: GAME_START\tgame_id\tX\tbob
    S->>B: GAME_START\tgame_id\tO\talice

    A->>S: MOVE\tgame_id\tseq=1\t7\t7
    Note over S: 6-step check + pending_move = true
    S->>W: DB_REQ_RECORD_MOVE
    W-->>S: self-pipe (COMMIT OK)
    Note over S: Update RAM board & logs/game_id.log
    S->>A: MOVE_ACK\tgame_id\t1\t7\t7
    S->>B: MOVE_BROADCAST\tgame_id\t1\tX\t7\t7

    Note over A,B: Nước thắng >= 5 quân liên tiếp
    Note over S: pending_settle = true
    S->>W: DB_REQ_SETTLE_GAME (BEGIN IMMEDIATE)
    W-->>S: self-pipe (COMMIT OK)
    S->>A: GAME_OVER + STATS_UPDATE + GAME_LOG_*
    S->>B: GAME_OVER + STATS_UPDATE + GAME_LOG_*
```

---

## Slide 6: An Toàn Đồng Thời, Bảo Mật & Khả Năng Phục Hồi

1. **Chống lỗi tái sử dụng File Descriptor (`generation` counter):**
   - Mỗi kết quả từ DB Worker mang theo `(client_idx, generation)`. Nếu client đã ngắt kết nối và slot bị tái sử dụng cho người mới, `generation` không khớp → hủy bỏ phản hồi cũ an toàn.
2. **Bảo mật xác thực (`auth.c`):**
   - Băm mật khẩu bằng **SHA-256 + 16-byte random salt**, so sánh *constant-time*.
   - Kiểm soát **1 phiên đăng nhập / tài khoản** (`ERR 203`) và khóa tạm **30 giây** sau 5 lần sai mật khẩu liên tiếp.
3. **Tính nguyên tử & Phục hồi sự cố (`storage.c`):**
   - Chốt ván và cộng điểm (`WIN +3`, `DRAW +1`, `LOSS +0`) trong transaction `BEGIN IMMEDIATE`, đảm bảo *idempotency* (chống cộng đúp).
   - Khi Server khởi động lại sau `SIGKILL`, các ván còn `ONGOING` tự động chuyển thành `INTERRUPTED` (`SERVER_CRASH`, 0 điểm).
   - Quá tải hàng đợi DB (> 64 jobs) trả về `ERR 500` thay vì treo hoặc sập server; lỗi `SQLITE_BUSY`/`READONLY` trả `ERR 501` và giữ nguyên trạng thái bàn cờ.

---

## Slide 7: Kết Quả Kiểm Thử Chức Năng & Hồi Quy (G1 – G5)

| Hạng mục kiểm thử | Lệnh / Script | Kết quả đo đạc thực tế |
|---|---|---|
| **Biên dịch chuẩn C11** | `make clean && make all` | **0 compiler warnings** (`-Wall -Wextra -std=c11 -pedantic`) |
| **C Unit Tests** | `make test` | **699 / 699 PASS** (`protocol`: 187, `game`: 134, `storage`: 326, `auth`: 52) |
| **Client CLI Self-Tests** | `./bin/caro_client --test` | **13 / 13 PASS** (parser, board, `rank`, `log`, `STATS_UPDATE`) |
| **Nghiệm thu G2 (20 conn & framing)** | `bash tests/test_g2.sh` | **26 / 26 suites PASS (100%)** |
| **Nghiệm thu G3 (Auth & Game)** | `bash tests/test_g3.sh --invite-timeout 1.0` | **28 / 28 test cases PASS (100%)** |
| **Nghiệm thu G4 (DB & Recovery)** | `bash tests/test_e2e_g4.sh --invite-timeout 1.0` | **81 / 81 test cases PASS (100%)** (kể cả `SIGKILL`, `SQLITE_BUSY`) |
| **Nghiệm thu G5 (Load & Contention)** | `bash tests/test_g5.sh` | **7 / 7 test cases PASS (100%)** |

---

## Slide 8: Hiệu Năng Tải, An Toàn Bộ Nhớ & Valgrind (Tuần 5–6)

### 1. Kiểm thử tải 20 tài khoản / 10 trận đồng thời (`T5H1-01`, `docs/evidence/g5_load_summary.txt`)
- **Thông lượng (15s):** **22 vòng**, **220 trận đấu**, **1.980 nước đi** với SQLite thật.
- **Độ trễ nước đi (Move Latency):** `p50 = 50.88 ms` | `p95 = 97.56 ms` | `max = 186.01 ms`.
- **Tranh chấp & Tương tác (`T5H2`, `T5H3`):** **5/5** kịch bản frame lỗi / slow peer / TCP RST / mời hết hạn / `MOVE` sai lượt-`seq` đều bị cô lập, **4 trận nền vẫn hoàn thành bình thường**; đối soát `ss -tan` (`LISTEN=1, ESTAB=8`).
- **Tài nguyên Server:** FD ổn định (`startup fds=10` → đỉnh tải `fds=30` → `cleanup_done fds=4`), RSS `~12 MB`.

### 2. Kiểm chứng bộ nhớ bằng ASan/UBSan/LSan & Valgrind 3.26.0
- **ASan + UBSan + LSan (`make sanitize`, `docs/evidence/asan_summary.txt`):** **0 lỗi, 0 rò rỉ** qua toàn bộ unit test + `test_g5.sh --duration 5` (70 trận, 630 nước).
- **Valgrind 3.26.0 (`docs/evidence/valgrind_report.txt`):** **7 / 7 lần chạy PASS** với **0 bytes leaked**, **0 blocks in use at exit**, **0 errors**:
  - `test_protocol` (1/1 allocs), `test_game` (5/5 allocs), `test_storage` (25,687/25,687 allocs), `test_auth` (1,110/1,110 allocs), `caro_client --test` (1/1), `caro_server --test` (546/546), và **Live `caro_server` + `T5H3-01` + `SIGTERM`** (1,226 allocs / 1,226 frees, `1,419,772 B`).

---

## Slide 9: Phân Công & Đóng Góp Thành Viên

| Thành viên | MSSV | Các hạng mục phụ trách chính (Tuần 1 – Tuần 6) |
|---|---|---|
| **Trịnh Ngọc Hoàng Nam** | `20235793` | - Thiết lập repo, `Makefile` chuẩn C11 (`sanitize` target), kiểm chứng **Clean-Clone (`T6N2`)**.<br>- Lõi mạng `poll()` non-blocking, bộ đệm RX/TX, quản lý phiên & `generation` counter (`server.c`).<br>- Xác thực **SHA-256 + Salt**, schema SQLite, **Async DB Worker** (`self-pipe`, `BEGIN IMMEDIATE`), phục hồi sau crash.<br>- Telemetry `[DIAG]`, gia cố chống quá tải/re-entrancy, kiểm chứng **ASan/UBSan/Valgrind**, **Báo cáo kỹ thuật (`T6N1`)**. |
| **Đào Nhật Hưng** | `20235737` | - Đặc tả giao thức & module dùng chung `protocol.c` (framing 4B, strict parser, `ERR 100..501`).<br>- Lõi luật cờ Caro Gomoku 15×15 độc lập (`game.c`, overline, hòa 225 ô).<br>- Quản lý thách đấu (`CHALLENGE`/`ACCEPT`/timeout 30s), `game_slot_t`, luồng **Commit-Before-Confirm** & `GAME_LOG_*`/`rank`.<br>- **Client CLI** dồn kênh `poll()` + bàn cờ ASCII 15×15, toàn bộ bộ test tự động **G1–G5**, **Demo Guide (`T6H1`) & Slide (`T6H2`)**. |

---

## Slide 10: Giới Hạn Hệ Thống & Hướng Phát Triển

### Các giới hạn hiện tại (Out-of-Scope)
- **Giao diện người dùng:** Sử dụng Terminal CLI (ASCII 15×15), chưa có giao diện đồ họa (GUI/Web).
- **Bảo mật kênh truyền:** Sử dụng TCP thuần phục vụ môi trường LAN/localhost học thuật, chưa tích hợp mã hóa **TLS/SSL**.
- **Kết nối lại giữa trận (Reconnect):** Khi người chơi rớt mạng giữa ván, hệ thống xử lý xử thua ngay (*forfeit*) để giải phóng phòng, chưa hỗ trợ giữ chỗ kết nối lại.
- **Quy mô cấu hình mặc định:** Giới hạn tĩnh `64` client và `32` ván đồng thời trên 1 tiến trình Server.

### Hướng phát triển tiếp theo
1. Tích hợp **OpenSSL** để mã hóa luồng TCP khi triển khai qua Internet.
2. Xây dựng **WebSocket Bridge + Web UI** (tái sử dụng nguyên vẹn lõi Server C11).
3. Bổ sung **hàng đợi ghép cặp tự động (Matchmaking)** và tính điểm **ELO**.

---
*Cảm ơn thầy/cô và các bạn đã lắng nghe! Sẵn sàng phần Demo trực tiếp & Hỏi đáp.*
