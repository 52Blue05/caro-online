# Cờ Caro trực tuyến · C/Linux

**Lập trình mạng IT4062 · Nhóm 8**  
Trịnh Ngọc Hoàng Nam (20235793) và Đào Nhật Hưng (20235737)

Hai người chơi trên bàn 15×15. Server quản lý lượt, xác nhận nước đi, chấm điểm và lưu lịch sử vào SQLite. Mục tiêu kiểm thử: 20 client cùng chơi 10 trận.

**Bản chơi bằng chuột:** [Cách demo, nguyên lý đồng hồ và bản đồ module](docs/clock_mouse.md). Mỗi người có **5 phút cho cả ván**. Khi tới lượt ai, chỉ đồng hồ của người đó chạy. Server tự xử thua khi hết giờ.

## Đọc từ đâu?

Để trình bày trong vài phút, mở ba file theo thứ tự sau:

1. [event_loop.c](src/server/event_loop.c) — bắt đầu ở `server_run()`. Một vòng `poll()` biết khi nào có kết nối mới, dữ liệu từ client hoặc kết quả từ SQLite.
2. [match_move.c](src/server/match_move.c) — đọc `game_manager_handle_move()` rồi `move_recorded()`. Giữa hai hàm là khoảng thời gian server chờ ghi nước đi và vẫn có thể phục vụ các trận khác.
3. [game.c](src/server/game.c) — `game_make_move()` đặt quân, `game_check_win()` kiểm tra bốn hướng. Luật cờ không phụ thuộc socket hay SQLite.

[Xem sơ đồ, tra cứu từng module và lần theo cú bấm ô H8](docs/architecture.md) · [Kết quả kiểm thử](docs/verification.md)

## Chạy thử trên Ubuntu hoặc WSL

**Nếu nâng cấp từ bản cũ:** ưu tiên giải nén vào thư mục mới. Nếu chép đè, hãy cập nhật đồng bộ `Makefile`, `include/`, `src/`, `tools/` và `tests/` rồi chạy `make clean` và `make all`. Dùng cả server và client mới để nhận đủ thông tin đồng hồ. Makefile chỉ biên dịch các module được liệt kê. Không cần thêm lại trường `draw_offered_by` hoặc `is_guest`. Khi thêm module mới, bổ sung tên file `.o` vào nhóm tương ứng trong Makefile.

Từ thư mục chứa `Makefile`, cài các gói cần thiết rồi biên dịch:

```bash
sudo apt install build-essential libsqlite3-dev python3
make clean
make all
./bin/caro_client --test
```

`make all` tạo server, client và chạy bốn bộ kiểm tra C. Nếu chỉ cần hai chương trình, dùng `make server client`. Khi biên dịch server, Python chuyển [schema.sql](schema.sql) thành chuỗi C trong `build/`. Chỉnh bảng hoặc chỉ mục ở file SQL gốc rồi chạy lại `make`.

**Terminal 1 — server**

```bash
./bin/caro_server -h 127.0.0.1 -p 8888 -d demo.db --time 15
```

`--time 15` đặt **15 giây cho mỗi người** để demo. Bỏ tham số này để chơi 5 phút/người. Nếu chơi qua LAN, đặt `-h 0.0.0.0` ở server và dùng IP LAN của server ở cả hai client.

**Terminal 2 và 3 — mỗi cửa sổ chạy một client**

```bash
./bin/caro_client --tui -h 127.0.0.1 -p 8888
```

Dùng terminal Linux hoặc Ubuntu trong Windows Terminal (WSL), hỗ trợ UTF-8 và sự kiện chuột SGR. Nên mở từ **80 cột × 24 dòng**; tối thiểu 54 × 23.

1. Ở mỗi cửa sổ, nhập tên khác nhau và mật khẩu, dùng `Tab` để chuyển ô. Bấm **Đăng ký** nếu chưa có tài khoản, rồi **Đăng nhập**.
2. Bên X bấm tên đối thủ. Bên O bấm **Nhận lời**. X đi trước.
3. Bấm ô trống để đặt quân. Thử X bấm **H8**, O bấm **H9** rồi để X hết giờ. Hai bên thấy kết quả tương ứng; bấm **Về sảnh** để chơi tiếp.
4. Có thể bấm **Xin hòa**, **Đầu hàng** hoặc dùng phím mũi tên và `Enter`. Nếu chuột chỉ bôi đen chữ, thả `Shift` và kiểm tra terminal theo [hướng dẫn](docs/clock_mouse.md).

## Chế độ gõ lệnh (tùy chọn)

Trên Linux/WSL, client tự chọn giao diện chuột khi chạy trực tiếp trong terminal hỗ trợ. Muốn chạy kịch bản cũ hoặc tra cứu nhật ký, dùng `./bin/caro_client --cli -h 127.0.0.1 -p 8888`. Khi nhập từ pipe, client tự dùng CLI.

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
| [src/client](src/client/) | Nhận chuột và phím, vẽ bàn cờ và đồng hồ, xử lý thông điệp và chế độ CLI |
| [src/common](src/common/) | Đóng gói, giải mã, tên lệnh và SHA-256 |
| [src/server](src/server/) | Kết nối, phiên, lời mời, ván đấu, đồng hồ và luồng xử lý cơ sở dữ liệu |
| [src/storage](src/storage/) | Kết nối SQLite, tài khoản, nước đi, tính điểm, truy vấn |
| [include](include/) | Kiểu dữ liệu và giao diện C dùng chung |
| [tests](tests/) | Kiểm thử C, client mô phỏng và các kịch bản G1–G5 |
| [docs](docs/) | [Giao thức](docs/protocol.md), [demo](docs/demo_guide.md), [ôn bảo vệ](docs/defense_qa.md), [báo cáo](docs/technical_report.md) |

Các tài liệu [theo tuần](docs/history/) ghi lại cấu trúc ở thời điểm thực hiện. Đường dẫn mã nguồn hiện tại nằm trong [sơ đồ module](docs/architecture.md).
