# HƯỚNG DẪN SỬ DỤNG & KỊCH BẢN DEMO TRỰC TIẾP (USER & DEMO GUIDE)

**Dự án:** Cờ Caro Trực Tuyến bằng C/Linux (Non-blocking Socket & `poll()`)  
**Nhóm 8:** Trịnh Ngọc Hoàng Nam (20235793) & Đào Nhật Hưng (20235737)  
**Demo bằng chuột và đồng hồ:** mở [hướng dẫn 3 cửa sổ](../../README.md) và [kịch bản hết giờ](../clock_mouse.md). Các lệnh bên dưới dành riêng cho chế độ `--cli` để kiểm tra giao thức, lịch sử và demo qua LAN.

**Mục tiêu:** Tài liệu hướng dẫn cài đặt từ repo sạch, sử dụng Client CLI đầy đủ tính năng, và kịch bản demo trực tiếp (1 máy cục bộ & 2 laptop qua mạng LAN) phục vụ bảo vệ đồ án Tuần 6 (Mốc G6).

---

## 1. Cài Đặt Môi Trường & Biên Dịch (Clean-Clone Setup)

### 1.1. Cài đặt các gói phụ thuộc (Ubuntu / Debian / WSL)
Trên máy Linux hoặc WSL Ubuntu mới, cài đặt bộ công cụ biên dịch, SQLite, Python3, Valgrind và `iproute2` (`ss`):

```bash
sudo apt update
sudo apt install -y build-essential gcc make libsqlite3-dev libncurses-dev python3 python3-pyte sqlite3 valgrind iproute2
```

### 1.2. Biên dịch & Kiểm thử nhanh trước khi Demo
Từ thư mục gốc của dự án:

```bash
# 1. Dọn dẹp và biên dịch toàn bộ (Server, Client, Unit Tests) — yêu cầu 0 warnings
make clean && make all

# 2. Chạy toàn bộ C Unit Tests (Protocol, Game Rules, Storage, Auth)
make test

# 3. Chạy tự kiểm thử nội bộ của Client CLI
./bin/caro_client --test
```

*(Tùy chọn) Xóa database và log cũ nếu muốn bắt đầu phiên demo hoàn toàn sạch:*
```bash
rm -f caro.db caro.db-wal caro.db-shm logs/game_*.log
```

---

## 2. Tổng Quan Các Lệnh Client CLI

Sau khi kết nối thành công, Client CLI hiển thị dấu nhắc `caro>` và hỗ trợ các lệnh theo ngữ cảnh:

| Nhóm lệnh | Cú pháp | Mô tả |
|---|---|---|
| **Xác thực** | `register <user> <pass>` | Đăng ký tài khoản mới (tên `3..31` ký tự, mật khẩu `>= 4` ký tự) |
| | `login <user> <pass>` | Đăng nhập vào hệ thống (mỗi tài khoản chỉ 1 phiên hoạt động) |
| **Sảnh chờ (Lobby)** | `online` | Xem danh sách người chơi đang trực tuyến và trạng thái (`LOBBY`/`IN_GAME`) |
| | `challenge <user>` | Gửi lời mời thách đấu đến người chơi đang ở sảnh (hết hạn sau 30s) |
| | `accept [invite_id]` | Chấp nhận lời mời thách đấu đang chờ |
| | `decline [invite_id]` | Từ chối lời mời thách đấu |
| **Trong trận (In-Game)** | `move <row> <col>` | Đánh quân tại tọa độ `(row, col)` trong `0..14` (ví dụ `move 7 7`, hoặc gõ tắt `7 7`) |
| | `board` | Vẽ lại bàn cờ ASCII 15×15 hiện tại |
| | `draw` / `offer_draw` | Gửi đề nghị hòa cho đối thủ |
| | `accept_draw` / `decline_draw` | Đồng ý / từ chối đề nghị hòa |
| | `resign` | Đầu hàng ván đấu hiện tại |
| **Thống kê & Lịch sử** | `rank [limit] [offset]` | Xem bảng xếp hạng (mặc định top 10, sắp xếp `points DESC, wins DESC`) |
| | `log <game_id>` | Xem lại toàn bộ lịch sử nước đi của một ván đấu |
| **Hệ thống** | `help` / `?` | Xem hướng dẫn lệnh theo trạng thái hiện tại |
| | `ping <msg>` | Kiểm tra kết nối TCP tới Server (`PONG`) |
| | `quit` / `exit` | Ngắt kết nối và thoát Client |

