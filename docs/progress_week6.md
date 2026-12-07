# BÁO CÁO TIẾN ĐỘ TUẦN 6 — NGHIỆM THU MỐC G6 (BẢN CUỐI)
## DỰ ÁN: CỜ CARO TRỰC TUYẾN BẰNG C/LINUX (NHÓM 8)

- **Thời gian thực hiện**: Tuần 6 — Hoàn thiện hồ sơ kỹ thuật, kiểm chứng Valgrind & Clean-Clone, tài liệu demo/bảo vệ và phát hành bản cuối `v1.0-g6` (Nghiệm thu thực tế: 07/12/2026)
- **Thành viên tham gia**:
  - **Trịnh Ngọc Hoàng Nam (MSSV 20235793)** — Phụ trách Báo cáo kỹ thuật tổng kết (`T6N1`), kiểm chứng Clean-Clone & gói phụ thuộc (`T6N2`), kiểm chứng Valgrind 3.26.0 trên toàn bộ unit test + server/client (`T6N2`/`T6N4`), phần câu hỏi bảo vệ kiến trúc server/protocol/DB (`T6N3`), và kiểm toán phát hành G6 (`T6N4`).
  - **Đào Nhật Hưng (MSSV 20235737)** — Phụ trách Hướng dẫn sử dụng & Kịch bản Demo trực tiếp (`T6H1`), Slide thuyết trình 10 trang kèm sơ đồ Mermaid và số liệu thực tế (`T6H2`), phần câu hỏi bảo vệ client/E2E/demo & bài tập live-coding (`T6H3`), và kiểm thử hồi quy toàn diện + gắn tag phát hành (`T6H4`).
- **Mục tiêu Tuần 6 (Mốc G6)**:
  - Hoàn thiện bộ tài liệu kỹ thuật, hướng dẫn demo, slide thuyết trình và tài liệu hỏi đáp bảo vệ bằng tiếng Việt, đối khớp 100% với mã nguồn thực tế.
  - Cài đặt và chạy kiểm chứng `valgrind` 3.26.0 (`--leak-check=full --show-leak-kinds=definite,indirect --errors-for-leak-kinds=definite,indirect`) trên WSL Ubuntu, cùng kiểm chứng build sạch trên bản clone mới (`/tmp/caro_clean_clone`).
  - Chạy lại toàn bộ hồi quy G1–G5 (`make clean && make all && make test`, `caro_client --test`, `test_g2.sh`, `test_g3.sh`, `test_e2e_g4.sh`, `test_g5.sh`), đóng gói commit và gắn annotated tag `v1.0-g6`.

---

## 1. BẢNG TỔNG HỢP TRẠNG THÁI 8 ĐẦU VIỆC (T6N1 – T6H4)

