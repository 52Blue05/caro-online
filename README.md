# Cờ Caro Trực Tuyến bằng C/Linux (Caro Online)

Dự án môn học Lập trình mạng - Nhóm 8.  
Hệ thống trò chơi cờ Caro (Gomoku) trực tuyến theo mô hình Client-Server phục vụ nhiều client kết nối đồng thời trên nền tảng POSIX C11/Linux socket không chặn và `poll()`.

---

## 1. Thông Tin Thành Viên và Phân Công

| Thành viên | MSSV | Vai trò & Trách nhiệm chính |
|---|---|---|
| **Trịnh Ngọc Hoàng Nam** | **20235793** | Quản lý repo, build system (Makefile), Socket I/O non-blocking, Event loop `poll()`, Quản lý phiên/kết nối, Luật cờ Caro Gomoku 15x15, Xác thực tài khoản, Tích hợp SQLite. |
| **Đào Nhật Hưng** | **20235737** | Đặc tả giao thức ứng dụng, Framing & Parser (`protocol.c`), CLI Client dồn kênh `poll()`, Kiểm thử tích hợp G1, Tài liệu tiến độ Tuần 1, Ghép cặp/thách đấu, Bot kiểm thử. |

---

## 2. Cấu Trúc Thư Mục Dự Án

```text
caro-online/
├── Makefile                    # Hệ thống build tự động chuẩn POSIX C11 (GCC)
├── .gitignore                  # Bỏ qua binary, object, db, logs, agent state
├── README.md                   # Tài liệu tổng quan và hướng dẫn build/chạy/test
├── bin/                        # File thực thi (caro_server, caro_client, test_protocol, test_game, test_storage, test_auth)
├── build/                      # Intermediate object files (*.o)
├── schema.sql                  # Schema cơ sở dữ liệu SQLite (users, games, moves)
├── include/                    # Header files công khai
│   ├── protocol.h              # Giao thức framing nhị phân 4 byte, strict parser và struct thông điệp
│   ├── server.h                # Cấu trúc server, client context, RX/TX buffers, challenge/game manager
│   ├── game.h                  # Bàn cờ 15x15 Gomoku, trạng thái ô, luật thắng >= 5 quân, overline & hòa
│   ├── storage.h               # Giao diện lưu trữ SQLite, quản lý tài khoản, trận đấu và nước đi
│   ├── auth.h                  # Giao diện băm mật khẩu có muối (salt) và kiểm tra xác thực
│   └── sha256.h                # Module mã hóa SHA-256 độc lập chuẩn FIPS 180-4
├── src/                        # Mã nguồn C
│   ├── common/                 # Module dùng chung
│   │   ├── protocol.c          # Đóng gói, unpack khung, strict parser số và phân tách TAB
│   │   └── sha256.c            # Hiện thực SHA-256 thuần C11 không phụ thuộc thư viện ngoài
│   ├── server/                 # Module Server
│   │   ├── main.c              # Server CLI entry point và xử lý tín hiệu SIGINT/SIGTERM
│   │   ├── server.c            # Vòng đời server, kết nối, I/O và event loop poll()
│   │   ├── server_commands.c   # Parse/dispatch lệnh giao thức
│   │   ├── server_db.c         # DB worker, hàng đợi yêu cầu và phản hồi SQLite
│   │   ├── server_game.c       # Quản lý trận đấu, lời mời và log trận
│   │   ├── server_internal.h   # Giao diện nội bộ giữa các module server
│   │   ├── game.c              # Thuật toán luật cờ Caro Gomoku 15x15 độc lập 100% với mạng/SQL
│   │   ├── storage.c           # Truy vấn SQLite bằng Prepared Statements, khôi phục crash an toàn
│   │   └── auth.c              # Sinh salt ngẫu nhiên 16 bytes, băm mật khẩu và so sánh constant-time
│   └── client/                 # Module Client CLI
│       ├── main.c              # Kết nối server, dispatch lệnh và quản lý poll() CLI
│       ├── ui.c                # Trạng thái ván cờ, hiển thị bàn cờ và phản hồi server
│       └── client_internal.h   # Kiểu trạng thái và giao diện nội bộ client
├── tests/                      # Kiểm thử đơn vị, đối kháng và tích hợp
│   ├── test_protocol.c         # Bộ 109 unit tests kiểm tra giao thức & parser
│   ├── test_game.c             # Bộ 134 unit tests kiểm tra luật cờ Caro 15x15 độc lập
│   ├── test_storage.c          # Bộ 113 unit tests kiểm tra SQLite và phục hồi dữ liệu
│   ├── test_auth.c             # Bộ 52 unit tests kiểm tra SHA-256, salt và constant-time verification
│   ├── test_g3_suite.py        # Kịch bản E2E kiểm tra xác thực, thách đấu và 4 client chơi 2 trận
│   ├── test_g3.sh              # Script shell chạy trọn gói nghiệm thu Mốc G3
│   ├── test_g3_results.log     # Nhật ký kết quả kiểm thử thực tế mốc G3
│   ├── test_g2_suite.py        # Kịch bản E2E kiểm tra tải 20 kết nối, framing biên và rò rỉ FD
│   ├── test_g2.sh              # Script shell chạy trọn gói nghiệm thu Mốc G2
│   ├── test_g2_results.log     # Nhật ký kết quả kiểm thử thực tế mốc G2
│   ├── test_integration_g1.py  # Kịch bản kiểm thử tích hợp mốc G1
│   └── test_integration_g1.sh  # Script shell chạy trọn gói nghiệm thu Mốc G1
├── logs/                       # Thư mục lưu file log chi tiết từng trận cờ (logs/game_<id>.log)
└── docs/                       # Tài liệu thiết kế kiến trúc, ca sử dụng, giao thức, tiến độ
    ├── architecture.md         # Kiến trúc hệ thống và luồng dữ liệu
    ├── protocol.md             # Đặc tả giao thức tầng ứng dụng
    ├── use_cases.md            # Đặc tả 22 ca sử dụng toàn dự án
    ├── progress_week1.md       # Báo cáo tiến độ và bằng chứng kiểm thử Tuần 1 (Mốc G1)
    ├── progress_week2.md       # Báo cáo tiến độ và bằng chứng kiểm thử Tuần 2 (Mốc G2)
    └── progress_week3.md       # Báo cáo tiến độ và bằng chứng kiểm thử Tuần 3 (Mốc G3)
```

