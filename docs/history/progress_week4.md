# BÁO CÁO TIẾN ĐỘ TUẦN 4 — NGHIỆM THU MỐC G4
## DỰ ÁN: CỜ CARO TRỰC TUYẾN BẰNG C/LINUX

- **Thời gian thực hiện**: 07/12/2026 – 13/12/2026 (Nghiệm thu thực tế: 01/12/2026)
- **Thành viên tham gia**:
  - **Trịnh Ngọc Hoàng Nam (MSSV 20235793)** — Phụ trách mở rộng luồng ngầm SQLite Worker (`DB_REQ_CREATE_GAME`, `DB_REQ_RECORD_MOVE`, `DB_REQ_SETTLE_GAME`, `DB_REQ_ABORT_GAME`, `DB_REQ_GET_LEADERBOARD`, `DB_REQ_GET_GAME_LOG`), cơ chế tính điểm giao dịch (`BEGIN IMMEDIATE`: WIN +3, DRAW +1, LOSS +0), tính bất biến chống cộng đúp (*idempotency*), xử lý lỗi `SQLITE_BUSY` / `SQLITE_READONLY`, khôi phục ván `ONGOING` → `INTERRUPTED` khi server khởi động lại, và kiểm chứng dữ liệu DB trước/sau restart.
  - **Đào Nhật Hưng (MSSV 20235737)** — Phụ trách hoàn thiện luồng menu Client CLI (`rank`, `log <game_id>`, tự động theo dõi `seq`, tọa độ số & Gomoku `H8`, hiển thị `LEADERBOARD_*`/`GAME_LOG_*`/`STATS_UPDATE`), tích hợp trạng thái chờ ghi DB (`pending_create`, `pending_move`, `pending_settle`, `pending_disconnect_idx`, `pending_resign_idx`), phát bảng xếp hạng & lịch sử ván đấu cho cả 2 người chơi sau khi `COMMIT`, và kiểm thử tích hợp 10 client / 5 trận đồng thời.
- **Mục tiêu Tuần 4 (Mốc G4)**: Lưu trữ bền vững toàn phần, Bảng xếp hạng, Nhật ký ván đấu & Tích hợp hoàn chỉnh
  - Mọi thao tác ghi SQLite (tạo ván, lưu nước cờ, chốt kết quả, hủy ván) và truy vấn nặng đều chạy trên SQLite Worker Thread thông qua hàng đợi giới hạn (`DB_QUEUE_CAPACITY = 64`) và `self-pipe`, không chặn vòng lặp `poll()`.
  - Cơ chế *Commit-Before-Confirm*: chỉ phát `GAME_START`, `MOVE_ACK`/`MOVE_BROADCAST`, `GAME_OVER`, `STATS_UPDATE` và mở khóa về sảnh `LOBBY` sau khi SQLite `COMMIT` thành công; lỗi DB (`ERR 501`) không làm hỏng bàn cờ hay lượt đi.
  - Bảng xếp hạng (`GET_LEADERBOARD`) phân trang chuẩn (`points DESC, wins DESC, username ASC`) và lịch sử ván đấu (`GET_GAME_LOG` + push tự động cuối trận `req_id=0`).
  - Dữ liệu điểm số và nước đi tồn tại bền vững qua tắt/crash (`SIGKILL`) và khởi động lại server; ván đang dở (`ONGOING`) chuyển sang `INTERRUPTED` (`SERVER_CRASH`, 0 điểm).

---

## 1. BẢNG TỔNG HỢP TRẠNG THÁI 8 ĐẦU VIỆC (T4N1 – T4H4)

