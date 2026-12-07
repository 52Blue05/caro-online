# BÁO CÁO TIẾN ĐỘ TUẦN 5 — NGHIỆM THU MỐC G5
## DỰ ÁN: CỜ CARO TRỰC TUYẾN BẰNG C/LINUX

- **Thời gian thực hiện**: 14/12/2026 – 20/12/2026 (Nghiệm thu thực tế: 07/12/2026)
- **Thành viên tham gia**:
  - **Trịnh Ngọc Hoàng Nam (MSSV 20235793)** — Phụ trách bổ sung hệ thống chẩn đoán & log có cấu trúc cho server (`T5N1`), kiểm toán & gia cố công bằng/chống quá tải vòng lặp `poll()` (`T5N2`), kiểm chứng bộ nhớ bằng ASan/UBSan/LSan & đường cơ sở FD (`T5N3`), và hoàn thiện bản build phát hành không cảnh báo (`T5N4`).
  - **Đào Nhật Hưng (MSSV 20235737)** — Phụ trách xây dựng bộ kiểm thử tải 20 tài khoản / 10 trận đồng thời (`T5H1`), kiểm thử tranh chấp giao thức & trạng thái dưới tải (`T5H2`), kiểm thử tương tác 2-CLI kết hợp đối soát socket `ss -tan` (`T5H3`), và chạy hồi quy toàn diện Mốc G1–G5 (`T5H4`).
- **Mục tiêu Tuần 5 (Mốc G5)**: Kiểm thử tải 20 người dùng / 10 trận đồng thời, Chẩn đoán vận hành, An toàn bộ nhớ & Nghiệm thu phát hành
  - Bổ sung telemetry có cấu trúc theo thời gian thực (timestamp mili-giây, `client`/`game`/`seq`/`req`, số FD mở `/proc/self/fd`, RSS `/proc/self/statm`, độ sâu hàng đợi DB), tuyệt đối không ghi log mật khẩu/salt/hash.
  - Đảm bảo công bằng dưới tải cao: peer đọc chậm (*slow peer*) hoặc gói tin lỗi không làm nghẽn vòng lặp `poll()` của các trận khác; hàng đợi DB giới hạn trả `ERR 500` an toàn khi quá tải.
  - Kiểm chứng không rò rỉ bộ nhớ / UB / rò rỉ FD bằng `AddressSanitizer + UndefinedBehaviorSanitizer + LeakSanitizer` (`make sanitize`), đồng thời đạt 100% hồi quy G2, G3, G4, G5.

---

## 1. BẢNG TỔNG HỢP TRẠNG THÁI 8 ĐẦU VIỆC (T5N1 – T5H4)