---

## 3. Yêu Cầu Môi Trường & Cài Đặt Nhanh (Clean-Clone Setup)

- **Hệ điều hành**: Linux (Ubuntu 20.04/22.04/24.04, Debian) hoặc Windows với WSL (Khuyến nghị WSL Ubuntu) hoặc MinGW-w64 (MSYS2 UCRT64).
- **Trình biên dịch**: GCC (hỗ trợ C11, cờ `-Wall -Wextra -std=c11 -pedantic -O2 -D_POSIX_C_SOURCE=200809L`).
- **Công cụ build & thư viện**: GNU Make (>= 4.0), `libsqlite3-dev`, Python 3.8+, `valgrind`, `iproute2` (`ss`).

Cài đặt đầy đủ các gói phụ thuộc trên Ubuntu / Debian / WSL chỉ với một lệnh:
```bash
sudo apt update && sudo apt install -y build-essential gcc make libsqlite3-dev python3 valgrind iproute2
```

---

## 4. Hướng Dẫn Biên Dịch

```bash
# Biên dịch toàn bộ các thành phần và chạy unit test protocol:
make all

# Chỉ biên dịch Server:
make server

# Chỉ biên dịch Client:
make client

# Chạy riêng unit test protocol:
make test

# Dọn dẹp thư mục build/ và bin/:
make clean
```
*Lưu ý: Toàn bộ mã nguồn biên dịch sạch 100% không cảnh báo (zero warnings) với `-Wall -Wextra -std=c11 -pedantic`.*

---

## 5. Hướng Dẫn Chạy Demo Hai Client Đồng Thời (Mốc G1)

Để kiểm chứng hai client kết nối và trao đổi thông điệp PING/PONG độc lập với Server, mở 3 cửa sổ terminal riêng biệt:

### Bước 1: Khởi động Server (Terminal 1)
```bash
./bin/caro_server -p 8888
```
*Server sẽ khởi tạo socket non-blocking trên cổng 8888 và bước vào vòng lặp `poll()`.*

### Bước 2: Khởi động Client 1 — Alice (Terminal 2)
```bash
./bin/caro_client -h 127.0.0.1 -p 8888
caro> help
caro> ping Hello_from_Alice
# Màn hình hiển thị: [SERVER] PONG: Hello_from_Alice
caro> 
```

### Bước 3: Khởi động Client 2 — Bob (Terminal 3)
```bash
./bin/caro_client -h 127.0.0.1 -p 8888
caro> ping Hello_from_Bob
# Màn hình hiển thị: [SERVER] PONG: Hello_from_Bob
caro> quit
```

### Bước 4: Kiểm tra tính độc lập và phục hồi
- Khi Bob gõ `quit`, Server ngắt kết nối cho Bob an toàn và giải phóng tài nguyên.
- Quay lại Terminal 2 (Alice), gõ tiếp lệnh:
  ```bash
  caro> ping Alice_still_active
  # Màn hình tiếp tục hiển thị: [SERVER] PONG: Alice_still_active
  ```
- Kết nối một Client 3 mới vào để kiểm chứng Server tái sử dụng slot kết nối cũ mà không cần khởi động lại.

### Các chế độ chạy tiện ích của Client CLI:
```bash
# 1. Chạy tự kiểm thử nội bộ Client:
./bin/caro_client --test

# 2. Batch mode (gửi PING, chờ PONG, kiểm tra khớp echo, thoát mã 0/1):
./bin/caro_client -p 8888 --ping "my_ping_message"

# 3. Xem hướng dẫn lệnh CLI:
./bin/caro_client --help
```

---

## 6. Hướng Dẫn Chạy Kiểm Thử Tự Động Nghiệm Thu G1

Dự án cung cấp bộ kịch bản kiểm thử tích hợp tự động toàn diện kiểm tra 7 hạng mục chuyên sâu:
1. Hai tiến trình Client C chạy đồng thời chế độ batch mode.
2. Hai socket TCP bền vững gửi/nhận PING/PONG song song.
3. Client 1 ngắt kết nối đột ngột (EOF), Client 2 tiếp tục hoạt động bình thường.
4. Client 3 kết nối vào tái sử dụng slot thành công.
5. Mạng phân mảnh: truyền từng byte một (1 byte / 20ms) cho cả header 4 byte và payload, server tự ghép khung chính xác.
6. Gói tin gộp: 2 khung trong 1 lần ghi socket, server bóc tách lần lượt cả 2 khung.
7. Tương tác CLI qua stdin pipe và shutdown server sạch sẽ qua tín hiệu.

### Lệnh chạy kiểm thử tích hợp:
```bash
# Cách 1: Chạy bằng script Shell (tự động build, khởi động server, chạy test):
./tests/test_integration_g1.sh

# Cách 2: Chạy trực tiếp qua Python 3:
python3 tests/test_integration_g1.py
```
*Kết quả chi tiết được lưu trữ tại `tests/test_g1_results.log`.*

---

## 7. Báo Cáo Tiến Độ Tuần 1 (Đạt Mốc Nghiệm Thu G1)

Toàn bộ 8/8 đầu việc theo kế hoạch Tuần 1 đã hoàn thành xuất sắc 100%:
- [x] **T1N1**: Khởi tạo repository, Makefile chuẩn C11, skeleton server/client (`66f0b23`).
- [x] **T1N2**: Chốt cấu trúc `client_conn_t`, `game_t` và thuật toán luật Caro Gomoku 15x15 (29/29 tests pass).
- [x] **T1N3**: Hoàn thiện khung socket non-blocking và event loop `poll()` đơn luồng.
- [x] **T1N4**: Tích hợp framing 4-byte big-endian, bộ đệm RX/TX, xử lý PING/PONG và ngắt kết nối an toàn (`8ab2614`).
- [x] **T1H1**: Đặc tả 22 ca sử dụng dự án, chốt luật Caro 15x15 thắng >= 5 quân (`docs/use_cases.md`).
- [x] **T1H2**: Đặc tả giao thức và parser dùng chung `protocol.c` (52/52 tests pass, 0 warning).
- [x] **T1H3**: Hiện thực Client CLI dồn kênh `poll()` cho stdin và socket, hỗ trợ ping/help/quit và batch mode.
- [x] **T1H4**: Kiểm chứng mốc hai client đồng thời và nghiệm thu G1 (7/7 suites pass, log tại `tests/test_g1_results.log`).

