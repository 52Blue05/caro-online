# Lịch sử dự án

[Kiến trúc hiện tại](../architecture.md) · [Mục lục tài liệu](../README.md)

## Tiến độ từng tuần

[Tuần 1](progress_week1.md) · [Tuần 2](progress_week2.md) · [Tuần 3](progress_week3.md) · [Tuần 4](progress_week4.md) · [Tuần 5](progress_week5.md) · [Tuần 6](progress_week6.md)

[Kiến trúc tuần 1](architecture_week1.md) và [ca sử dụng ban đầu](use_cases.md) lưu các quyết định thiết kế ở giai đoạn đầu. Tên tệp trong báo cáo tuần có thể khác tên đang dùng.

## Tìm phần mã đã được tách

Các tệp trong `legacy/` chỉ dùng để đối chiếu. [Makefile](../../Makefile) biên dịch phiên bản trong `src/`.

| Tệp cũ | Nơi sửa hiện nay |
|---|---|
| [ui.c](legacy/client/ui.c) | [Client](../../src/client/) và [giao diện ncursesw](../../src/client/tui/) |
| [server_commands.c](legacy/server/server_commands.c) | [Phân loại lệnh](../../src/server/commands.c) và [gửi phản hồi](../../src/server/responses.c) |
| [server_game.c](legacy/server/server_game.c) | [Thách đấu](../../src/server/lobby/challenge.c) và [xử lý ván đấu](../../src/server/game/) |
| [server_db.c](legacy/server/server_db.c) | [Hàng đợi và xử lý công việc](../../src/server/db/) |
| [storage.c](legacy/server/storage.c) | [Các hàm truy cập SQLite](../../src/storage/) |