| Mã việc | Thời hạn | Người phụ trách | Tên đầu việc | Trạng thái | Bằng chứng kiểm thử thực tế |
|---|---|---|---|---|---|
| **T5N1** | 14–15/12 | Nam (20235793) | Log có cấu trúc & chẩn đoán vận hành server | **HOÀN THÀNH (100%)** | `include/server.h`, `src/server/server.c`, `src/server/main.c`: `server_log_event()` (timestamp ms, `client`/`game`/`seq`/`req`, không log mật khẩu), `server_count_open_fds()` (`/proc/self/fd`), `server_get_rss_kb()` (`/proc/self/statm` + fallback `getrusage`), `server_log_diagnostics()` theo chu kỳ (`--diag-interval` / `CARO_DIAG_INTERVAL`, mặc định 10s) và `SIGUSR1`. |
| **T5N2** | 16–17/12 | Nam (20235793) | Gia cố công bằng `poll()`, slow-peer & quá tải DB | **HOÀN THÀNH (100%)** | `server_disconnect_client()` an toàn tái nhập (đóng fd & đặt `STATE_DISCONNECTED` trước khi gọi `game_manager_handle_disconnect` và `server_broadcast_online_list`), thay `protocol_unpack_frame` 4KB trên stack mỗi tick bằng `server_client_has_pending_frame()`, dọn dẹp mutex/cond khi `pthread_create` lỗi, `POLLOUT` chỉ bật khi `tx_len > tx_offset`, giới hạn TX/read budget & hàng đợi DB `ERR 500`. |
| **T5N3** | 18/12 | Nam (20235793) | Kiểm chứng bộ nhớ (Sanitizer) & đường cơ sở FD | **HOÀN THÀNH (100%)** | `valgrind` không cài sẵn trên WSL Ubuntu (`which valgrind` trống) nên dùng `make sanitize` (`-fsanitize=address,undefined -fno-omit-frame-pointer -O1 -g`): chạy `make test`, `./bin/caro_client --test` (13/13), `./bin/caro_server --test`, và `bash tests/test_g5.sh --duration 5` (7/7 PASS: 70 trận, 630 nước). **0 ASan errors, 0 UBSan errors, 0 LSan leaks** (`tests/g5_asan.log`); FD trở về baseline (`startup fds=10` → `cleanup_done fds=4`). |
| **T5N4** | 19–20/12 | Nam (20235793) | Đóng gói bản build phát hành (`-Wall -Wextra -std=c11 -pedantic`) | **HOÀN THÀNH (100%)** | `Makefile` (thêm target `sanitize`), `make clean && make all && make test` đạt **0 compiler warnings** trên toàn bộ `caro_server`, `caro_client` và 4 bộ unit test (`test_protocol`, `test_game`, `test_storage` 326/326, `test_auth` 52/52). |
| **T5H1** | 14–15/12 | Hưng (20235737) | Kiểm thử tải 20 tài khoản / 10 trận đồng thời với SQLite | **HOÀN THÀNH (100%)** | `tests/test_g5_suite.py` (`T5H1-01`), `tests/test_g5.sh`: chờ đủ 10 `GAME_START` trước khi đánh, hỗ trợ `--duration <sec>` (mặc định 15s, hỗ trợ `1800s` soak). Kết quả chạy 15s: **22 vòng, 220 trận, 1980 nước cờ, p50=50.88ms, p95=97.56ms, avg=57.24ms, max=186.01ms**, đối soát DB/điểm/log 100%, FD `10->10`. |
| **T5H2** | 16–17/12 | Hưng (20235737) | Kiểm thử tranh chấp giao thức & trạng thái dưới tải | **HOÀN THÀNH (100%)** | `T5H2-01`..`T5H2-05` (**5/5 PASS**): frame lỗi/quá khổ/0-byte/phân mảnh/gộp gói, slow peer (`recv` bị treo), ngắt TCP RST đột ngột, mời trùng/hết hạn, `MOVE` sai lượt/sai `seq`/sai `game_id`/ngoài biên/ô đã đánh — trong khi 4 trận nền đồng thời vẫn hoàn thành bình thường. |
| **T5H3** | 18/12 | Hưng (20235737) | Kiểm thử tương tác 2-CLI & đối soát socket `ss -tan` | **HOÀN THÀNH (100%)** | `T5H3-01` (**PASS**): 2 tiến trình `bin/caro_client` nhận lời mời và nước cờ bất đồng bộ khi đang chờ `stdin` mà không rò rỉ dữ liệu từ trận nền (`bg_gid=194`); `ss -tan` ghi nhận `LISTEN=1, ESTAB=8` lưu tại `tests/g5_ss.log`. |
| **T5H4** | 19–20/12 | Hưng (20235737) | Kiểm thử hồi quy toàn diện G1–G5 & hoàn thiện tài liệu | **HOÀN THÀNH (100%)** | Toàn bộ unit test (`make test`), `./bin/caro_client --test` (13/13), `test_g2.sh` (26/26), `test_g3.sh` (28/28), `test_e2e_g4.sh` (81/81), và `test_g5.sh` (7/7) đều **PASS 100%**. |

---

## 2. ĐIỂM NỔI BẬT KỸ THUẬT TUẦN 5

