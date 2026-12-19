# Cờ Caro trực tuyến · C/Linux

**Lập trình mạng IT4062 · Nhóm 8**  
Trịnh Ngọc Hoàng Nam (20235793) và Đào Nhật Hưng (20235737)

Hai người chơi trên bàn 15×15. Server quản lý lượt, xác nhận nước đi, chấm điểm và lưu lịch sử vào SQLite. Mục tiêu kiểm thử: 20 client cùng chơi 10 trận.

## Đọc từ đâu?

Để trình bày trong vài phút, mở ba file theo thứ tự sau:

1. [event_loop.c](src/server/event_loop.c) — bắt đầu ở `server_run()`. Một vòng `poll()` biết khi nào có kết nối mới, dữ liệu từ client hoặc kết quả từ SQLite.
2. [match_move.c](src/server/match_move.c) — đọc `game_manager_handle_move()` rồi `move_recorded()`. Giữa hai hàm là khoảng thời gian server chờ ghi nước đi và vẫn có thể phục vụ các trận khác.
3. [game.c](src/server/game.c) — `game_make_move()` đặt quân, `game_check_win()` kiểm tra bốn hướng. Luật cờ không phụ thuộc socket hay SQLite.

[Xem sơ đồ, tra cứu từng module và lần theo lệnh `move H8`](docs/architecture.md) · [Kết quả kiểm thử](docs/verification.md)

## Chạy thử trên Ubuntu hoặc WSL

**Nếu nâng cấp từ bản cũ:** ưu tiên giải nén vào thư mục mới. Nếu đã chép đè đầy đủ bản tách module, hãy thay `Makefile` ở thư mục gốc rồi chạy `make clean` và `make all`. Makefile chỉ biên dịch các module được liệt kê. Không cần thêm lại trường `draw_offered_by` hoặc `is_guest`. Khi thêm module mới, bổ sung tên file `.o` vào nhóm tương ứng trong Makefile.

Từ thư mục chứa `Makefile`, cài các gói cần thiết rồi biên dịch:

```bash
sudo apt install build-essential libsqlite3-dev python3
make all
./bin/caro_client --test
```

`make all` tạo server, client và chạy bốn bộ kiểm tra C. Nếu chỉ cần hai chương trình, dùng `make server client`. Khi biên dịch server, Python chuyển [schema.sql](schema.sql) thành chuỗi C trong `build/`. Chỉnh bảng hoặc chỉ mục ở file SQL gốc rồi chạy lại `make`.

**Terminal 1 — server**

```bash
./bin/caro_server -h 127.0.0.1 -p 8888 -d demo.db
```

**Terminal 2 và 3 — mỗi cửa sổ chạy một client**

```bash
./bin/caro_client -h 127.0.0.1 -p 8888
```

Nhập từng lệnh sau khi nhận phản hồi của lệnh trước. Dòng `caro (guest)>` cho biết chưa đăng nhập. Cần đăng nhập để thách đấu.

| Bước | Client 1 | Client 2 |
|---|---|---|
| Đăng ký một lần | `register nam Pass123!` | `register hung Pass123!` |
| Đăng nhập | `login nam Pass123!` | `login hung Pass123!` |
| Mời rồi chờ đối phương đồng ý | `challenge hung` | `accept` |
| Khi đã thấy bàn cờ, X đi trước | `move H8` | `move H9` |
| Đề nghị hòa rồi chấp nhận | `draw` | `accept_draw` |
| Tra cứu sau trận | `rank 10` | `log 1` nếu mã ván là 1 |

Gõ `help` để xem lệnh theo trạng thái hoặc `quit` để thoát. Khi dùng lại `demo.db`, bỏ bước đăng ký. Để mở dữ liệu cũ, truyền đường dẫn tệp SQLite cũ cho `-d`. Mặc định là `caro.db` nếu không đặt `CARO_DB_PATH`.

## Bản đồ thư mục

| Thư mục | Nội dung |
|---|---|
| [src/client](src/client/) | Nhập lệnh, nhận thông điệp, hiển thị bàn cờ và kết quả truy vấn |
| [src/common](src/common/) | Đóng gói, giải mã, tên lệnh và SHA-256 |
| [src/server](src/server/) | Kết nối, phiên, lời mời, ván đấu và luồng xử lý cơ sở dữ liệu |
| [src/storage](src/storage/) | Kết nối SQLite, tài khoản, nước đi, tính điểm, truy vấn |
| [include](include/) | Kiểu dữ liệu và giao diện C dùng chung |
| [tests](tests/) | Kiểm thử C, client mô phỏng và các kịch bản G1–G5 |
| [docs](docs/) | [Giao thức](docs/protocol.md), [demo](docs/demo_guide.md), [ôn bảo vệ](docs/defense_qa.md), [báo cáo](docs/technical_report.md) |

Các tài liệu [theo tuần](docs/history/) ghi lại cấu trúc ở thời điểm thực hiện. Đường dẫn mã nguồn hiện tại nằm trong [sơ đồ module](docs/architecture.md).