Chi tiết xem tại tài liệu nghiệm thu: [`docs/progress_week1.md`](docs/progress_week1.md).

---

## 8. Báo Cáo Tiến Độ Tuần 2 (Đạt Mốc Nghiệm Thu G2)

Toàn bộ 8/8 đầu việc theo kế hoạch Tuần 2 đã hoàn thành xuất sắc 100% và được kiểm toán độc lập xác nhận (**VICTORY CONFIRMED**):
- [x] **T2N1**: Hoàn thiện RX và TX non-blocking tích lũy khung, xử lý partial write offset, từ chối header > 4KB hoặc độ dài 0 byte.
- [x] **T2N2**: Ngân sách xử lý 16 khung/vòng lặp, timeout 30s chống slowloris, starvation decoupling xử lý dứt điểm các burst gói tin gộp, `POLLOUT` chỉ bật khi còn dữ liệu.
- [x] **T2N3**: Quản lý phiên và trạng thái client riêng biệt (`CLIENT_STATE_CONNECTED`, `CLIENT_STATE_AUTH`, v.v.), phân biệt phiên tạm `guest_<fd>` với tài khoản thật.
- [x] **T2N4**: Rà soát đóng socket và giải phóng bộ nhớ, kiểm chứng `/proc/<pid>/fd` phục hồi đúng 5 baseline FDs sau bão kết nối (0 descriptor leak).
- [x] **T2H1**: Hoàn thiện module luật Caro 15x15 Gomoku độc lập 100% với mạng/SQL (thắng 4 hướng, overline ≥6 quân, hòa 225 ô — 134/134 assertions pass).
- [x] **T2H2**: Hardening parser (`parse_strict_uint32`), từ chối số âm, số tràn, thiếu trường, tọa độ ngoài 15x15; CLI hiển thị `[SERVER ERROR]` và `[CONNECTION LOST]`.
- [x] **T2H3**: Bot kiểm thử 20 kết nối đồng thời với lưu lượng hỗn hợp (rapid, fragmented 1B/10ms, coalesced burst, slow drip) đạt 100% message echo.
- [x] **T2H4**: Bổ sung kiểm thử luật 4 góc, thắng ≥6 quân, hòa 225 ô và 938,342 lượt fuzz test đối kháng không phát hiện lỗi.

### Lệnh chạy kiểm thử nghiệm thu Mốc G2:
```bash
# Chạy bộ test tự động trọn gói Mốc G2:
bash tests/test_g2.sh

# Chạy riêng unit test luật cờ Caro 15x15 (134 assertions):
make test_game
```
Chi tiết xem tại tài liệu nghiệm thu: [`docs/progress_week2.md`](docs/progress_week2.md).

---

## 9. Báo Cáo Tiến Độ Tuần 3 (Đạt Mốc Nghiệm Thu G3)