1. **Telemetry & Chẩn đoán vận hành (`T5N1`)**:
   - Server ghi log `[DIAG]` định kỳ (`--diag-interval` / `CARO_DIAG_INTERVAL`, mặc định 10s), khi khởi động/tắt/`cleanup_done`, và tức thì khi nhận `SIGUSR1`.
   - Trong đợt kiểm thử tải 20 client / 10 trận (`tests/test_g5_server.log`), telemetry ghi nhận: `startup fds=10` → đỉnh tải `clients=20/64 games=10/32 fds=30` → `shutdown fds=10` → `cleanup_done fds=4` (`db_total=2815 db_rej=0 db_drop=0 tx_ovf=0`, `rss_kb=12092`).

2. **Gia cố vòng lặp `poll()` & Chống tái nhập (`T5N2`)**:
   - `server_disconnect_client()` đóng socket và đánh dấu `STATE_DISCONNECTED` trước khi gọi `game_manager_handle_disconnect()` và `server_broadcast_online_list()`, loại bỏ hoàn toàn nguy cơ tràn TX tái nhập khi nhiều client ngắt kết nối đồng thời.
   - Thay thế việc cấp phát buffer 4KB mỗi tick bằng `server_client_has_pending_frame()` để phát hiện slowloris nhẹ hơn trên stack.

3. **Kiểm thử tải & Sanitizer (`T5H1`–`T5H3`, `T5N3`)**:
   - Bộ `tests/test_g5.sh` hỗ trợ `--duration 1800` cho bài kiểm tra ngâm 30 phút (*soak test*) và mặc định `15s` cho kiểm thử tự động nhanh.
   - Lưu ý công cụ: `valgrind` chưa được cài đặt trong môi trường WSL Ubuntu, do đó `T5N3` sử dụng `AddressSanitizer + UndefinedBehaviorSanitizer + LeakSanitizer` (`make sanitize`) trên toàn bộ unit tests, client self-tests và `test_g5.sh --duration 5` (70 trận, 630 nước), xác nhận **0 lỗi bộ nhớ, 0 rò rỉ**.

---

## 3. KẾT QUẢ KIỂM THỬ TOÀN DIỆN (NGHIỆM THU G5)

1. **Biên dịch (`make clean && make all`)**: Thành công với `gcc -Wall -Wextra -std=c11 -pedantic`, **0 compiler warnings**.
2. **C Unit Tests (`make test`)**: Toàn bộ suite PASS (`test_protocol`, `test_game`, `test_storage` 326/326, `test_auth` 52/52).
3. **Client Self-Tests (`./bin/caro_client --test`)**: **13 / 13 passed**.
4. **Sanitizer (`make sanitize` — ASan + UBSan + LSan)**:
   - `make test`, `./bin/caro_client --test` (13/13), `./bin/caro_server --test`, `bash tests/test_g5.sh --duration 5` (7/7, 70 trận, 630 nước): **0 ASan errors, 0 UBSan errors, 0 LSan leaks** (`tests/g5_asan.log`).
5. **Kiểm thử hồi quy E2E Mốc G2 – G4**:
   - `bash tests/test_g2.sh`: **26 / 26 suites PASSED (100.0%)**
   - `bash tests/test_g3.sh --invite-timeout 1.0`: **28 / 28 test cases PASSED (100.0%)**
   - `bash tests/test_e2e_g4.sh --invite-timeout 1.0`: **81 / 81 test cases PASSED (100.0%)**
6. **Kiểm thử Tải, Tranh chấp & CLI Mốc G5 (`bash tests/test_g5.sh`)**:
   - **7 / 7 test cases PASSED (100.0%)** (`tests/g5_results.log`, `tests/g5_ss.log`).
   - **T5H1-01 (15s)**: **22 rounds, 220 matches, 1980 moves**, độ trễ **p50=50.88ms, p95=97.56ms, avg=57.24ms, max=186.01ms**, **FDs=10->10**.
