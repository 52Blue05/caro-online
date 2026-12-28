# Chọn bài kiểm thử

Chạy lệnh ở thư mục gốc `caro-online/` trên Linux hoặc WSL. Bắt đầu bằng `make all` để tạo cả server và client. Xem [cách cài thư viện và chạy trong Docker](../docs/verification.md).

## Kiểm tra từng phần

| Phần vừa sửa | Mã kiểm thử | Lệnh |
|---|---|---|
| Giao thức và đóng khung TCP | [unit/protocol](unit/protocol/) | `make test` chạy cả bốn bộ kiểm tra C |
| Luật cờ, điều kiện thắng và hòa | [unit/game](unit/game/) | `make test_game` |
| Ghi nước đi, cộng điểm, khôi phục dữ liệu | [unit/storage](unit/storage/) | `make test_storage` |
| Xác thực tài khoản | [unit/auth](unit/auth/) | `make test_auth` |
| Trạng thái client và đọc tọa độ | [unit/client](unit/client/) | `make client && ./bin/caro_client --test` |
| Quyền xin hòa, phản hồi sai và tính điểm | [test_draw.py](test_draw.py) | `python3 tests/test_draw.py` sau khi build server |
| Quỹ giờ, SQLite, 10 ván hết giờ và ngắt kết nối | [test_clock.py](test_clock.py) | `make test_clock` |
| Giao diện ANSI không cần ncursesw | [test_tui_ansi.py](test_tui_ansi.py) | `make clean && make TUI=ansi test_tui` rồi `make clean` trước khi đổi cấu hình |
| Chuột và bàn phím trên hai terminal ảo | [test_tui.py](test_tui.py) | `make test_tui` |

## Kiểm tra tích hợp theo mốc môn học

Các tệp `.sh` ở cấp này là điểm bắt đầu. Chạy lần lượt để tránh dùng chung cổng, cơ sở dữ liệu hoặc nhật ký.

| Mốc | Tìm kịch bản | Lệnh chạy |
|---|---|---|
| G1 | [Kết nối và CLI cơ bản](test_integration_g1.py) | `bash tests/test_integration_g1.sh` |
| G2 | [Nhiều socket, tách và gộp khung](g2/) | `bash tests/test_g2.sh` |
| G3 | [Mời đấu, lượt đi, nhiều ván](g3/) | `bash tests/test_g3.sh` |
| G4 | [Tài khoản, điểm, lịch sử và phục hồi](g4/) | `bash tests/test_e2e_g4.sh --port 17704` |
| G5 | [20 client, 10 ván đồng thời và mất kết nối](g5/) | `bash tests/test_g5.sh --duration 15 --port 17706` |

Thư mục [extra/](extra/) lưu các kịch bản bổ sung ngoài G1–G5. Với thay đổi về nước đi, có thể bắt đầu bằng [thế cờ thắng](unit/game/game_wins.c), tiếp đến [kiểm tra chuột](test_tui.py) rồi chạy G3 để kiểm tra tương tác giữa hai người chơi.