---

## 3. Kịch Bản Demo Trực Tiếp Từng Bước (Live Demo Script)

Mở **3 cửa sổ Terminal** (Terminal 1 cho Server, Terminal 2 cho **Alice**, Terminal 3 cho **Bob**).

### Bước 1: Khởi động Server (Terminal 1)
```bash
./bin/caro_server -p 8888
```
*Ghi chú tùy chọn:*
- `-h <ip>`: Địa chỉ bind (mặc định `0.0.0.0`, lắng nghe mọi card mạng).
- `-p <port>`: Cổng TCP (mặc định `8888`).
- `-d <db_path>`: Đường dẫn file SQLite (mặc định `caro.db`).
- `--diag-interval <sec>`: Chu kỳ in telemetry `[DIAG]` (mặc định `10` giây).

### Bước 2: Đăng ký & Đăng nhập 2 tài khoản (Terminal 2 & 3)
Trên **Terminal 2 (Alice)**:
```bash
./bin/caro_client --cli -h 127.0.0.1 -p 8888
caro> register alice pass123
caro> login alice pass123
```
Trên **Terminal 3 (Bob)**:
```bash
./bin/caro_client --cli -h 127.0.0.1 -p 8888
caro> register bob pass456
caro> login bob pass456
```
Kiểm tra danh sách trực tuyến trên một trong hai terminal:
```text
caro> online
```
*Kỳ vọng:* Cả `alice` và `bob` xuất hiện với trạng thái `LOBBY` (hoặc `IDLE`).

### Bước 3: Thách đấu & Chấp nhận (Challenge / Accept)
Trên **Terminal 2 (Alice)**:
```text
caro> challenge bob
```
- Alice nhận thông báo đang chờ phản hồi (`INVITE_SENT`).
- **Bob** tự động nhận được thông báo đẩy bất đồng bộ ngay khi đang chờ nhập liệu ở dấu nhắc `caro>`:
  `[CHALLENGE] alice invited you to a match (invite_id=1). Type 'accept 1' or 'decline 1'.`

Trên **Terminal 3 (Bob)**:
```text
caro> accept 1
```
*Kỳ vọng:* Server tạo ván đấu trong SQLite (`BEGIN IMMEDIATE` / `CREATE_GAME`) xong mới gửi `GAME_START` cho cả hai. **Alice** cầm quân **X** (đi trước), **Bob** cầm quân **O** (đi sau). Bàn cờ 15×15 ASCII được vẽ trên cả hai màn hình.

### Bước 4: Đánh cờ & Thắng 5 quân liên tiếp (Win 5-in-a-row)
Lần lượt nhập các nước đi để Alice thắng theo hàng ngang tại hàng 7 (cột 5 → 9):

1. **Alice (X):** `move 7 5`
2. **Bob (O):** `move 8 5`
3. **Alice (X):** `move 7 6`
4. **Bob (O):** `move 8 6`
5. **Alice (X):** `move 7 7`
6. **Bob (O):** `move 8 7`
7. **Alice (X):** `move 7 8`
8. **Bob (O):** `move 8 8`
9. **Alice (X):** `move 7 9`  *(Đủ 5 quân X liên tiếp)*