| Mã việc | Thời hạn | Người phụ trách | Tên đầu việc | Trạng thái | Bằng chứng kiểm thử thực tế |
|---|---|---|---|---|---|
| **T4N1** | 07–08/12 | Nam (20235793) | SQLite Worker với hàng đợi giới hạn; lưu tạo ván & nước đi | **HOÀN THÀNH (100%)** | `include/server.h`, `src/server/server.c`: `DB_REQ_CREATE_GAME`, `DB_REQ_RECORD_MOVE` chạy qua `db_worker_thread_func`, báo về `poll()` qua `db_pipe`; worker không chạm trực tiếp `Client`/`Game` RAM. |
| **T4N2** | 09–10/12 | Nam (20235793) | Chốt ván đấu & tính điểm trong transaction; chống cộng đúp | **HOÀN THÀNH (100%)** | `storage_settle_game()` dùng `BEGIN IMMEDIATE`: WIN +3, DRAW +1, LOSS +0, `ABORTED`/`INTERRUPTED` 0 điểm; kiểm tra `status == 'ONGOING'` + `slot->settled`/`pending_settle` chống cộng đúp (`T2-F2-02`, `test_storage` 326/326 PASS). |
| **T4N3** | 11/12 | Nam (20235793) | Xử lý lỗi DB (`BUSY`/`READONLY`) & khôi phục sau restart | **HOÀN THÀNH (100%)** | `T2-F2-07` (`chmod 0444`), `T3-03`–`T3-05`, `T4-04` (`SQLITE_BUSY` contention): trả `ERR 501` không báo thành công giả; `storage_recover_crashed_games()` chuyển `ONGOING` → `INTERRUPTED`; dữ liệu `FINISHED` sống sót qua `SIGKILL` (`T4-02`). |
| **T4N4** | 12–13/12 | Nam (20235793) | Kiểm chứng đối chiếu DB – log trước/sau restart & test lỗi | **HOÀN THÀNH (100%)** | Đối chiếu 3 chiều: wire `GAME_LOG_*` == bảng SQLite `moves`/`games`/`users` == file `logs/game_<id>.log` trước và sau restart (`T4-02`, `T4-07`, log kết quả tại `tests/test_e2e_g4_results.log`). |
| **T4H1** | 07–08/12 | Hưng (20235737) | Hoàn thiện menu & luồng Client CLI không cần nhập `seq` | **HOÀN THÀNH (100%)** | `src/client/main.c`: Đầy đủ luồng `register`/`login`, `online`, `challenge`/`accept`/`decline`, `move <r> <c>` (hoặc `H8`, tự tăng `expected_seq`), `resign`, `draw`, `rank`, `log <id>`, `help`; 13/13 client self-tests PASS. |
| **T4H2** | 09–10/12 | Hưng (20235737) | Tích hợp trạng thái chờ ghi DB (`pending_create`, `pending_move`, `pending_settle`) | **HOÀN THÀNH (100%)** | Chỉ `COMMIT` xong mới cập nhật bàn cờ/lượt đi và phát thông báo; xử lý an toàn ngắt kết nối khi đang `pending_create` hoặc `pending_move` (`T2-F2-05`, `T3-07`, `T3-08`, `T3-14`). |
| **T4H3** | 11/12 | Hưng (20235737) | Hoàn thiện Bảng xếp hạng & Nhật ký ván đấu cho cả 2 người chơi | **HOÀN THÀNH (100%)** | `GET_LEADERBOARD` (`LEADERBOARD_HDR`/`ROW`/`END`), `GET_GAME_LOG` & push cuối trận (`req_id=0`), `STATS_UPDATE` sau `COMMIT`, hỗ trợ log >4096B nhiều frame (`T1-F3-*`, `T4-03`, `T4-07`). |
| **T4H4** | 12–13/12 | Hưng (20235737) | Kiểm thử tích hợp 10 client / 5 trận (và 20 client / 10 trận); ghi nhận & sửa lỗi | **HOÀN THÀNH (100%)** | `T4-01` (10 clients / 5 trận), `T4-06` (20 clients / 10 trận) PASS 100%, 0 cross-leak, 0 FD leak; toàn bộ **81/81 E2E tests** PASS. |

---

## 2. KIẾN TRÚC & ĐIỂM NỔI BẬT KỸ THUẬT TUẦN 4

1. **Commit-Before-Confirm State Machine (`server.h`, `server.c`)**:
   - **Tạo ván (`pending_create`)**: Khi người nhận bấm chấp nhận thách đấu, server cấp phát slot ở trạng thái chờ (`pending_create = true`) và gửi `DB_REQ_CREATE_GAME` cho worker. Nếu DB lỗi (`ERR 501`), slot được thu hồi và hai người chơi trở về `LOBBY` mà không phát `GAME_START` giả. Nếu một bên rớt mạng trong lúc chờ tạo ván, server gửi `DB_REQ_ABORT_GAME` (`DISCONNECT_PENDING`) và giải phóng người còn lại.
   - **Đánh cờ (`pending_move`)**: Sau khi qua 6 bước kiểm duyệt, server giữ nguyên bàn cờ/lượt/seq trong RAM và gửi `DB_REQ_RECORD_MOVE`. Chỉ khi nhận được `STORAGE_OK` từ `db_pipe`, vòng lặp chính mới gọi `game_make_move()`, gửi `MOVE_ACK` + `MOVE_BROADCAST` và ghi `logs/game_<id>.log`. Nếu `SQLITE_BUSY` hoặc lỗi ghi, server trả `ERR 501` và giữ nguyên trạng thái bàn cờ để người chơi thử lại an toàn.
   - **Chốt ván (`pending_settle`)**: Gửi `DB_REQ_SETTLE_GAME` và chỉ gửi `GAME_OVER`, `STATS_UPDATE`, luồng `GAME_LOG_*` (`req_id=0`) và đưa hai người chơi về `LOBBY` sau khi transaction hoàn tất.