| Mã việc | Người phụ trách | Tên đầu việc | Trạng thái | Bằng chứng kiểm thử & tài liệu thực tế |
|---|---|---|---|---|
| **T6N1** | Nam (20235793) | Báo cáo kỹ thuật tổng kết (`docs/technical_report.md`) | **HOÀN THÀNH (100%)** | `docs/technical_report.md` (196 dòng): trình bày kiến trúc tổng thể (Mermaid), framing 4-byte big-endian + `\t`/`\n` (28 lệnh, 19 mã lỗi), event loop `poll()` đơn luồng + RX/TX buffer + budget + Slowloris, máy trạng thái `client_state_t` & `game_slot_t` (*Commit-Before-Confirm*), schema SQLite + `BEGIN IMMEDIATE` + `generation` + `self-pipe`, và toàn bộ số liệu đo đạc thực tế G1–G6. |
| **T6N2** | Nam (20235793) | Kiểm chứng Clean-Clone & Valgrind 3.26.0 | **HOÀN THÀNH (100%)** | Cài đặt Valgrind 3.26.0 trên WSL Ubuntu; kiểm chứng build sạch trên bản clone mới `/tmp/caro_clean_clone` (`make clean && make all` 0 cảnh báo, `make test` 699/699, `caro_client --test` 13/13); 7/7 phiên Valgrind đạt **0 bytes rò rỉ, 0 lỗi** (`docs/evidence/valgrind_report.txt`). Cập nhật lệnh `apt install` trong `README.md`. |
| **T6N3** | Nam (20235793) | Tài liệu hỏi đáp bảo vệ — phần Server/Protocol/DB (`docs/defense_qa.md`) | **HOÀN THÀNH (100%)** | `docs/defense_qa.md` (163 dòng): giải thích chi tiết partial `recv`/`send`, network byte order, `poll()` + `POLLOUT`, DB worker bất đồng bộ + `self-pipe`, `BEGIN IMMEDIATE` settlement, `expected_seq`, cô lập trận đấu + `generation`, cùng bảng phân công câu hỏi theo vai trò. |
| **T6N4** | Nam (20235793) | Kiểm toán deliverables G6 & báo cáo nghiệm thu (`docs/progress_week6.md`) | **HOÀN THÀNH (100%)** | Đối soát toàn bộ deliverables (`technical_report.md`, `demo_guide.md`, `presentation_slides.md`, `defense_qa.md`, `docs/evidence/*`, `README.md`, `Makefile`) khớp 100% với mã nguồn; tổng hợp Checklist nghiệm thu bản cuối (10/10 hạng mục). |
| **T6H1** | Hưng (20235737) | Hướng dẫn sử dụng & Kịch bản Demo (`docs/demo_guide.md`) | **HOÀN THÀNH (100%)** | `docs/demo_guide.md` (249 dòng): hướng dẫn cài đặt phụ thuộc & biên dịch, bảng 13 lệnh CLI, kịch bản demo trực tiếp từng bước (đăng ký/đăng nhập, thách đấu, thắng 5 quân, lỗi `ERR 401`/`402`/`403`, ngắt kết nối forfeit, `rank`, `log <id>`), hướng dẫn demo 2 laptop qua LAN và kiểm chứng DB/`logs/game_<id>.log`/`[DIAG]`. |
| **T6H2** | Hưng (20235737) | Slide thuyết trình tổng kết (`docs/presentation_slides.md`) | **HOÀN THÀNH (100%)** | `docs/presentation_slides.md` (195 dòng): 10 slide trình bày kèm sơ đồ Mermaid (`flowchart LR` kiến trúc & `sequenceDiagram` *Commit-Before-Confirm*), số liệu đo đạc thực tế G1–G5 + tải 20 client (`220 matches, 1980 moves, p50=50.88ms, p95=97.56ms`), ASan/Valgrind (`7/7 runs, 0 leaks, 0 errors`), đóng góp 2 thành viên và giới hạn hệ thống. |
| **T6H3** | Hưng (20235737) | Tài liệu hỏi đáp bảo vệ — phần Client/E2E & Live-coding (`docs/defense_qa.md`) | **HOÀN THÀNH (100%)** | Bổ sung 2 bài tập thực hành sửa code trực tiếp (*live-coding drills*) kèm các bước kiểm chứng bằng `make test`, `./bin/caro_client --test` và E2E script trong `docs/defense_qa.md`. |
| **T6H4** | Hưng (20235737) | Hồi quy toàn diện cuối cùng, cập nhật `README.md`, Commit & Tag `v1.0-g6` | **HOÀN THÀNH (100%)** | Cập nhật Section 3 & Section 12 của `README.md`; chạy hồi quy G1–G5 đạt **100% PASS** (0 warnings); tạo commit `docs(g6): ...` và annotated tag `v1.0-g6`. |

---

## 2. BẰNG CHỨNG KIỂM CHỨNG VALGRIND & BỘ NHỚ (`docs/evidence/`)

1. **Valgrind 3.26.0 (`docs/evidence/valgrind_report.txt`)** — Chạy với cờ `--leak-check=full --show-leak-kinds=definite,indirect --errors-for-leak-kinds=definite,indirect --error-exitcode=1` (tất cả 7/7 phiên đều thoát mã `0`, `0 bytes in 0 blocks in use at exit`, `ERROR SUMMARY: 0 errors from 0 contexts`):
   - `./bin/test_protocol`: 1 alloc / 1 free (512 B) — **0 leaks, 0 errors**
   - `./bin/test_game`: 5 allocs / 5 frees (2,480 B) — **0 leaks, 0 errors**
   - `./bin/test_storage`: 25,687 allocs / 25,687 frees (23,032,849 B) — **0 leaks, 0 errors**
   - `./bin/test_auth`: 1,110 allocs / 1,110 frees (443,744 B) — **0 leaks, 0 errors**
   - `./bin/caro_client --test`: 1 alloc / 1 free (512 B) — **0 leaks, 0 errors**
   - `./bin/caro_server --test`: 546 allocs / 546 frees (467,004 B) — **0 leaks, 0 errors**
   - Phiên live `./bin/caro_server -p 9510 -d /tmp/vg_caro.db` + kịch bản 2-CLI `T5H3-01` (PASSED) + `SIGTERM`: 1,226 allocs / 1,226 frees (1,419,772 B) — **0 leaks, 0 errors**, `fds` từ `11` về `5` (`cleanup_done`).
2. **ASan + UBSan + LSan (`docs/evidence/asan_summary.txt`)**:
   - Biên dịch với `-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer`: **0 ASan/LSan/UBSan errors**, `7/7 G5 PASSED`.