Toàn bộ 8/8 đầu việc theo kế hoạch Tuần 3 đã hoàn thành xuất sắc 100%, vượt qua tất cả 408 C unit tests và 28/28 kịch bản E2E kiểm định:
- [x] **T3N1**: Thiết kế Schema SQLite (`schema.sql`) với `users`, `games`, `moves`, ràng buộc ID, seq và API lưu trữ (`include/storage.h`, `src/server/storage.c`) (113/113 tests pass).
- [x] **T3N2**: Hiện thực băm mật khẩu SHA-256 + 16-byte random salt, so sánh constant-time và hàng đợi luồng ngầm Async DB Worker Queue giao tiếp qua self-pipe (52/52 tests pass).
- [x] **T3N3**: Kiểm soát phiên đơn (Single active session), chống brute-force khóa 30s sau 5 lần sai, bảo vệ race condition tái sử dụng FD bằng số thế hệ `generation` counter.
- [x] **T3N4**: Tích hợp xác thực vào luồng chơi (chỉ tài khoản đăng nhập mới được thách đấu/chơi), ghi nhận nhật ký hiện diện `[PRESENCE]`.
- [x] **T3H1**: Cơ chế thách đấu thời gian thực (`CHALLENGE`, `ACCEPT`, `DECLINE`), khóa 2 chiều người chơi, quét timeout tự hủy sau 30 giây (`ERR 302`), từ chối người chơi đang bận (`ERR 301`).
- [x] **T3H2**: Quản lý ván cờ độc lập trong RAM (`game_slot_t`), kiểm duyệt nước đi 6 bước chặt chẽ trên Server (state, player, turn, seq, bounds, vacancy), phản hồi `MOVE_ACK` và `MOVE_BROADCAST`.
- [x] **T3H3**: Xử lý đầy đủ các kết cục trận đấu (Thắng 5 quân liên tiếp, Hòa, Đầu hàng `RESIGN`, Rớt mạng forfeit) và chốt trạng thái một lần duy nhất trong RAM (*idempotency*).
- [x] **T3H4**: Kiểm thử 4 tài khoản chơi 2 trận song song không rò rỉ sự kiện (`TC-T4-01`), ghi log chi tiết từng trận cờ (`logs/game_<id>.log`), nâng cấp Client CLI tương tác với 13 lệnh và bàn cờ ASCII 15x15.

### Lệnh chạy kiểm thử nghiệm thu Mốc G3:
```bash
# 1. Chạy trọn gói bộ 28 kịch bản kiểm thử E2E Tuần 3:
bash tests/test_g3.sh --invite-timeout 1.0

# 2. Chạy tự kiểm thử Client CLI:
./bin/caro_client --test

# 3. Chạy toàn bộ 408 Unit Tests (Protocol, Rules, Storage, Auth):
make test
```

### Hướng dẫn Chơi thử Cờ Caro Trực tiếp qua CLI:
1. **Khởi động Server**:
   ```bash
   ./bin/caro_server -p 8888
   ```
2. **Khởi động Client 1 (Alice)**:
   ```bash
   ./bin/caro_client 127.0.0.1 8888
   REGISTER alice pass123
   LOGIN alice pass123
   CHALLENGE bob
   ```
3. **Khởi động Client 2 (Bob)**:
   ```bash
   ./bin/caro_client 127.0.0.1 8888
   REGISTER bob pass456
   LOGIN bob pass456
   ACCEPT 1
   ```
4. **Đánh cờ**:
   - Alice (quân X): `MOVE 7 7`
   - Bob (quân O): `MOVE 7 8`
   - Bàn cờ ASCII 15x15 cập nhật theo thời gian thực trên cả 2 màn hình!

Chi tiết xem tại tài liệu nghiệm thu: [`docs/progress_week3.md`](docs/progress_week3.md).

---

## 10. Báo Cáo Tiến Độ Tuần 4 (Đạt Mốc Nghiệm Thu G4)