2. **Xử lý gói tin gộp & ngắt kết nối khi đang chờ DB**:
   - Hỗ trợ nhận `MOVE` + `RESIGN` gộp trong cùng một TCP packet (`pending_resign_idx`): `RESIGN` được ghi nhận và thực thi ngay sau khi `DB_REQ_RECORD_MOVE` commit xong.
   - Hỗ trợ ngắt kết nối giữa chừng khi `pending_move` đang chạy (`pending_disconnect_idx`): hoãn xử lý forfeit cho đến khi nước cờ đang ghi hoàn tất.

---

## 3. DANH SÁCH LỖI PHÁT HIỆN & ĐÃ KHẮC PHỤC TRONG KIỂM THỬ TÍCH HỢP (T4H4)

| STT | Vấn đề phát hiện | Nguyên nhân gốc rễ | Cách khắc phục | Kiểm chứng lại |
|---|---|---|---|---|
| 1 | `GET_LEADERBOARD` với số lượng user lớn (>64) bị cắt còn 64 dòng (`T2-F3-03`, `T2-F3-06`, `T4-03`, `T4-06`) | Worker giới hạn cứng `cap = 64` trong `DB_REQ_GET_LEADERBOARD` | Nâng giới hạn cấp phát lên `512` entries trong `db_worker_thread_func` (vẫn nằm gọn trong buffer TX 64KB) | PASS (`118/118`, `154/154`, 20-client/10-match) |
| 2 | Gửi 2 gói `DRAW_RESP` gộp liên tiếp không trả lỗi cho gói thứ 2 (`T2-F2-02`) | `CMD_DRAW_RESP` chưa kiểm tra cờ `slot->pending_settle` khi trận đang chờ commit | Bổ sung kiểm tra `slot->pending_create \|\| slot->settled \|\| slot->pending_settle` trả `ERR 404` | PASS (`T2-F2-02`) |
| 3 | Gói gộp `MOVE` + `RESIGN` trong cùng packet khiến `RESIGN` bị từ chối khi `MOVE` đang chờ DB (`T3-14`) | `CMD_RESIGN` trả `ERR 501` khi `slot->pending_move == true` | Thêm `pending_resign_idx` vào `game_slot_t`, hoãn `RESIGN` đến ngay sau khi `DB_REQ_RECORD_MOVE` commit | PASS (`T3-14`) |
| 4 | Một số kịch bản trong `tests/test_e2e_g4_suite.py` có giả định chưa khớp (`T2-F2-04` O thắng ở hàng 0 trước nước overline của X; `T2-F3-04` gửi `GET_LEADERBOARD\t9103` hợp lệ; `T1-F5-05` dùng `rank` top 10 trên DB đã có >40 user; `T4-01` đo FD quá sát khi socket warm vừa đóng) | Sai sót tọa độ/tham số test script và độ trễ đóng FD trên `poll()` | Cập nhật nước thứ 10 của O trong `overline_6` sang `(1,4)`, sửa test param invalid thành `GET_LEADERBOARD\t9103\tabc`, dùng `rank 100` trong `T1-F5-05`, tăng sleep warm-up lên `0.5s` | PASS (`81/81`) |

---

## 4. KẾT QUẢ KIỂM THỬ TOÀN DIỆN (SAU LẦN SỬA CUỐI)

1. **Biên dịch (`make clean && make all`)**: Thành công với `gcc -Wall -Wextra -std=c11 -pedantic`, **0 compiler warnings**.
2. **C Unit Tests (`make test`) — Tổng 699 / 699 PASS**:
   - `bin/test_protocol`: **187 / 187 passed**
   - `bin/test_game`: **134 / 134 passed**
   - `bin/test_storage`: **326 / 326 passed**
   - `bin/test_auth`: **52 / 52 passed**
3. **Client Self-Tests (`./bin/caro_client --test`)**: **13 / 13 passed** (bao gồm `rank`, `log`, `LEADERBOARD_*`, `GAME_LOG_*`, `STATS_UPDATE`).
4. **Kiểm thử hồi quy E2E Tuần 2 & Tuần 3**:
   - `bash tests/test_g2.sh`: **26 / 26 suites PASSED (100.0%)**
   - `bash tests/test_g3.sh --invite-timeout 1.0`: **28 / 28 test cases PASSED (100.0%)**
5. **Kiểm thử E2E Tuần 4 (`bash tests/test_e2e_g4.sh --invite-timeout 1.0`)**:
   - **81 / 81 test cases PASSED (100.0%)** (Tier 1: 27, Tier 2: 31, Tier 3: 16, Tier 4: 7 — bao gồm 10 clients / 5 trận, 20 clients / 10 trận, `SIGKILL` crash & restart recovery, `SQLITE_BUSY` & `SQLITE_READONLY`, log >4096B, 0 FD leak).