*Kỳ vọng:*
- Sau mỗi nước đi hợp lệ, bàn cờ ASCII trên cả 2 terminal cập nhật tức thì với ký hiệu nước vừa đánh.
- Ở nước thứ 9, Server kiểm duyệt thắng 5 quân, ghi SQLite transaction (`SETTLE_GAME`: Alice `+3` điểm, Bob `+0` điểm), rồi phát `GAME_OVER`, `STATS_UPDATE`, và đẩy tự động nhật ký ván đấu `GAME_LOG_*` cho cả hai người chơi, sau đó đưa cả hai về `LOBBY`.

### Bước 5: Demo xử lý lỗi — Đánh sai lượt (`ERR 401`), sai tọa độ (`ERR 102`/`402`) & sai `seq` (`ERR 403`)
Tạo một ván mới (`challenge bob` → `accept <id>`):

1. **Lỗi sai lượt (`ERR 401`):** Khi đang là lượt của **Alice (X)**, trên terminal của **Bob (O)** gõ:
   ```text
   caro> move 5 5
   ```
   *Kỳ vọng:* Bob nhận `[SERVER ERROR 401] Not your turn! Please wait for your opponent to move.` — Trận đấu tiếp tục bình thường, bàn cờ không bị sai lệch.

2. **Lỗi tọa độ ngoài biên / ô đã đánh (`ERR 102` / `ERR 402`):** Alice đánh `move 7 7`, sau đó Alice (hoặc Bob ở lượt tiếp theo) đánh lại `move 7 7` hoặc `move 20 20`:
   *Kỳ vọng:* Server từ chối với `ERR 402` (ô đã có quân) hoặc `ERR 102` (tọa độ ngoài `0..14`).

3. **Lỗi sai thứ tự nước đi `seq` (`ERR 403` — Out-of-order / Replay protection):**
   - Client CLI chuẩn tự động tăng `expected_seq` nên luôn gửi đúng `seq`. Để chứng minh Server từ chối gói tin sai `seq`, mở một terminal phụ và gửi 1 frame `MOVE` giả mạo có `seq = 999` (ví dụ hoặc chạy test tranh chấp `T5H2-05` trong `tests/g5/resilience.py`):
     ```bash
     python3 -c '
     import socket, struct
     def pack(s): b=s.encode(); return struct.pack("!I", len(b))+b
     s=socket.create_connection(("127.0.0.1", 8888))
     s.sendall(pack("LOGIN\t1\talice_probe\tpass123\n"))
     '
     ```
     *(Trong demo trực tiếp, có thể chạy nhanh bài test tự động chuyên biệt cho `ERR 403` bằng cách chỉ ra `T5H2-05` trong `tests/g5_results.log` hoặc dùng `tests/test_e2e_g4_suite.py` — giúp tiết kiệm thời gian và tránh làm rớt phiên CLI đang demo).*

### Bước 6: Demo ngắt kết nối giữa trận (Disconnect Forfeit)
Trong ván đấu đang diễn ra giữa Alice và Bob (sau khi đã đánh ít nhất 1–2 nước):
1. Trên **Terminal 3 (Bob)**, nhấn `Ctrl + C` (hoặc gõ `quit`) để giả lập rớt mạng đột ngột.
2. Quan sát **Terminal 2 (Alice)**:
   - Ngay lập tức nhận thông báo `GAME_OVER` với lý do đối thủ ngắt kết nối (`OPPONENT_DISCONNECTED`), **Alice thắng (+3 điểm)** và quay về `LOBBY`.
   - Gõ `online`: chỉ còn `alice` ở trạng thái `LOBBY`.
3. Quan sát **Terminal 1 (Server)**: ghi nhận sự kiện `[DISCONNECT]` và `[DIAG]` giải phóng FD sạch sẽ.

### Bước 7: Demo Bảng xếp hạng (`rank`) & Xem lại lịch sử ván đấu (`log <game_id>`)
Trên **Terminal 2 (Alice)**:
```text
caro> rank
```
*Kỳ vọng:* Hiển thị bảng xếp hạng với `alice` đứng đầu (`6` điểm, `2` thắng, `0` thua nếu đã thắng 2 ván trên), `bob` (`0` điểm, `2` thua).

