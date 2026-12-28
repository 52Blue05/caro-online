# Cờ Caro trực tuyến · C/Linux

**Lập trình mạng IT4062 · Nhóm 8**  
Trịnh Ngọc Hoàng Nam (20235793) và Đào Nhật Hưng (20235737)

Hai người chơi trên bàn 15×15. Server quản lý lượt, tính giờ riêng cho X và O, xác nhận nước đi, chấm điểm và lưu lịch sử vào SQLite. Mục tiêu kiểm thử: 20 client cùng chơi 10 trận.

[Chơi trong VS Code](#chơi-bằng-chuột-trong-terminal-vs-code) · [Theo dõi nước H8](docs/architecture.md) · [Đồng hồ thi đấu](docs/clock_mouse.md) · [Chạy test](tests/README.md) · [Tài liệu và ôn bảo vệ](docs/README.md)

## Chạy nhanh bản đã kiểm thử ngày 26/12/2026

Đây là mã nguồn sạch, không kèm tài khoản, cơ sở dữ liệu hoặc thư mục build cũ. Trong Ubuntu/WSL, mở thư mục có Makefile và chạy:

```bash
sudo apt update
sudo apt install -y build-essential libsqlite3-dev libncurses-dev ncurses-base python3
make clean
make all
./bin/caro_server -h 127.0.0.1 -p 8888 -d demo.db --time 15
```

Giữ server đang chạy, mở hai terminal khác tại cùng thư mục. Trong **mỗi** cửa sổ:

```bash
TERM=xterm-256color ./bin/caro_client --tui -h 127.0.0.1 -p 8888
```

Đăng ký rồi đăng nhập bằng hai tên khác nhau. Bên mời đi X. Chơi thử: X lần lượt bấm H8, I8, J8, K8, L8; O xen kẽ H9, I9, J9, K9. Nếu muốn chơi lâu, bỏ `--time 15` lúc khởi động server để có 5 phút mỗi người. Dùng Docker Desktop theo mục **Chơi bằng chuột trong terminal VS Code** bên dưới nếu không dùng Ubuntu/WSL.

**Thay đổi so với tệp gốc:** Server kiểm tra người có quyền trả lời đề nghị hòa. Chạy `python3 tests/test_draw.py` sau khi build. [Kết quả kiểm thử và phạm vi bản sửa](docs/kiem_thu_26122026.md).

## Học từ đâu?

Mở [tài liệu ôn bảo vệ lập trình mạng](docs/HOC_VA_BAO_VE_LAP_TRINH_MANG.md) để tra từng hàm, khung TCP và câu hỏi vấn đáp. Xem [kết quả kiểm thử](docs/verification.md) để biết phạm vi các phép đo.


1. **Luật cờ.** Đọc `game_check_win()` trong [game.c](src/server/game/game.c) và so với các thế cờ trong [game_wins.c](tests/unit/game/game_wins.c).
2. **Một cú bấm.** Mở [tui.c](src/client/tui/tui.c), tìm `click()` rồi `place()`. Theo [sơ đồ nước H8](docs/architecture.md) để xem khi nào cả hai máy được vẽ quân X.
3. **Nhiều người chơi.** Tìm `server_run()` trong [event_loop.c](src/server/network/event_loop.c). Xem cách `poll()` xử lý nhiều kết nối trong lúc [luồng SQLite](src/server/db/db_queue.c) ghi nước đi.

Trong VS Code, nhấn **Ctrl+P** và gõ tên tệp, chẳng hạn `match_move.c`. Khi đã mở tệp, nhấn **Ctrl+F** và tìm `move_recorded` để đến đoạn xác nhận nước đi.

## Tìm theo chức năng

| Bạn muốn xem | Nơi mở |
|---|---|
| Client | [Khởi động](src/client/main.c) · [Chuột và giao diện](src/client/tui/) · [Gửi lệnh](src/client/commands/) · [Nhận phản hồi](src/client/events/) |
| Giao thức TCP | [Đặc tả](docs/protocol.md) · [Đóng khung, mã hóa và giải mã](src/common/) |
| Server | [Khởi động](src/server/main.c) · [Kết nối](src/server/network/) · [Tài khoản và sảnh](src/server/lobby/) · [Ván đấu](src/server/game/) |
| SQLite | [Hàng đợi của server](src/server/db/) · [Câu lệnh SQL](src/storage/) · [Cấu trúc bảng](schema.sql) |
| Kiểu dữ liệu và khai báo hàm | [include/](include/) · [Trạng thái client](src/client/client_internal.h) · [Trạng thái phiên](include/session.h) |
| Biên dịch và kiểm thử | [Makefile](Makefile) · [Dockerfile](Dockerfile) · [Công cụ tạo header SQL](tools/embed_schema.py) · [Các bộ test](tests/README.md) |
| Môn học | [Yêu cầu ban đầu](docs/planning/README.md) · [Demo](docs/course/demo_guide.md) · [Báo cáo](docs/course/technical_report.md) · [Ôn bảo vệ](docs/course/defense_qa.md) |

## Chơi bằng chuột trong terminal VS Code

Mở **ba terminal PowerShell** với Docker Desktop đang chạy. Khi cài lần đầu hoặc vừa sửa code, chạy `docker build -t caro-it4062:tui .` trong thư mục chứa Dockerfile. Nếu đã có image mới nhất thì bỏ qua bước build.

Nếu Docker báo `invalid file request` trong thư mục OneDrive, chạy lệnh sau trong PowerShell để chuyển trực tiếp mã nguồn cho Docker.

```powershell
cmd.exe /d /c "tar.exe -cf - Dockerfile .dockerignore Makefile schema.sql include src tests tools | docker build -t caro-it4062:tui -"
```

**Terminal 1** chạy server tạm trên máy này. Đợi dòng `Server event loop started`.

```powershell
docker run --rm -it --network none --name caro-demo caro-it4062:tui
```

**Terminal 2 và 3** chạy cùng lệnh sau, mỗi terminal một client.

```powershell
docker exec -it -e TERM=xterm-256color caro-demo ./bin/caro_client --tui
```

Hai client và server dùng TCP nội bộ trong cùng container. Chọn từng tab terminal hoặc chia đôi nếu mỗi bên còn ít nhất **52 cột × 23 dòng**. Kéo cạnh trên của panel lên nếu thấy thông báo yêu cầu tăng kích thước.

1. Nhập hai tài khoản khác nhau. Dùng ký tự ASCII không chứa khoảng trắng. Click **Đăng ký** rồi **Đăng nhập** trên mỗi client.
2. Click dòng tên người đang rảnh. Bên kia bấm **Chấp nhận** trong 30 giây.
3. X đi trước. Click vào ô trống, hoặc dùng phím mũi tên và Enter. Ô **H8** là tâm bàn. Dấu ngoặc vuông đánh dấu nước mới nhất. Dùng Tab và Enter để chọn các nút.
4. Thử **Xin hòa**, **Đầu hàng** hoặc chơi đến khi có 5 quân liên tiếp. Về sảnh để xem điểm, **Xếp hạng** và **Lịch sử**. Mã ván nằm ở đầu bàn cờ.
5. Thoát hai client từ sảnh rồi nhấn Ctrl+C ở server. **Lệnh có `--rm` xóa dữ liệu demo khi server dừng.** Để giữ SQLite qua các lần chạy, bỏ `--rm` khi tạo container và mở lại bằng `docker start -ai caro-demo`.

Mặc định mỗi bên có **300 giây cho cả ván**. Để thử hết giờ trong 15 giây, thay lệnh ở Terminal 1 bằng lệnh dưới. Server dừng cả hai đồng hồ khi ghi nước hợp lệ hoặc chờ xử lý ngắt kết nối.

~~~powershell
docker run --rm -it --network none --name caro-demo caro-it4062:tui ./bin/caro_server -h 127.0.0.1 --time 15 -d demo.db
~~~

Hai client phải dùng bản server mới để tự trở về sảnh khi người mời rời mạng hoặc hết hạn. Nếu một bên ngắt kết nối trong ván, server khóa bàn trong 3 giây. Nếu cả hai rời trong khoảng này, ván bị hủy và không cộng điểm. Nếu một người còn lại, người đó nhận 3 điểm.

## Chạy thử trên Ubuntu hoặc WSL

Sau khi đổi cấu trúc thư mục, chạy `make clean` một lần nếu đã có `build/` hoặc `bin/` từ phiên bản trước.

Từ thư mục chứa `Makefile`, cài các gói cần thiết rồi biên dịch:

```bash
sudo apt install build-essential libsqlite3-dev libncurses-dev python3
make all
./bin/caro_client --test
```

`make all` tạo server, client và chạy bốn bộ kiểm tra C. Nếu chỉ cần hai chương trình, dùng `make server client`. Khi biên dịch server, Python chuyển [schema.sql](schema.sql) thành chuỗi C trong `build/`. Chỉnh bảng hoặc chỉ mục ở file SQL gốc rồi chạy lại `make`.

**Terminal 1 — server**

```bash
./bin/caro_server -h 127.0.0.1 -p 8888 -d demo.db
```

**Terminal 2 và 3 — mỗi cửa sổ chạy một client ncursesw**

```bash
TERM=xterm-256color ./bin/caro_client --tui -h 127.0.0.1 -p 8888
```

Để chạy kiểm thử tích hợp, cài thêm `python3-pyte` và `iproute2`. Chạy `make test_tui` để thử chuột và bàn phím trên hai terminal ảo, xem [kịch bản kiểm tra](tests/test_tui.py). Khi build trên máy không có ncursesw, dùng `make clean && make TUI=0 all` để chỉ dùng CLI. Chạy `make clean` trước khi đổi cấu hình.

Terminal tương tác tự chọn giao diện chuột. Có thể ép dùng giao diện bằng `--tui`. Nếu máy Linux thiếu ncursesw mà vẫn cần chuột, dùng `make clean && make TUI=ansi all` rồi `make TUI=ansi test_tui`. Xem [hai cách hiển thị](docs/clock_mouse.md).

**Chế độ gõ lệnh** vẫn có thể dùng song song với client ncursesw.

```bash
./bin/caro_client --cli -h 127.0.0.1 -p 8888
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