Toàn bộ 8/8 đầu việc theo kế hoạch Tuần 4 đã hoàn thành 100%, biên dịch sạch **0 compiler warnings** và vượt qua toàn bộ **699 C unit tests** + **81/81 E2E tests G4** (cùng hồi quy G2 26/26, G3 28/28):
- [x] **T4N1**: Mở rộng SQLite Worker với hàng đợi giới hạn (`DB_QUEUE_CAPACITY = 64`) và `self-pipe` cho `CREATE_GAME`, `RECORD_MOVE`, `SETTLE_GAME`, `ABORT_GAME`, `GET_LEADERBOARD`, `GET_GAME_LOG`.
- [x] **T4N2**: Chốt ván và tính điểm nguyên tử trong transaction `BEGIN IMMEDIATE` (WIN +3, DRAW +1, LOSS +0; `ABORTED`/`INTERRUPTED` 0 điểm; chống cộng đúp *idempotent*).
- [x] **T4N3**: Xử lý lỗi `SQLITE_BUSY` / `SQLITE_READONLY` trả `ERR 501` không báo thành công giả; tự động chuyển ván `ONGOING` → `INTERRUPTED` khi server khởi động lại sau crash (`SIGKILL`).
- [x] **T4N4**: Đối chiếu nhất quán 3 chiều giữa dữ liệu SQLite, giao thức wire (`GAME_LOG_*`) và file `logs/game_<id>.log` trước và sau restart.
- [x] **T4H1**: Hoàn thiện luồng menu Client CLI (`register`/`login`, `online`, `challenge`/`accept`/`decline`, `move`, `resign`, `draw`, `rank`, `log <id>`) không cần nhập `seq` thủ công (13/13 self-tests pass).
- [x] **T4H2**: Cơ chế *Commit-Before-Confirm* (`pending_create`, `pending_move`, `pending_settle`), bảo toàn bàn cờ/lượt đi khi lỗi DB và xử lý ngắt kết nối khi đang chờ ghi.
- [x] **T4H3**: Bảng xếp hạng phân trang chuẩn (`points DESC, wins DESC, username ASC`), luồng nhật ký ván đấu (`GAME_LOG_*` + `STATS_UPDATE`) gửi cho cả hai người chơi sau khi `COMMIT`.
- [x] **T4H4**: Kiểm thử tích hợp 10 client / 5 trận đồng thời và 20 client / 10 trận đồng thời (`T4-01`, `T4-06`) đạt 0 cross-leak, 0 FD leak.

### Lệnh chạy kiểm thử nghiệm thu Mốc G4:
```bash
# 1. Chạy trọn gói bộ 81 kịch bản kiểm thử E2E Tuần 4:
bash tests/test_e2e_g4.sh --invite-timeout 1.0

# 2. Chạy toàn bộ 699 Unit Tests (Protocol, Rules, Storage, Auth) & Client Self-Tests (13/13):
make test && ./bin/caro_client --test

# 3. Chạy kiểm thử hồi quy Mốc G2 và G3:
bash tests/test_g2.sh && bash tests/test_g3.sh --invite-timeout 1.0
```

Chi tiết xem tại tài liệu nghiệm thu: [`docs/progress_week4.md`](docs/progress_week4.md).

---

## 11. Báo Cáo Tiến Độ Tuần 5 (Đạt Mốc Nghiệm Thu G5)

Toàn bộ 8/8 đầu việc theo kế hoạch Tuần 5 (`T5N1`–`T5N4`, `T5H1`–`T5H4`) đã hoàn thành 100%, biên dịch sạch **0 compiler warnings**, đạt **0 lỗi / 0 rò rỉ bộ nhớ** dưới `ASan + UBSan + LSan` (`make sanitize`) và vượt qua toàn bộ kiểm thử hồi quy G2 (26/26), G3 (28/28), G4 (81/81) và G5 (7/7):
- [x] **T5N1**: Bổ sung log có cấu trúc (`server_log_event`) và telemetry `[DIAG]` định kỳ / `SIGUSR1` (số FD mở `/proc/self/fd`, RSS `/proc/self/statm`, độ sâu hàng đợi DB, `tx_ovf`, `rx_err`), tuyệt đối không log mật khẩu.
- [x] **T5N2**: Gia cố công bằng `poll()` và chống quá tải dưới tải 20 client / 10 trận (`server_disconnect_client()` an toàn tái nhập, `server_client_has_pending_frame()`, `POLLOUT` chỉ bật khi có dữ liệu gửi, giới hạn hàng đợi DB trả `ERR 500`).
- [x] **T5N3**: Kiểm chứng bộ nhớ bằng `make sanitize` (`-fsanitize=address,undefined`) và đường cơ sở FD (`startup fds=10` → `cleanup_done fds=4`, `T5H1-01 FDs=10->10`), **0 ASan/UBSan/LSan errors** (`tests/g5_asan.log`).
- [x] **T5N4**: Bản build phát hành sạch 0 cảnh báo (`make clean && make all && make test`).
- [x] **T5H1**: Bộ kiểm thử tải 20 tài khoản / 10 trận đồng thời (`tests/test_g5_suite.py`, `tests/test_g5.sh`, hỗ trợ `--duration 1800` cho soak 30 phút). Đợt chạy 15s đạt **22 vòng, 220 trận, 1980 nước, p50=50.88ms, p95=97.56ms**.
- [x] **T5H2**: 5/5 kịch bản tranh chấp giao thức/trạng thái dưới tải (frame lỗi/quá khổ/0-byte/phân mảnh/gộp gói, slow peer, TCP RST đột ngột, mời trùng/hết hạn, `MOVE` sai lượt/sai `seq`/sai `game_id`/OOB/ô đã đánh).
- [x] **T5H3**: Kiểm thử tương tác 2-CLI nhận lời mời/nước cờ bất đồng bộ khi chờ `stdin` (0 cross-leak) và đối soát `ss -tan` (`tests/g5_ss.log`).
- [x] **T5H4**: Kiểm thử hồi quy toàn diện G1–G5 đạt 100%.