Xem lại chi tiết từng nước đi của ván #1:
```text
caro> log 1
```
*Kỳ vọng:* Server truy vấn SQLite và trả về `GAME_LOG_HDR`, danh sách từng nước `GAME_LOG_MOVE` (tọa độ, quân `X`/`O`, `seq`), và `GAME_LOG_END`.

---

## 4. Hướng Dẫn Demo 2 Laptop Qua Mạng LAN

Khi demo trên 2 máy tính thật kết nối cùng mạng Wi-Fi / LAN:

1. **Trên Laptop 1 (Chạy Server + Client 1):**
   - Tìm địa chỉ IP LAN của máy:
     ```bash
     ip -4 addr show | grep inet
     # hoặc: hostname -I
     ```
     *(Giả sử IP LAN là `192.168.1.50`).*
   - Nếu có tường lửa (`ufw`), mở cổng `8888/tcp`:
     ```bash
     sudo ufw allow 8888/tcp
     ```
   - Khởi động Server lắng nghe trên mọi giao diện mạng (`0.0.0.0`):
     ```bash
     ./bin/caro_server -h 0.0.0.0 -p 8888
     ```
   - Mở Terminal thứ 2 trên Laptop 1 để chạy Client 1:
     ```bash
     ./bin/caro_client --cli -h 127.0.0.1 -p 8888
     ```

2. **Trên Laptop 2 (Chạy Client 2):**
   - Kiểm tra thông mạng tới Laptop 1:
     ```bash
     ping -c 3 192.168.1.50
     ```
   - Kết nối Client 2 tới IP LAN của Laptop 1:
     ```bash
     ./bin/caro_client --cli -h 192.168.1.50 -p 8888
     ```

3. **Kiểm tra trạng thái socket TCP thực tế (trên Laptop 1):**
   ```bash
   ss -tan | grep 8888
   ```
   *Kỳ vọng:* Thấy `LISTEN` trên `0.0.0.0:8888` và 2 kết nối `ESTAB` (1 từ `127.0.0.1`, 1 từ IP của Laptop 2).

---

## 5. Kiểm Chứng Log Sao Lưu, SQLite & Telemetry Server

Sau khi demo xong, có thể kiểm chứng tính bền vững dữ liệu và trạng thái tài nguyên Server bằng các lệnh sau:

1. **Kiểm tra file log trận đấu (`logs/game_<id>.log`):**
   ```bash
   ls -lh logs/
   cat logs/game_1.log
   ```
   *Mỗi ván đấu được ghi đầy đủ danh sách người chơi, từng nước cờ theo `seq`, và kết quả cuối trận.*

2. **Đối soát dữ liệu bền vững trong SQLite (`caro.db`):**
   ```bash
   python3 -c '
   import sqlite3
   conn = sqlite3.connect("caro.db")
   print("=== USERS ===")
   for r in conn.execute("SELECT id, username, points, wins, losses, draws FROM users ORDER BY points DESC"):
       print(r)
   print("=== GAMES ===")
   for r in conn.execute("SELECT id, player_x_id, player_o_id, status, outcome, winner_id FROM games"):
       print(r)
   '
   ```

3. **Kiểm tra Telemetry `[DIAG]` & Số FD mở của Server:**
   Gửi tín hiệu `SIGUSR1` để Server in ngay thông số chẩn đoán (số client, số ván, số FD mở `/proc/self/fd`, RSS KB, độ sâu hàng đợi DB):
   ```bash
   kill -USR1 $(pgrep caro_server)
   ```
   Khi tắt Server bằng `Ctrl+C` (`SIGINT`), Server tự động dọn dẹp kết nối, đóng DB worker và in `[DIAG] event=cleanup_done fds=4` (không rò rỉ file descriptor).
