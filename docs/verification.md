# Kiểm thử Caro Online

[Chọn bài test theo phần vừa sửa](../tests/README.md) · [Hướng dẫn build trên Windows và OneDrive](../README.md#chơi-bằng-chuột-trong-terminal-vs-code)

**Bản kiểm thử 26/12/2026:** [Kết quả trên mã gốc và bản sửa xử lý hòa](kiem_thu_26122026.md). Số liệu dưới đây thuộc các lần đo trước.

## Kết quả sau khi hợp nhất đồng hồ và hai giao diện

Các bài thử chạy trong Docker Linux trên cùng máy, dùng TCP nội bộ và cơ sở dữ liệu tạm. Hai giao diện được kiểm tra bằng terminal mô phỏng. Trước khi trình chiếu, hãy kiểm tra kích thước và cách terminal VS Code nhận chuột.

| Phần kiểm tra | Kết quả |
|---|---|
| C và client | 699/699 kiểm tra C và 13/13 kiểm tra client. Bản chỉ có CLI cũng đạt 13/13. |
| G1 đến G5 | Lần lượt 7/7, 26/26, 28/28, 81/81 và 7/7 |
| [Đồng hồ server](../tests/test_clock.py) | Giữ quỹ khi chờ SQLite, xử lý nước sai, hết giờ và chơi lại. Mười ván hết giờ đồng thời cho đúng năm bên X thắng, năm bên O thắng và 30 điểm tổng cộng. |
| Ngắt kết nối khi gần hết giờ | O thoát trước khi X hết quỹ 2 giây. Trong 3 giây chờ, đồng hồ X dừng. X thắng đúng một lần với lý do `DISCONNECT` và nhận 3 điểm. |
| [ncursesw](../tests/test_tui.py) và [ANSI](../tests/test_tui_ansi.py) | Cả hai qua các bài thử chuột, bàn phím, đổi kích thước terminal và hiển thị kết quả hết giờ. |
| Kiểm tra bộ nhớ | Bản bật AddressSanitizer và UndefinedBehaviorSanitizer vượt qua các bài C, tự kiểm tra client, đồng hồ và giao diện ncursesw. |

Bài G5 với thời lượng tải đặt 15 giây chạy 20 tài khoản, 10 ván đồng thời và hoàn thành **95 vòng, 950 ván, 8.550 nước**. Từ khi gọi `send_move` đến khi nhận `MOVE_ACK`, trung vị là 9,51 ms, p95 là 15,43 ms và lớn nhất là 58,48 ms. Server có 9 file descriptor cả trước và sau bài tải. Thời gian đo có cả xử lý ứng dụng và SQLite. [Mã đo](../tests/test_g5_suite.py#L76-L87) chờ đối thủ nhận `MOVE_BROADCAST` sau khi đã dừng đồng hồ đo.

## Kết quả sau khi sắp xếp thư mục, trước khi hợp nhất

Đã build lại từ mã nguồn trong Docker Linux, chạy riêng từng bộ G1–G5 và kiểm tra giao diện ncursesw trên hai terminal ảo.

| Nhóm | Kết quả |
|---|---|
| Giao thức, luật cờ, SQLite, xác thực | 699/699 |
| Client | 13/13, cả khi build với `TUI=0` |
| G1, G2, G3, G4, G5 | 7/7, 26/26, 28/28, 81/81, 7/7 |
| Giao diện chuột | Đạt ở bản thường và bản bật AddressSanitizer cùng UndefinedBehaviorSanitizer |

Bài tải G5 đặt thời lượng 15 giây với 20 client và 10 ván đồng thời. Lần chạy này hoàn thành 460 ván với 4.140 nước đi. Kết quả chỉ phản ánh thử nghiệm trên cùng máy.

## Chạy nhanh

Từ thư mục gốc, chạy `docker build -t caro-it4062:tui .` để build và kiểm tra C cùng CLI. Chạy tiếp `docker run --rm --network none caro-it4062:tui make test_clock test_tui`. Kịch bản [test_tui.py](../tests/test_tui.py) khởi chạy server với SQLite tạm, đưa tín hiệu chuột xterm và phím vào các terminal ảo, đọc lại màn hình bằng pyte và đối chiếu nước đi với SQLite.

Trên Ubuntu, cài thêm `libncurses-dev python3-pyte` trước khi dùng hướng dẫn bên dưới. Để kiểm tra lỗi bộ nhớ trên Linux, chạy `make sanitize` rồi `./bin/caro_client --test` và `python3 tests/test_tui.py`. Riêng cấu hình sanitizer dùng `-fno-pie -no-pie` do bản ASan mặc định gặp lỗi khởi động ngẫu nhiên trong Docker. Chạy `make clean && make all` để quay lại bản thường.

## Kết quả trước khi bổ sung giao diện chuột

Chạy trên Linux ngày 14/12/2026, server và các client dùng `127.0.0.1`. Kết quả dưới đây thuộc bản biên dịch sạch cuối cùng. Từng bộ G1–G5 dùng một bản sao riêng để tránh ghi chung nhật ký.

| Bộ kiểm tra | Kết quả | Mục đích |
|---|---:|---|
| `make all` | 699/699 | Giao thức 187, luật cờ 134, SQLite 326, xác thực 52 |
| `./bin/caro_client --test` | 13/13 | Tọa độ, bàn cờ, trạng thái, cú pháp lệnh, chuỗi phản hồi |
| G1 | 7/7 | Kết nối, đóng khung và CLI |
| G2 | 26/26 | Nhiều kết nối, phân mảnh và gộp khung, dữ liệu không hợp lệ |
| G3 | 28/28 | Lời mời, luật, lượt đi, nhiều ván độc lập |
| G4 | 81/81 | Tài khoản, điểm, lịch sử, khóa SQLite và phục hồi |
| G5 | 7/7 | 20 client, 10 trận, client chậm, ngắt kết nối, CLI |

Đây là số kiểm tra do từng bộ báo cáo. Một số bộ gọi lại bài kiểm tra khác, do đó không cộng các hàng thành số ca độc lập.

## Chạy lại

Cài `build-essential libsqlite3-dev libncurses-dev python3 python3-pyte iproute2` trên Ubuntu hoặc WSL. Chạy trong một bản sao riêng của dự án vì các bài tích hợp tạo nhật ký theo mã ván trong `logs/`. Chạy tuần tự từ thư mục có `Makefile`:

```bash
make clean
make all
./bin/caro_client --test
make test_tui
bash tests/test_integration_g1.sh
bash tests/test_g2.sh
bash tests/test_g3.sh
bash tests/test_e2e_g4.sh --port 17704
bash tests/test_g5.sh --duration 15 --port 17706
```

G1–G3 biên dịch lại chương trình. G4 và G5 cần có sẵn hai tệp trong `bin/`. G4 dùng thêm cổng kế tiếp cho server phục hồi. Muốn chạy riêng bài tải, dùng `bash tests/test_g5.sh --section t5h1 --duration 15`.

## Bài tải T5H1-01 trước khi bổ sung giao diện chuột

Trong 15 giây đặt cho vòng lặp tải, 20 tài khoản hoàn tất **48 vòng × 10 ván = 480 ván**, tương ứng **4.320 nước đi**. Trung vị 2,30 ms, phân vị 95 là 8,72 ms và lớn nhất 61,90 ms. Số file descriptor của server là 9 trước và sau bài tải. Kết quả thay đổi theo phần cứng và tải nền.

- [Điều phối 10 cặp và đối chiếu SQLite](../tests/g5/concurrency.py).
- [Trường hợp có client chậm hoặc rời trận](../tests/g5/resilience.py).
- [Hai CLI tương tác khi có các trận chạy nền](../tests/g5/soak.py).

Đây là bài thử nhanh trên cùng máy, chưa đo qua LAN, chạy bền nhiều giờ hoặc chạy Windows native. Máy kiểm thử có thư viện SQLite thật (`libsqlite3.so.0`) nhưng thiếu gói phát triển. Khi biên dịch đã dùng tạm khai báo cho các hàm SQLite được gọi và liên kết với thư viện hệ thống. Trên máy người dùng, `libsqlite3-dev` cung cấp header và liên kết chuẩn.

## Điều chỉnh để kịch bản đo đúng tình huống

- Bản đầu qua 699 kiểm tra C. G4 đạt 78/81: ở ba ca phục hồi, việc đóng client trước khi dừng server có thể kết thúc ván dưới dạng mất kết nối. Các kịch bản mô phỏng sự cố nay dừng server trước khi đóng client, giữ nguyên kiểm tra `INTERRUPTED`, điểm, số nước và các ván đã kết thúc. Xem [T3-02](../tests/g4/t3_transactions.py) và [T4-02](../tests/g4/t4_tournament.py).
- [T1-F5-05](../tests/g4/t1_cli.py) chờ đủ dòng xếp hạng gồm tên và các cột điểm, thắng, hòa, thua. Tên người chơi cũng có thể xuất hiện trong danh sách online.
- [Bài số 9 của client](../tests/unit/client/client_selftest.c) đưa thông điệp đăng nhập, lời mời, bắt đầu và kết thúc ván qua bộ xử lý sự kiện trước khi kiểm tra trạng thái.