### Lệnh chạy kiểm thử nghiệm thu Mốc G5:
```bash
# 1. Chạy bộ kiểm thử tải, tranh chấp & 2-CLI Tuần 5 (mặc định 15s; dùng --duration 1800 cho soak 30 phút):
bash tests/test_g5.sh

# 2. Biên dịch & kiểm chứng bộ nhớ với AddressSanitizer + UBSan + LSan:
make sanitize && make test && ./bin/caro_client --test && bash tests/test_g5.sh --duration 5
```

Chi tiết xem tại tài liệu nghiệm thu: [`docs/progress_week5.md`](docs/progress_week5.md).

---

## 12. Báo Cáo Tiến Độ Tuần 6 (Đạt Mốc Nghiệm Thu G6 — Hoàn Thiện & Bảo Vệ)

Toàn bộ các đầu việc Tuần 6 (`T6N1`–`T6N4`, `T6H1`–`T6H4`) hoàn thiện hồ sơ kỹ thuật, kiểm chứng Valgrind & Clean-Clone, tài liệu demo/slide/hỏi đáp bảo vệ và kiểm thử hồi quy phát hành cuối cùng (**Mốc G6**):

- **Báo cáo kỹ thuật tổng kết (`T6N1`)**: [`docs/technical_report.md`](docs/technical_report.md) — Kiến trúc tổng thể, giao thức framing 4-byte + `\t`/`\n`, event loop `poll()`, state machine *Commit-Before-Confirm*, thiết kế SQLite & số liệu đo đạc thực tế G1–G6.
- **Hướng dẫn cài đặt sạch (`T6N2`)**: Tài liệu hóa đầy đủ phụ thuộc (`build-essential`, `gcc`, `make`, `libsqlite3-dev`, `python3`, `valgrind`, `iproute2`) và quy trình `make clean && make all && make test`.
- **Hướng dẫn sử dụng & Kịch bản Demo (`T6H1`)**: [`docs/demo_guide.md`](docs/demo_guide.md) — Kịch bản demo từng bước (đăng ký/đăng nhập, thách đấu, thắng 5 quân, lỗi `ERR 401`/`403`, ngắt kết nối forfeit, `rank`, `log <id>`, demo 2 laptop qua LAN & đối soát DB/log).
- **Slide thuyết trình (`T6H2`)**: [`docs/presentation_slides.md`](docs/presentation_slides.md) — Bộ 10 slide trình bày kèm sơ đồ Mermaid kiến trúc/tuần tự, số liệu đo đạc thực tế, phân công đóng góp và giới hạn hệ thống.
- **Tài liệu ôn tập & Hỏi đáp bảo vệ (`T6N3` / `T6H3`)**: [`docs/defense_qa.md`](docs/defense_qa.md) — Giải đáp chuyên sâu cho cả 2 thành viên cùng bài tập thực hành sửa code trực tiếp.
- **Bằng chứng kiểm chứng Valgrind & Nghiệm thu G6 (`T6N4` / `T6H4`)**: Thư mục [`docs/evidence/`](docs/evidence/) (bao gồm `valgrind_report.txt`) và báo cáo nghiệm thu [`docs/progress_week6.md`](docs/progress_week6.md).
