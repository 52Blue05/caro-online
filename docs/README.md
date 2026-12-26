# Tài liệu Caro Online

[Quay lại hướng dẫn chạy game](../README.md) · [Chọn bộ kiểm thử](../tests/README.md)

## Đọc để hiểu chương trình

| Câu hỏi | Tài liệu |
|---|---|
| Server xử lý hết giờ và mất kết nối thế nào? | [Đồng hồ và chuột](clock_mouse.md) |
| Bấm ô H8 thì client gửi gì, server ghi gì và khi nào bàn cờ đổi? | [Theo dõi một nước đi](architecture.md) |
| Các lệnh đăng nhập, mời đấu, đi quân và xem điểm có định dạng gì? | [Giao thức TCP](protocol.md) |
| Người chơi có thể làm gì ở từng trạng thái? | [Ca sử dụng và kế hoạch thực hiện](use_cases.md) |
| SQLite lưu tài khoản, ván đấu và nước đi ở đâu? | [Schema đang dùng](../schema.sql) |
| Chạy lại các bài kiểm tra thế nào? | [Quy trình và kết quả](verification.md) · [Số liệu lưu từ các lần đo trước](evidence/) |

## Chuẩn bị demo và bảo vệ

- [Kịch bản demo](course/demo_guide.md) hướng dẫn chuẩn bị và thao tác với hai người chơi.
- [Báo cáo kỹ thuật](course/technical_report.md) trình bày kiến trúc, giao thức và cách xử lý đồng thời.
- [Dàn ý slide](course/presentation_slides.md) và [câu hỏi bảo vệ](course/defense_qa.md) dùng để tập trình bày.

## Tra cứu phiên bản trước

- [Thiết kế ban đầu](planning/README.md) gồm đề bài, PRD, MVP, mô hình dữ liệu đề xuất và bản mô phỏng HTML. Khi sửa game, xem [giao thức hiện tại](protocol.md) và [schema.sql](../schema.sql).
- [Lịch sử dự án](history/README.md) lưu báo cáo từng tuần và phiên bản mã nguồn trước khi chia nhỏ. Các đường dẫn trong báo cáo tuần phản ánh thời điểm viết.
