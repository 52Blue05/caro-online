# Kiểm thử bản đồng hồ và chuột

Chạy trên Linux ngày 19/12/2026, server và các client dùng `127.0.0.1`. Từng bộ G1–G5 dùng một bản sao riêng để tránh ghi chung nhật ký.

| Bộ kiểm tra | Kết quả | Mục đích |
|---|---:|---|
| `make all` | 699/699 | Giao thức 187, luật cờ 134, SQLite 326, xác thực 52 |
| `./bin/caro_client --test` | 13/13 | Tọa độ, bàn cờ, trạng thái, cú pháp lệnh, chuỗi phản hồi |
| G1 | 7/7 | Kết nối, đóng khung và CLI |
| G2 | 26/26 | Nhiều kết nối, phân mảnh và gộp khung, dữ liệu không hợp lệ |
| G3 | 28/28 | Lời mời, luật, lượt đi, nhiều ván độc lập |
| G4 | 81/81 | Tài khoản, điểm, lịch sử, khóa SQLite và phục hồi |
| G5 | 7/7 | 20 client, 10 trận, client chậm, ngắt kết nối, CLI |

- `python3 tests/test_clock.py` — đạt: tính giờ cộng dồn, tạm dừng khi SQLite bị khóa, nước sai và trễ, chơi lại, kết quả và điểm. Thử riêng 20 tài khoản/10 ván cùng hoạt động: 5 ván X hết giờ và 5 ván O hết giờ. Cả 20 client nhận đúng kết quả; 10 ván cộng đúng 30 điểm.
- `python3 tests/test_tui.py` — đạt trên hai PTY Linux: gửi sự kiện nhấn/nhả chuột SGR, đăng ký/đăng nhập, mời và nhận lời, bấm H8/H9, cấm đánh đè, đổi kích thước, chờ hết giờ, chơi lại, mũi tên + Enter, xin hòa và khôi phục terminal khi thoát. Đây là kiểm thử bằng terminal mô phỏng; nên thử bấm chuột trên máy trình chiếu trước buổi demo.

Đây là số kiểm tra do từng bộ báo cáo. Một số bộ gọi lại bài kiểm tra khác, do đó không cộng các hàng thành số ca độc lập.

## Chạy lại

Cài `build-essential libsqlite3-dev python3 iproute2` trên Ubuntu hoặc WSL. Chạy trong một bản sao riêng của dự án vì các bài tích hợp tạo nhật ký theo mã ván trong `logs/`. Chạy tuần tự từ thư mục có `Makefile`:

```bash
make clean
make all
./bin/caro_client --test
python3 tests/test_clock.py
python3 tests/test_tui.py
bash tests/test_integration_g1.sh
bash tests/test_g2.sh
bash tests/test_g3.sh
bash tests/test_e2e_g4.sh --port 17704
bash tests/test_g5.sh --duration 15 --port 17706
```

G1–G3 biên dịch lại chương trình. G4 và G5 cần có sẵn hai tệp trong `bin/`. G4 dùng thêm cổng kế tiếp cho server phục hồi. Muốn chạy riêng bài tải, dùng `bash tests/test_g5.sh --section t5h1 --duration 15`.

## Kết quả bài tải T5H1-01

Trong 15 giây đặt cho vòng lặp tải, 20 tài khoản hoàn tất **231 vòng × 10 ván = 2.310 ván**, tương ứng **20.790 nước đi**. Trung vị 3,67 ms, phân vị 95 là 7,80 ms và lớn nhất 39,55 ms. Số file descriptor của server là 9 trước và sau bài tải. Kết quả thay đổi theo phần cứng và tải nền.

- [Điều phối 10 cặp và đối chiếu SQLite](../tests/g5/concurrency.py).
- [Trường hợp có client chậm hoặc rời trận](../tests/g5/resilience.py).
- [Hai CLI tương tác khi có các trận chạy nền](../tests/g5/soak.py).

Đây là bài thử nhanh trên cùng máy, chưa đo qua LAN, chạy bền nhiều giờ hoặc chạy Windows native. Máy kiểm thử có thư viện SQLite thật (`libsqlite3.so.0`) nhưng thiếu gói phát triển. Khi biên dịch đã dùng tạm khai báo cho các hàm SQLite được gọi và liên kết với thư viện hệ thống. Trên máy người dùng, `libsqlite3-dev` cung cấp header và liên kết chuẩn.

## Điều chỉnh để kịch bản đo đúng tình huống

- Bản đầu qua 699 kiểm tra C. G4 đạt 78/81: ở ba ca phục hồi, việc đóng client trước khi dừng server có thể kết thúc ván dưới dạng mất kết nối. Các kịch bản mô phỏng sự cố nay dừng server trước khi đóng client, giữ nguyên kiểm tra `INTERRUPTED`, điểm, số nước và các ván đã kết thúc. Xem [T3-02](../tests/g4/t3_transactions.py) và [T4-02](../tests/g4/t4_tournament.py).
- [T1-F5-05](../tests/g4/t1_cli.py) chờ đủ dòng xếp hạng gồm tên và các cột điểm, thắng, hòa, thua. Tên người chơi cũng có thể xuất hiện trong danh sách online.
- [Bài số 9 của client](../tests/client_selftest.c) đưa thông điệp đăng nhập, lời mời, bắt đầu và kết thúc ván qua bộ xử lý sự kiện trước khi kiểm tra trạng thái.