3. **Kiểm chứng tải & mạng (`docs/evidence/g5_load_summary.txt`, `docs/evidence/ss_network.txt`)**:
   - Đợt đo chuẩn G5 (15s): `22 rounds, 220 matches, 1980 moves, p50=50.88ms, p95=97.56ms, max=186.01ms, FDs=10->10`.
   - Đợt đo hồi quy cuối cùng G6 (15s): `16 rounds, 160 matches, 1440 moves, p50=79.98ms, p95=97.53ms, avg=78.56ms, max=123.71ms, FDs=9->9`.
   - `ss -tan` xác nhận `LISTEN=1, ESTAB=8` trên cổng `9510`.

---

## 3. CHECKLIST NGHIỆM THU BẢN CUỐI (MỐC G6 — 10/10 ĐẠT)

| STT | Hạng mục nghiệm thu bản cuối | Kết quả | Bằng chứng kiểm chứng |
|---|---|---|---|
| **1** | Biên dịch sạch từ đầu (`make clean && make all`) với `-Wall -Wextra -std=c11 -pedantic` đạt **0 compiler warnings** | **ĐẠT** | Chạy trực tiếp trên WSL Ubuntu (GCC C11): `caro_server`, `caro_client`, `test_protocol`, `test_game`, `test_storage`, `test_auth` biên dịch **0 warnings**. |
| **2** | Kiểm chứng Clean-Clone trên thư mục mới độc lập | **ĐẠT** | Đã kiểm chứng trên `/tmp/caro_clean_clone`: `make clean && make all` (0 warnings), `make test` (699/699), `./bin/caro_client --test` (13/13); hướng dẫn `apt install` cập nhật tại `README.md` Section 3. |
| **3** | Toàn bộ C Unit Tests (`make test`) & Client Self-Tests (`./bin/caro_client --test`) đạt 100% | **ĐẠT** | `test_protocol` **187/187**, `test_game` **134/134**, `test_storage` **326/326**, `test_auth` **52/52** (tổng **699/699**), `caro_client --test` **13/13**. |
| **4** | Toàn bộ kiểm thử tích hợp & E2E Mốc G2 – G5 đạt 100% trong lần chạy hồi quy cuối | **ĐẠT** | `test_g2.sh`: **26/26**; `test_g3.sh --invite-timeout 1.0`: **28/28**; `test_e2e_g4.sh --invite-timeout 1.0`: **81/81**; `test_g5.sh`: **7/7** (tổng **142/142** E2E suites/cases). |
| **5** | Kiểm chứng bộ nhớ Valgrind 3.26.0 (0 leak, 0 error) | **ĐẠT** | 7/7 phiên Valgrind (`test_protocol`, `test_game`, `test_storage`, `test_auth`, `caro_client --test`, `caro_server --test`, live `caro_server` + `T5H3-01`) đều thoát `0`, `0 bytes` rò rỉ (`docs/evidence/valgrind_report.txt`). |
| **6** | Kiểm chứng bộ nhớ Sanitizer (ASan + UBSan + LSan) & FD baseline | **ĐẠT** | `make sanitize` đạt **0 ASan/UBSan/LSan errors** (`docs/evidence/asan_summary.txt`); FD trở về baseline sau shutdown (`cleanup_done fds=4..5`) và giữa các vòng tải (`FDs=9->9` / `10->10`). |
| **7** | Tài liệu kỹ thuật tổng kết khớp mã nguồn | **ĐẠT** | `docs/technical_report.md` đối khớp 100% với `include/protocol.h`, `src/common/protocol.c`, `src/server/server.c`, `src/server/storage.c` (28 lệnh, 19 mã lỗi, framing 4B, `poll()`, `BEGIN IMMEDIATE`, `generation`). |
| **8** | Tài liệu hướng dẫn sử dụng & kịch bản demo trực tiếp hoàn chỉnh | **ĐẠT** | `docs/demo_guide.md` đầy đủ quy trình 1 máy & 2 laptop LAN, kịch bản demo lỗi/forfeit/rank/log và đối soát SQLite/`logs/game_<id>.log`. |
| **9** | Slide thuyết trình & tài liệu hỏi đáp bảo vệ cho cả 2 thành viên | **ĐẠT** | `docs/presentation_slides.md` (10 slide + Mermaid + số liệu thực tế) và `docs/defense_qa.md` (kiến thức cốt lõi + 2 bài tập live-coding cho Nam 20235793 & Hưng 20235737). |
| **10** | Đóng gói Git sạch sẽ, cập nhật `README.md` và gắn tag phát hành `v1.0-g6` | **ĐẠT** | `README.md` Section 3 & 12 đã cập nhật; commit phát hành và annotated tag `v1.0-g6` hoàn tất. |
