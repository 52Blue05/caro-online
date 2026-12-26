# Caro Online · Học lập trình mạng và ôn bảo vệ IT4062

**IT4062 · Nhóm 8 · C11, TCP/IPv4, poll, pthread, SQLite và ncursesw**

Trịnh Ngọc Hoàng Nam và Đào Nhật Hưng

> **Câu hỏi xuyên suốt** — Nam bấm H8. Vì sao Hưng nhìn thấy đúng một quân X, đúng ván, đúng lượt, dù TCP có thể đưa cho chương trình chỉ hai byte đầu tiên?

Tài liệu này bám vào bản mã nguồn **đã hợp nhất**, có `--tui`, `--cli`, `CLOCK` và `CHALLENGE_END`. Các số dòng gắn với phiên bản đó. Nếu sửa code, hãy tìm theo tên hàm khi số dòng dịch chuyển. Các chức năng đề xuất trong PRD hoặc bản mô phỏng HTML chỉ là tư liệu lịch sử.

**Mở trong VS Code.** Nhấn **Ctrl+Shift+V** để xem bản trình bày hoặc **Ctrl+K rồi V** để xem bên cạnh mã. Nhấn **Ctrl+P**, nhập `src/server/network/io.c:111` để mở thẳng lệnh nhận byte. Dùng **Ctrl+F** tìm `M05` hoặc `server_handle_client_read` trong file này. Mở khối **Đọc mã và giải thích** để đối chiếu mã đánh số với ghi chú. Nếu trình xem không nhảy tới số dòng của liên kết, dùng **Ctrl+G** trong tệp nguồn.

<a id="caro-muc-luc" name="caro-muc-luc"></a>

## Mục lục

- [1. Bức tranh toàn dự án](#caro-phan-1)
- [2. Từ socket đến kết nối TCP](#caro-phan-2)
- [3. Đọc từng byte của giao thức Caro](#caro-phan-3)
- [4. Vì sao một server phục vụ được nhiều người](#caro-phan-4)
- [5. Từ điển 30 lệnh và 19 mã lỗi](#caro-phan-5)
- [6. Theo dõi một ván thật từ H8 đến SQLite](#caro-phan-6)
- [7. Quản lý phiên, lời mời và sự cố mạng](#caro-phan-7)
- [8. Khi SQLite chậm, ai còn trả lời được PING?](#caro-phan-8)
- [9. Thực hành trong VS Code và kiểm chứng kết quả](#caro-phan-9)
- [10. Tự vấn đáp trước khi bảo vệ](#caro-phan-10)
- [11. Header, cấu trúc dữ liệu và nơi tìm test](#caro-phan-11)
- [12. Tra cứu theo tệp](#caro-phan-12)

| Thời gian còn lại | Nên làm gì | Tự kiểm tra trước khi chuyển phần |
|---|---|---|
| 15 phút | Đọc mục 1, sơ đồ ở mục 6 và câu hỏi ở mục 10 | Giải thích được H8 thành `7,7` và vì sao phải chờ `MOVE_ACK` |
| 1 giờ | Làm phép tính ở mục 3, đóng vai `poll` ở mục 4 và đọc bản ghi mục 6 | Vẽ được trường hợp nhận thiếu, nhận gộp, gửi một phần và DB bận |
| Một buổi | Mở mã M03–M05, M07–M11, M13–M17, M22, M24. Chạy các bài mục 9 | Tự chỉ được dòng code cho từng câu trả lời, nêu một hạn chế và cách kiểm chứng |

**Phạm vi.** Mục 12 gồm mã đánh số dòng của 51 tệp C, đủ 254 định nghĩa hàm trong `src/`, kể cả hai hàm `main` ở hai chương trình. Các lệnh liên tiếp cùng một ý có chung lời giải thích. Mục 11 chỉ dẫn header, schema, build và mã kiểm thử. Không cần học thuộc nguyên văn các bộ test hay mã cũ trong `docs/history/`.

<a id="caro-phan-1" name="caro-phan-1"></a>

## 1. Bức tranh toàn dự án

### Bài mở đầu khoảng một phút

> Nhóm em xây dựng game Caro 15×15 cho hai người trong mỗi ván. Mỗi người chạy một client C và giữ một kết nối TCP đến server. Server quyết định danh tính, lượt, nước đi và kết quả. Vì TCP chuyển một dãy byte liên tục, nhóm em đặt trước mỗi thông điệp một số 32 bit cho biết độ dài. Server dùng socket không chặn và poll để theo dõi nhiều người cùng lúc. Khi có nước đi, luồng chính kiểm tra yêu cầu và chuyển việc ghi SQLite sang một luồng riêng. Chỉ khi việc ghi thành công, server mới cập nhật bàn và gửi xác nhận cho người đánh cùng thông báo cho đối thủ. Em xin minh họa bằng nước H8 và hai cửa sổ terminal.

### Đường đi của một yêu cầu

```text
   Client A                         Server                          Client B
   VS Code                                                     VS Code
   chuột / CLI                 một luồng quản lý phiên          chuột / CLI
       │                            và bàn cờ                        │
       └──── TCP A ⇄ RX/TX A ──┐                      ┌─ RX/TX B ⇄ TCP B ┘
                               └── poll + xử lý lệnh ──┘
                                     │           ▲
                   hàng yêu cầu DB   │           │   hàng kết quả + pipe
                                     ▼           │
                                   một DB worker
                                         │
                                       SQLite
```

A và B giữ **hai kết nối khác nhau**. Mỗi kết nối truyền được cả hai chiều. Khi người dùng ngồi yên ở sảnh, server vẫn có thể chủ động gửi lời mời. Khi server gửi cùng một danh sách cho nhiều người, nó xếp dữ liệu vào từng hàng gửi TCP. Mã `MOVE_BROADCAST` trong ván chỉ nhắm đến đối thủ còn lại.

| Câu hỏi về quyền quyết định | Nơi giữ dữ liệu | Mở mã |
|---|---|---|
| Client đang nhìn gì? | `client_ctx_t` có bản sao bàn, lượt, thống kê và cờ chờ | [`src/client/client_internal.h:18–74`](../src/client/client_internal.h#L18-L74) |
| Kết nối nào vừa gửi? | `client_conn_t` giữ fd, generation, RX, TX và ID đã đăng nhập | [`include/session.h:33–57`](../include/session.h#L33-L57) |
| Nước đi có hợp lệ không? | `game_slot_t` của server bao một `game_t` cùng thông tin các việc chờ | [`include/session.h:67–96`](../include/session.h#L67-L96), [`game_manager_handle_move()`](../src/server/game/match_move.c#L6-L84) |
| Lệnh được mã hóa thế nào? | Bảng lệnh, hàm đóng khung và phân tích ở `src/common/` | [`src/common/protocol.c:14–46`](../src/common/protocol.c#L14-L46), [`protocol_unpack_frame()`](../src/common/frame.c#L48-L102) |
| Dữ liệu nào còn sau khi thoát? | SQLite lưu tài khoản, ván và nước đi nếu giữ file DB | [`schema.sql:7–51`](../schema.sql#L7-L51) |
| Ai xử lý công việc chậm? | Worker nhận bản sao yêu cầu. Luồng chính vẫn quyết định trạng thái chơi | [`server_db_worker_thread()`](../src/server/db/db_queue.c#L47-L90), [`server_handle_db_responses()`](../src/server/db/db_queue.c#L93-L130) |

### Đọc C vừa đủ để theo được luồng

| Cú pháp thấy trong dự án | Cách đọc khi chỉ vào màn hình |
|---|---|
| `client_conn_t *c = &srv->clients[idx]` | Lấy địa chỉ phần tử idx. Sửa `c->rx_len` cũng sửa phần tử bên trong server. |
| `buf + offset` | Với `uint8_t *`, tiến đúng offset byte. Không sao chép dữ liệu chỉ bằng phép cộng này. |
| `&consumed` và `*consumed_bytes = ...` | Truyền địa chỉ để hàm con ghi kết quả thứ hai bên cạnh mã return. |
| `sizeof(c->rx_buf)` và `c->rx_len` | Một số là sức chứa mảng, số kia là lượng đang có. Nếu đã truyền mảng thành con trỏ, sizeof con trỏ không cho biết sức chứa. |
| `ssize_t n` và `size_t len` | n có dấu vì syscall có thể trả −1. Chỉ ép n sang số không dấu sau khi chắc chắn n dương. |
| `revents & POLLIN` | Kiểm tra một bit bên trong tập sự kiện. So sánh bằng tuyệt đối có thể bỏ sót khi nhiều bit cùng bật. |
| `db_req_queue[tail] = *req` | Chép giá trị cấu trúc yêu cầu. Các trường chuỗi của yêu cầu là mảng nằm ngay trong cấu trúc. Phản hồi có cả con trỏ động, cần quy định ai giải phóng. |
| `static` trước hàm trong tệp C | Chỉ dùng tên hàm trong đơn vị biên dịch đó. Vì thế có thể thấy nhiều tên ngắn giống nhau ở các tệp khác nhau. |

<a id="caro-phan-2" name="caro-phan-2"></a>

## 2. Từ socket đến kết nối TCP

### Bốn tầng cần phân biệt khi thuyết trình

| Tầng | Đơn vị và trách nhiệm | Trong dự án |
|---|---|---|
| Ứng dụng | Lệnh, bản ghi ván, mã lỗi và trạng thái | Caro tự định nghĩa `MOVE`, `GAME_START`, `OK` và quy tắc chia khung |
| Giao vận | TCP truyền dãy byte có thứ tự theo từng chiều, phát hiện mất và truyền lại trong phạm vi kết nối | Hai socket `SOCK_STREAM`. Hệ điều hành xử lý xác nhận TCP và điều khiển luồng |
| Liên mạng | IPv4 cung cấp địa chỉ nguồn và đích | `AF_INET`, `sockaddr_in`, `inet_pton` |
| Đường truyền | Demo cùng máy đi qua loopback. Nếu chạy LAN, lớp bên dưới phụ thuộc mạng thực tế | Thử trong một container không đo được mất gói hay độ trễ của Wi-Fi thực |

Caro theo lượt cần đúng thứ tự và tránh mất lệnh đăng nhập, di chuyển hoặc kết thúc. TCP phù hợp với yêu cầu đó. UDP giữ ranh giới datagram nhưng ứng dụng sẽ phải tự xử lý yêu cầu về độ tin cậy và thứ tự. Khi mất dữ liệu TCP, dữ liệu sau có thể phải chờ truyền lại. Với ván cờ theo lượt, nhóm chấp nhận đánh đổi này. Xem [TCP trong RFC 9293, mục 2.2](https://www.rfc-editor.org/rfc/rfc9293.html#section-2.2) và [mô hình UDP trong RFC 768](https://www.rfc-editor.org/rfc/rfc768.html).

### Một lần khởi động trên Linux

```text
Server                                        Client
socket(AF_INET, SOCK_STREAM, 0)               socket(AF_INET, SOCK_STREAM, 0)
setsockopt, fcntl, bind, listen               inet_pton, htons
                                                connect()
     TCP phía server    <──── SYN ───────────   TCP phía client
                        ──── SYN + ACK ─────>
                        <──── ACK ───────────
poll báo listener đọc được
accept() trả fd riêng                           connect() thành công
poll giám sát fd ấy                             gửi REGISTER hoặc PING
```

Sơ đồ mô tả quan hệ giữa API và giao thức. Hai tiến trình có thể được hệ điều hành lập lịch theo thứ tự khác nhau. Chương trình C gọi `connect`, `listen`, `accept`. Kernel thực hiện bắt tay ba bước để thiết lập trạng thái và đồng bộ số thứ tự cho từng chiều. Server có thể chưa gọi `accept` khi bắt tay hoàn tất. [RFC 9293, mục 3.5](https://www.rfc-editor.org/rfc/rfc9293.html#section-3.5) và [accept(2)](https://man7.org/linux/man-pages/man2/accept.2.html) mô tả hai tầng này.

| Dòng thực hiện | Ý nghĩa cụ thể | Nếu bỏ hoặc làm sai |
|---|---|---|
| [`src/server/server.c:89–102`](../src/server/server.c#L89-L102) | Tạo socket IPv4 stream, xin tái sử dụng địa chỉ theo quy tắc hệ điều hành | Một cổng đã bị socket khác giữ vẫn có thể gây lỗi bind |
| [`src/server/server.c:104–116`](../src/server/server.c#L104-L116) | Bật không chặn, gán IPv4, đổi cổng bằng `htons` | Cổng 8888 là `0x22B8`. Hai byte mạng phải là `22 B8` |
| [`src/server/server.c:118–131`](../src/server/server.c#L118-L131) | `bind` gắn tên cục bộ, `listen` mở hàng chờ | `listen` thành công chưa tạo ra socket riêng cho A |
| [`src/client/net.c:28–53`](../src/client/net.c#L28-L53) | Client gọi `connect` với IP số và cổng đích | `localhost` không được phân giải ở đây vì code dùng `inet_pton`. Hãy dùng `127.0.0.1` cho demo này |
| [`src/server/network/connections.c:32–61`](../src/server/network/connections.c#L32-L61) | `accept` trả fd mới. Sau đó đặt non-blocking lại cho fd mới | Trên Linux, fd được accept không tự kế thừa `O_NONBLOCK` của listener. Xem [accept(2)](https://man7.org/linux/man-pages/man2/accept.2.html) |
| [`src/server/network/connections.c:64–106`](../src/server/network/connections.c#L64-L106) | Tìm slot trống, gắn thế hệ mới và ghi địa chỉ peer | Đầy 64 slot thì đóng fd vừa nhận |
| [`src/server/network/connections.c:110–153`](../src/server/network/connections.c#L110-L153) | Đóng fd, hủy mời, xử lý ván, xóa bộ đệm, phát lại sảnh | Nếu chỉ close mà quên state thì đối thủ có thể tiếp tục thấy người đã thoát |

**Một cổng phục vụ hai người ra sao?** Ví dụ minh họa A dùng `127.0.0.1:51001` tới `127.0.0.1:8888` và B dùng `127.0.0.1:51002` tới cùng đích. Trong cùng ngữ cảnh mạng, hai kết nối TCP này có bộ bốn địa chỉ và cổng khác nhau. Các số 51001, 51002 chỉ là ví dụ. fd là số hiệu cục bộ của tiến trình. `clients[3]` là phần tử do ứng dụng chọn. `user_id` là khóa tài khoản lưu trong SQLite.

**Ba con số thường bị hỏi.** Backlog 16 liên quan đến các kết nối chờ accept trên Linux, bảng phiên có 64 chỗ và bảng ván có 32 chỗ. [listen(2)](https://man7.org/linux/man-pages/man2/listen.2.html) mô tả hàng chờ. Hằng của dự án ở [`include/server.h:41–56`](../include/server.h#L41-L56) và [`include/game.h:13–15`](../include/game.h#L13-L15). Không suy ra 32 ván đã được kiểm thử chỉ từ kích thước mảng.

**Địa chỉ dùng khi demo.** Chương trình server mặc định dùng `0.0.0.0`, còn [`Dockerfile:15–16`](../Dockerfile#L15-L16) chọn `127.0.0.1`. Bản chạy với `--network none` dùng loopback bên trong container. Lệnh `docker exec` tạo client trong chính môi trường mạng đó. Máy khác không thể tham gia phiên này bằng cách gõ `127.0.0.1` trên máy của họ. Ở nhánh server, địa chỉ chữ không hợp lệ hiện bị đổi thành `INADDR_ANY`. Khi demo nội bộ nên truyền IP đúng và kiểm tra log INIT.

<a id="caro-phan-3" name="caro-phan-3"></a>

## 3. Đọc từng byte của giao thức Caro

### Quy tắc mà hai bên cùng tuân thủ

```text
 offset       0        1        2        3        4                4+N−1
          ┌─────────── độ dài N ───────────┬──── payload N byte ───────┐
 khung    │     uint32, big-endian         │ LỆNH TAB trường ... LF   │
          └────────────────────────────────┴───────────────────────────┘
```

Đây là header của **ứng dụng Caro** nằm trong dữ liệu TCP. Không nhầm nó với TCP header do hệ điều hành thêm. N tính theo **byte**, gồm TAB, ký tự số và LF. Không cộng bốn byte đầu hoặc NUL cục bộ. [`include/protocol.h:21–36`](../include/protocol.h#L21-L36) giới hạn payload 4096 byte nên một khung lớn nhất là 4100 byte. Mảng C chứa payload sau khi bóc cần 4097 byte để chừa NUL.

- `\t` trong mã C là một byte TAB `09`. `\n` là LF `0A`. Ký tự số `7` trên dây có mã ASCII `37` hệ 16.
- `htonl` và `ntohl` đổi số 32 bit ở header. Cổng dùng `htons` và `ntohs` cho 16 bit. Xem [byteorder(3)](https://man7.org/linux/man-pages/man3/byteorder.3.html).
- Các số trong payload được viết thành chuỗi thập phân. Mã ván `12` dùng hai byte `31 32`. Không gửi nguyên struct C nên hai bên không cần có cùng bố trí padding của struct.
- Cấp khung dùng độ dài để biết chỗ kết thúc. LF còn là điều kiện định dạng. TAB chia trường. Khi xem file này, dấu `\` và chữ `t` biểu diễn ký tự điều khiển chứ người chơi không phải gõ hai ký tự đó trong CLI.

### Ví dụ vừa đo với ván 1

```text
MOVE\t1\t1\t7\t7\n
00 00 00 0D   4D 4F 56 45   09 31   09 31   09 37   09 37   0A
└─ N = 13 ─┘   └── MOVE ──┘   │  1    │  1    │  7    │  7    LF
                            TAB gid  TAB seq  TAB row TAB col
```

| Offset trong khung | Số byte | Diễn giải |
|---|---:|---|
| 0–3 | 4 | Giá trị nguyên 13 ở dạng big-endian |
| 4–7 | 4 | Tên lệnh MOVE |
| 8–9 | 2 | TAB rồi mã ván 1 |
| 10–11 | 2 | TAB rồi thứ tự nước 1 |
| 12–13 | 2 | TAB rồi hàng 7 |
| 14–15 | 2 | TAB rồi cột 7 |
| 16 | 1 | LF kết thúc payload |

Cộng lại được **13 byte payload, 17 byte khung**. Nếu đổi sang ván 12 như trong [sơ đồ kiến trúc](architecture.md), thêm đúng một chữ số. N thành 14, header thành `00 00 00 0E` và khung thành 18 byte. Đó là lý do hai ví dụ H8 có kích thước khác nhau.

| Thông điệp của ván 1 | N | Header | Tổng |
|---|---:|---|---:|
| `PING\tabc\n` | 9 | `00 00 00 09` | 13 |
| `MOVE\t1\t1\t7\t7\n` | 13 | `00 00 00 0D` | 17 |
| `MOVE_ACK\t1\t1\t7\t7\n` | 17 | `00 00 00 11` | 21 |
| `MOVE_BROADCAST\t1\t1\t7\t7\n` | 23 | `00 00 00 17` | 27 |

### Tại sao phải tích lũy dữ liệu?

TCP cho ứng dụng một luồng byte theo thứ tự. Một lần nhận có thể trả ít hơn số byte được yêu cầu. Xem [RFC 9293, mục 2.2](https://www.rfc-editor.org/rfc/rfc9293.html#section-2.2) và [recv(2)](https://man7.org/linux/man-pages/man2/recv.2.html). Hãy dùng chính phép tính sau khi giảng viên hỏi về việc tách và gộp thông điệp.

**Bài tập RX.** Giả sử phía gửi tạo một khung MOVE 17 byte rồi một khung PING 13 byte. Các kích thước đọc dưới đây là tình huống minh họa. Ranh giới lần đọc tùy hệ điều hành.

| Lần nhận | Thêm | RX ngay trước khi bóc | Kết quả | RX giữ lại |
|---|---:|---:|---|---:|
| 1 | 2 | 2 | Chưa đủ 4 byte header. consumed = 0 | 2 |
| 2 | 8 | 10 | Đọc được N = 13. Cần 17, còn thiếu 7 | 10 |
| 3 | 12 | 22 | Lấy đúng 17 byte MOVE. Còn 5 byte đầu PING, chưa đủ khung kế | 5 |
| 4 | 8 | 13 | Bóc PING, chuyển payload cho handler | 0 |

Tổng nhận `2 + 8 + 12 + 8 = 30`. Tổng tiêu thụ `17 + 13 = 30`. Không mất 5 byte đầu khung kế. Nếu cả 30 byte đến một lượt, vòng `while` có thể xử lý hai khung liên tiếp. Một lần gọi `recv` không đủ để suy ra số lần `send` phía kia đã gọi.

### Dò từng lệnh quan trọng

| Vị trí | Tự giải thích trước khi mở mã |
|---|---|
| [`src/common/frame.c:21–30`](../src/common/frame.c#L21-L30) | Nếu thiếu LF, cần cộng một byte trước khi so giới hạn. |
| [`src/common/frame.c:34–44`](../src/common/frame.c#L34-L44) | Sao chép số N sau htonl, chép payload sau header. `*out_len` là 4 + N. |
| [`src/common/frame.c:55–66`](../src/common/frame.c#L55-L66) | Thiếu header thì giữ consumed = 0. Đủ mới memcpy và ntohl. |
| [`src/common/frame.c:69–82`](../src/common/frame.c#L69-L82) | N = 0 hoặc N > 4096 là lỗi. N đúng nhưng thiếu byte là trạng thái chờ. |
| [`src/common/frame.c:86–101`](../src/common/frame.c#L86-L101) | Chừa chỗ cho NUL, kiểm tra LF. Ghi riêng N và tổng số byte lấy khỏi RX. |
| [`src/server/network/io.c:52–77`](../src/server/network/io.c#L52-L77) | Thiếu thì dừng tạm. Sai khung thì đóng. Hợp lệ thì dồn đuôi và phân loại lệnh. |
| [`src/common/protocol.c:115–154`](../src/common/protocol.c#L115-L154) | Loại CR/LF cuối và tách TAB. Tối đa 80 trường, mỗi ô lưu 255 byte hữu ích cộng NUL. Bản này có thể cắt phần dư. |
| [`src/common/decode.c:23–43`](../src/common/decode.c#L23-L43) | Với MOVE, trường 1 là game_id, 2 là seq, 3 và 4 là hàng và cột. Tọa độ phải thuộc 0–14. |

**Điểm phân biệt khi trả lời.** `PROTO_NEED_MORE_DATA` là trạng thái nội bộ giữa các hàm C. `ERR 102` là phản hồi ứng dụng. `EAGAIN` là mã lỗi từ API hệ điều hành. Ba giá trị ở ba tầng khác nhau.

### Thực hành đọc từng dòng C khi trên bàn có một nước H8

Mở [`src/server/network/io.c:40–86`](../src/server/network/io.c#L40-L86). Giả sử đầu vào đúng lúc bắt đầu lần nhận thứ ba trong ví dụ trên, sau khi đã nối thêm 12 byte. RX đang có **17 byte MOVE và 5 byte đầu PING**. Dùng một tờ giấy ghi bốn cột `rx_len`, `payload_len`, `consumed`, `frames_processed`. Tự đi qua từng dòng rồi mới mở lời giải.

<details>
<summary>Giải thích từng dòng thực thi và các chú thích của server_process_pending_frames</summary>

| Dòng | Ý nghĩa tại thời điểm chạy |
|---:|---|
| [40](../src/server/network/io.c#L40) | Hàm trả int để có thể phân biệt số khung đã xử lý với lỗi âm. Tham số idx là chỉ số phiên trong server, không phải fd. |
| [41](../src/server/network/io.c#L41) | Kiểm tra con trỏ server và cả hai cận của idx trước khi truy cập mảng. 64 là ngoài miền nếu có 64 phần tử. |
| [42](../src/server/network/io.c#L42) | Lấy địa chỉ phiên. Trong bài này c trỏ đến client Nam có rx_len bằng 22, không tạo bản sao 22 byte. |
| [43](../src/server/network/io.c#L43) | Chặn fd âm vì một handler trước đó có thể vừa dọn phiên. |
| [45](../src/server/network/io.c#L45) | Chú thích đặt phạm vi của công việc. Hàm chỉ xử lý byte đã có trong RAM. |
| [46](../src/server/network/io.c#L46) | Đặt bộ đếm cục bộ bằng 0. Nó không phải tổng số khung trong suốt thời gian server chạy. |
| [47](../src/server/network/io.c#L47) | Lần thứ nhất, 22 > 0 và 0 < 16 nên vào vòng. Điều kiện giới hạn số khung tách trong một lượt. |
| [48](../src/server/network/io.c#L48) | Dành 4097 byte cho một payload. Sao chép ra đây giúp memmove bên dưới không làm hỏng lệnh sắp xử lý. |
| [49](../src/server/network/io.c#L49) | Khởi tạo số byte nội dung về 0. Khi bóc thành công, biến này bằng 13. |
| [50](../src/server/network/io.c#L50) | Khởi tạo số byte phải lấy khỏi RX về 0. Sau lần bóc thành công, nó bằng 17. |
| [52](../src/server/network/io.c#L52) | Truyền đầu RX và độ dài thật 22 vào protocol_unpack_frame. Không truyền sức chứa 65536 thay cho độ dài thật. |
| [53](../src/server/network/io.c#L53) | Cặp tham số tiếp theo là nơi nhận payload và sức chứa 4097 byte. |
| [54](../src/server/network/io.c#L54) | Hai địa chỉ đầu ra nhận 13 và 17. Kết quả return gán vào status và bằng PROTO_OK. |
| [55](../src/server/network/io.c#L55) | Lượt đầu không đi vào nhánh này. Lượt thứ hai còn 5 byte nên điều kiện đúng nếu PING cần đủ 13. |
| [56](../src/server/network/io.c#L56) | Thoát while, vẫn giữ 5 byte. Không phải đóng kết nối và cũng không phải bỏ đuôi. |
| [58](../src/server/network/io.c#L58) | Chỉ sau khi đã loại trường hợp thiếu byte mới xem trạng thái khác OK là lỗi thật. |
| [59](../src/server/network/io.c#L59) | Nếu khung hỏng, tăng thống kê lỗi của toàn server. Trong ví dụ hợp lệ, dòng này bị bỏ qua. |
| [60](../src/server/network/io.c#L60) | Tạo bản ghi FRAMING_ERR với mẫu chứa mã client, status và kích thước. |
| [61](../src/server/network/io.c#L61) | Truyền đúng thứ tự giá trị cho ba vị trí trong mẫu ghi log. %zu dùng cho size_t. |
| [62](../src/server/network/io.c#L62) | Không tiếp tục đoán thời điểm bắt đầu khung sau một header không hợp lệ. Dọn phiên qua hàm chung. |
| [63](../src/server/network/io.c#L63) | Báo lỗi về hàm đọc, ngăn xử lý tiếp một fd đã đóng. |
| [66](../src/server/network/io.c#L66) | Chú thích nhắc rằng một lần đọc có thể chứa cả dữ liệu của thông điệp tiếp theo. |
| [67](../src/server/network/io.c#L67) | Kiểm tra 0 < 17 ≤ 22 trước khi trừ hai số không dấu, tránh phép trừ âm bị quay vòng. |
| [68](../src/server/network/io.c#L68) | Đích là rx_buf, nguồn là rx_buf + 17, độ dài 22 − 17 = 5. Byte cũ ở vị trí 17 nay nằm ở vị trí 0. |
| [69](../src/server/network/io.c#L69) | Đổi rx_len từ 22 xuống 5. Các byte cũ ngoài đoạn hợp lệ không được đọc ở lần sau. |
| [72](../src/server/network/io.c#L72) | Lần này đã bóc một khung nên frames_processed chuyển từ 0 thành 1. |
| [73](../src/server/network/io.c#L73) | Tăng bộ đếm chung để báo cáo DIAG. Đây là số khung được bóc, có thể bao gồm lệnh bị luật cờ từ chối sau đó. |
| [74](../src/server/network/io.c#L74) | Cập nhật thời điểm hoạt động phục vụ kiểm tra khung chờ quá lâu. |
| [76](../src/server/network/io.c#L76) | Từ đây dữ liệu được chuyển sang nghĩa của trò chơi. |
| [77](../src/server/network/io.c#L77) | Đưa bản sao payload và 13 byte cho bộ điều phối. Không chuyển 17 vì header đã được loại. MOVE hợp lệ có thể chỉ vừa được đưa vào hàng DB. |
| [79](../src/server/network/io.c#L79) | Nhắc rằng bộ xử lý có thể làm đóng kết nối khi nó định xếp phản hồi. |
| [80](../src/server/network/io.c#L80) | Kiểm tra lại fd sau lời gọi. Không dựa vào kết quả kiểm tra cũ ở dòng 43. |
| [81](../src/server/network/io.c#L81) | Nếu fd âm, không quay lại đọc vùng của phiên đã dọn. |
| [83](../src/server/network/io.c#L83) | Quay lại điều kiện dòng 47. Năm byte còn lại đủ mở lần lặp thứ hai nhưng không đủ bóc trọn khung PING. |
| [85](../src/server/network/io.c#L85) | Trả 1 cho bên gọi. Con số này là số khung đã xử lý, khác 13 byte payload, 17 byte đã lấy và 5 byte còn dư. |

Các dòng trống tách nhóm. Dấu `}` kết thúc nhánh hoặc vòng theo mức thụt lề. Dòng 86 kết thúc định nghĩa hàm.

</details>

**Đáp số để tự kiểm tra.** Lần đầu vào dòng 55 có `(22,13,17,0)`. Ngay sau dòng 72 là `(5,13,17,1)`. Lần thứ hai vào dòng 55 là `(5,0,0,1)`, hàm thoát ở dòng 85. Tám byte còn thiếu của PING có thể tới trong một lần đọc tiếp theo hoặc nhiều lần nhỏ hơn.

### Bài tập tính độ dài

**Tự làm.** Với `MOVE\t27\t10\t14\t0\n`, hãy đoán header rồi kiểm lại. Tên lệnh 4 byte, bốn TAB, các số dài 2 + 2 + 2 + 1 byte, LF 1 byte. N = 16, header `00 00 00 10`, cả khung 20 byte.

<a id="caro-phan-4" name="caro-phan-4"></a>

## 4. Vì sao một server phục vụ được nhiều người

### Mỗi lượt của poll

Hãy mở [`server_run()`](../src/server/network/event_loop.c#L136-L172) và nói lần lượt theo thứ tự dòng 141–167. **Chuẩn bị mảng, chờ, kiểm tra thời hạn, nhận kết nối, lấy kết quả DB, xử lý client, kiểm tra ván mất kết nối.** Trong đó `poll` chỉ báo khả năng thực hiện I/O. Nó không phân tích lệnh và không tự lấy dữ liệu ra khỏi socket. Xem [poll(2)](https://man7.org/linux/man-pages/man2/poll.2.html).

Ví dụ giả định server đang dùng hai slot không liền nhau. Giá trị fd và chỉ số dưới đây chỉ phục vụ minh họa.

| p | fd | client_map[p] | events yêu cầu | Nếu có revents |
|---:|---:|---:|---|---|
| 0 | 5 | −1 | POLLIN | Gọi accept trên listener |
| 1 | 3 | −2 | POLLIN | Rút byte báo rồi lấy kết quả DB |
| 2 | 8 | 0 | POLLIN | Đọc dữ liệu của A trong clients[0] |
| 3 | 12 | 7 | POLLIN và POLLOUT | Đọc hoặc gửi phần còn thiếu cho B trong clients[7] |

Nếu `poll` trả 2, có hai mục báo sự kiện. Một mục có thể đồng thời có nhiều bit. Khi đọc xong, code kiểm tra lại fd trước khi ghi vì đường đọc có thể vừa ngắt phiên. Xem [`prepare_poll()`](../src/server/network/event_loop.c#L20-L58) và [`process_client_events()`](../src/server/network/event_loop.c#L94-L133). Mảng đủ 66 descriptor. Khi có 20 client, danh sách hoạt động bình thường là 22 mục. Số fd toàn tiến trình còn tính cả các tệp và đầu pipe khác.

### Quyết định sau mỗi lần I/O

| Quan sát | Server xử lý | Lý do |
|---|---|---|
| `accept` thành công | Giữ listener, đặt fd mới non-blocking, tìm slot | Đọc dữ liệu của người chơi trên fd riêng |
| `recv > 0` | Cộng n vào rx_len, tăng số byte trong lượt | Tránh ghi đè phần khung còn thiếu |
| `recv == 0` khi yêu cầu đọc khác 0 | Đóng phiên theo đường EOF | Phía kia đã kết thúc chiều gửi. Caro chọn đóng cả phiên |
| `EAGAIN` hoặc `EWOULDBLOCK` | Nhường lượt và giữ trạng thái | Tạm thời chưa thể đọc hoặc ghi thêm |
| `EINTR` | Thử lại hoặc quay về đầu vòng | Lời gọi bị ngắt do tín hiệu |
| `POLLHUP` | Đi qua đường đọc để kiểm tra EOF | Có thể vẫn còn dữ liệu trong socket |
| `POLLERR` hoặc `POLLNVAL` | Gọi đường ngắt client | Server coi socket lỗi hoặc không hợp lệ |
| `send > 0` | Tăng tx_offset đúng theo số byte thực | Có thể chỉ mới chuyển một phần dữ liệu cho kernel |
| TX vẫn tràn sau khi dồn | Ghi TX_OVERFLOW và loại phiên đó | Giữ bộ nhớ hữu hạn khi một bên đọc chậm |

Đối chiếu [`server_handle_client_read()`](../src/server/network/io.c#L89-L141), [`server_handle_client_write()`](../src/server/network/io.c#L144-L195), [recv(2)](https://man7.org/linux/man-pages/man2/recv.2.html) và [send(2)](https://man7.org/linux/man-pages/man2/send.2.html). Trên đường EOF của bản này, nếu đã nhận một phần dữ liệu rồi `recv` tiếp gặp 0 trong cùng vòng, hàm có thể thoát trước khi gọi bộ xử lý RX. Đây là một giới hạn khi cần xử lý nốt lệnh trước lúc peer đóng chiều gửi.

### Ví dụ gửi thiếu một phần

B cần nhận `MOVE_BROADCAST` dài 27 byte. [`server_queue_send()`](../src/server/network/io.c#L6-L37) chép khung vào TX. Lượt đầu `send` trả 10, ta có `tx_len = 27`, `tx_offset = 10` và còn 17 byte. Lượt sau gặp `EAGAIN` thì hai số không thay đổi. Khi có thể ghi, con trỏ bắt đầu ở `tx_buf + 10` và chỉ xin ghi tiếp 17 byte. Gửi đủ thì cả hai về 0. Nếu gửi lại từ đầu, B sẽ nhận trùng 10 byte và mất ranh giới khung.

- `POLLOUT` chỉ bật khi `tx_len > tx_offset`. Phần lớn thời gian socket rảnh có thể ghi được, theo dõi ghi vô điều kiện sẽ đánh thức vòng lặp liên tục.
- Dòng 177 của [`server_handle_client_write()`](../src/server/network/io.c#L144-L195) nhường lượt ngay sau một lần gửi dương còn dang dở. Dấu `while` bên ngoài chưa đủ để kết luận hàm cứ gửi đến hết.
- Bản client ở [`client_send_msg()`](../src/client/net.c#L56-L97) dùng vòng gửi đủ trên socket chặn. Đây là lý do vẫn có khả năng client đứng chờ nếu bên kia không đọc. Đừng mô tả toàn hệ thống là bất đồng bộ tuyệt đối.

### Chống một kết nối chiếm hết lượt

[`include/server.h:43–53`](../include/server.h#L43-L53) đặt hạn mức đọc **32 KiB** và xử lý **16 khung** mỗi lượt của một client. Hãy tưởng tượng 17 PING ngắn đã nằm trong RX. Sau 16 khung còn một khung hoàn chỉnh. [`server_client_has_pending_frame()`](../src/server/network/event_loop.c#L6-L17) nhận thấy có việc trong RAM, [`prepare_poll()`](../src/server/network/event_loop.c#L20-L58) đặt thời gian chờ bằng 0. [`process_client_events()`](../src/server/network/event_loop.c#L94-L133) có vòng thứ hai cho những client chưa được xử lý đọc ở lượt này. Vì vậy, ngay cả khi không có byte mới từ kernel thì khung thứ 17 vẫn có cơ hội được xử lý.

| Đồng hồ | Khi nào dùng | Cần nhớ |
|---|---|---|
| 100 ms hoặc 0 | Vòng server | Chờ bình thường hoặc kiểm tra ngay khi RX có việc |
| 40 ms hoặc 100 ms | TUI hoặc CLI trên Linux | Chờ stdin và socket ở [`src/client/interactive.c:145–174`](../src/client/interactive.c#L145-L174) |
| Lớn hơn 10 giây | Có RX dở, tính từ last_active_ts | [`check_timeouts_and_diagnostics()`](../src/server/network/event_loop.c#L61-L91) không đặt giới hạn tuyệt đối từ byte đầu, hoạt động mới có thể dời mốc |
| 30 giây mặc định | Lời mời | [`challenge_check_timeouts()`](../src/server/lobby/challenge.c#L166-L193) dùng hạn theo mili giây, có thể thay qua CARO_INVITE_TIMEOUT |
| 3 giây | Mất kết nối trong ván | [`game_manager_handle_disconnect()`](../src/server/game/match_end.c#L78-L98) dùng đồng hồ đơn điệu từ khi ứng dụng phát hiện ngắt |
| 30 giây sau 5 lần sai | Giới hạn đăng nhập | [`login_result()`](../src/server/lobby/account_results.c#L60-L126) áp dụng theo tên trong bảng nhớ của server |

**Ước lượng bộ nhớ.** Mỗi phiên có hai mảng 65536 byte. Tổng phần RX và TX riêng trong bảng tĩnh là `64 × 2 × 65536 = 8388608` byte, tức **8 MiB**. Đây chưa gồm bàn cờ, hàng DB, stack, socket buffer của kernel và phần khác. Vị trí `static server_t g_server` trong [`src/server/main.c:10`](../src/server/main.c#L10) giúp tránh đưa cấu trúc lớn này lên stack của main.

<a id="caro-phan-5" name="caro-phan-5"></a>

## 5. Từ điển 30 lệnh và 19 mã lỗi

Các cột dưới đây mô tả dạng dữ liệu dự án **thường phát ra**. Mỗi khoảng cách giữa các trường trong cột thứ ba biểu thị một TAB. Mỗi dòng trên dây có LF cuối và được bọc bởi header độ dài riêng. Dấu ngoặc vuông mô tả phần tùy chọn, dấu ba chấm biểu thị phần lặp. Không gửi dấu ngoặc. C là client và S là server. So với [`src/common/protocol.c:14–46`](../src/common/protocol.c#L14-L46) và [`protocol_parse_msg()`](../src/common/decode.c#L173-L369).

| Tên lệnh | Chiều thông thường | Trường sau tên lệnh | Khi nào dùng | Hàm cần mở |
|---|---|---|---|---|
| `PING` | C → S | `echo` | Kiểm tra vòng ứng dụng, có thể dùng trước đăng nhập | [`protocol_create_ping()`](../src/common/encode.c#L31-L41) |
| `PONG` | S → C | `echo` | Phản chiếu trường echo. Đây là lệnh Caro chạy trên TCP | [`protocol_create_pong()`](../src/common/encode.c#L44-L54) |
| `ERR` | S → C | `[ref] code reason` | Thông báo lỗi ba hoặc bốn trường tính cả tên lệnh | [`server_send_err_ref()`](../src/server/responses.c#L21-L34) |
| `REGISTER` | C → S | `rid user password` | Tạo tài khoản, chưa tự đăng nhập | [`account_request()`](../src/server/commands.c#L8-L35) |
| `LOGIN` | C → S | `rid user password` | Xác thực và gắn danh tính với kết nối | [`login_result()`](../src/server/lobby/account_results.c#L60-L126) |
| `OK` | S → C | `rid [extra…]` | Đăng ký trả ID và tên. Đăng nhập trả ID, điểm, thắng, hòa, thua. Tạo lời mời chỉ cần rid | [`server_send_ok()`](../src/server/responses.c#L37-L49) |
| `GET_ONLINE` | C → S | `rid` | Yêu cầu danh sách phiên | [`server_send_online_list()`](../src/server/lobby/presence.c#L57-L59) |
| `ONLINE_LIST` | S → C | `rid count name:state…` | Trả yêu cầu hoặc tự phát với rid 0. Khách IDLE, rảnh LOBBY, chờ BUSY, trong trận IN_GAME | [`send_presence()`](../src/server/lobby/presence.c#L6-L54) |
| `CHALLENGE` | C → S | `rid target` | Mời người có tên target đang ở sảnh | [`challenge_create()`](../src/server/lobby/challenge.c#L7-L89) |
| `CHALLENGE_REQ` | S → C | `iid challenger_uid challenger_name` | Gửi tới người được mời | [`challenge_create()`](../src/server/lobby/challenge.c#L7-L89) |
| `CHALLENGE_RESP` | C → S | `iid decision` | 1 đồng ý hoặc 0 từ chối. Server cũng hiểu ACCEPT hoặc DECLINE | [`challenge_respond()`](../src/server/lobby/challenge.c#L92-L150) |
| `CHALLENGE_END` | S → C | `iid EXPIRED/CANCELLED` | Báo cho người nhận khi hết hạn hoặc người mời rời mạng | [`release_recipient()`](../src/server/lobby/challenge.c#L153-L163) |
| `GAME_START` | S → C | `gid my_stone opponent` | Cùng mã ván, hai góc nhìn. Người mời là X | [`game_created()`](../src/server/game/match_start.c#L87-L164) |
| `CLOCK` | S → C | `gid x_ms o_ms active` | Quỹ còn lại của X và O tính bằng ms. Bên đang chạy là X hoặc O, dấu trừ khi tạm dừng | [`publish()`](../src/server/game/match_clock.c) |
| `MOVE` | C → S | `gid seq row col` | Yêu cầu đi quân. Server suy người chơi từ phiên | [`game_manager_handle_move()`](../src/server/game/match_move.c#L6-L84) |
| `MOVE_ACK` | S → C | `gid seq row col` | Xác nhận với người vừa đánh sau khi lưu | [`move_recorded()`](../src/server/game/match_move.c#L87-L152) |
| `MOVE_BROADCAST` | S → C | `gid seq row col` | Cập nhật cho đối thủ duy nhất | [`move_recorded()`](../src/server/game/match_move.c#L87-L152) |
| `RESIGN` | C → S | `gid` | Xin đầu hàng. Có thể chờ xử lý xong nước đang ghi | [`match_control()`](../src/server/commands.c#L38-L89) |
| `OFFER_DRAW` | C → S → C | `gid` | Server chuyển đề nghị hòa sang phiên kia | [`match_control()`](../src/server/commands.c#L38-L89) |
| `DRAW_RESP` | C → S, có thể S → C | `gid decision` | Chấp nhận thì xử lý kết thúc. Từ chối thì chuyển 0 cho đối thủ | [`match_control()`](../src/server/commands.c#L38-L89) |
| `GAME_OVER` | S → C | `gid outcome winner reason` | Kết quả, tên người thắng hoặc NONE và nguyên nhân | [`game_settled()`](../src/server/game/match_end.c#L142-L213) |
| `GET_LEADERBOARD` | C → S | `rid [limit [offset]]` | Trang mặc định 10 hàng từ vị trí 0 | [`parse_ranking_request()`](../src/common/decode.c#L71-L91) |
| `LEADERBOARD_HDR` | S → C | `rid total offset count` | Mở trang. total là tổng toàn bảng, count là số hàng trong trang | [`protocol_create_leaderboard_hdr()`](../src/common/encode.c#L70-L80) |
| `LEADERBOARD_ROW` | S → C | `rid rank name points wins draws losses` | Một người trong bảng | [`protocol_create_leaderboard_row()`](../src/common/encode.c#L83-L98) |
| `LEADERBOARD_END` | S → C | `rid count` | Kết thúc trang kể cả khi count bằng 0 | [`protocol_create_leaderboard_end()`](../src/common/encode.c#L101-L109) |
| `GET_GAME_LOG` | C → S | `rid gid` | Xem ván theo ID dương | [`client_query()`](../src/client/commands/queries.c#L59-L105) |
| `GAME_LOG_HDR` | S → C | `rid gid X_name O_name status outcome winner reason n` | Mở lịch sử gồm n nước. Trường chưa có có thể là NONE | [`protocol_create_game_log_hdr()`](../src/common/encode.c#L112-L135) |
| `GAME_LOG_MOVE` | S → C | `rid gid seq stone name row col created_at` | Một nước theo thứ tự. Dấu cách trong ngày giờ thuộc cùng một trường | [`protocol_create_game_log_move()`](../src/common/encode.c#L138-L157) |
| `GAME_LOG_END` | S → C | `rid gid n` | Kết thúc lịch sử. rid = 0 dùng cho lịch sử tự gửi sau ván | [`protocol_create_game_log_end()`](../src/common/encode.c#L160-L170) |
| `STATS_UPDATE` | S → C | `uid points wins draws losses` | Số liệu mới cho đúng tài khoản | [`server_send_stats_update()`](../src/server/game/match_end.c#L128-L139) |

### Đồng hồ thay đổi luồng TCP ra sao?

Server dùng [`clock_poll_timeout`](../src/server/game/match_clock.c) để chọn thời gian chờ nhỏ hơn giữa hạn gần nhất và giới hạn của vòng lặp. Mỗi lần `poll` thức dậy, server xét hết giờ trước khi nhận thêm nước đi. `--time 15` cấp 15 giây cho mỗi người trong cả ván. Các số trên dây tính bằng mili giây.

Ví dụ giả định ván 12 bắt đầu với `CLOCK\t12\t15000\t15000\tX\n`. X suy nghĩ 3 giây rồi bấm H8. Khi đã xếp yêu cầu ghi vào hàng đợi, server phát `CLOCK\t12\t12000\t15000\t-\n`. Ghi thành công dẫn đến ACK cho X, BROADCAST cho O và bản tin với cờ O nếu ván còn chơi. Nếu ghi lỗi, bàn và lượt không đổi, đồng hồ X chạy lại. Khi mất kết nối trước hạn, đồng hồ dừng để có thể áp dụng đúng quy tắc 3 giây.

**Thầy có thể hỏi** nếu sửa giờ máy client thì có kéo dài lượt không? Máy khách chỉ [ước tính thời gian để vẽ](../src/client/clock.c). Server tự đo bằng đồng hồ đơn điệu, quyết định `TIMEOUT` và lưu kết quả trước khi gửi `GAME_OVER`. Xem [bài thử khóa SQLite và 10 ván hết giờ](../tests/test_clock.py) và [cách demo](clock_mouse.md).

### Những con số dễ nhầm nhất

| Tên | Ai đặt | Sống bao lâu | Tình huống thực tế |
|---|---|---|---|
| `fd` | Hệ điều hành | Trong tiến trình đến khi đóng, có thể tái sử dụng | Hai người chơi cùng server có fd riêng |
| `idx`, `generation` | Server | Một vị trí và một lần sử dụng vị trí đó | Worker trả kết quả cho slot 4 thế hệ 2 sau khi nó đã đổi sang 4 thì bỏ |
| `uid` | DB | Qua nhiều lần đăng nhập | Tài khoản Nam giữ ID 1 dù lần sau dùng socket khác |
| `rid` | Bộ đếm phía client | Một yêu cầu trên kết nối | A và B có thể cùng dùng 1001 vì ở hai phiên. ID 0 thường dành cho server tự đẩy dữ liệu |
| `iid` | Server | Một lời mời còn hiệu lực | A mời với rid 1003, B trả lời bằng iid 1 |
| `gid` | SQLite khi tạo games | Cả ván và lịch sử | Hai bên nhận cùng gid dù một cầm X, một cầm O |
| `seq` | Trạng thái lượt của ván | Mỗi nước được chấp nhận tăng 1 | X đi 1, O đi 2, X đi 3. Hai người dùng chung chuỗi số |
| Số thứ tự TCP | TCP của hai hệ điều hành | Từng chiều của từng kết nối | Theo dõi vị trí trong luồng byte. Không thể dùng thay cho seq của ván |

Xem [`include/protocol.h:160–186`](../include/protocol.h#L160-L186), [`include/session.h:21–57`](../include/session.h#L21-L57). Tên trường C `msg.request_id` đôi khi chứa mã lời mời. Phải nhìn lệnh để hiểu ý nghĩa. Một lỗi `ERR` có thể tham chiếu rid, iid hoặc gid.

### Bảng xử lý lỗi cho phần hỏi đáp

| Mã | Ý nghĩa trong dự án | Ví dụ cần giải thích |
|---:|---|---|
| 100 | Lỗi định dạng | Payload không tách được. Lỗi header ở tầng khung có thể làm đóng socket ngay |
| 101 | Lệnh chưa xử lý | Parser nhận được tên lạ, vào default của switch server |
| 102 | Tham số sai | MOVE có tọa độ 15 bị chặn ở parser trước khi đến luật cờ |
| 103 | Payload quá lớn | Có định nghĩa trong enum. Đường mạng hiện đóng phiên nếu N > 4096, không hứa gửi ERR 103 |
| 200 | Chưa có quyền | Yêu cầu xếp hạng hoặc mời đối thủ trước đăng nhập |
| 201 | Xác thực thất bại | Không khớp thông tin hoặc tên đang tạm bị khóa |
| 202 | Tên đã tồn tại | REGISTER trùng tài khoản |
| 203 | Tài khoản đang hoạt động | Một phiên khác đã đăng nhập cùng tài khoản |
| 300 | Không tìm thấy người | Tên đích không có trong các phiên đang kết nối |
| 301 | Bận hoặc không thể ghép | Đối thủ bận, từ chối hoặc rời khi có lời mời |
| 302 | Hết thời gian mời | Bên gửi nhận lỗi tham chiếu yêu cầu ban đầu |
| 303 | Mã mời không hợp lệ | Lời mời không còn hoạt động hoặc người trả lời không phải người nhận |
| 400 | Không thể thao tác trong ván | Sai trận, trận đã chốt hoặc đối phương ngắt và đang chờ kết quả |
| 401 | Sai lượt | O đòi đi khi mới khởi tạo, trước lượt X |
| 402 | Ô không hợp lệ | Ô đã có quân khi đi đúng lượt và đúng seq |
| 403 | Sai thứ tự | Đúng người được đi nhưng seq không bằng expected_seq |
| 404 | Không thấy ván | GET_GAME_LOG yêu cầu mã không có trong SQLite |
| 500 | Lỗi nội bộ | Hàng yêu cầu DB hết chỗ hoặc không còn slot mời |
| 501 | Lỗi hoặc thao tác DB chưa xong | Ghi nước đi thất bại hoặc nước trước đang chờ lưu |

Nguồn đối chiếu nằm ở [`include/protocol.h:39–65`](../include/protocol.h#L39-L65), [`src/server/commands.c:97–115`](../src/server/commands.c#L97-L115), [`src/server/network/io.c:55–63`](../src/server/network/io.c#L55-L63) và [`src/server/game/match_move.c:11–57`](../src/server/game/match_move.c#L11-L57). Đây là mã riêng của Caro. Đừng dùng nghĩa HTTP để giải thích 401, 403, 404.

**Tình huống phân loại lỗi.** Nếu một lệnh sai cả lượt và seq, trong một trận đang hoạt động bình thường, server kiểm tra lượt trước nên trả 401. Nếu hàng đã là 15 thì parser có thể trả 102 trước cả bước kiểm lượt. Khi thử bằng giao diện, client thường chặn sớm, vì thế một cảnh báo cục bộ không chứng minh đã nhận khung ERR từ mạng.

<a id="caro-phan-6" name="caro-phan-6"></a>

## 6. Theo dõi một ván thật từ H8 đến SQLite

### Cách lấy dữ liệu

**Ghi chú về phiên bản.** Bản ghi thực nghiệm dưới đây được thu trước khi nhóm thêm `CLOCK`. Khi chạy bản hiện tại, mỗi bên nhận thêm `CLOCK` sau `GAME_START`, khi dừng giờ để ghi nước và khi tiếp tục. Độ dài từng khung `MOVE`, `MOVE_ACK` và `MOVE_BROADCAST` vẫn giữ nguyên.

Thí nghiệm dùng server C của image `caro-it4062:tui` trong một container riêng, dùng DB trống `study.db` và hai client kiểm thử bằng socket Python trên `127.0.0.1:18788`. Dưới đây là **byte ứng dụng đọc từ TCP**. Bản ghi không phân tích số segment IP/TCP. Client kiểm thử chủ động tạo payload theo mẫu của chương trình, còn thao tác chuột của client C được kiểm tra riêng ở mục 9.

1. Gửi riêng hai byte đầu của header `PING`. Trong cửa sổ quan sát 180 ms chưa có phản hồi. Gửi phần còn lại thì đọc được `PONG abc`.
2. Ghi liền hai khung `PING x` và `PING y` bằng một lần `sendall`. Đọc được hai PONG đúng thứ tự. Không suy ra rằng server chỉ gọi `recv` một lần.
3. Tạo hai tài khoản mẫu rồi đăng nhập, mời, đi H8 và H9, đồng ý hòa và hỏi bảng xếp hạng. Kết quả và nước đi được truy vấn trên cùng file SQLite trước khi container tự dọn.

### Mở ba nơi khi trình bày nước đầu

| Bước | Vị trí cụ thể | Dữ liệu thay đổi và điều còn phải chờ |
|---:|---|---|
| 1 | [`src/client/tui/tui_draw.c:133–138`](../src/client/tui/tui_draw.c#L133-L138), [`src/client/tui/tui.c:240–257`](../src/client/tui/tui.c#L240-L257) | Lấy điểm bấm trừ gốc bàn. Nếu x tương đối là 22, y là 7 thì cột `22 / 3 = 7` theo phép chia nguyên. Hàng 7, cột 7 là H8 |
| 2 | [`src/client/tui/tui.c:171–184`](../src/client/tui/tui.c#L171-L184), [`src/client/commands/match_commands.c:9–54`](../src/client/commands/match_commands.c#L9-L54) | `place` gọi `client_move` với chuỗi `7 7`. Khi CLI gõ H8, [`client_parse_coordinates()`](../src/client/board.c#L129-L186) cũng cho cùng kết quả |
| 3 | [`src/client/net.c:56–96`](../src/client/net.c#L56-L96), [`src/common/frame.c:6–45`](../src/common/frame.c#L6-L45) | Ghép MOVE thành 17 byte ở ván 1. Client đặt `move_pending=true`, chưa vẽ X |
| 4 | [`src/server/network/event_loop.c:113–120`](../src/server/network/event_loop.c#L113-L120), [`src/server/network/io.c:89–140`](../src/server/network/io.c#L89-L140) | POLLIN làm server đọc byte vào RX của A. B không bị dùng chung bộ đệm |
| 5 | [`src/server/network/io.c:40–85`](../src/server/network/io.c#L40-L85), [`src/common/decode.c:23–43`](../src/common/decode.c#L23-L43) | Bóc N và 4 + N, lấy `game_id=1, seq=1, row=7, col=7` |
| 6 | [`src/server/commands.c:162–163`](../src/server/commands.c#L162-L163), [`src/server/game/match_move.c:6–63`](../src/server/game/match_move.c#L6-L63) | Kiểm tra ván, trạng thái chờ, danh tính, lượt, seq và ô. Ghi `slot->pending_move=true` |
| 7 | [`src/server/game/match_move.c:65–83`](../src/server/game/match_move.c#L65-L83), [`src/server/db/db_queue.c:29–34`](../src/server/db/db_queue.c#L29-L34) | Chép công việc DB_REQ_RECORD_MOVE vào hàng đợi. Vòng mạng có thể quay sang người khác |
| 8 | [`src/server/db/db_jobs.c:91–97`](../src/server/db/db_jobs.c#L91-L97), [`src/storage/games.c:52–110`](../src/storage/games.c#L52-L110) | Worker ghi dòng `(1,1,X,7,7)` vào moves. Nếu thất bại thì đi theo nhánh 501 |
| 9 | [`src/server/db/db_queue.c:73–78`](../src/server/db/db_queue.c#L73-L78), [`src/server/db/db_queue.c:93–128`](../src/server/db/db_queue.c#L93-L128) | Worker xếp phản hồi và báo pipe. Luồng chính đọc batch rồi gọi `move_recorded` |
| 10 | [`src/server/game/match_move.c:100–120`](../src/server/game/match_move.c#L100-L120), [`src/server/game/game.c:123–148`](../src/server/game/game.c#L123-L148) | Nếu đã ghi thành công thì server mới đặt X, đếm 1 nước, chờ seq 2, chuyển lượt O trong ví dụ này |
| 11 | [`server_send_payload_str()`](../src/server/responses.c#L6-L13), [`server_handle_client_write()`](../src/server/network/io.c#L144-L195) | Hai TX riêng. ACK cho Nam, BROADCAST cho Hưng. Không có đảm bảo màn hình nào vẽ xong trước |
| 12 | [`src/client/events/match_events.c:72–103`](../src/client/events/match_events.c#L72-L103), [`src/client/interactive.c:162–174`](../src/client/interactive.c#L162-L174) | Hai client cùng ghi X ở H8. Nam bỏ cờ chờ, Hưng thấy đến lượt mình. Vòng TUI vẽ lại |

**Điểm dừng để hỏi ngược chính mình.** Ở bước 7, DB có chắc đã ghi chưa? Chưa. Ở bước 10, A có chắc đã nhận kết quả chưa? Cũng chưa. Nếu được yêu cầu sửa tình huống đứt kết nối sau khi DB đã lưu, cần nghĩ đến cơ chế lấy lại trạng thái theo gid và seq. Hiện dự án không có giao thức nối lại ván.

### Một bản ghi đầy đủ để đọc như khi chấm bài

Đọc `A>S` là A gửi cho server, `S>B` là server gửi cho B. Dấu `|` trong khối chữ thay cho TAB. Các dòng hex ngay sau MOVE và hai phản hồi giữ đúng các byte trong khung. Mật khẩu mẫu đã được thay bằng ký hiệu. Ba dòng cuối là kết quả SQL, không phải dữ liệu mạng. Thứ tự giữa A và B phản ánh lúc chương trình thử đọc từng socket, không phải một đồng hồ chung của hai kết nối.

<details>
<summary>Mở nhật ký hai client và dữ liệu hex</summary>

```text
No reply in 180 ms after 2 header bytes
S>A PONG | abc
S>A PONG | x
S>A PONG | y
A>S REGISTER | 1001 | nam | <mat_khau_mau>
S>A OK | 1001 | 1 | nam
A>S LOGIN | 1002 | nam | <mat_khau_mau>
S>A OK | 1002 | 1 | 0 | 0 | 0 | 0
S>A ONLINE_LIST | 0 | 1 | nam:LOBBY
B>S REGISTER | 1001 | hung | <mat_khau_mau>
S>B OK | 1001 | 2 | hung
B>S LOGIN | 1002 | hung | <mat_khau_mau>
S>B OK | 1002 | 2 | 0 | 0 | 0 | 0
S>B ONLINE_LIST | 0 | 2 | nam:LOBBY | hung:LOBBY
A>S CHALLENGE | 1003 | hung
S>A ONLINE_LIST | 0 | 2 | nam:LOBBY | Guest_1:IDLE
S>A ONLINE_LIST | 0 | 2 | nam:LOBBY | hung:LOBBY
S>A OK | 1003
S>B CHALLENGE_REQ | 1 | 1 | nam
B>S CHALLENGE_RESP | 1 | 1
S>A ONLINE_LIST | 0 | 2 | nam:BUSY | hung:BUSY
S>A GAME_START | 1 | X | hung
S>B ONLINE_LIST | 0 | 2 | nam:BUSY | hung:BUSY
S>B GAME_START | 1 | O | nam
A>S MOVE | 1 | 1 | 7 | 7
00 00 00 0d 4d 4f 56 45 09 31 09 31 09 37 09 37 0a
S>A MOVE_ACK | 1 | 1 | 7 | 7
00 00 00 11 4d 4f 56 45 5f 41 43 4b 09 31 09 31 09 37 09 37 0a
S>B MOVE_BROADCAST | 1 | 1 | 7 | 7
00 00 00 17 4d 4f 56 45 5f 42 52 4f 41 44 43 41 53 54 09 31 09 31 09 37 09 37 0a
B>S MOVE | 1 | 2 | 8 | 7
00 00 00 0d 4d 4f 56 45 09 31 09 32 09 38 09 37 0a
S>B MOVE_ACK | 1 | 2 | 8 | 7
00 00 00 11 4d 4f 56 45 5f 41 43 4b 09 31 09 32 09 38 09 37 0a
S>A MOVE_BROADCAST | 1 | 2 | 8 | 7
00 00 00 17 4d 4f 56 45 5f 42 52 4f 41 44 43 41 53 54 09 31 09 32 09 38 09 37 0a
A>S OFFER_DRAW | 1
S>B OFFER_DRAW | 1
B>S DRAW_RESP | 1 | 1
S>A GAME_OVER | 1 | DRAW | NONE | MUTUAL_AGREEMENT
S>A STATS_UPDATE | 1 | 1 | 0 | 1 | 0
S>A GAME_LOG_HDR | 0 | 1 | nam | hung | FINISHED | DRAW | NONE | MUTUAL_AGREEMENT | 2
S>A GAME_LOG_MOVE | 0 | 1 | 1 | X | nam | 7 | 7 | 2026-12-21 05:05:24
S>A GAME_LOG_MOVE | 0 | 1 | 2 | O | hung | 8 | 7 | 2026-12-21 05:05:24
S>A GAME_LOG_END | 0 | 1 | 2
S>A ONLINE_LIST | 0 | 2 | nam:LOBBY | hung:LOBBY
S>B GAME_OVER | 1 | DRAW | NONE | MUTUAL_AGREEMENT
S>B STATS_UPDATE | 2 | 1 | 0 | 1 | 0
S>B GAME_LOG_HDR | 0 | 1 | nam | hung | FINISHED | DRAW | NONE | MUTUAL_AGREEMENT | 2
S>B GAME_LOG_MOVE | 0 | 1 | 1 | X | nam | 7 | 7 | 2026-12-21 05:05:24
S>B GAME_LOG_MOVE | 0 | 1 | 2 | O | hung | 8 | 7 | 2026-12-21 05:05:24
S>B GAME_LOG_END | 0 | 1 | 2
S>B ONLINE_LIST | 0 | 2 | nam:LOBBY | hung:LOBBY
A>S GET_LEADERBOARD | 1004 | 10 | 0
S>A LEADERBOARD_HDR | 1004 | 2 | 0 | 2
S>A LEADERBOARD_ROW | 1004 | 1 | hung | 1 | 0 | 1 | 0
S>A LEADERBOARD_ROW | 1004 | 2 | nam | 1 | 0 | 1 | 0
S>A LEADERBOARD_END | 1004 | 2
[(1, 1, 'X', 7, 7), (1, 2, 'O', 8, 7)]
[(1, 'FINISHED', 'DRAW', 'MUTUAL_AGREEMENT', None)]
[('nam', 1, 1), ('hung', 1, 1)]
```

</details>

### Bốn điều có thể chứng minh từ nhật ký

- A nhận `OK | 1003` cho việc tạo lời mời. B nhận `CHALLENGE_REQ | 1 | 1 | nam` rồi trả `CHALLENGE_RESP | 1 | 1`. Hai số 1 trong câu trả lời là mã mời và quyết định. Ván chỉ có mã sau khi SQLite tạo xong.
- A có thể đọc `ONLINE_LIST` trước phản hồi mình đang chờ vì server đẩy sự kiện lên cùng socket. Nếu client mặc định phản hồi tiếp theo luôn thuộc lệnh vừa gửi, giao diện sẽ diễn giải sai.
- `GAME_LOG_HDR` sau trận có rid 0, còn `LEADERBOARD_HDR` khi hỏi chủ động có rid 1004. Dòng lịch sử có dấu cách trong timestamp vẫn là một khối trường vì dấu tách là TAB.
- SQLite lưu đúng hai nước. Hai tài khoản cùng 1 điểm và 1 hòa. `hung` đứng trước `nam` do bằng điểm và bằng số thắng nên dùng tên tăng dần, xem [`src/storage/queries.c:69–73`](../src/storage/queries.c#L69-L73).

```sql
SELECT game_id, seq, stone, row, col FROM moves ORDER BY game_id, seq;
SELECT id, status, outcome, reason, winner_id FROM games ORDER BY id;
SELECT username, points, draws FROM users ORDER BY id;
```

| Truy vấn trên DB mẫu | Kết quả |
|---|---|
| moves | `(1,1,X,7,7)` và `(1,2,O,8,7)` |
| games | `(1,FINISHED,DRAW,MUTUAL_AGREEMENT,NULL)` |
| users | `(nam,1,1)` và `(hung,1,1)` |

Với DB đã có người chơi, tên đăng ký có thể trùng và các ID sẽ khác. Khi demo, dùng mã thực tế ở góc bàn hoặc log server.

<a id="caro-phan-7" name="caro-phan-7"></a>

## 7. Quản lý phiên, lời mời và sự cố mạng

### Máy trạng thái phía server

```text
DISCONNECTED
    │ accept
    ▼
UNAUTHENTICATED ── REGISTER / OK ──> vẫn chưa đăng nhập
    │ LOGIN thành công
    ▼
IN_LOBBY <────────── từ chối, hủy, hết hạn ──────────┐
    │ mời hợp lệ                                  │
    └──────────────────> IN_INVITE ────────────────┘
                             │ chấp nhận
                             ▼
                    IN_GAME, gid = 0       đang chờ tạo
                             │ SQLite trả gid
                             ▼
                    IN_GAME, gid > 0       nhận MOVE khi đủ điều kiện
                             │ xác nhận kết thúc
                             ▼
                         IN_LOBBY          với phiên còn sống
```

Mọi trạng thái có socket đều có thể chuyển sang DISCONNECTED. [`include/session.h:9–30`](../include/session.h#L9-L30) và [`src/client/client_internal.h:11–32`](../src/client/client_internal.h#L11-L32) dùng enum riêng cho hai tiến trình. Các giá trị số không nhất thiết giống nhau. Chẳng hạn trạng thái đang chơi của phía server là 5 còn phía client là 3. Hai bên đồng bộ qua thông điệp.

| Tình huống | Người mời thấy | Người nhận thấy | Mã thực thi |
|---|---|---|---|
| Đã tạo lời mời | OK với rid | CHALLENGE_REQ với iid | [`challenge_create()`](../src/server/lobby/challenge.c#L7-L89) |
| Từ chối | ERR 301, trở về sảnh | Client tự gỡ trạng thái khi gửi lời từ chối, server cũng mở khóa | [`challenge_respond()`](../src/server/lobby/challenge.c#L92-L150), [`answer_invite()`](../src/client/commands/commands.c#L92-L115) |
| Hết hạn | ERR 302 với rid | CHALLENGE_END với iid và EXPIRED | [`challenge_check_timeouts()`](../src/server/lobby/challenge.c#L166-L193) |
| Người mời thoát | Socket đã đóng | CHALLENGE_END với CANCELLED | [`challenge_handle_disconnect()`](../src/server/lobby/challenge.c#L196-L221) |
| Người nhận thoát | ERR 301 và được mời tiếp | Socket đã đóng | [`challenge_handle_disconnect()`](../src/server/lobby/challenge.c#L196-L221) |
| Chấp nhận, DB tạo được ván | GAME_START, quân X | GAME_START, quân O | [`game_manager_start()`](../src/server/game/match_start.c#L26-L84), [`game_created()`](../src/server/game/match_start.c#L87-L164) |

### Ba kiểu gián đoạn cần phân biệt

**1. Đang tạo ván.** Slot đã giữ chỗ nhưng chưa có ID ván. Nếu DB trả kết quả sau khi một phiên rời, [`game_created()`](../src/server/game/match_start.c#L87-L164) kiểm tra lại cả hai thế hệ. Khi đã có dòng DB thì gửi yêu cầu hủy `DISCONNECT_PENDING`. Người còn lại về sảnh. Trường hợp này không đi qua thời hạn ba giây của một ván đã hoạt động.

**2. Đang chơi.** Khi server phát hiện mất phiên đầu tiên, [`src/server/game/match_end.c:78–98`](../src/server/game/match_end.c#L78-L98) lưu vị trí và đặt hạn ba giây. [`src/server/game/match_move.c:21–25`](../src/server/game/match_move.c#L21-L25) tạm khóa MOVE. Sau đó có hai khả năng.

- Mất cả hai trong khoảng quy định thì đánh dấu `both_disconnected`. Khi không còn công việc cản trở, [`game_check_disconnects()`](../src/server/game/match_end.c#L101-L125) yêu cầu `ABORTED/BOTH_DISCONNECTED`, không cộng điểm. Có thể nhận quyết định hủy trước khi tròn ba giây nếu cả hai đã rời.
- Nếu chỉ một bên rời, sau hạn người còn lại thắng do `DISCONNECT`. Mốc ba giây tính từ **khi server phát hiện**. Việc rút dây mạng có thể chưa tạo EOF ngay. Chương trình cũng có thể phải đợi một nước đang ghi hoàn tất. Không hứa mọi trường hợp chấm điểm đúng 3,000 giây kể từ lúc mất sóng.

**3. Server dừng đột ngột.** Socket và bàn trong RAM mất theo tiến trình. Khi khởi động với cùng file DB, [`storage_recover_crashed_games()`](../src/storage/connection.c#L128-L159) đổi các dòng ONGOING còn lại sang INTERRUPTED, lý do SERVER_CRASH. Bước này không tự cho người chơi kết nối lại để đi tiếp. Cũng không có ích nếu dùng container tạm và đã xóa luôn DB.

### Thế hệ của slot giải quyết việc gì?

Giả sử A đang ở `clients[4]` với generation 2, gửi LOGIN rồi ngắt trước khi có kết quả. Khi dọn, generation tăng lên 3. Lúc tái sử dụng slot, [`src/server/network/connections.c:72–82`](../src/server/network/connections.c#L72-L82) lưu generation mới bằng 4 rồi xóa vùng nhớ cũ và gán lại. Phản hồi của A còn cặp `(4,2)` nên [`server_client_alive()`](../src/server/network/connections.c#L25-L29) bác bỏ. [`server_apply_client_result()`](../src/server/lobby/account_results.c#L129-L140) nhờ đó không đăng nhập hộ người mới. Các tác vụ ván lại cần xem trạng thái slot ván và từng người, vì một người rời không làm biến mất việc ghi nước đã bắt đầu.

### Bảng, điểm và tài khoản

- **Bàn cờ.** [`game_check_win()`](../src/server/game/game.c#L58-L107) đếm quân cùng màu theo hai chiều của bốn trục đi qua ô vừa thêm. Ví dụ X ở F8, G8, I8, J8, đặt H8 cho `1 + 2 + 2 = 5`. Điều kiện `>= 5` nhận cả chuỗi dài hơn. Mã không đòi hai đầu phải thoáng. [`game_make_move()`](../src/server/game/game.c#L123-L149) kiểm tra thắng trước hòa đầy bàn.
- **Xác thực.** [`account_request()`](../src/server/commands.c#L8-L35) đặt yêu cầu, worker [`login_user()`](../src/server/db/db_jobs.c#L20-L39) lấy thông tin từ SQLite. [`auth_hash_password()`](../src/server/lobby/auth.c#L72-L95) xử lý các byte mật khẩu rồi chuỗi salt ở phía server. [`login_result()`](../src/server/lobby/account_results.c#L60-L126) kiểm tra phiên đăng nhập trùng và cập nhật tài khoản. REGISTER và LOGIN là hai thao tác độc lập.
- **Giới hạn đường truyền.** [`src/client/commands/commands.c:36–42`](../src/client/commands/commands.c#L36-L42) đưa thông tin đăng nhập vào chuỗi trước khi truyền qua TCP thường. Dấu sao TUI chỉ che trên màn hình, hash phía server không bảo vệ dữ liệu đang đi trên mạng. Dùng tài khoản mẫu khi demo. Nếu triển khai thật, cần bảo vệ kênh bằng TLS có xác minh danh tính máy chủ và dùng cơ chế lưu mật khẩu chuyên dụng. Xem [mục tiêu của TLS 1.3](https://www.rfc-editor.org/rfc/rfc8446.html#section-1) và [hướng dẫn lưu mật khẩu của OWASP](https://cheatsheetseries.owasp.org/cheatsheets/Password_Storage_Cheat_Sheet.html).
- **TUI.** [`tui_start()`](../src/client/tui/tui.c#L9-L42) nhận sự kiện terminal bằng ncursesw. [`src/client/tui/tui.h:9–20`](../src/client/tui/tui.h#L9-L20) đặt một ô ba cột, màn tối thiểu 52 × 23. Mã mạng không nhận các tọa độ pixel hay sự kiện chuột. Nó chỉ nhận hai số nguyên đại diện ô cờ.

<a id="caro-phan-8" name="caro-phan-8"></a>

## 8. Khi SQLite chậm, ai còn trả lời được PING?

### Một luồng xử lý mạng và một luồng DB

```text
Luồng chính                         Vùng nhớ chung                    DB worker
   │                            db_req_queue[64]                         │
   ├─ lock, chép req, tăng tail ─────────►│                              │
   ├─ cond_signal, unlock                │── lấy req, tăng head ─────────►│
   │                                      │                     nhả mutex │
   ├─ poll, xử lý PING của C              │                  chạy SQLite  │
   │                             db_resp_queue[64]                        │
   │                                      │◄──────── đặt kết quả ────────┤
   │◄────────────── pipe báo một byte ───────────────────────────────────┤
   ├─ rút byte, lấy batch, nhả mutex      │                              │
   └─ move_recorded, xếp ACK và BROADCAST                                │
```

- **Hàng yêu cầu.** [`server_queue_db_request()`](../src/server/db/db_queue.c#L7-L35) chép cấu trúc vào vị trí tail rồi tăng theo modulo 64. Nếu tail là 63 thì lần tới quay về 0. Count giúp phân biệt rỗng và đầy khi head bằng tail.
- **Chiều đi.** Worker chưa có việc chờ trên condition variable. Vòng `while` ở [`src/server/db/db_queue.c:51–66`](../src/server/db/db_queue.c#L51-L66) kiểm tra lại điều kiện sau khi thức dậy. Nếu yêu cầu dừng nhưng vẫn còn yêu cầu thì worker còn xử lý đến khi hết.
- **Điểm quan trọng.** Dòng 66 nhả khóa hàng đợi. Dòng 70 mới gọi `db_execute`. Nếu giữ khóa hàng đợi trong lúc chờ SQL, luồng mạng muốn thêm công việc có thể bị chặn theo.
- **Chiều về.** Worker ghi kết quả thật vào hàng thứ hai, báo bằng một byte qua [`caro_pipe_notify()`](../src/server/db/db_notify.c#L60-L68). Pipe cho `poll` một fd để theo dõi. Byte chỉ có chức năng đánh thức. [`server_handle_db_responses()`](../src/server/db/db_queue.c#L93-L130) rút các byte và lấy cả lô phản hồi, không giả định một lần read pipe tương ứng một kết quả.
- **Vòng đời bộ nhớ.** Các mảng động của kết quả leaderboard và log được dùng khi dựng khung, rồi [`server_free_db_response_mem()`](../src/server/db/db_queue.c#L38-L44) giải phóng. Hàng TX đã chép byte vào vùng riêng nên không cần giữ con trỏ kết quả.
- **Nếu quá tải.** Hàng yêu cầu đầy có thể trả 500. Hàng phản hồi đầy tại [`src/server/db/db_queue.c:73–86`](../src/server/db/db_queue.c#L73-L86) thì code tăng bộ đếm, ghi log và bỏ phản hồi. Cờ chờ của ván có thể chưa được hạ nếu kết quả bị bỏ. Đây là chỗ cần cải tiến trước khi tăng tải lớn.

### Thí nghiệm đáng trình bày nhất

Mở [`tests/g4/t3_transactions.py:114–150`](../tests/g4/t3_transactions.py#L114-L150). Bài T3-03 cho hai người chơi và một người quan sát cùng kết nối. Đọc code test theo thứ tự dưới đây.

| Dòng | Hành động | Điều người bảo vệ cần chứng minh |
|---|---|---|
| 118–126 | Giữ khóa ghi trong DB thử rồi X gửi nước số 1 tại H8 | Tạo điều kiện ghi không hoàn thành ngay |
| 127–131 | Người quan sát gửi PING. X chờ kết quả. O kiểm tra có nhận BROADCAST không | PONG có thể đi qua luồng chính trong khi worker chờ DB |
| 132–140 | Nhả khóa, kiểm tra DB và thử lại đúng `seq=1`, đúng ô | Nếu lượt hoặc bàn đã đổi sai, lệnh thử lại sẽ bị từ chối |
| 144–150 | Kiểm tra 501, không phát nước ảo và chỉ có một bản ghi sau khi thử lại | Ba bằng chứng từ X, O và DB phải nhất quán |

**Cách nói ngắn.** Vì PING không cần SQL, nó đi từ bộ phân loại lệnh tới hàng TX. Yêu cầu xếp hạng cũng cần DB nên vẫn có thể chờ sau nước đi đang bị khóa. Một worker tách việc mạng khỏi nhiều thao tác DB, nhưng các công việc DB vẫn có thể chặn nhau.

### Ba lớp giữ nhất quán

| Lớp | Cơ chế | Tác dụng thực |
|---|---|---|
| Client | `move_pending` và kiểm tra lượt | Giảm thao tác trùng do bấm nhiều lần |
| Server | Tư cách người chơi, generation, expected_seq, pending_move | Không dựa vào lời khai của client để tự chọn X hoặc O, giới hạn số nước đang lưu của một ván |
| SQLite | [`schema.sql:40–51`](../schema.sql#L40-L51) | `UNIQUE(game_id,seq)` chặn trùng số nước, `UNIQUE(game_id,row,col)` chặn trùng ô trong cùng ván |

**Một nước và cả trận có phạm vi giao dịch khác nhau.** [`src/storage/games.c:73–93`](../src/storage/games.c#L73-L93) thực hiện một INSERT, kiểm tra SQLITE_DONE rồi finalize. Khi không có giao dịch ngoài, SQLite tự quản lý giao dịch ngầm cho câu lệnh này. [`src/storage/settlement.c:66–99`](../src/storage/settlement.c#L66-L99) dùng BEGIN IMMEDIATE, kiểm tra ván còn ONGOING và đúng người, cập nhật ván và hai tài khoản rồi COMMIT. Nếu một bước ghi thất bại, ROLLBACK tránh chỉ một phía được đổi điểm. Xem [quy tắc giao dịch của SQLite](https://www.sqlite.org/lang_transaction.html).

**Câu hỏi khó.** Nếu nước thắng đã ghi nhưng chốt điểm thất bại thì sao? `MOVE_ACK` chỉ xác nhận nước đó. `game_settled` khi lỗi hạ pending_settle và báo 501 cho các phiên còn sống. Không có cam kết tự động hoàn thành mọi trường hợp chốt lỗi. Khi khởi động lại, ván vẫn ONGOING trong DB có thể được xếp thành INTERRUPTED. Muốn nâng cấp có thể lưu trạng thái cần chốt và bổ sung cơ chế thử lại có kiểm tra để tránh cộng điểm lặp.

### Tra cứu dữ liệu lớn hơn một khung

Lịch sử được chia theo bản ghi. Ván có n nước thường cần `1 HDR + n MOVE + 1 END` khung. Ván 225 nước có thể dùng 227 khung. Mỗi khung phải nằm trong giới hạn 4096 byte payload. Hàng TX của từng người vẫn hữu hạn nên việc chia nhỏ không xóa mọi rủi ro nghẽn. Không có một kết nối TCP mới cho mỗi nước. Xem [`server_send_game_log_stream()`](../src/server/responses.c#L52-L77) và [`tests/g4/t4_workloads.py:262`](../tests/g4/t4_workloads.py#L262).

Khi diễn giải, phân biệt **phân trang** bằng limit và offset để chọn một tập bản ghi, **đóng khung** để biết ranh giới trong dãy byte, và **chia kết quả ứng dụng thành nhiều khung** để chuyển từng hàng hoặc nước. Bảng xếp hạng dùng cả ba ý trên.

<a id="caro-phan-9" name="caro-phan-9"></a>

## 9. Thực hành trong VS Code và kiểm chứng kết quả

### Kịch bản demo năm phút

| Mốc | Thao tác | Câu nên nói |
|---|---|---|
| 0–1 phút | Mở server, cho thấy log INIT và địa chỉ, mở hai client | “Một listener, hai kết nối riêng. Mỗi client giữ RX và TX riêng ở server.” |
| 1–2 phút | Đăng nhập hai người rồi mời, chấp nhận | “OK chỉ xác nhận yêu cầu mời. GAME_START mới cấp mã ván và quân.” |
| 2–3 phút | X bấm H8, O bấm H9. Chỉ vào hai bàn | “Hai màn hình cùng thấy một nước qua ACK và BROADCAST. Ô H8 thành hàng 7 cột 7.” |
| 3–4 phút | Xin hòa, đồng ý và mở lịch sử của mã ván vừa chơi | “GAME_OVER sau khi chốt. STATS_UPDATE cập nhật số liệu. Lịch sử gồm nhiều khung.” |
| 4–5 phút | Mở io.c, match_move.c và test G5 | “Tách khung, chờ DB trước xác nhận và kiểm chứng 10 cặp cùng chơi nằm ở đây.” |

### Cách chạy để tập riêng

Nếu `caro-demo` đang chạy, giữ nguyên phiên đó. Ví dụ dưới dùng **tên khác** là `caro-hoc`. Mỗi khối chạy ở terminal PowerShell trong VS Code. Dùng image đã build sẵn trên máy hoặc làm theo [README](../README.md) khi cần build lại. Tên container khác vẫn dùng được cổng 8888 vì có môi trường mạng tách riêng.

**Terminal 1 mở server.**

```powershell
docker run --rm -it --network none --name caro-hoc caro-it4062:tui
```

**Terminal 2 và 3, mỗi bên một client.**

```powershell
docker exec -it -e TERM=xterm-256color caro-hoc ./bin/caro_client --tui
```

**Terminal 4 dùng để quan sát trong khi hai người đang chơi.**

```powershell
docker exec caro-hoc ss -ltn
docker exec caro-hoc ss -tn state established
docker exec caro-hoc ./bin/caro_client --ping it4062
```

Vì cả hai đầu nằm trong cùng container, `ss` có thể hiển thị **cả phía client lẫn phía server** của cùng một kết nối. Muốn đếm phía server, chú ý những dòng có cổng cục bộ 8888. Client ping tạo thêm một kết nối ngắn rồi đóng. Ping Caro là thông điệp ứng dụng trên TCP, khác tiện ích ping hệ điều hành.

**Xem DB mà không cần cài thêm SQLite CLI.** Chạy khi server vẫn còn hoạt động. Mở DB trong chế độ chỉ đọc.

```powershell
docker exec caro-hoc python3 -c "import sqlite3; c=sqlite3.connect('file:demo.db?mode=ro',uri=True); print(c.execute('SELECT game_id,seq,stone,row,col FROM moves ORDER BY game_id,seq').fetchall())"
```

Thoát hai client ở sảnh rồi dùng Ctrl+C tại server học. Container dùng `--rm` nên dữ liệu demo sẽ mất sau khi container thoát. Chỉ dùng tài khoản thử. Nếu tên `caro-hoc` đã tồn tại, kiểm tra `docker ps` trước khi mở thêm một phiên cùng tên.

### Bốn bài thực hành tự chấm

1. **Không có chuột.** Mở CLI bằng `docker exec -it caro-hoc ./bin/caro_client --cli`. Gõ `ping it4062`, `help`. Đăng nhập tài khoản mẫu, vào ván và gõ `move H8`. Tìm điểm giao với chuột ở [`client_move()`](../src/client/commands/match_commands.c#L9-L54). Đạt khi bạn giải thích được tại sao server không biết nước đi xuất phát từ chuột hay bàn phím.
2. **Thắng sau 9 nước.** X đánh lần lượt A1, B1, C1, D1, E1. O xen kẽ A2, B2, C2, D2. Kiểm tra điểm và 9 bản ghi trong lịch sử. Chỉ ra dòng đặt quân và đổi trạng thái ở [`src/server/game/game.c:128–148`](../src/server/game/game.c#L128-L148).
3. **Mất một người.** Dùng ván thử mới, thoát một client khi đang chơi. Quan sát thời gian đến kết quả ở bên còn lại và đọc nguyên nhân. Không dừng server vì đó là tình huống khác. Đối chiếu kiểm tra tự động ở [`tests/test_tui.py:196–217`](../tests/test_tui.py#L196-L217).
4. **Lỗi DB và xử lý đồng thời.** Đọc T3-03 trước khi chạy G4. Tự ghi dự đoán về PONG, 501, số bản ghi và seq lần thử lại. Đối chiếu với [`tests/g4/t3_transactions.py:136–150`](../tests/g4/t3_transactions.py#L136-L150).

### Chạy test không ảnh hưởng phiên đang chơi

Mỗi lệnh dưới tạo một container tạm riêng, truy cập đúng image cục bộ. Các bài tích hợp có thể build lại hoặc tạo tệp dữ liệu bên trong container thử.

```powershell
docker run --rm --network none caro-it4062:tui make test
docker run --rm --network none caro-it4062:tui ./bin/caro_client --test
docker run --rm --network none caro-it4062:tui make test_tui test_clock
docker run --rm --network none caro-it4062:tui bash tests/test_integration_g1.sh
docker run --rm --network none caro-it4062:tui bash tests/test_g2.sh
docker run --rm --network none caro-it4062:tui bash tests/test_g3.sh
docker run --rm --network none caro-it4062:tui bash tests/test_e2e_g4.sh --port 17704
docker run --rm --network none caro-it4062:tui bash tests/test_g5.sh --duration 15 --port 17706
```

### Đọc kết quả và tránh nói quá bằng chứng

Các số dưới đây là **kết quả đã chạy sau khi sắp xếp thư mục**, trên Linux trong Docker. Mục 6 là ván mẫu chạy bổ sung khi soạn tài liệu. Không cộng tất cả số test vì vài bộ lặp lại bước build hoặc kiểm tra đơn vị.

| Bộ | Kết quả | Bằng chứng nên mở |
|---|---:|---|
| Unit C | 699/699 | Giao thức 187, luật 134, SQLite 326, tài khoản 52. [Thư mục kiểm thử](../tests/unit/) |
| Client | 13/13 | [Tự kiểm tra client](../tests/unit/client/client_selftest.c) |
| G1 | 7/7 | [`tests/test_integration_g1.py:40–67`](../tests/test_integration_g1.py#L40-L67) |
| G2 | 26/26 | [`tests/g2/framing.py:6–85`](../tests/g2/framing.py#L6-L85) tách header, [`tests/g2/framing.py:112–175`](../tests/g2/framing.py#L112-L175) gộp và chừa đuôi |
| G3 | 28/28 | [`tests/g3/parallel.py:6`](../tests/g3/parallel.py#L6) cùng [tình huống biên](../tests/g3/boundaries.py) |
| G4 | 81/81 | [`tests/g4/t3_transactions.py:66–161`](../tests/g4/t3_transactions.py#L66-L161) thử phục hồi và khóa DB |
| G5 | 7/7 | [`tests/g5/concurrency.py:31–75`](../tests/g5/concurrency.py#L31-L75), [`tests/g5/resilience.py:8`](../tests/g5/resilience.py#L8), [`tests/g5/soak.py:10`](../tests/g5/soak.py#L10) |
| TUI | Đạt | [`tests/test_tui.py:116–159`](../tests/test_tui.py#L116-L159) và [`tests/test_tui.py:187–229`](../tests/test_tui.py#L187-L229) kiểm tra PTY, bàn cờ, mất phiên và điểm |

**Chứng minh 10 trận diễn ra đồng thời.** Mở [`tests/g5/concurrency.py:40–75`](../tests/g5/concurrency.py#L40-L75). Script tạo 10 lời mời, đợi đủ 20 thông điệp GAME_START của 10 cặp, kiểm tra 10 gid khác nhau rồi mới giao 10 tác vụ chơi cho ThreadPoolExecutor ở phía kiểm thử. Mã phía server vẫn dùng vòng poll và một worker DB. Kết thúc, [`tests/g5/concurrency.py:89–121`](../tests/g5/concurrency.py#L89-L121) đối chiếu điểm, trạng thái DB, số nước, log và số descriptor.

**Đọc phép đo trước khi thêm đồng hồ.** Xem [kết quả sau hợp nhất](verification.md). Lượt chạy này đặt thời lượng vòng tải 15 giây, đạt 46 vòng × 10 trận = 460 trận và 460 × 9 = 4.140 nước. Trung vị 4,55 ms, p95 14,26 ms, lớn nhất 39,59 ms. FD trước và sau cùng là 9. Khoảng thời gian đo quanh `send_move` kết thúc khi phía gửi nhận ACK. Phép chờ BROADCAST của đối thủ nằm sau điểm dừng đồng hồ, xem [`tests/test_g5_suite.py:76–87`](../tests/test_g5_suite.py#L76-L87) và [`tests/g5/client.py:295–312`](../tests/g5/client.py#L295-L312). Đây là thời gian phản hồi ứng dụng bao gồm lập lịch và ghi DB, không phải RTT thuần mạng hoặc thời gian màn hình đối thủ vẽ xong. 15 giây là tham số vòng tải, chưa phải kiểm chứng chạy bền 30 phút, LAN hay Internet. Số liệu lịch sử từng lần có thể khác, xem [hồ sơ kiểm thử](verification.md).

<a id="caro-phan-10" name="caro-phan-10"></a>

## 10. Tự vấn đáp trước khi bảo vệ

Che phần trả lời, nói trong 20–30 giây rồi mở từng câu để đối chiếu. Mỗi câu tự chấm 3 điểm. Một điểm cho khái niệm, một điểm cho chỗ xử lý trong dự án, một điểm cho ví dụ hoặc giới hạn thực tế.

### Kết nối và đóng khung

<details>
<summary>1. Vì sao chọn TCP cho Caro?</summary>

Trò chơi theo lượt cần giao lệnh đúng thứ tự và có cơ chế truyền lại khi mất dữ liệu. TCP hỗ trợ điều này cho từng kết nối. Ứng dụng vẫn cần tự chia khung, kiểm lượt và xác nhận ghi nước.

Đối chiếu [`client_connect_tcp()`](../src/client/net.c#L28-L53).

</details>

<details>
<summary>2. Có bao nhiêu giao thức trong bài?</summary>

Ở mức mã dự án em tách rõ IPv4, TCP và giao thức ứng dụng Caro do nhóm định nghĩa. PING, MOVE và GAME_OVER là các loại thông điệp của cùng giao thức Caro. Pipe là kênh nội bộ giữa hai luồng. SQLite là cơ chế lưu dữ liệu.

Đối chiếu [`protocol_cmd_from_str()`](../src/common/protocol.c#L49-L57).

</details>

<details>
<summary>3. Ba bước bắt tay được viết tại dòng nào?</summary>

Ứng dụng gọi connect ở client, socket server đã listen. TCP trong kernel xử lý SYN, SYN+ACK và ACK. accept lấy một kết nối đang chờ và trả fd để ứng dụng trao đổi.

Đối chiếu [`server_accept_new_client()`](../src/server/network/connections.c#L32-L107).

</details>

<details>
<summary>4. Một cổng có phục vụ nhiều kết nối không?</summary>

Có. Cặp địa chỉ và cổng hai đầu phân biệt các kết nối TCP. Server dùng listener chung nhưng mỗi lần accept thành công thu được socket riêng.

Đối chiếu [`start_listener()`](../src/server/server.c#L89-L132).

</details>

<details>
<summary>5. Có phải listen với 16 nghĩa là chỉ chơi được 16 người?</summary>

16 là tham số backlog. Sau khi accept, người chơi được đưa vào bảng có 64 slot. Sức tải thực tế cần đo bằng bài chạy cụ thể.

Đối chiếu [`server_accept_new_client()`](../src/server/network/connections.c#L32-L107).

</details>

<details>
<summary>6. TCP đã tin cậy, vì sao vẫn phải có header?</summary>

TCP bảo toàn thứ tự byte. Hai lời gọi send không đi kèm thông tin ranh giới cho phía recv. Header N cho phép bóc đúng 4 + N byte và giữ đuôi.

Đối chiếu [`protocol_unpack_frame()`](../src/common/frame.c#L48-L102).

</details>

<details>
<summary>7. Đã có LF, bỏ header được không?</summary>

Có thể thiết kế một giao thức dựa hoàn toàn vào dòng nếu quy định rõ escape, giới hạn và tích lũy. Giao thức đang dùng đọc 4 byte để xác định N rồi kiểm LF cuối. Bỏ header một phía làm hai phiên bản không hiểu nhau.

Đối chiếu [`protocol_pack_frame()`](../src/common/frame.c#L6-L45).

</details>

<details>
<summary>8. Tại sao không gửi nguyên protocol_msg_t?</summary>

Struct cục bộ có enum, union, mảng dự phòng và cách căn chỉnh phụ thuộc trình biên dịch. Wire format chỉ ghi những trường mà lệnh cần theo định dạng thống nhất.

Đối chiếu [`protocol_parse_msg()`](../src/common/decode.c#L173-L369).

</details>

<details>
<summary>9. Độ dài có tính cả header, LF và NUL không?</summary>

Tính LF, bỏ bốn byte header và NUL cục bộ. MOVE ván 1, seq 1 ở H8 có N bằng 13 và cả khung 17 byte.

Đối chiếu [`protocol_pack_frame()`](../src/common/frame.c#L6-L45).

</details>

<details>
<summary>10. Nếu recv trả nửa header thì làm gì?</summary>

Giữ các byte trong rx_buf. Bộ bóc khung trả NEED_MORE_DATA, consumed bằng 0. Lần sau ghi nối tại rx_buf + rx_len.

Đối chiếu [`server_handle_client_read()`](../src/server/network/io.c#L89-L141).

</details>

<details>
<summary>11. Hai khung và nửa khung thứ ba đến cùng lúc thì sao?</summary>

Bóc các khung đủ theo hạn mức. Dồn phần dư bằng memmove. Trả về vòng poll khi khung cuối chưa đủ.

Đối chiếu [`server_process_pending_frames()`](../src/server/network/io.c#L40-L86).

</details>

<details>
<summary>12. Có thể dùng strlen cho cả khung không?</summary>

Không. Header nhị phân thường bắt đầu bằng byte 0. Bên gửi dùng độ dài do hàm pack trả, bên nhận dùng số byte thực nhận.

Đối chiếu [`client_send_msg()`](../src/client/net.c#L56-L97).

</details>

### I/O đồng thời và lỗi

<details>
<summary>13. poll khác non-blocking như thế nào?</summary>

poll báo fd nào sẵn sàng, O_NONBLOCK khiến thao tác I/O có thể trả EAGAIN khi không tiến được ngay. Vòng lặp kết hợp cả hai để một socket không giữ luồng chính.

Đối chiếu [`server_set_nonblocking()`](../src/server/network/connections.c#L9-L22).

</details>

<details>
<summary>14. Tại sao kiểm revents bằng phép AND bit?</summary>

Một lần chờ có thể cùng báo đọc và ghi trên một fd. Chỉ so sánh bằng POLLIN sẽ bỏ sót tổ hợp. Sau khi đọc phải kiểm tra fd còn sống trước khi ghi.

Đối chiếu [`process_client_events()`](../src/server/network/event_loop.c#L94-L133).

</details>

<details>
<summary>15. poll trả 0 mà server vẫn làm gì?</summary>

Nó vẫn kiểm hạn khung, lời mời, dữ liệu còn trong RX và ván chờ phân xử mất kết nối. Không có sự kiện mới từ kernel không có nghĩa là không còn việc.

Đối chiếu [`server_run()`](../src/server/network/event_loop.c#L136-L172).

</details>

<details>
<summary>16. Bản này dùng một thread cho mỗi người chơi không?</summary>

Server dùng một vòng poll cho các socket và một pthread cho DB. Các thread trong ThreadPoolExecutor thuộc bên kiểm thử G5. Không dùng chúng để suy ra kiến trúc server.

Đối chiếu [`start_database()`](../src/server/server.c#L57-L86).

</details>

<details>
<summary>17. Sao không đăng ký POLLOUT cho tất cả?</summary>

Socket trống thường sẵn sàng ghi. Đăng ký liên tục ngay cả khi TX rỗng có thể làm vòng lặp thức vô ích. Chỉ bật khi tx_len lớn hơn tx_offset.

Đối chiếu [`prepare_poll()`](../src/server/network/event_loop.c#L20-L58).

</details>

<details>
<summary>18. Nếu send trả 6 khi cần gửi 17 byte?</summary>

Giữ offset bằng 6 và gửi tiếp 11 byte bắt đầu ở byte thứ 7. Client dùng vòng gửi đủ. Server nhường lượt và đợi sự kiện ghi tiếp.

Đối chiếu [`server_handle_client_write()`](../src/server/network/io.c#L144-L195).

</details>

<details>
<summary>19. Dùng memcpy thay memmove để dồn RX được không?</summary>

Hai vùng có thể chồng nhau khi đuôi còn dài hơn phần lấy đi. Dùng memmove cho phép chồng lấn. Chép header sang biến độc lập mới phù hợp với memcpy.

Đối chiếu [`server_process_pending_frames()`](../src/server/network/io.c#L40-L86).

</details>

<details>
<summary>20. recv trả 0 khác trả −1 thế nào?</summary>

Với yêu cầu đọc có độ dài dương trên TCP, 0 là EOF. Giá trị −1 cần đọc lỗi, EAGAIN là chờ tiếp và EINTR là bị ngắt bởi tín hiệu. Lỗi nghiêm trọng đi theo đường đóng.

Đối chiếu [`server_handle_client_read()`](../src/server/network/io.c#L89-L141).

</details>

<details>
<summary>21. Một máy đọc chậm có kéo cả server đứng lại không?</summary>

Mỗi người có TX riêng và socket non-blocking. Nếu hết chỗ sau khi dồn, server loại phiên đó. Tài nguyên CPU, luồng DB và ghi log vẫn có thể là điểm nghẽn dùng chung.

Đối chiếu [`server_queue_send()`](../src/server/network/io.c#L6-L37).

</details>

<details>
<summary>22. Dùng poll có giới hạn gì?</summary>

Mỗi lượt dựng lại và duyệt các mảng. Với 64 slot đây là lựa chọn dễ kiểm tra. Nếu tăng quy mô cần đo thời gian vòng lặp và hàng chờ trước khi quyết định có nên đổi sang epoll trên Linux.

Đối chiếu [`prepare_poll()`](../src/server/network/event_loop.c#L20-L58).

</details>

<details>
<summary>23. Đã dùng poll có bảo đảm client không bị chặn không?</summary>

Không. Bên client connect và vòng send vẫn có thể chờ. Tính không chặn được thiết kế rõ nhất cho socket phía server. Đầu vào ncursesw dùng nodelay.

Đối chiếu [`client_send_msg()`](../src/client/net.c#L56-L97).

</details>

### Trạng thái ứng dụng và dữ liệu

<details>
<summary>24. TCP có số thứ tự rồi, tại sao cần seq của MOVE?</summary>

TCP đánh số byte riêng trên từng kết nối. seq đánh số nước của một ván qua cả hai người chơi. Server so với expected_seq để phát hiện lệch thứ tự nghiệp vụ.

Đối chiếu [`game_manager_handle_move()`](../src/server/game/match_move.c#L6-L84).

</details>

<details>
<summary>25. TCP ACK và MOVE_ACK có gì khác nhau?</summary>

TCP ACK thuộc tầng giao vận và xác nhận tiến độ nhận byte. MOVE_ACK do mã ứng dụng tạo khi worker báo lưu nước thành công và server áp dụng nước. TCP ACK không chứng minh DB đã ghi.

Đối chiếu [`move_recorded()`](../src/server/game/match_move.c#L87-L152).

</details>

<details>
<summary>26. Người dùng bấm nhanh hai lần có ghi trùng không?</summary>

Client đặt move_pending. Server còn có pending_move, kiểm lượt và seq. Schema ràng buộc duy nhất theo ván và số nước, cũng như theo ván và tọa độ.

Đối chiếu [`client_move()`](../src/client/commands/match_commands.c#L9-L54).

</details>

<details>
<summary>27. DB bận thì người khác còn chơi được không?</summary>

Luồng chính vẫn có thể đọc socket và trả PONG. Các thao tác cần cùng worker có thể phải xếp hàng. T3-03 kiểm chứng PONG, 501, không phát nước ảo và thử lại được.

Đối chiếu [`server_db_worker_thread()`](../src/server/db/db_queue.c#L47-L90).

</details>

<details>
<summary>28. Tại sao dùng cả condition variable và pipe?</summary>

Worker ngủ trên điều kiện có yêu cầu. Luồng chính đã chờ socket bằng poll nên cần một fd để nhận báo thức chiều ngược lại. Mảng hàng đợi mới mang dữ liệu thật.

Đối chiếu [`caro_pipe_notify()`](../src/server/db/db_notify.c#L60-L68).

</details>

<details>
<summary>29. Worker trả kết quả sau khi slot được tái sử dụng thì sao?</summary>

Kiểm tra cả slot và generation trước khi trả kết quả tài khoản. Ván giữ thêm thế hệ của cả X và O. So mỗi fd hoặc mỗi chỉ số slot là chưa đủ.

Đối chiếu [`server_client_alive()`](../src/server/network/connections.c#L25-L29).

</details>

<details>
<summary>30. Vì sao có req_id bằng 0?</summary>

Dùng cho một số thông báo server tự đẩy, chẳng hạn online list và lịch sử gửi sau trận. Khi người dùng chủ động truy vấn, client tăng mã yêu cầu của kết nối.

Đối chiếu [`game_settled()`](../src/server/game/match_end.c#L142-L213).

</details>

<details>
<summary>31. Mất ACK có đồng nghĩa nước đi chưa được lưu?</summary>

Không. DB có thể đã ghi trước khi kết nối hỏng. Bản này lưu lịch sử nhưng chưa có cơ chế nối lại và đối chiếu nước cuối tự động. Muốn mở rộng cần đồng bộ trạng thái có xác thực theo ván và seq.

Đối chiếu [`storage_record_move()`](../src/storage/games.c#L52-L110).

</details>

<details>
<summary>32. Hai bên cùng mất kết nối thì ai thắng?</summary>

Nếu phát hiện cả hai trong cửa sổ ba giây của ván đang chơi thì hủy và không tính điểm. Nếu chỉ mất một người đến hết hạn, người còn lại thắng. Chờ tạo ván và server crash là hai đường khác.

Đối chiếu [`game_check_disconnects()`](../src/server/game/match_end.c#L101-L125).

</details>

<details>
<summary>33. Làm sao tránh cộng điểm hai lần?</summary>

Trong RAM kiểm pending_settle và settled. Trong DB cần ván còn ONGOING và người chơi khớp. Cập nhật cả hai tài khoản cùng kết quả trong một giao dịch.

Đối chiếu [`storage_settle_game()`](../src/storage/settlement.c#L66-L99).

</details>

<details>
<summary>34. Nếu ván có hàng trăm nước thì tăng trần lên bao nhiêu?</summary>

Không cần tăng trần chỉ vì toàn bộ lịch sử dài. Chương trình gửi HDR, từng khung MOVE và END. Cần tiếp tục để ý giới hạn tổng TX nếu bên đọc chậm.

Đối chiếu [`server_send_game_log_stream()`](../src/server/responses.c#L52-L77).

</details>

<details>
<summary>35. Bằng chứng cho 10 trận đồng thời là gì?</summary>

G5 đợi đủ 20 GAME_START cùng 10 mã ván khác nhau rồi mới khởi chạy 10 tác vụ. Sau đó so điểm, log và số nước của từng ván. 460 trận là tổng nhiều vòng, không phải 460 trận cùng lúc.

Đối chiếu [`tests/g5/concurrency.py:49–75`](../tests/g5/concurrency.py#L49-L75).

</details>

<details>
<summary>36. Thử nghiệm này chứng minh gì về hiệu năng qua Internet?</summary>

Chỉ chứng minh kịch bản trên loopback ở tải và thời lượng đã nêu. Chưa đo WAN, mất gói hay chạy bền dài hạn. Độ trễ trong G5 là từ gửi lệnh đến nhận MOVE_ACK ở người đi.

Đối chiếu [`tests/test_g5_suite.py:76–87`](../tests/test_g5_suite.py#L76-L87).

</details>

### Nếu được hỏi em sẽ cải tiến gì

| Hiện trạng quan sát từ mã | Phương án có thể bảo vệ | Bài kiểm tra sau khi sửa |
|---|---|---|
| [`client_run_batch_ping()`](../src/client/net.c#L100-L177) chỉ poll và recv một lượt | Cho batch ping tích lũy tới khi có PONG đúng hoặc hết hạn tổng | Một PONG hợp lệ đến qua hai lượt đọc vẫn thành công |
| [`match_control()`](../src/server/commands.c#L38-L89) xét nội dung trả lời hòa nhưng chưa lưu người đề nghị ở slot server | Ghi người đề nghị, trạng thái còn hiệu lực và chỉ cho phía kia trả lời | Không công nhận trả lời khi chưa có đề nghị hoặc đề nghị đã đóng |
| [`protocol_tokenize()`](../src/common/protocol.c#L97-L155) có thể cắt trường quá dài, vài parser chỉ xét số trường tối thiểu | Thống nhất quy tắc và trả lỗi rõ ràng khi quá giới hạn | Kiểm tra sát ngưỡng và một giá trị ngoài ngưỡng, không làm mất trạng thái của ván |
| [`server_db_worker_thread()`](../src/server/db/db_queue.c#L47-L90) có nhánh bỏ phản hồi khi hàng đầy | Thiết kế cơ chế hạn chế nhận việc mới và bảo đảm mỗi công việc thay đổi trạng thái có kết quả cuối | Không còn ván mắc kẹt pending sau khi hàng đợi giảm |
| [`game_log_move()`](../src/server/game/match_log.c#L51-L62) ghi file ngay trên đường xử lý chính | Đo chi phí ghi, cân nhắc đưa ghi log sang hàng đợi có giới hạn | So p95 lúc ổ đĩa chậm và kiểm tra vẫn đủ log theo seq |
| [`server_handle_client_read()`](../src/server/network/io.c#L89-L141) có thể gặp EOF trước khi bóc dữ liệu đã đọc | Xác định chính sách xử lý nốt khung hợp lệ trước khi đóng chiều phản hồi | Kiểm tra tình huống client gửi yêu cầu cuối rồi kết thúc chiều gửi |
| [`start_listener()`](../src/server/server.c#L89-L132) dùng INADDR_ANY nếu chuyển IP sai | Báo lỗi cấu hình và ngừng khởi tạo khi địa chỉ khai báo không hợp lệ | Xác nhận chỉ lắng nghe địa chỉ đã chọn |
| [`account()`](../src/client/commands/commands.c#L25-L50) gửi thông tin xác thực trên TCP thường | Bổ sung kênh TLS có kiểm tra danh tính máy chủ, chỉ dùng tài khoản mẫu cho demo hiện tại | Kiểm tra kết nối xác thực và hành vi khi chứng thư không hợp lệ |

Các dòng trên là **đề xuất cho phiên bản sau**. Khi bảo vệ, nói rõ hiện trạng, điều muốn thay và cách kiểm tra. Không nhận là đã triển khai tính năng nếu chưa có mã và bằng chứng.

### Bài tập sửa nhỏ ngay tại lớp

1. **Đổi hạn mời để demo.** Trên một server thử mới dùng biến `CARO_INVITE_TIMEOUT=5`. Tìm [`configure()`](../src/server/server.c#L7-L54) và [`challenge_check_timeouts()`](../src/server/lobby/challenge.c#L166-L193). Kiểm tra người mời và người nhận đều về sảnh. Tránh sửa riêng thông báo trên giao diện.
2. **Bổ sung thống kê chẩn đoán.** Dùng [`server_log_diagnostics()`](../src/server/diagnostics.c#L111-L148) để chỉ ra số khung đã xử lý và số lần tràn TX. Nếu thêm bộ đếm, nói rõ luồng nào cập nhật và luồng nào đọc. Không ghi mật khẩu hay toàn bộ payload vào log.
3. **Nếu thêm một lệnh tra cứu trạng thái.** Viết trước định dạng, chiều đi, quyền sử dụng, req_id và lỗi dự kiến. Sau đó mới mở enum, bảng tên, encoder, decoder, switch server, xử lý client và test. Nếu thay đổi chỉ ở giao diện thì không nhất thiết thêm lệnh mạng.
4. **Đổi kích thước bàn.** Tìm hằng 15, giới hạn 14, 225 và cột O trong parser, schema, TUI và test. Giải thích vì sao chỉ sửa CARO_BOARD_SIZE có thể làm giao thức, lưu trữ và hiển thị không còn khớp.

<a id="caro-phan-11" name="caro-phan-11"></a>

## 11. Header, cấu trúc dữ liệu và nơi tìm test

### Các khai báo nên mở cùng mã C

Tệp `.h` cho biết dữ liệu nào truyền vào, kết quả nào đi ra và thành phần nào được dùng chung. Tệp `.c` cho biết nhánh nào thực sự chạy. Header bảo vệ bằng `#ifndef` và `#define` tránh khai báo lặp trong một đơn vị biên dịch. Chọn từng tệp để xem số dòng thật cùng ghi chú.

<details>
<summary>include/protocol.h · Hợp đồng giữa hai chương trình</summary>

[`include/protocol.h:1–327`](../include/protocol.h#L1-L327)

- Dòng 21 · Hạn mức đóng khung và token.
- Dòng 28 · Trạng thái xử lý nội bộ. Giá trị dương ở đây nghĩa là cần thêm byte.
- Dòng 39 · Mã lỗi có thể biểu diễn trên dây.
- Dòng 68 · Enum lệnh. Trên mạng gửi tên, không gửi số enum.
- Dòng 107 · Kiểu của tiêu đề, hàng và thông điệp cuối các truy vấn.
- Dòng 160 · protocol_msg_t có dữ liệu chung, token và union riêng theo loại.
- Dòng 189 · Các điểm gọi parser, đóng khung, tạo phản hồi và ánh xạ tên.

```c
   1 │ #ifndef PROTOCOL_H
   2 │ #define PROTOCOL_H
   4 │ #include <stddef.h>
   5 │ #include <stdint.h>
   6 │ #include <stdbool.h>
   8 │ #if defined(_WIN32)
   9 │     #include <winsock2.h>
  10 │     #include <ws2tcpip.h>
  11 │ #else
  12 │     #include <arpa/inet.h>
  13 │     #include <sys/types.h>
  14 │ #endif
  16 │ #ifdef __cplusplus
  17 │ extern "C" {
  18 │ #endif
  20 │ /* Framing & Buffer Constants */
  21 │ #define PROTO_HEADER_SIZE        4
  22 │ #define PROTO_MAX_PAYLOAD_SIZE   4096
  23 │ #define PROTO_MAX_FRAME_BUFFER   65536
  24 │ #define PROTO_MAX_TOKENS         80
  25 │ #define PROTO_MAX_TOKEN_LEN      256
  27 │ /* Status codes for unpack / framing */
  28 │ typedef enum {
  29 │     PROTO_OK                     =  0,
  30 │     PROTO_NEED_MORE_DATA         =  1,
  31 │     PROTO_ERR_INVALID_HEADER     = -1,
  32 │     PROTO_ERR_PAYLOAD_TOO_LARGE  = -2,
  33 │     PROTO_ERR_INVALID_FRAME      = -3,
  34 │     PROTO_ERR_BUFFER_OVERFLOW    = -4,
  35 │     PROTO_ERR_INVALID_PARAM      = -5
  36 │ } proto_status_t;
  38 │ /* Standard Application Error Codes */
  39 │ typedef enum {
  40 │     ERR_OK                       = 0,
  41 │     /* Framing & Syntax (100 - 199) */
  42 │     ERR_BAD_FRAME                = 100,
  43 │     ERR_UNKNOWN_CMD              = 101,
  44 │     ERR_INVALID_PARAM            = 102,
  45 │     ERR_PAYLOAD_TOO_LARGE        = 103,
  46 │     /* Authentication & Account (200 - 299) */
  47 │     ERR_UNAUTHORIZED             = 200,
  48 │     ERR_AUTH_FAILED              = 201,
  49 │     ERR_USER_EXISTS              = 202,
  50 │     ERR_ALREADY_LOGGED_IN        = 203,
  51 │     /* Lobby & Presence (300 - 399) */
  52 │     ERR_USER_NOT_FOUND           = 300,
  53 │     ERR_USER_BUSY                = 301,
  54 │     ERR_INVITE_EXPIRED           = 302,
  55 │     ERR_INVITE_INVALID           = 303,
  56 │     /* Gameplay & Rules (400 - 499) */
  57 │     ERR_NOT_IN_GAME              = 400,
  58 │     ERR_NOT_YOUR_TURN            = 401,
  59 │     ERR_INVALID_MOVE             = 402,
  60 │     ERR_SEQ_MISMATCH             = 403,
  61 │     ERR_GAME_NOT_FOUND           = 404,
  62 │     /* Server Internal (500 - 599) */
  63 │     ERR_INTERNAL_SERVER          = 500,
  64 │     ERR_DATABASE                 = 501
  65 │ } protocol_err_t;
  67 │ /* Command Types */
  68 │ typedef enum {
  69 │     CMD_UNKNOWN = 0,
  70 │     /* Kiểm tra kết nối và báo lỗi */
  71 │     CMD_PING,
  72 │     CMD_PONG,
  73 │     CMD_ERR,
  74 │     /* Tài khoản, sảnh và lời mời */
  75 │     CMD_REGISTER,
  76 │     CMD_LOGIN,
  77 │     CMD_OK,
  78 │     CMD_GET_ONLINE,
  79 │     CMD_ONLINE_LIST,
  80 │     CMD_CHALLENGE,
  81 │     CMD_CHALLENGE_REQ,
  82 │     CMD_CHALLENGE_RESP,
  83 │     /* Trong ván */
  84 │     CMD_GAME_START,
  85 │     CMD_MOVE,
  86 │     CMD_MOVE_ACK,
  87 │     CMD_MOVE_BROADCAST,
  88 │     CMD_RESIGN,
  89 │     CMD_OFFER_DRAW,
  90 │     CMD_DRAW_RESP,
  91 │     CMD_GAME_OVER,
  92 │     /* Truy vấn và phản hồi nhiều khung */
  93 │     CMD_GET_LEADERBOARD,
  94 │     CMD_GET_GAME_LOG,
  95 │     CMD_LEADERBOARD_HDR,
  96 │     CMD_LEADERBOARD_ROW,
  97 │     CMD_LEADERBOARD_END,
  98 │     CMD_GAME_LOG_HDR,
  99 │     CMD_GAME_LOG_MOVE,
 100 │     CMD_GAME_LOG_END,
 101 │     CMD_STATS_UPDATE,
 102 │     CMD_CHALLENGE_END,
 103 │     CMD_CLOCK
 104 │ } proto_cmd_t;
 106 │ /* Typed Command Payload Structs */
 107 │ typedef struct {
 108 │     uint32_t limit;
 109 │     uint32_t offset;
 110 │ } proto_get_leaderboard_t;
 112 │ typedef struct {
 113 │     uint32_t total;
 114 │     uint32_t offset;
 115 │     uint32_t count;
 116 │ } proto_leaderboard_hdr_t;
 118 │ typedef struct {
 119 │     uint32_t rank;
 120 │     char     username[64];
 121 │     uint32_t points;
 122 │     uint32_t wins;
 123 │     uint32_t draws;
 124 │     uint32_t losses;
 125 │ } proto_leaderboard_row_t;
 127 │ typedef struct {
 128 │     uint32_t count;
 129 │ } proto_leaderboard_end_t;
 131 │ typedef struct {
 132 │     char     player_x[64];
 133 │     char     player_o[64];
 134 │     char     status[24];
 135 │     char     outcome[24];
 136 │     char     winner[64];
 137 │     char     reason[64];
 138 │     uint32_t total_moves;
 139 │ } proto_game_log_hdr_t;
 141 │ typedef struct {
 142 │     char     stone[4];
 143 │     char     username[64];
 144 │     char     created_at[32];
 145 │ } proto_game_log_move_t;
 147 │ typedef struct {
 148 │     uint32_t total_moves;
 149 │ } proto_game_log_end_t;
 151 │ typedef struct {
 152 │     uint32_t user_id;
 153 │     uint32_t points;
 154 │     uint32_t wins;
 155 │     uint32_t draws;
 156 │     uint32_t losses;
 157 │ } proto_stats_update_t;
 159 │ /* Parsed Protocol Message */
 160 │ typedef struct {
 161 │     proto_cmd_t cmd;
 162 │     char        cmd_str[32];
 163 │     int         token_count;
 164 │     char        tokens[PROTO_MAX_TOKENS][PROTO_MAX_TOKEN_LEN];
 165 │     /* Extended fields (0 or -1 if not applicable) */
 166 │     uint32_t    request_id;
 167 │     uint32_t    game_id;
 168 │     uint32_t    seq;
 169 │     int         move_row;
 170 │     int         move_col;
 171 │     /* Typed command payload union */
 172 │     union {
 173 │         struct { uint32_t x_ms, o_ms; char active; } clock;
 174 │         proto_get_leaderboard_t get_leaderboard;
 175 │         proto_leaderboard_hdr_t leaderboard_hdr;
 176 │         proto_leaderboard_row_t leaderboard_row;
 177 │         proto_leaderboard_end_t leaderboard_end;
 178 │         proto_game_log_hdr_t    game_log_hdr;
 179 │         proto_game_log_move_t   game_log_move;
 180 │         proto_game_log_end_t    game_log_end;
 181 │         proto_stats_update_t    stats_update;
 182 │     } data;
 183 │     /* Raw payload copy (null-terminated, without trailing '\n') */
 184 │     char        raw_payload[PROTO_MAX_PAYLOAD_SIZE + 1];
 185 │     size_t      raw_payload_len;
 186 │ } protocol_msg_t;
 188 │ /* Chỉ nhận chữ số thập phân, kiểm tra tràn uint32_t. */
 189 │ bool protocol_parse_uint32(const char *str, uint32_t *out_val);
 191 │ /**
 192 │  * @brief Pack text payload into a binary frame with 4-byte big-endian header.
 193 │  *
 194 │  * Ensures payload ends with '\n'. Writes (4 + payload_len) bytes into out_buf.
 195 │  *
 196 │  * @param payload Null-terminated string or buffer containing payload text
 197 │  * @param payload_len Length of payload text (if 0 and payload != NULL, strlen is used)
 198 │  * @param out_buf Output buffer for framed data
 199 │  * @param max_out Capacity of out_buf (must be >= 4 + payload_len + (needs_newline ? 1 : 0))
 200 │  * @param out_len Pointer to store total framed bytes written (header + payload)
 201 │  * @return PROTO_OK on success, negative error code on failure.
 202 │  */
 203 │ int protocol_pack_frame(const char *payload, size_t payload_len,
 204 │                         uint8_t *out_buf, size_t max_out, size_t *out_len);
 206 │ /**
 207 │  * @brief Attempt to unpack a complete frame from an accumulated input buffer.
 208 │  *
 209 │  * Handles partial frames and multiple coalesced frames.
 210 │  * If input contains less than 4 bytes, returns PROTO_NEED_MORE_DATA.
 211 │  * If input contains 4 bytes header but fewer than (4 + payload_len) bytes,
 212 │  * returns PROTO_NEED_MORE_DATA.
 213 │  *
 214 │  * When a full frame is available:
 215 │  * - Copies payload into out_payload and appends '\0'.
 216 │  * - Sets *out_payload_len to payload length.
 217 │  * - Sets *consumed_bytes to (4 + payload_len). Caller must advance buffer by this amount.
 218 │  *
 219 │  * @param in_buf Pointer to accumulated raw bytes from socket
 220 │  * @param in_len Total number of bytes currently in in_buf
 221 │  * @param out_payload Buffer to receive extracted payload text
 222 │  * @param max_payload Capacity of out_payload
 223 │  * @param out_payload_len Pointer to receive length of payload (excluding '\0')
 224 │  * @param consumed_bytes Pointer to receive total bytes consumed from in_buf
 225 │  * @return PROTO_OK on success, PROTO_NEED_MORE_DATA if incomplete, negative error code on invalid data.
 226 │  */
 227 │ int protocol_unpack_frame(const uint8_t *in_buf, size_t in_len,
 228 │                           char *out_payload, size_t max_payload,
 229 │                           size_t *out_payload_len, size_t *consumed_bytes);
 231 │ /**
 232 │  * @brief Tokenize a payload string delimited by TAB ('\t').
 233 │  *
 234 │  * Strips optional trailing '\r' and '\n'.
 235 │  *
 236 │  * @param payload Null-terminated payload string
 237 │  * @param payload_len Length of payload
 238 │  * @param tokens 2D array to store extracted tokens
 239 │  * @param token_count Pointer to receive number of tokens extracted
 240 │  * @return PROTO_OK on success, negative error code on failure.
 241 │  */
 242 │ int protocol_tokenize(const char *payload, size_t payload_len,
 243 │                       char tokens[PROTO_MAX_TOKENS][PROTO_MAX_TOKEN_LEN],
 244 │                       int *token_count);
 246 │ /**
 247 │  * @brief Parse extracted payload into a structured protocol_msg_t.
 248 │  *
 249 │  * Tokenizes by TAB, identifies command enum, and parses extended fields
 250 │  * (request_id, game_id, seq) when present.
 251 │  *
 252 │  * @param payload Extracted payload string
 253 │  * @param payload_len Length of payload
 254 │  * @param msg Pointer to output message struct
 255 │  * @return PROTO_OK on success, negative error code on failure.
 256 │  */
 257 │ int protocol_parse_msg(const char *payload, size_t payload_len, protocol_msg_t *msg);
 259 │ /**
 260 │  * @brief Helper to format a PING payload: "PING\t<echo_str>\n"
 261 │  */
 262 │ int protocol_create_ping(const char *echo_str, char *out_payload, size_t max_out);
 264 │ /**
 265 │  * @brief Helper to format a PONG payload: "PONG\t<echo_str>\n"
 266 │  */
 267 │ int protocol_create_pong(const char *echo_str, char *out_payload, size_t max_out);
 269 │ /**
 270 │  * @brief Helper to format an ERR payload: "ERR\t<code>\t<message>\n"
 271 │  */
 272 │ int protocol_create_err(int err_code, const char *err_msg, char *out_payload, size_t max_out);
 274 │ /**
 275 │  * @brief Formatters for Leaderboard, Game Log, and Stats Update payloads.
 276 │  */
 277 │ int protocol_create_leaderboard_hdr(uint32_t req_id, uint32_t total,
 278 │                                     uint32_t offset, uint32_t count,
 279 │                                     char *out_payload, size_t max_out);
 280 │ int protocol_create_leaderboard_row(uint32_t req_id, uint32_t rank,
 281 │                                     const char *username, uint32_t points,
 282 │                                     uint32_t wins, uint32_t draws,
 283 │                                     uint32_t losses, char *out_payload,
 284 │                                     size_t max_out);
 285 │ int protocol_create_leaderboard_end(uint32_t req_id, uint32_t count,
 286 │                                     char *out_payload, size_t max_out);
 288 │ int protocol_create_game_log_hdr(uint32_t req_id, uint32_t game_id,
 289 │                                  const char *player_x, const char *player_o,
 290 │                                  const char *status, const char *outcome,
 291 │                                  const char *winner, const char *reason,
 292 │                                  uint32_t total_moves, char *out_payload,
 293 │                                  size_t max_out);
 294 │ int protocol_create_game_log_move(uint32_t req_id, uint32_t game_id,
 295 │                                   uint32_t seq, const char *stone,
 296 │                                   const char *username, int row, int col,
 297 │                                   const char *created_at, char *out_payload,
 298 │                                   size_t max_out);
 299 │ int protocol_create_game_log_end(uint32_t req_id, uint32_t game_id,
 300 │                                  uint32_t total_moves, char *out_payload,
 301 │                                  size_t max_out);
 303 │ int protocol_create_stats_update(uint32_t user_id, uint32_t points,
 304 │                                  uint32_t wins, uint32_t draws,
 305 │                                  uint32_t losses, char *out_payload,
 306 │                                  size_t max_out);
 308 │ /**
 309 │  * @brief Helper to get default error message string from error code.
 310 │  */
 311 │ const char *protocol_err_str(int err_code);
 313 │ /**
 314 │  * @brief Helper to convert string command name to proto_cmd_t enum.
 315 │  */
 316 │ proto_cmd_t protocol_cmd_from_str(const char *cmd_str);
 318 │ /**
 319 │  * @brief Helper to convert proto_cmd_t enum to string command name.
 320 │  */
 321 │ const char *protocol_cmd_to_str(proto_cmd_t cmd);
 323 │ #ifdef __cplusplus
 324 │ }
 325 │ #endif
 327 │ #endif /* PROTOCOL_H */
```

</details>

<details>
<summary>include/server.h · Cấu trúc điều phối server</summary>

[`include/server.h:1–131`](../include/server.h#L1-L131)

- Dòng 11 · Cầu nối API giữa Winsock và poll trên POSIX.
- Dòng 41 · Địa chỉ, cổng, số client và số kết nối chờ.
- Dòng 47 · Hạn mức đọc, khung, kích thước poll, hàng DB và chính sách đăng nhập.
- Dòng 59 · Một server_t giữ địa chỉ, các phiên và mảng poll.
- Dòng 76 · Tài nguyên luồng DB, cặp fd và các biến điều khiển.
- Dòng 84 · Hai hàng vòng độc lập, mỗi hàng có head, tail và count.
- Dòng 96 · Bảng theo dõi tài khoản, lời mời và ván.
- Dòng 110 · Các thống kê theo dõi tải và quá trình hoạt động.
- Dòng 122 · API vòng đời được main gọi.

```c
   1 │ #ifndef SERVER_H
   2 │ #define SERVER_H
   4 │ #include <stddef.h>
   5 │ #include <stdint.h>
   6 │ #include <stdbool.h>
   7 │ #include <time.h>
   8 │ #include <signal.h>
   9 │ #include <pthread.h>
  11 │ #if defined(_WIN32)
  12 │     #include <winsock2.h>
  13 │     #include <ws2tcpip.h>
  14 │     typedef int socklen_t;
  15 │     typedef ULONG nfds_t;
  16 │     #define socket_close closesocket
  17 │     typedef WSAPOLLFD caro_pollfd_t;
  18 │     #define caro_poll(fds, nfds, timeout) WSAPoll((fds), (nfds), (timeout))
  19 │ #else
  20 │     #include <sys/types.h>
  21 │     #include <sys/socket.h>
  22 │     #include <netinet/in.h>
  23 │     #include <arpa/inet.h>
  24 │     #include <poll.h>
  25 │     #include <unistd.h>
  26 │     #include <fcntl.h>
  27 │     #include <errno.h>
  28 │     #define socket_close close
  29 │     typedef struct pollfd caro_pollfd_t;
  30 │     #define caro_poll(fds, nfds, timeout) poll((fds), (nfds), (timeout))
  31 │ #endif
  33 │ #include "session.h"
  34 │ #include "db_messages.h"
  35 │ #ifdef __cplusplus
  36 │ extern "C" {
  37 │ #endif
  39 │ /* Default Server Configuration */
  40 │ #define DEFAULT_GAME_SECONDS    300
  41 │ #define DEFAULT_SERVER_PORT      8888
  42 │ #define DEFAULT_SERVER_HOST      "0.0.0.0"
  43 │ #define SERVER_MAX_CLIENTS       64
  44 │ #define SERVER_LISTEN_BACKLOG    16
  46 │ /* Resource & Work Limits */
  47 │ #define SERVER_READ_BUDGET_BYTES    32768
  48 │ #define SERVER_FRAME_BUDGET         16
  49 │ #define SERVER_FRAME_TIMEOUT_SEC    10
  51 │ /* Event Loop & Queue Limits */
  52 │ #define SERVER_MAX_POLL_FDS         (SERVER_MAX_CLIENTS + 2) /* index 0=listener, 1=db_pipe, 2..65=clients */
  53 │ #define DB_QUEUE_CAPACITY           64
  54 │ #define AUTH_MAX_FAILED_ATTEMPTS    5
  55 │ #define AUTH_LOCKOUT_DURATION_SEC   30
  56 │ #define MAX_AUTH_THROTTLE_ENTRIES   64
  58 │ /* Server master structure */
  59 │ typedef struct {
  60 │     int             listen_fd;
  61 │     char            host[64];
  62 │     int             port;
  63 │     char            db_path[256];
  64 │     volatile sig_atomic_t running;
  66 │     /* Clients tracking */
  67 │     client_conn_t   clients[SERVER_MAX_CLIENTS];
  68 │     size_t          active_clients_count;
  70 │     /* Pollfd array: index 0 is listen_fd, 1 is db_pipe[0], 2..SERVER_MAX_CLIENTS+1 are clients */
  71 │     caro_pollfd_t   poll_fds[SERVER_MAX_POLL_FDS];
  72 │     nfds_t          poll_count;
  73 │     int             client_map[SERVER_MAX_POLL_FDS]; /* Maps poll_fds index -> clients[] index */
  75 │     /* Database Worker & Synchronization */
  76 │     pthread_t       db_worker_thread;
  77 │     bool            db_worker_started;
  78 │     bool            db_worker_shutdown;
  79 │     pthread_mutex_t db_queue_mutex;
  80 │     pthread_cond_t  db_queue_cond;
  81 │     int             db_pipe[2]; /* Self-pipe for worker -> main thread notification */
  83 │     /* Request queue */
  84 │     db_request_t    db_req_queue[DB_QUEUE_CAPACITY];
  85 │     int             db_req_head;
  86 │     int             db_req_tail;
  87 │     int             db_req_count;
  89 │     /* Response queue */
  90 │     db_response_t   db_resp_queue[DB_QUEUE_CAPACITY];
  91 │     int             db_resp_head;
  92 │     int             db_resp_tail;
  93 │     int             db_resp_count;
  95 │     /* Auth throttle table */
  96 │     auth_throttle_entry_t throttle_table[MAX_AUTH_THROTTLE_ENTRIES];
  98 │     /* Challenge invites tracking */
  99 │     challenge_invite_t  invites[SERVER_MAX_INVITES];
 100 │     uint32_t            next_invite_id;
 101 │     int                 invite_timeout_sec;
 102 │     int64_t             invite_timeout_ms;
 104 │     /* Match tracking */
 105 │     uint32_t            player_time_ms;
 106 │     game_slot_t         games[CARO_MAX_GAMES];
 107 │     size_t              active_games_count;
 109 │     /* Diagnostics & Instrumentation */
 110 │     int                 diag_interval_sec;
 111 │     int64_t             last_diag_ms;
 112 │     volatile sig_atomic_t diag_requested;
 113 │     uint64_t            diag_db_req_total;
 114 │     uint64_t            diag_db_req_rejected;
 115 │     uint64_t            diag_db_resp_dropped;
 116 │     uint64_t            diag_tx_overflow_drops;
 117 │     uint64_t            diag_rx_errors;
 118 │     uint64_t            diag_frames_processed;
 119 │ } server_t;
 121 │ /* Điểm vào của máy chủ. Các hàm liên mô-đun ở server_internal.h. */
 122 │ int server_init(server_t *srv, const char *host, int port, const char *db_path);
 123 │ int server_run(server_t *srv);
 124 │ void server_stop(server_t *srv);
 125 │ void server_cleanup(server_t *srv);
 126 │ void server_request_diag(server_t *srv);
 128 │ #ifdef __cplusplus
 129 │ }
 130 │ #endif
 131 │ #endif
```

</details>

<details>
<summary>include/session.h · Ba đối tượng liên kết qua ID</summary>

[`include/session.h:1–98`](../include/session.h#L1-L98)

- Dòng 9 · Trạng thái mỗi kết nối ở server.
- Dòng 18 · Lời mời giữ cả hai đầu với cặp slot và generation.
- Dòng 33 · client_conn_t giữ một fd và danh tính của đúng lần kết nối.
- Dòng 41 · RX lưu phần chưa bóc. TX có thêm con trỏ logic cho phần đã gửi.
- Dòng 50 · Hoạt động gần nhất, danh tính và quan hệ tới ván, lời mời.
- Dòng 59 · Số lần sai và thời hạn khóa theo tên.
- Dòng 67 · game_slot_t bao lõi game, các cờ chờ và hai phiên.
- Dòng 83 · Thông tin người đang đi, mất kết nối, đầu hàng và kết quả chờ chốt.

```c
   1 │ #ifndef CARO_SESSION_H
   2 │ #define CARO_SESSION_H
   4 │ #include "protocol.h"
   5 │ #include "game.h"
   6 │ #include <time.h>
   8 │ /* Client connection states */
   9 │ typedef enum {
  10 │     STATE_DISCONNECTED     = 0,
  11 │     STATE_UNAUTHENTICATED  = 1,
  12 │     STATE_IN_LOBBY         = 3,
  13 │     STATE_IN_INVITE        = 4,
  14 │     STATE_IN_GAME          = 5
  15 │ } client_state_t;
  17 │ /* Challenge invite constants and structures */
  18 │ #define SERVER_MAX_INVITES          32
  19 │ #define DEFAULT_INVITE_TIMEOUT_SEC  30
  21 │ typedef struct {
  22 │     uint32_t        invite_id;          /* Monotonic ID (>0) */
  23 │     uint32_t        req_id;             /* Challenger request_id for ERR 302 */
  24 │     int             challenger_idx;     /* Slot in srv->clients */
  25 │     uint32_t        challenger_gen;     /* Generation counter of challenger */
  26 │     int             target_idx;         /* Slot of target in srv->clients */
  27 │     uint32_t        target_gen;         /* Generation counter of target */
  28 │     int64_t         expires_at_ms;      /* Monotonic timestamp in ms for expiration */
  29 │     bool            active;             /* Slot currently in use */
  30 │ } challenge_invite_t;
  32 │ /* Per-client connection context */
  33 │ typedef struct {
  34 │     int             fd;                         /* Socket file descriptor (-1 if empty slot) */
  35 │     uint32_t        generation;                 /* Monotonic generation counter to prevent stale async results */
  36 │     client_state_t  state;                      /* Connection state */
  37 │     char            ip_str[INET6_ADDRSTRLEN];   /* Client IP string */
  38 │     uint16_t        port;                       /* Client port */
  40 │     /* RX Buffer for accumulated framing stream */
  41 │     uint8_t         rx_buf[PROTO_MAX_FRAME_BUFFER];
  42 │     size_t          rx_len;                     /* Current unconsumed bytes in rx_buf */
  44 │     /* TX Buffer for outgoing framed data */
  45 │     uint8_t         tx_buf[PROTO_MAX_FRAME_BUFFER];
  46 │     size_t          tx_len;                     /* Current bytes queued in tx_buf */
  47 │     size_t          tx_offset;                  /* Current bytes already sent in tx_buf (partial write tracking) */
  49 │     /* Activity & Timeout */
  50 │     time_t          last_active_ts;             /* Last activity timestamp for frame timeout detection */
  52 │     /* User identity & session state */
  53 │     uint32_t        user_id;                    /* Authenticated account ID (0 if guest) */
  54 │     char            username[32];               /* Logged in username */
  55 │     uint32_t        current_game_id;            /* Active game ID (0 if none) */
  56 │     uint32_t        pending_invite_id;          /* Active invite ID if STATE_IN_INVITE (0 if none) */
  57 │ } client_conn_t;
  58 │ /* Per-user authentication throttling entry */
  59 │ typedef struct {
  60 │     char            username[32];
  61 │     int             failed_attempts;
  62 │     time_t          lockout_until;
  63 │     time_t          last_attempt_ts;
  64 │ } auth_throttle_entry_t;
  66 │ /* Active match management slot */
  67 │ typedef struct {
  68 │     game_t          game;               /* Pure Caro game engine instance */
  69 │     bool            active;             /* True if slot currently contains an ongoing match */
  70 │     bool            settled;            /* True if match has been concluded (idempotency flag) */
  71 │     bool            pending_create;     /* True while DB_REQ_CREATE_GAME is in flight */
  72 │     bool            pending_move;       /* True while DB_REQ_RECORD_MOVE is in flight */
  73 │     bool            pending_settle;     /* True while DB_REQ_SETTLE_GAME is in flight */
  74 │     int             player_x_idx;       /* Client slot index for Player X */
  75 │     int             player_o_idx;       /* Client slot index for Player O */
  76 │     uint32_t        player_x_gen;       /* Client generation for Player X */
  77 │     uint32_t        player_o_gen;       /* Client generation for Player O */
  78 │     /* Thời gian còn lại khi bắt đầu lượt, đơn vị mili giây. */
  79 │     uint32_t        x_ms, o_ms;
  80 │     int64_t         turn_since_ms;
  81 │     int64_t         timeout_retry_ms;
  82 │     /* Pending move details awaiting DB COMMIT */
  83 │     int             pending_move_idx;
  84 │     uint32_t        pending_move_gen;
  85 │     caro_cell_t     pending_move_stone;
  86 │     /* Freeze just this match while waiting for a second disconnect. */
  87 │     int             pending_disconnect_idx;
  88 │     int64_t         disconnect_deadline_ms;
  89 │     bool            both_disconnected;
  90 │     int             pending_resign_idx;
  91 │     /* Pending settlement metadata awaiting DB COMMIT */
  92 │     char            pending_outcome[16];
  93 │     char            pending_reason[32];
  94 │     uint32_t        pending_winner_uid;
  95 │     char            pending_winner_name[32];
  96 │ } game_slot_t;
  98 │ #endif
```

</details>

<details>
<summary>include/db_messages.h · Công việc và kết quả giữa các luồng</summary>

[`include/db_messages.h:1–88`](../include/db_messages.h#L1-L88)

- Dòng 9 · Phân biệt loại công việc, không phải tên lệnh gửi trên TCP.
- Dòng 20 · Bản sao định tuyến và trường tài khoản cần cho công việc.
- Dòng 28 · Tham số ván, lượt, quân và điều kiện chốt.
- Dòng 43 · Thông tin phân trang.
- Dòng 47 · Phản hồi mang lại danh tính phiên cùng mã trạng thái và dữ liệu.
- Dòng 66 · Thống kê của cả X và O.
- Dòng 77 · Kết quả truy vấn có mảng động. Sau khi đóng khung phải thu hồi.

```c
   1 │ #ifndef CARO_DB_MESSAGES_H
   2 │ #define CARO_DB_MESSAGES_H
   4 │ #include "storage.h"
   6 │ enum { LOGIN_DENIED = -2, LOGIN_DB_ERROR = -4 };
   8 │ /* Dữ liệu chuyển giữa vòng lặp mạng và luồng SQLite. */
   9 │ typedef enum {
  10 │     DB_REQ_REGISTER,
  11 │     DB_REQ_LOGIN,
  12 │     DB_REQ_CREATE_GAME,
  13 │     DB_REQ_RECORD_MOVE,
  14 │     DB_REQ_SETTLE_GAME,
  15 │     DB_REQ_ABORT_GAME,
  16 │     DB_REQ_GET_LEADERBOARD,
  17 │     DB_REQ_GET_GAME_LOG
  18 │ } db_req_type_t;
  20 │ typedef struct {
  21 │     uint32_t        req_id;
  22 │     int             client_idx;
  23 │     uint32_t        generation;
  24 │     db_req_type_t   type;
  25 │     char            username[32];
  26 │     char            password[64];
  27 │     /* game / move / settlement fields */
  28 │     uint32_t        game_id;
  29 │     int             game_slot_idx;
  30 │     uint32_t        player_x_id;
  31 │     uint32_t        player_o_id;
  32 │     uint32_t        seq;
  33 │     uint32_t        move_user_id;
  34 │     char            stone[4];
  35 │     int             row;
  36 │     int             col;
  37 │     uint32_t        winner_id;
  38 │     uint32_t        loser_id;
  39 │     bool            is_draw;
  40 │     char            outcome[16];
  41 │     char            reason[32];
  42 │     /* leaderboard query fields */
  43 │     uint32_t        limit;
  44 │     uint32_t        offset;
  45 │ } db_request_t;
  47 │ typedef struct {
  48 │     uint32_t        req_id;
  49 │     int             client_idx;
  50 │     uint32_t        generation;
  51 │     db_req_type_t   type;
  52 │     int             status_code;    /* 0 on success, error code otherwise */
  53 │     uint32_t        user_id;
  54 │     char            username[32];
  55 │     int             points;
  56 │     int             wins;
  57 │     int             draws;
  58 │     int             losses;
  59 │     /* game / move / settlement fields */
  60 │     uint32_t        game_id;
  61 │     int             game_slot_idx;
  62 │     uint32_t        seq;
  63 │     int             row;
  64 │     int             col;
  65 │     /* post-settlement stats for both players */
  66 │     uint32_t        px_id;
  67 │     int             px_points;
  68 │     int             px_wins;
  69 │     int             px_draws;
  70 │     int             px_losses;
  71 │     uint32_t        po_id;
  72 │     int             po_points;
  73 │     int             po_wins;
  74 │     int             po_draws;
  75 │     int             po_losses;
  76 │     /* heap-allocated leaderboard response */
  77 │     storage_leaderboard_entry_t *lb_entries;
  78 │     uint32_t        lb_count;
  79 │     uint32_t        lb_total;
  80 │     uint32_t        lb_offset;
  81 │     /* heap-allocated game log response */
  82 │     bool            has_game_log;
  83 │     storage_game_summary_t log_summary;
  84 │     storage_move_entry_t *log_moves;
  85 │     uint32_t        log_move_count;
  86 │ } db_response_t;
  88 │ #endif
```

</details>

<details>
<summary>include/game.h · Lõi luật Caro</summary>

[`include/game.h:1–124`](../include/game.h#L1-L124)

- Dòng 13 · Kích thước bàn, độ dài chuỗi thắng và sức chứa trận.
- Dòng 18 · Giá trị ô, trạng thái và kết quả trong RAM.
- Dòng 41 · Thông tin một nước, sau đó là game_t quản lý bàn và lượt.
- Dòng 68 · Các hàm quan sát hoặc thay đổi bàn.

```c
   1 │ #ifndef GAME_H
   2 │ #define GAME_H
   4 │ #include <stdint.h>
   5 │ #include <stdbool.h>
   6 │ #include <stddef.h>
   8 │ #ifdef __cplusplus
   9 │ extern "C" {
  10 │ #endif
  12 │ /* Caro (Gomoku) Board Constants */
  13 │ #define CARO_BOARD_SIZE      15
  14 │ #define CARO_WIN_STREAK      5
  15 │ #define CARO_MAX_GAMES       32
  17 │ /* Cell states */
  18 │ typedef enum {
  19 │     CELL_EMPTY = 0,
  20 │     CELL_X     = 1,
  21 │     CELL_O     = 2
  22 │ } caro_cell_t;
  24 │ /* Game status */
  25 │ typedef enum {
  26 │     GAME_STATUS_WAITING     = 0,
  27 │     GAME_STATUS_IN_PROGRESS = 1,
  28 │     GAME_STATUS_FINISHED    = 2,
  29 │     GAME_STATUS_ABORTED     = 3
  30 │ } game_status_t;
  32 │ /* Game result */
  33 │ typedef enum {
  34 │     GAME_RESULT_NONE  = 0,
  35 │     GAME_RESULT_X_WON = 1,
  36 │     GAME_RESULT_O_WON = 2,
  37 │     GAME_RESULT_DRAW  = 3
  38 │ } game_result_t;
  40 │ /* Single move record */
  41 │ typedef struct {
  42 │     uint32_t    seq;
  43 │     caro_cell_t player;
  44 │     int         row;
  45 │     int         col;
  46 │     uint32_t    timestamp;
  47 │ } caro_move_t;
  49 │ /* Game session state */
  50 │ typedef struct {
  51 │     uint32_t        game_id;
  52 │     game_status_t   status;
  53 │     game_result_t   result;
  55 │     int             player_x_fd;    /* Socket FD of player playing X (goes first) */
  56 │     int             player_o_fd;    /* Socket FD of player playing O */
  57 │     uint32_t        player_x_id;    /* User/Client ID playing X */
  58 │     uint32_t        player_o_id;    /* User/Client ID playing O */
  59 │     char            player_x_name[32];
  60 │     char            player_o_name[32];
  61 │     caro_cell_t     current_turn;   /* CELL_X or CELL_O */
  63 │     caro_cell_t     board[CARO_BOARD_SIZE][CARO_BOARD_SIZE];
  64 │     uint32_t        move_count;
  65 │     uint32_t        expected_seq;   /* Incremented with each valid move, starts at 1 */
  67 │     int             last_row;
  68 │     int             last_col;
  69 │ } game_t;
  71 │ /**
  72 │  * @brief Initialize a new game session between two players.
  73 │  *
  74 │  * Sets player FDs/IDs, resets board, sets current_turn to CELL_X,
  75 │  * sets status to GAME_STATUS_IN_PROGRESS, expected_seq to 1.
  76 │  */
  77 │ void game_init(game_t *game, uint32_t game_id,
  78 │                int player_x_fd, int player_o_fd,
  79 │                uint32_t player_x_id, uint32_t player_o_id);
  81 │ /**
  82 │  * @brief Reset board to all empty cells.
  83 │  */
  84 │ void game_reset_board(game_t *game);
  86 │ /**
  87 │  * @brief Validate whether a move (row, col) is within bounds [0..14] and unoccupied.
  88 │  */
  89 │ bool game_is_valid_move(const game_t *game, int row, int col);
  91 │ /**
  92 │  * @brief Place a move on the board, update turn and check game status.
  93 │  *
  94 │  * @param game Pointer to game session
  95 │  * @param player Player making the move (CELL_X or CELL_O)
  96 │  * @param row Row index (0..14)
  97 │  * @param col Column index (0..14)
  98 │  * @return true if move was applied successfully, false otherwise.
  99 │  */
 100 │ bool game_make_move(game_t *game, caro_cell_t player, int row, int col);
 102 │ /**
 103 │  * @brief Check if placing a piece at (row, col) results in a win (>= 5 consecutive).
 104 │  *
 105 │  * Evaluates 4 directions: horizontal, vertical, main diagonal, anti-diagonal.
 106 │  * Overline rule (>= 6) is considered a win per project specification.
 107 │  */
 108 │ bool game_check_win(const game_t *game, int row, int col);
 110 │ /**
 111 │  * @brief Check if board is full (all 225 cells occupied without a winner -> Draw).
 112 │  */
 113 │ bool game_is_board_full(const game_t *game);
 115 │ /**
 116 │  * @brief Get the cell value at (row, col). Returns CELL_EMPTY if out of bounds.
 117 │  */
 118 │ caro_cell_t game_get_cell(const game_t *game, int row, int col);
 120 │ #ifdef __cplusplus
 121 │ }
 122 │ #endif
 124 │ #endif /* GAME_H */
```

</details>

<details>
<summary>include/storage.h · Dữ liệu trả từ SQLite</summary>

[`include/storage.h:1–89`](../include/storage.h#L1-L89)

- Dòng 9 · Mã trả nội bộ và kích thước đích.
- Dòng 24 · Kiểu bản ghi bảng, ván, nước và API lưu trữ.

```c
   1 │ #ifndef CARO_STORAGE_H
   2 │ #define CARO_STORAGE_H
   4 │ #include <stdint.h>
   5 │ #include <stdbool.h>
   6 │ #include <stddef.h>
   8 │ /* Return Status Codes */
   9 │ #define STORAGE_OK           0
  10 │ #define STORAGE_ERR_GENERIC -1
  11 │ #define STORAGE_ERR_NOTFOUND -2
  12 │ #define STORAGE_ERR_EXISTS   -3
  13 │ #define STORAGE_ERR_BUSY     -4
  14 │ #define STORAGE_ERR_INVALID  -5
  16 │ /* Buffer Limits for Query Structs */
  17 │ #define STORAGE_USERNAME_MAX   64
  18 │ #define STORAGE_STATUS_MAX     16
  19 │ #define STORAGE_OUTCOME_MAX    32
  20 │ #define STORAGE_REASON_MAX     64
  21 │ #define STORAGE_TIMESTAMP_MAX  32
  22 │ #define STORAGE_MAX_MOVES      225
  24 │ typedef struct {
  25 │     uint32_t user_id;
  26 │     uint32_t rank;
  27 │     char     username[STORAGE_USERNAME_MAX];
  28 │     int      points;
  29 │     int      wins;
  30 │     int      draws;
  31 │     int      losses;
  32 │ } storage_leaderboard_entry_t;
  34 │ typedef struct {
  35 │     uint32_t game_id;
  36 │     uint32_t player_x_id;
  37 │     uint32_t player_o_id;
  38 │     uint32_t winner_id; /* 0 if NULL */
  39 │     char     player_x_name[STORAGE_USERNAME_MAX];
  40 │     char     player_o_name[STORAGE_USERNAME_MAX];
  41 │     char     status[STORAGE_STATUS_MAX];
  42 │     char     outcome[STORAGE_OUTCOME_MAX];
  43 │     char     winner_name[STORAGE_USERNAME_MAX]; /* "" if winner_id is NULL */
  44 │     char     reason[STORAGE_REASON_MAX];
  45 │     char     created_at[STORAGE_TIMESTAMP_MAX];
  46 │     char     settled_at[STORAGE_TIMESTAMP_MAX]; /* "" if NULL */
  47 │     uint32_t total_moves;
  48 │ } storage_game_summary_t;
  50 │ typedef struct {
  51 │     uint32_t seq;
  52 │     uint32_t user_id;
  53 │     char     username[STORAGE_USERNAME_MAX];
  54 │     char     stone[4]; /* "X" or "O" */
  55 │     int      row;
  56 │     int      col;
  57 │     char     created_at[STORAGE_TIMESTAMP_MAX];
  58 │ } storage_move_entry_t;
  60 │ /* Lifecycle & Migration */
  61 │ int storage_init(const char *db_path);
  62 │ void storage_close(void);
  63 │ int storage_set_busy_timeout(int ms);
  64 │ int storage_recover_crashed_games(void);
  66 │ /* User & Auth Operations */
  67 │ int storage_register_user(const char *username, const char *salt_hex, const char *hash_hex, uint32_t *out_user_id);
  68 │ int storage_get_user_auth(const char *username, uint32_t *out_user_id, char *out_salt_hex, size_t salt_len, char *out_hash_hex, size_t hash_len);
  69 │ int storage_get_user_stats(uint32_t user_id, int *points, int *wins, int *draws, int *losses);
  70 │ int storage_get_username_by_id(uint32_t user_id, char *username_out, size_t max_len);
  72 │ /* Gameplay Operations */
  73 │ int storage_create_game(uint32_t player_x_id, uint32_t player_o_id, uint32_t *out_game_id);
  74 │ int storage_record_move(uint32_t game_id, uint32_t seq, uint32_t user_id, const char *stone, int row, int col);
  75 │ int storage_settle_game(uint32_t game_id, const char *outcome, const char *reason, uint32_t winner_id, uint32_t loser_id, bool is_draw);
  76 │ int storage_abort_game(uint32_t game_id, const char *reason);
  78 │ /* Ranking & Game Log Queries */
  79 │ int storage_get_leaderboard(uint32_t limit, uint32_t offset,
  80 │                             storage_leaderboard_entry_t *out_entries,
  81 │                             uint32_t max_entries,
  82 │                             uint32_t *out_count, uint32_t *out_total);
  83 │ int storage_get_game_log(uint32_t game_id,
  84 │                          storage_game_summary_t *out_summary,
  85 │                          storage_move_entry_t *out_moves,
  86 │                          uint32_t max_moves,
  87 │                          uint32_t *out_move_count);
  89 │ #endif /* CARO_STORAGE_H */
```

</details>

<details>
<summary>include/auth.h · Kích thước và kết quả xác thực</summary>

[`include/auth.h:1–65`](../include/auth.h#L1-L65)

- Dòng 13 · Trạng thái xác thực cục bộ.
- Dòng 19 · 16 byte salt biểu diễn bằng 32 ký tự hex, 32 byte kết quả bằng 64 ký tự. Mảng C cần thêm NUL.

```c
   1 │ #ifndef AUTH_H
   2 │ #define AUTH_H
   4 │ #include <stddef.h>
   5 │ #include <stdint.h>
   6 │ #include <stdbool.h>
   8 │ #ifdef __cplusplus
   9 │ extern "C" {
  10 │ #endif
  12 │ /* Auth status codes */
  13 │ #define AUTH_OK              0
  14 │ #define AUTH_ERR_INVALID    -1
  15 │ #define AUTH_ERR_RANDOM     -2
  16 │ #define AUTH_ERR_BUFFER     -3
  18 │ /* Buffer & Sizing Constants */
  19 │ #define AUTH_SALT_BYTES      16
  20 │ #define AUTH_SALT_HEX_LEN    32
  21 │ #define AUTH_SALT_STR_SIZE   33  /* 32 hex chars + null terminator */
  23 │ #define AUTH_HASH_BYTES      32
  24 │ #define AUTH_HASH_HEX_LEN    64
  25 │ #define AUTH_HASH_STR_SIZE   65  /* 64 hex chars + null terminator */
  27 │ /**
  28 │  * @brief Generates 16 cryptographically secure random bytes from /dev/urandom
  29 │  *        (or CryptGenRandom on Windows) and encodes them as 32 lowercase hex characters + null terminator.
  30 │  *
  31 │  * @param salt_hex Output buffer of at least 33 bytes.
  32 │  * @param max_len Size of salt_hex buffer (must be >= AUTH_SALT_STR_SIZE).
  33 │  * @return AUTH_OK (0) on success, or AUTH_ERR_* code on failure.
  34 │  */
  35 │ int auth_generate_salt(char *salt_hex, size_t max_len);
  37 │ /**
  38 │  * @brief Computes SHA-256(password + salt_hex) and encodes digest as 64 lowercase
  39 │  *        hex characters + null terminator.
  40 │  *
  41 │  * @param password Plaintext password string.
  42 │  * @param salt_hex 32-character lowercase hex salt.
  43 │  * @param hash_hex Output buffer of at least 65 bytes.
  44 │  * @param max_len Size of hash_hex buffer (must be >= AUTH_HASH_STR_SIZE).
  45 │  * @return AUTH_OK (0) on success, or AUTH_ERR_* code on failure.
  46 │  */
  47 │ int auth_hash_password(const char *password, const char *salt_hex,
  48 │                        char *hash_hex, size_t max_len);
  50 │ /**
  51 │  * @brief Verifies candidate password against stored salt and hash in constant time.
  52 │  *
  53 │  * @param password Plaintext password to test.
  54 │  * @param salt_hex Stored 32-character hex salt.
  55 │  * @param stored_hash_hex Stored 64-character hex hash.
  56 │  * @return true if password matches stored credentials; false otherwise.
  57 │  */
  58 │ bool auth_verify_password(const char *password, const char *salt_hex,
  59 │                           const char *stored_hash_hex);
  61 │ #ifdef __cplusplus
  62 │ }
  63 │ #endif
  65 │ #endif /* AUTH_H */
```

</details>

<details>
<summary>include/sha256.h · API băm dùng trong xác thực</summary>

[`include/sha256.h:1–71`](../include/sha256.h#L1-L71)

- Dòng 1 · Phân tách khai báo thư viện khỏi logic tài khoản. Theo dõi kiểu ngữ cảnh và kích thước mảng đầu ra.

```c
   1 │ #ifndef SHA256_H
   2 │ #define SHA256_H
   4 │ #include <stddef.h>
   5 │ #include <stdint.h>
   7 │ #ifdef __cplusplus
   8 │ extern "C" {
   9 │ #endif
  11 │ #define SHA256_BLOCK_SIZE  64  /* 512-bit block */
  12 │ #define SHA256_DIGEST_SIZE 32  /* 256-bit digest */
  13 │ #define SHA256_HEX_SIZE    65  /* 64 hex characters + null terminator */
  15 │ /**
  16 │  * @brief SHA-256 state context structure.
  17 │  */
  18 │ typedef struct {
  19 │     uint8_t  data[SHA256_BLOCK_SIZE]; /* Incomplete 64-byte block buffer */
  20 │     uint32_t datalen;                 /* Bytes currently held in data buffer */
  21 │     uint64_t bitlen;                  /* Total bits hashed so far */
  22 │     uint32_t state[8];                /* Working state words H0..H7 */
  23 │ } sha256_ctx_t;
  25 │ /**
  26 │  * @brief Initializes SHA-256 context with standard FIPS 180-4 initial hash values.
  27 │  * @param ctx Pointer to sha256_ctx_t to initialize.
  28 │  */
  29 │ void sha256_init(sha256_ctx_t *ctx);
  31 │ /**
  32 │  * @brief Ingests arbitrary input stream into SHA-256 context.
  33 │  * @param ctx Pointer to initialized sha256_ctx_t.
  34 │  * @param data Input byte buffer.
  35 │  * @param len Length of input buffer in bytes.
  36 │  */
  37 │ void sha256_update(sha256_ctx_t *ctx, const void *data, size_t len);
  39 │ /**
  40 │  * @brief Applies FIPS 180-4 padding, processes final block, and outputs 32-byte digest.
  41 │  *        Sanitizes (zeroes) internal context state upon return.
  42 │  * @param ctx Pointer to sha256_ctx_t.
  43 │  * @param hash Output buffer for 32-byte binary digest.
  44 │  */
  45 │ void sha256_final(sha256_ctx_t *ctx, uint8_t hash[SHA256_DIGEST_SIZE]);
  47 │ /**
  48 │  * @brief Convenience helper: one-shot SHA-256 hashing into binary digest.
  49 │  */
  50 │ void sha256_hash(const void *data, size_t len, uint8_t hash[SHA256_DIGEST_SIZE]);
  52 │ /**
  53 │  * @brief Formats 32-byte binary digest into 64 lowercase hex characters + '\0'.
  54 │  * @param hash 32-byte binary digest input.
  55 │  * @param out_hex Output string buffer (must have max_out >= 65).
  56 │  * @param max_out Capacity of out_hex buffer.
  57 │  * @return 0 on success, -1 on invalid parameter or buffer too small.
  58 │  */
  59 │ int sha256_to_hex(const uint8_t hash[SHA256_DIGEST_SIZE], char *out_hex, size_t max_out);
  61 │ /**
  62 │  * @brief Convenience helper: one-shot SHA-256 computation directly to hex string.
  63 │  * @return 0 on success, -1 on failure.
  64 │  */
  65 │ int sha256_hash_hex(const void *data, size_t len, char *out_hex, size_t max_out);
  67 │ #ifdef __cplusplus
  68 │ }
  69 │ #endif
  71 │ #endif /* SHA256_H */
```

</details>

<details>
<summary>src/server/server_internal.h · Giao tiếp giữa các tệp cài đặt server</summary>

[`src/server/server_internal.h:1–79`](../src/server/server_internal.h#L1-L79)

- Dòng 10 · Socket, RX, TX và điểm vào bộ xử lý payload.
- Dòng 21 · Các hàm gửi lệnh và chuỗi bản ghi.
- Dòng 33 · Phiên đăng nhập và lời mời.
- Dòng 41 · Điểm vào quản lý ván cùng các hàm nhận kết quả.
- Dòng 59 · Nhật ký, hàng đợi, pipe và chẩn đoán.

```c
   1 │ #ifndef SERVER_INTERNAL_H
   2 │ #define SERVER_INTERNAL_H
   4 │ #include <stdio.h>
   5 │ #include <stdint.h>
   6 │ #include <stdbool.h>
   7 │ #include "server.h"
   9 │ /* Kết nối và xử lý khung TCP */
  10 │ int server_set_nonblocking(int fd);
  11 │ int server_accept_new_client(server_t *srv);
  12 │ void server_disconnect_client(server_t *srv, int idx, const char *reason);
  13 │ bool server_client_alive(const server_t *srv, int idx, uint32_t gen);
  14 │ int server_handle_client_read(server_t *srv, int idx);
  15 │ int server_process_pending_frames(server_t *srv, int idx);
  16 │ int server_handle_client_write(server_t *srv, int idx);
  17 │ int server_queue_send(server_t *srv, int idx, const uint8_t *data, size_t len);
  18 │ int server_handle_client_payload(server_t *srv, int idx, const char *payload, size_t len);
  20 │ /* Gửi phản hồi và danh sách người chơi */
  21 │ int server_send_payload_str(server_t *srv, int idx, const char *payload);
  22 │ int server_send_err(server_t *srv, int idx, int err_code, const char *reason);
  23 │ int server_send_err_ref(server_t *srv, int idx, uint32_t ref_id, int err_code, const char *reason);
  24 │ int server_send_ok(server_t *srv, int idx, uint32_t req_id, const char *extra_data);
  25 │ int server_send_online_list(server_t *srv, int idx, uint32_t req_id);
  26 │ int server_broadcast_online_list(server_t *srv);
  27 │ void server_send_query_result(server_t *srv, const db_response_t *resp);
  28 │ void server_send_game_log_stream(server_t *srv, int idx, uint32_t req_id,
  29 │                                  const storage_game_summary_t *summary,
  30 │                                  const storage_move_entry_t *moves, uint32_t move_count);
  32 │ /* Tài khoản và lời mời */
  33 │ auth_throttle_entry_t *server_get_throttle_entry(server_t *srv, const char *username);
  34 │ void server_apply_client_result(server_t *srv, const db_response_t *resp);
  35 │ int challenge_create(server_t *srv, int challenger_idx, const char *target_name, uint32_t req_id);
  36 │ int challenge_respond(server_t *srv, int responder_idx, uint32_t invite_id, bool accept);
  37 │ void challenge_check_timeouts(server_t *srv);
  38 │ void challenge_handle_disconnect(server_t *srv, int client_idx);
  40 │ /* Ván đấu: mỗi thao tác ghi đi kèm hàm nhận kết quả từ worker */
  41 │ game_slot_t *server_find_game(server_t *srv, uint32_t game_id);
  42 │ int game_manager_start(server_t *srv, int challenger_idx, int target_idx);
  43 │ void game_created(server_t *srv, const db_response_t *resp);
  44 │ int game_manager_handle_move(server_t *srv, int client_idx, uint32_t game_id, uint32_t seq, int row, int col);
  45 │ void clock_start(server_t *srv, game_slot_t *slot);
  46 │ void clock_resume(server_t *srv, game_slot_t *slot);
  47 │ void clock_pause(server_t *srv, game_slot_t *slot, int64_t now);
  48 │ bool clock_expired(server_t *srv, game_slot_t *slot, int64_t now);
  49 │ int clock_poll_timeout(server_t *srv, int max_wait);
  50 │ void clock_check_all(server_t *srv);
  51 │ void move_recorded(server_t *srv, const db_response_t *resp);
  52 │ int game_manager_conclude(server_t *srv, uint32_t game_id, const char *outcome, const char *reason,
  53 │                           int winner_idx, int loser_idx, bool is_draw);
  54 │ void game_settled(server_t *srv, const db_response_t *resp);
  55 │ void game_manager_handle_disconnect(server_t *srv, int disconnected_idx);
  56 │ void game_check_disconnects(server_t *srv);
  58 │ /* Nhật ký ván đấu */
  59 │ int game_log_init(uint32_t game_id, const char *pX_name, uint32_t pX_id, const char *pO_name, uint32_t pO_id);
  60 │ int game_log_move(uint32_t game_id, uint32_t seq, const char *stone, uint32_t user_id, const char *username, int row, int col);
  61 │ int game_log_conclude(uint32_t game_id, const char *outcome, const char *reason, uint32_t winner_id, const char *winner_name, uint32_t total_moves);
  63 │ /* Hàng đợi SQLite và kênh thông báo cho poll() */
  64 │ int server_queue_db_request(server_t *srv, const db_request_t *req);
  65 │ void *server_db_worker_thread(void *arg);
  66 │ void db_execute(const db_request_t *req, db_response_t *resp);
  67 │ void server_handle_db_responses(server_t *srv);
  68 │ void server_free_db_response_mem(db_response_t *resp);
  69 │ int caro_pipe_create(int fds[2]);
  70 │ void caro_pipe_close(int fds[2]);
  71 │ void caro_pipe_notify(int fd);
  72 │ void caro_pipe_drain(int fd);
  74 │ /* Theo dõi hoạt động */
  75 │ int64_t server_current_time_ms(void);
  76 │ void server_log_event(FILE *stream, const char *tag, const char *fmt, ...);
  77 │ void server_log_diagnostics(server_t *srv, const char *trigger);
  79 │ #endif
```

</details>

<details>
<summary>src/client/client_internal.h · Trạng thái riêng của client</summary>

[`src/client/client_internal.h:1–111`](../src/client/client_internal.h#L1-L111)

- Dòng 11 · Máy trạng thái giao diện.
- Dòng 18 · client_ctx_t giữ UI, socket, bộ đếm yêu cầu và tài khoản.
- Dòng 42 · Thông tin lời mời, ván, lượt và bàn cục bộ.
- Dòng 59 · Loại lệnh chờ và bộ đếm chuỗi trả lời theo truy vấn.
- Dòng 77 · API điều phối giao diện, vào lệnh và xử lý phản hồi.

```c
   1 │ #ifndef CLIENT_INTERNAL_H
   2 │ #define CLIENT_INTERNAL_H
   4 │ #include <stdbool.h>
   5 │ #include <stddef.h>
   6 │ #include <stdint.h>
   8 │ #include "game.h"
   9 │ #include "protocol.h"
  11 │ typedef enum {
  12 │     CLI_STATE_UNAUTHENTICATED = 0,
  13 │     CLI_STATE_IN_LOBBY = 1,
  14 │     CLI_STATE_IN_INVITE = 2,
  15 │     CLI_STATE_IN_GAME = 3
  16 │ } client_cli_state_t;
  18 │ typedef struct {
  19 │     uint32_t x_ms, o_ms;
  20 │     int64_t synced_ms;
  21 │     int x_seconds, o_seconds;
  22 │     char active;
  23 │ } client_clock_t;
  25 │ typedef struct {
  26 │     struct tui *ui;
  27 │     client_clock_t clock;
  28 │     char notice[192];
  29 │     bool move_pending;
  30 │     int sock_fd;
  31 │     client_cli_state_t state;
  32 │     uint32_t req_id_counter;
  34 │     bool logged_in;
  35 │     uint32_t user_id;
  36 │     char username[32];
  37 │     int points;
  38 │     int wins;
  39 │     int draws;
  40 │     int losses;
  42 │     uint32_t pending_invite_id;
  43 │     char pending_user[32];
  45 │     uint32_t current_game_id;
  46 │     caro_cell_t my_stone;
  47 │     caro_cell_t opp_stone;
  48 │     char opponent_name[32];
  49 │     caro_cell_t current_turn;
  50 │     uint32_t expected_seq;
  51 │     caro_cell_t board[CARO_BOARD_SIZE][CARO_BOARD_SIZE];
  52 │     int last_row;
  53 │     int last_col;
  54 │     uint32_t last_seq;
  55 │     caro_cell_t last_stone;
  56 │     bool draw_offered_by_me;
  57 │     bool draw_offered_to_me;
  59 │     proto_cmd_t last_pending_cmd;
  60 │     char pending_username[32];
  62 │     bool lb_active;
  63 │     uint32_t lb_req_id;
  64 │     uint32_t lb_total;
  65 │     uint32_t lb_offset;
  66 │     uint32_t lb_expected_count;
  67 │     uint32_t lb_received_rows;
  69 │     bool glog_active;
  70 │     uint32_t glog_req_id;
  71 │     uint32_t glog_game_id;
  72 │     uint32_t glog_expected_moves;
  73 │     uint32_t glog_received_moves;
  74 │ } client_ctx_t;
  76 │ /* Bàn cờ và giao diện */
  77 │ int client_strcasecmp(const char *a, const char *b);
  78 │ void client_ctx_init(client_ctx_t *ctx, int sock_fd);
  79 │ void client_board_reset(client_ctx_t *ctx);
  80 │ int client_board_apply_move(client_ctx_t *ctx, uint32_t seq, caro_cell_t stone, int row, int col);
  81 │ void client_board_render(const client_ctx_t *ctx);
  82 │ bool client_parse_coordinates(const char *input, int *out_row, int *out_col);
  83 │ void client_print_prompt(const client_ctx_t *ctx);
  84 │ void client_print_help(const client_ctx_t *ctx);
  85 │ void client_display_server_message(client_ctx_t *ctx, const char *payload, size_t len);
  87 │ /* Điểm vào và xử lý lệnh */
  88 │ int client_run_self_test(void);
  89 │ int client_run_interactive_loop(const char *host, int port, bool use_tui);
  90 │ void client_notice(client_ctx_t *ctx, const char *fmt, ...);
  91 │ #ifdef CARO_TUI
  92 │ bool tui_start(client_ctx_t *ctx);
  93 │ void tui_end(client_ctx_t *ctx);
  94 │ void tui_step(client_ctx_t *ctx, bool readable, bool redraw, bool *running);
  95 │ void tui_notice(client_ctx_t *ctx, const char *text);
  96 │ void client_clock_sync(client_clock_t *clock, const protocol_msg_t *msg);
  97 │ bool client_clock_tick(client_clock_t *clock);
  98 │ void tui_event(client_ctx_t *ctx, const protocol_msg_t *msg);
  99 │ #endif
 100 │ void client_request_stop(int sig);
 101 │ int client_dispatch_user_input(client_ctx_t *ctx, char *line, bool *running);
 102 │ int client_parse_rank_args(const char *args, uint32_t *limit, uint32_t *offset, char *err, size_t size);
 103 │ int client_parse_log_args(const char *args, uint32_t *id, char *err, size_t size);
 104 │ int client_query(client_ctx_t *ctx, const char *args, bool ranking);
 105 │ int client_move(client_ctx_t *ctx, const char *coords);
 106 │ int client_match_command(client_ctx_t *ctx, const char *cmd);
 108 │ /* Phản hồi từ server */
 109 │ void client_match_event(client_ctx_t *ctx, const protocol_msg_t *msg);
 110 │ void client_query_event(client_ctx_t *ctx, const protocol_msg_t *msg);
 111 │ #endif
```

</details>

<details>
<summary>src/client/net.h · API kết nối phía người chơi</summary>

[`src/client/net.h:1–30`](../src/client/net.h#L1-L30)

- Dòng 4 · Macro và kiểu dữ liệu từng hệ điều hành.
- Dòng 24 · Các lời gọi tạo kết nối, gửi và thử ping.

```c
   1 │ #ifndef CARO_CLIENT_NET_H
   2 │ #define CARO_CLIENT_NET_H
   4 │ #if defined(_WIN32)
   5 │     #include <winsock2.h>
   6 │     #include <ws2tcpip.h>
   7 │     #include <io.h>
   8 │     #include <conio.h>
   9 │     typedef int socklen_t;
  10 │     #define socket_close closesocket
  11 │     typedef WSAPOLLFD client_pollfd_t;
  12 │     #define client_poll(fds, nfds, timeout) WSAPoll((fds), (nfds), (timeout))
  13 │ #else
  14 │     #include <unistd.h>
  15 │     #include <fcntl.h>
  16 │     #include <arpa/inet.h>
  17 │     #include <sys/socket.h>
  18 │     #include <poll.h>
  19 │     #define socket_close close
  20 │     typedef struct pollfd client_pollfd_t;
  21 │     #define client_poll(fds, nfds, timeout) poll((fds), (nfds), (timeout))
  22 │ #endif
  24 │ int client_net_init(void);
  25 │ void client_net_cleanup(void);
  26 │ int client_connect_tcp(const char *host, int port);
  27 │ int client_send_msg(int sock_fd, const char *payload);
  28 │ int client_run_batch_ping(const char *host, int port, const char *ping_msg, int timeout_ms);
  30 │ #endif
```

</details>

<details>
<summary>src/client/tui/tui.h · Trạng thái hiển thị ncursesw</summary>

[`src/client/tui/tui.h:1–46`](../src/client/tui/tui.h#L1-L46)

- Dòng 9 · Mã màn hình và mã hành động.
- Dòng 16 · Thông số hiển thị và cấu trúc vùng có thể bấm.
- Dòng 27 · Các trường phục vụ vẽ, nhập và giữ dữ liệu từng trang.

```c
   1 │ #ifndef CARO_TUI_H
   2 │ #define CARO_TUI_H
   4 │ #include "client_internal.h"
   5 │ #include <ncursesw/curses.h>
   7 │ void tui_draw(client_ctx_t *ctx);
   9 │ enum view { LOBBY, RANKING, HISTORY };
  10 │ enum action {
  11 │     NONE, USERNAME, PASSWORD, LOGIN, REGISTER, QUIT, REFRESH, RANK, HISTORY_TAB,
  12 │     BACK, PREV, NEXT, LOG_ID, LOOKUP, ACCEPT, DECLINE, DRAW, AGREE, REFUSE,
  13 │     RESIGN, CONFIRM, CANCEL, PLAYER = 100
  14 │ };
  16 │ enum { VIEW_ROWS = 10, UI_HEIGHT = 23, UI_MIN_WIDTH = 52, CELL_WIDTH = 3 };
  18 │ struct hit {
  19 │     int y, x, width, action;
  20 │ };
  22 │ struct player {
  23 │     char name[32];
  24 │     bool free;
  25 │ };
  27 │ /* Coordinates are populated by the renderer, then reused for hit testing. */
  28 │ struct tui {
  29 │     SCREEN *screen;
  30 │     bool mouse, small, confirming;
  31 │     int top, left, width, grid_x, grid_y;
  32 │     struct hit hits[VIEW_ROWS + 12];
  33 │     int hit_count, focus, row, col;
  34 │     char user[32], pass[64], log_id[11];
  35 │     enum view view;
  36 │     struct player players[PROTO_MAX_TOKENS];
  37 │     int player_count, offset;
  38 │     char ranking[VIEW_ROWS][96];
  39 │     int rank_count;
  40 │     char history[CARO_BOARD_SIZE * CARO_BOARD_SIZE][80];
  41 │     int history_count;
  42 │     char history_title[96];
  43 │     uint32_t history_id;
  44 │ };
  46 │ #endif
```

</details>

<details>
<summary>src/storage/storage_internal.h · Tài nguyên SQLite dùng chung</summary>

[`src/storage/storage_internal.h:1–15`](../src/storage/storage_internal.h#L1-L15)

- Dòng 11 · Con trỏ DB và mutex được định nghĩa tại storage/connection.c. extern giúp dùng chung trên các tệp cài đặt.

```c
   1 │ #ifndef CARO_STORAGE_INTERNAL_H
   2 │ #define CARO_STORAGE_INTERNAL_H
   4 │ #include "storage.h"
   5 │ #include <sqlite3.h>
   6 │ #include <pthread.h>
   7 │ #include <string.h>
   8 │ #include <stdio.h>
  10 │ /* Một kết nối cho cả module. Giữ khóa suốt giao dịch, kể cả lúc rollback. */
  11 │ extern sqlite3 *g_db;
  12 │ extern pthread_mutex_t g_storage_mutex;
  13 │ int map_sqlite_err(int rc);
  15 │ #endif
```

</details>

<details>
<summary>schema.sql · Ràng buộc dữ liệu khi lưu ván</summary>

[`schema.sql:1–66`](../schema.sql#L1-L66)

- Dòng 4 · Bật khóa ngoại cho kết nối.
- Dòng 7 · Tên duy nhất, salt, hash và thống kê không âm.
- Dòng 20 · Mỗi ván liên kết hai tài khoản khác nhau. Có thể không có người thắng.
- Dòng 40 · Mỗi nước cần tham chiếu ván, tài khoản, tọa độ, quân và số thứ tự.
- Dòng 49 · Hai ràng buộc độc lập trong phạm vi từng game_id.
- Dòng 54 · Các chỉ mục phục vụ truy vấn và sắp hạng.

```sql
   1 │ -- schema.sql: Database schema for Online Caro (Gomoku) Game Server
   2 │ -- Targeting SQLite3 with Foreign Keys, Cascading Deletion, and Strict Constraints
   4 │ PRAGMA foreign_keys = ON;
   6 │ -- 1. Users & Credentials
   7 │ CREATE TABLE IF NOT EXISTS users (
   8 │     id INTEGER PRIMARY KEY AUTOINCREMENT,
   9 │     username TEXT UNIQUE NOT NULL COLLATE NOCASE,
  10 │     salt TEXT NOT NULL,
  11 │     password_hash TEXT NOT NULL,
  12 │     points INTEGER NOT NULL DEFAULT 0 CHECK (points >= 0),
  13 │     wins INTEGER NOT NULL DEFAULT 0 CHECK (wins >= 0),
  14 │     draws INTEGER NOT NULL DEFAULT 0 CHECK (draws >= 0),
  15 │     losses INTEGER NOT NULL DEFAULT 0 CHECK (losses >= 0),
  16 │     created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP
  17 │ );
  19 │ -- 2. Games (Match Sessions)
  20 │ CREATE TABLE IF NOT EXISTS games (
  21 │     id INTEGER PRIMARY KEY AUTOINCREMENT,
  22 │     player_x_id INTEGER NOT NULL REFERENCES users (id),
  23 │     player_o_id INTEGER NOT NULL REFERENCES users (id),
  24 │     status TEXT NOT NULL DEFAULT 'ONGOING' CHECK (
  25 │         status IN (
  26 │             'ONGOING',
  27 │             'FINISHED',
  28 │             'INTERRUPTED'
  29 │         )
  30 │     ),
  31 │     outcome TEXT,
  32 │     reason TEXT,
  33 │     winner_id INTEGER REFERENCES users (id),
  34 │     created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
  35 │     settled_at DATETIME,
  36 │     CHECK (player_x_id <> player_o_id)
  37 │ );
  39 │ -- 3. Moves (Match Placement Log)
  40 │ CREATE TABLE IF NOT EXISTS moves (
  41 │     id INTEGER PRIMARY KEY AUTOINCREMENT,
  42 │     game_id INTEGER NOT NULL REFERENCES games (id) ON DELETE CASCADE,
  43 │     seq INTEGER NOT NULL CHECK (seq BETWEEN 1 AND 225),
  44 │     user_id INTEGER NOT NULL REFERENCES users (id),
  45 │     stone TEXT NOT NULL CHECK (stone IN ('X', 'O')),
  46 │     row INTEGER NOT NULL CHECK (row BETWEEN 0 AND 14),
  47 │     col INTEGER NOT NULL CHECK (col BETWEEN 0 AND 14),
  48 │     created_at DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,
  49 │     UNIQUE (game_id, seq),
  50 │     UNIQUE (game_id, row, col)
  51 │ );
  53 │ -- 4. Optimization & Lookup Indexes
  54 │ CREATE INDEX IF NOT EXISTS idx_users_username ON users (username);
  56 │ CREATE INDEX IF NOT EXISTS idx_users_ranking ON users (
  57 │     points DESC,
  58 │     wins DESC,
  59 │     username ASC
  60 │ );
  62 │ CREATE INDEX IF NOT EXISTS idx_games_players ON games (player_x_id, player_o_id);
  64 │ CREATE INDEX IF NOT EXISTS idx_games_status ON games (status);
  66 │ CREATE INDEX IF NOT EXISTS idx_moves_game_seq ON moves (game_id, seq);
```

</details>

<details>
<summary>Makefile · Liên kết các mô đun</summary>

[`Makefile:1–190`](../Makefile#L1-L190)

- Dòng 5 · Cờ C11, cảnh báo và đường dẫn header.
- Dòng 14 · Các tên chương trình và lệnh phụ thuộc hệ điều hành.
- Dòng 49 · Liệt kê rõ các tệp đối tượng đang dùng. Mã lịch sử không đi vào bản build.
- Dòng 66 · Linux mặc định bật TUI và liên kết ncursesw.
- Dòng 83 · Nhóm test, bộ các tệp đối tượng và thư mục cần tạo.
- Dòng 97 · make all tạo chương trình và chạy unit test. sanitize chọn cờ kiểm tra bộ nhớ.
- Dòng 112 · Các đích server, client, kiểm thử TUI và kiểm thử đơn vị.
- Dòng 148 · Server liên kết SQLite và pthread. Client nhận thư viện giao diện theo cấu hình.
- Dòng 172 · Quy tắc biên dịch từng tệp và sinh phụ thuộc.
- Dòng 185 · Nhúng schema vào header trước khi biên dịch connection.c.

```makefile
   1 │ # ==============================================================================
   2 │ # Makefile - Online Caro Game in C (POSIX C11)
   3 │ # ==============================================================================
   5 │ CC ?= gcc
   6 │ CFLAGS := -Wall -Wextra -std=c11 -pedantic -O2
   7 │ LDFLAGS :=
   9 │ BIN_DIR   := bin
  10 │ BUILD_DIR := build
  12 │ CPPFLAGS += -Iinclude -Isrc/client -Isrc/server -Itests/unit -Ibuild -D_POSIX_C_SOURCE=200809L
  14 │ ifeq ($(OS),Windows_NT)
  15 │     PYTHON ?= python
  16 │     SERVER_BIN := $(BIN_DIR)/caro_server.exe
  17 │     CLIENT_BIN := $(BIN_DIR)/caro_client.exe
  18 │     TEST_BIN   := $(BIN_DIR)/test_protocol.exe
  19 │     TEST_GAME_BIN := $(BIN_DIR)/test_game.exe
  20 │     TEST_STORAGE_BIN := $(BIN_DIR)/test_storage.exe
  21 │     TEST_AUTH_BIN := $(BIN_DIR)/test_auth.exe
  22 │     LDFLAGS    += -lws2_32
  23 │     RUN_TEST   = $(subst /,\,$(TEST_BIN))
  24 │     RUN_TEST_GAME = $(subst /,\,$(TEST_GAME_BIN))
  25 │     RUN_TEST_STORAGE = $(subst /,\,$(TEST_STORAGE_BIN))
  26 │     RUN_TEST_AUTH = $(subst /,\,$(TEST_AUTH_BIN))
  27 │ define DO_CLEAN
  28 │ 	@if exist $(subst /,\,$(BUILD_DIR)) rmdir /S /Q $(subst /,\,$(BUILD_DIR))
  29 │ 	@if exist $(subst /,\,$(BIN_DIR)) rmdir /S /Q $(subst /,\,$(BIN_DIR))
  30 │ endef
  31 │ else
  32 │     PYTHON ?= python3
  33 │     SERVER_BIN := $(BIN_DIR)/caro_server
  34 │     CLIENT_BIN := $(BIN_DIR)/caro_client
  35 │     TEST_BIN   := $(BIN_DIR)/test_protocol
  36 │     TEST_GAME_BIN := $(BIN_DIR)/test_game
  37 │     TEST_STORAGE_BIN := $(BIN_DIR)/test_storage
  38 │     TEST_AUTH_BIN := $(BIN_DIR)/test_auth
  39 │     RUN_TEST   = ./$(TEST_BIN)
  40 │     RUN_TEST_GAME = ./$(TEST_GAME_BIN)
  41 │     RUN_TEST_STORAGE = ./$(TEST_STORAGE_BIN)
  42 │     RUN_TEST_AUTH = ./$(TEST_AUTH_BIN)
  43 │ define DO_CLEAN
  44 │ 	@rm -rf $(BUILD_DIR) $(BIN_DIR)
  45 │ endef
  46 │ endif
  48 │ # Mỗi tệp .o trong build/ có cùng đường dẫn con với mã nguồn trong src/ hoặc tests/.
  49 │ PROTO_OBJS := $(addprefix build/common/,protocol.o frame.o encode.o decode.o)
  50 │ STORAGE_OBJS := $(addprefix build/storage/,connection.o users.o games.o queries.o settlement.o)
  52 │ SERVER_OBJS := $(addprefix build/server/, \
  53 │     main.o server.o diagnostics.o commands.o responses.o \
  54 │     network/event_loop.o network/connections.o network/io.o \
  55 │     lobby/auth.o lobby/account_results.o lobby/presence.o lobby/challenge.o \
  56 │     game/game.o game/match_start.o game/match_clock.o game/match_move.o game/match_end.o game/match_log.o \
  57 │     db/db_queue.o db/db_notify.o db/db_jobs.o)
  58 │ SERVER_OBJS += $(PROTO_OBJS) build/common/sha256.o $(STORAGE_OBJS)
  60 │ CLIENT_OBJS := $(addprefix build/client/, \
  61 │     main.o interactive.o net.o board.o menu.o \
  62 │     commands/commands.o commands/match_commands.o commands/queries.o \
  63 │     events/events.o events/match_events.o events/query_events.o)
  64 │ CLIENT_OBJS += $(PROTO_OBJS) build/tests/unit/client/client_selftest.o build/tests/unit/client/client_messages.o
  66 │ ifneq ($(OS),Windows_NT)
  67 │     TUI ?= 1
  68 │ endif
  69 │ ifeq ($(TUI),1)
  70 │     CPPFLAGS += -DCARO_TUI -D_XOPEN_SOURCE_EXTENDED
  71 │     CLIENT_OBJS += build/client/tui/tui.o build/client/tui/tui_draw.o
  72 │     CLIENT_LIBS += -lncursesw
  73 │     TUI_TEST := tests/test_tui.py
  74 │ else ifeq ($(TUI),ansi)
  75 │     CPPFLAGS += -DCARO_TUI
  76 │     CLIENT_OBJS += $(addprefix build/client/ansi/,tui_terminal.o tui_actions.o tui_board.o tui_draw.o tui_events.o tui_input.o)
  77 │     TUI_TEST := tests/test_tui_ansi.py
  78 │ endif
  79 │ ifneq ($(TUI_TEST),)
  80 │     CLIENT_OBJS += build/client/clock.o
  81 │ endif
  83 │ TEST_OBJS := $(addprefix build/tests/unit/protocol/,test_protocol.o protocol_framing.o protocol_parsing.o protocol_queries.o) \
  84 │              $(PROTO_OBJS)
  85 │ TEST_GAME_OBJS := $(addprefix build/tests/unit/game/,test_game.o game_rules.o game_wins.o game_end.o) \
  86 │                   build/server/game/game.o
  87 │ TEST_STORAGE_OBJS := $(addprefix build/tests/unit/storage/,test_storage.o storage_basic.o storage_queries.o \
  88 │                       storage_settlement.o storage_recovery.o) $(STORAGE_OBJS)
  89 │ TEST_AUTH_OBJS := build/tests/unit/auth/test_auth.o build/server/lobby/auth.o build/common/sha256.o $(STORAGE_OBJS)
  91 │ ALL_OBJS := $(sort $(SERVER_OBJS) $(CLIENT_OBJS) $(TEST_OBJS) $(TEST_GAME_OBJS) $(TEST_STORAGE_OBJS) $(TEST_AUTH_OBJS))
  92 │ OUTPUT_DIRS := $(BIN_DIR) $(sort $(patsubst %/,%,$(dir $(ALL_OBJS))))
  94 │ .PHONY: all server client test test_game test_storage test_auth test_tui test_clock sanitize clean dirs
  95 │ .SECONDARY:
  97 │ all: dirs server client test
  99 │ sanitize:
 100 │ 	$(MAKE) clean
 101 │ 	$(MAKE) all CFLAGS="-Wall -Wextra -std=c11 -pedantic -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie" LDFLAGS="-fsanitize=address,undefined -no-pie"
 103 │ dirs: $(OUTPUT_DIRS)
 105 │ $(OUTPUT_DIRS):
 106 │ ifeq ($(OS),Windows_NT)
 107 │ 	@if not exist "$(subst /,\,$@)" mkdir "$(subst /,\,$@)"
 108 │ else
 109 │ 	@mkdir -p "$@"
 110 │ endif
 112 │ server: dirs $(SERVER_BIN)
 114 │ client: dirs $(CLIENT_BIN)
 116 │ test_tui: server client
 117 │ ifeq ($(TUI_TEST),)
 118 │ 	$(error Choose TUI=1 or TUI=ansi for test_tui)
 119 │ else
 120 │ 	$(PYTHON) $(TUI_TEST)
 121 │ endif
 123 │ test_clock: server
 124 │ 	$(PYTHON) tests/test_clock.py
 126 │ test: dirs $(TEST_BIN) $(TEST_GAME_BIN) $(TEST_STORAGE_BIN) $(TEST_AUTH_BIN)
 127 │ 	@echo [TEST] Executing $(TEST_BIN)...
 128 │ 	@$(RUN_TEST)
 129 │ 	@echo [TEST] Executing $(TEST_GAME_BIN)...
 130 │ 	@$(RUN_TEST_GAME)
 131 │ 	@echo [TEST] Executing $(TEST_STORAGE_BIN)...
 132 │ 	@$(RUN_TEST_STORAGE)
 133 │ 	@echo [TEST] Executing $(TEST_AUTH_BIN)...
 134 │ 	@$(RUN_TEST_AUTH)
 136 │ test_game: dirs $(TEST_GAME_BIN)
 137 │ 	@echo [TEST] Executing $(TEST_GAME_BIN)...
 138 │ 	@$(RUN_TEST_GAME)
 140 │ test_storage: dirs $(TEST_STORAGE_BIN)
 141 │ 	@echo [TEST] Executing $(TEST_STORAGE_BIN)...
 142 │ 	@$(RUN_TEST_STORAGE)
 144 │ test_auth: dirs $(TEST_AUTH_BIN)
 145 │ 	@echo [TEST] Executing $(TEST_AUTH_BIN)...
 146 │ 	@$(RUN_TEST_AUTH)
 148 │ $(SERVER_BIN): $(SERVER_OBJS)
 149 │ 	@echo [LD] $@
 150 │ 	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) -lsqlite3 -lpthread
 152 │ $(CLIENT_BIN): $(CLIENT_OBJS)
 153 │ 	@echo [LD] $@
 154 │ 	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) $(CLIENT_LIBS)
 156 │ $(TEST_BIN): $(TEST_OBJS)
 157 │ 	@echo [LD] $@
 158 │ 	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
 160 │ $(TEST_GAME_BIN): $(TEST_GAME_OBJS)
 161 │ 	@echo [LD] $@
 162 │ 	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS)
 164 │ $(TEST_STORAGE_BIN): $(TEST_STORAGE_OBJS)
 165 │ 	@echo [LD] $@
 166 │ 	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) -lsqlite3 -lpthread
 168 │ $(TEST_AUTH_BIN): $(TEST_AUTH_OBJS)
 169 │ 	@echo [LD] $@
 170 │ 	$(CC) $(CFLAGS) $^ -o $@ $(LDFLAGS) -lsqlite3 -lpthread
 172 │ $(BUILD_DIR)/%.o: src/%.c Makefile | dirs
 173 │ 	@echo [CC] $<
 174 │ 	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
 176 │ $(BUILD_DIR)/tests/%.o: tests/%.c Makefile | dirs
 177 │ 	@echo [CC] $<
 178 │ 	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c $< -o $@
 180 │ clean:
 181 │ 	@echo [CLEAN] Removing build and binary directories...
 182 │ 	$(DO_CLEAN)
 183 │ 	@echo [OK] Clean completed.
 185 │ build/storage/connection.o: build/schema_sql.h
 186 │ build/schema_sql.h: schema.sql tools/embed_schema.py | dirs
 187 │ 	$(PYTHON) tools/embed_schema.py
 189 │ # Chỉ đọc phụ thuộc của các module đang dùng, kể cả khi build/ có file .d cũ.
 190 │ -include $(ALL_OBJS:.o=.d)
```

</details>

<details>
<summary>tools/embed_schema.py · Cách đưa schema vào chương trình</summary>

[`tools/embed_schema.py:1–9`](../tools/embed_schema.py#L1-L9)

- Dòng 5 · Đọc SQL, escape từng dòng dưới dạng chuỗi và ghi vào build/schema_sql.h. Sửa schema.sql gốc khi cần thay bảng.

```python
   1 │ """Tạo chuỗi C từ schema.sql để server chạy được ở mọi thư mục."""
   2 │ import json
   3 │ from pathlib import Path
   5 │ sql = Path("schema.sql").read_text(encoding="utf-8")
   6 │ lines = [json.dumps(line, ensure_ascii=False) for line in sql.splitlines(keepends=True)]
   7 │ Path("build/schema_sql.h").write_text(
   8 │     "static const char SCHEMA_DDL[] =\n" + "\n".join(lines) + ";\n", encoding="utf-8"
   9 │ )
```

</details>

<details>
<summary>Dockerfile · Môi trường kiểm thử Linux</summary>

[`Dockerfile:1–16`](../Dockerfile#L1-L16)

- Dòng 1 · Debian và các gói biên dịch, SQLite, ncursesw và kiểm thử.
- Dòng 6 · Thiết lập UTF-8, TERM, thư mục làm việc và người dùng.
- Dòng 10 · Chỉ đưa các đầu vào build vào image.
- Dòng 15 · Xử lý CRLF, build và tự kiểm thử, sau đó khai báo lệnh server mặc định.

```dockerfile
   1 │ FROM debian:bookworm-slim
   2 │ RUN apt-get update && apt-get install -y --no-install-recommends \
   3 │     build-essential libsqlite3-dev libncurses-dev ncurses-base \
   4 │     python3 python3-pyte iproute2 procps psmisc \
   5 │     && rm -rf /var/lib/apt/lists/*
   6 │ ENV LANG=C.UTF-8 TERM=xterm-256color
   7 │ WORKDIR /opt/caro
   8 │ RUN chown 1000:1000 /opt/caro
   9 │ USER 1000:1000
  10 │ COPY --chown=1000:1000 Makefile schema.sql ./
  11 │ COPY --chown=1000:1000 tools/ tools/
  12 │ COPY --chown=1000:1000 include/ include/
  13 │ COPY --chown=1000:1000 src/ src/
  14 │ COPY --chown=1000:1000 tests/ tests/
  15 │ RUN sed -i 's/\r$//' tests/*.sh tests/extra/*.sh && make -j2 all && ./bin/caro_client --test
  16 │ CMD ["./bin/caro_server", "-h", "127.0.0.1", "-d", "demo.db"]
```

</details>

### Khai báo của giao diện ANSI

[`src/client/ansi/tui.h`](../src/client/ansi/tui.h) lưu tọa độ vùng bấm và chuỗi phím đang ghép. [`tui_draw.h`](../src/client/ansi/tui_draw.h) khai báo màu và hàm vẽ. Dùng `make clean && make TUI=ansi all` để biên dịch biến thể này trên Linux. Bản mặc định dùng ncursesw và hỗ trợ tra lịch sử trong sảnh.

### Tra cứu hàm trong bộ kiểm thử

Phần này là chỉ mục đi thẳng tới định nghĩa trong bộ unit, client, TUI và các mốc G1–G5. Các bài test dùng để chứng minh hành vi. Lời giải thích chi tiết từng hàm của chương trình chạy nằm ở mục 12. Với mỗi test hãy tìm ba điểm trước khi đọc chi tiết. Dữ liệu được dựng ra sao, lệnh nào được gửi và điều kiện assert nào quyết định đạt.

<details>
<summary>tests/g2/commands.py · 3 hàm</summary>

[`_assert_parser_rejection` · 6](../tests/g2/commands.py#L6) · [`run_parser_rejection_tests` · 32](../tests/g2/commands.py#L32) · [`run_client_cli_tests` · 62](../tests/g2/commands.py#L62)

</details>

<details>
<summary>tests/g2/connections.py · 7 hàm</summary>

[`run_bot_20_concurrent_workloads` · 8](../tests/g2/connections.py#L8) · [`worker_rapid_ping` · 18](../tests/g2/connections.py#L18) · [`worker_fragmented_stream` · 38](../tests/g2/connections.py#L38) · [`worker_coalesced_burst` · 58](../tests/g2/connections.py#L58) · [`worker_slow_drip` · 76](../tests/g2/connections.py#L76) · [`run_bot_connection_storm` · 132](../tests/g2/connections.py#L132) · [`run_fd_baseline_recovery_and_canaries` · 161](../tests/g2/connections.py#L161)

</details>

<details>
<summary>tests/g2/framing.py · 11 hàm</summary>

[`run_edge_split_header_1_3` · 6](../tests/g2/framing.py#L6) · [`run_edge_split_header_2_2` · 32](../tests/g2/framing.py#L32) · [`run_edge_split_header_and_payload` · 58](../tests/g2/framing.py#L58) · [`run_edge_extreme_body_fragmentation` · 86](../tests/g2/framing.py#L86) · [`run_edge_coalesced_frames` · 112](../tests/g2/framing.py#L112) · [`run_edge_coalesced_with_partial_tail` · 142](../tests/g2/framing.py#L142) · [`run_edge_oversized_header` · 176](../tests/g2/framing.py#L176) · [`run_edge_oversized_4kb_header` · 203](../tests/g2/framing.py#L203) · [`run_edge_zero_length_header` · 227](../tests/g2/framing.py#L227) · [`run_edge_missing_newline` · 251](../tests/g2/framing.py#L251) · [`run_edge_incomplete_header_sudden_close` · 276](../tests/g2/framing.py#L276)

</details>

<details>
<summary>tests/g2/support.py · 5 hàm</summary>

[`__init__` · 15](../tests/g2/support.py#L15) · [`log` · 20](../tests/g2/support.py#L20) · [`raw_log` · 30](../tests/g2/support.py#L30) · [`close` · 35](../tests/g2/support.py#L35) · [`__init__` · 41](../tests/g2/support.py#L41)

</details>

<details>
<summary>tests/g3/boundaries.py · 1 hàm</summary>

[`run_tier2_boundary_corner` · 6](../tests/g3/boundaries.py#L6)

</details>

<details>
<summary>tests/g3/client.py · 27 hàm</summary>

[`__init__` · 17](../tests/g3/client.py#L17) · [`connect` · 33](../tests/g3/client.py#L33) · [`_reader_loop` · 41](../tests/g3/client.py#L41) · [`pack_frame` · 74](../tests/g3/client.py#L74) · [`send_raw` · 81](../tests/g3/client.py#L81) · [`next_req_id` · 87](../tests/g3/client.py#L87) · [`drain_queue` · 91](../tests/g3/client.py#L91) · [`get_received_msgs` · 100](../tests/g3/client.py#L100) · [`clear_received_msgs` · 105](../tests/g3/client.py#L105) · [`wait_for_msg` · 110](../tests/g3/client.py#L110) · [`wait_for_cmd_or_err` · 170](../tests/g3/client.py#L170) · [`parse_err` · 214](../tests/g3/client.py#L214) · [`register` · 243](../tests/g3/client.py#L243) · [`login` · 251](../tests/g3/client.py#L251) · [`challenge` · 265](../tests/g3/client.py#L265) · [`wait_for_challenge_req` · 273](../tests/g3/client.py#L273) · [`respond_challenge` · 289](../tests/g3/client.py#L289) · [`wait_for_game_start` · 293](../tests/g3/client.py#L293) · [`send_move` · 307](../tests/g3/client.py#L307) · [`wait_for_move_broadcast` · 314](../tests/g3/client.py#L314) · [`pred` · 315](../tests/g3/client.py#L315) · [`resign` · 331](../tests/g3/client.py#L331) · [`offer_draw` · 334](../tests/g3/client.py#L334) · [`respond_draw` · 337](../tests/g3/client.py#L337) · [`wait_for_game_over` · 341](../tests/g3/client.py#L341) · [`pred` · 342](../tests/g3/client.py#L342) · [`close` · 352](../tests/g3/client.py#L352)

</details>

<details>
<summary>tests/g3/features.py · 1 hàm</summary>

[`run_tier1_features` · 5](../tests/g3/features.py#L5)

</details>

<details>
<summary>tests/g3/interactions.py · 1 hàm</summary>

[`run_tier3_cross_features` · 7](../tests/g3/interactions.py#L7)

</details>

<details>
<summary>tests/g3/parallel.py · 1 hàm</summary>

[`run_tier4_real_world` · 6](../tests/g3/parallel.py#L6)

</details>

<details>
<summary>tests/g3/support.py · 5 hàm</summary>

[`__init__` · 16](../tests/g3/support.py#L16) · [`log` · 21](../tests/g3/support.py#L21) · [`raw_log` · 31](../tests/g3/support.py#L31) · [`close` · 36](../tests/g3/support.py#L36) · [`__init__` · 43](../tests/g3/support.py#L43)

</details>

<details>
<summary>tests/g4/cli.py · 10 hàm</summary>

[`__init__` · 11](../tests/g4/cli.py#L11) · [`start` · 20](../tests/g4/cli.py#L20) · [`_read_loop` · 31](../tests/g4/cli.py#L31) · [`mark` · 46](../tests/g4/cli.py#L46) · [`get_output` · 50](../tests/g4/cli.py#L50) · [`send_line` · 54](../tests/g4/cli.py#L54) · [`close_stdin` · 60](../tests/g4/cli.py#L60) · [`wait_for_regex` · 68](../tests/g4/cli.py#L68) · [`wait_exit` · 81](../tests/g4/cli.py#L81) · [`terminate` · 89](../tests/g4/cli.py#L89)

</details>

<details>
<summary>tests/g4/client.py · 38 hàm</summary>

[`__init__` · 11](../tests/g4/client.py#L11) · [`connect` · 29](../tests/g4/client.py#L29) · [`_reader_loop` · 38](../tests/g4/client.py#L38) · [`pack_frame` · 70](../tests/g4/client.py#L70) · [`send_raw` · 76](../tests/g4/client.py#L76) · [`send_raw_bytes` · 81](../tests/g4/client.py#L81) · [`next_req_id` · 86](../tests/g4/client.py#L86) · [`drain_queue` · 90](../tests/g4/client.py#L90) · [`get_received_msgs` · 100](../tests/g4/client.py#L100) · [`get_frame_sizes` · 104](../tests/g4/client.py#L104) · [`clear_received_msgs` · 108](../tests/g4/client.py#L108) · [`wait_for_msg` · 113](../tests/g4/client.py#L113) · [`wait_for_cmd_or_err` · 161](../tests/g4/client.py#L161) · [`parse_err` · 201](../tests/g4/client.py#L201) · [`ping` · 228](../tests/g4/client.py#L228) · [`register` · 232](../tests/g4/client.py#L232) · [`login` · 245](../tests/g4/client.py#L245) · [`get_online` · 259](../tests/g4/client.py#L259) · [`challenge` · 274](../tests/g4/client.py#L274) · [`wait_for_challenge_req` · 282](../tests/g4/client.py#L282) · [`respond_challenge` · 293](../tests/g4/client.py#L293) · [`wait_for_game_start` · 296](../tests/g4/client.py#L296) · [`send_move` · 310](../tests/g4/client.py#L310) · [`wait_for_move_broadcast` · 317](../tests/g4/client.py#L317) · [`pred` · 320](../tests/g4/client.py#L320) · [`resign` · 328](../tests/g4/client.py#L328) · [`offer_draw` · 331](../tests/g4/client.py#L331) · [`respond_draw` · 334](../tests/g4/client.py#L334) · [`wait_for_game_over` · 337](../tests/g4/client.py#L337) · [`pred` · 338](../tests/g4/client.py#L338) · [`get_leaderboard` · 342](../tests/g4/client.py#L342) · [`collect_game_log` · 391](../tests/g4/client.py#L391) · [`match_hdr_or_err` · 394](../tests/g4/client.py#L394) · [`match_move_or_end` · 423](../tests/g4/client.py#L423) · [`get_game_log` · 460](../tests/g4/client.py#L460) · [`wait_for_stats_update` · 467](../tests/g4/client.py#L467) · [`abrupt_close` · 476](../tests/g4/client.py#L476) · [`close` · 492](../tests/g4/client.py#L492)

</details>

<details>
<summary>tests/g4/support.py · 19 hàm</summary>

[`__init__` · 107](../tests/g4/support.py#L107) · [`log` · 112](../tests/g4/support.py#L112) · [`raw_log` · 122](../tests/g4/support.py#L122) · [`close` · 127](../tests/g4/support.py#L127) · [`__init__` · 134](../tests/g4/support.py#L134) · [`build_225_draw_moves` · 143](../tests/g4/support.py#L143) · [`verify_no_five_in_a_row` · 168](../tests/g4/support.py#L168) · [`get_open_fd_count` · 189](../tests/g4/support.py#L189) · [`__init__` · 200](../tests/g4/support.py#L200) · [`_connect` · 203](../tests/g4/support.py#L203) · [`get_user` · 206](../tests/g4/support.py#L206) · [`get_user_by_id` · 218](../tests/g4/support.py#L218) · [`count_users` · 229](../tests/g4/support.py#L229) · [`get_leaderboard_all` · 241](../tests/g4/support.py#L241) · [`get_game` · 252](../tests/g4/support.py#L252) · [`get_moves` · 264](../tests/g4/support.py#L264) · [`__init__` · 280](../tests/g4/support.py#L280) · [`acquire` · 284](../tests/g4/support.py#L284) · [`release` · 288](../tests/g4/support.py#L288)

</details>

<details>
<summary>tests/g4/t1_accounts.py · 5 hàm</summary>

[`case_t1_f1_01` · 7](../tests/g4/t1_accounts.py#L7) · [`case_t1_f1_02` · 29](../tests/g4/t1_accounts.py#L29) · [`case_t1_f1_03` · 50](../tests/g4/t1_accounts.py#L50) · [`case_t1_f1_04` · 73](../tests/g4/t1_accounts.py#L73) · [`case_t1_f1_05` · 114](../tests/g4/t1_accounts.py#L114)

</details>

<details>
<summary>tests/g4/t1_cli.py · 7 hàm</summary>

[`case_t1_f5_01` · 7](../tests/g4/t1_cli.py#L7) · [`case_t1_f5_02` · 37](../tests/g4/t1_cli.py#L37) · [`case_t1_f5_03` · 82](../tests/g4/t1_cli.py#L82) · [`case_t1_f5_04` · 135](../tests/g4/t1_cli.py#L135) · [`case_t1_f5_05` · 180](../tests/g4/t1_cli.py#L180) · [`case_t1_f5_06` · 235](../tests/g4/t1_cli.py#L235) · [`case_t1_f5_07` · 327](../tests/g4/t1_cli.py#L327)

</details>

<details>
<summary>tests/g4/t1_history.py · 5 hàm</summary>

[`case_t1_f4_01` · 5](../tests/g4/t1_history.py#L5) · [`case_t1_f4_02` · 33](../tests/g4/t1_history.py#L33) · [`case_t1_f4_03` · 66](../tests/g4/t1_history.py#L66) · [`case_t1_f4_04` · 90](../tests/g4/t1_history.py#L90) · [`case_t1_f4_05` · 115](../tests/g4/t1_history.py#L115)

</details>

<details>
<summary>tests/g4/t1_matches.py · 5 hàm</summary>

[`case_t1_f2_01` · 5](../tests/g4/t1_matches.py#L5) · [`case_t1_f2_02` · 35](../tests/g4/t1_matches.py#L35) · [`case_t1_f2_03` · 66](../tests/g4/t1_matches.py#L66) · [`case_t1_f2_04` · 100](../tests/g4/t1_matches.py#L100) · [`case_t1_f2_05` · 137](../tests/g4/t1_matches.py#L137)

</details>

<details>
<summary>tests/g4/t1_ranking.py · 5 hàm</summary>

[`case_t1_f3_01` · 5](../tests/g4/t1_ranking.py#L5) · [`case_t1_f3_02` · 36](../tests/g4/t1_ranking.py#L36) · [`case_t1_f3_03` · 79](../tests/g4/t1_ranking.py#L79) · [`case_t1_f3_04` · 125](../tests/g4/t1_ranking.py#L125) · [`case_t1_f3_05` · 156](../tests/g4/t1_ranking.py#L156)

</details>

<details>
<summary>tests/g4/t2_accounts.py · 6 hàm</summary>

[`case_t2_f1_01` · 9](../tests/g4/t2_accounts.py#L9) · [`case_t2_f1_02` · 34](../tests/g4/t2_accounts.py#L34) · [`case_t2_f1_03` · 57](../tests/g4/t2_accounts.py#L57) · [`case_t2_f1_04` · 82](../tests/g4/t2_accounts.py#L82) · [`case_t2_f1_05` · 106](../tests/g4/t2_accounts.py#L106) · [`case_t2_f1_06` · 170](../tests/g4/t2_accounts.py#L170)

</details>

<details>
<summary>tests/g4/t2_cli.py · 6 hàm</summary>

[`case_t2_f5_01` · 6](../tests/g4/t2_cli.py#L6) · [`case_t2_f5_02` · 55](../tests/g4/t2_cli.py#L55) · [`case_t2_f5_03` · 114](../tests/g4/t2_cli.py#L114) · [`case_t2_f5_04` · 144](../tests/g4/t2_cli.py#L144) · [`case_t2_f5_05` · 183](../tests/g4/t2_cli.py#L183) · [`case_t2_f5_06` · 221](../tests/g4/t2_cli.py#L221)

</details>

<details>
<summary>tests/g4/t2_history.py · 6 hàm</summary>

[`case_t2_f4_01` · 6](../tests/g4/t2_history.py#L6) · [`case_t2_f4_02` · 27](../tests/g4/t2_history.py#L27) · [`case_t2_f4_03` · 53](../tests/g4/t2_history.py#L53) · [`case_t2_f4_04` · 86](../tests/g4/t2_history.py#L86) · [`case_t2_f4_05` · 122](../tests/g4/t2_history.py#L122) · [`case_t2_f4_06` · 157](../tests/g4/t2_history.py#L157)

</details>

<details>
<summary>tests/g4/t2_matches.py · 7 hàm</summary>

[`case_t2_f2_01` · 10](../tests/g4/t2_matches.py#L10) · [`case_t2_f2_02` · 49](../tests/g4/t2_matches.py#L49) · [`case_t2_f2_03` · 86](../tests/g4/t2_matches.py#L86) · [`case_t2_f2_04` · 132](../tests/g4/t2_matches.py#L132) · [`case_t2_f2_05` · 172](../tests/g4/t2_matches.py#L172) · [`case_t2_f2_06` · 210](../tests/g4/t2_matches.py#L210) · [`case_t2_f2_07` · 252](../tests/g4/t2_matches.py#L252)

</details>

<details>
<summary>tests/g4/t2_ranking.py · 6 hàm</summary>

[`case_t2_f3_01` · 7](../tests/g4/t2_ranking.py#L7) · [`case_t2_f3_02` · 42](../tests/g4/t2_ranking.py#L42) · [`case_t2_f3_03` · 68](../tests/g4/t2_ranking.py#L68) · [`case_t2_f3_04` · 102](../tests/g4/t2_ranking.py#L102) · [`case_t2_f3_05` · 129](../tests/g4/t2_ranking.py#L129) · [`case_t2_f3_06` · 176](../tests/g4/t2_ranking.py#L176)

</details>

<details>
<summary>tests/g4/t3_recovery.py · 6 hàm</summary>

[`case_t3_12` · 9](../tests/g4/t3_recovery.py#L9) · [`case_t3_13` · 56](../tests/g4/t3_recovery.py#L56) · [`burst_worker` · 71](../tests/g4/t3_recovery.py#L71) · [`case_t3_14` · 117](../tests/g4/t3_recovery.py#L117) · [`case_t3_15` · 150](../tests/g4/t3_recovery.py#L150) · [`case_t3_16` · 198](../tests/g4/t3_recovery.py#L198)

</details>

<details>
<summary>tests/g4/t3_sessions.py · 6 hàm</summary>

[`case_t3_06` · 7](../tests/g4/t3_sessions.py#L7) · [`case_t3_07` · 65](../tests/g4/t3_sessions.py#L65) · [`case_t3_08` · 108](../tests/g4/t3_sessions.py#L108) · [`case_t3_09` · 148](../tests/g4/t3_sessions.py#L148) · [`case_t3_10` · 175](../tests/g4/t3_sessions.py#L175) · [`case_t3_11` · 209](../tests/g4/t3_sessions.py#L209)

</details>

<details>
<summary>tests/g4/t3_transactions.py · 5 hàm</summary>

[`case_t3_01` · 6](../tests/g4/t3_transactions.py#L6) · [`case_t3_02` · 66](../tests/g4/t3_transactions.py#L66) · [`case_t3_03` · 114](../tests/g4/t3_transactions.py#L114) · [`case_t3_04` · 162](../tests/g4/t3_transactions.py#L162) · [`case_t3_05` · 221](../tests/g4/t3_transactions.py#L221)

</details>

<details>
<summary>tests/g4/t4_tournament.py · 3 hàm</summary>

[`case_t4_01` · 7](../tests/g4/t4_tournament.py#L7) · [`case_t4_02` · 143](../tests/g4/t4_tournament.py#L143) · [`case_t4_03` · 210](../tests/g4/t4_tournament.py#L210)

</details>

<details>
<summary>tests/g4/t4_workloads.py · 4 hàm</summary>

[`case_t4_04` · 16](../tests/g4/t4_workloads.py#L16) · [`case_t4_05` · 125](../tests/g4/t4_workloads.py#L125) · [`case_t4_06` · 196](../tests/g4/t4_workloads.py#L196) · [`case_t4_07` · 262](../tests/g4/t4_workloads.py#L262)

</details>

<details>
<summary>tests/g5/cli.py · 9 hàm</summary>

[`__init__` · 12](../tests/g5/cli.py#L12) · [`start` · 21](../tests/g5/cli.py#L21) · [`_read_loop` · 32](../tests/g5/cli.py#L32) · [`mark` · 47](../tests/g5/cli.py#L47) · [`get_output` · 51](../tests/g5/cli.py#L51) · [`send_line` · 55](../tests/g5/cli.py#L55) · [`wait_for_regex` · 61](../tests/g5/cli.py#L61) · [`wait_exit` · 74](../tests/g5/cli.py#L74) · [`terminate` · 82](../tests/g5/cli.py#L82)

</details>

<details>
<summary>tests/g5/client.py · 28 hàm</summary>

[`__init__` · 12](../tests/g5/client.py#L12) · [`connect` · 30](../tests/g5/client.py#L30) · [`_reader_loop` · 42](../tests/g5/client.py#L42) · [`pack_frame` · 74](../tests/g5/client.py#L74) · [`send_raw` · 80](../tests/g5/client.py#L80) · [`send_raw_bytes` · 85](../tests/g5/client.py#L85) · [`next_req_id` · 90](../tests/g5/client.py#L90) · [`drain_queue` · 94](../tests/g5/client.py#L94) · [`wait_for_msg` · 104](../tests/g5/client.py#L104) · [`wait_for_cmd_or_err` · 152](../tests/g5/client.py#L152) · [`parse_err` · 192](../tests/g5/client.py#L192) · [`ping` · 213](../tests/g5/client.py#L213) · [`register` · 217](../tests/g5/client.py#L217) · [`login` · 230](../tests/g5/client.py#L230) · [`get_online` · 244](../tests/g5/client.py#L244) · [`challenge` · 259](../tests/g5/client.py#L259) · [`wait_for_challenge_req` · 267](../tests/g5/client.py#L267) · [`respond_challenge` · 278](../tests/g5/client.py#L278) · [`wait_for_game_start` · 281](../tests/g5/client.py#L281) · [`send_move` · 295](../tests/g5/client.py#L295) · [`wait_for_move_broadcast` · 302](../tests/g5/client.py#L302) · [`pred` · 305](../tests/g5/client.py#L305) · [`wait_for_game_over` · 314](../tests/g5/client.py#L314) · [`get_leaderboard` · 321](../tests/g5/client.py#L321) · [`collect_game_log` · 362](../tests/g5/client.py#L362) · [`match_hdr_or_err` · 365](../tests/g5/client.py#L365) · [`get_game_log` · 418](../tests/g5/client.py#L418) · [`close` · 423](../tests/g5/client.py#L423)

</details>

<details>
<summary>tests/g5/concurrency.py · 2 hàm</summary>

[`run_t5h1` · 10](../tests/g5/concurrency.py#L10) · [`play_match` · 64](../tests/g5/concurrency.py#L64)

</details>

<details>
<summary>tests/g5/resilience.py · 1 hàm</summary>

[`run_t5h2` · 8](../tests/g5/resilience.py#L8)

</details>

<details>
<summary>tests/g5/soak.py · 1 hàm</summary>

[`run_t5h3` · 10](../tests/g5/soak.py#L10)

</details>

<details>
<summary>tests/g5/support.py · 12 hàm</summary>

[`__init__` · 11](../tests/g5/support.py#L11) · [`log` · 16](../tests/g5/support.py#L16) · [`raw_log` · 23](../tests/g5/support.py#L23) · [`close` · 28](../tests/g5/support.py#L28) · [`__init__` · 35](../tests/g5/support.py#L35) · [`get_open_fd_count` · 44](../tests/g5/support.py#L44) · [`percentile` · 53](../tests/g5/support.py#L53) · [`__init__` · 68](../tests/g5/support.py#L68) · [`_connect` · 71](../tests/g5/support.py#L71) · [`get_users_by_prefix` · 74](../tests/g5/support.py#L74) · [`get_game` · 86](../tests/g5/support.py#L86) · [`get_move_count` · 98](../tests/g5/support.py#L98)

</details>

<details>
<summary>tests/test_e2e_g4_suite.py · 16 hàm</summary>

[`__init__` · 42](../tests/test_e2e_g4_suite.py#L42) · [`make_client` · 70](../tests/test_e2e_g4_suite.py#L70) · [`record` · 75](../tests/test_e2e_g4_suite.py#L75) · [`reg_and_login` · 86](../tests/test_e2e_g4_suite.py#L86) · [`start_match` · 100](../tests/test_e2e_g4_suite.py#L100) · [`play_moves` · 118](../tests/test_e2e_g4_suite.py#L118) · [`play_quick_win` · 130](../tests/test_e2e_g4_suite.py#L130) · [`parse_disk_game_log` · 149](../tests/test_e2e_g4_suite.py#L149) · [`start_isolated_server` · 165](../tests/test_e2e_g4_suite.py#L165) · [`stop_isolated_server` · 203](../tests/test_e2e_g4_suite.py#L203) · [`run_tier1` · 220](../tests/test_e2e_g4_suite.py#L220) · [`run_tier2` · 252](../tests/test_e2e_g4_suite.py#L252) · [`run_tier3` · 288](../tests/test_e2e_g4_suite.py#L288) · [`run_tier4` · 309](../tests/test_e2e_g4_suite.py#L309) · [`print_summary` · 321](../tests/test_e2e_g4_suite.py#L321) · [`main` · 343](../tests/test_e2e_g4_suite.py#L343)

</details>

<details>
<summary>tests/test_g2_suite.py · 9 hàm</summary>

[`__init__` · 24](../tests/test_g2_suite.py#L24) · [`pack_frame` · 40](../tests/test_g2_suite.py#L40) · [`unpack_frame` · 49](../tests/test_g2_suite.py#L49) · [`connect_socket` · 70](../tests/test_g2_suite.py#L70) · [`record_result` · 77](../tests/test_g2_suite.py#L77) · [`get_process_fds` · 84](../tests/test_g2_suite.py#L84) · [`run_all` · 96](../tests/test_g2_suite.py#L96) · [`find_server_pid_by_port` · 165](../tests/test_g2_suite.py#L165) · [`main` · 185](../tests/test_g2_suite.py#L185)

</details>

<details>
<summary>tests/test_g3_suite.py · 6 hàm</summary>

[`__init__` · 12](../tests/test_g3_suite.py#L12) · [`make_client` · 21](../tests/test_g3_suite.py#L21) · [`is_game_event` · 27](../tests/test_g3_suite.py#L27) · [`record_result` · 47](../tests/test_g3_suite.py#L47) · [`print_summary` · 58](../tests/test_g3_suite.py#L58) · [`main` · 86](../tests/test_g3_suite.py#L86)

</details>

<details>
<summary>tests/test_g5_suite.py · 11 hàm</summary>

[`__init__` · 14](../tests/test_g5_suite.py#L14) · [`make_client` · 29](../tests/test_g5_suite.py#L29) · [`reg_and_login` · 34](../tests/test_g5_suite.py#L34) · [`start_match` · 46](../tests/test_g5_suite.py#L46) · [`play_win_match` · 60](../tests/test_g5_suite.py#L60) · [`run_background_matches` · 101](../tests/test_g5_suite.py#L101) · [`worker` · 109](../tests/test_g5_suite.py#L109) · [`play_one` · 110](../tests/test_g5_suite.py#L110) · [`record` · 126](../tests/test_g5_suite.py#L126) · [`run` · 132](../tests/test_g5_suite.py#L132) · [`main` · 154](../tests/test_g5_suite.py#L154)

</details>

<details>
<summary>tests/test_integration_g1.py · 4 hàm</summary>

[`log_print` · 29](../tests/test_integration_g1.py#L29) · [`pack_frame` · 40](../tests/test_integration_g1.py#L40) · [`unpack_frame` · 47](../tests/test_integration_g1.py#L47) · [`run_tests` · 67](../tests/test_integration_g1.py#L67)

</details>

<details>
<summary>tests/test_clock.py · 5 hàm</summary>

[`local_server` · 14](../tests/test_clock.py#L14) · [`start` · 39](../tests/test_clock.py#L39) · [`verify` · 51](../tests/test_clock.py#L51) · [`disconnect_before_timeout` · 97](../tests/test_clock.py#L97) · [`concurrent_timeouts` · 117](../tests/test_clock.py#L117)

</details>

<details>
<summary>tests/test_tui.py · 16 hàm</summary>

[`stop` · 22](../tests/test_tui.py#L22) · [`__init__` · 33](../tests/test_tui.py#L33) · [`read` · 53](../tests/test_tui.py#L53) · [`wait` · 62](../tests/test_tui.py#L62) · [`send` · 71](../tests/test_tui.py#L71) · [`click` · 74](../tests/test_tui.py#L74) · [`choose` · 77](../tests/test_tui.py#L77) · [`resize` · 81](../tests/test_tui.py#L81) · [`square` · 86](../tests/test_tui.py#L86) · [`login` · 90](../tests/test_tui.py#L90) · [`invite` · 99](../tests/test_tui.py#L99) · [`play` · 104](../tests/test_tui.py#L104) · [`close` · 110](../tests/test_tui.py#L110) · [`exercise` · 116](../tests/test_tui.py#L116) · [`exercise_clock` · 234](../tests/test_tui.py#L234) · [`main` · 251](../tests/test_tui.py#L251)

</details>

<details>
<summary>tests/test_tui_ansi.py · 10 hàm</summary>

[`__init__` · 19](../tests/test_tui_ansi.py#L19) · [`drain` · 32](../tests/test_tui_ansi.py#L32) · [`resize` · 38](../tests/test_tui_ansi.py#L38) · [`read` · 43](../tests/test_tui_ansi.py#L43) · [`wait` · 56](../tests/test_tui_ansi.py#L56) · [`click` · 64](../tests/test_tui_ansi.py#L64) · [`sign_in` · 74](../tests/test_tui_ansi.py#L74) · [`close` · 86](../tests/test_tui_ansi.py#L86) · [`pair` · 101](../tests/test_tui_ansi.py#L101) · [`main` · 110](../tests/test_tui_ansi.py#L110)

</details>

<details>
<summary>tests/unit/auth/test_auth.c · 7 hàm</summary>

[`count_hex_diff_bits` · 16](../tests/unit/auth/test_auth.c#L16) · [`test_sha256_kat` · 33](../tests/unit/auth/test_auth.c#L33) · [`test_auth_salt_generation` · 80](../tests/unit/auth/test_auth.c#L80) · [`test_auth_hashing` · 128](../tests/unit/auth/test_auth.c#L128) · [`test_auth_verification` · 162](../tests/unit/auth/test_auth.c#L162) · [`test_auth_sqlite_roundtrip` · 227](../tests/unit/auth/test_auth.c#L227) · [`main` · 276](../tests/unit/auth/test_auth.c#L276)

</details>

<details>
<summary>tests/unit/client/client_messages.c · 3 hàm</summary>

[`test_commands` · 8](../tests/unit/client/client_messages.c#L8) · [`test_events` · 155](../tests/unit/client/client_messages.c#L155) · [`test_client_messages` · 288](../tests/unit/client/client_messages.c#L288)

</details>

<details>
<summary>tests/unit/client/client_selftest.c · 4 hàm</summary>

[`test_protocol` · 9](../tests/unit/client/client_selftest.c#L9) · [`receive_message` · 82](../tests/unit/client/client_selftest.c#L82) · [`test_board` · 86](../tests/unit/client/client_selftest.c#L86) · [`client_run_self_test` · 207](../tests/unit/client/client_selftest.c#L207)

</details>

<details>
<summary>tests/unit/game/game_end.c · 3 hàm</summary>

[`test_full_board_225_draw` · 3](../tests/unit/game/game_end.c#L3) · [`test_post_game_move_rejection` · 78](../tests/unit/game/game_end.c#L78) · [`test_rule_independence` · 119](../tests/unit/game/game_end.c#L119)

</details>

<details>
<summary>tests/unit/game/game_rules.c · 3 hàm</summary>

[`test_game_init_and_null_safety` · 3](../tests/unit/game/game_rules.c#L3) · [`test_board_boundaries` · 43](../tests/unit/game/game_rules.c#L43) · [`test_move_placement_and_occupied_cells` · 81](../tests/unit/game/game_rules.c#L81)

</details>

<details>
<summary>tests/unit/game/game_wins.c · 3 hàm</summary>

[`test_4_direction_wins` · 3](../tests/unit/game/game_wins.c#L3) · [`test_overline_win_condition` · 114](../tests/unit/game/game_wins.c#L114) · [`test_four_corners_wins` · 186](../tests/unit/game/game_wins.c#L186)

</details>

<details>
<summary>tests/unit/game/test_game.c · 1 hàm</summary>

[`main` · 6](../tests/unit/game/test_game.c#L6)

</details>

<details>
<summary>tests/unit/protocol/protocol_framing.c · 8 hàm</summary>

[`test_pack_frame_basic` · 3](../tests/unit/protocol/protocol_framing.c#L3) · [`test_pack_frame_auto_newline` · 23](../tests/unit/protocol/protocol_framing.c#L23) · [`test_unpack_frame_complete` · 40](../tests/unit/protocol/protocol_framing.c#L40) · [`test_unpack_partial_header` · 56](../tests/unit/protocol/protocol_framing.c#L56) · [`test_unpack_partial_payload` · 73](../tests/unit/protocol/protocol_framing.c#L73) · [`test_unpack_coalesced_frames` · 89](../tests/unit/protocol/protocol_framing.c#L89) · [`test_unpack_missing_newline_rejected` · 119](../tests/unit/protocol/protocol_framing.c#L119) · [`test_unpack_gigantic_frame_rejected` · 134](../tests/unit/protocol/protocol_framing.c#L134)

</details>

<details>
<summary>tests/unit/protocol/protocol_parsing.c · 10 hàm</summary>

[`test_parse_msg_various` · 3](../tests/unit/protocol/protocol_parsing.c#L3) · [`test_helpers` · 40](../tests/unit/protocol/protocol_parsing.c#L40) · [`test_parse_msg_missing_tokens` · 56](../tests/unit/protocol/protocol_parsing.c#L56) · [`test_parse_msg_integer_overflow` · 94](../tests/unit/protocol/protocol_parsing.c#L94) · [`test_parse_msg_negative_numbers` · 116](../tests/unit/protocol/protocol_parsing.c#L116) · [`test_parse_msg_non_numeric` · 133](../tests/unit/protocol/protocol_parsing.c#L133) · [`test_parse_msg_out_of_range_coords` · 152](../tests/unit/protocol/protocol_parsing.c#L152) · [`test_unpack_oversized_payload_header` · 172](../tests/unit/protocol/protocol_parsing.c#L172) · [`test_parse_msg_err_formats` · 207](../tests/unit/protocol/protocol_parsing.c#L207) · [`test_online_list_many_users` · 229](../tests/unit/protocol/protocol_parsing.c#L229)

</details>

<details>
<summary>tests/unit/protocol/protocol_queries.c · 4 hàm</summary>

[`test_leaderboard_protocol` · 3](../tests/unit/protocol/protocol_queries.c#L3) · [`test_game_log_protocol` · 79](../tests/unit/protocol/protocol_queries.c#L79) · [`test_stats_update_protocol` · 168](../tests/unit/protocol/protocol_queries.c#L168) · [`test_cmd_table_roundtrip` · 195](../tests/unit/protocol/protocol_queries.c#L195)

</details>

<details>
<summary>tests/unit/protocol/test_protocol.c · 1 hàm</summary>

[`main` · 6](../tests/unit/protocol/test_protocol.c#L6)

</details>

<details>
<summary>tests/unit/storage/storage_basic.c · 6 hàm</summary>

[`test_storage_init_and_close` · 4](../tests/unit/storage/storage_basic.c#L4) · [`test_storage_register_user` · 31](../tests/unit/storage/storage_basic.c#L31) · [`test_storage_get_user_auth` · 78](../tests/unit/storage/storage_basic.c#L78) · [`test_storage_get_user_stats` · 120](../tests/unit/storage/storage_basic.c#L120) · [`test_storage_create_game` · 147](../tests/unit/storage/storage_basic.c#L147) · [`test_storage_record_move` · 180](../tests/unit/storage/storage_basic.c#L180)

</details>

<details>
<summary>tests/unit/storage/storage_queries.c · 3 hàm</summary>

[`test_storage_get_leaderboard` · 4](../tests/unit/storage/storage_queries.c#L4) · [`test_storage_get_game_log` · 129](../tests/unit/storage/storage_queries.c#L129) · [`test_storage_busy_contention` · 226](../tests/unit/storage/storage_queries.c#L226)

</details>

<details>
<summary>tests/unit/storage/storage_recovery.c · 8 hàm</summary>

[`cleanup_db_files` · 4](../tests/unit/storage/storage_recovery.c#L4) · [`delayed_unlock_thread` · 16](../tests/unit/storage/storage_recovery.c#L16) · [`elapsed_ms` · 25](../tests/unit/storage/storage_recovery.c#L25) · [`test_storage_recover_preserves_finished_and_moves` · 31](../tests/unit/storage/storage_recovery.c#L31) · [`test_storage_abort_game_with_moves` · 111](../tests/unit/storage/storage_recovery.c#L111) · [`test_storage_error_paths` · 154](../tests/unit/storage/storage_recovery.c#L154) · [`test_storage_get_username_by_id` · 215](../tests/unit/storage/storage_recovery.c#L215) · [`test_storage_busy_timeout_env` · 271](../tests/unit/storage/storage_recovery.c#L271)

</details>

<details>
<summary>tests/unit/storage/storage_settlement.c · 8 hàm</summary>

[`test_storage_settle_game_win` · 4](../tests/unit/storage/storage_settlement.c#L4) · [`test_storage_settle_game_draw` · 32](../tests/unit/storage/storage_settlement.c#L32) · [`test_storage_settle_game_double_settle` · 60](../tests/unit/storage/storage_settlement.c#L60) · [`test_storage_settle_game_validation` · 80](../tests/unit/storage/storage_settlement.c#L80) · [`test_storage_recover_crashed_games` · 122](../tests/unit/storage/storage_settlement.c#L122) · [`test_storage_sql_injection_defense` · 144](../tests/unit/storage/storage_settlement.c#L144) · [`test_storage_file_db_persistence` · 172](../tests/unit/storage/storage_settlement.c#L172) · [`test_storage_abort_game` · 208](../tests/unit/storage/storage_settlement.c#L208)

</details>

<details>
<summary>tests/unit/storage/test_storage.c · 1 hàm</summary>

[`main` · 6](../tests/unit/storage/test_storage.c#L6)

</details>

Các lệnh shell ở [tests/README.md](../tests/README.md) gọi bộ kiểm thử tương ứng. Các kịch bản bổ sung ở [tests/extra/](../tests/extra/) nằm ngoài bảng kết quả chính. Các tệp C tại [docs/history/legacy/](history/legacy/) dùng để đối chiếu lịch sử, không thuộc chương trình đang build.

[↑ Mục lục](#caro-muc-luc)

<a id="caro-phan-12" name="caro-phan-12"></a>

## 12. Tra cứu theo tệp

Chọn mã M để đến phần giải thích ngay trong tài liệu. Chọn đường dẫn để mở mã gốc. Các dòng bắt đầu bằng `// L` là ghi chú học tập thêm vào. Số bên trái dấu `│` là dòng thật của mã nguồn. Các dòng trắng được lược bớt. Những câu lệnh nhiều dòng, nhánh xử lý cùng một tình huống và dấu đóng khối được đọc cùng nhau.

| Mã | Mã nguồn | Trọng tâm | Số hàm |
|---|---|---|---:|
| [M01](#caro-m01) | [`src/server/main.c`](../src/server/main.c) | Điểm vào của tiến trình server | 3 |
| [M02](#caro-m02) | [`src/server/server.c`](../src/server/server.c) | Khởi tạo, bind, listen và dừng server | 6 |
| [M03](#caro-m03) | [`src/server/network/connections.c`](../src/server/network/connections.c) | Tạo phiên TCP, tái sử dụng slot và dọn kết nối | 4 |
| [M04](#caro-m04) | [`src/server/network/event_loop.c`](../src/server/network/event_loop.c) | Bộ điều phối poll của server | 5 |
| [M05](#caro-m05) | [`src/server/network/io.c`](../src/server/network/io.c) | Hàng đợi gửi, tích lũy RX và gửi từng phần | 4 |
| [M06](#caro-m06) | [`src/client/main.c`](../src/client/main.c) | Khởi chạy client và chọn chế độ | 2 |
| [M07](#caro-m07) | [`src/client/net.c`](../src/client/net.c) | Kết nối chủ động và gửi khung từ client | 5 |
| [M08](#caro-m08) | [`src/client/interactive.c`](../src/client/interactive.c) | Đọc mạng đồng thời với thao tác terminal | 4 |
| [M09](#caro-m09) | [`src/common/frame.c`](../src/common/frame.c) | Khung TCP và thứ tự byte | 2 |
| [M10](#caro-m10) | [`src/common/protocol.c`](../src/common/protocol.c) | Từ điển lệnh, tách trường và số nguyên | 5 |
| [M11](#caro-m11) | [`src/common/decode.c`](../src/common/decode.c) | Từ trường văn bản sang dữ liệu có kiểu | 8 |
| [M12](#caro-m12) | [`src/common/encode.c`](../src/common/encode.c) | Xây dựng payload cho các phản hồi | 12 |
| [M13](#caro-m13) | [`src/server/commands.c`](../src/server/commands.c) | Phân loại yêu cầu và quyền thao tác | 3 |
| [M14](#caro-m14) | [`src/server/responses.c`](../src/server/responses.c) | Đóng khung trả lời và truyền kết quả nhiều phần | 7 |
| [M15](#caro-m15) | [`src/server/db/db_queue.c`](../src/server/db/db_queue.c) | Hai hàng đợi vòng giữa poll và SQLite | 4 |
| [M16](#caro-m16) | [`src/server/db/db_notify.c`](../src/server/db/db_notify.c) | Đánh thức poll bằng kênh nội bộ | 4 |
| [M17](#caro-m17) | [`src/server/db/db_jobs.c`](../src/server/db/db_jobs.c) | Thao tác mà luồng nền thực thi | 6 |
| [M18](#caro-m18) | [`src/server/lobby/account_results.c`](../src/server/lobby/account_results.c) | Áp dụng đăng nhập vào phiên đang sống | 5 |
| [M19](#caro-m19) | [`src/server/lobby/presence.c`](../src/server/lobby/presence.c) | Danh sách người chơi và thông báo chủ động | 3 |
| [M20](#caro-m20) | [`src/server/lobby/challenge.c`](../src/server/lobby/challenge.c) | Vòng đời lời mời | 5 |
| [M21](#caro-m21) | [`src/server/game/match_start.c`](../src/server/game/match_start.c) | Tạo ván có xác nhận từ SQLite | 4 |
| [M22](#caro-m22) | [`src/server/game/match_move.c`](../src/server/game/match_move.c) | Từ MOVE đến hai khung xác nhận | 2 |
| [M23](#caro-m23) | [`src/server/game/game.c`](../src/server/game/game.c) | Luật bàn cờ tách khỏi socket | 7 |
| [M24](#caro-m24) | [`src/server/game/match_end.c`](../src/server/game/match_end.c) | Kết thúc, mất kết nối và thông báo điểm | 5 |
| [M25](#caro-m25) | [`src/server/game/match_log.c`](../src/server/game/match_log.c) | Nhật ký văn bản của từng trận | 4 |
| [M26](#caro-m26) | [`src/server/diagnostics.c`](../src/server/diagnostics.c) | Đồng hồ và quan sát tải | 7 |
| [M27](#caro-m27) | [`src/client/tui/tui.c`](../src/client/tui/tui.c) | Chuột, bàn phím và sự kiện ncursesw | 13 |
| [M28](#caro-m28) | [`src/client/tui/tui_draw.c`](../src/client/tui/tui_draw.c) | Từ trạng thái client đến vị trí bấm | 10 |
| [M29](#caro-m29) | [`src/client/commands/commands.c`](../src/client/commands/commands.c) | Đầu vào chung cho CLI và nút giao diện | 5 |
| [M30](#caro-m30) | [`src/client/commands/match_commands.c`](../src/client/commands/match_commands.c) | Tạo yêu cầu đi quân và điều khiển ván | 2 |
| [M31](#caro-m31) | [`src/client/commands/queries.c`](../src/client/commands/queries.c) | Tạo truy vấn xếp hạng và lịch sử | 4 |
| [M32](#caro-m32) | [`src/client/events/events.c`](../src/client/events/events.c) | Đọc phản hồi và cập nhật phiên | 4 |
| [M33](#caro-m33) | [`src/client/events/match_events.c`](../src/client/events/match_events.c) | Đồng bộ hai bản sao của ván | 2 |
| [M34](#caro-m34) | [`src/client/events/query_events.c`](../src/client/events/query_events.c) | Nhận kết quả gồm nhiều khung trên CLI | 1 |
| [M35](#caro-m35) | [`src/client/board.c`](../src/client/board.c) | Bản sao bàn cờ và chuyển tọa độ | 5 |
| [M36](#caro-m36) | [`src/client/menu.c`](../src/client/menu.c) | Dấu nhắc và lời trợ giúp CLI | 2 |
| [M37](#caro-m37) | [`src/storage/connection.c`](../src/storage/connection.c) | Kết nối SQLite và phục hồi | 8 |
| [M38](#caro-m38) | [`src/storage/users.c`](../src/storage/users.c) | Tài khoản và truy vấn theo ID | 4 |
| [M39](#caro-m39) | [`src/storage/games.c`](../src/storage/games.c) | Tạo ván, lưu nước và hủy | 3 |
| [M40](#caro-m40) | [`src/storage/settlement.c`](../src/storage/settlement.c) | Tính điểm trong một giao dịch | 5 |
| [M41](#caro-m41) | [`src/storage/queries.c`](../src/storage/queries.c) | Phân trang và dựng lịch sử | 3 |
| [M42](#caro-m42) | [`src/server/lobby/auth.c`](../src/server/lobby/auth.c) | Xác thực phía máy chủ | 3 |
| [M43](#caro-m43) | [`src/common/sha256.c`](../src/common/sha256.c) | Thư viện băm dùng cho tài khoản | 7 |
| [M44](#caro-m44) | [`src/server/game/match_clock.c`](../src/server/game/match_clock.c) | Quỹ giờ của từng ván và thời hạn poll | 9 |
| [M45](#caro-m45) | [`src/client/clock.c`](../src/client/clock.c) | Nội suy quỹ giờ từ bản tin CLOCK | 4 |
| [M46](#caro-m46) | [`src/client/ansi/tui_terminal.c`](../src/client/ansi/tui_terminal.c) | Cấu hình terminal ANSI và khôi phục khi thoát | 5 |
| [M47](#caro-m47) | [`src/client/ansi/tui_input.c`](../src/client/ansi/tui_input.c) | Ghép các chuỗi phím và tọa độ SGR | 3 |
| [M48](#caro-m48) | [`src/client/ansi/tui_actions.c`](../src/client/ansi/tui_actions.c) | Phím tắt và thao tác trên giao diện ANSI | 7 |
| [M49](#caro-m49) | [`src/client/ansi/tui_events.c`](../src/client/ansi/tui_events.c) | Hiển thị sự kiện của server trên giao diện ANSI | 5 |
| [M50](#caro-m50) | [`src/client/ansi/tui_board.c`](../src/client/ansi/tui_board.c) | Bàn cờ và đồng hồ ANSI | 5 |
| [M51](#caro-m51) | [`src/client/ansi/tui_draw.c`](../src/client/ansi/tui_draw.c) | Màn hình sảnh, đăng nhập và xếp hạng ANSI | 9 |

<a id="caro-m01" name="caro-m01"></a>

### M01. Điểm vào của tiến trình server

[`src/server/main.c`](../src/server/main.c) · 3 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/main.c</summary>

```c
   1 │ /* Đọc tham số, khởi tạo server rồi chạy server_run() trong event_loop.c. */
   2 │ #define _POSIX_C_SOURCE 200809L
   4 │ #include <stdio.h>
   5 │ #include <stdlib.h>
   6 │ #include <string.h>
   7 │ #include <signal.h>
   8 │ #include "server.h"
  10 │ static server_t g_server;
  18 │ #if defined(SIGUSR1)
  24 │ #endif
```

</details>

#### M01.1 · `handle_signal()`

[`src/server/main.c:13–16`](../src/server/main.c#L13-L16) · SIGINT hoặc SIGTERM chuyển thành yêu cầu dừng để luồng chính ra khỏi vòng lặp.

<details>
<summary>Đọc mã và giải thích dòng 13–16</summary>

```c
  12 │ /* Yêu cầu dừng máy chủ khi nhận SIGINT hoặc SIGTERM. */
// L13–15 · SIGINT hoặc SIGTERM chuyển thành yêu cầu dừng để luồng chính ra khỏi vòng lặp.
  13 │ static void handle_signal(int sig) {
  14 │     (void)sig;
  15 │     server_stop(&g_server);
  16 │ }
```

</details>

#### M01.2 · `handle_diag_signal()`

[`src/server/main.c:20–23`](../src/server/main.c#L20-L23) · Khi hệ thống có SIGUSR1, handler đặt yêu cầu in chẩn đoán, tránh thực hiện toàn bộ việc in trong handler.

<details>
<summary>Đọc mã và giải thích dòng 20–23</summary>

```c
  19 │ /* Yêu cầu in thống kê máy chủ khi nhận SIGUSR1. */
// L20–22 · Khi hệ thống có SIGUSR1, handler đặt yêu cầu in chẩn đoán, tránh thực hiện toàn bộ
//   việc in trong handler.
  20 │ static void handle_diag_signal(int sig) {
  21 │     (void)sig;
  22 │     server_request_diag(&g_server);
  23 │ }
```

</details>

#### M01.3 · `main()`

[`src/server/main.c:27–89`](../src/server/main.c#L27-L89) · Khởi tạo tham số mặc định. g_server ở dòng 10 có thời gian sống tĩnh nên bảng phiên lớn không đặt trên ngăn xếp của main.

<details>
<summary>Đọc mã và giải thích dòng 27–89</summary>

```c
  26 │ /* Đọc tham số, chạy vòng lặp mạng và dọn tài nguyên máy chủ. */
// L27–32 · Khởi tạo tham số mặc định. g_server ở dòng 10 có thời gian sống tĩnh nên bảng
//   phiên lớn không đặt trên ngăn xếp của main.
  27 │ int main(int argc, char *argv[]) {
  28 │     int port = DEFAULT_SERVER_PORT;
  29 │     const char *host = DEFAULT_SERVER_HOST;
  30 │     const char *db_path = NULL;
  31 │     bool test_mode = false;
  32 │     int diag_interval_sec = -1;
  33 │     uint32_t seconds = DEFAULT_GAME_SECONDS;

// L35–43 · Đọc lần lượt cổng, địa chỉ bind, đường dẫn SQLite và chu kỳ log.
  35 │     for (int i = 1; i < argc; ++i) {
  36 │         if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
  37 │             port = atoi(argv[++i]);
  38 │         } else if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) {
  39 │             host = argv[++i];
  40 │         } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
  41 │             db_path = argv[++i];
  42 │         } else if (strcmp(argv[i], "--diag-interval") == 0 && i + 1 < argc) {
  43 │             diag_interval_sec = atoi(argv[++i]);
  44 │         } else if (strcmp(argv[i], "--time") == 0) {
  45 │             if (++i == argc || !protocol_parse_uint32(argv[i], &seconds) ||
  46 │                 seconds < 1 || seconds > 86400) {
  47 │                 fputs("Expected --time <1..86400 seconds per player>\n", stderr);
  48 │                 return 1;
  49 │             }

// L50–55 · Chế độ kiểm tra chỉ thử khởi tạo, còn --help in cú pháp rồi thoát.
  50 │         } else if (strcmp(argv[i], "--test") == 0) {
  51 │             test_mode = true;
  52 │         } else if (strcmp(argv[i], "--help") == 0) {
  53 │             printf("Caro Server (C/Linux)\n");
  54 │             printf("Usage: %s [-h host] [-p port] [-d db_path] [--time seconds-per-player] [--diag-interval sec] [--test]\n", argv[0]);
  55 │             return 0;
  56 │         }
  57 │     }

// L59–67 · In thông báo và gắn handler cho các tín hiệu.
  59 │     printf("====================================================\n");
  60 │     printf("     CARO ONLINE TCP SERVER - EVENT LOOP & FRAMING  \n");
  61 │     printf("====================================================\n");
  63 │ #if defined(SIGUSR1)
  64 │     signal(SIGUSR1, handle_diag_signal);
  65 │ #endif
  66 │     signal(SIGINT, handle_signal);
  67 │     signal(SIGTERM, handle_signal);

// L69–76 · Khởi tạo thất bại trả mã lỗi cho shell. Tham số chẩn đoán dòng lệnh được áp dụng
//   sau cấu hình mặc định.
  69 │     if (server_init(&g_server, host, port, db_path) != 0) {
  70 │         fprintf(stderr, "[-] Failed to initialize server\n");
  71 │         return 1;
  72 │     }
  73 │     g_server.player_time_ms = seconds * 1000;
  74 │     printf("[CLOCK] %u seconds per player per game\n", seconds);
  75 │     if (diag_interval_sec >= 0) {
  76 │         g_server.diag_interval_sec = diag_interval_sec;
  77 │     }

// L79–82 · --test dọn tài nguyên ngay sau khi bind thành công. Đây chưa phải chạy một trận.
  79 │     if (test_mode) {
  80 │         printf("[+] Test mode: Server initialized and bound successfully!\n");
  81 │         server_cleanup(&g_server);
  82 │         return 0;
  83 │     }

// L85–88 · Chạy vòng sự kiện, dọn tài nguyên khi kết thúc và trả thành công.
  85 │     server_run(&g_server);
  86 │     server_cleanup(&g_server);
  88 │     return 0;
  89 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m02" name="caro-m02"></a>

### M02. Khởi tạo, bind, listen và dừng server

[`src/server/server.c`](../src/server/server.c) · 6 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/server.c</summary>

```c
   1 │ /* Khởi tạo và giải phóng server. Vòng lặp chính nằm ở event_loop.c. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #include <stdlib.h>
```

</details>

#### M02.1 · `configure()`

[`src/server/server.c:7–54`](../src/server/server.c#L7-L54) · Tạo trạng thái xuất phát có thể dọn an toàn. Descriptor chưa mở có giá trị −1.

<details>
<summary>Đọc mã và giải thích dòng 7–54</summary>

```c
   6 │ /* Thiết lập địa chỉ, cơ sở dữ liệu và trạng thái ban đầu của máy chủ. */
// L7–11 · Tạo trạng thái xuất phát có thể dọn an toàn. Descriptor chưa mở có giá trị −1.
   7 │ static void configure(server_t *srv, const char *host, int port, const char *db_path) {
   8 │     memset(srv, 0, sizeof(*srv));
   9 │     srv->listen_fd = -1;
  10 │     srv->db_pipe[0] = -1;
  11 │     srv->db_pipe[1] = -1;

// L12–15 · Cổng dương được ưu tiên. Nếu thiếu địa chỉ, server dùng mặc định 0.0.0.0.
  12 │     srv->port = (port > 0) ? port : DEFAULT_SERVER_PORT;
  14 │     const char *bind_host = (host && *host) ? host : DEFAULT_SERVER_HOST;
  15 │     snprintf(srv->host, sizeof(srv->host), "%s", bind_host);

// L17–19 · Thứ tự ưu tiên đường dẫn DB là tham số, biến môi trường rồi caro.db.
  17 │     const char *actual_db = (db_path && *db_path) ? db_path : getenv("CARO_DB_PATH");
  18 │     if (!actual_db || !*actual_db) actual_db = "caro.db";
  19 │     snprintf(srv->db_path, sizeof(srv->db_path), "%s", actual_db);

// L21–27 · Mỗi slot trống bắt đầu với fd âm, state đã ngắt và generation bằng 1.
  21 │     for (size_t i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  22 │         srv->clients[i].fd = -1;
  23 │         srv->clients[i].state = STATE_DISCONNECTED;
  24 │         srv->clients[i].generation = 1;
  25 │     }
  27 │     /* Thời hạn phản hồi lời mời */
  28 │     srv->player_time_ms = DEFAULT_GAME_SECONDS * 1000;

// L29–31 · Khởi tạo bộ đếm lời mời và hạn mặc định theo cả giây lẫn mili giây.
  29 │     srv->next_invite_id = 1;
  30 │     srv->invite_timeout_sec = DEFAULT_INVITE_TIMEOUT_SEC;
  31 │     srv->invite_timeout_ms = (int64_t)DEFAULT_INVITE_TIMEOUT_SEC * 1000;

// L32–37 · CARO_INVITE_TIMEOUT cho phép thử khoảng thời gian ngắn. Giá trị dương mới được
//   dùng.
  32 │     const char *env_to = getenv("CARO_INVITE_TIMEOUT");
  33 │     if (env_to && *env_to) {
  34 │         double val = atof(env_to);
  35 │         if (val > 0.0) {
  36 │             srv->invite_timeout_sec = (val < 1.0) ? 1 : (int)val;
  37 │             srv->invite_timeout_ms = (int64_t)(val * 1000.0);

// L38–44 · Cấu hình trên 200 đến 1000 ms bị trừ 100 ms ở đây. Lưu ý riêng khi kiểm tra mốc
//   thời gian.
  38 │             if (srv->invite_timeout_ms <= 1000 && srv->invite_timeout_ms > 200) {
  39 │                 srv->invite_timeout_ms -= 100;
  40 │             }
  41 │         }
  42 │     }
  44 │     /* Diagnostics configuration */

// L45–53 · Chẩn đoán định kỳ mặc định 10 giây. Có thể đổi qua biến môi trường, 0 tắt chu kỳ.
  45 │     srv->diag_interval_sec = 10;
  46 │     const char *env_diag = getenv("CARO_DIAG_INTERVAL");
  47 │     if (env_diag && *env_diag) {
  48 │         int val = atoi(env_diag);
  49 │         if (val >= 0) {
  50 │             srv->diag_interval_sec = val;
  51 │         }
  52 │     }
  53 │     srv->last_diag_ms = server_current_time_ms();
  54 │ }
```

</details>

#### M02.2 · `start_database()`

[`src/server/server.c:57–86`](../src/server/server.c#L57-L86) · Khởi tạo tài nguyên cần để chuyển công việc SQLite ra khỏi luồng mạng.

<details>
<summary>Đọc mã và giải thích dòng 57–86</summary>

```c
  56 │ /* Mở SQLite, xử lý ván dở và khởi động luồng cơ sở dữ liệu. */
// L57–58 · Khởi tạo tài nguyên cần để chuyển công việc SQLite ra khỏi luồng mạng.
  57 │ static int start_database(server_t *srv) {
  58 │     /* Synchronously initialize SQLite storage & recover crashed games */

// L59–65 · Mở DB và gọi phục hồi các ván dở. Mã hiện tại không kiểm tra giá trị trả về của
//   bước phục hồi.
  59 │     if (storage_init(srv->db_path) != STORAGE_OK) {
  60 │         fprintf(stderr, "[-] Failed to initialize database: %s\n", srv->db_path);
  61 │         return -1;
  62 │     }
  63 │     storage_recover_crashed_games();
  65 │     /* Create DB worker self-pipe */

// L66–72 · Tạo kênh đánh thức trước khi tạo luồng. Nếu không được thì đóng DB.
  66 │     if (caro_pipe_create(srv->db_pipe) != 0) {
  67 │         fprintf(stderr, "[-] Failed to create DB self-pipe\n");
  68 │         storage_close();
  69 │         return -1;
  70 │     }
  72 │     /* Initialize DB worker synchronization */

// L73–74 · Tạo mutex để giữ nhất quán hàng đợi và condition variable để worker chờ việc.
  73 │     pthread_mutex_init(&srv->db_queue_mutex, NULL);
  74 │     pthread_cond_init(&srv->db_queue_cond, NULL);

// L76–82 · pthread_create truyền địa chỉ server cho worker. Lỗi khởi tạo phải thu hồi các tài
//   nguyên đã tạo.
  76 │     if (pthread_create(&srv->db_worker_thread, NULL, server_db_worker_thread, srv) != 0) {
  77 │         fprintf(stderr, "[-] Failed to create DB worker thread\n");
  78 │         pthread_mutex_destroy(&srv->db_queue_mutex);
  79 │         pthread_cond_destroy(&srv->db_queue_cond);
  80 │         caro_pipe_close(srv->db_pipe);
  81 │         storage_close();
  82 │         return -1;
  83 │     }

// L84–85 · Đánh dấu có worker để lúc dọn biết có cần join hay không.
  84 │     srv->db_worker_started = true;
  85 │     return 0;
  86 │ }
```

</details>

#### M02.3 · `start_listener()`

[`src/server/server.c:89–132`](../src/server/server.c#L89-L132) · Tạo socket chuyên tiếp nhận kết nối tới server.

<details>
<summary>Đọc mã và giải thích dòng 89–132</summary>

```c
  88 │ /* Tạo socket TCP không chặn để lắng nghe kết nối mới. */
// L89–90 · Tạo socket chuyên tiếp nhận kết nối tới server.
  89 │ static int start_listener(server_t *srv) {
  90 │     /* Create TCP listener socket */

// L91 · AF_INET chọn IPv4, SOCK_STREAM yêu cầu luồng tin cậy, protocol 0 dùng giao thức mặc
//   định tương ứng là TCP.
  91 │     int listen_fd = (int)socket(AF_INET, SOCK_STREAM, 0);

// L92–94 · Kiểm tra fd âm trước khi áp dụng bất kỳ tùy chọn socket nào.
  92 │     if (listen_fd < 0) {
  93 │         perror("[-] socket creation failed");
  94 │         return -1;
  95 │     }

// L97–100 · Chuẩn bị giá trị bật SO_REUSEADDR. Tùy chọn hỗ trợ bind lại địa chỉ khi khởi động
//   lại theo quy tắc hệ điều hành.
  97 │     int opt = 1;
  98 │ #if defined(_WIN32)
  99 │     setsockopt((SOCKET)listen_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
 100 │ #else

// L101–102 · Linux truyền con trỏ tới số nguyên. Hàm hiện không kiểm tra kết quả setsockopt.
 101 │     setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
 102 │ #endif

// L104–107 · Bật non-blocking để vòng accept không kẹt sau khi đã lấy hết kết nối chờ.
 104 │     if (server_set_nonblocking(listen_fd) < 0) {
 105 │         perror("[-] Failed to set listen socket non-blocking");
 106 │         socket_close(listen_fd);
 107 │         return -1;
 108 │     }

// L110–111 · Tạo sockaddr_in và xóa byte chưa khởi tạo.
 110 │     struct sockaddr_in srv_addr;
 111 │     memset(&srv_addr, 0, sizeof(srv_addr));

// L112 · Đặt họ địa chỉ IPv4 trùng loại socket.
 112 │     srv_addr.sin_family = AF_INET;

// L113 · Cổng là số 16 bit. htons đưa 8888 thành hai byte 22 B8 theo thứ tự mạng.
 113 │     srv_addr.sin_port = htons((uint16_t)srv->port);

// L114–115 · inet_pton đọc địa chỉ dạng chữ. Nếu sai, mã hiện chuyển sang INADDR_ANY, có thể
//   lắng nghe rộng hơn dự định.
 114 │     if (inet_pton(AF_INET, srv->host, &srv_addr.sin_addr) <= 0) {
 115 │         srv_addr.sin_addr.s_addr = INADDR_ANY;
 116 │     }

// L118–121 · bind gắn địa chỉ và cổng cục bộ. Nếu không bind được, đóng fd và trả lỗi.
 118 │     if (bind(listen_fd, (struct sockaddr *)&srv_addr, sizeof(srv_addr)) < 0) {
 119 │         perror("[-] bind failed");
 120 │         socket_close(listen_fd);
 121 │         return -1;
 122 │     }

// L124–127 · listen biến socket thành điểm nghe. Backlog 16 liên quan tới hàng chờ nhận, khác
//   giới hạn 64 slot của ứng dụng.
 124 │     if (listen(listen_fd, SERVER_LISTEN_BACKLOG) < 0) {
 125 │         perror("[-] listen failed");
 126 │         socket_close(listen_fd);
 127 │         return -1;
 128 │     }

// L130–131 · Chỉ công bố fd vào server_t sau khi listen thành công.
 130 │     srv->listen_fd = listen_fd;
 131 │     return 0;
 132 │ }
```

</details>

#### M02.4 · `server_init()`

[`src/server/server.c:135–165`](../src/server/server.c#L135-L165) · Nối các bước cấu hình, khởi tạo môi trường, DB rồi listener.

<details>
<summary>Đọc mã và giải thích dòng 135–165</summary>

```c
 134 │ /* Khởi tạo máy chủ, luồng SQLite và socket lắng nghe. */
// L135–137 · Nối các bước cấu hình, khởi tạo môi trường, DB rồi listener.
 135 │ int server_init(server_t *srv, const char *host, int port, const char *db_path) {
 136 │     if (!srv) return -1;
 137 │     configure(srv, host, port, db_path);

// L139–147 · Windows cần WSAStartup. Linux bỏ qua SIGPIPE để xử lý lỗi ghi qua giá trị trả
//   về.
 139 │ #if defined(_WIN32)
 140 │     WSADATA wsa;
 141 │     if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
 142 │         fprintf(stderr, "[-] WSAStartup failed\n");
 143 │         return -1;
 144 │     }
 145 │ #else
 146 │     signal(SIGPIPE, SIG_IGN);
 147 │ #endif

// L149–157 · DB thất bại thì không mở listener. Listener thất bại sau DB thì gọi đường dọn
//   chung.
 149 │     if (start_database(srv) < 0) {
 150 │ #ifdef _WIN32
 151 │         WSACleanup();
 152 │ #endif
 153 │         return -1;
 154 │     }
 155 │     if (start_listener(srv) < 0) {
 156 │         server_cleanup(srv);
 157 │         return -1;
 158 │     }

// L159–164 · Đặt cờ cho vòng chính và ghi thông số thực tế lúc khởi động.
 159 │     srv->running = true;
 161 │     server_log_event(stdout, "INIT", "host=%s port=%d listen_fd=%d db=%s diag_interval=%ds",
 162 │                      srv->host, srv->port, srv->listen_fd, srv->db_path, srv->diag_interval_sec);
 163 │     server_log_diagnostics(srv, "startup");
 164 │     return 0;
 165 │ }
```

</details>

#### M02.5 · `server_stop()`

[`src/server/server.c:168–172`](../src/server/server.c#L168-L172) · Chỉ hạ cờ running. Vòng chính kiểm tra lại cờ rồi main mới gọi cleanup.

<details>
<summary>Đọc mã và giải thích dòng 168–172</summary>

```c
 167 │ /* Hạ cờ chạy để máy chủ thoát vòng lặp sự kiện. */
// L168–170 · Chỉ hạ cờ running. Vòng chính kiểm tra lại cờ rồi main mới gọi cleanup.
 168 │ void server_stop(server_t *srv) {
 169 │     if (srv) {
 170 │         srv->running = false;
 171 │     }
 172 │ }
```

</details>

#### M02.6 · `server_cleanup()`

[`src/server/server.c:175–230`](../src/server/server.c#L175-L230) · Đóng có thứ tự để luồng nền không sử dụng vùng nhớ đã thu hồi.

<details>
<summary>Đọc mã và giải thích dòng 175–230</summary>

```c
 174 │ /* Đóng các kết nối, đợi luồng SQLite và giải phóng tài nguyên. */
// L175–176 · Đóng có thứ tự để luồng nền không sử dụng vùng nhớ đã thu hồi.
 175 │ void server_cleanup(server_t *srv) {
 176 │     if (!srv) return;

// L178–187 · Ghi log và ngắt các phiên còn mở bằng đường dọn chung.
 178 │     server_log_diagnostics(srv, "shutdown");
 180 │     /* 1. Disconnect all clients */
 181 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
 182 │         if (srv->clients[i].fd >= 0) {
 183 │             server_disconnect_client(srv, i, "Server shutting down");
 184 │         }
 185 │     }
 187 │     /* 2. Close TCP listener */

// L188–193 · Đóng listener, đánh dấu descriptor không còn hợp lệ.
 188 │     if (srv->listen_fd >= 0) {
 189 │         socket_close(srv->listen_fd);
 190 │         srv->listen_fd = -1;
 191 │     }
 193 │     /* 3. Stop DB worker thread cleanly */

// L194–198 · Giữ mutex khi đặt cờ dừng và đánh thức worker có thể đang chờ. Nhả khóa trước
//   khi đợi nó.
 194 │     if (srv->db_worker_started) {
 195 │         pthread_mutex_lock(&srv->db_queue_mutex);
 196 │         srv->db_worker_shutdown = true;
 197 │         pthread_cond_broadcast(&srv->db_queue_cond);
 198 │         pthread_mutex_unlock(&srv->db_queue_mutex);

// L200–204 · pthread_join bảo đảm worker đã thoát trước khi đóng kênh báo.
 200 │         pthread_join(srv->db_worker_thread, NULL);
 201 │         srv->db_worker_started = false;
 202 │     }
 204 │     /* 4. Close self-pipe */

// L205–214 · Đóng pipe và giải phóng các mảng kết quả chưa lấy ra khỏi hàng đợi vòng.
 205 │     caro_pipe_close(srv->db_pipe);
 207 │     /* 4b. Free any unread heap-allocated query results in db_resp_queue */
 208 │     while (srv->db_resp_count > 0) {
 209 │         server_free_db_response_mem(&srv->db_resp_queue[srv->db_resp_head]);
 210 │         srv->db_resp_head = (srv->db_resp_head + 1) % DB_QUEUE_CAPACITY;
 211 │         srv->db_resp_count--;
 212 │     }
 214 │     /* 5. Destroy mutex and condition variable */

// L215–219 · Hủy công cụ đồng bộ rồi đóng DB.
 215 │     pthread_mutex_destroy(&srv->db_queue_mutex);
 216 │     pthread_cond_destroy(&srv->db_queue_cond);
 218 │     /* 6. Close SQLite storage (worker thread joined, serialized) */
 219 │     storage_close();

// L221–229 · Xóa trạng thái hoạt động, in chẩn đoán cuối và dọn Winsock nếu dùng Windows.
 221 │     srv->running = false;
 222 │     srv->active_clients_count = 0;
 224 │     server_log_diagnostics(srv, "cleanup_done");
 226 │ #if defined(_WIN32)
 227 │     WSACleanup();
 228 │ #endif
 229 │     server_log_event(stdout, "SHUTDOWN", "Server cleanup completed");
 230 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m03" name="caro-m03"></a>

### M03. Tạo phiên TCP, tái sử dụng slot và dọn kết nối

[`src/server/network/connections.c`](../src/server/network/connections.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/network/connections.c</summary>

```c
   1 │ /* Nhận kết nối và dọn phiên. generation phân biệt các lần dùng lại cùng một slot. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #ifndef _WIN32
   5 │ #include <netinet/tcp.h>
   6 │ #endif
```

</details>

#### M03.1 · `server_set_nonblocking()`

[`src/server/network/connections.c:9–22`](../src/server/network/connections.c#L9-L22) · Chuyển một socket sang chế độ không chặn. Số âm không phải descriptor hợp lệ.

<details>
<summary>Đọc mã và giải thích dòng 9–22</summary>

```c
   8 │ /* Chuyển socket sang chế độ không chặn. */
// L9–10 · Chuyển một socket sang chế độ không chặn. Số âm không phải descriptor hợp lệ.
   9 │ int server_set_nonblocking(int fd) {
  10 │     if (fd < 0) return -1;

// L11–16 · Windows bật FIONBIO với mode bằng 1.
  11 │ #if defined(_WIN32)
  12 │     u_long mode = 1;
  13 │     if (ioctlsocket((SOCKET)fd, FIONBIO, &mode) != 0) {
  14 │         return -1;
  15 │     }
  16 │ #else

// L17–18 · Linux lấy các cờ hiện tại bằng F_GETFL. Đọc cờ thất bại thì dừng.
  17 │     int flags = fcntl(fd, F_GETFL, 0);
  18 │     if (flags == -1) return -1;

// L19–20 · Dùng OR để bật O_NONBLOCK mà vẫn giữ các cờ khác. F_SETFL áp dụng cấu hình mới.
  19 │     if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) return -1;
  20 │ #endif

// L21 · Trả 0 nếu hệ điều hành chấp nhận thay đổi.
  21 │     return 0;
  22 │ }
```

</details>

#### M03.2 · `server_client_alive()`

[`src/server/network/connections.c:25–29`](../src/server/network/connections.c#L25-L29) · Kiểm tra một kết quả xử lý trễ có còn thuộc phiên ban đầu hay không.

<details>
<summary>Đọc mã và giải thích dòng 25–29</summary>

```c
  24 │ /* Kiểm tra kết nối còn mở và đúng thế hệ của phiên. */
// L25–26 · Kiểm tra một kết quả xử lý trễ có còn thuộc phiên ban đầu hay không.
  25 │ bool server_client_alive(const server_t *srv, int idx, uint32_t gen) {
  26 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return false;

// L27–28 · Cùng vị trí trong mảng chưa đủ. Cần fd còn mở, trạng thái còn sống và đúng thế hệ.
  27 │     const client_conn_t *c = &srv->clients[idx];
  28 │     return (c->fd >= 0 && c->state != STATE_DISCONNECTED && c->generation == gen);
  29 │ }
```

</details>

#### M03.3 · `server_accept_new_client()`

[`src/server/network/connections.c:32–107`](../src/server/network/connections.c#L32-L107) · Nhận các kết nối đang chờ và trả số phiên đã tiếp nhận thành công.

<details>
<summary>Đọc mã và giải thích dòng 32–107</summary>

```c
  31 │ /* Nhận các kết nối TCP đang chờ và cấp phiên cho từng máy khách. */
// L32–33 · Nhận các kết nối đang chờ và trả số phiên đã tiếp nhận thành công.
  32 │ int server_accept_new_client(server_t *srv) {
  33 │     if (!srv || srv->listen_fd < 0) return -1;

// L35–36 · Lặp đến khi hàng chờ hết kết nối sẵn sàng.
  35 │     int accepted_count = 0;
  36 │     while (1) {

// L37–38 · Khai báo địa chỉ phía đối diện và kích thước vùng ghi. accept có thể cập nhật kích
//   thước.
  37 │         struct sockaddr_in client_addr;
  38 │         socklen_t client_len = sizeof(client_addr);

// L39–43 · Cùng thao tác cho Winsock và Linux. Descriptor trả về dùng để trao đổi riêng,
//   listener tiếp tục lắng nghe.
  39 │         #if defined(_WIN32)
  40 │         int client_fd = (int)accept((SOCKET)srv->listen_fd, (struct sockaddr *)&client_addr, &client_len);
  41 │         #else
  42 │         int client_fd = accept(srv->listen_fd, (struct sockaddr *)&client_addr, &client_len);
  43 │         #endif

// L45–50 · Kết quả âm cần phân loại. Winsock có bộ mã lỗi riêng.
  45 │         if (client_fd < 0) {
  46 │             #if defined(_WIN32)
  47 │             int err = WSAGetLastError();
  48 │             if (err == WSAEWOULDBLOCK) break;
  49 │             if (err == WSAEINTR) continue;
  50 │             #else

// L51–53 · EAGAIN hoặc EWOULDBLOCK kết thúc lượt nhận. EINTR quay lại thử.
  51 │             if (errno == EAGAIN || errno == EWOULDBLOCK) break;
  52 │             if (errno == EINTR) continue;
  53 │             #endif

// L54–55 · Lỗi khác được ghi nhận trước khi thoát vòng lặp.
  54 │             perror("[-] accept error");
  55 │             break;
  56 │         }

// L58–61 · Thiết lập non-blocking riêng cho socket vừa nhận. Nếu không đặt được thì đóng
//   socket này và tiếp tục.
  58 │         if (server_set_nonblocking(client_fd) < 0) {
  59 │             perror("[-] failed to set client non-blocking");
  60 │             socket_close(client_fd);
  61 │             continue;
  62 │         }

// L64–68 · Tìm phần tử đầu tiên có fd âm. Chỉ số mảng khác số fd của hệ điều hành.
  64 │         int slot = -1;
  65 │         for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  66 │             if (srv->clients[i].fd < 0) {
  67 │                 slot = i;
  68 │                 break;
  69 │             }
  70 │         }

// L72–77 · Lấy địa chỉ slot đã chọn.
  72 │         if (slot >= 0) {
  73 │             /* CLOCK và MOVE_ACK là các khung nhỏ liên tiếp. Không chờ ACK TCP
  74 │                của khung trước mới gửi thông báo đổi lượt. */
  75 │             int on = 1;
  76 │             setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof(on));
  77 │             client_conn_t *c = &srv->clients[slot];

// L78–79 · Lưu thế hệ tăng thêm trước khi memset xóa dữ liệu cũ.
  78 │             uint32_t saved_generation = c->generation + 1;
  79 │             memset(c, 0, sizeof(*c));

// L80–81 · Gắn fd và khôi phục thế hệ mới.
  80 │             c->fd = client_fd;
  81 │             c->generation = saved_generation;

// L82–84 · Khởi đầu ở trạng thái chưa xác thực, ID bằng 0 và tên tạm. Có TCP chưa có nghĩa
//   được chơi.
  82 │             c->state = STATE_UNAUTHENTICATED;
  83 │             c->user_id = 0;
  84 │             snprintf(c->username, sizeof(c->username), "Guest_%d", slot);

// L85–88 · Chưa ở trận nào, chưa nhận và chưa gửi byte ứng dụng nào.
  85 │             c->current_game_id = 0;
  86 │             c->rx_len = 0;
  87 │             c->tx_len = 0;
  88 │             c->tx_offset = 0;

// L89–91 · Ghi thời điểm tạo, chuyển địa chỉ IP sang chữ bằng inet_ntop và cổng từ thứ tự
//   mạng về số cục bộ bằng ntohs.
  89 │             c->last_active_ts = time(NULL);
  90 │             inet_ntop(AF_INET, &client_addr.sin_addr, c->ip_str, sizeof(c->ip_str));
  91 │             c->port = ntohs(client_addr.sin_port);

// L92–97 · Tăng số kết nối hiện tại, số đã nhận trong lượt và ghi log.
  92 │             srv->active_clients_count++;
  93 │             accepted_count++;
  94 │             server_log_event(stdout, "ACCEPT", "client=%d fd=%d gen=%u addr=%s:%u name=%s",
  95 │                              slot, client_fd, c->generation, c->ip_str, c->port, c->username);
  97 │             /* Broadcast updated presence list to lobby */

// L98–102 · Cập nhật danh sách trực tuyến. Nhánh else khi hết slot ghi OVERLOAD và đóng socket
//   vừa nhận.
  98 │             server_broadcast_online_list(srv);
  99 │         } else {
 100 │             server_log_event(stderr, "OVERLOAD", "server_full max_clients=%d rejected_fd=%d",
 101 │                              SERVER_MAX_CLIENTS, client_fd);
 102 │             socket_close(client_fd);
 103 │         }
 104 │     }

// L106 · Kết quả đếm chỉ gồm các socket được gắn vào bảng.
 106 │     return accepted_count;
 107 │ }
```

</details>

#### M03.4 · `server_disconnect_client()`

[`src/server/network/connections.c:110–153`](../src/server/network/connections.c#L110-L153) · Dọn một kết nối từ cùng một điểm dù nguyên nhân là EOF, lỗi khung hay tràn hàng gửi.

<details>
<summary>Đọc mã và giải thích dòng 110–153</summary>

```c
 109 │ /* Đóng kết nối, xử lý lời mời hoặc ván dở và thu hồi phiên. */
// L110 · Dọn một kết nối từ cùng một điểm dù nguyên nhân là EOF, lỗi khung hay tràn hàng gửi.
 110 │ void server_disconnect_client(server_t *srv, int idx, const char *reason) {

// L111–113 · Chặn chỉ số sai và thao tác đóng lần hai trên slot đã bỏ trống.
 111 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
 112 │     client_conn_t *c = &srv->clients[idx];
 113 │     if (c->fd < 0) return;

// L115–117 · Giữ fd, thế hệ và mã ván cũ cho log và xử lý hậu quả.
 115 │     int old_fd = c->fd;
 116 │     uint32_t old_gen = c->generation;
 117 │     uint32_t gid = c->current_game_id;

// L119–123 · Ghi rõ địa chỉ, lý do và ván đang liên quan trước khi xóa thông tin.
 119 │     server_log_event(stdout, "DISCONNECT", "client=%d fd=%d gen=%u addr=%s:%u game=%u reason=%s",
 120 │                      idx, old_fd, old_gen, c->ip_str, c->port, gid,
 121 │                      reason ? reason : "Unknown reason");
 123 │     /* Close socket and mark disconnected early to prevent re-entrant broadcasts/sends */

// L124–126 · Đóng socket. Đánh dấu slot đã mất kết nối trước khi gửi thông báo cho người
//   khác.
 124 │     socket_close(old_fd);
 125 │     c->fd = -1;
 126 │     c->state = STATE_DISCONNECTED;

// L127–134 · Đặt số byte tồn về 0 và giảm tổng đang hoạt động có kiểm tra.
 127 │     c->rx_len = 0;
 128 │     c->tx_len = 0;
 129 │     c->tx_offset = 0;
 130 │     if (srv->active_clients_count > 0) {
 131 │         srv->active_clients_count--;
 132 │     }
 134 │     /* Handle challenge disconnect cleanup */

// L135–137 · Hủy lời mời liên quan, thông báo bên còn lại.
 135 │     challenge_handle_disconnect(srv, idx);
 137 │     /* If client was in an active game, forfeit cleanly and notify opponent via GAME_OVER */

// L138–139 · Nếu có mã ván thì chuyển sang chính sách ngắt kết nối của trận.
 138 │     if (gid > 0) {
 139 │         game_manager_handle_disconnect(srv, idx);
 140 │     }

// L142–147 · Đổi thế hệ để kết quả DB cũ mất hiệu lực và xóa nhận dạng, trạng thái chờ.
 142 │     c->generation++; /* Monotonically increment generation counter to discard stale results */
 143 │     c->last_active_ts = 0;
 144 │     c->user_id = 0;
 145 │     c->username[0] = '\0';
 146 │     c->current_game_id = 0;
 147 │     c->pending_invite_id = 0;

// L148–151 · Xóa nội dung hai bộ đệm trước khi tái sử dụng.
 148 │     memset(c->rx_buf, 0, sizeof(c->rx_buf));
 149 │     memset(c->tx_buf, 0, sizeof(c->tx_buf));
 151 │     /* Broadcast updated presence list to lobby */

// L152 · Báo lại danh sách cho các phiên còn sống.
 152 │     server_broadcast_online_list(srv);
 153 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m04" name="caro-m04"></a>

### M04. Bộ điều phối poll của server

[`src/server/network/event_loop.c`](../src/server/network/event_loop.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/network/event_loop.c</summary>

```c
   1 │ /* poll(): listener → kết quả SQLite → socket người chơi → khung còn trong bộ đệm. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M04.1 · `server_client_has_pending_frame()`

[`src/server/network/event_loop.c:6–17`](../src/server/network/event_loop.c#L6-L17) · Hỏi xem RX đã có việc có thể làm ngay hay chưa. Không gọi recv và không thay đổi dữ liệu.

<details>
<summary>Đọc mã và giải thích dòng 6–17</summary>

```c
   5 │ /* Kiểm tra bộ đệm đã đủ dữ liệu để bóc khung hoặc báo lỗi chưa. */
// L6 · Hỏi xem RX đã có việc có thể làm ngay hay chưa. Không gọi recv và không thay đổi dữ
//   liệu.
   6 │ static bool server_client_has_pending_frame(const client_conn_t *c) {

// L7–8 · Thiếu cả header hoặc phiên không còn sống thì chưa có khung để xử lý.
   7 │     if (!c || c->fd < 0 || c->rx_len < PROTO_HEADER_SIZE) {
   8 │         return false;
   9 │     }

// L10–12 · Đọc bốn byte an toàn bằng memcpy, chuyển từ thứ tự mạng bằng ntohl.
  10 │     uint32_t len_be;
  11 │     memcpy(&len_be, c->rx_buf, PROTO_HEADER_SIZE);
  12 │     uint32_t payload_len = ntohl(len_be);

// L13–14 · Độ dài vô nghĩa vẫn trả true để bộ bóc khung phát hiện lỗi ngay. True ở đây nghĩa
//   là có việc cần xử lý.
  13 │     if (payload_len == 0 || payload_len > PROTO_MAX_PAYLOAD_SIZE) {
  14 │         return true;
  15 │     }

// L16 · Trường hợp hợp lệ đòi đủ 4 + N byte.
  16 │     return c->rx_len >= (size_t)PROTO_HEADER_SIZE + (size_t)payload_len;
  17 │ }
```

</details>

#### M04.2 · `prepare_poll()`

[`src/server/network/event_loop.c:20–58`](../src/server/network/event_loop.c#L20-L58) · Dựng lại mảng mô tả sự kiện theo những phiên đang còn sống ở đầu lượt.

<details>
<summary>Đọc mã và giải thích dòng 20–58</summary>

```c
  19 │ /* Lập danh sách cần theo dõi và chọn thời gian chờ cho poll. */
// L20–21 · Dựng lại mảng mô tả sự kiện theo những phiên đang còn sống ở đầu lượt.
  20 │ static int prepare_poll(server_t *srv) {
  21 │     /* Rebuild poll array: Index 0 = listen_fd, Index 1 = db_pipe[0] */

// L22–24 · Phần tử 0 là listener. POLLIN ở đây báo khả năng accept. revents là kết quả của
//   lần chờ, cần đặt lại.
  22 │     srv->poll_fds[0].fd = srv->listen_fd;
  23 │     srv->poll_fds[0].events = POLLIN;
  24 │     srv->poll_fds[0].revents = 0;

// L25 · Giá trị âm đặc biệt trong client_map phân biệt phần tử hạ tầng với người chơi.
  25 │     srv->client_map[0] = -1;

// L27–30 · Phần tử 1 là đầu đọc kênh báo kết quả DB. Khi có byte báo, luồng chính sẽ lấy dữ
//   liệu từ hàng đợi.
  27 │     srv->poll_fds[1].fd = srv->db_pipe[0];
  28 │     srv->poll_fds[1].events = POLLIN;
  29 │     srv->poll_fds[1].revents = 0;
  30 │     srv->client_map[1] = -2;

// L32–34 · Hai phần tử đầu đã dùng nên client đầu tiên nằm ở vị trí 2.
  32 │     nfds_t nfds = 2;
  34 │     /* Compact active clients into poll_fds starting at index 2 */

// L35–36 · Quét bảng có chỗ trống, chỉ đưa fd còn mở vào mảng poll liên tục.
  35 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  36 │         if (srv->clients[i].fd >= 0) {

// L37–38 · Luôn quan tâm đến dữ liệu đến từ client đang kết nối.
  37 │             srv->poll_fds[nfds].fd = srv->clients[i].fd;
  38 │             srv->poll_fds[nfds].events = POLLIN;

// L39–40 · Chỉ yêu cầu khả năng ghi khi còn byte cần gửi. Quan sát POLLOUT liên tục dễ gây
//   vòng lặp chạy rỗng.
  39 │             if (srv->clients[i].tx_len > srv->clients[i].tx_offset) {
  40 │                 srv->poll_fds[nfds].events |= POLLOUT;
  41 │             }

// L42–44 · Xóa cờ kết quả cũ và ánh xạ vị trí trong mảng poll sang chỉ số thật trong clients.
  42 │             srv->poll_fds[nfds].revents = 0;
  43 │             srv->client_map[nfds] = i;
  44 │             nfds++;
  45 │         }
  46 │     }

// L47 · Ghi số descriptor hữu hiệu, gồm cả hai phần tử hạ tầng.
  47 │     srv->poll_count = nfds;

// L49–50 · Bình thường chờ tối đa 100 ms trước khi quay lại kiểm tra hạn giờ.
  49 │     int poll_timeout = 100;
  50 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {

// L51–53 · RX có sẵn việc thì dùng timeout 0 để xử lý ngay cả khi kernel không phát thêm sự
//   kiện đọc.
  51 │         if (srv->clients[i].fd >= 0 && server_client_has_pending_frame(&srv->clients[i])) {
  52 │             poll_timeout = 0;
  53 │             break;
  54 │         }
  55 │     }

// L57 · Trả số mili giây cho server_run.
  57 │     return clock_poll_timeout(srv, poll_timeout);
  58 │ }
```

</details>

#### M04.3 · `check_timeouts_and_diagnostics()`

[`src/server/network/event_loop.c:61–91`](../src/server/network/event_loop.c#L61-L91) · Quản lý thời hạn khung dở, log chẩn đoán và lời mời hết hạn.

<details>
<summary>Đọc mã và giải thích dòng 61–91</summary>

```c
  60 │ /* Kiểm tra khung dở, lời mời hết hạn và yêu cầu in thống kê. */
// L61–62 · Quản lý thời hạn khung dở, log chẩn đoán và lời mời hết hạn.
  61 │ static void check_timeouts_and_diagnostics(server_t *srv) {
  62 │     /* Slowloris attack mitigation: check only clients holding an incomplete frame */

// L63–65 · Dùng thời gian theo giây cho mốc hoạt động socket. Xét từng phiên.
  63 │     time_t now = time(NULL);
  64 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  65 │         client_conn_t *c = &srv->clients[i];

// L66 · Chỉ xét RX có byte nhưng chưa bóc được. Người ngồi yên với RX trống không bị giới hạn
//   này.
  66 │         if (c->fd >= 0 && c->rx_len > 0 && !server_client_has_pending_frame(c)) {

// L67 · Điều kiện là lớn hơn 10 giây kể từ last_active_ts. Đọc hoặc gửi thành công có thể cập
//   nhật mốc này.
  67 │             if (now - c->last_active_ts > SERVER_FRAME_TIMEOUT_SEC) {

// L68–70 · Ghi thời gian dở và số byte để phân biệt lỗi chờ khung với lỗi đóng kết nối khác.
  68 │                 server_log_event(stderr, "TIMEOUT",
  69 │                                  "client=%d incomplete_frame_sec=%ld rx_len=%zu",
  70 │                                  i, (long)(now - c->last_active_ts), c->rx_len);

// L71–76 · Ngắt phiên đã quá hạn.
  71 │                 server_disconnect_client(srv, i, "Incomplete frame timeout");
  72 │             }
  73 │         }
  74 │     }
  76 │     /* On-demand or periodic server diagnostics */

// L77–80 · Yêu cầu in log từ tín hiệu được thực hiện an toàn hơn ở vòng chính sau khi hạ cờ.
  77 │     if (srv->diag_requested) {
  78 │         srv->diag_requested = 0;
  79 │         srv->last_diag_ms = server_current_time_ms();
  80 │         server_log_diagnostics(srv, "signal");

// L81–89 · Nếu bật log theo chu kỳ thì quy đổi giây thành mili giây và so với lần in trước.
  81 │     } else if (srv->diag_interval_sec > 0) {
  82 │         int64_t now_ms = server_current_time_ms();
  83 │         if (now_ms - srv->last_diag_ms >= (int64_t)srv->diag_interval_sec * 1000) {
  84 │             srv->last_diag_ms = now_ms;
  85 │             server_log_diagnostics(srv, "periodic");
  86 │         }
  87 │     }
  89 │     /* Check challenge invite timeouts */

// L90 · Kiểm tra lời mời kể cả khi poll vừa hết giờ mà không có fd sẵn sàng.
  90 │     challenge_check_timeouts(srv);
  91 │ }
```

</details>

#### M04.4 · `process_client_events()`

[`src/server/network/event_loop.c:94–133`](../src/server/network/event_loop.c#L94-L133) · Phân phối sự kiện đến từng phiên và tiếp tục xử lý phần dữ liệu còn trong RAM.

<details>
<summary>Đọc mã và giải thích dòng 94–133</summary>

```c
  93 │ /* Xử lý sự kiện đọc, ghi và các khung còn trong bộ đệm. */
// L94–95 · Phân phối sự kiện đến từng phiên và tiếp tục xử lý phần dữ liệu còn trong RAM.
  94 │ static void process_client_events(server_t *srv, int ret) {
  95 │     /* 3. Handle I/O events on active client sockets (indices 2 .. poll_count - 1) */

// L96 · Mỗi lượt dùng mảng cờ mới để tránh xử lý hai lần phần đọc cho cùng client.
  96 │     bool client_read_handled[SERVER_MAX_CLIENTS] = {false};

// L98–99 · Khi poll báo sự kiện, bỏ qua hai fd dành cho listener và DB.
  98 │     if (ret > 0) {
  99 │         for (nfds_t p = 2; p < srv->poll_count; ++p) {

// L100–103 · Ánh xạ vị trí p về slot idx, bỏ mục ngoài miền hoặc phiên vừa đóng.
 100 │             int idx = srv->client_map[p];
 101 │             if (idx < 0 || idx >= SERVER_MAX_CLIENTS) continue;
 102 │             client_conn_t *c = &srv->clients[idx];
 103 │             if (c->fd < 0) continue;

// L105–106 · revents là mặt nạ bit. Một fd có thể báo đồng thời đọc và ghi.
 105 │             short revents = srv->poll_fds[p].revents;
 106 │             if (revents == 0) continue;

// L108–110 · POLLERR hoặc POLLNVAL được coi là lỗi phiên. Đóng trước khi xét các cờ còn lại.
 108 │             if (revents & (POLLERR | POLLNVAL)) {
 109 │                 server_disconnect_client(srv, idx, "Socket poll error (POLLERR/POLLNVAL)");
 110 │                 continue;
 111 │             }

// L113–114 · Có dữ liệu hoặc thấy hangup thì gọi hàm đọc. Hàm này phân biệt byte còn lại và
//   EOF.
 113 │             if (revents & (POLLIN | POLLHUP)) {
 114 │                 server_handle_client_read(srv, idx);

// L115–116 · Đánh dấu đã xử lý rồi kiểm lại fd. Nếu phiên bị đóng khi đọc, không ghi lên nó.
 115 │                 client_read_handled[idx] = true;
 116 │                 if (c->fd < 0) continue;
 117 │             }

// L119–125 · Khi được phép ghi thì đẩy phần TX chưa gửi.
 119 │             if (revents & POLLOUT) {
 120 │                 server_handle_client_write(srv, idx);
 121 │             }
 122 │         }
 123 │     }
 125 │     /* 4. Process pending complete frames */

// L126–127 · Vòng hai chạy cả khi ret bằng 0. Nó chỉ xử lý các phiên chưa đọc trong vòng đầu.
 126 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
 127 │         if (srv->clients[i].fd >= 0 && !client_read_handled[i]) {

// L128–129 · Bóc tiếp dữ liệu đã nằm trong RX sau khi chạm hạn mức của lượt trước.
 128 │             if (server_client_has_pending_frame(&srv->clients[i])) {
 129 │                 server_process_pending_frames(srv, i);
 130 │             }
 131 │         }
 132 │     }
 133 │ }
```

</details>

#### M04.5 · `server_run()`

[`src/server/network/event_loop.c:136–172`](../src/server/network/event_loop.c#L136-L172) · Vòng điều phối của luồng chính. Trước khi chạy cần có listener hợp lệ.

<details>
<summary>Đọc mã và giải thích dòng 136–172</summary>

```c
 135 │ /* Dùng poll để điều phối kết nối, dữ liệu mạng và kết quả SQLite. */
// L136–137 · Vòng điều phối của luồng chính. Trước khi chạy cần có listener hợp lệ.
 136 │ int server_run(server_t *srv) {
 137 │     if (!srv || srv->listen_fd < 0) return -1;

// L139 · In mốc khởi động để biết khi nào có thể mở client.
 139 │     printf("[+] Server event loop started (Max clients: %d)\n", SERVER_MAX_CLIENTS);

// L141–142 · Mỗi lượt kiểm tra cờ chạy và dựng lại danh sách quan tâm.
 141 │     while (srv->running) {
 142 │         int poll_timeout = prepare_poll(srv);

// L143 · caro_poll ánh xạ thành poll trên Linux. Kết quả đếm fd có sự kiện, không đếm số
//   khung.
 143 │         int ret = caro_poll(srv->poll_fds, srv->poll_count, poll_timeout);

// L144–152 · Lỗi bị tín hiệu ngắt thì xây lại lượt. Các lỗi poll khác ghi log và thoát vòng.
 144 │         if (ret < 0) {
 145 │ #if defined(_WIN32)
 146 │             int err = WSAGetLastError();
 147 │             if (err == WSAEINTR) continue;
 148 │ #else
 149 │             if (errno == EINTR) continue;
 150 │ #endif
 151 │             perror("[-] poll error");
 152 │             break;
 153 │         }
 155 │         clock_check_all(srv);

// L156–157 · Xét timeout dù ret bằng 0.
 156 │         check_timeouts_and_diagnostics(srv);
 157 │         /* 1. Handle incoming connections on listener */

// L158–162 · Có kết nối chờ thì gọi accept đến khi hết.
 158 │         if (ret > 0 && (srv->poll_fds[0].revents & POLLIN)) {
 159 │             server_accept_new_client(srv);
 160 │         }
 162 │         /* 2. Handle DB worker responses on self-pipe */

// L163–164 · Nếu pipe có tín hiệu, lấy kết quả DB trước khi xử lý lệnh client trong lượt này.
 163 │         if (ret > 0 && (srv->poll_fds[1].revents & POLLIN)) {
 164 │             server_handle_db_responses(srv);
 165 │         }

// L167 · Đọc, điều phối và ghi các phiên.
 167 │         process_client_events(srv, ret);

// L168 · Chốt các ván đã hết thời gian chờ ngắt kết nối.
 168 │         game_check_disconnects(srv);
 169 │     }

// L171 · Thoát vòng trả 0, kể cả đường break sau lỗi poll. Khi chẩn đoán cần xem log.
 171 │     return 0;
 172 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m05" name="caro-m05"></a>

### M05. Hàng đợi gửi, tích lũy RX và gửi từng phần

[`src/server/network/io.c`](../src/server/network/io.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/network/io.c</summary>

```c
   1 │ /* Đọc và ghi từng phần; mỗi client giữ riêng bộ đệm RX và TX. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M05.1 · `server_queue_send()`

[`src/server/network/io.c:6–37`](../src/server/network/io.c#L6-L37) · Đặt các byte đã đóng khung vào hàng gửi của đúng một client. Thành công ở đây mới nói lên việc xếp hàng.

<details>
<summary>Đọc mã và giải thích dòng 6–37</summary>

```c
// L6 · Đặt các byte đã đóng khung vào hàng gửi của đúng một client. Thành công ở đây mới nói
//   lên việc xếp hàng.
   5 │ /* Xếp dữ liệu vào bộ đệm gửi riêng của một máy khách. */
   6 │ int server_queue_send(server_t *srv, int idx, const uint8_t *data, size_t len) {

// L7–13 · Chặn chỉ số ngoài mảng, dữ liệu rỗng, phiên đã đóng.
   7 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !data || len == 0) {
   8 │         return -1;
   9 │     }
  10 │     client_conn_t *c = &srv->clients[idx];
  11 │     if (c->fd < 0) return -1;
  13 │     /* If all queued bytes were already sent, reset offset and length */

// L14–19 · Offset chạm cuối nghĩa là không còn byte đang đợi. Đặt cả hai con trỏ logic về
//   đầu.
  14 │     if (c->tx_offset >= c->tx_len) {
  15 │         c->tx_len = 0;
  16 │         c->tx_offset = 0;
  17 │     }
  19 │     /* If space is tight and dead space exists before tx_offset, compact */

// L20 · Khi không đủ chỗ cuối mảng mà đã gửi một phần, có thể thu hồi khoảng trống đầu mảng.
  20 │     if (c->tx_len + len > sizeof(c->tx_buf) && c->tx_offset > 0) {

// L21 · Dồn phần chưa gửi xuống đầu bằng memmove vì hai miền có thể chồng nhau.
  21 │         memmove(c->tx_buf, c->tx_buf + c->tx_offset, c->tx_len - c->tx_offset);

// L22–23 · Chiều dài mới bằng số byte chưa gửi, điểm gửi mới là 0.
  22 │         c->tx_len -= c->tx_offset;
  23 │         c->tx_offset = 0;
  24 │     }

// L26–29 · Nếu vẫn tràn thì tăng thống kê và ghi chi tiết.
  26 │     if (c->tx_len + len > sizeof(c->tx_buf)) {
  27 │         srv->diag_tx_overflow_drops++;
  28 │         server_log_event(stderr, "TX_OVERFLOW", "client=%d queued=%zu add=%zu cap=%zu",
  29 │                          idx, c->tx_len, len, sizeof(c->tx_buf));

// L30–31 · Chủ động đóng phiên để giới hạn bộ nhớ. Một máy đọc chậm không được phép tích lũy
//   hàng gửi vô hạn.
  30 │         server_disconnect_client(srv, idx, "TX buffer overflow");
  31 │         return -1;
  32 │     }

// L34–36 · Nối khung vào đuôi, tăng độ dài. prepare_poll sẽ đăng ký POLLOUT khi thấy còn dữ
//   liệu.
  34 │     memcpy(c->tx_buf + c->tx_len, data, len);
  35 │     c->tx_len += len;
  36 │     return 0;
  37 │ }
```

</details>

#### M05.2 · `server_process_pending_frames()`

[`src/server/network/io.c:40–86`](../src/server/network/io.c#L40-L86) · Lấy các khung hoàn chỉnh ra khỏi RX, tối đa 16 khung mỗi lần gọi.

<details>
<summary>Đọc mã và giải thích dòng 40–86</summary>

```c
// L40 · Lấy các khung hoàn chỉnh ra khỏi RX, tối đa 16 khung mỗi lần gọi.
  39 │ /* Tách các khung hoàn chỉnh và giữ phần còn thiếu cho lượt sau. */
  40 │ int server_process_pending_frames(server_t *srv, int idx) {

// L41–45 · Lấy đúng phiên còn mở. Lỗi trả số âm để hàm đọc ngừng xử lý.
  41 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
  42 │     client_conn_t *c = &srv->clients[idx];
  43 │     if (c->fd < 0) return -1;
  45 │     /* Unpack frames from accumulated rx_buf up to SERVER_FRAME_BUDGET */

// L46–47 · Khởi tạo bộ đếm cục bộ cho lượt này, dừng khi RX rỗng hoặc hết hạn mức.
  46 │     size_t frames_processed = 0;
  47 │     while (c->rx_len > 0 && frames_processed < SERVER_FRAME_BUDGET) {

// L48–50 · Tạo bộ đệm payload riêng có thêm chỗ cho NUL. Khởi tạo hai biến đếm.
  48 │         char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
  49 │         size_t payload_len = 0;
  50 │         size_t consumed = 0;

// L52–54 · Truyền số byte thực trong RX và sức chứa của mảng đích. Hai tham số cuối nhận N và
//   4 + N.
  52 │         int status = protocol_unpack_frame(c->rx_buf, c->rx_len,
  53 │                                            payload, sizeof(payload),
  54 │                                            &payload_len, &consumed);

// L55–56 · Thiếu byte thì chỉ thoát vòng lặp. Lần đọc tới sẽ nối tiếp.
  55 │         if (status == PROTO_NEED_MORE_DATA) {
  56 │             break;
  57 │         }

// L58–66 · Lỗi đóng khung khác với thiếu dữ liệu. Tăng bộ đếm, ghi log rồi đóng kết nối vì
//   ranh giới thông điệp không còn đáng tin.
  58 │         if (status != PROTO_OK) {
  59 │             srv->diag_rx_errors++;
  60 │             server_log_event(stderr, "FRAMING_ERR", "client=%d status=%d rx_len=%zu",
  61 │                              idx, status, c->rx_len);
  62 │             server_disconnect_client(srv, idx, "Protocol framing violation");
  63 │             return -1;
  64 │         }
  66 │         /* Slide remaining bytes in rx_buf */

// L67 · Chỉ loại bỏ khung đã bóc khi consumed nằm trong miền hợp lệ.
  67 │         if (consumed > 0 && consumed <= c->rx_len) {

// L68 · Dồn khung tiếp theo hoặc phần dở xuống đầu. Ví dụ có hai khung 18 và 9 byte thì sau
//   lần đầu còn 9.
  68 │             memmove(c->rx_buf, c->rx_buf + consumed, c->rx_len - consumed);

// L69 · Giảm số byte thực. Không dùng strlen vì header có thể chứa byte 0.
  69 │             c->rx_len -= consumed;
  70 │         }

// L72–76 · Cập nhật số khung của lượt, số khung toàn server và mốc hoạt động.
  72 │         frames_processed++;
  73 │         srv->diag_frames_processed++;
  74 │         c->last_active_ts = time(NULL);
  76 │         /* Dispatch application message */

// L77–79 · Phân luồng nghiệp vụ trên bản sao payload. RX đã sẵn sàng cho khung kế.
  77 │         server_handle_client_payload(srv, idx, payload, payload_len);
  79 │         /* Check if handler disconnected the client */

// L80–81 · Xử lý lệnh có thể khiến phiên bị đóng, ví dụ hàng gửi đầy. Kiểm tra lại trước lần
//   lặp.
  80 │         if (c->fd < 0) {
  81 │             return -1;
  82 │         }
  83 │     }

// L85 · Trả số khung thành công. Giá trị 0 có thể là chờ dữ liệu bình thường.
  85 │     return (int)frames_processed;
  86 │ }
```

</details>

#### M05.3 · `server_handle_client_read()`

[`src/server/network/io.c:89–141`](../src/server/network/io.c#L89-L141) · Đọc từ socket không chặn vào phần trống của bộ đệm riêng, sau đó mới xử lý lệnh.

<details>
<summary>Đọc mã và giải thích dòng 89–141</summary>

```c
// L89 · Đọc từ socket không chặn vào phần trống của bộ đệm riêng, sau đó mới xử lý lệnh.
  88 │ /* Đọc thêm byte từ socket rồi xử lý các khung đã nhận đủ. */
  89 │ int server_handle_client_read(server_t *srv, int idx) {

// L90–92 · Không đọc từ fd âm hoặc chỉ số không hợp lệ.
  90 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
  91 │     client_conn_t *c = &srv->clients[idx];
  92 │     if (c->fd < 0) return -1;

// L94–96 · total_read là lượng nhận mới trong lượt, khác rx_len có thể còn dữ liệu từ lượt
//   trước.
  94 │     size_t total_read = 0;
  96 │     /* Non-blocking read until EAGAIN / EWOULDBLOCK or SERVER_READ_BUDGET_BYTES */

// L97 · Giới hạn tổng nhận mới ở 32 KiB.
  97 │     while (total_read < SERVER_READ_BUDGET_BYTES) {

// L98–100 · Nếu không còn chỗ trong RX khi đang đọc thì đóng phiên.
  98 │         if (c->rx_len >= sizeof(c->rx_buf)) {
  99 │             server_disconnect_client(srv, idx, "RX buffer full without valid frame");
 100 │             return -1;
 101 │         }

// L103 · Sức chứa còn lại bằng kích thước mảng trừ số byte chưa xử lý.
 103 │         size_t available_space = sizeof(c->rx_buf) - c->rx_len;

// L104 · Hạn mức còn lại bằng 32768 trừ số đã nhận trong vòng này.
 104 │         size_t budget_left = SERVER_READ_BUDGET_BYTES - total_read;

// L105 · Lấy số nhỏ hơn để không vượt giới hạn nào.
 105 │         size_t to_read = (available_space < budget_left) ? available_space : budget_left;

// L107–110 · Nhánh Winsock dùng kiểu SOCKET và số byte kiểu int.
 107 │         #if defined(_WIN32)
 108 │         int n = recv((SOCKET)c->fd, (char *)(c->rx_buf + c->rx_len),
 109 │                      (int)to_read, 0);
 110 │         #else

// L111–113 · Linux ghi nối tại rx_buf + rx_len, tối đa to_read. ssize_t có dấu để biểu diễn
//   giá trị âm khi lỗi.
 111 │         ssize_t n = recv(c->fd, c->rx_buf + c->rx_len,
 112 │                          to_read, 0);
 113 │         #endif

// L115 · n dương cho biết số byte vừa có, dù đó là phần của một khung hay nhiều khung.
 115 │         if (n > 0) {

// L116–118 · Cộng vào RX, cộng hạn mức đã dùng và ghi thời điểm hoạt động.
 116 │             c->rx_len += (size_t)n;
 117 │             total_read += (size_t)n;
 118 │             c->last_active_ts = time(NULL);

// L119–121 · n bằng 0 với yêu cầu đọc khác 0 biểu thị EOF. Mã hiện tại đóng ngay, có thể bỏ
//   phần cuối RX nếu vừa nhận dữ liệu rồi thấy EOF trong cùng lần xử lý.
 119 │         } else if (n == 0) {
 120 │             server_disconnect_client(srv, idx, "Client disconnected (EOF)");
 121 │             return -1;

// L122–127 · Nhánh âm xem lỗi của hệ điều hành, trên Windows lấy WSAGetLastError.
 122 │         } else {
 123 │             #if defined(_WIN32)
 124 │             int err = WSAGetLastError();
 125 │             if (err == WSAEWOULDBLOCK) break;
 126 │             if (err == WSAEINTR) continue;
 127 │             #else

// L128 · Hết dữ liệu sẵn sàng thì rời vòng đọc để xử lý phần đã tích lũy.
 128 │             if (errno == EAGAIN || errno == EWOULDBLOCK) break;

// L129–130 · Bị tín hiệu ngắt trước khi có dữ liệu thì thử lại.
 129 │             if (errno == EINTR) continue;
 130 │             #endif

// L131–132 · Các lỗi còn lại đi qua đường dọn phiên chung.
 131 │             server_disconnect_client(srv, idx, "Socket read error");
 132 │             return -1;
 133 │         }
 134 │     }

// L136–137 · Sau vòng đọc, thử bóc khung và kiểm tra liệu bộ xử lý đã đóng phiên chưa.
 136 │     if (server_process_pending_frames(srv, idx) < 0) {
 137 │         return -1;
 138 │     }

// L140 · Thành công của hàm đọc không khẳng định đã có một lệnh hoàn chỉnh.
 140 │     return 0;
 141 │ }
```

</details>

#### M05.4 · `server_handle_client_write()`

[`src/server/network/io.c:144–195`](../src/server/network/io.c#L144-L195) · Gửi từ tx_offset. Điều kiện cần giữ là 0 ≤ tx_offset ≤ tx_len ≤ sức chứa.

<details>
<summary>Đọc mã và giải thích dòng 144–195</summary>

```c
// L144 · Gửi từ tx_offset. Điều kiện cần giữ là 0 ≤ tx_offset ≤ tx_len ≤ sức chứa.
 143 │ /* Gửi phần dữ liệu còn lại và cập nhật vị trí gửi tiếp. */
 144 │ int server_handle_client_write(server_t *srv, int idx) {

// L145–147 · Lấy phiên hợp lệ và kiểm tra fd.
 145 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
 146 │     client_conn_t *c = &srv->clients[idx];
 147 │     if (c->fd < 0) return -1;

// L149–152 · Không còn dữ liệu thì chuẩn hóa các biến và thoát sớm.
 149 │     if (c->tx_offset >= c->tx_len) {
 150 │         c->tx_len = 0;
 151 │         c->tx_offset = 0;
 152 │         return 0;
 153 │     }

// L155–156 · Còn byte đang chờ thì tính remaining để gửi đúng phần đuôi.
 155 │     while (c->tx_len > c->tx_offset) {
 156 │         size_t remaining = c->tx_len - c->tx_offset;

// L157–160 · Windows gửi qua Winsock.
 157 │         #if defined(_WIN32)
 158 │         int flags = 0;
 159 │         int sent = send((SOCKET)c->fd, (const char *)(c->tx_buf + c->tx_offset), (int)remaining, flags);
 160 │         #else

// L161–165 · Trên hệ hỗ trợ, MSG_NOSIGNAL hạn chế SIGPIPE khi gửi vào kết nối đã đóng.
 161 │         #if defined(MSG_NOSIGNAL)
 162 │         int flags = MSG_NOSIGNAL;
 163 │         #else
 164 │         int flags = 0;
 165 │         #endif

// L166–167 · send bắt đầu đúng vị trí chưa gửi. Giá trị trả về có thể nhỏ hơn remaining.
 166 │         ssize_t sent = send(c->fd, c->tx_buf + c->tx_offset, remaining, flags);
 167 │         #endif

// L169–171 · Cộng số byte thực sự được hệ điều hành nhận vào offset rồi cập nhật mốc hoạt
//   động.
 169 │         if (sent > 0) {
 170 │             c->tx_offset += (size_t)sent;
 171 │             c->last_active_ts = time(NULL);

// L172–175 · Nếu đã gửi hết thì xóa cả chiều dài lẫn độ lệch trước khi thoát.
 172 │             if (c->tx_offset >= c->tx_len) {
 173 │                 c->tx_len = 0;
 174 │                 c->tx_offset = 0;
 175 │                 break;
 176 │             }

// L177 · Gửi được một phần cũng nhường lượt. Vòng poll sau sẽ tiếp tục từ offset mới.
 177 │             break;

// L178–183 · Khi send âm, phân loại lỗi tạm thời theo nền tảng.
 178 │         } else if (sent < 0) {
 179 │             #if defined(_WIN32)
 180 │             int err = WSAGetLastError();
 181 │             if (err == WSAEWOULDBLOCK) break;
 182 │             if (err == WSAEINTR) continue;
 183 │             #else

// L184–186 · EAGAIN hoặc EWOULDBLOCK giữ nguyên đuôi dữ liệu cho lần POLLOUT tới. EINTR thì
//   gọi lại.
 184 │             if (errno == EAGAIN || errno == EWOULDBLOCK) break;
 185 │             if (errno == EINTR) continue;
 186 │             #endif

// L187–188 · Lỗi khác đóng phiên và báo thất bại.
 187 │             server_disconnect_client(srv, idx, "Socket write error");
 188 │             return -1;

// L189–190 · Không tiến thêm byte nào thì nhường lượt để tránh quay vô hạn ngay trong hàm.
 189 │         } else {
 190 │             break;
 191 │         }
 192 │     }

// L194 · Kết quả 0 cho biết chưa có lỗi nghiêm trọng. Hàng gửi có thể vẫn còn byte.
 194 │     return 0;
 195 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m06" name="caro-m06"></a>

### M06. Khởi chạy client và chọn chế độ

[`src/client/main.c`](../src/client/main.c) · 2 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/main.c</summary>

```c
   1 │ /* Chọn chế độ: tương tác, ping một lần hoặc tự kiểm tra. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include "net.h"
   6 │ #include <stdlib.h>
   7 │ #include <signal.h>
```

</details>

#### M06.1 · `print_usage()`

[`src/client/main.c:10–19`](../src/client/main.c#L10-L19) · In cú pháp. --tui mở giao diện, --cli mở dòng lệnh, --ping gửi một phép thử, --test gọi các kiểm tra cục bộ.

<details>
<summary>Đọc mã và giải thích dòng 10–19</summary>

```c
   9 │ /* In các tùy chọn khởi chạy máy khách. */
// L10–18 · In cú pháp. --tui mở giao diện, --cli mở dòng lệnh, --ping gửi một phép thử, --test
//   gọi các kiểm tra cục bộ.
  10 │ static void print_usage(const char *prog_name) {
  11 │     printf("Caro Online Client (C11 / Linux)\n");
  12 │     printf("Usage:\n");
  13 │     printf("  %s [-h host] [-p port] --tui           : Mouse and keyboard on Linux/WSL\n", prog_name);
  14 │     printf("  %s [-h host] [-p port] --cli           : Plain CLI (default for pipes)\n", prog_name);
  15 │     printf("  %s [-h host] [-p port]                 : Auto-detect terminal\n", prog_name);
  16 │     printf("  %s [-h host] [-p port] --ping <msg>    : Batch mode: send PING <msg> and wait for PONG\n", prog_name);
  17 │     printf("  %s --test                              : Run client internal self-tests and exit\n", prog_name);
  18 │     printf("  %s --help                              : Display this usage help\n", prog_name);
  19 │ }
```

</details>

#### M06.2 · `main()`

[`src/client/main.c:22–70`](../src/client/main.c#L22-L70) · Mặc định kết nối IPv4 loopback cổng 8888. Ban đầu chưa chọn chế độ đặc biệt.

<details>
<summary>Đọc mã và giải thích dòng 22–70</summary>

```c
  21 │ /* Chọn chế độ tự kiểm tra, thử kết nối hoặc chơi tương tác. */
// L22–31 · Mặc định kết nối IPv4 loopback cổng 8888. Ban đầu chưa chọn chế độ đặc biệt.
  22 │ int main(int argc, char *argv[]) {
  23 │     const char *host = "127.0.0.1";
  24 │     int port = 8888;
  25 │     bool self_test = false;
  26 │     bool use_tui = false;
  27 │ #ifdef CARO_TUI
  28 │     const char *term = getenv("TERM");
  29 │     use_tui = isatty(STDIN_FILENO) && isatty(STDOUT_FILENO) && term && strcmp(term, "dumb");
  30 │ #endif
  31 │     const char *batch_ping_msg = NULL;

// L33–34 · Gắn SIGINT và SIGTERM vào hàm đặt cờ dừng.
  33 │     signal(SIGINT, client_request_stop);
  34 │     signal(SIGTERM, client_request_stop);

// L36–42 · Duyệt argv. Các cờ -h, -p, --ping lấy thêm đối số kế tiếp.
  36 │     for (int i = 1; i < argc; ++i) {
  37 │         if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) {
  38 │             host = argv[++i];
  39 │         } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
  40 │             port = atoi(argv[++i]);
  41 │         } else if (strcmp(argv[i], "--ping") == 0 && i + 1 < argc) {
  42 │             batch_ping_msg = argv[++i];

// L43–51 · Chọn giao diện, tự kiểm thử hoặc in trợ giúp rồi ra ngay.
  43 │         } else if (strcmp(argv[i], "--tui") == 0) {
  44 │             use_tui = true;
  45 │         } else if (strcmp(argv[i], "--cli") == 0) {
  46 │             use_tui = false;
  47 │         } else if (strcmp(argv[i], "--test") == 0) {
  48 │             self_test = true;
  49 │         } else if (strcmp(argv[i], "--help") == 0) {
  50 │             print_usage(argv[0]);
  51 │             return 0;
  52 │         }
  53 │     }

// L55–56 · Chuẩn bị thư viện socket theo nền tảng. Lỗi trả 1.
  55 │     if (client_net_init() < 0) {
  56 │         return 1;
  57 │     }

// L59–65 · Ưu tiên tự kiểm thử, sau đó ping với thời gian poll 5000 ms, cuối cùng tương tác.
  59 │     int ret = 0;
  60 │     if (self_test) {
  61 │         ret = client_run_self_test();
  62 │     } else if (batch_ping_msg != NULL) {
  63 │         ret = client_run_batch_ping(host, port, batch_ping_msg, 5000);
  64 │     } else {
  65 │         ret = client_run_interactive_loop(host, port, use_tui);
  66 │     }

// L68–69 · Dọn môi trường mạng và chuyển trạng thái trả về cho shell.
  68 │     client_net_cleanup();
  69 │     return ret;
  70 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m07" name="caro-m07"></a>

### M07. Kết nối chủ động và gửi khung từ client

[`src/client/net.c`](../src/client/net.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/net.c</summary>

```c
   1 │ /* Kết nối TCP, gửi trọn một khung và chạy --ping. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include "net.h"
   6 │ #include <errno.h>
```

</details>

#### M07.1 · `client_net_init()`

[`src/client/net.c:9–18`](../src/client/net.c#L9-L18) · Khởi tạo Winsock 2.2 khi biên dịch trên Windows. Trên Linux chỉ trả thành công.

<details>
<summary>Đọc mã và giải thích dòng 9–18</summary>

```c
// L9–17 · Khởi tạo Winsock 2.2 khi biên dịch trên Windows. Trên Linux chỉ trả thành công.
   8 │ /* Khởi tạo thư viện mạng trên Windows. */
   9 │ int client_net_init(void) {
  10 │ #if defined(_WIN32)
  11 │     WSADATA wsa;
  12 │     if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
  13 │         fprintf(stderr, "[-] WSAStartup failed\n");
  14 │         return -1;
  15 │     }
  16 │ #endif
  17 │     return 0;
  18 │ }
```

</details>

#### M07.2 · `client_net_cleanup()`

[`src/client/net.c:21–25`](../src/client/net.c#L21-L25) · Cân bằng WSAStartup ở cuối vòng đời client. Hàm rỗng trên Linux.

<details>
<summary>Đọc mã và giải thích dòng 21–25</summary>

```c
// L21–24 · Cân bằng WSAStartup ở cuối vòng đời client. Hàm rỗng trên Linux.
  20 │ /* Giải phóng tài nguyên Winsock trên Windows. */
  21 │ void client_net_cleanup(void) {
  22 │ #if defined(_WIN32)
  23 │     WSACleanup();
  24 │ #endif
  25 │ }
```

</details>

#### M07.3 · `client_connect_tcp()`

[`src/client/net.c:28–53`](../src/client/net.c#L28-L53) · Tạo socket IPv4 kiểu stream. Hàm trả descriptor khi thành công, −1 nếu thất bại.

<details>
<summary>Đọc mã và giải thích dòng 28–53</summary>

```c
// L28–29 · Tạo socket IPv4 kiểu stream. Hàm trả descriptor khi thành công, −1 nếu thất bại.
  27 │ /* Kết nối TCP tới địa chỉ IPv4 và cổng của máy chủ. */
  28 │ int client_connect_tcp(const char *host, int port) {
  29 │     int sock_fd = (int)socket(AF_INET, SOCK_STREAM, 0);

// L30–32 · socket trả số âm thì chưa có descriptor để đóng.
  30 │     if (sock_fd < 0) {
  31 │         perror("[-] Failed to create socket");
  32 │         return -1;
  33 │     }

// L35–36 · Chuẩn bị biến địa chỉ đích, xóa phần đệm không dùng.
  35 │     struct sockaddr_in srv_addr;
  36 │     memset(&srv_addr, 0, sizeof(srv_addr));

// L37–38 · Chọn IPv4 và đổi cổng sang thứ tự byte mạng bằng htons.
  37 │     srv_addr.sin_family = AF_INET;
  38 │     srv_addr.sin_port = htons((uint16_t)port);

// L40–41 · inet_pton nhận IPv4 dạng số. Chương trình không gọi getaddrinfo để phân giải tên
//   máy.
  40 │     if (inet_pton(AF_INET, host, &srv_addr.sin_addr) <= 0) {
  41 │         fprintf(stderr, "[-] Invalid IP address: %s\n", host);

// L42–43 · Đóng fd đã tạo nếu IP không hợp lệ.
  42 │         socket_close(sock_fd);
  43 │         return -1;
  44 │     }

// L46 · connect chủ động thiết lập kết nối tới địa chỉ server. Socket client vẫn ở chế độ
//   chặn.
  46 │     if (connect(sock_fd, (struct sockaddr *)&srv_addr, sizeof(srv_addr)) < 0) {

// L47–49 · Lỗi kết nối được báo ngay và fd được thu hồi.
  47 │         perror("[-] Connection failed");
  48 │         socket_close(sock_fd);
  49 │         return -1;
  50 │     }

// L52 · Trả fd đã kết nối để cả gửi và nhận cùng dùng.
  52 │     return sock_fd;
  53 │ }
```

</details>

#### M07.4 · `client_send_msg()`

[`src/client/net.c:56–97`](../src/client/net.c#L56-L97) · Nhận chuỗi payload từ tầng lệnh. Kết quả thành công nghĩa là đã giao đủ byte cho TCP cục bộ.

<details>
<summary>Đọc mã và giải thích dòng 56–97</summary>

```c
// L56–57 · Nhận chuỗi payload từ tầng lệnh. Kết quả thành công nghĩa là đã giao đủ byte cho
//   TCP cục bộ.
  55 │ /* Đóng khung thông điệp và gửi đến khi đủ số byte hoặc gặp lỗi. */
  56 │ int client_send_msg(int sock_fd, const char *payload) {
  57 │     if (sock_fd < 0 || !payload) return -1;

// L59–61 · Chuẩn bị mảng khung và hai độ dài. strlen chỉ dùng cho payload dạng chuỗi, trước
//   khi thêm header.
  59 │     uint8_t frame_buf[PROTO_MAX_FRAME_BUFFER];
  60 │     size_t frame_len = 0;
  61 │     size_t payload_len = strlen(payload);

// L63 · Gọi bộ đóng khung chung. frame_len nhận kích thước cả header và dữ liệu.
  63 │     int pack_res = protocol_pack_frame(payload, payload_len, frame_buf, sizeof(frame_buf), &frame_len);

// L64–66 · Lỗi đóng khung thì ngừng gửi. pack_res là trạng thái nội bộ nên tra bằng bảng lỗi
//   ứng dụng có thể ra Unknown error.
  64 │     if (pack_res != PROTO_OK) {
  65 │         fprintf(stderr, "[-] Failed to pack frame: %s\n", protocol_err_str((protocol_err_t)pack_res));
  66 │         return -1;
  67 │     }

// L69–70 · total_sent giữ số byte đã được send nhận. Tiếp tục đến khi đủ độ dài.
  69 │     size_t total_sent = 0;
  70 │     while (total_sent < frame_len) {

// L71–74 · Nhánh Windows dùng kiểu và giao diện Winsock.
  71 │ #if defined(_WIN32)
  72 │         int sent = send((SOCKET)sock_fd, (const char *)(frame_buf + total_sent),
  73 │                         (int)(frame_len - total_sent), 0);
  74 │ #else

// L75–79 · Nhánh POSIX chọn MSG_NOSIGNAL nếu có để tránh bị kết thúc do SIGPIPE ở lần gửi
//   này.
  75 │ #if defined(MSG_NOSIGNAL)
  76 │         int flags = MSG_NOSIGNAL;
  77 │ #else
  78 │         int flags = 0;
  79 │ #endif

// L80–81 · Dịch địa chỉ nguồn và giảm số byte yêu cầu cùng một lượng. Gửi thành công 7 trong
//   18 byte thì lần sau bắt đầu ở vị trí 7, còn 11 byte.
  80 │         ssize_t sent = send(sock_fd, frame_buf + total_sent, frame_len - total_sent, flags);
  81 │ #endif

// L82–88 · Khi lỗi do tín hiệu thì thử lại phần chưa gửi.
  82 │         if (sent < 0) {
  83 │ #if defined(_WIN32)
  84 │             int err = WSAGetLastError();
  85 │             if (err == WSAEINTR) continue;
  86 │ #else
  87 │             if (errno == EINTR) continue;
  88 │ #endif

// L89–90 · Lỗi khác trả −1. Không có hàng TX không chặn ở client như phía server.
  89 │             perror("[-] Failed to send frame to server");
  90 │             return -1;
  91 │         }

// L92–93 · Kết quả 0 sẽ không làm vòng lặp tiến lên nên được coi là lỗi. Số dương được cộng
//   vào tổng.
  92 │         if (sent == 0) return -1;
  93 │         total_sent += (size_t)sent;
  94 │     }

// L96 · Hết byte chờ gửi. Client vẫn phải đợi phản hồi ứng dụng.
  96 │     return 0;
  97 │ }
```

</details>

#### M07.5 · `client_run_batch_ping()`

[`src/client/net.c:100–177`](../src/client/net.c#L100-L177) · Thử một vòng PING và PONG qua TCP rồi đóng kết nối. Tham số timeout_ms chỉ áp dụng cho poll.

<details>
<summary>Đọc mã và giải thích dòng 100–177</summary>

```c
// L100–101 · Thử một vòng PING và PONG qua TCP rồi đóng kết nối. Tham số timeout_ms chỉ áp dụng
//   cho poll.
  99 │ /* Gửi PING một lần và kiểm tra nội dung PONG trả về. */
 100 │ int client_run_batch_ping(const char *host, int port, const char *ping_msg, int timeout_ms) {
 101 │     printf("[*] Connecting to %s:%d (Batch Mode)...\n", host, port);

// L102–104 · Kết nối trước khi tạo payload.
 102 │     int sock_fd = client_connect_tcp(host, port);
 103 │     if (sock_fd < 0) {
 104 │         return 1;
 105 │     }

// L107–110 · Tạo nội dung PING và chuyển qua client_send_msg. Nhánh này chưa kiểm tra kết quả
//   protocol_create_ping.
 107 │     char payload[PROTO_MAX_PAYLOAD_SIZE];
 108 │     protocol_create_ping(ping_msg, payload, sizeof(payload));
 110 │     printf("[*] Sending PING frame (echo='%s')...\n", ping_msg);

// L111–113 · Gửi thất bại thì đóng kết nối và trả 1.
 111 │     if (client_send_msg(sock_fd, payload) < 0) {
 112 │         socket_close(sock_fd);
 113 │         return 1;
 114 │     }

// L116–119 · Khởi tạo RX và mặc định coi phép thử chưa thành công.
 116 │     uint8_t rx_buf[PROTO_MAX_FRAME_BUFFER];
 117 │     size_t rx_len = 0;
 118 │     bool pong_received = false;
 119 │     int exit_code = 1;

// L121–124 · Theo dõi một descriptor, quan tâm đọc.
 121 │     client_pollfd_t pfd;
 122 │     pfd.fd = sock_fd;
 123 │     pfd.events = POLLIN;
 124 │     pfd.revents = 0;

// L126–130 · Hết giờ hoặc lỗi thì đóng. Chờ một lần chưa bảo đảm nhận trọn khung.
 126 │     int ret = client_poll(&pfd, 1, timeout_ms);
 127 │     if (ret <= 0) {
 128 │         fprintf(stderr, "[-] Timeout or error waiting for PONG from server\n");
 129 │         socket_close(sock_fd);
 130 │         return 1;
 131 │     }

// L133–139 · Chỉ khi POLLIN bật mới gọi recv một lần theo nền tảng.
 133 │     if (pfd.revents & POLLIN) {
 134 │ #if defined(_WIN32)
 135 │         int n = recv((SOCKET)sock_fd, (char *)(rx_buf + rx_len),
 136 │                      (int)(sizeof(rx_buf) - rx_len), 0);
 137 │ #else
 138 │         ssize_t n = recv(sock_fd, rx_buf + rx_len, sizeof(rx_buf) - rx_len, 0);
 139 │ #endif

// L140–145 · Cộng số byte và chuẩn bị bộ đệm bóc một khung.
 140 │         if (n > 0) {
 141 │             rx_len += (size_t)n;
 143 │             char extracted[PROTO_MAX_PAYLOAD_SIZE + 1];
 144 │             size_t ext_len = 0;
 145 │             size_t consumed = 0;

// L147–149 · Chỉ xử lý PROTO_OK. Bản batch không tích lũy tiếp khi NEED_MORE_DATA như client
//   tương tác.
 147 │             int unpack_st = protocol_unpack_frame(rx_buf, rx_len, extracted,
 148 │                                                   sizeof(extracted), &ext_len, &consumed);
 149 │             if (unpack_st == PROTO_OK) {

// L150–152 · Parse rồi kiểm tra có đúng PONG hay không.
 150 │                 protocol_msg_t msg;
 151 │                 if (protocol_parse_msg(extracted, ext_len, &msg) == PROTO_OK) {
 152 │                     if (msg.cmd == CMD_PONG) {

// L153–158 · So sánh dữ liệu echo với chuỗi vừa gửi. Phải trùng mới đặt kết quả thành công.
 153 │                         const char *echo = (msg.token_count > 1) ? msg.tokens[1] : "";
 154 │                         printf("[+] PONG received from server: '%s'\n", echo);
 155 │                         if (strcmp(echo, ping_msg) == 0) {
 156 │                             printf("[+] Verified: PONG echo matches PING request successfully!\n");
 157 │                             pong_received = true;
 158 │                             exit_code = 0;

// L159–167 · Ghi lý do nếu echo sai, server báo lỗi hoặc khung chưa bóc được.
 159 │                         } else {
 160 │                             fprintf(stderr, "[-] Echo mismatch: expected '%s', got '%s'\n", ping_msg, echo);
 161 │                         }
 162 │                     } else if (msg.cmd == CMD_ERR) {
 163 │                         fprintf(stderr, "[-] Server returned ERR response\n");
 164 │                     }
 165 │                 }
 166 │             } else {
 167 │                 fprintf(stderr, "[-] Failed to unpack frame from server (code %d)\n", unpack_st);
 168 │             }

// L169–171 · Đường nhận không có byte in cảnh báo mất kết nối.
 169 │         } else {
 170 │             fprintf(stderr, "[-] Connection closed by server\n");
 171 │             printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
 172 │         }
 173 │     }

// L175–176 · Đóng socket dù thành công hay lỗi. Chỉ PONG đúng mới trả 0.
 175 │     socket_close(sock_fd);
 176 │     return pong_received ? exit_code : 1;
 177 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m08" name="caro-m08"></a>

### M08. Đọc mạng đồng thời với thao tác terminal

[`src/client/interactive.c`](../src/client/interactive.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/interactive.c</summary>

```c
   1 │ /* Vòng lặp CLI: nhận sự kiện từ mạng kể cả khi người chơi chưa gõ lệnh. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include "net.h"
   6 │ #include <signal.h>
   7 │ #include <errno.h>
   8 │ #include <stdarg.h>
  28 │ static volatile sig_atomic_t g_stop_requested = 0;
  36 │ typedef struct {
  37 │     uint8_t data[PROTO_MAX_FRAME_BUFFER];
  38 │     size_t len;
  39 │ } input_buffer_t;
```

</details>

#### M08.1 · `client_notice()`

[`src/client/interactive.c:11–26`](../src/client/interactive.c#L11-L26) · Gom thông báo của CLI và TUI qua cùng một hàm có số đối số thay đổi.

<details>
<summary>Đọc mã và giải thích dòng 11–26</summary>

```c
  10 │ /* Hiện thông báo trên giao diện ncursesw hoặc dòng lệnh. */
// L11–13 · Gom thông báo của CLI và TUI qua cùng một hàm có số đối số thay đổi.
  11 │ void client_notice(client_ctx_t *ctx, const char *fmt, ...) {
  12 │     va_list args;
  13 │     va_start(args, fmt);

// L14–17 · TUI bỏ dòng trống đầu, định dạng có giới hạn rồi lấy một dòng cho thanh thông báo.
  14 │     if (ctx->ui) {
  15 │         while (*fmt == '\n') ++fmt;
  16 │         char text[sizeof(ctx->notice)];
  17 │         vsnprintf(text, sizeof(text), fmt, args);
  18 │         text[strcspn(text, "\r\n")] = '\0';
  19 │ #ifdef CARO_TUI
  20 │         tui_notice(ctx, text);
  21 │ #endif

// L22–25 · CLI in trực tiếp. va_end kết thúc việc dùng danh sách đối số ở cả hai chế độ.
  22 │     } else {
  23 │         vprintf(fmt, args);
  24 │     }
  25 │     va_end(args);
  26 │ }
```

</details>

#### M08.2 · `client_request_stop()`

[`src/client/interactive.c:31–34`](../src/client/interactive.c#L31-L34) · Handler chỉ đặt cờ g_stop_requested để ra khỏi vòng tương tác sau đó.

<details>
<summary>Đọc mã và giải thích dòng 31–34</summary>

```c
  30 │ /* Đặt cờ thoát khi máy khách nhận tín hiệu dừng. */
// L31–33 · Handler chỉ đặt cờ g_stop_requested để ra khỏi vòng tương tác sau đó.
  31 │ void client_request_stop(int sig) {
  32 │     (void)sig;
  33 │     g_stop_requested = 1;
  34 │ }
```

</details>

#### M08.3 · `read_server()`

[`src/client/interactive.c:42–77`](../src/client/interactive.c#L42-L77) · Đọc nối vào buf có tuổi thọ qua nhiều lượt poll. Giá trị false yêu cầu vòng ngoài ngừng kết nối.

<details>
<summary>Đọc mã và giải thích dòng 42–77</summary>

```c
  41 │ /* Đọc dữ liệu máy chủ, xử lý khung đủ và giữ phần khung dở. */
// L42 · Đọc nối vào buf có tuổi thọ qua nhiều lượt poll. Giá trị false yêu cầu vòng ngoài
//   ngừng kết nối.
  42 │ static bool read_server(client_ctx_t *ctx, input_buffer_t *buf) {

// L43–44 · Địa chỉ bắt đầu nằm ngay sau phần còn lại từ lần trước. Độ dài đọc tối đa bằng
//   phần trống.
  43 │     int n = (int)recv(ctx->sock_fd, (char *)buf->data + buf->len,
  44 │                       (int)(sizeof(buf->data) - buf->len), 0);

// L45–51 · Phân biệt lỗi có thể thử lại trên Winsock và Linux. Trả true để tiếp tục vòng
//   ngoài.
  45 │     if (n < 0) {
  46 │ #ifdef _WIN32
  47 │         int err = WSAGetLastError();
  48 │         if (err == WSAEWOULDBLOCK || err == WSAEINTR) return true;
  49 │ #else
  50 │         if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return true;
  51 │ #endif
  52 │     }

// L53–54 · EOF hoặc lỗi không phục hồi được báo bằng false.
  53 │     if (n <= 0) {
  54 │         return false;
  55 │     }

// L56–57 · Cộng byte mới. offset là số byte đã tiêu thụ trong lượt này.
  56 │     buf->len += (size_t)n;
  57 │     size_t offset = 0;

// L58–60 · Lặp vì cùng một lần đọc có thể chứa nhiều thông điệp.
  58 │     while (offset < buf->len) {
  59 │         char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
  60 │         size_t len = 0, consumed = 0;

// L61–62 · Chỉ đưa phần chưa bóc vào parser khung.
  61 │         int rc = protocol_unpack_frame(buf->data + offset, buf->len - offset, payload,
  62 │                                        sizeof(payload), &len, &consumed);

// L63 · Thiếu dữ liệu thì dừng tạm, giữ lại phần dư.
  63 │         if (rc == PROTO_NEED_MORE_DATA) break;

// L64–66 · Lỗi khung thật sự khiến client chấm dứt kết nối.
  64 │         if (rc != PROTO_OK) {
  65 │             fprintf(stderr, "\n[-] Protocol frame error from server: %d\n", rc);
  66 │             return false;
  67 │         }

// L68–69 · Cập nhật giao diện và trạng thái qua bộ xử lý sự kiện, tăng offset theo chiều dài
//   cả khung.
  68 │         client_display_server_message(ctx, payload, len);
  69 │         offset += consumed;
  70 │     }

// L71–74 · Dồn đuôi về đầu một lần sau vòng lặp. CLI chỉ in prompt khi không nhận chuỗi dữ
//   liệu nhiều khung.
  71 │     if (offset) {
  72 │         buf->len -= offset;
  73 │         memmove(buf->data, buf->data + offset, buf->len);
  74 │         if (!ctx->ui && !ctx->lb_active && !ctx->glog_active) client_print_prompt(ctx);
  75 │     }

// L76 · Báo kết nối có thể tiếp tục.
  76 │     return true;
  77 │ }
```

</details>

#### M08.4 · `client_run_interactive_loop()`

[`src/client/interactive.c:80–234`](../src/client/interactive.c#L80-L234) · Vòng lặp tương tác dùng chung cho chế độ gõ lệnh và chuột.

<details>
<summary>Đọc mã và giải thích dòng 80–234</summary>

```c
  79 │ /* Theo dõi đồng thời socket và thao tác của người chơi trên terminal. */
// L80 · Vòng lặp tương tác dùng chung cho chế độ gõ lệnh và chuột.
  80 │ int client_run_interactive_loop(const char *host, int port, bool use_tui) {

// L81–86 · Nếu biên dịch thiếu CARO_TUI mà người dùng chọn --tui thì giải thích cách build.
  81 │ #ifndef CARO_TUI
  82 │     if (use_tui) {
  83 │         fputs("Rebuild on Linux with libncurses-dev and make clean && make TUI=1 client.\n", stderr);
  84 │         return 1;
  85 │     }
  86 │ #endif

// L87–94 · In địa chỉ đích rồi kết nối. Không tạo giao diện khi không có socket.
  87 │     printf("======================================================================\n");
  88 │     printf("                CARO ONLINE CLI CLIENT (C11 / Linux)                  \n");
  89 │     printf("======================================================================\n");
  90 │     printf("[*] Connecting to server at %s:%d...\n", host, port);
  92 │     int sock_fd = client_connect_tcp(host, port);
  93 │     if (sock_fd < 0) {
  94 │         return 1;
  95 │     }

// L97–105 · Gắn fd vào trạng thái client. Khởi tạo ncursesw khi được yêu cầu, thất bại thì
//   đóng fd.
  97 │     client_ctx_t ctx;
  98 │     client_ctx_init(&ctx, sock_fd);
 100 │ #ifdef CARO_TUI
 101 │     if (use_tui && !tui_start(&ctx)) {
 102 │         socket_close(sock_fd);
 103 │         return 1;
 104 │     }
 105 │ #endif

// L106–109 · CLI in lời chào và dấu nhắc. TUI đã tự vẽ khi khởi động.
 106 │     if (!use_tui) {
 107 │         printf("[+] Connected successfully to server!\n");
 108 │         printf("[*] Type 'help' for available commands, 'quit' to exit.\n\n");
 109 │         client_print_prompt(&ctx);
 110 │     }

// L112–114 · RX phải nằm ngoài vòng lặp để phần thiếu được giữ lại qua nhiều lần poll.
 112 │     input_buffer_t rx = {0};
 113 │     bool running = true;
 114 │     bool connection_lost = false;

// L116–119 · POSIX có thêm bộ đệm riêng cho stdin. Dữ liệu nhập bàn phím và byte mạng có quy
//   tắc tách khác nhau.
 116 │ #if !defined(_WIN32)
 117 │     char stdin_buf[2048];
 118 │     size_t stdin_len = 0;
 119 │ #endif

// L121–123 · Cờ chạy thông thường và cờ do tín hiệu đều có thể kết thúc vòng lặp.
 121 │     while (running && !g_stop_requested) {
 122 │ #if !defined(_WIN32)
 123 │         /* Check if stdin_buf already has a complete line from a previous read */

// L124 · Tìm LF trong phần lệnh CLI đang có trước khi ngủ chờ fd.
 124 │         char *newline_pos = memchr(stdin_buf, '\n', stdin_len);

// L126–131 · Giới hạn số ký tự sao chép và luôn thêm NUL.
 126 │         if (newline_pos != NULL) {
 127 │             size_t line_len = (size_t)(newline_pos - stdin_buf);
 128 │             char line[1024];
 129 │             size_t copy_len = (line_len < sizeof(line) - 1) ? line_len : sizeof(line) - 1;
 130 │             memcpy(line, stdin_buf, copy_len);
 131 │             line[copy_len] = '\0';

// L133–137 · Dồn phần dòng sau về đầu rồi điều phối lệnh đã tách.
 133 │             size_t consumed = line_len + 1;
 134 │             memmove(stdin_buf, stdin_buf + consumed, stdin_len - consumed);
 135 │             stdin_len -= consumed;
 137 │             client_dispatch_user_input(&ctx, line, &running);

// L138–144 · Nếu còn chạy thì in prompt và lặp lại để xử lý dòng tiếp.
 138 │             if (running) {
 139 │                 client_print_prompt(&ctx);
 140 │             }
 141 │             continue;
 142 │         }
 144 │         /* POSIX: poll() monitors both stdin (fd 0) and socket_fd */

// L145–148 · pfds[0] theo dõi đầu vào chuẩn của terminal.
 145 │         client_pollfd_t pfds[2];
 146 │         pfds[0].fd = STDIN_FILENO;
 147 │         pfds[0].events = POLLIN;
 148 │         pfds[0].revents = 0;

// L150–152 · pfds[1] theo dõi socket của server.
 150 │         pfds[1].fd = sock_fd;
 151 │         pfds[1].events = POLLIN;
 152 │         pfds[1].revents = 0;

// L154 · Chờ tối đa 40 ms cho TUI hoặc 100 ms cho CLI. Đây là thời gian chờ sự kiện, không
//   phải thời hạn đi quân.
 154 │         int poll_res = client_poll(pfds, 2, use_tui ? 40 : 100);

// L155–161 · EINTR thử lại. Lỗi khác ngừng vòng.
 155 │         if (poll_res < 0) {
 156 │             if (errno == EINTR) continue;
 157 │             perror("[-] poll error");
 158 │             break;
 159 │         }
 161 │         /* 1. Check data from server */

// L162–165 · Xét socket trước nhánh phím. Có thể nhận lời mời khi người dùng chưa gõ Enter.
 162 │         if (pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
 163 │             if (!read_server(&ctx, &rx)) {
 164 │                 connection_lost = true;
 165 │                 break;
 166 │             }
 167 │         }

// L169–173 · TUI dừng nếu stdin lỗi, vẽ lại sau sự kiện mạng rồi xử lý phím hoặc chuột đã có.
 169 │ #ifdef CARO_TUI
 170 │         if (use_tui) {
 171 │             if (pfds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) break;
 172 │             /* wgetch also drains buffered keys and delivers KEY_RESIZE. */
 173 │             tui_step(&ctx, (pfds[0].revents & POLLIN) != 0, pfds[1].revents != 0, &running);

// L174–177 · continue giữ byte của terminal cho ncursesw, tránh đọc lại bằng CLI.
 174 │             continue;
 175 │         }
 176 │ #endif
 177 │         /* 2. Check user input from stdin */

// L178–182 · CLI dùng read nối vào bộ đệm dòng, chừa một byte NUL.
 178 │         if (running && (pfds[0].revents & (POLLIN | POLLHUP))) {
 179 │             ssize_t n = read(STDIN_FILENO, stdin_buf + stdin_len, sizeof(stdin_buf) - stdin_len - 1);
 180 │             if (n > 0) {
 181 │                 stdin_len += (size_t)n;
 182 │                 stdin_buf[stdin_len] = '\0';

// L183–194 · EOF vẫn cho cơ hội xử lý đoạn cuối chưa có LF rồi thoát.
 183 │             } else if (n == 0) {
 184 │                 if (stdin_len > 0) {
 185 │                     char line[1024];
 186 │                     size_t copy_len = (stdin_len < sizeof(line) - 1) ? stdin_len : sizeof(line) - 1;
 187 │                     memcpy(line, stdin_buf, copy_len);
 188 │                     line[copy_len] = '\0';
 189 │                     stdin_len = 0;
 190 │                     client_dispatch_user_input(&ctx, line, &running);
 191 │                 }
 192 │                 printf("\n[*] Stdin EOF detected. Exiting...\n");
 193 │                 running = false;
 194 │                 break;
 195 │             }
 196 │         }

// L197–208 · Windows dùng một poll trên socket với khoảng đợi 50 ms.
 197 │ #else
 198 │         /* Windows fallback */
 199 │         client_pollfd_t pfd;
 200 │         pfd.fd = sock_fd;
 201 │         pfd.events = POLLIN;
 202 │         pfd.revents = 0;
 204 │         int poll_res = client_poll(&pfd, 1, 50);
 205 │         if (poll_res > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR))) {
 206 │             if (!read_server(&ctx, &rx)) {
 207 │                 connection_lost = true;
 208 │                 break;
 209 │             }
 210 │         }

// L212–221 · Nhánh Windows hỏi bàn phím qua _kbhit và lấy dòng. Cơ chế này khác bản Linux
//   chạy trong Docker.
 212 │         if (_kbhit()) {
 213 │             char line[1024];
 214 │             if (fgets(line, sizeof(line), stdin) != NULL) {
 215 │                 client_dispatch_user_input(&ctx, line, &running);
 216 │                 if (running) {
 217 │                     client_print_prompt(&ctx);
 218 │                 }
 219 │             }
 220 │         }
 221 │ #endif
 222 │     }

// L224–226 · Khôi phục terminal trước khi in thông báo kết thúc.
 224 │ #ifdef CARO_TUI
 225 │     if (ctx.ui) tui_end(&ctx);
 226 │ #endif

// L227–233 · Đóng socket và phân biệt mất kết nối với thoát thông thường bằng mã trả về.
 227 │     if (connection_lost) printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
 228 │     printf("[*] Closing client socket...\n");
 229 │     socket_close(sock_fd);
 230 │     if (!connection_lost) {
 231 │         printf("[+] Client exited cleanly.\n");
 232 │     }
 233 │     return connection_lost ? 1 : 0;
 234 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m09" name="caro-m09"></a>

### M09. Khung TCP và thứ tự byte

[`src/common/frame.c`](../src/common/frame.c) · 2 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/common/frame.c</summary>

```c
   1 │ /* Khung TCP: 4 byte độ dài theo thứ tự mạng, tiếp theo là payload kết thúc bằng LF. */
   2 │ #include "protocol.h"
   3 │ #include <string.h>
```

</details>

#### M09.1 · `protocol_pack_frame()`

[`src/common/frame.c:6–45`](../src/common/frame.c#L6-L45) · Tạo một khung vào vùng nhớ của bên gọi. payload_len tính bằng byte, max_out là sức chứa, out_len là số byte cần đưa cho send.

<details>
<summary>Đọc mã và giải thích dòng 6–45</summary>

```c
// L6–7 · Tạo một khung vào vùng nhớ của bên gọi. payload_len tính bằng byte, max_out là sức
//   chứa, out_len là số byte cần đưa cho send.
   5 │ /* Thêm độ dài 4 byte và bảo đảm nội dung khung kết thúc bằng LF. */
   6 │ int protocol_pack_frame(const char *payload, size_t payload_len,
   7 │                         uint8_t *out_buf, size_t max_out, size_t *out_len) {

// L8–9 · Không thể đọc nguồn hoặc ghi kết quả khi thiếu một trong ba con trỏ.
   8 │     if (!payload || !out_buf || !out_len) {
   9 │         return PROTO_ERR_INVALID_PARAM;
  10 │     }

// L12–13 · Độ dài 0 yêu cầu tự đếm bằng strlen. Cách này đòi hỏi chuỗi C đã kết thúc bằng
//   NUL.
  12 │     if (payload_len == 0) {
  13 │         payload_len = strlen(payload);
  14 │     }

// L16–20 · Chuỗi vẫn rỗng thì dừng trước phép truy cập vị trí len − 1.
  16 │     if (payload_len == 0) {
  17 │         return PROTO_ERR_INVALID_PARAM;
  18 │     }
  20 │     /* Check whether trailing newline '\n' is needed */

// L21–22 · Ký tự cuối chưa là LF thì dự trù thêm một byte. LF có sẵn được tính đúng một lần.
  21 │     bool needs_newline = (payload[payload_len - 1] != '\n');
  22 │     size_t final_payload_len = payload_len + (needs_newline ? 1 : 0);

// L24–25 · So sánh giới hạn 4096 sau khi tính LF. Một chuỗi 4096 byte thiếu LF sẽ bị từ chối.
  24 │     if (final_payload_len > PROTO_MAX_PAYLOAD_SIZE) {
  25 │         return PROTO_ERR_PAYLOAD_TOO_LARGE;
  26 │     }

// L28–33 · Tổng là 4 + N. Đích phải chứa đủ cả hai phần trước khi ghi.
  28 │     size_t total_len = PROTO_HEADER_SIZE + final_payload_len;
  29 │     if (max_out < total_len) {
  30 │         return PROTO_ERR_BUFFER_OVERFLOW;
  31 │     }
  33 │     /* Encode 4-byte length in network byte order (big-endian) */

// L34 · htonl chuyển giá trị 32 bit sang thứ tự byte mạng. Với N = 14, bốn byte trên dây là
//   00 00 00 0E.
  34 │     uint32_t len_be = htonl((uint32_t)final_payload_len);

// L35–37 · Sao chép bốn byte nhị phân. Dùng strlen với vùng này sẽ gặp số 0 ngay đầu.
  35 │     memcpy(out_buf, &len_be, PROTO_HEADER_SIZE);
  37 │     /* Copy payload body */

// L38 · Ghi nội dung sau tiêu đề. Không sao chép dấu kết thúc chuỗi C.
  38 │     memcpy(out_buf + PROTO_HEADER_SIZE, payload, payload_len);

// L39–40 · Ghi LF vào byte cuối nếu cần.
  39 │     if (needs_newline) {
  40 │         out_buf[PROTO_HEADER_SIZE + payload_len] = '\n';
  41 │     }

// L43–44 · Trả số byte của cả khung qua con trỏ và mã thành công qua return.
  43 │     *out_len = total_len;
  44 │     return PROTO_OK;
  45 │ }
```

</details>

#### M09.2 · `protocol_unpack_frame()`

[`src/common/frame.c:48–102`](../src/common/frame.c#L48-L102) · Thử bóc đúng một khung ở đầu bộ đệm. in_len đếm byte đang có, max_payload là dung lượng đích.

<details>
<summary>Đọc mã và giải thích dòng 48–102</summary>

```c
// L48–50 · Thử bóc đúng một khung ở đầu bộ đệm. in_len đếm byte đang có, max_payload là dung
//   lượng đích.
  47 │ /* Tách một khung hoàn chỉnh và trả số byte đã dùng trong bộ đệm. */
  48 │ int protocol_unpack_frame(const uint8_t *in_buf, size_t in_len,
  49 │                           char *out_payload, size_t max_payload,
  50 │                           size_t *out_payload_len, size_t *consumed_bytes) {

// L51–52 · Kiểm tra cả hai con trỏ kết quả. Chúng có đơn vị khác nhau.
  51 │     if (!in_buf || !out_payload || !out_payload_len || !consumed_bytes) {
  52 │         return PROTO_ERR_INVALID_PARAM;
  53 │     }

// L55–58 · Mặc định chưa lấy gì ra. Nhánh chờ thêm dữ liệu giữ nguyên hai giá trị 0.
  55 │     *consumed_bytes = 0;
  56 │     *out_payload_len = 0;
  58 │     /* Need at least 4 bytes for header */

// L59–63 · Ví dụ đã nhận 00 00. Hai byte này chưa cho biết kích thước. Không dịch RX.
  59 │     if (in_len < PROTO_HEADER_SIZE) {
  60 │         return PROTO_NEED_MORE_DATA;
  61 │     }
  63 │     /* Decode big-endian length */

// L64 · Tạo biến 32 bit cục bộ có căn chỉnh phù hợp.
  64 │     uint32_t len_be;

// L65 · Chép header từ vùng byte thay vì ép địa chỉ có thể lệch hàng thành con trỏ số nguyên.
  65 │     memcpy(&len_be, in_buf, PROTO_HEADER_SIZE);

// L66–68 · ntohl cho lại giá trị N theo cách máy cục bộ biểu diễn.
  66 │     uint32_t payload_len = ntohl(len_be);
  68 │     /* Zero payload length is invalid in Caro protocol */

// L69–73 · N bằng 0 trái quy ước vì payload phải có ít nhất LF.
  69 │     if (payload_len == 0) {
  70 │         return PROTO_ERR_INVALID_FRAME;
  71 │     }
  73 │     /* Safety check against gigantic frames / denial of service */

// L74–75 · N vượt trần thì kết luận ngay từ header.
  74 │     if (payload_len > PROTO_MAX_PAYLOAD_SIZE) {
  75 │         return PROTO_ERR_PAYLOAD_TOO_LARGE;
  76 │     }

// L78–80 · Tổng độ dài cần có tính cả bốn byte đã xem.
  78 │     size_t total_frame_len = (size_t)PROTO_HEADER_SIZE + (size_t)payload_len;
  80 │     /* Check if complete frame has arrived in input buffer */

// L81–85 · N = 14, in_len = 10 thì thiếu 8 byte. Chưa gọi parser.
  81 │     if (in_len < total_frame_len) {
  82 │         return PROTO_NEED_MORE_DATA;
  83 │     }
  85 │     /* Check if caller's output buffer can hold payload + null terminator */

// L86–90 · Phải chừa một ô cho NUL nội bộ. Mảng 4097 chứa được payload tối đa 4096.
  86 │     if (max_payload < (size_t)payload_len + 1) {
  87 │         return PROTO_ERR_BUFFER_OVERFLOW;
  88 │     }
  90 │     /* Extract payload */

// L91 · Bỏ qua header, chỉ chép N byte của khung thứ nhất.
  91 │     memcpy(out_payload, in_buf + PROTO_HEADER_SIZE, payload_len);

// L92–94 · NUL giúp dùng API chuỗi C. Nó nằm sau payload và không được tính vào N.
  92 │     out_payload[payload_len] = '\0';
  94 │     /* Verify payload terminates with newline */

// L95–96 · Kiểm tra byte N − 1 thật sự là LF. Đủ độ dài vẫn có thể sai định dạng.
  95 │     if (out_payload[payload_len - 1] != '\n') {
  96 │         return PROTO_ERR_INVALID_FRAME;
  97 │     }

// L99–101 · Bên gọi đưa N cho parser và bỏ 4 + N khỏi RX. Nếu RX dài 27 và N = 14 thì giữ lại
//   9 byte.
  99 │     *out_payload_len = (size_t)payload_len;
 100 │     *consumed_bytes = total_frame_len;
 101 │     return PROTO_OK;
 102 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m10" name="caro-m10"></a>

### M10. Từ điển lệnh, tách trường và số nguyên

[`src/common/protocol.c`](../src/common/protocol.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/common/protocol.c</summary>

```c
   1 │ /* Tên lệnh, mã lỗi và các hàm dùng chung để đọc trường dữ liệu. */
   2 │ #include "protocol.h"
   3 │ #include <string.h>
   4 │ #include <ctype.h>
   5 │ #include <errno.h>
   6 │ #include <stdlib.h>
   8 │ /* Command string mapping table */
   9 │ typedef struct {
  10 │     proto_cmd_t cmd;
  11 │     const char *str;
  12 │ } cmd_map_t;
  14 │ static const cmd_map_t CMD_TABLE[] = {
  15 │     { CMD_PING,             "PING" },
  16 │     { CMD_PONG,             "PONG" },
  17 │     { CMD_ERR,              "ERR" },
  18 │     { CMD_REGISTER,         "REGISTER" },
  19 │     { CMD_LOGIN,            "LOGIN" },
  20 │     { CMD_OK,               "OK" },
  21 │     { CMD_GET_ONLINE,       "GET_ONLINE" },
  22 │     { CMD_ONLINE_LIST,      "ONLINE_LIST" },
  23 │     { CMD_CHALLENGE,        "CHALLENGE" },
  24 │     { CMD_CHALLENGE_REQ,    "CHALLENGE_REQ" },
  25 │     { CMD_CHALLENGE_RESP,   "CHALLENGE_RESP" },
  26 │     { CMD_CHALLENGE_END,    "CHALLENGE_END" },
  27 │     { CMD_GAME_START,       "GAME_START" },
  28 │     { CMD_MOVE,             "MOVE" },
  29 │     { CMD_MOVE_ACK,         "MOVE_ACK" },
  30 │     { CMD_MOVE_BROADCAST,   "MOVE_BROADCAST" },
  31 │     { CMD_RESIGN,           "RESIGN" },
  32 │     { CMD_OFFER_DRAW,       "OFFER_DRAW" },
  33 │     { CMD_DRAW_RESP,        "DRAW_RESP" },
  34 │     { CMD_GAME_OVER,        "GAME_OVER" },
  35 │     { CMD_GET_LEADERBOARD,  "GET_LEADERBOARD" },
  36 │     { CMD_GET_GAME_LOG,     "GET_GAME_LOG" },
  37 │     { CMD_LEADERBOARD_HDR,  "LEADERBOARD_HDR" },
  38 │     { CMD_LEADERBOARD_ROW,  "LEADERBOARD_ROW" },
  39 │     { CMD_LEADERBOARD_END,  "LEADERBOARD_END" },
  40 │     { CMD_GAME_LOG_HDR,     "GAME_LOG_HDR" },
  41 │     { CMD_GAME_LOG_MOVE,    "GAME_LOG_MOVE" },
  42 │     { CMD_GAME_LOG_END,     "GAME_LOG_END" },
  43 │     { CMD_STATS_UPDATE,     "STATS_UPDATE" },
  44 │     { CMD_CLOCK,            "CLOCK" },
  45 │     { CMD_UNKNOWN,          NULL }
  46 │ };
```

</details>

#### M10.1 · `protocol_cmd_from_str()`

[`src/common/protocol.c:49–57`](../src/common/protocol.c#L49-L57) · Tra tên lệnh trên dây trong CMD_TABLE ở dòng 14–45. Chuỗi NULL được xếp vào nhóm chưa biết.

<details>
<summary>Đọc mã và giải thích dòng 49–57</summary>

```c
  48 │ /* Tra mã lệnh theo tên nhận trên mạng. */
// L49–50 · Tra tên lệnh trên dây trong CMD_TABLE ở dòng 14–45. Chuỗi NULL được xếp vào nhóm
//   chưa biết.
  49 │ proto_cmd_t protocol_cmd_from_str(const char *cmd_str) {
  50 │     if (!cmd_str) return CMD_UNKNOWN;

// L51–53 · strcmp so khớp phân biệt chữ hoa thường. Mục có str bằng NULL đánh dấu hết bảng.
  51 │     for (size_t i = 0; CMD_TABLE[i].str != NULL; ++i) {
  52 │         if (strcmp(cmd_str, CMD_TABLE[i].str) == 0) {
  53 │             return CMD_TABLE[i].cmd;
  54 │         }
  55 │     }

// L56 · Tên không khớp trả CMD_UNKNOWN để tầng trên xử lý.
  56 │     return CMD_UNKNOWN;
  57 │ }
```

</details>

#### M10.2 · `protocol_cmd_to_str()`

[`src/common/protocol.c:60–67`](../src/common/protocol.c#L60-L67) · Ánh xạ ngược enum nội bộ sang tên giao thức cho việc tạo lệnh và in thông báo.

<details>
<summary>Đọc mã và giải thích dòng 60–67</summary>

```c
  59 │ /* Đổi mã lệnh nội bộ thành tên dùng trong giao thức. */
// L60–63 · Ánh xạ ngược enum nội bộ sang tên giao thức cho việc tạo lệnh và in thông báo.
  60 │ const char *protocol_cmd_to_str(proto_cmd_t cmd) {
  61 │     for (size_t i = 0; CMD_TABLE[i].str != NULL; ++i) {
  62 │         if (CMD_TABLE[i].cmd == cmd) {
  63 │             return CMD_TABLE[i].str;
  64 │         }
  65 │     }

// L66 · Giá trị không có trong bảng nhận chuỗi dự phòng.
  66 │     return "UNKNOWN";
  67 │ }
```

</details>

#### M10.3 · `protocol_err_str()`

[`src/common/protocol.c:70–94`](../src/common/protocol.c#L70-L94) · Chuyển mã lỗi ứng dụng thành lời mô tả dùng chung. Việc khai báo mã riêng không đảm bảo mọi lỗi đều gửi được một khung ERR.

<details>
<summary>Đọc mã và giải thích dòng 70–94</summary>

```c
  69 │ /* Tra thông báo mặc định theo mã lỗi Caro. */
// L70–71 · Chuyển mã lỗi ứng dụng thành lời mô tả dùng chung. Việc khai báo mã riêng không
//   đảm bảo mọi lỗi đều gửi được một khung ERR.
  70 │ const char *protocol_err_str(int err_code) {
  71 │     switch (err_code) {

// L72–76 · Nhóm thành công, định dạng, tên lệnh và đối số.
  72 │         case ERR_OK:                  return "OK";
  73 │         case ERR_BAD_FRAME:           return "Bad frame format or invalid framing header";
  74 │         case ERR_UNKNOWN_CMD:         return "Unknown command";
  75 │         case ERR_INVALID_PARAM:       return "Invalid parameter(s)";
  76 │         case ERR_PAYLOAD_TOO_LARGE:   return "Payload exceeds maximum allowed size";

// L77–80 · Nhóm tài khoản và đăng nhập.
  77 │         case ERR_UNAUTHORIZED:        return "Unauthorized action; login required";
  78 │         case ERR_AUTH_FAILED:         return "Authentication failed; invalid username or password";
  79 │         case ERR_USER_EXISTS:         return "Username already exists";
  80 │         case ERR_ALREADY_LOGGED_IN:   return "Account is already logged in elsewhere";

// L81–84 · Nhóm người chơi, lời mời và hết hạn.
  81 │         case ERR_USER_NOT_FOUND:      return "Target user not found";
  82 │         case ERR_USER_BUSY:           return "Target user is currently busy or in a match";
  83 │         case ERR_INVITE_EXPIRED:      return "Challenge invitation expired (30s timeout)";
  84 │         case ERR_INVITE_INVALID:      return "Invalid or non-existent challenge invitation";

// L85–89 · Nhóm ván đấu. 401 là sai lượt, 403 là sai số thứ tự nước đi trong Caro.
  85 │         case ERR_NOT_IN_GAME:         return "User is not currently in an active game";
  86 │         case ERR_NOT_YOUR_TURN:       return "Not your turn to make a move";
  87 │         case ERR_INVALID_MOVE:        return "Invalid move: coordinate out of bounds or cell occupied";
  88 │         case ERR_SEQ_MISMATCH:        return "Sequence number mismatch; out of sync";
  89 │         case ERR_GAME_NOT_FOUND:      return "Game ID not found";

// L90–92 · Nhóm lỗi nội bộ và SQLite. Nhánh default giữ hàm dùng được với mã chưa biết.
  90 │         case ERR_INTERNAL_SERVER:     return "Internal server error";
  91 │         case ERR_DATABASE:            return "Database operation failed";
  92 │         default:                      return "Unknown error";
  93 │     }
  94 │ }
```

</details>

#### M10.4 · `protocol_tokenize()`

[`src/common/protocol.c:97–155`](../src/common/protocol.c#L97-L155) · Tách một payload đã bỏ header thành mảng trường có giới hạn cố định. Hàm trả trạng thái, còn số trường đi qua token_count.

<details>
<summary>Đọc mã và giải thích dòng 97–155</summary>

```c
  96 │ /* Tách nội dung thông điệp thành các trường ngăn bởi ký tự TAB. */
// L97–99 · Tách một payload đã bỏ header thành mảng trường có giới hạn cố định. Hàm trả trạng
//   thái, còn số trường đi qua token_count.
  97 │ int protocol_tokenize(const char *payload, size_t payload_len,
  98 │                       char tokens[PROTO_MAX_TOKENS][PROTO_MAX_TOKEN_LEN],
  99 │                       int *token_count) {

// L100–104 · Kiểm tra địa chỉ, khởi tạo số trường về 0.
 100 │     if (!payload || !tokens || !token_count) {
 101 │         return PROTO_ERR_INVALID_PARAM;
 102 │     }
 104 │     *token_count = 0;

// L106–114 · Nếu không truyền độ dài thì đếm chuỗi C. Từ chối đầu vào trống.
 106 │     if (payload_len == 0) {
 107 │         payload_len = strlen(payload);
 108 │     }
 110 │     if (payload_len == 0) {
 111 │         return PROTO_ERR_INVALID_FRAME;
 112 │     }
 114 │     /* Strip trailing '\r' and '\n' */

// L115–117 · Lùi qua toàn bộ CR và LF cuối. Việc kiểm tra LF cuối khung đã làm ở frame.c.
 115 │     size_t clean_len = payload_len;
 116 │     while (clean_len > 0 && (payload[clean_len - 1] == '\n' || payload[clean_len - 1] == '\r')) {
 117 │         clean_len--;
 118 │     }

// L120–121 · Dòng chỉ gồm ký tự xuống dòng không có tên lệnh.
 120 │     if (clean_len == 0) {
 121 │         return PROTO_ERR_INVALID_FRAME;
 122 │     }

// L124–125 · token_idx là số thứ tự trường, char_idx là vị trí byte trong trường hiện tại.
 124 │     size_t token_idx = 0;
 125 │     size_t char_idx = 0;

// L127–128 · Duyệt từng byte phần còn lại. Khoảng trắng thông thường chưa phải dấu tách.
 127 │     for (size_t i = 0; i < clean_len; ++i) {
 128 │         char c = payload[i];

// L130–134 · Gặp TAB thì kết thúc chuỗi, chuyển sang trường tiếp và đặt lại vị trí. Hai TAB
//   liền nhau tạo một trường trống.
 130 │         if (c == '\t') {
 131 │             /* Terminate current token */
 132 │             tokens[token_idx][char_idx] = '\0';
 133 │             token_idx++;
 134 │             char_idx = 0;

// L136–137 · Đủ 80 trường thì dừng. Đây là hành vi cắt bớt, cần nhớ khi nhận xét mức kiểm tra
//   đầu vào.
 136 │             if (token_idx >= PROTO_MAX_TOKENS) {
 137 │                 break;
 138 │             }

// L139–147 · Mỗi trường chỉ giữ tối đa 255 byte và chừa chỗ cho NUL. Byte dư bị bỏ qua.
 139 │         } else {
 140 │             if (char_idx < PROTO_MAX_TOKEN_LEN - 1) {
 141 │                 tokens[token_idx][char_idx++] = c;
 142 │             }
 143 │             /* Silently truncate token if exceeding MAX_TOKEN_LEN */
 144 │         }
 145 │     }
 147 │     /* Terminate final token */

// L148–150 · Đóng trường cuối nếu mảng còn chỗ, kể cả trường rỗng cuối.
 148 │     if (token_idx < PROTO_MAX_TOKENS) {
 149 │         tokens[token_idx][char_idx] = '\0';
 150 │         token_idx++;
 151 │     }

// L153–154 · Trả số trường đã giữ. Sau đó từng parser mới kiểm tra số lượng theo lệnh.
 153 │     *token_count = (int)token_idx;
 154 │     return PROTO_OK;
 155 │ }
```

</details>

#### M10.5 · `protocol_parse_uint32()`

[`src/common/protocol.c:158–180`](../src/common/protocol.c#L158-L180) · Xác thực một số nguyên không dấu ở dạng chữ. Có thể truyền out_val rỗng khi chỉ muốn kiểm tra.

<details>
<summary>Đọc mã và giải thích dòng 158–180</summary>

```c
 157 │ /* Kiểm tra chuỗi chữ số và chuyển thành số nguyên 32 bit không dấu. */
// L158 · Xác thực một số nguyên không dấu ở dạng chữ. Có thể truyền out_val rỗng khi chỉ muốn
//   kiểm tra.
 158 │ bool protocol_parse_uint32(const char *str, uint32_t *out_val) {

// L159–160 · Bác con trỏ rỗng và chuỗi rỗng.
 159 │     if (!str || *str == '\0') {
 160 │         return false;
 161 │     }

// L162–164 · Từng byte phải là chữ số. Ép unsigned char trước isdigit để dùng đúng miền đầu
//   vào.
 162 │     for (const char *p = str; *p != '\0'; p++) {
 163 │         if (!isdigit((unsigned char)*p)) {
 164 │             return false;
 165 │         }
 166 │     }

// L167–169 · Xóa errno từ lần gọi cũ, khởi tạo con trỏ cuối rồi chuyển cơ số 10.
 167 │     errno = 0;
 168 │     char *endptr = NULL;
 169 │     unsigned long long val = strtoull(str, &endptr, 10);

// L170–171 · Bác tràn miền chuyển đổi, không đọc được chữ số hoặc còn ký tự thừa.
 170 │     if (errno == ERANGE || endptr == str || *endptr != '\0') {
 171 │         return false;
 172 │     }

// L173–174 · Khớp miền uint32_t kể cả khi unsigned long long lớn hơn 32 bit.
 173 │     if (val > (unsigned long long)UINT32_MAX) {
 174 │         return false;
 175 │     }

// L176–179 · Chỉ ghi kết quả đã kiểm tra rồi báo true.
 176 │     if (out_val) {
 177 │         *out_val = (uint32_t)val;
 178 │     }
 179 │     return true;
 180 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m11" name="caro-m11"></a>

### M11. Từ trường văn bản sang dữ liệu có kiểu

[`src/common/decode.c`](../src/common/decode.c) · 8 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/common/decode.c</summary>

```c
   1 │ /* Giải mã payload đã đủ khung. Chỉ kiểm tra cú pháp; luật lượt chơi thuộc về server. */
   2 │ #include "protocol.h"
   3 │ #include <string.h>
```

</details>

#### M11.1 · `copy_str_field()`

[`src/common/decode.c:6–20`](../src/common/decode.c#L6-L20) · Sao chép trường sang bộ đệm có kích thước biết trước. Thiếu nguồn thì lưu chuỗi rỗng.

<details>
<summary>Đọc mã và giải thích dòng 6–20</summary>

```c
   5 │ /* Chép trường văn bản theo sức chứa của vùng đích và thêm ký tự kết thúc. */
// L6–12 · Sao chép trường sang bộ đệm có kích thước biết trước. Thiếu nguồn thì lưu chuỗi
//   rỗng.
   6 │ static void copy_str_field(char *dst, size_t dst_sz, const char *src) {
   7 │     if (!dst || dst_sz == 0) {
   8 │         return;
   9 │     }
  10 │     if (!src) {
  11 │         dst[0] = '\0';
  12 │         return;
  13 │     }

// L14–19 · Giữ tối đa dung lượng trừ một và thêm NUL sau memcpy.
  14 │     size_t len = strlen(src);
  15 │     if (len >= dst_sz) {
  16 │         len = dst_sz - 1;
  17 │     }
  18 │     memcpy(dst, src, len);
  19 │     dst[len] = '\0';
  20 │ }
```

</details>

#### M11.2 · `parse_move()`

[`src/common/decode.c:23–43`](../src/common/decode.c#L23-L43) · Ba lệnh MOVE, MOVE_ACK, MOVE_BROADCAST cùng bố cục. Yêu cầu ít nhất năm trường, kể cả tên lệnh.

<details>
<summary>Đọc mã và giải thích dòng 23–43</summary>

```c
  22 │ /* Đọc mã ván, thứ tự nước đi và tọa độ từ thông điệp đi quân. */
// L23–25 · Ba lệnh MOVE, MOVE_ACK, MOVE_BROADCAST cùng bố cục. Yêu cầu ít nhất năm trường, kể
//   cả tên lệnh.
  23 │ static int parse_move(protocol_msg_t *msg) {
  24 │     if (msg->token_count < 5) {
  25 │         return PROTO_ERR_INVALID_PARAM;
  26 │     }

// L27–31 · Chuyển trường 1 thành game_id và trường 2 thành seq. Kiểm tra đúng trận, đúng lượt
//   nằm ở server.
  27 │     if (!protocol_parse_uint32(msg->tokens[1], &msg->game_id)) {
  28 │         return PROTO_ERR_INVALID_PARAM;
  29 │     }
  30 │     if (!protocol_parse_uint32(msg->tokens[2], &msg->seq)) {
  31 │         return PROTO_ERR_INVALID_PARAM;
  32 │     }

// L33–38 · Đọc hàng rồi cột. Số âm bị parser số loại, lớn hơn 14 bị loại tại đây.
  33 │     uint32_t r, c;
  34 │     if (!protocol_parse_uint32(msg->tokens[3], &r) || r > 14) {
  35 │         return PROTO_ERR_INVALID_PARAM;
  36 │     }
  37 │     if (!protocol_parse_uint32(msg->tokens[4], &c) || c > 14) {
  38 │         return PROTO_ERR_INVALID_PARAM;
  39 │     }

// L40–42 · Sau khi đạt miền 0–14 mới gán cho int và trả thành công.
  40 │     msg->move_row = (int)r;
  41 │     msg->move_col = (int)c;
  42 │     return PROTO_OK;
  43 │ }
```

</details>

#### M11.3 · `parse_err()`

[`src/common/decode.c:46–68`](../src/common/decode.c#L46-L68) · Kiểm tra ERR ở dạng ngắn hoặc có mã tham chiếu. Nội dung mô tả vẫn ở tokens.

<details>
<summary>Đọc mã và giải thích dòng 46–68</summary>

```c
  45 │ /* Đọc lỗi có hoặc không có mã tham chiếu. */
// L46–51 · Kiểm tra ERR ở dạng ngắn hoặc có mã tham chiếu. Nội dung mô tả vẫn ở tokens.
  46 │ static int parse_err(protocol_msg_t *msg) {
  47 │     if (msg->token_count < 3) {
  48 │         return PROTO_ERR_INVALID_PARAM;
  49 │     }
  50 │     /* Format: ERR\t<code>\t<message> (3 tokens)
  51 │      * or     ERR\t<ref_id>\t<code>\t<message> (>= 4 tokens) */

// L52–57 · Với ba trường thì trường 1 là mã lỗi, request_id đặt về 0.
  52 │     if (msg->token_count == 3) {
  53 │         uint32_t code_val;
  54 │         if (!protocol_parse_uint32(msg->tokens[1], &code_val)) {
  55 │             return PROTO_ERR_INVALID_PARAM;
  56 │         }
  57 │         msg->request_id = 0;

// L58–67 · Với nhiều trường hơn thì trường 1 là tham chiếu và trường 2 là mã lỗi.
  58 │     } else {
  59 │         uint32_t code_val;
  60 │         if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
  61 │             return PROTO_ERR_INVALID_PARAM;
  62 │         }
  63 │         if (!protocol_parse_uint32(msg->tokens[2], &code_val)) {
  64 │             return PROTO_ERR_INVALID_PARAM;
  65 │         }
  66 │     }
  67 │     return PROTO_OK;
  68 │ }
```

</details>

#### M11.4 · `parse_ranking_request()`

[`src/common/decode.c:71–91`](../src/common/decode.c#L71-L91) · Xếp hạng yêu cầu mã truy vấn ở trường 1.

<details>
<summary>Đọc mã và giải thích dòng 71–91</summary>

```c
  70 │ /* Đọc mã yêu cầu và tham số phân trang bảng xếp hạng. */
// L71–76 · Xếp hạng yêu cầu mã truy vấn ở trường 1.
  71 │ static int parse_ranking_request(protocol_msg_t *msg) {
  72 │     if (msg->token_count < 2) {
  73 │         return PROTO_ERR_INVALID_PARAM;
  74 │     }
  75 │     if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
  76 │         return PROTO_ERR_INVALID_PARAM;
  77 │     }

// L78–82 · Mặc định lấy 10 bản ghi từ vị trí 0. Ghi đè limit nếu truyền.
  78 │     msg->data.get_leaderboard.limit = 10;
  79 │     msg->data.get_leaderboard.offset = 0;
  80 │     if (msg->token_count >= 3) {
  81 │         if (!protocol_parse_uint32(msg->tokens[2], &msg->data.get_leaderboard.limit)) {
  82 │             return PROTO_ERR_INVALID_PARAM;
  83 │         }
  84 │     }

// L85–90 · Chỉ đọc offset khi có trường thứ tư.
  85 │     if (msg->token_count >= 4) {
  86 │         if (!protocol_parse_uint32(msg->tokens[3], &msg->data.get_leaderboard.offset)) {
  87 │             return PROTO_ERR_INVALID_PARAM;
  88 │         }
  89 │     }
  90 │     return PROTO_OK;
  91 │ }
```

</details>

#### M11.5 · `parse_ranking_row()`

[`src/common/decode.c:94–112`](../src/common/decode.c#L94-L112) · Một dòng xếp hạng phải có ít nhất 8 trường tính cả tên.

<details>
<summary>Đọc mã và giải thích dòng 94–112</summary>

```c
  93 │ /* Đọc thứ hạng, tên và thành tích của một người chơi. */
// L94–96 · Một dòng xếp hạng phải có ít nhất 8 trường tính cả tên.
  94 │ static int parse_ranking_row(protocol_msg_t *msg) {
  95 │     if (msg->token_count < 8) {
  96 │         return PROTO_ERR_INVALID_PARAM;
  97 │     }

// L98–106 · Kiểm tra ID truy vấn, hạng dương, tên có nội dung và bốn số thống kê không âm.
  98 │     if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
  99 │         !protocol_parse_uint32(msg->tokens[2], &msg->data.leaderboard_row.rank) ||
 100 │         msg->data.leaderboard_row.rank == 0 ||
 101 │         msg->tokens[3][0] == '\0' ||
 102 │         !protocol_parse_uint32(msg->tokens[4], &msg->data.leaderboard_row.points) ||
 103 │         !protocol_parse_uint32(msg->tokens[5], &msg->data.leaderboard_row.wins) ||
 104 │         !protocol_parse_uint32(msg->tokens[6], &msg->data.leaderboard_row.draws) ||
 105 │         !protocol_parse_uint32(msg->tokens[7], &msg->data.leaderboard_row.losses)) {
 106 │         return PROTO_ERR_INVALID_PARAM;
 107 │     }

// L108–111 · Chép tên người chơi vào nhánh leaderboard_row của union.
 108 │     copy_str_field(msg->data.leaderboard_row.username,
 109 │                    sizeof(msg->data.leaderboard_row.username),
 110 │                    msg->tokens[3]);
 111 │     return PROTO_OK;
 112 │ }
```

</details>

#### M11.6 · `parse_log_header()`

[`src/common/decode.c:115–141`](../src/common/decode.c#L115-L141) · Kiểm tra tiêu đề lịch sử có đủ 10 trường.

<details>
<summary>Đọc mã và giải thích dòng 115–141</summary>

```c
 114 │ /* Đọc thông tin chung của ván từ phần đầu lịch sử. */
// L115–117 · Kiểm tra tiêu đề lịch sử có đủ 10 trường.
 115 │ static int parse_log_header(protocol_msg_t *msg) {
 116 │     if (msg->token_count < 10) {
 117 │         return PROTO_ERR_INVALID_PARAM;
 118 │     }

// L119–126 · Đọc mã yêu cầu, mã ván khác 0, hai tên, trạng thái và số nước.
 119 │     if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
 120 │         !protocol_parse_uint32(msg->tokens[2], &msg->game_id) ||
 121 │         msg->game_id == 0 ||
 122 │         msg->tokens[3][0] == '\0' ||
 123 │         msg->tokens[4][0] == '\0' ||
 124 │         msg->tokens[5][0] == '\0' ||
 125 │         !protocol_parse_uint32(msg->tokens[9], &msg->data.game_log_hdr.total_moves)) {
 126 │         return PROTO_ERR_INVALID_PARAM;
 127 │     }

// L128–133 · Chép riêng hai tên và trạng thái. Thứ tự X trước O giống bên tạo khung.
 128 │     copy_str_field(msg->data.game_log_hdr.player_x,
 129 │                    sizeof(msg->data.game_log_hdr.player_x), msg->tokens[3]);
 130 │     copy_str_field(msg->data.game_log_hdr.player_o,
 131 │                    sizeof(msg->data.game_log_hdr.player_o), msg->tokens[4]);
 132 │     copy_str_field(msg->data.game_log_hdr.status,
 133 │                    sizeof(msg->data.game_log_hdr.status), msg->tokens[5]);

// L134–140 · Giữ kết quả, người thắng và lý do dưới dạng ba trường độc lập.
 134 │     copy_str_field(msg->data.game_log_hdr.outcome,
 135 │                    sizeof(msg->data.game_log_hdr.outcome), msg->tokens[6]);
 136 │     copy_str_field(msg->data.game_log_hdr.winner,
 137 │                    sizeof(msg->data.game_log_hdr.winner), msg->tokens[7]);
 138 │     copy_str_field(msg->data.game_log_hdr.reason,
 139 │                    sizeof(msg->data.game_log_hdr.reason), msg->tokens[8]);
 140 │     return PROTO_OK;
 141 │ }
```

</details>

#### M11.7 · `parse_log_move()`

[`src/common/decode.c:144–170`](../src/common/decode.c#L144-L170) · Đọc một nước lịch sử. Cần đủ thông tin để dựng lại ván theo thứ tự.

<details>
<summary>Đọc mã và giải thích dòng 144–170</summary>

```c
 143 │ /* Kiểm tra và đọc một nước trong lịch sử ván đấu. */
// L144–146 · Đọc một nước lịch sử. Cần đủ thông tin để dựng lại ván theo thứ tự.
 144 │ static int parse_log_move(protocol_msg_t *msg) {
 145 │     if (msg->token_count < 9) {
 146 │         return PROTO_ERR_INVALID_PARAM;
 147 │     }

// L148–155 · ID ván dương, seq từ 1 đến 225, quân là X hoặc O và phải có người đánh.
 148 │     uint32_t r = 0, c = 0;
 149 │     if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
 150 │         !protocol_parse_uint32(msg->tokens[2], &msg->game_id) ||
 151 │         msg->game_id == 0 ||
 152 │         !protocol_parse_uint32(msg->tokens[3], &msg->seq) ||
 153 │         msg->seq < 1 || msg->seq > 225 ||
 154 │         (strcmp(msg->tokens[4], "X") != 0 && strcmp(msg->tokens[4], "O") != 0) ||
 155 │         msg->tokens[5][0] == '\0' ||

// L156–159 · Hàng, cột nằm trong bàn và mốc thời gian phải có giá trị.
 156 │         !protocol_parse_uint32(msg->tokens[6], &r) || r > 14 ||
 157 │         !protocol_parse_uint32(msg->tokens[7], &c) || c > 14 ||
 158 │         msg->tokens[8][0] == '\0') {
 159 │         return PROTO_ERR_INVALID_PARAM;
 160 │     }

// L161–169 · Chuyển tọa độ rồi sao chép quân, tên và thời gian vào cấu trúc đích.
 161 │     msg->move_row = (int)r;
 162 │     msg->move_col = (int)c;
 163 │     copy_str_field(msg->data.game_log_move.stone,
 164 │                    sizeof(msg->data.game_log_move.stone), msg->tokens[4]);
 165 │     copy_str_field(msg->data.game_log_move.username,
 166 │                    sizeof(msg->data.game_log_move.username), msg->tokens[5]);
 167 │     copy_str_field(msg->data.game_log_move.created_at,
 168 │                    sizeof(msg->data.game_log_move.created_at), msg->tokens[8]);
 169 │     return PROTO_OK;
 170 │ }
```

</details>

#### M11.8 · `protocol_parse_msg()`

[`src/common/decode.c:173–369`](../src/common/decode.c#L173-L369) · Biến một payload đã mở khung thành protocol_msg_t. Dữ liệu nhận từ socket luôn đi qua bước phân loại này trên đường xử lý thông thường.

<details>
<summary>Đọc mã và giải thích dòng 173–369</summary>

```c
 172 │ /* Tách trường, nhận diện lệnh và phân tích nội dung theo loại thông điệp. */
// L173–175 · Biến một payload đã mở khung thành protocol_msg_t. Dữ liệu nhận từ socket luôn
//   đi qua bước phân loại này trên đường xử lý thông thường.
 173 │ int protocol_parse_msg(const char *payload, size_t payload_len, protocol_msg_t *msg) {
 174 │     if (!payload || !msg) {
 175 │         return PROTO_ERR_INVALID_PARAM;
 176 │     }

// L178–180 · Xóa cấu trúc cũ, dùng −1 cho tọa độ chưa có vì 0 là ô hợp lệ.
 178 │     memset(msg, 0, sizeof(*msg));
 179 │     msg->move_row = -1;
 180 │     msg->move_col = -1;

// L182–186 · Nếu cần thì tự tính chiều dài chuỗi.
 182 │     if (payload_len == 0) {
 183 │         payload_len = strlen(payload);
 184 │     }
 186 │     /* Copy raw payload (stripping trailing newline) */

// L187–197 · Bỏ CR và LF cuối bản lưu thô. Giới hạn ở trần payload rồi thêm NUL riêng.
 187 │     size_t copy_len = payload_len;
 188 │     while (copy_len > 0 && (payload[copy_len - 1] == '\n' || payload[copy_len - 1] == '\r')) {
 189 │         copy_len--;
 190 │     }
 192 │     if (copy_len > PROTO_MAX_PAYLOAD_SIZE) {
 193 │         copy_len = PROTO_MAX_PAYLOAD_SIZE;
 194 │     }
 195 │     memcpy(msg->raw_payload, payload, copy_len);
 196 │     msg->raw_payload[copy_len] = '\0';
 197 │     msg->raw_payload_len = copy_len;

// L199–204 · Tách TAB thành trường. Điều kiện lỗi ở đây có thể xảy ra dù độ dài khung đã
//   đúng.
 199 │     int tok_res = protocol_tokenize(payload, payload_len, msg->tokens, &msg->token_count);
 200 │     if (tok_res != PROTO_OK || msg->token_count < 1) {
 201 │         return PROTO_ERR_INVALID_FRAME;
 202 │     }
 204 │     /* First token is always command name */

// L205–213 · Giới hạn tên lệnh theo mảng cmd_str rồi tra bảng enum.
 205 │     size_t tok0_len = strlen(msg->tokens[0]);
 206 │     if (tok0_len >= sizeof(msg->cmd_str)) {
 207 │         tok0_len = sizeof(msg->cmd_str) - 1;
 208 │     }
 209 │     memcpy(msg->cmd_str, msg->tokens[0], tok0_len);
 210 │     msg->cmd_str[tok0_len] = '\0';
 211 │     msg->cmd = protocol_cmd_from_str(msg->cmd_str);
 213 │     /* Command-specific parsing and strict validation of extended fields */

// L214–229 · Nhóm MOVE và hai phản hồi dùng chung parse_move. ERR có hai bố cục riêng.
 214 │     switch (msg->cmd) {
 215 │         case CMD_CLOCK:
 216 │             if (msg->token_count != 5 ||
 217 │                 !protocol_parse_uint32(msg->tokens[1], &msg->game_id) || !msg->game_id ||
 218 │                 !protocol_parse_uint32(msg->tokens[2], &msg->data.clock.x_ms) ||
 219 │                 !protocol_parse_uint32(msg->tokens[3], &msg->data.clock.o_ms) ||
 220 │                 strlen(msg->tokens[4]) != 1 || !strchr("XO-", msg->tokens[4][0]))
 221 │                 return PROTO_ERR_INVALID_PARAM;
 222 │             msg->data.clock.active = msg->tokens[4][0];
 223 │             return PROTO_OK;
 224 │         case CMD_MOVE:
 225 │         case CMD_MOVE_ACK:
 226 │         case CMD_MOVE_BROADCAST:
 227 │             return parse_move(msg);
 228 │         case CMD_ERR:
 229 │             return parse_err(msg);

// L230–237 · Chuyển các dạng truy vấn và bản ghi phức tạp cho những hàm phân tích chuyên
//   biệt.
 230 │         case CMD_GET_LEADERBOARD:
 231 │             return parse_ranking_request(msg);
 232 │         case CMD_LEADERBOARD_ROW:
 233 │             return parse_ranking_row(msg);
 234 │         case CMD_GAME_LOG_HDR:
 235 │             return parse_log_header(msg);
 236 │         case CMD_GAME_LOG_MOVE:
 237 │             return parse_log_move(msg);

// L238–246 · LOGIN và REGISTER cần ít nhất bốn trường và một request_id dạng số.
 238 │         case CMD_LOGIN:
 239 │         case CMD_REGISTER: {
 240 │             if (msg->token_count < 4) {
 241 │                 return PROTO_ERR_INVALID_PARAM;
 242 │             }
 243 │             if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
 244 │                 return PROTO_ERR_INVALID_PARAM;
 245 │             }
 246 │             break;
 247 │         }

// L249–256 · CHALLENGE cần tên đối phương ở trường 2 và mã tham chiếu ở trường 1.
 249 │         case CMD_CHALLENGE: {
 250 │             if (msg->token_count < 3) {
 251 │                 return PROTO_ERR_INVALID_PARAM;
 252 │             }
 253 │             if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
 254 │                 return PROTO_ERR_INVALID_PARAM;
 255 │             }
 256 │             break;
 257 │         }

// L259–267 · OK, GET_ONLINE, ONLINE_LIST cùng đọc trường số thứ hai nếu có.
 259 │         case CMD_OK:
 260 │         case CMD_GET_ONLINE:
 261 │         case CMD_ONLINE_LIST: {
 262 │             if (msg->token_count >= 2) {
 263 │                 if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
 264 │                     return PROTO_ERR_INVALID_PARAM;
 265 │                 }
 266 │             }
 267 │             break;
 268 │         }

// L270–280 · GET_GAME_LOG yêu cầu ba trường và game_id khác 0.
 270 │         case CMD_GET_GAME_LOG: {
 271 │             if (msg->token_count < 3) {
 272 │                 return PROTO_ERR_INVALID_PARAM;
 273 │             }
 274 │             if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
 275 │                 return PROTO_ERR_INVALID_PARAM;
 276 │             }
 277 │             if (!protocol_parse_uint32(msg->tokens[2], &msg->game_id) || msg->game_id == 0) {
 278 │                 return PROTO_ERR_INVALID_PARAM;
 279 │             }
 280 │             break;
 281 │         }

// L283–293 · LEADERBOARD_HDR chứa ID, tổng người, vị trí trang và số dòng trong trang.
 283 │         case CMD_LEADERBOARD_HDR: {
 284 │             if (msg->token_count < 5) {
 285 │                 return PROTO_ERR_INVALID_PARAM;
 286 │             }
 287 │             if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
 288 │                 !protocol_parse_uint32(msg->tokens[2], &msg->data.leaderboard_hdr.total) ||
 289 │                 !protocol_parse_uint32(msg->tokens[3], &msg->data.leaderboard_hdr.offset) ||
 290 │                 !protocol_parse_uint32(msg->tokens[4], &msg->data.leaderboard_hdr.count)) {
 291 │                 return PROTO_ERR_INVALID_PARAM;
 292 │             }
 293 │             break;
 294 │         }

// L296–304 · LEADERBOARD_END mang ID và số dòng để đối chiếu.
 296 │         case CMD_LEADERBOARD_END: {
 297 │             if (msg->token_count < 3) {
 298 │                 return PROTO_ERR_INVALID_PARAM;
 299 │             }
 300 │             if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
 301 │                 !protocol_parse_uint32(msg->tokens[2], &msg->data.leaderboard_end.count)) {
 302 │                 return PROTO_ERR_INVALID_PARAM;
 303 │             }
 304 │             break;
 305 │         }

// L307–317 · GAME_LOG_END còn phải xác định đúng ván.
 307 │         case CMD_GAME_LOG_END: {
 308 │             if (msg->token_count < 4) {
 309 │                 return PROTO_ERR_INVALID_PARAM;
 310 │             }
 311 │             if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
 312 │                 !protocol_parse_uint32(msg->tokens[2], &msg->game_id) ||
 313 │                 msg->game_id == 0 ||
 314 │                 !protocol_parse_uint32(msg->tokens[3], &msg->data.game_log_end.total_moves)) {
 315 │                 return PROTO_ERR_INVALID_PARAM;
 316 │             }
 317 │             break;
 318 │         }

// L320–332 · STATS_UPDATE là thông báo theo user_id, sau đó là điểm, thắng, hòa và thua.
 320 │         case CMD_STATS_UPDATE: {
 321 │             if (msg->token_count < 6) {
 322 │                 return PROTO_ERR_INVALID_PARAM;
 323 │             }
 324 │             if (!protocol_parse_uint32(msg->tokens[1], &msg->data.stats_update.user_id) ||
 325 │                 msg->data.stats_update.user_id == 0 ||
 326 │                 !protocol_parse_uint32(msg->tokens[2], &msg->data.stats_update.points) ||
 327 │                 !protocol_parse_uint32(msg->tokens[3], &msg->data.stats_update.wins) ||
 328 │                 !protocol_parse_uint32(msg->tokens[4], &msg->data.stats_update.draws) ||
 329 │                 !protocol_parse_uint32(msg->tokens[5], &msg->data.stats_update.losses)) {
 330 │                 return PROTO_ERR_INVALID_PARAM;
 331 │             }
 332 │             break;
 333 │         }

// L335–340 · CHALLENGE_END đòi đúng ba trường, ID lời mời dương, lý do EXPIRED hoặc
//   CANCELLED.
 335 │         case CMD_CHALLENGE_END:
 336 │             if (msg->token_count != 3 ||
 337 │                 !protocol_parse_uint32(msg->tokens[1], &msg->request_id) || !msg->request_id ||
 338 │                 (strcmp(msg->tokens[2], "EXPIRED") && strcmp(msg->tokens[2], "CANCELLED")))
 339 │                 return PROTO_ERR_INVALID_PARAM;
 340 │             break;

// L341–348 · Với yêu cầu và trả lời lời mời, trường request_id trong cấu trúc được dùng để
//   chứa invite_id.
 341 │         case CMD_CHALLENGE_REQ:
 342 │         case CMD_CHALLENGE_RESP: {
 343 │             if (msg->token_count >= 2) {
 344 │                 if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
 345 │                     return PROTO_ERR_INVALID_PARAM;
 346 │                 }
 347 │             }
 348 │             break;
 349 │         }

// L351–361 · Với điều khiển ván, lấy game_id nếu có. Bên xử lý lệnh còn kiểm tra bối cảnh.
 351 │         case CMD_GAME_START:
 352 │         case CMD_RESIGN:
 353 │         case CMD_OFFER_DRAW:
 354 │         case CMD_DRAW_RESP:
 355 │         case CMD_GAME_OVER: {
 356 │             if (msg->token_count >= 2) {
 357 │                 if (!protocol_parse_uint32(msg->tokens[1], &msg->game_id)) {
 358 │                     return PROTO_ERR_INVALID_PARAM;
 359 │                 }
 360 │             }
 361 │             break;
 362 │         }

// L364–365 · Chuỗi lệnh lạ vẫn có thể đi qua parser với CMD_UNKNOWN. Server xử lý ở nhánh
//   default của switch lệnh.
 364 │         default:
 365 │             break;
 366 │     }

// L368 · Thành công cú pháp chưa đồng nghĩa với hợp lệ về lượt chơi.
 368 │     return PROTO_OK;
 369 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m12" name="caro-m12"></a>

### M12. Xây dựng payload cho các phản hồi

[`src/common/encode.c`](../src/common/encode.c) · 12 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/common/encode.c</summary>

```c
   1 │ /* Tạo payload cho phản hồi và các chuỗi bản tin nhiều phần. */
   2 │ #include "protocol.h"
   3 │ #include <string.h>
   4 │ #include <stdio.h>
```

</details>

#### M12.1 · `has_invalid_delim()`

[`src/common/encode.c:7–17`](../src/common/encode.c#L7-L17) · Dò TAB, CR hoặc LF trong trường văn bản để tránh phá cấu trúc. Con trỏ NULL được coi là không chứa dấu phân cách.

<details>
<summary>Đọc mã và giải thích dòng 7–17</summary>

```c
// L7–16 · Dò TAB, CR hoặc LF trong trường văn bản để tránh phá cấu trúc. Con trỏ NULL được
//   coi là không chứa dấu phân cách.
   6 │ /* Phát hiện TAB hoặc ký tự xuống dòng trong trường văn bản. */
   7 │ static bool has_invalid_delim(const char *s) {
   8 │     if (!s) {
   9 │         return false;
  10 │     }
  11 │     for (const char *p = s; *p != '\0'; ++p) {
  12 │         if (*p == '\t' || *p == '\r' || *p == '\n') {
  13 │             return true;
  14 │         }
  15 │     }
  16 │     return false;
  17 │ }
```

</details>

#### M12.2 · `check_formatted_payload()`

[`src/common/encode.c:20–28`](../src/common/encode.c#L20-L28) · Kiểm kết quả snprintf. Giá trị trả về bằng hoặc vượt dung lượng nghĩa là không đủ chỗ cho cả NUL.

<details>
<summary>Đọc mã và giải thích dòng 20–28</summary>

```c
// L20–22 · Kiểm kết quả snprintf. Giá trị trả về bằng hoặc vượt dung lượng nghĩa là không đủ
//   chỗ cho cả NUL.
  19 │ /* Kiểm tra độ dài thông điệp theo sức chứa và giới hạn giao thức. */
  20 │ static int check_formatted_payload(int written, size_t max_out) {
  21 │     if (written < 0 || (size_t)written >= max_out) {
  22 │         return PROTO_ERR_BUFFER_OVERFLOW;
  23 │     }

// L24–27 · Kể cả khi vùng đích đủ lớn vẫn phải tuân giới hạn payload.
  24 │     if ((size_t)written > PROTO_MAX_PAYLOAD_SIZE) {
  25 │         return PROTO_ERR_PAYLOAD_TOO_LARGE;
  26 │     }
  27 │     return PROTO_OK;
  28 │ }
```

</details>

#### M12.3 · `protocol_create_ping()`

[`src/common/encode.c:31–41`](../src/common/encode.c#L31-L41) · Tạo PING với echo tùy chọn. Chưa có bốn byte header ở bước này.

<details>
<summary>Đọc mã và giải thích dòng 31–41</summary>

```c
// L31–33 · Tạo PING với echo tùy chọn. Chưa có bốn byte header ở bước này.
  30 │ /* Tạo lệnh PING kèm chuỗi cần máy chủ phản hồi. */
  31 │ int protocol_create_ping(const char *echo_str, char *out_payload, size_t max_out) {
  32 │     if (!out_payload || max_out < 6) {
  33 │         return PROTO_ERR_INVALID_PARAM;
  34 │     }

// L35–40 · Chuỗi NULL trở thành rỗng. Kiểm tra kết quả định dạng trước khi báo thành công.
  35 │     const char *payload = echo_str ? echo_str : "";
  36 │     int written = snprintf(out_payload, max_out, "PING\t%s\n", payload);
  37 │     if (written < 0 || (size_t)written >= max_out) {
  38 │         return PROTO_ERR_BUFFER_OVERFLOW;
  39 │     }
  40 │     return PROTO_OK;
  41 │ }
```

</details>

#### M12.4 · `protocol_create_pong()`

[`src/common/encode.c:44–54`](../src/common/encode.c#L44-L54) · Tạo PONG theo cùng bố cục để client so sánh chuỗi echo.

<details>
<summary>Đọc mã và giải thích dòng 44–54</summary>

```c
// L44–46 · Tạo PONG theo cùng bố cục để client so sánh chuỗi echo.
  43 │ /* Tạo phản hồi PONG chứa chuỗi nhận từ PING. */
  44 │ int protocol_create_pong(const char *echo_str, char *out_payload, size_t max_out) {
  45 │     if (!out_payload || max_out < 6) {
  46 │         return PROTO_ERR_INVALID_PARAM;
  47 │     }

// L48–53 · Ghép tên lệnh, TAB, chuỗi và LF. Kiểm tra không bị cắt bởi snprintf.
  48 │     const char *payload = echo_str ? echo_str : "";
  49 │     int written = snprintf(out_payload, max_out, "PONG\t%s\n", payload);
  50 │     if (written < 0 || (size_t)written >= max_out) {
  51 │         return PROTO_ERR_BUFFER_OVERFLOW;
  52 │     }
  53 │     return PROTO_OK;
  54 │ }
```

</details>

#### M12.5 · `protocol_create_err()`

[`src/common/encode.c:57–67`](../src/common/encode.c#L57-L67) · Tạo ERR dạng không có ID tham chiếu.

<details>
<summary>Đọc mã và giải thích dòng 57–67</summary>

```c
// L57–59 · Tạo ERR dạng không có ID tham chiếu.
  56 │ /* Tạo thông báo lỗi không kèm mã tham chiếu. */
  57 │ int protocol_create_err(int err_code, const char *err_msg, char *out_payload, size_t max_out) {
  58 │     if (!out_payload || max_out < 8) {
  59 │         return PROTO_ERR_INVALID_PARAM;
  60 │     }

// L61–66 · Ưu tiên mô tả truyền vào. Nếu thiếu, dùng bảng diễn giải mã lỗi.
  61 │     const char *msg = err_msg ? err_msg : protocol_err_str(err_code);
  62 │     int written = snprintf(out_payload, max_out, "ERR\t%d\t%s\n", err_code, msg);
  63 │     if (written < 0 || (size_t)written >= max_out) {
  64 │         return PROTO_ERR_BUFFER_OVERFLOW;
  65 │     }
  66 │     return PROTO_OK;
  67 │ }
```

</details>

#### M12.6 · `protocol_create_leaderboard_hdr()`

[`src/common/encode.c:70–80`](../src/common/encode.c#L70-L80) · Khởi đầu một trang bảng xếp hạng, kiểm tra vùng đích.

<details>
<summary>Đọc mã và giải thích dòng 70–80</summary>

```c
// L70–74 · Khởi đầu một trang bảng xếp hạng, kiểm tra vùng đích.
  69 │ /* Tạo phần mở đầu của một trang xếp hạng. */
  70 │ int protocol_create_leaderboard_hdr(uint32_t req_id, uint32_t total,
  71 │                                     uint32_t offset, uint32_t count,
  72 │                                     char *out_payload, size_t max_out) {
  73 │     if (!out_payload || max_out == 0) {
  74 │         return PROTO_ERR_INVALID_PARAM;
  75 │     }

// L76–79 · Phân biệt total của toàn bảng, offset bắt đầu và count của trang này.
  76 │     int written = snprintf(out_payload, max_out, "LEADERBOARD_HDR\t%u\t%u\t%u\t%u\n",
  77 │                            (unsigned int)req_id, (unsigned int)total,
  78 │                            (unsigned int)offset, (unsigned int)count);
  79 │     return check_formatted_payload(written, max_out);
  80 │ }
```

</details>

#### M12.7 · `protocol_create_leaderboard_row()`

[`src/common/encode.c:83–98`](../src/common/encode.c#L83-L98) · Tạo một khung dữ liệu cho một người chơi trong bảng.

<details>
<summary>Đọc mã và giải thích dòng 83–98</summary>

```c
// L83–87 · Tạo một khung dữ liệu cho một người chơi trong bảng.
  82 │ /* Tạo một dòng xếp hạng với tên, điểm và thành tích. */
  83 │ int protocol_create_leaderboard_row(uint32_t req_id, uint32_t rank,
  84 │                                     const char *username, uint32_t points,
  85 │                                     uint32_t wins, uint32_t draws,
  86 │                                     uint32_t losses, char *out_payload,
  87 │                                     size_t max_out) {

// L88–97 · Kiểm tra hạng dương và tên không chứa dấu tách, sau đó ghi điểm và ba bộ đếm.
  88 │     if (!out_payload || max_out == 0 || rank == 0 ||
  89 │         !username || username[0] == '\0' || has_invalid_delim(username)) {
  90 │         return PROTO_ERR_INVALID_PARAM;
  91 │     }
  92 │     int written = snprintf(out_payload, max_out,
  93 │                            "LEADERBOARD_ROW\t%u\t%u\t%s\t%u\t%u\t%u\t%u\n",
  94 │                            (unsigned int)req_id, (unsigned int)rank, username,
  95 │                            (unsigned int)points, (unsigned int)wins,
  96 │                            (unsigned int)draws, (unsigned int)losses);
  97 │     return check_formatted_payload(written, max_out);
  98 │ }
```

</details>

#### M12.8 · `protocol_create_leaderboard_end()`

[`src/common/encode.c:101–109`](../src/common/encode.c#L101-L109) · Đánh dấu hết trang bằng req_id và số hàng đã công bố.

<details>
<summary>Đọc mã và giải thích dòng 101–109</summary>

```c
// L101–108 · Đánh dấu hết trang bằng req_id và số hàng đã công bố.
 100 │ /* Tạo thông báo kết thúc trang xếp hạng kèm số dòng. */
 101 │ int protocol_create_leaderboard_end(uint32_t req_id, uint32_t count,
 102 │                                     char *out_payload, size_t max_out) {
 103 │     if (!out_payload || max_out == 0) {
 104 │         return PROTO_ERR_INVALID_PARAM;
 105 │     }
 106 │     int written = snprintf(out_payload, max_out, "LEADERBOARD_END\t%u\t%u\n",
 107 │                            (unsigned int)req_id, (unsigned int)count);
 108 │     return check_formatted_payload(written, max_out);
 109 │ }
```

</details>

#### M12.9 · `protocol_create_game_log_hdr()`

[`src/common/encode.c:112–135`](../src/common/encode.c#L112-L135) · Khai báo đầu luồng lịch sử với thông tin ván và tổng nước.

<details>
<summary>Đọc mã và giải thích dòng 112–135</summary>

```c
// L112–117 · Khai báo đầu luồng lịch sử với thông tin ván và tổng nước.
 111 │ /* Tạo phần mở đầu lịch sử với hai người chơi, kết quả và số nước. */
 112 │ int protocol_create_game_log_hdr(uint32_t req_id, uint32_t game_id,
 113 │                                  const char *player_x, const char *player_o,
 114 │                                  const char *status, const char *outcome,
 115 │                                  const char *winner, const char *reason,
 116 │                                  uint32_t total_moves, char *out_payload,
 117 │                                  size_t max_out) {

// L118–124 · Yêu cầu mã ván, tên hai người và trạng thái hợp lệ. Các trường văn bản không
//   được làm vỡ cú pháp TAB.
 118 │     if (!out_payload || max_out == 0 || game_id == 0 ||
 119 │         !player_x || player_x[0] == '\0' || has_invalid_delim(player_x) ||
 120 │         !player_o || player_o[0] == '\0' || has_invalid_delim(player_o) ||
 121 │         !status || status[0] == '\0' || has_invalid_delim(status) ||
 122 │         has_invalid_delim(outcome) || has_invalid_delim(winner) ||
 123 │         has_invalid_delim(reason)) {
 124 │         return PROTO_ERR_INVALID_PARAM;
 125 │     }

// L126–128 · Thay giá trị còn thiếu bằng NONE để giữ đúng vị trí các trường.
 126 │     const char *out_str = (outcome && outcome[0] != '\0') ? outcome : "NONE";
 127 │     const char *win_str = (winner && winner[0] != '\0') ? winner : "NONE";
 128 │     const char *rsn_str = (reason && reason[0] != '\0') ? reason : "NONE";

// L129–134 · Viết một dòng duy nhất. Các nước được gửi sau bằng khung khác.
 129 │     int written = snprintf(out_payload, max_out,
 130 │                            "GAME_LOG_HDR\t%u\t%u\t%s\t%s\t%s\t%s\t%s\t%s\t%u\n",
 131 │                            (unsigned int)req_id, (unsigned int)game_id,
 132 │                            player_x, player_o, status, out_str, win_str,
 133 │                            rsn_str, (unsigned int)total_moves);
 134 │     return check_formatted_payload(written, max_out);
 135 │ }
```

</details>

#### M12.10 · `protocol_create_game_log_move()`

[`src/common/encode.c:138–157`](../src/common/encode.c#L138-L157) · Tạo một dòng lịch sử cho một nước đã lưu.

<details>
<summary>Đọc mã và giải thích dòng 138–157</summary>

```c
// L138–142 · Tạo một dòng lịch sử cho một nước đã lưu.
 137 │ /* Tạo bản ghi một nước đi để gửi trong lịch sử ván đấu. */
 138 │ int protocol_create_game_log_move(uint32_t req_id, uint32_t game_id,
 139 │                                   uint32_t seq, const char *stone,
 140 │                                   const char *username, int row, int col,
 141 │                                   const char *created_at, char *out_payload,
 142 │                                   size_t max_out) {

// L143–149 · Giới hạn thứ tự 1–225, quân X hoặc O, tên và tọa độ hợp lệ.
 143 │     if (!out_payload || max_out == 0 || game_id == 0 ||
 144 │         seq < 1 || seq > 225 ||
 145 │         !stone || (strcmp(stone, "X") != 0 && strcmp(stone, "O") != 0) ||
 146 │         !username || username[0] == '\0' || has_invalid_delim(username) ||
 147 │         row < 0 || row > 14 || col < 0 || col > 14 ||
 148 │         has_invalid_delim(created_at)) {
 149 │         return PROTO_ERR_INVALID_PARAM;
 150 │     }

// L151–156 · Thời gian chưa có được ghi N/A, sau đó ghép các trường theo đúng thứ tự parser
//   đọc.
 151 │     const char *ts_str = (created_at && created_at[0] != '\0') ? created_at : "N/A";
 152 │     int written = snprintf(out_payload, max_out,
 153 │                            "GAME_LOG_MOVE\t%u\t%u\t%u\t%s\t%s\t%d\t%d\t%s\n",
 154 │                            (unsigned int)req_id, (unsigned int)game_id,
 155 │                            (unsigned int)seq, stone, username, row, col, ts_str);
 156 │     return check_formatted_payload(written, max_out);
 157 │ }
```

</details>

#### M12.11 · `protocol_create_game_log_end()`

[`src/common/encode.c:160–170`](../src/common/encode.c#L160-L170) · Kết thúc lịch sử. Mã yêu cầu, mã ván và tổng nước giúp đối chiếu luồng.

<details>
<summary>Đọc mã và giải thích dòng 160–170</summary>

```c
// L160–169 · Kết thúc lịch sử. Mã yêu cầu, mã ván và tổng nước giúp đối chiếu luồng.
 159 │ /* Tạo thông báo kết thúc lịch sử kèm mã ván và tổng số nước. */
 160 │ int protocol_create_game_log_end(uint32_t req_id, uint32_t game_id,
 161 │                                  uint32_t total_moves, char *out_payload,
 162 │                                  size_t max_out) {
 163 │     if (!out_payload || max_out == 0 || game_id == 0) {
 164 │         return PROTO_ERR_INVALID_PARAM;
 165 │     }
 166 │     int written = snprintf(out_payload, max_out, "GAME_LOG_END\t%u\t%u\t%u\n",
 167 │                            (unsigned int)req_id, (unsigned int)game_id,
 168 │                            (unsigned int)total_moves);
 169 │     return check_formatted_payload(written, max_out);
 170 │ }
```

</details>

#### M12.12 · `protocol_create_stats_update()`

[`src/common/encode.c:173–186`](../src/common/encode.c#L173-L186) · Tạo thông báo thống kê theo tài khoản. ID phải khác 0.

<details>
<summary>Đọc mã và giải thích dòng 173–186</summary>

```c
// L173–178 · Tạo thông báo thống kê theo tài khoản. ID phải khác 0.
 172 │ /* Tạo thông báo cập nhật điểm và thành tích của một tài khoản. */
 173 │ int protocol_create_stats_update(uint32_t user_id, uint32_t points,
 174 │                                  uint32_t wins, uint32_t draws,
 175 │                                  uint32_t losses, char *out_payload,
 176 │                                  size_t max_out) {
 177 │     if (!out_payload || max_out == 0 || user_id == 0) {
 178 │         return PROTO_ERR_INVALID_PARAM;
 179 │     }

// L180–185 · Ghi điểm và ba bộ đếm vào một dòng, trả kết quả kiểm tra độ dài.
 180 │     int written = snprintf(out_payload, max_out,
 181 │                            "STATS_UPDATE\t%u\t%u\t%u\t%u\t%u\n",
 182 │                            (unsigned int)user_id, (unsigned int)points,
 183 │                            (unsigned int)wins, (unsigned int)draws,
 184 │                            (unsigned int)losses);
 185 │     return check_formatted_payload(written, max_out);
 186 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m13" name="caro-m13"></a>

### M13. Phân loại yêu cầu và quyền thao tác

[`src/server/commands.c`](../src/server/commands.c) · 3 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/commands.c</summary>

```c
   1 │ /* Tách thông điệp đã giải mã theo lệnh. MOVE chuyển thẳng sang match_move.c. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #include <strings.h>
   5 │ #include <stdlib.h>
```

</details>

#### M13.1 · `account_request()`

[`src/server/commands.c:8–35`](../src/server/commands.c#L8-L35) · Tách tên và mật khẩu của REGISTER hoặc LOGIN. Công việc DB mang cả mã yêu cầu và danh tính phiên.

<details>
<summary>Đọc mã và giải thích dòng 8–35</summary>

```c
   7 │ /* Kiểm tra thông tin đăng ký hoặc đăng nhập trước khi chuyển sang SQLite. */
// L8–14 · Tách tên và mật khẩu của REGISTER hoặc LOGIN. Công việc DB mang cả mã yêu cầu và
//   danh tính phiên.
   8 │ static int account_request(server_t *srv, int idx, const protocol_msg_t *msg) {
   9 │     const char *username = msg->tokens[2];
  10 │     const char *password = msg->tokens[3];
  11 │     db_request_t req = {
  12 │         .type = msg->cmd == CMD_LOGIN ? DB_REQ_LOGIN : DB_REQ_REGISTER,
  13 │         .req_id = msg->request_id, .client_idx = idx, .generation = srv->clients[idx].generation
  14 │     };

// L15–18 · Bộ đệm 32 và 64 byte cần chừa NUL. Chấp nhận lần lượt 1–31 và 1–63 byte.
  15 │     if (!*username || strlen(username) >= sizeof(req.username) ||
  16 │         !*password || strlen(password) >= sizeof(req.password)) {
  17 │         return server_send_err_ref(srv, idx, msg->request_id, ERR_INVALID_PARAM,
  18 │                                    "Username or password length invalid");
  19 │     }

// L20–25 · Với LOGIN, kiểm tra hạn khóa theo tên trước khi đưa công việc vào hàng đợi.
  20 │     if (msg->cmd == CMD_LOGIN) {
  21 │         time_t now = time(NULL);
  22 │         auth_throttle_entry_t *th = server_get_throttle_entry(srv, username);
  23 │         if (th && th->lockout_until > now) {
  24 │             return server_send_err_ref(srv, idx, msg->request_id, ERR_AUTH_FAILED,
  25 │                                        "Account locked out: 5 consecutive failed attempts. Try again in 30s");
  26 │         }

// L27–34 · Xóa bộ đếm đã hết hạn. Chép chuỗi kèm NUL vì vùng msg trên ngăn xếp sẽ hết hiệu
//   lực sau khi hàm trả về.
  27 │         if (th && th->lockout_until > 0 && th->lockout_until <= now) {
  28 │             th->failed_attempts = 0;
  29 │             th->lockout_until = 0;
  30 │         }
  31 │     }
  32 │     memcpy(req.username, username, strlen(username) + 1);
  33 │     memcpy(req.password, password, strlen(password) + 1);
  34 │     return server_queue_db_request(srv, &req);
  35 │ }
```

</details>

#### M13.2 · `match_control()`

[`src/server/commands.c:38–89`](../src/server/commands.c#L38-L89) · Xử lý đầu hàng và hòa. Kiểm tra trạng thái đang chơi và mã ván hiện tại.

<details>
<summary>Đọc mã và giải thích dòng 38–89</summary>

```c
  37 │ /* Xử lý đầu hàng, đề nghị hòa và trả lời đề nghị hòa. */
// L38–41 · Xử lý đầu hàng và hòa. Kiểm tra trạng thái đang chơi và mã ván hiện tại.
  38 │ static int match_control(server_t *srv, int idx, const protocol_msg_t *msg) {
  39 │     client_conn_t *c = &srv->clients[idx];
  40 │     if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
  41 │         return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
  42 │     }

// L43–45 · Nếu thiếu mã dương thì dùng ván của phiên. Không cho điều khiển ván khác.
  43 │     uint32_t gid = (msg->game_id > 0) ? msg->game_id : c->current_game_id;
  44 │     if (gid != c->current_game_id) {
  45 │         return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
  46 │     }

// L48–50 · Khi đang chờ phán quyết mất kết nối thì từ chối thao tác.
  48 │     game_slot_t *slot = server_find_game(srv, gid);
  49 │     if (slot && slot->pending_disconnect_idx >= 0)
  50 │         return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Opponent disconnected, awaiting result");
  52 │     if (clock_expired(srv, slot, server_current_time_ms())) return 0;

// L54–59 · Đầu hàng phải gặp ván đã tạo và chưa chốt. Không bắt đầu một giao dịch kết thúc
//   thứ hai.
  54 │     if (msg->cmd == CMD_RESIGN) {
  55 │         if (!slot || slot->pending_create || slot->settled) {
  56 │             return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active or already concluded");
  57 │         }
  58 │         if (slot->pending_settle) {
  59 │             return server_send_err_ref(srv, idx, gid, ERR_DATABASE, "Match operation pending DB commit");
  60 │         }

// L61–67 · Có nước đang chờ DB thì ghi nhớ người xin thua. Nếu rảnh, xác định người còn lại
//   là người thắng.
  61 │         if (slot->pending_move) {
  62 │             slot->pending_resign_idx = idx;
  63 │             return 0;
  64 │         }
  66 │         int winner_idx = (idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
  67 │         return game_manager_conclude(srv, gid, "RESIGN", "RESIGNATION", winner_idx, idx, false);
  69 │     }

// L71–77 · Lời xin hòa và trả lời cần ván còn hoạt động. Lấy đúng slot cùng thế hệ đối thủ.
  71 │     if (!slot || slot->pending_create || slot->settled || slot->pending_settle)
  72 │         return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active");
  74 │     bool is_x = idx == slot->player_x_idx;
  75 │     int opponent = is_x ? slot->player_o_idx : slot->player_x_idx;
  76 │     uint32_t generation = is_x ? slot->player_o_gen : slot->player_x_gen;
  77 │     char payload[64];

// L78–83 · Chuyển lời xin hòa. Khi nhận 1 hoặc ACCEPT thì gọi kết thúc hòa. Bản này chưa lưu
//   chủ sở hữu đề nghị hòa ở server để xác nhận lại.
  78 │     if (msg->cmd == CMD_OFFER_DRAW) {
  79 │         snprintf(payload, sizeof(payload), "OFFER_DRAW\t%u\n", gid);
  80 │     } else {
  81 │         const char *answer = msg->token_count > 2 ? msg->tokens[2] : "";
  82 │         if (!strcmp(answer, "1") || !strcasecmp(answer, "ACCEPT"))
  83 │             return game_manager_conclude(srv, gid, "DRAW", "MUTUAL_AGREEMENT", -1, -1, true);

// L84–88 · Phản hồi khác được coi là từ chối. Chỉ gửi cho đúng phiên đối thủ.
  84 │         snprintf(payload, sizeof(payload), "DRAW_RESP\t%u\t0\n", gid);
  85 │     }
  86 │     if (server_client_alive(srv, opponent, generation))
  87 │         server_send_payload_str(srv, opponent, payload);
  88 │     return 0;
  89 │ }
```

</details>

#### M13.3 · `server_handle_client_payload()`

[`src/server/commands.c:92–202`](../src/server/commands.c#L92-L202) · Điểm vào cho từng payload TCP hợp lệ về khung. Kiểm tra slot trước khi lấy con trỏ.

<details>
<summary>Đọc mã và giải thích dòng 92–202</summary>

```c
  91 │ /* Phân tích thông điệp nhận được và gọi hàm xử lý lệnh tương ứng. */
// L92–95 · Điểm vào cho từng payload TCP hợp lệ về khung. Kiểm tra slot trước khi lấy con
//   trỏ.
  92 │ int server_handle_client_payload(server_t *srv, int idx, const char *payload, size_t len) {
  93 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !payload) return -1;
  94 │     client_conn_t *c = &srv->clients[idx];
  95 │     if (c->fd < 0) return -1;

// L97–103 · Parse vào cấu trúc cục bộ. Khi lỗi, thử lấy lại token để trả tham chiếu phù hợp.
  97 │     protocol_msg_t msg;
  98 │     int parse_res = protocol_parse_msg(payload, len, &msg);
  99 │     if (parse_res != PROTO_OK) {
 100 │         /* Check if this was an invalid MOVE command (e.g. coordinates out of bounds >14) */
 101 │         char temp_tokens[PROTO_MAX_TOKENS][PROTO_MAX_TOKEN_LEN];
 102 │         int tok_count = 0;
 103 │         if (protocol_tokenize(payload, len, temp_tokens, &tok_count) == PROTO_OK && tok_count >= 2) {

// L104–110 · MOVE lỗi dùng mã ván, hai truy vấn lỗi dùng mã yêu cầu. Việc lấy mã ở đường lỗi
//   ít nghiêm ngặt hơn parser chính.
 104 │             if (strcmp(temp_tokens[0], "MOVE") == 0) {
 105 │                 uint32_t gid = (uint32_t)strtoul(temp_tokens[1], NULL, 10);
 106 │                 return server_send_err_ref(srv, idx, gid, ERR_INVALID_PARAM, "Invalid move parameters");
 107 │             }
 108 │             if (strcmp(temp_tokens[0], "GET_LEADERBOARD") == 0 || strcmp(temp_tokens[0], "GET_GAME_LOG") == 0) {
 109 │                 uint32_t rid = (uint32_t)strtoul(temp_tokens[1], NULL, 10);
 110 │                 return server_send_err_ref(srv, idx, rid, ERR_INVALID_PARAM, "Invalid query parameters");
 111 │             }
 112 │         }

// L113–115 · Các lỗi còn lại theo nhóm 102 hoặc 100. Lỗi payload có thể được trả trong khi
//   socket vẫn mở.
 113 │         fprintf(stderr, "[-] Invalid message syntax from client %d\n", idx);
 114 │         int err_code = (parse_res == PROTO_ERR_INVALID_PARAM) ? ERR_INVALID_PARAM : ERR_BAD_FRAME;
 115 │         return server_send_err(srv, idx, err_code, "Invalid protocol format");
 116 │     }

// L118–124 · PING tạo PONG phản chiếu trường echo đầu tiên rồi xếp vào TX.
 118 │     switch (msg.cmd) {
 119 │         case CMD_PING: {
 120 │             const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
 121 │             char pong_payload[PROTO_MAX_PAYLOAD_SIZE];
 122 │             protocol_create_pong(echo_str, pong_payload, sizeof(pong_payload));
 123 │             printf("[*] Client [%d] PING received (echo='%s') -> queueing PONG\n", idx, echo_str);
 124 │             return server_send_payload_str(srv, idx, pong_payload);
 125 │         }

// L127–130 · PONG chỉ được ghi nhận, tránh vòng lặp phản hồi vô hạn.
 127 │         case CMD_PONG: {
 128 │             const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
 129 │             printf("[*] Client [%d] PONG received (echo='%s')\n", idx, echo_str);
 130 │             return 0;
 131 │         }

// L133–137 · GET_ONLINE đi thẳng tới danh sách. REGISTER và LOGIN chuyển sang xử lý tài
//   khoản.
 133 │         case CMD_GET_ONLINE:
 134 │             return server_send_online_list(srv, idx, msg.request_id);
 135 │         case CMD_REGISTER:
 136 │         case CMD_LOGIN:
 137 │             return account_request(srv, idx, &msg);

// L139–143 · CHALLENGE mang tên người nhận ở trường thứ ba.
 139 │         case CMD_CHALLENGE: {
 140 │             if (msg.token_count < 3) {
 141 │                 return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM, "Invalid parameters for CHALLENGE");
 142 │             }
 143 │             return challenge_create(srv, idx, msg.tokens[2], msg.request_id);
 144 │         }

// L146–151 · CHALLENGE_RESP dùng trường số đầu làm invite_id. Kiểm tra cả số trường.
 146 │         case CMD_CHALLENGE_RESP: {
 147 │             if (msg.token_count < 3) {
 148 │                 return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM, "Invalid parameters for CHALLENGE_RESP");
 149 │             }
 150 │             uint32_t invite_id = msg.request_id;
 151 │             bool accept = false;

// L152–159 · Chuẩn hóa 1 hoặc ACCEPT và 0 hoặc DECLINE, các dạng khác nhận lỗi 102.
 152 │             if (strcmp(msg.tokens[2], "1") == 0 || strcasecmp(msg.tokens[2], "ACCEPT") == 0) {
 153 │                 accept = true;
 154 │             } else if (strcmp(msg.tokens[2], "0") == 0 || strcasecmp(msg.tokens[2], "DECLINE") == 0) {
 155 │                 accept = false;
 156 │             } else {
 157 │                 return server_send_err_ref(srv, idx, invite_id, ERR_INVALID_PARAM, "Invalid accept token (must be 0 or 1)");
 158 │             }
 159 │             return challenge_respond(srv, idx, invite_id, accept);
 160 │         }

// L162–163 · Chuyển riêng mã ván, seq, hàng và cột cho quản lý nước đi. Người gửi được xác
//   định từ kết nối idx.
 162 │         case CMD_MOVE: {
 163 │             return game_manager_handle_move(srv, idx, msg.game_id, msg.seq, msg.move_row, msg.move_col);
 164 │         }

// L166–169 · Ba lệnh điều khiển khác vào match_control.
 166 │         case CMD_RESIGN:
 167 │         case CMD_OFFER_DRAW:
 168 │         case CMD_DRAW_RESP:
 169 │             return match_control(srv, idx, &msg);

// L171–175 · Truy vấn cần có user_id và trạng thái đã đăng nhập.
 171 │         case CMD_GET_LEADERBOARD:
 172 │         case CMD_GET_GAME_LOG: {
 173 │             if (!c->user_id || c->state < STATE_IN_LOBBY)
 174 │                 return server_send_err_ref(srv, idx, msg.request_id, ERR_UNAUTHORIZED,
 175 │                                            "Authentication required");

// L176–178 · Gắn vào yêu cầu cả slot và thế hệ để kiểm tra khi DB trả về.
 176 │             db_request_t req = {
 177 │                 .req_id = msg.request_id, .client_idx = idx, .generation = c->generation
 178 │             };

// L179–187 · Chép tham số phân trang hoặc mã ván, sau đó xếp việc cho worker.
 179 │             if (msg.cmd == CMD_GET_LEADERBOARD) {
 180 │                 req.type = DB_REQ_GET_LEADERBOARD;
 181 │                 req.limit = msg.data.get_leaderboard.limit;
 182 │                 req.offset = msg.data.get_leaderboard.offset;
 183 │             } else {
 184 │                 req.type = DB_REQ_GET_GAME_LOG;
 185 │                 req.game_id = msg.game_id;
 186 │             }
 187 │             return server_queue_db_request(srv, &req);
 188 │         }

// L190–199 · ERR do client báo được ghi log. Lệnh chưa xử lý nhận ERR 101.
 190 │         case CMD_ERR: {
 191 │             const char *code_str = (msg.token_count > 1) ? msg.tokens[1] : "0";
 192 │             const char *err_text = (msg.token_count > 2) ? msg.tokens[2] : "";
 193 │             fprintf(stderr, "[-] Client [%d] reported ERR %s: %s\n", idx, code_str, err_text);
 194 │             return 0;
 195 │         }
 197 │         default: {
 198 │             printf("[*] Client [%d] sent unhandled cmd '%s'\n", idx, msg.cmd_str);
 199 │             return server_send_err_ref(srv, idx, msg.request_id, ERR_UNKNOWN_CMD, "Command not implemented");
 200 │         }
 201 │     }
 202 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m14" name="caro-m14"></a>

### M14. Đóng khung trả lời và truyền kết quả nhiều phần

[`src/server/responses.c`](../src/server/responses.c) · 7 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/responses.c</summary>

```c
   1 │ /* Đóng khung một lần tại đây trước khi đưa phản hồi vào hàng đợi TX. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M14.1 · `server_send_payload_str()`

[`src/server/responses.c:6–13`](../src/server/responses.c#L6-L13) · Một đường ra dùng chung từ chuỗi ứng dụng đến mảng byte. Cần chỗ cho 4096 + 4 byte.

<details>
<summary>Đọc mã và giải thích dòng 6–13</summary>

```c
// L6–9 · Một đường ra dùng chung từ chuỗi ứng dụng đến mảng byte. Cần chỗ cho 4096 + 4 byte.
   5 │ /* Đóng khung chuỗi phản hồi và xếp vào bộ đệm gửi. */
   6 │ int server_send_payload_str(server_t *srv, int idx, const char *payload) {
   7 │     if (!srv || !payload || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
   8 │     uint8_t frame[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
   9 │     size_t len = 0;

// L10–12 · Đóng khung rồi chuyển cho server_queue_send. Việc ghi socket diễn ra ở lượt có
//   POLLOUT.
  10 │     if (protocol_pack_frame(payload, strlen(payload), frame, sizeof(frame), &len) != PROTO_OK)
  11 │         return -1;
  12 │     return server_queue_send(srv, idx, frame, len);
  13 │ }
```

</details>

#### M14.2 · `server_send_err()`

[`src/server/responses.c:16–18`](../src/server/responses.c#L16-L18) · Dùng ref_id bằng 0 để chọn dạng lỗi ngắn.

<details>
<summary>Đọc mã và giải thích dòng 16–18</summary>

```c
// L16–17 · Dùng ref_id bằng 0 để chọn dạng lỗi ngắn.
  15 │ /* Báo lỗi cho máy khách khi không có mã tham chiếu. */
  16 │ int server_send_err(server_t *srv, int idx, int err_code, const char *reason) {
  17 │     return server_send_err_ref(srv, idx, 0, err_code, reason);
  18 │ }
```

</details>

#### M14.3 · `server_send_err_ref()`

[`src/server/responses.c:21–34`](../src/server/responses.c#L21-L34) · Chọn lời mô tả riêng hoặc mặc định. Mã tham chiếu phụ thuộc ngữ cảnh của lệnh gốc.

<details>
<summary>Đọc mã và giải thích dòng 21–34</summary>

```c
// L21–26 · Chọn lời mô tả riêng hoặc mặc định. Mã tham chiếu phụ thuộc ngữ cảnh của lệnh gốc.
  20 │ /* Gửi lỗi kèm mã tham chiếu nếu có. */
  21 │ int server_send_err_ref(server_t *srv, int idx, uint32_t ref_id, int err_code, const char *reason) {
  22 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
  24 │     const char *msg = reason ? reason : protocol_err_str(err_code);
  25 │     char err_payload[PROTO_MAX_PAYLOAD_SIZE];
  26 │     int written;

// L27–30 · ref_id dương dùng bốn trường. Không có tham chiếu thì dùng ba trường.
  27 │     if (ref_id > 0) {
  28 │         written = snprintf(err_payload, sizeof(err_payload), "ERR\t%u\t%d\t%s\n", ref_id, err_code, msg);
  29 │     } else {
  30 │         written = snprintf(err_payload, sizeof(err_payload), "ERR\t%d\t%s\n", err_code, msg);
  31 │     }

// L32–33 · Kiểm tra lỗi định dạng hoặc chuỗi bị cắt trước khi xếp gửi.
  32 │     if (written < 0 || (size_t)written >= sizeof(err_payload)) return -1;
  33 │     return server_send_payload_str(srv, idx, err_payload);
  34 │ }
```

</details>

#### M14.4 · `server_send_ok()`

[`src/server/responses.c:37–49`](../src/server/responses.c#L37-L49) · Trả OK mang req_id để liên hệ với lệnh trước.

<details>
<summary>Đọc mã và giải thích dòng 37–49</summary>

```c
// L37–41 · Trả OK mang req_id để liên hệ với lệnh trước.
  36 │ /* Xác nhận yêu cầu thành công và gửi thêm dữ liệu nếu có. */
  37 │ int server_send_ok(server_t *srv, int idx, uint32_t req_id, const char *extra_data) {
  38 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
  40 │     char ok_payload[PROTO_MAX_PAYLOAD_SIZE];
  41 │     int written;

// L42–48 · Dữ liệu kèm theo có thể chứa nhiều trường TAB như điểm đăng nhập. Không có dữ liệu
//   thì chỉ gửi tên và mã.
  42 │     if (extra_data && *extra_data) {
  43 │         written = snprintf(ok_payload, sizeof(ok_payload), "OK\t%u\t%s\n", req_id, extra_data);
  44 │     } else {
  45 │         written = snprintf(ok_payload, sizeof(ok_payload), "OK\t%u\n", req_id);
  46 │     }
  47 │     if (written < 0 || (size_t)written >= sizeof(ok_payload)) return -1;
  48 │     return server_send_payload_str(srv, idx, ok_payload);
  49 │ }
```

</details>

#### M14.5 · `server_send_game_log_stream()`

[`src/server/responses.c:52–77`](../src/server/responses.c#L52-L77) · Phát lịch sử theo thứ tự đầu, từng nước, cuối. Mỗi phần được đóng khung riêng.

<details>
<summary>Đọc mã và giải thích dòng 52–77</summary>

```c
// L52–57 · Phát lịch sử theo thứ tự đầu, từng nước, cuối. Mỗi phần được đóng khung riêng.
  51 │ /* Gửi lịch sử ván theo thứ tự tiêu đề, từng nước và thông báo kết thúc. */
  52 │ void server_send_game_log_stream(server_t *srv, int idx, uint32_t req_id,
  53 │                                         const storage_game_summary_t *summary,
  54 │                                         const storage_move_entry_t *moves,
  55 │                                         uint32_t move_count) {
  56 │     if (!srv || !summary || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
  57 │     char payload[PROTO_MAX_PAYLOAD_SIZE];

// L58–63 · Tiêu đề mô tả hai người, kết quả và số bản ghi.
  58 │     if (protocol_create_game_log_hdr(req_id, summary->game_id,
  59 │                                      summary->player_x_name, summary->player_o_name,
  60 │                                      summary->status, summary->outcome,
  61 │                                      summary->winner_name, summary->reason,
  62 │                                      move_count, payload, sizeof(payload)) == PROTO_OK) {
  63 │         server_send_payload_str(srv, idx, payload);
  64 │     }

// L65–70 · Mỗi nước mang seq, quân, tên, tọa độ và thời điểm. Gửi theo thứ tự mảng.
  65 │     for (uint32_t i = 0; i < move_count && moves != NULL; ++i) {
  66 │         if (protocol_create_game_log_move(req_id, summary->game_id,
  67 │                                           moves[i].seq, moves[i].stone,
  68 │                                           moves[i].username, moves[i].row, moves[i].col,
  69 │                                           moves[i].created_at, payload, sizeof(payload)) == PROTO_OK) {
  70 │             server_send_payload_str(srv, idx, payload);
  71 │         }
  72 │     }

// L73–75 · Kết thúc tường minh vì cùng socket còn dùng cho các sự kiện khác sau đó.
  73 │     if (protocol_create_game_log_end(req_id, summary->game_id, move_count,
  74 │                                      payload, sizeof(payload)) == PROTO_OK) {
  75 │         server_send_payload_str(srv, idx, payload);
  76 │     }
  77 │ }
```

</details>

#### M14.6 · `server_send_leaderboard_stream()`

[`src/server/responses.c:80–104`](../src/server/responses.c#L80-L104) · Xây dựng một trang bảng điểm cho một client.

<details>
<summary>Đọc mã và giải thích dòng 80–104</summary>

```c
// L80–85 · Xây dựng một trang bảng điểm cho một client.
  79 │ /* Gửi một trang xếp hạng dưới dạng nhiều khung liên tiếp. */
  80 │ static void server_send_leaderboard_stream(server_t *srv, int idx, uint32_t req_id,
  81 │                                            uint32_t total, uint32_t offset,
  82 │                                            const storage_leaderboard_entry_t *entries,
  83 │                                            uint32_t count) {
  84 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
  85 │     char payload[PROTO_MAX_PAYLOAD_SIZE];

// L86–88 · Báo tổng và số dòng dự kiến của trang trước khi chuyển các hàng.
  86 │     if (protocol_create_leaderboard_hdr(req_id, total, offset, count,
  87 │                                         payload, sizeof(payload)) == PROTO_OK) {
  88 │         server_send_payload_str(srv, idx, payload);
  89 │     }

// L90–98 · Lặp qua kết quả hiện có. Giá trị thống kê âm được đưa về 0 trước khi chuyển
//   unsigned.
  90 │     for (uint32_t i = 0; i < count && entries != NULL; ++i) {
  91 │         if (protocol_create_leaderboard_row(req_id, entries[i].rank,
  92 │                                             entries[i].username,
  93 │                                             (uint32_t)(entries[i].points > 0 ? entries[i].points : 0),
  94 │                                             (uint32_t)(entries[i].wins > 0 ? entries[i].wins : 0),
  95 │                                             (uint32_t)(entries[i].draws > 0 ? entries[i].draws : 0),
  96 │                                             (uint32_t)(entries[i].losses > 0 ? entries[i].losses : 0),
  97 │                                             payload, sizeof(payload)) == PROTO_OK) {
  98 │             server_send_payload_str(srv, idx, payload);
  99 │         }
 100 │     }

// L101–102 · Gửi END với số dòng. Các hàm phát chuỗi chưa có cơ chế phát lại riêng nếu xếp gửi
//   thất bại.
 101 │     if (protocol_create_leaderboard_end(req_id, count, payload, sizeof(payload)) == PROTO_OK) {
 102 │         server_send_payload_str(srv, idx, payload);
 103 │     }
 104 │ }
```

</details>

#### M14.7 · `server_send_query_result()`

[`src/server/responses.c:107–126`](../src/server/responses.c#L107-L126) · Phân biệt hai loại kết quả truy vấn SQLite.

<details>
<summary>Đọc mã và giải thích dòng 107–126</summary>

```c
// L107–108 · Phân biệt hai loại kết quả truy vấn SQLite.
 106 │ /* Trả kết quả truy vấn bảng điểm, lịch sử hoặc lỗi tương ứng. */
 107 │ void server_send_query_result(server_t *srv, const db_response_t *resp) {
 108 │     int idx = resp->client_idx;

// L109–114 · Bảng điểm thành công mở luồng dữ liệu. Truy vấn lỗi nhận 501 cùng req_id.
 109 │     if (resp->type == DB_REQ_GET_LEADERBOARD) {
 110 │         if (resp->status_code == STORAGE_OK) {
 111 │             server_send_leaderboard_stream(srv, idx, resp->req_id, resp->lb_total,
 112 │                                            resp->lb_offset, resp->lb_entries, resp->lb_count);
 113 │         } else {
 114 │             server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error reading leaderboard");
 115 │         }

// L116–123 · Lịch sử phân biệt thành công, không tìm thấy ván 404 và lỗi lưu trữ 501.
 116 │     } else if (resp->type == DB_REQ_GET_GAME_LOG) {
 117 │         if (resp->status_code == STORAGE_OK && resp->has_game_log) {
 118 │             server_send_game_log_stream(srv, idx, resp->req_id, &resp->log_summary,
 119 │                                         resp->log_moves, resp->log_move_count);
 120 │         } else if (resp->status_code == STORAGE_ERR_NOTFOUND) {
 121 │             server_send_err_ref(srv, idx, resp->req_id, ERR_GAME_NOT_FOUND, "Game log not found");
 122 │         } else {
 123 │             server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error reading game log");
 124 │         }
 125 │     }
 126 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m15" name="caro-m15"></a>

### M15. Hai hàng đợi vòng giữa poll và SQLite

[`src/server/db/db_queue.c`](../src/server/db/db_queue.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/db/db_queue.c</summary>

```c
   1 │ /* Hàng đợi hai chiều giữa poll() và worker. Không giữ khóa khi thực thi SQL. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #include <stdlib.h>
```

</details>

#### M15.1 · `server_queue_db_request()`

[`src/server/db/db_queue.c:7–35`](../src/server/db/db_queue.c#L7-L35) · Chuyển một yêu cầu từ luồng chính tới worker và đếm số lần yêu cầu.

<details>
<summary>Đọc mã và giải thích dòng 7–35</summary>

```c
// L7–10 · Chuyển một yêu cầu từ luồng chính tới worker và đếm số lần yêu cầu.
   6 │ /* Xếp yêu cầu vào hàng đợi và đánh thức luồng SQLite. */
   7 │ int server_queue_db_request(server_t *srv, const db_request_t *req) {
   8 │     if (!srv || !req) return -1;
  10 │     srv->diag_db_req_total++;

// L12–15 · Kiểm tra sức chứa dưới mutex. Nếu đầy thì chụp số lượng và nhả khóa trước khi ghi
//   log hoặc gửi lỗi.
  12 │     pthread_mutex_lock(&srv->db_queue_mutex);
  13 │     if (srv->db_req_count >= DB_QUEUE_CAPACITY) {
  14 │         int qcount = srv->db_req_count;
  15 │         pthread_mutex_unlock(&srv->db_queue_mutex);

// L16–21 · Đếm lần từ chối, ghi loại công việc và các mã liên quan.
  16 │         srv->diag_db_req_rejected++;
  17 │         server_log_event(stderr, "DB_OVERLOAD",
  18 │                          "req_queue_full count=%d/%d client=%d game=%u seq=%u req=%u type=%d",
  19 │                          qcount, DB_QUEUE_CAPACITY, req->client_idx,
  20 │                          req->game_id, req->seq, req->req_id, (int)req->type);
  21 │         /* Reject on full: immediate non-blocking 500 error */

// L22–26 · Nếu có client còn mở thì xếp ERR 500. Trả −1 để bên gọi hoàn tác trạng thái chờ
//   khi cần.
  22 │         if (req->client_idx >= 0 && req->client_idx < SERVER_MAX_CLIENTS &&
  23 │             srv->clients[req->client_idx].fd >= 0) {
  24 │             server_send_err_ref(srv, req->client_idx, req->req_id, ERR_INTERNAL_SERVER, "Server busy, please retry");
  25 │         }
  26 │         return -1;
  27 │     }

// L29–31 · Chép cấu trúc theo giá trị, tăng đuôi theo modulo 64 và tăng số lượng.
  29 │     srv->db_req_queue[srv->db_req_tail] = *req;
  30 │     srv->db_req_tail = (srv->db_req_tail + 1) % DB_QUEUE_CAPACITY;
  31 │     srv->db_req_count++;

// L32–34 · Đánh thức worker, mở khóa và trả thành công. Đây là lúc nhận việc, chưa biết
//   SQLite có thành công hay không.
  32 │     pthread_cond_signal(&srv->db_queue_cond);
  33 │     pthread_mutex_unlock(&srv->db_queue_mutex);
  34 │     return 0;
  35 │ }
```

</details>

#### M15.2 · `server_free_db_response_mem()`

[`src/server/db/db_queue.c:38–44`](../src/server/db/db_queue.c#L38-L44) · Giải phóng hai vùng động có thể đi theo kết quả. Đặt NULL tránh dùng nhầm con trỏ đã giải phóng.

<details>
<summary>Đọc mã và giải thích dòng 38–44</summary>

```c
// L38–43 · Giải phóng hai vùng động có thể đi theo kết quả. Đặt NULL tránh dùng nhầm con trỏ
//   đã giải phóng.
  37 │ /* Giải phóng mảng xếp hạng và nước đi trong phản hồi SQLite. */
  38 │ void server_free_db_response_mem(db_response_t *resp) {
  39 │     if (!resp) return;
  40 │     free(resp->lb_entries);
  41 │     resp->lb_entries = NULL;
  42 │     free(resp->log_moves);
  43 │     resp->log_moves = NULL;
  44 │ }
```

</details>

#### M15.3 · `server_db_worker_thread()`

[`src/server/db/db_queue.c:47–90`](../src/server/db/db_queue.c#L47-L90) · Hàm chạy trong pthread riêng. Dữ liệu đầu vào là con trỏ đến server_t.

<details>
<summary>Đọc mã và giải thích dòng 47–90</summary>

```c
// L47–49 · Hàm chạy trong pthread riêng. Dữ liệu đầu vào là con trỏ đến server_t.
  46 │ /* Lấy yêu cầu, thực hiện thao tác SQLite và báo kết quả cho luồng chính. */
  47 │ void *server_db_worker_thread(void *arg) {
  48 │     server_t *srv = (server_t *)arg;
  49 │     if (!srv) return NULL;

// L51–54 · Khóa trước khi kiểm tra điều kiện. pthread_cond_wait nhả khóa trong lúc chờ rồi
//   lấy lại, vì vậy kiểm tra bằng while.
  51 │     while (1) {
  52 │         pthread_mutex_lock(&srv->db_queue_mutex);
  53 │         while (!srv->db_worker_shutdown && srv->db_req_count == 0) {
  54 │             pthread_cond_wait(&srv->db_queue_cond, &srv->db_queue_mutex);
  55 │         }

// L57–62 · Khi dừng chỉ thoát nếu hàng yêu cầu rỗng.
  57 │         if (srv->db_worker_shutdown && srv->db_req_count == 0) {
  58 │             pthread_mutex_unlock(&srv->db_queue_mutex);
  59 │             break;
  60 │         }
  62 │         /* Pop request from bounded circular queue */

// L63–68 · Sao chép phần tử đầu hàng, tiến head, giảm count rồi mở khóa.
  63 │         db_request_t req = srv->db_req_queue[srv->db_req_head];
  64 │         srv->db_req_head = (srv->db_req_head + 1) % DB_QUEUE_CAPACITY;
  65 │         srv->db_req_count--;
  66 │         pthread_mutex_unlock(&srv->db_queue_mutex);
  68 │         /* Process request outside lock: main thread never blocked */

// L69–72 · Thực thi SQL ngoài vùng giữ mutex hàng đợi. Worker có thể chờ SQLite trong khi
//   poll vẫn xếp thêm việc.
  69 │         db_response_t resp;
  70 │         db_execute(&req, &resp);
  72 │         /* Push response and notify main loop via self-pipe */

// L73–77 · Khóa lại để xuất bản kết quả và chuyển quyền sở hữu mảng động sang hàng phản hồi.
  73 │         pthread_mutex_lock(&srv->db_queue_mutex);
  74 │         if (srv->db_resp_count < DB_QUEUE_CAPACITY) {
  75 │             srv->db_resp_queue[srv->db_resp_tail] = resp;
  76 │             srv->db_resp_tail = (srv->db_resp_tail + 1) % DB_QUEUE_CAPACITY;
  77 │             srv->db_resp_count++;

// L78 · Ghi một byte báo việc. Dữ liệu thật nằm trong db_resp_queue.
  78 │             caro_pipe_notify(srv->db_pipe[1]);

// L79–84 · Hàng phản hồi đầy thì ghi nhận mất kết quả và giải phóng mảng. Đây là giới hạn có
//   thể khiến cờ chờ không được hạ.
  79 │         } else {
  80 │             srv->diag_db_resp_dropped++;
  81 │             server_log_event(stderr, "DB_OVERLOAD",
  82 │                              "resp_queue_full cap=%d client=%d game=%u seq=%u",
  83 │                              DB_QUEUE_CAPACITY, resp.client_idx, resp.game_id, resp.seq);
  84 │             server_free_db_response_mem(&resp);
  85 │         }

// L86–89 · Nhả khóa cho luồng chính trước khi chờ công việc tiếp theo.
  86 │         pthread_mutex_unlock(&srv->db_queue_mutex);
  87 │     }
  89 │     return NULL;
  90 │ }
```

</details>

#### M15.4 · `server_handle_db_responses()`

[`src/server/db/db_queue.c:93–130`](../src/server/db/db_queue.c#L93-L130) · Xử lý kết quả tại luồng chính khi poll báo đầu đọc DB sẵn sàng.

<details>
<summary>Đọc mã và giải thích dòng 93–130</summary>

```c
// L93–96 · Xử lý kết quả tại luồng chính khi poll báo đầu đọc DB sẵn sàng.
  92 │ /* Lấy các kết quả SQLite đang chờ và cập nhật phiên hoặc ván tương ứng. */
  93 │ void server_handle_db_responses(server_t *srv) {
  94 │     if (!srv) return;
  96 │     /* Drain notification tokens from self-pipe */

// L97–99 · Rút byte đánh thức. Không dùng số byte này làm số kết quả.
  97 │     caro_pipe_drain(srv->db_pipe[0]);
  99 │     /* Drain completed responses into stack buffer under mutex */

// L100–101 · Tạo mảng tạm có giới hạn để lấy một lô kết quả.
 100 │     db_response_t batch[DB_QUEUE_CAPACITY];
 101 │     int batch_count = 0;

// L103–111 · Giữ mutex trong lúc di chuyển đầu hàng và giảm số phần tử rồi mở khóa.
 103 │     pthread_mutex_lock(&srv->db_queue_mutex);
 104 │     while (srv->db_resp_count > 0 && batch_count < DB_QUEUE_CAPACITY) {
 105 │         batch[batch_count++] = srv->db_resp_queue[srv->db_resp_head];
 106 │         srv->db_resp_head = (srv->db_resp_head + 1) % DB_QUEUE_CAPACITY;
 107 │         srv->db_resp_count--;
 108 │     }
 109 │     pthread_mutex_unlock(&srv->db_queue_mutex);
 111 │     /* Process batch on main event loop thread */

// L112–115 · Chạy hàm xử lý theo loại sau khi đã rời vùng khóa.
 112 │     for (int b = 0; b < batch_count; ++b) {
 113 │         db_response_t *resp = &batch[b];
 115 │         switch (resp->type) {

// L116–124 · Tạo trận, đi quân, chốt trận có hàm riêng. Hủy chỉ cập nhật ván nếu slot vẫn tồn
//   tại.
 116 │             case DB_REQ_CREATE_GAME: game_created(srv, resp); break;
 117 │             case DB_REQ_RECORD_MOVE: move_recorded(srv, resp); break;
 118 │             case DB_REQ_SETTLE_GAME: game_settled(srv, resp); break;
 119 │             case DB_REQ_ABORT_GAME:
 120 │                 /* An aborted active match owns a slot until SQLite confirms it.
 121 │                    A failed pending creation has already released its slot. */
 122 │                 if (server_find_game(srv, resp->game_id)) game_settled(srv, resp);
 123 │                 printf("[DB] Abort game %u (status=%d)\n", resp->game_id, resp->status_code);
 124 │                 break;

// L125–128 · Tài khoản và truy vấn trả về đúng phiên, sau đó thu hồi các mảng động.
 125 │             default: server_apply_client_result(srv, resp); break;
 126 │         }
 127 │         /* Mỗi phản hồi chỉ có một nơi giải phóng, kể cả khi phiên đã hết hạn. */
 128 │         server_free_db_response_mem(resp);
 129 │     }
 130 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m16" name="caro-m16"></a>

### M16. Đánh thức poll bằng kênh nội bộ

[`src/server/db/db_notify.c`](../src/server/db/db_notify.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/db/db_notify.c</summary>

```c
   1 │ /* Kênh đánh thức poll() khi worker đã trả kết quả. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M16.1 · `caro_pipe_create()`

[`src/server/db/db_notify.c:6–57`](../src/server/db/db_notify.c#L6-L57) · Tạo cặp đầu đọc và ghi. Linux chạy từ dòng 50, Windows tạo hai socket TCP nội bộ.

<details>
<summary>Đọc mã và giải thích dòng 6–57</summary>

```c
// L6–9 · Tạo cặp đầu đọc và ghi. Linux chạy từ dòng 50, Windows tạo hai socket TCP nội bộ.
   5 │ /* Tạo kênh nội bộ để luồng SQLite đánh thức vòng lặp mạng. */
   6 │ int caro_pipe_create(int fds[2]) {
   7 │ #if defined(_WIN32)
   8 │     SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
   9 │     if (listener == INVALID_SOCKET) return -1;

// L10–17 · Windows bind loopback cổng 0 để hệ điều hành chọn cổng tạm.
  10 │     struct sockaddr_in addr;
  11 │     memset(&addr, 0, sizeof(addr));
  12 │     addr.sin_family = AF_INET;
  13 │     addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  14 │     addr.sin_port = 0;
  15 │     if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
  16 │         closesocket(listener);
  17 │         return -1;
  18 │     }

// L19–26 · getsockname tìm cổng đã cấp. Bật listen với một kết nối.
  19 │     int len = sizeof(addr);
  20 │     if (getsockname(listener, (struct sockaddr *)&addr, &len) != 0) {
  21 │         closesocket(listener);
  22 │         return -1;
  23 │     }
  24 │     if (listen(listener, 1) != 0) {
  25 │         closesocket(listener);
  26 │         return -1;
  27 │     }

// L28–36 · Mở đầu ghi và kết nối lại listener nội bộ, thu hồi tài nguyên nếu gặp lỗi.
  28 │     SOCKET write_sock = socket(AF_INET, SOCK_STREAM, 0);
  29 │     if (write_sock == INVALID_SOCKET) {
  30 │         closesocket(listener);
  31 │         return -1;
  32 │     }
  33 │     if (connect(write_sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
  34 │         closesocket(write_sock);
  35 │         closesocket(listener);
  36 │         return -1;
  37 │     }

// L38–42 · accept tạo đầu đọc, listener tạm không cần nữa.
  38 │     SOCKET read_sock = accept(listener, NULL, NULL);
  39 │     closesocket(listener);
  40 │     if (read_sock == INVALID_SOCKET) {
  41 │         closesocket(write_sock);
  42 │         return -1;
  43 │     }

// L44–49 · Chuyển đầu đọc sang non-blocking và trả cả hai đầu.
  44 │     u_long mode = 1;
  45 │     ioctlsocket(read_sock, FIONBIO, &mode);
  46 │     fds[0] = (int)read_sock;
  47 │     fds[1] = (int)write_sock;
  48 │     return 0;
  49 │ #else

// L50–56 · POSIX pipe tạo hai fd. Đặt O_NONBLOCK cho đầu đọc để drain có thể kết thúc khi hết
//   byte. Đầu ghi vẫn dùng cấu hình mặc định.
  50 │     if (pipe(fds) != 0) return -1;
  51 │     int flags = fcntl(fds[0], F_GETFL, 0);
  52 │     if (flags != -1) {
  53 │         fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);
  54 │     }
  55 │     return 0;
  56 │ #endif
  57 │ }
```

</details>

#### M16.2 · `caro_pipe_notify()`

[`src/server/db/db_notify.c:60–68`](../src/server/db/db_notify.c#L60-L68) · Gửi đúng một byte giá trị 1 để báo có kết quả. Đường POSIX bỏ qua giá trị write trả về.

<details>
<summary>Đọc mã và giải thích dòng 60–68</summary>

```c
// L60–67 · Gửi đúng một byte giá trị 1 để báo có kết quả. Đường POSIX bỏ qua giá trị write
//   trả về.
  59 │ /* Ghi một byte báo cho luồng chính biết đã có kết quả SQLite. */
  60 │ void caro_pipe_notify(int fd) {
  61 │     uint8_t tok = 1;
  62 │ #if defined(_WIN32)
  63 │     send((SOCKET)fd, (const char *)&tok, 1, 0);
  64 │ #else
  65 │     ssize_t res = write(fd, &tok, 1);
  66 │     (void)res;
  67 │ #endif
  68 │ }
```

</details>

#### M16.3 · `caro_pipe_drain()`

[`src/server/db/db_notify.c:71–78`](../src/server/db/db_notify.c#L71-L78) · Đọc theo lô tối đa 128 byte cho tới khi không đọc thêm được. Hàng đợi riêng mới lưu cấu trúc kết quả.

<details>
<summary>Đọc mã và giải thích dòng 71–78</summary>

```c
// L71–77 · Đọc theo lô tối đa 128 byte cho tới khi không đọc thêm được. Hàng đợi riêng mới
//   lưu cấu trúc kết quả.
  70 │ /* Đọc hết các byte báo hiệu đang chờ trong kênh nội bộ. */
  71 │ void caro_pipe_drain(int fd) {
  72 │     uint8_t buf[128];
  73 │ #if defined(_WIN32)
  74 │     while (recv((SOCKET)fd, (char *)buf, sizeof(buf), 0) > 0);
  75 │ #else
  76 │     while (read(fd, buf, sizeof(buf)) > 0);
  77 │ #endif
  78 │ }
```

</details>

#### M16.4 · `caro_pipe_close()`

[`src/server/db/db_notify.c:81–92`](../src/server/db/db_notify.c#L81-L92) · Đóng từng đầu bằng lệnh của nền tảng rồi gán −1.

<details>
<summary>Đọc mã và giải thích dòng 81–92</summary>

```c
// L81–89 · Đóng từng đầu bằng lệnh của nền tảng rồi gán −1.
  80 │ /* Đóng cả hai đầu kênh báo kết quả SQLite. */
  81 │ void caro_pipe_close(int fds[2]) {
  82 │     for (int i = 0; i < 2; ++i) {
  83 │         if (fds[i] >= 0) {
  84 │ #if defined(_WIN32)
  85 │             closesocket((SOCKET)fds[i]);
  86 │ #else
  87 │             close(fds[i]);
  88 │ #endif
  89 │             fds[i] = -1;
  90 │         }
  91 │     }
  92 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m17" name="caro-m17"></a>

### M17. Thao tác mà luồng nền thực thi

[`src/server/db/db_jobs.c`](../src/server/db/db_jobs.c) · 6 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/db/db_jobs.c</summary>

```c
   1 │ /* Chỉ chạy trong worker. Nhận bản sao yêu cầu, không giữ con trỏ tới phiên hay bàn cờ. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #include "auth.h"
   5 │ #include <stdlib.h>
```

</details>

#### M17.1 · `register_user()`

[`src/server/db/db_jobs.c:8–17`](../src/server/db/db_jobs.c#L8-L17) · Tạo salt và giá trị băm trước khi ghi tài khoản. Thất bại thì đặt lỗi lưu trữ.

<details>
<summary>Đọc mã và giải thích dòng 8–17</summary>

```c
// L8–13 · Tạo salt và giá trị băm trước khi ghi tài khoản. Thất bại thì đặt lỗi lưu trữ.
   7 │ /* Tạo salt, băm mật khẩu và lưu tài khoản mới. */
   8 │ static void register_user(const db_request_t *req, db_response_t *resp) {
   9 │     char salt[AUTH_SALT_STR_SIZE], hash[AUTH_HASH_STR_SIZE];
  10 │     if (auth_generate_salt(salt, sizeof(salt)) != AUTH_OK ||
  11 │         auth_hash_password(req->password, salt, hash, sizeof(hash)) != AUTH_OK) {
  12 │         resp->status_code = STORAGE_ERR_GENERIC;
  13 │         return;
  14 │     }

// L15–16 · Chép tên và nhận user_id do SQLite cấp.
  15 │     snprintf(resp->username, sizeof(resp->username), "%s", req->username);
  16 │     resp->status_code = storage_register_user(req->username, salt, hash, &resp->user_id);
  17 │ }
```

</details>

#### M17.2 · `login_user()`

[`src/server/db/db_jobs.c:20–39`](../src/server/db/db_jobs.c#L20-L39) · Tra dữ liệu xác thực theo tên. Tách lỗi DB thật ra khỏi trường hợp không thấy tài khoản.

<details>
<summary>Đọc mã và giải thích dòng 20–39</summary>

```c
// L20–27 · Tra dữ liệu xác thực theo tên. Tách lỗi DB thật ra khỏi trường hợp không thấy tài
//   khoản.
  19 │ /* Xác minh mật khẩu và lấy thành tích của tài khoản. */
  20 │ static void login_user(const db_request_t *req, db_response_t *resp) {
  21 │     char salt[AUTH_SALT_STR_SIZE], hash[AUTH_HASH_STR_SIZE];
  22 │     uint32_t uid = 0;
  23 │     snprintf(resp->username, sizeof(resp->username), "%s", req->username);
  24 │     int rc = storage_get_user_auth(req->username, &uid, salt, sizeof(salt), hash, sizeof(hash));
  25 │     if (rc != STORAGE_OK && rc != STORAGE_ERR_NOTFOUND) {
  26 │         resp->status_code = LOGIN_DB_ERROR;
  27 │         return;
  28 │     }

// L29–31 · Không tìm thấy hoặc sai mật khẩu đều nhận trạng thái từ chối.
  29 │     if (rc == STORAGE_ERR_NOTFOUND || !auth_verify_password(req->password, salt, hash)) {
  30 │         resp->status_code = LOGIN_DENIED;
  31 │         return;
  32 │     }

// L33–38 · Đọc tên chuẩn và thống kê, đưa ID vào phản hồi. Worker chưa tự đổi state của
//   socket.
  33 │     char canonical[sizeof(resp->username)];
  34 │     if (storage_get_username_by_id(uid, canonical, sizeof(canonical)) == STORAGE_OK)
  35 │         snprintf(resp->username, sizeof(resp->username), "%s", canonical);
  36 │     storage_get_user_stats(uid, &resp->points, &resp->wins, &resp->draws, &resp->losses);
  37 │     resp->user_id = uid;
  38 │     resp->status_code = STORAGE_OK;
  39 │ }
```

</details>

#### M17.3 · `read_log()`

[`src/server/db/db_jobs.c:42–49`](../src/server/db/db_jobs.c#L42-L49) · Cấp mảng nước đi rồi đọc tóm tắt và các nước. has_game_log đánh dấu khi đọc thành công.

<details>
<summary>Đọc mã và giải thích dòng 42–49</summary>

```c
// L42–48 · Cấp mảng nước đi rồi đọc tóm tắt và các nước. has_game_log đánh dấu khi đọc thành
//   công.
  41 │ /* Đọc thông tin ván và các nước đi vào phản hồi SQLite. */
  42 │ static int read_log(db_response_t *resp) {
  43 │     resp->log_moves = calloc(STORAGE_MAX_MOVES, sizeof(*resp->log_moves));
  44 │     if (!resp->log_moves) return STORAGE_ERR_GENERIC;
  45 │     int rc = storage_get_game_log(resp->game_id, &resp->log_summary, resp->log_moves,
  46 │                                   STORAGE_MAX_MOVES, &resp->log_move_count);
  47 │     resp->has_game_log = rc == STORAGE_OK;
  48 │     return rc;
  49 │ }
```

</details>

#### M17.4 · `settle_game()`

[`src/server/db/db_jobs.c:52–64`](../src/server/db/db_jobs.c#L52-L64) · Chốt trận trong giao dịch. Nếu thất bại thì không lấy dữ liệu mới cho client.

<details>
<summary>Đọc mã và giải thích dòng 52–64</summary>

```c
// L52–55 · Chốt trận trong giao dịch. Nếu thất bại thì không lấy dữ liệu mới cho client.
  51 │ /* Chốt ván rồi lấy điểm mới và lịch sử để gửi cho hai người chơi. */
  52 │ static void settle_game(const db_request_t *req, db_response_t *resp) {
  53 │     resp->status_code = storage_settle_game(req->game_id, req->outcome, req->reason,
  54 │                                             req->winner_id, req->loser_id, req->is_draw);
  55 │     if (resp->status_code != STORAGE_OK) return;

// L56–63 · Đọc thống kê của cả hai và lấy thêm lịch sử để đẩy về sau ván.
  56 │     resp->px_id = req->player_x_id;
  57 │     resp->po_id = req->player_o_id;
  58 │     storage_get_user_stats(resp->px_id, &resp->px_points, &resp->px_wins,
  59 │                            &resp->px_draws, &resp->px_losses);
  60 │     storage_get_user_stats(resp->po_id, &resp->po_points, &resp->po_wins,
  61 │                            &resp->po_draws, &resp->po_losses);
  62 │     /* Không đổi trạng thái giao dịch đã commit nếu không đọc được log để đẩy kèm. */
  63 │     read_log(resp);
  64 │ }
```

</details>

#### M17.5 · `read_ranking()`

[`src/server/db/db_jobs.c:67–76`](../src/server/db/db_jobs.c#L67-L76) · Giới hạn vùng cấp phát cho trang ở 512 phần tử. Lưu offset và nhận cả số trả về lẫn tổng số hàng.

<details>
<summary>Đọc mã và giải thích dòng 67–76</summary>

```c
// L67–75 · Giới hạn vùng cấp phát cho trang ở 512 phần tử. Lưu offset và nhận cả số trả về
//   lẫn tổng số hàng.
  66 │ /* Đọc một trang xếp hạng và tổng số tài khoản. */
  67 │ static void read_ranking(const db_request_t *req, db_response_t *resp) {
  68 │     uint32_t cap = req->limit > 512 ? 512 : req->limit;
  69 │     if (cap) {
  70 │         resp->lb_entries = calloc(cap, sizeof(*resp->lb_entries));
  71 │         if (!resp->lb_entries) return;
  72 │     }
  73 │     resp->lb_offset = req->offset;
  74 │     resp->status_code = storage_get_leaderboard(req->limit, req->offset, resp->lb_entries,
  75 │                                                 cap, &resp->lb_count, &resp->lb_total);
  76 │ }
```

</details>

#### M17.6 · `db_execute()`

[`src/server/db/db_jobs.c:79–105`](../src/server/db/db_jobs.c#L79-L105) · Khởi tạo phản hồi với dữ liệu định tuyến của yêu cầu và mặc định lỗi.

<details>
<summary>Đọc mã và giải thích dòng 79–105</summary>

```c
// L79–84 · Khởi tạo phản hồi với dữ liệu định tuyến của yêu cầu và mặc định lỗi.
  78 │ /* Chọn thao tác SQLite theo loại yêu cầu và điền kết quả trả về. */
  79 │ void db_execute(const db_request_t *req, db_response_t *resp) {
  80 │     *resp = (db_response_t){
  81 │         .req_id = req->req_id, .client_idx = req->client_idx, .generation = req->generation,
  82 │         .type = req->type, .game_id = req->game_id, .game_slot_idx = req->game_slot_idx,
  83 │         .status_code = STORAGE_ERR_GENERIC
  84 │     };

// L85–90 · Đăng ký, đăng nhập, tạo trận chọn ba đường lưu trữ riêng.
  85 │     switch (req->type) {
  86 │         case DB_REQ_REGISTER: register_user(req, resp); break;
  87 │         case DB_REQ_LOGIN: login_user(req, resp); break;
  88 │         case DB_REQ_CREATE_GAME:
  89 │             resp->status_code = storage_create_game(req->player_x_id, req->player_o_id, &resp->game_id);
  90 │             break;

// L91–97 · Nước đi sao chép cả seq và tọa độ sang phản hồi để luồng chính biết đã lưu nước
//   nào.
  91 │         case DB_REQ_RECORD_MOVE:
  92 │             resp->seq = req->seq;
  93 │             resp->row = req->row;
  94 │             resp->col = req->col;
  95 │             resp->status_code = storage_record_move(req->game_id, req->seq, req->move_user_id,
  96 │                                                     req->stone, req->row, req->col);
  97 │             break;

// L98–103 · Chốt tính điểm, hủy không tính điểm, đọc bảng và lịch sử dùng bốn loại công việc
//   riêng.
  98 │         case DB_REQ_SETTLE_GAME: settle_game(req, resp); break;
  99 │         case DB_REQ_ABORT_GAME:
 100 │             resp->status_code = storage_abort_game(req->game_id, req->reason);
 101 │             break;
 102 │         case DB_REQ_GET_LEADERBOARD: read_ranking(req, resp); break;
 103 │         case DB_REQ_GET_GAME_LOG: resp->status_code = read_log(resp); break;
 104 │     }
 105 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m18" name="caro-m18"></a>

### M18. Áp dụng đăng nhập vào phiên đang sống

[`src/server/lobby/account_results.c`](../src/server/lobby/account_results.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/lobby/account_results.c</summary>

```c
   1 │ /* Áp dụng kết quả vào đúng phiên: đăng ký, đăng nhập và truy vấn cá nhân. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #include <strings.h>
```

</details>

#### M18.1 · `server_get_throttle_entry()`

[`src/server/lobby/account_results.c:7–16`](../src/server/lobby/account_results.c#L7-L16) · Duyệt bảng giới hạn đăng nhập trong bộ nhớ theo tên, bỏ qua khác biệt hoa thường. Không tìm thấy trả NULL.

<details>
<summary>Đọc mã và giải thích dòng 7–16</summary>

```c
// L7–15 · Duyệt bảng giới hạn đăng nhập trong bộ nhớ theo tên, bỏ qua khác biệt hoa thường.
//   Không tìm thấy trả NULL.
   6 │ /* Tìm bản ghi số lần đăng nhập sai theo tên tài khoản. */
   7 │ auth_throttle_entry_t *server_get_throttle_entry(server_t *srv, const char *username) {
   8 │     if (!srv || !username || !*username) return NULL;
   9 │     for (int i = 0; i < MAX_AUTH_THROTTLE_ENTRIES; ++i) {
  10 │         if (srv->throttle_table[i].username[0] != '\0' &&
  11 │             strcasecmp(srv->throttle_table[i].username, username) == 0) {
  12 │             return &srv->throttle_table[i];
  13 │         }
  14 │     }
  15 │     return NULL;
  16 │ }
```

</details>

#### M18.2 · `server_get_or_create_throttle_entry()`

[`src/server/lobby/account_results.c:19–43`](../src/server/lobby/account_results.c#L19-L43) · Tái sử dụng mục nếu đã có. Với tên mới, theo dõi cả ô trống lẫn mục dùng lâu nhất trước đó.

<details>
<summary>Đọc mã và giải thích dòng 19–43</summary>

```c
// L19–25 · Tái sử dụng mục nếu đã có. Với tên mới, theo dõi cả ô trống lẫn mục dùng lâu nhất
//   trước đó.
  18 │ /* Tìm hoặc cấp chỗ theo dõi số lần đăng nhập sai. */
  19 │ static auth_throttle_entry_t *server_get_or_create_throttle_entry(server_t *srv, const char *username) {
  20 │     auth_throttle_entry_t *entry = server_get_throttle_entry(srv, username);
  21 │     if (entry) return entry;
  23 │     int free_idx = -1;
  24 │     time_t oldest_ts = time(NULL);
  25 │     int oldest_idx = 0;

// L27–34 · Gặp tên rỗng thì chọn ngay, nếu không thì so sánh last_attempt_ts.
  27 │     for (int i = 0; i < MAX_AUTH_THROTTLE_ENTRIES; ++i) {
  28 │         if (srv->throttle_table[i].username[0] == '\0') {
  29 │             free_idx = i;
  30 │             break;
  31 │         }
  32 │         if (srv->throttle_table[i].last_attempt_ts < oldest_ts) {
  33 │             oldest_ts = srv->throttle_table[i].last_attempt_ts;
  34 │             oldest_idx = i;
  35 │         }
  36 │     }

// L38–42 · Khởi tạo lại ô được chọn và ghi tên. Bảng có sức chứa hữu hạn.
  38 │     int target_idx = (free_idx >= 0) ? free_idx : oldest_idx;
  39 │     entry = &srv->throttle_table[target_idx];
  40 │     memset(entry, 0, sizeof(*entry));
  41 │     snprintf(entry->username, sizeof(entry->username), "%s", username);
  42 │     return entry;
  43 │ }
```

</details>

#### M18.3 · `registration_result()`

[`src/server/lobby/account_results.c:46–57`](../src/server/lobby/account_results.c#L46-L57) · Đăng ký thành công gửi OK kèm user_id và tên. Phiên vẫn cần LOGIN.

<details>
<summary>Đọc mã và giải thích dòng 46–57</summary>

```c
// L46–51 · Đăng ký thành công gửi OK kèm user_id và tên. Phiên vẫn cần LOGIN.
  45 │ /* Trả mã tài khoản mới hoặc báo lỗi đăng ký. */
  46 │ static void registration_result(server_t *srv, const db_response_t *resp) {
  47 │     int idx = resp->client_idx;
  48 │     if (resp->status_code == STORAGE_OK) {
  49 │         char extra[64];
  50 │         snprintf(extra, sizeof(extra), "%u\t%s", resp->user_id, resp->username);
  51 │         server_send_ok(srv, idx, resp->req_id, extra);

// L52–55 · Trùng tên nhận 202, lỗi lưu trữ khác nhận 501.
  52 │     } else if (resp->status_code == STORAGE_ERR_EXISTS) {
  53 │         server_send_err_ref(srv, idx, resp->req_id, ERR_USER_EXISTS, "Username already exists");
  54 │     } else {
  55 │         server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Registration failed");
  56 │     }
  57 │ }
```

</details>

#### M18.4 · `login_result()`

[`src/server/lobby/account_results.c:60–126`](../src/server/lobby/account_results.c#L60-L126) · Đăng nhập có hai loại thất bại. Lỗi DB trả 501 ngay.

<details>
<summary>Đọc mã và giải thích dòng 60–126</summary>

```c
// L60–65 · Đăng nhập có hai loại thất bại. Lỗi DB trả 501 ngay.
  59 │ /* Xử lý đăng nhập sai, kiểm tra trùng phiên và đưa người chơi vào sảnh. */
  60 │ static void login_result(server_t *srv, const db_response_t *resp) {
  61 │     int idx = resp->client_idx;
  62 │     client_conn_t *c = &srv->clients[idx];
  63 │     if (resp->status_code == LOGIN_DB_ERROR) {
  64 │         server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error during login");
  65 │         return;
  66 │     }

// L68–74 · Với thông tin không khớp, tăng số lần thất bại và cập nhật thời điểm theo tên.
  68 │     auth_throttle_entry_t *th = server_get_or_create_throttle_entry(srv, resp->username);
  70 │     if (resp->status_code != 0) {
  71 │         /* Login failed: increment failure counter */
  72 │         time_t now = time(NULL);
  73 │         th->failed_attempts++;
  74 │         th->last_attempt_ts = now;

// L75–86 · Đến lần thứ năm đặt thời hạn khóa thêm 30 giây. Vẫn dùng mã 201.
  75 │         if (th->failed_attempts >= AUTH_MAX_FAILED_ATTEMPTS) {
  76 │             th->lockout_until = now + AUTH_LOCKOUT_DURATION_SEC;
  77 │             server_send_err_ref(srv, idx, resp->req_id, ERR_AUTH_FAILED,
  78 │                                 "Account locked out: 5 consecutive failed attempts. Try again in 30s");
  79 │         } else {
  80 │             server_send_err_ref(srv, idx, resp->req_id, ERR_AUTH_FAILED,
  81 │                                 "Authentication failed; invalid username or password");
  82 │         }
  83 │         return;
  84 │     }
  86 │     /* Single active session check */

// L87–92 · Khi thông tin đúng, kiểm tra các phiên khác chưa thoát, kể cả đang mời và đang
//   chơi.
  87 │     bool already_logged_in = false;
  88 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  89 │         if (i != idx && srv->clients[i].fd >= 0 &&
  90 │             (srv->clients[i].state == STATE_IN_LOBBY ||
  91 │              srv->clients[i].state == STATE_IN_INVITE ||
  92 │              srv->clients[i].state == STATE_IN_GAME)) {

// L93–107 · So theo ID hoặc tên, nếu đã xuất hiện thì từ chối bằng 203.
  93 │             if (srv->clients[i].user_id == resp->user_id ||
  94 │                 strcasecmp(srv->clients[i].username, resp->username) == 0) {
  95 │                 already_logged_in = true;
  96 │                 break;
  97 │             }
  98 │         }
  99 │     }
 101 │     if (already_logged_in) {
 102 │         server_send_err_ref(srv, idx, resp->req_id, ERR_ALREADY_LOGGED_IN,
 103 │                             "Account already logged in");
 104 │         return;
 105 │     }
 107 │     /* Login successful: reset throttling counters */

// L108–114 · Xóa trạng thái lỗi, gắn tài khoản và chuyển phiên sang sảnh.
 108 │     th->failed_attempts = 0;
 109 │     th->lockout_until = 0;
 111 │     /* Update client session state */
 112 │     c->user_id = resp->user_id;
 113 │     snprintf(c->username, sizeof(c->username), "%s", resp->username);
 114 │     c->state = STATE_IN_LOBBY;

// L116–125 · Ghi log, gửi OK mang ID và bốn thống kê rồi cập nhật danh sách.
 116 │     server_log_event(stdout, "PRESENCE", "login user=%s user_id=%u client=%d req=%u",
 117 │                      c->username, c->user_id, idx, resp->req_id);
 119 │     char extra[128];
 120 │     snprintf(extra, sizeof(extra), "%u\t%d\t%d\t%d\t%d",
 121 │              resp->user_id, resp->points, resp->wins, resp->draws, resp->losses);
 122 │     server_send_ok(srv, idx, resp->req_id, extra);
 124 │     /* Broadcast updated online list to lobby */
 125 │     server_broadcast_online_list(srv);
 126 │ }
```

</details>

#### M18.5 · `server_apply_client_result()`

[`src/server/lobby/account_results.c:129–140`](../src/server/lobby/account_results.c#L129-L140) · Kết quả trả chậm chỉ được áp dụng sau kiểm tra idx và generation. Tiếp đó chọn đăng ký, đăng nhập hoặc trả truy vấn.

<details>
<summary>Đọc mã và giải thích dòng 129–140</summary>

```c
// L129–138 · Kết quả trả chậm chỉ được áp dụng sau kiểm tra idx và generation. Tiếp đó chọn
//   đăng ký, đăng nhập hoặc trả truy vấn.
 128 │ /* Chỉ áp dụng kết quả tài khoản hoặc truy vấn cho đúng phiên còn mở. */
 129 │ void server_apply_client_result(server_t *srv, const db_response_t *resp) {
 130 │     /* Có thể socket đã đóng và cùng vị trí được cấp cho một người chơi mới. */
 131 │     if (!server_client_alive(srv, resp->client_idx, resp->generation)) return;
 133 │     switch (resp->type) {
 134 │         case DB_REQ_REGISTER: registration_result(srv, resp); break;
 135 │         case DB_REQ_LOGIN: login_result(srv, resp); break;
 136 │         case DB_REQ_GET_LEADERBOARD:
 137 │         case DB_REQ_GET_GAME_LOG: server_send_query_result(srv, resp); break;
 138 │         default: break;
 139 │     }
 140 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m19" name="caro-m19"></a>

### M19. Danh sách người chơi và thông báo chủ động

[`src/server/lobby/presence.c`](../src/server/lobby/presence.c) · 3 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/lobby/presence.c</summary>

```c
   1 │ /* Cùng một ONLINE_LIST cho truy vấn riêng và thông báo tự động. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M19.1 · `send_presence()`

[`src/server/lobby/presence.c:6–54`](../src/server/lobby/presence.c#L6-L54) · Tạo một danh sách dùng để trả riêng hoặc phát cho nhiều phiên. Count đếm fd còn mở, gồm cả khách.

<details>
<summary>Đọc mã và giải thích dòng 6–54</summary>

```c
// L6–13 · Tạo một danh sách dùng để trả riêng hoặc phát cho nhiều phiên. Count đếm fd còn mở,
//   gồm cả khách.
   5 │ /* Tạo danh sách trực tuyến để gửi riêng hoặc phát cho nhiều phiên. */
   6 │ static int send_presence(server_t *srv, int target, uint32_t request_id) {
   7 │     if (!srv) return -1;
   9 │     char payload[PROTO_MAX_PAYLOAD_SIZE];
  10 │     int count = 0;
  11 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  12 │         if (srv->clients[i].fd >= 0) {
  13 │             count++;
  14 │         }
  15 │     }

// L17–19 · Viết ONLINE_LIST với ID và số lượng. offset đánh dấu vị trí nối tiếp trong chuỗi.
  17 │     int offset = snprintf(payload, sizeof(payload), "ONLINE_LIST\t%u\t%d", request_id, count);
  18 │     for (int i = 0; i < SERVER_MAX_CLIENTS && offset < (int)(sizeof(payload) - 64); ++i) {
  19 │         if (srv->clients[i].fd >= 0) {

// L20–26 · Ánh xạ trạng thái phiên thành IDLE, IN_GAME, BUSY hoặc LOBBY.
  20 │             const char *st_str = "IDLE";
  21 │             if (srv->clients[i].state == STATE_IN_GAME) {
  22 │                 st_str = "IN_GAME";
  23 │             } else if (srv->clients[i].state == STATE_IN_INVITE) {
  24 │                 st_str = "BUSY";
  25 │             } else if (srv->clients[i].state == STATE_IN_LOBBY) {
  26 │                 st_str = "LOBBY";
  27 │             }

// L28–34 · Mỗi người là một trường tên và trạng thái ngăn bằng dấu hai chấm. Thêm LF và NUL.
  28 │             offset += snprintf(payload + offset, sizeof(payload) - (size_t)offset,
  29 │                                "\t%s:%s", srv->clients[i].username, st_str);
  30 │         }
  31 │     }
  32 │     if (offset < (int)(sizeof(payload) - 1)) {
  33 │         payload[offset++] = '\n';
  34 │         payload[offset] = '\0';
  35 │     }

// L37–40 · Đóng khung một lần để có thể chép cùng dãy byte vào nhiều hàng TX.
  37 │     uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
  38 │     size_t frame_len = 0;
  39 │     if (protocol_pack_frame(payload, (size_t)offset, frame_buf, sizeof(frame_buf), &frame_len) != PROTO_OK) {
  40 │         return -1;
  41 │     }

// L43–44 · target không âm chỉ định đúng phiên vừa hỏi.
  43 │     if (target >= 0) return server_queue_send(srv, target, frame_buf, frame_len);
  44 │     /* Push presence list to clients active in lobby or in invite */

// L45–53 · Khi phát tự động, chỉ gửi tới người ở sảnh hoặc đang có lời mời, dù danh sách kể
//   cả người đang chơi.
  45 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  46 │         if (srv->clients[i].fd >= 0 &&
  47 │             (srv->clients[i].state == STATE_IN_LOBBY ||
  48 │              srv->clients[i].state == STATE_IN_INVITE)) {
  49 │             server_queue_send(srv, i, frame_buf, frame_len);
  50 │         }
  51 │     }
  53 │     return 0;
  54 │ }
```

</details>

#### M19.2 · `server_send_online_list()`

[`src/server/lobby/presence.c:57–59`](../src/server/lobby/presence.c#L57-L59) · Trả lời GET_ONLINE, giữ request_id do người hỏi cung cấp.

<details>
<summary>Đọc mã và giải thích dòng 57–59</summary>

```c
// L57–58 · Trả lời GET_ONLINE, giữ request_id do người hỏi cung cấp.
  56 │ /* Trả danh sách trực tuyến cho người vừa yêu cầu. */
  57 │ int server_send_online_list(server_t *srv, int idx, uint32_t req_id) {
  58 │     return send_presence(srv, idx, req_id);
  59 │ }
```

</details>

#### M19.3 · `server_broadcast_online_list()`

[`src/server/lobby/presence.c:62–64`](../src/server/lobby/presence.c#L62-L64) · Chọn chế độ phát nhiều phiên bằng target âm và req_id 0. Đây là nhiều kết nối TCP riêng.

<details>
<summary>Đọc mã và giải thích dòng 62–64</summary>

```c
// L62–63 · Chọn chế độ phát nhiều phiên bằng target âm và req_id 0. Đây là nhiều kết nối TCP
//   riêng.
  61 │ /* Báo danh sách mới cho các phiên ở sảnh hoặc đang chờ lời mời. */
  62 │ int server_broadcast_online_list(server_t *srv) {
  63 │     return send_presence(srv, -1, 0);
  64 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m20" name="caro-m20"></a>

### M20. Vòng đời lời mời

[`src/server/lobby/challenge.c`](../src/server/lobby/challenge.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/lobby/challenge.c</summary>

```c
   1 │ /* Lời mời: gửi, trả lời, hết hạn và hủy khi mất kết nối. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #include <strings.h>
```

</details>

#### M20.1 · `challenge_create()`

[`src/server/lobby/challenge.c:7–89`](../src/server/lobby/challenge.c#L7-L89) · Tạo yêu cầu thách đấu có tham chiếu của người gửi và mã lời mời do server cấp.

<details>
<summary>Đọc mã và giải thích dòng 7–89</summary>

```c
// L7–13 · Tạo yêu cầu thách đấu có tham chiếu của người gửi và mã lời mời do server cấp.
   6 │ /* Kiểm tra hai người chơi, tạo lời mời và đặt hạn trả lời. */
   7 │ int challenge_create(server_t *srv, int challenger_idx, const char *target_name, uint32_t req_id) {
   8 │     if (!srv || challenger_idx < 0 || challenger_idx >= SERVER_MAX_CLIENTS || !target_name) {
   9 │         return -1;
  10 │     }
  11 │     client_conn_t *c_src = &srv->clients[challenger_idx];
  13 │     /* 1. Challenger must be in LOBBY */

// L14–21 · Người đang chơi hoặc đã có lời mời nhận 301. Chưa ở sảnh nhận 200.
  14 │     if (c_src->state == STATE_IN_GAME || c_src->state == STATE_IN_INVITE) {
  15 │         return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "You are currently busy or in a match");
  16 │     }
  17 │     if (c_src->state != STATE_IN_LOBBY) {
  18 │         return server_send_err_ref(srv, challenger_idx, req_id, ERR_UNAUTHORIZED, "Login required to challenge");
  19 │     }
  21 │     /* 2. Locate target user */

// L22–33 · Tìm tên đối thủ trên các phiên đang mở theo cách không phân biệt hoa thường. Không
//   thấy nhận 300.
  22 │     int target_idx = -1;
  23 │     for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
  24 │         if (srv->clients[i].fd >= 0 && strcasecmp(srv->clients[i].username, target_name) == 0) {
  25 │             target_idx = i;
  26 │             break;
  27 │         }
  28 │     }
  29 │     if (target_idx < 0) {
  30 │         return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_NOT_FOUND, "Target user not found");
  31 │     }
  33 │     /* 3. Cannot challenge self */

// L34–44 · Cấm tự mời và kiểm tra đích còn ở sảnh.
  34 │     if (target_idx == challenger_idx) {
  35 │         return server_send_err_ref(srv, challenger_idx, req_id, ERR_INVALID_PARAM, "Cannot challenge yourself");
  36 │     }
  38 │     /* 4. Target must be in LOBBY */
  39 │     client_conn_t *c_tgt = &srv->clients[target_idx];
  40 │     if (c_tgt->state != STATE_IN_LOBBY) {
  41 │         return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "Target user is currently busy or in a match");
  42 │     }
  44 │     /* 5. Find free invite slot */

// L45–56 · Chọn ô mời chưa dùng. Khi đầy trả lỗi máy chủ.
  45 │     int slot = -1;
  46 │     for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
  47 │         if (!srv->invites[i].active) {
  48 │             slot = i;
  49 │             break;
  50 │         }
  51 │     }
  52 │     if (slot < 0) {
  53 │         return server_send_err_ref(srv, challenger_idx, req_id, ERR_INTERNAL_SERVER, "Server invite capacity reached");
  54 │     }
  56 │     /* 6. Allocate invite and lock both participants */

// L57–67 · Cấp invite_id tránh 0. Lưu cả req_id gốc, hai chỉ số slot và hai thế hệ.
  57 │     uint32_t inv_id = srv->next_invite_id++;
  58 │     if (inv_id == 0) inv_id = srv->next_invite_id++;
  60 │     challenge_invite_t *inv = &srv->invites[slot];
  61 │     inv->active = true;
  62 │     inv->invite_id = inv_id;
  63 │     inv->req_id = req_id;
  64 │     inv->challenger_idx = challenger_idx;
  65 │     inv->challenger_gen = c_src->generation;
  66 │     inv->target_idx = target_idx;
  67 │     inv->target_gen = c_tgt->generation;

// L68–75 · Tính hạn theo đồng hồ mili giây và gắn cùng mã mời vào hai phiên đang bận.
  68 │     inv->expires_at_ms = server_current_time_ms() + (srv->invite_timeout_ms > 0 ? srv->invite_timeout_ms : (DEFAULT_INVITE_TIMEOUT_SEC * 1000));
  70 │     c_src->state = STATE_IN_INVITE;
  71 │     c_src->pending_invite_id = inv_id;
  72 │     c_tgt->state = STATE_IN_INVITE;
  73 │     c_tgt->pending_invite_id = inv_id;
  75 │     /* 7. Send OK to challenger */

// L76–82 · OK chỉ nghĩa là đã tạo lời mời. CHALLENGE_REQ đến đối phương mang invite_id, ID và
//   tên người mời.
  76 │     server_send_ok(srv, challenger_idx, req_id, NULL);
  78 │     /* 8. Send CHALLENGE_REQ to target */
  79 │     char req_payload[PROTO_MAX_PAYLOAD_SIZE];
  80 │     snprintf(req_payload, sizeof(req_payload), "CHALLENGE_REQ\t%u\t%u\t%s\n",
  81 │                            inv_id, c_src->user_id, c_src->username);
  82 │     server_send_payload_str(srv, target_idx, req_payload);

// L84–88 · Ghi log và cập nhật danh sách để người khác thấy hai phiên bận.
  84 │     printf("[CHALLENGE] Created invite %u: '%s' (slot %d) -> '%s' (slot %d)\n",
  85 │            inv_id, c_src->username, challenger_idx, c_tgt->username, target_idx);
  87 │     server_broadcast_online_list(srv);
  88 │     return 0;
  89 │ }
```

</details>

#### M20.2 · `challenge_respond()`

[`src/server/lobby/challenge.c:92–150`](../src/server/lobby/challenge.c#L92-L150) · Tra đúng lời mời đang hoạt động bằng invite_id. Mã đã hết hiệu lực trả 303.

<details>
<summary>Đọc mã và giải thích dòng 92–150</summary>

```c
// L92–105 · Tra đúng lời mời đang hoạt động bằng invite_id. Mã đã hết hiệu lực trả 303.
  91 │ /* Xử lý chấp nhận hoặc từ chối từ đúng người nhận lời mời. */
  92 │ int challenge_respond(server_t *srv, int responder_idx, uint32_t invite_id, bool accept) {
  93 │     if (!srv || responder_idx < 0 || responder_idx >= SERVER_MAX_CLIENTS) return -1;
  94 │     client_conn_t *c_resp = &srv->clients[responder_idx];
  96 │     /* 1. Find active invite */
  97 │     int slot = -1;
  98 │     for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
  99 │         if (srv->invites[i].active && srv->invites[i].invite_id == invite_id) {
 100 │             slot = i;
 101 │             break;
 102 │         }
 103 │     }
 104 │     if (slot < 0) {
 105 │         return server_send_err_ref(srv, responder_idx, invite_id, ERR_INVITE_INVALID, "Invalid or expired invitation ID");
 106 │     }

// L108–118 · Chỉ chính người nhận với đúng generation được phép trả lời.
 108 │     challenge_invite_t *inv = &srv->invites[slot];
 110 │     /* 2. Validate responder identity (Invalid Responder check TC-T2-06) */
 111 │     if (inv->target_idx != responder_idx || inv->target_gen != c_resp->generation) {
 112 │         return server_send_err_ref(srv, responder_idx, invite_id, ERR_INVITE_INVALID, "You are not the recipient of this invitation");
 113 │     }
 115 │     int c_idx = inv->challenger_idx;
 116 │     uint32_t c_gen = inv->challenger_gen;
 118 │     /* 3. Handle Decline */

// L119–134 · Nếu từ chối, giải phóng cả hai phiên còn sống. Người mời nhận 301 với lý do bị
//   từ chối.
 119 │     if (!accept) {
 120 │         inv->active = false;
 121 │         c_resp->state = STATE_IN_LOBBY;
 122 │         c_resp->pending_invite_id = 0;
 124 │         if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == c_gen) {
 125 │             srv->clients[c_idx].state = STATE_IN_LOBBY;
 126 │             srv->clients[c_idx].pending_invite_id = 0;
 127 │             server_send_err_ref(srv, c_idx, inv->req_id, ERR_USER_BUSY, "Invitation declined");
 128 │         }
 129 │         printf("[CHALLENGE] Invite %u declined by '%s'\n", invite_id, c_resp->username);
 130 │         server_broadcast_online_list(srv);
 131 │         return 0;
 132 │     }
 134 │     /* 4. Handle Accept: Check challenger still connected */

// L135–143 · Nếu người mời đã rời thì đưa người nhận về sảnh và trả 300.
 135 │     if (srv->clients[c_idx].fd < 0 || srv->clients[c_idx].generation != c_gen) {
 136 │         inv->active = false;
 137 │         c_resp->state = STATE_IN_LOBBY;
 138 │         c_resp->pending_invite_id = 0;
 139 │         server_broadcast_online_list(srv);
 140 │         return server_send_err_ref(srv, responder_idx, invite_id, ERR_USER_NOT_FOUND, "Challenger disconnected");
 141 │     }
 143 │     /* Deactivate invite & unlock participants */

// L144–149 · Khi chấp nhận, xóa liên kết lời mời và đề nghị tạo ván. Chưa có GAME_START cho
//   tới khi DB thành công.
 144 │     inv->active = false;
 145 │     c_resp->pending_invite_id = 0;
 146 │     srv->clients[c_idx].pending_invite_id = 0;
 148 │     /* 5. Start match via game_manager_start */
 149 │     return game_manager_start(srv, c_idx, responder_idx);
 150 │ }
```

</details>

#### M20.3 · `release_recipient()`

[`src/server/lobby/challenge.c:153–163`](../src/server/lobby/challenge.c#L153-L163) · Chỉ mở khóa đúng người nhận còn giữ mã lời mời này. Tránh giải phóng nhầm lời mời mới.

<details>
<summary>Đọc mã và giải thích dòng 153–163</summary>

```c
// L153–157 · Chỉ mở khóa đúng người nhận còn giữ mã lời mời này. Tránh giải phóng nhầm lời
//   mời mới.
 152 │ /* Đưa người nhận về sảnh và báo kết thúc theo đúng mã lời mời. */
 153 │ static void release_recipient(server_t *srv, const challenge_invite_t *inv, const char *reason) {
 154 │     int idx = inv->target_idx;
 155 │     if (!server_client_alive(srv, idx, inv->target_gen)) return;
 156 │     client_conn_t *target = &srv->clients[idx];
 157 │     if (target->pending_invite_id != inv->invite_id) return;

// L158–162 · Đổi về sảnh và gửi CHALLENGE_END với mã mời cùng lý do.
 158 │     target->state = STATE_IN_LOBBY;
 159 │     target->pending_invite_id = 0;
 160 │     char payload[64];
 161 │     snprintf(payload, sizeof(payload), "CHALLENGE_END\t%u\t%s\n", inv->invite_id, reason);
 162 │     server_send_payload_str(srv, idx, payload);
 163 │ }
```

</details>

#### M20.4 · `challenge_check_timeouts()`

[`src/server/lobby/challenge.c:166–193`](../src/server/lobby/challenge.c#L166-L193) · So sánh từng lời mời với thời gian hiện tại trong vòng sự kiện.

<details>
<summary>Đọc mã và giải thích dòng 166–193</summary>

```c
// L166–171 · So sánh từng lời mời với thời gian hiện tại trong vòng sự kiện.
 165 │ /* Thu hồi lời mời hết hạn và thông báo cho hai bên. */
 166 │ void challenge_check_timeouts(server_t *srv) {
 167 │     if (!srv) return;
 168 │     int64_t now_ms = server_current_time_ms();
 170 │     for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
 171 │         if (!srv->invites[i].active) continue;

// L173–181 · Hết hạn thì bỏ cờ active trước khi thông báo.
 173 │         if (now_ms >= srv->invites[i].expires_at_ms) {
 174 │             challenge_invite_t *inv = &srv->invites[i];
 175 │             int c_idx = inv->challenger_idx;
 176 │             inv->active = false;
 178 │             printf("[CHALLENGE] Invite %u expired (timeout %ds)\n",
 179 │                    inv->invite_id, srv->invite_timeout_sec);
 181 │             /* Unlock challenger and send ERR 302 */

// L182–185 · Người mời còn đúng thế hệ nhận 302 với mã yêu cầu ban đầu.
 182 │             if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == inv->challenger_gen) {
 183 │                 srv->clients[c_idx].state = STATE_IN_LOBBY;
 184 │                 srv->clients[c_idx].pending_invite_id = 0;
 185 │                 server_send_err_ref(srv, c_idx, inv->req_id, ERR_INVITE_EXPIRED, "Challenge invitation expired");
 186 │             }

// L188–190 · Người nhận được giải phóng bằng EXPIRED. Sau đó cập nhật toàn sảnh.
 188 │             release_recipient(srv, inv, "EXPIRED");
 189 │             inv->invite_id = 0;
 190 │             server_broadcast_online_list(srv);
 191 │         }
 192 │     }
 193 │ }
```

</details>

#### M20.5 · `challenge_handle_disconnect()`

[`src/server/lobby/challenge.c:196–221`](../src/server/lobby/challenge.c#L196-L221) · Khi một bên rời, duyệt những lời mời còn hiệu lực.

<details>
<summary>Đọc mã và giải thích dòng 196–221</summary>

```c
// L196–202 · Khi một bên rời, duyệt những lời mời còn hiệu lực.
 195 │ /* Hủy lời mời và báo cho bên còn lại khi một người ngắt kết nối. */
 196 │ void challenge_handle_disconnect(server_t *srv, int client_idx) {
 197 │     if (!srv || client_idx < 0 || client_idx >= SERVER_MAX_CLIENTS) return;
 199 │     for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
 200 │         if (!srv->invites[i].active) continue;
 202 │         /* If disconnected client was challenger */

// L203–208 · Nếu người mời rời, người nhận nhận CANCELLED cho đúng lời mời.
 203 │         if (srv->invites[i].challenger_idx == client_idx &&
 204 │             srv->invites[i].challenger_gen == srv->clients[client_idx].generation) {
 205 │             srv->invites[i].active = false;
 206 │             release_recipient(srv, &srv->invites[i], "CANCELLED");
 207 │         }
 208 │         /* If disconnected client was target */

// L209–218 · Nếu người nhận rời, kiểm tra thế hệ người mời, đưa về sảnh và báo 301 trước khi
//   đóng lời mời.
 209 │         else if (srv->invites[i].target_idx == client_idx &&
 210 │                  srv->invites[i].target_gen == srv->clients[client_idx].generation) {
 211 │             int c_idx = srv->invites[i].challenger_idx;
 212 │             if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == srv->invites[i].challenger_gen) {
 213 │                 srv->clients[c_idx].state = STATE_IN_LOBBY;
 214 │                 srv->clients[c_idx].pending_invite_id = 0;
 215 │                 server_send_err_ref(srv, c_idx, srv->invites[i].req_id, ERR_USER_BUSY, "Target user disconnected");
 216 │                 printf("[CHALLENGE] Challenger slot %d unlocked due to target disconnect\n", c_idx);
 217 │             }
 218 │             srv->invites[i].active = false;
 219 │         }
 220 │     }
 221 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m21" name="caro-m21"></a>

### M21. Tạo ván có xác nhận từ SQLite

[`src/server/game/match_start.c`](../src/server/game/match_start.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/game/match_start.c</summary>

```c
   1 │ /* Giữ chỗ cho hai người chơi. Chỉ gửi GAME_START sau khi SQLite tạo ván thành công. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M21.1 · `server_find_game()`

[`src/server/game/match_start.c:6–14`](../src/server/game/match_start.c#L6-L14) · Tìm ván theo ID dương và cờ active. Chỉ số ô trong games và khóa chính SQLite có ý nghĩa khác nhau.

<details>
<summary>Đọc mã và giải thích dòng 6–14</summary>

```c
   5 │ /* Tìm ván đang hoạt động theo mã ván. */
// L6–13 · Tìm ván theo ID dương và cờ active. Chỉ số ô trong games và khóa chính SQLite có ý
//   nghĩa khác nhau.
   6 │ game_slot_t *server_find_game(server_t *srv, uint32_t game_id) {
   7 │     if (!srv || game_id == 0) return NULL;
   8 │     for (size_t i = 0; i < CARO_MAX_GAMES; ++i) {
   9 │         if (srv->games[i].active && srv->games[i].game.game_id == game_id) {
  10 │             return &srv->games[i];
  11 │         }
  12 │     }
  13 │     return NULL;
  14 │ }
```

</details>

#### M21.2 · `server_find_free_game_slot()`

[`src/server/game/match_start.c:17–23`](../src/server/game/match_start.c#L17-L23) · Lấy vị trí đầu tiên chưa dùng. Không còn tài nguyên trả −1.

<details>
<summary>Đọc mã và giải thích dòng 17–23</summary>

```c
  16 │ /* Tìm vị trí trống trong danh sách ván của máy chủ. */
// L17–22 · Lấy vị trí đầu tiên chưa dùng. Không còn tài nguyên trả −1.
  17 │ static int server_find_free_game_slot(server_t *srv) {
  18 │     if (!srv) return -1;
  19 │     for (int i = 0; i < CARO_MAX_GAMES; ++i) {
  20 │         if (!srv->games[i].active) return i;
  21 │     }
  22 │     return -1;
  23 │ }
```

</details>

#### M21.3 · `game_manager_start()`

[`src/server/game/match_start.c:26–84`](../src/server/game/match_start.c#L26-L84) · Nhận hai chỉ số client sau khi một lời mời được chấp nhận.

<details>
<summary>Đọc mã và giải thích dòng 26–84</summary>

```c
  25 │ /* Giữ chỗ cho hai người chơi và yêu cầu SQLite tạo ván. */
// L26–29 · Nhận hai chỉ số client sau khi một lời mời được chấp nhận.
  26 │ int game_manager_start(server_t *srv, int challenger_idx, int target_idx) {
  27 │     if (!srv || challenger_idx < 0 || target_idx < 0 ||
  28 │         challenger_idx >= SERVER_MAX_CLIENTS || target_idx >= SERVER_MAX_CLIENTS) {
  29 │         return -1;
  30 │     }

// L31–38 · Thiếu slot ván thì báo cả hai và đưa họ về sảnh.
  31 │     int slot_idx = server_find_free_game_slot(srv);
  32 │     if (slot_idx < 0) {
  33 │         fprintf(stderr, "[-] No free game slots available (max %d)\n", CARO_MAX_GAMES);
  34 │         server_send_err_ref(srv, challenger_idx, 0, ERR_INTERNAL_SERVER, "Server game capacity reached");
  35 │         server_send_err_ref(srv, target_idx, 0, ERR_INTERNAL_SERVER, "Server game capacity reached");
  36 │         srv->clients[challenger_idx].state = STATE_IN_LOBBY;
  37 │         srv->clients[target_idx].state = STATE_IN_LOBBY;
  38 │         return -1;
  39 │     }

// L41–44 · Người mời giữ X, người nhận giữ O. Hai người cần có hai ID hợp lệ khác nhau.
  41 │     client_conn_t *cX = &srv->clients[challenger_idx];
  42 │     client_conn_t *cO = &srv->clients[target_idx];
  44 │     if (!cX->user_id || !cO->user_id || cX->user_id == cO->user_id) return -1;

// L45–54 · Xóa dữ liệu ván cũ, đánh dấu giữ chỗ chờ tạo, ghi hai slot và thế hệ.
  45 │     game_slot_t *slot = &srv->games[slot_idx];
  46 │     memset(slot, 0, sizeof(*slot));
  47 │     slot->active = true;
  48 │     slot->pending_create = true;
  49 │     slot->pending_disconnect_idx = -1;
  50 │     slot->pending_resign_idx = -1;
  51 │     slot->player_x_idx = challenger_idx;
  52 │     slot->player_o_idx = target_idx;
  53 │     slot->player_x_gen = cX->generation;
  54 │     slot->player_o_gen = cO->generation;

// L56–64 · Hai phiên được giữ ở trạng thái đang chơi nhưng current_game_id vẫn là 0, nên chưa
//   thể đi.
  56 │     cX->state = STATE_IN_GAME;
  57 │     cX->current_game_id = 0;
  58 │     cX->pending_invite_id = 0;
  60 │     cO->state = STATE_IN_GAME;
  61 │     cO->current_game_id = 0;
  62 │     cO->pending_invite_id = 0;
  64 │     srv->active_games_count++;

// L66–73 · Yêu cầu tạo trận lưu hai ID, vị trí slot trận và thông tin phiên.
  66 │     db_request_t req;
  67 │     memset(&req, 0, sizeof(req));
  68 │     req.type = DB_REQ_CREATE_GAME;
  69 │     req.client_idx = challenger_idx;
  70 │     req.generation = cX->generation;
  71 │     req.game_slot_idx = slot_idx;
  72 │     req.player_x_id = cX->user_id;
  73 │     req.player_o_id = cO->user_id;

// L75–83 · Không xếp được việc thì trả lại tài nguyên, bộ đếm và hai trạng thái sảnh.
  75 │     if (server_queue_db_request(srv, &req) != 0) {
  76 │         slot->active = false;
  77 │         slot->pending_create = false;
  78 │         if (srv->active_games_count > 0) srv->active_games_count--;
  79 │         cX->state = STATE_IN_LOBBY;
  80 │         cO->state = STATE_IN_LOBBY;
  81 │         return -1;
  82 │     }
  83 │     return 0;
  84 │ }
```

</details>

#### M21.4 · `game_created()`

[`src/server/game/match_start.c:87–164`](../src/server/game/match_start.c#L87-L164) · Nhận kết quả tạo. Từ chối chỉ số ngoài miền và slot không còn chờ.

<details>
<summary>Đọc mã và giải thích dòng 87–164</summary>

```c
  86 │ /* Kiểm tra hai phiên sau khi tạo ván rồi phát GAME_START hoặc hủy ván. */
// L87–94 · Nhận kết quả tạo. Từ chối chỉ số ngoài miền và slot không còn chờ.
  87 │ void game_created(server_t *srv, const db_response_t *resp) {
  88 │     int sidx = resp->game_slot_idx;
  89 │     if (sidx < 0 || sidx >= CARO_MAX_GAMES) {
  90 │         return;
  91 │     }
  92 │     game_slot_t *slot = &srv->games[sidx];
  93 │     if (!slot->active || !slot->pending_create) {
  94 │         return;
  95 │     }

// L97–103 · Xác minh cả hai phiên vẫn còn đúng người trước khi dùng ID DB.
  97 │     int px = slot->player_x_idx;
  98 │     int po = slot->player_o_idx;
  99 │     bool x_alive = server_client_alive(srv, px, slot->player_x_gen);
 100 │     bool o_alive = server_client_alive(srv, po, slot->player_o_gen);
 102 │     uint32_t gid = resp->game_id;
 103 │     bool failed = resp->status_code != STORAGE_OK || gid == 0;

// L104–115 · Tạo thất bại hoặc một người đã thoát thì nhả slot. Nếu DB đã tạo dòng, yêu cầu
//   hủy với DISCONNECT_PENDING.
 104 │     if (failed || !x_alive || !o_alive) {
 105 │         slot->active = false;
 106 │         slot->pending_create = false;
 107 │         if (srv->active_games_count) srv->active_games_count--;
 109 │         /* Chỉ hủy trong DB nếu đã tạo được ván nhưng một bên vừa rời mạng. */
 110 │         if (!failed) {
 111 │             db_request_t abort_req = {
 112 │                 .type = DB_REQ_ABORT_GAME, .client_idx = -1, .game_id = gid,
 113 │                 .reason = "DISCONNECT_PENDING"
 114 │             };
 115 │             server_queue_db_request(srv, &abort_req);
 116 │         }

// L117–136 · Mỗi người còn kết nối trở về sảnh, nhận lỗi tạo hoặc thông báo ván bị hủy tương
//   ứng.
 117 │         int players[] = {px, po};
 118 │         bool alive[] = {x_alive, o_alive};
 119 │         for (int i = 0; i < 2; i++) {
 120 │             if (!alive[i]) continue;
 121 │             int idx = players[i];
 122 │             srv->clients[idx].state = STATE_IN_LOBBY;
 123 │             srv->clients[idx].current_game_id = 0;
 124 │             if (failed) {
 125 │                 server_send_err(srv, idx, ERR_DATABASE, "Failed to create game in database");
 126 │             } else {
 127 │                 char payload[96];
 128 │                 snprintf(payload, sizeof(payload), "GAME_OVER\t%u\tABORTED\tNONE\tDISCONNECT\n", gid);
 129 │                 server_send_payload_str(srv, idx, payload);
 130 │             }
 131 │         }
 132 │         server_broadcast_online_list(srv);
 133 │         return;
 134 │     }
 136 │     /* Both alive and DB COMMIT succeeded: initialize game & emit GAME_START */

// L137–146 · Khi đủ điều kiện, khởi tạo bàn, chép tên X và O, hạ cờ chờ.
 137 │     client_conn_t *cX = &srv->clients[px];
 138 │     client_conn_t *cO = &srv->clients[po];
 139 │     game_init(&slot->game, gid, cX->fd, cO->fd, cX->user_id, cO->user_id);
 140 │     strncpy(slot->game.player_x_name, cX->username, sizeof(slot->game.player_x_name) - 1);
 141 │     slot->game.player_x_name[sizeof(slot->game.player_x_name) - 1] = '\0';
 142 │     strncpy(slot->game.player_o_name, cO->username, sizeof(slot->game.player_o_name) - 1);
 143 │     slot->game.player_o_name[sizeof(slot->game.player_o_name) - 1] = '\0';
 144 │     slot->pending_create = false;
 145 │     slot->pending_disconnect_idx = -1;
 146 │     slot->pending_resign_idx = -1;

// L148–157 · Gắn cùng game_id vào hai phiên. Hai khung GAME_START khác quân và tên đối thủ.
 148 │     cX->state = STATE_IN_GAME;
 149 │     cX->current_game_id = gid;
 150 │     cO->state = STATE_IN_GAME;
 151 │     cO->current_game_id = gid;
 153 │     char start_payload[PROTO_MAX_PAYLOAD_SIZE];
 154 │     snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tX\t%s\n", gid, cO->username);
 155 │     server_send_payload_str(srv, px, start_payload);
 156 │     snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tO\t%s\n", gid, cX->username);
 157 │     server_send_payload_str(srv, po, start_payload);
 159 │     clock_start(srv, slot);

// L160–163 · Khởi tạo nhật ký, ghi log server và thông báo lại danh sách.
 160 │     game_log_init(gid, cX->username, cX->user_id, cO->username, cO->user_id);
 161 │     server_log_event(stdout, "GAME", "start game=%u px=%s(client=%d) po=%s(client=%d)",
 162 │                      gid, cX->username, px, cO->username, po);
 163 │     server_broadcast_online_list(srv);
 164 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m22" name="caro-m22"></a>

### M22. Từ MOVE đến hai khung xác nhận

[`src/server/game/match_move.c`](../src/server/game/match_move.c) · 2 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/game/match_move.c</summary>

```c
   1 │ /* MOVE: kiểm tra lượt và ô → đợi SQLite → cập nhật bàn cờ và báo cho hai bên. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M22.1 · `game_manager_handle_move()`

[`src/server/game/match_move.c:6–84`](../src/server/game/match_move.c#L6-L84) · Kiểm tra danh tính người gửi qua idx. Dữ liệu trên mạng không tự quyết định người chơi là X hay O.

<details>
<summary>Đọc mã và giải thích dòng 6–84</summary>

```c
   5 │ /* Kiểm tra người chơi, lượt, số thứ tự và ô cờ trước khi yêu cầu lưu. */
// L6–10 · Kiểm tra danh tính người gửi qua idx. Dữ liệu trên mạng không tự quyết định người
//   chơi là X hay O.
   6 │ int game_manager_handle_move(server_t *srv, int idx, uint32_t game_id, uint32_t seq, int row, int col) {
   7 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
   8 │     client_conn_t *c = &srv->clients[idx];
  10 │     /* Step 1: Session state validation */

// L11–12 · Cần ở trong đúng ván khác 0, nếu không nhận lỗi 400.
  11 │     if (c->state != STATE_IN_GAME || c->current_game_id != game_id || game_id == 0) {
  12 │         return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Not currently in this game");
  13 │     }

// L15–18 · Tìm đúng slot và loại trạng thái tạo dở, kết thúc hoặc đang chốt.
  15 │     game_slot_t *slot = server_find_game(srv, game_id);
  16 │     if (!slot || !slot->active || slot->pending_create || slot->settled ||
  17 │         slot->pending_settle || slot->game.status != GAME_STATUS_IN_PROGRESS) {
  18 │         return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Game not found or finished");
  19 │     }

// L21–22 · Đang phân xử mất kết nối thì đóng băng nước đi.
  21 │     if (slot->pending_disconnect_idx >= 0)
  22 │         return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Opponent disconnected, awaiting result");

// L24–31 · Không xếp nước thứ hai khi nước trước còn chờ ghi. Trả 501 cho trạng thái này.
  24 │     if (slot->pending_move) {
  25 │         return server_send_err_ref(srv, idx, game_id, ERR_DATABASE, "Previous move pending DB commit");
  26 │     }
  28 │     int64_t now = server_current_time_ms();
  29 │     if (clock_expired(srv, slot, now)) return 0;
  31 │     /* Step 2: Game membership check */

// L32–38 · So cả slot và generation của từng người. Client mới tái sử dụng số slot cũ không
//   thể trở thành người chơi cũ.
  32 │     bool is_x = (slot->player_x_idx == idx && slot->player_x_gen == c->generation);
  33 │     bool is_o = (slot->player_o_idx == idx && slot->player_o_gen == c->generation);
  34 │     if (!is_x && !is_o) {
  35 │         return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Player not assigned to this match");
  36 │     }
  38 │     /* Step 3: Turn validation */

// L39–44 · Suy quân từ phiên rồi kiểm lượt. Sai lượt nhận 401 trước khi xét seq.
  39 │     caro_cell_t mover_stone = is_x ? CELL_X : CELL_O;
  40 │     if (slot->game.current_turn != mover_stone) {
  41 │         return server_send_err_ref(srv, idx, game_id, ERR_NOT_YOUR_TURN, "Not your turn");
  42 │     }
  44 │     /* Step 4: Sequence validation */

// L45–49 · So với số thứ tự duy nhất của ván, sai nhận 403.
  45 │     if (seq != slot->game.expected_seq) {
  46 │         return server_send_err_ref(srv, idx, game_id, ERR_SEQ_MISMATCH, "Sequence number mismatch");
  47 │     }
  49 │     /* Step 5: Coordinate bounds validation [0..14] */

// L50–54 · Kiểm tra biên trước khi truy cập mảng. Parser cũng đã kiểm tra biên ở tầng trước.
  50 │     if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
  51 │         return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Coordinates out of bounds");
  52 │     }
  54 │     /* Step 6: Empty cell validation */

// L55–59 · Ô đã có quân trả 402. Cho tới đây chưa có thay đổi bàn cờ.
  55 │     if (slot->game.board[row][col] != CELL_EMPTY) {
  56 │         return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Cell is already occupied");
  57 │     }
  59 │     /* Chưa đổi lượt ở bước này: nếu ghi lỗi, người chơi được thử lại. */

// L60–63 · Đặt cờ đang chờ, lưu người đánh và quân. Đây là thông tin dùng lại sau khi DB trả
//   lời.
  60 │     slot->pending_move = true;
  61 │     slot->pending_move_idx = idx;
  62 │     slot->pending_move_gen = c->generation;
  63 │     slot->pending_move_stone = mover_stone;

// L65–69 · Tạo bản sao yêu cầu. game_id cũng đóng vai trò tham chiếu khi báo lỗi.
  65 │     db_request_t req;
  66 │     memset(&req, 0, sizeof(req));
  67 │     req.req_id = game_id;
  68 │     req.client_idx = idx;
  69 │     req.generation = c->generation;

// L70–76 · DB_REQ_RECORD_MOVE chuyển mã ván, số nước, ID tài khoản, quân và tọa độ cho
//   worker.
  70 │     req.type = DB_REQ_RECORD_MOVE;
  71 │     req.game_id = game_id;
  72 │     req.seq = seq;
  73 │     req.move_user_id = c->user_id;
  74 │     snprintf(req.stone, sizeof(req.stone), "%s", is_x ? "X" : "O");
  75 │     req.row = row;
  76 │     req.col = col;

// L78–83 · Xếp việc thất bại thì hạ cờ pending_move. Thành công chỉ mới hoàn thành bước yêu
//   cầu lưu.
  78 │     if (server_queue_db_request(srv, &req) != 0) {
  79 │         slot->pending_move = false;
  80 │         return -1;
  81 │     }
  82 │     clock_pause(srv, slot, now);
  83 │     return 0;
  84 │ }
```

</details>

#### M22.2 · `move_recorded()`

[`src/server/game/match_move.c:87–152`](../src/server/game/match_move.c#L87-L152) · Luồng chính nhận kết quả sau khi worker chạy SQL. Bỏ qua nếu ván không còn hiệu lực.

<details>
<summary>Đọc mã và giải thích dòng 87–152</summary>

```c
  86 │ /* Chỉ đặt quân và báo cho hai bên khi SQLite đã lưu nước đi thành công. */
// L87–90 · Luồng chính nhận kết quả sau khi worker chạy SQL. Bỏ qua nếu ván không còn hiệu
//   lực.
  87 │ void move_recorded(server_t *srv, const db_response_t *resp) {
  88 │     game_slot_t *slot = server_find_game(srv, resp->game_id);
  89 │     if (!slot || !slot->active) {
  90 │         return;
  91 │     }

// L92–98 · Hạ cờ chờ, lấy lại người vừa đi và xác định đối thủ kèm thế hệ.
  92 │     slot->pending_move = false;
  94 │     int mover_idx = slot->pending_move_idx;
  95 │     uint32_t mover_gen = slot->pending_move_gen;
  96 │     bool is_x = (slot->pending_move_stone == CELL_X);
  97 │     int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
  98 │     uint32_t opp_gen = is_x ? slot->player_o_gen : slot->player_x_gen;

// L100–107 · DB từ chối thì chỉ báo 501 cho phiên còn đúng. Bàn, lượt và seq được giữ nguyên.
 100 │     if (resp->status_code != STORAGE_OK) {
 101 │         /* DB write failed: do NOT mutate board/turn/seq */
 102 │         if (server_client_alive(srv, mover_idx, mover_gen)) {
 103 │             server_send_err_ref(srv, mover_idx, resp->game_id, ERR_DATABASE,
 104 │                                 "Database error recording move");
 105 │         }
 106 │     } else {
 107 │         /* DB COMMIT succeeded: apply move, emit ACK/BROADCAST, log, check win/draw */

// L108 · Chỉ ở nhánh SQLite thành công mới gọi luật cờ để đặt quân, tăng seq và kiểm tra
//   thắng.
 108 │         game_make_move(&slot->game, slot->pending_move_stone, resp->row, resp->col);

// L110–114 · Tạo MOVE_ACK mang tọa độ thực tế cho chính người vừa đánh, nếu phiên vẫn còn.
 110 │         char payload[PROTO_MAX_PAYLOAD_SIZE];
 111 │         if (server_client_alive(srv, mover_idx, mover_gen)) {
 112 │             snprintf(payload, sizeof(payload), "MOVE_ACK\t%u\t%u\t%d\t%d\n",
 113 │                      resp->game_id, resp->seq, resp->row, resp->col);
 114 │             server_send_payload_str(srv, mover_idx, payload);
 115 │         }

// L116–119 · Tạo MOVE_BROADCAST cho một đối thủ. Hai khung cùng seq, mỗi người nhận một
//   khung.
 116 │         if (server_client_alive(srv, opp_idx, opp_gen)) {
 117 │             snprintf(payload, sizeof(payload), "MOVE_BROADCAST\t%u\t%u\t%d\t%d\n",
 118 │                      resp->game_id, resp->seq, resp->row, resp->col);
 119 │             server_send_payload_str(srv, opp_idx, payload);
 120 │         }

// L122–135 · Ghi thêm nhật ký văn bản theo ID và tên lưu trong ván.
 122 │         const char *mover_name = is_x ? slot->game.player_x_name : slot->game.player_o_name;
 123 │         uint32_t mover_uid = is_x ? slot->game.player_x_id : slot->game.player_o_id;
 124 │         game_log_move(resp->game_id, resp->seq, is_x ? "X" : "O",
 125 │                       mover_uid, mover_name, resp->row, resp->col);
 126 │     }
 128 │     /* Trừ thời gian suy nghĩ, loại thời gian chờ SQLite và xử lý ngắt kết nối. */
 129 │     if (slot->game.status == GAME_STATUS_IN_PROGRESS && !slot->pending_settle &&
 130 │         slot->pending_disconnect_idx < 0 && slot->pending_resign_idx < 0) {
 131 │         clock_resume(srv, slot);
 132 │     }
 134 │     /* A committed winning move takes precedence. The event loop checks
 135 │        any pending disconnect after the worker has finished this move. */

// L136–140 · Nếu có yêu cầu đầu hàng đang chờ và nước này chưa kết thúc ván thì xử lý đầu
//   hàng.
 136 │     if (slot->pending_resign_idx >= 0 && slot->game.status != GAME_STATUS_FINISHED) {
 137 │         int res_idx = slot->pending_resign_idx;
 138 │         slot->pending_resign_idx = -1;
 139 │         int win_idx = (res_idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
 140 │         game_manager_conclude(srv, resp->game_id, "RESIGN", "RESIGNATION", win_idx, res_idx, false);

// L141–149 · Nước kết thúc hợp lệ được phân thành X thắng, O thắng hoặc hòa đầy bàn, rồi yêu
//   cầu giao dịch chốt điểm.
 141 │     } else if (resp->status_code == STORAGE_OK && slot->game.status == GAME_STATUS_FINISHED) {
 142 │         if (slot->game.result == GAME_RESULT_X_WON) {
 143 │             game_manager_conclude(srv, resp->game_id, "WIN", "FIVE_IN_A_ROW",
 144 │                                   slot->player_x_idx, slot->player_o_idx, false);
 145 │         } else if (slot->game.result == GAME_RESULT_O_WON) {
 146 │             game_manager_conclude(srv, resp->game_id, "WIN", "FIVE_IN_A_ROW",
 147 │                                   slot->player_o_idx, slot->player_x_idx, false);
 148 │         } else if (slot->game.result == GAME_RESULT_DRAW) {
 149 │             game_manager_conclude(srv, resp->game_id, "DRAW", "BOARD_FULL", -1, -1, true);
 150 │         }
 151 │     }
 152 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m23" name="caro-m23"></a>

### M23. Luật bàn cờ tách khỏi socket

[`src/server/game/game.c`](../src/server/game/game.c) · 7 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/game/game.c</summary>

```c
   1 │ #include <string.h>
   2 │ #include "game.h"
```

</details>

#### M23.1 · `game_reset_board()`

[`src/server/game/game.c:5–12`](../src/server/game/game.c#L5-L12) · Hai vòng lặp đặt cả 225 ô thành CELL_EMPTY.

<details>
<summary>Đọc mã và giải thích dòng 5–12</summary>

```c
// L5–9 · Hai vòng lặp đặt cả 225 ô thành CELL_EMPTY.
   4 │ /* Đặt tất cả các ô trên bàn về trạng thái trống. */
   5 │ void game_reset_board(game_t *game) {
   6 │     if (!game) return;
   7 │     for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
   8 │         for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
   9 │             game->board[r][c] = CELL_EMPTY;
  10 │         }
  11 │     }
  12 │ }
```

</details>

#### M23.2 · `game_init()`

[`src/server/game/game.c:15–37`](../src/server/game/game.c#L15-L37) · Khởi tạo ván với mã, hai descriptor và hai ID tài khoản. Reset vùng nhớ và đánh dấu đang chơi.

<details>
<summary>Đọc mã và giải thích dòng 15–37</summary>

```c
// L15–23 · Khởi tạo ván với mã, hai descriptor và hai ID tài khoản. Reset vùng nhớ và đánh
//   dấu đang chơi.
  14 │ /* Khởi tạo bàn, gắn hai người chơi và cho X đi trước. */
  15 │ void game_init(game_t *game, uint32_t game_id,
  16 │                int player_x_fd, int player_o_fd,
  17 │                uint32_t player_x_id, uint32_t player_o_id) {
  18 │     if (!game) return;
  19 │     memset(game, 0, sizeof(*game));
  21 │     game->game_id = game_id;
  22 │     game->status = GAME_STATUS_IN_PROGRESS;
  23 │     game->result = GAME_RESULT_NONE;

// L25–36 · Lưu hai người, đặt lượt X, số nước 0, seq dự kiến 1, tọa độ trước đó −1 rồi dọn
//   bàn.
  25 │     game->player_x_fd = player_x_fd;
  26 │     game->player_o_fd = player_o_fd;
  27 │     game->player_x_id = player_x_id;
  28 │     game->player_o_id = player_o_id;
  30 │     game->current_turn = CELL_X;
  31 │     game->move_count = 0;
  32 │     game->expected_seq = 1;
  33 │     game->last_row = -1;
  34 │     game->last_col = -1;
  36 │     game_reset_board(game);
  37 │ }
```

</details>

#### M23.3 · `game_is_valid_move()`

[`src/server/game/game.c:40–46`](../src/server/game/game.c#L40-L46) · Chỉ chấp nhận nước trong ván còn chơi, tọa độ hợp lệ và ô trống. Luật lượt do hàm gọi kiểm tra.

<details>
<summary>Đọc mã và giải thích dòng 40–46</summary>

```c
// L40–45 · Chỉ chấp nhận nước trong ván còn chơi, tọa độ hợp lệ và ô trống. Luật lượt do hàm
//   gọi kiểm tra.
  39 │ /* Kiểm tra ván còn diễn ra và ô được chọn nằm trong bàn, chưa có quân. */
  40 │ bool game_is_valid_move(const game_t *game, int row, int col) {
  41 │     if (!game) return false;
  42 │     if (game->status != GAME_STATUS_IN_PROGRESS) return false;
  43 │     if (row < 0 || row >= CARO_BOARD_SIZE) return false;
  44 │     if (col < 0 || col >= CARO_BOARD_SIZE) return false;
  45 │     return (game->board[row][col] == CELL_EMPTY);
  46 │ }
```

</details>

#### M23.4 · `game_get_cell()`

[`src/server/game/game.c:49–55`](../src/server/game/game.c#L49-L55) · Đọc ô an toàn. Ngoài biên cũng trả CELL_EMPTY nên không dùng hàm này một mình để xác thực nước.

<details>
<summary>Đọc mã và giải thích dòng 49–55</summary>

```c
// L49–54 · Đọc ô an toàn. Ngoài biên cũng trả CELL_EMPTY nên không dùng hàm này một mình để
//   xác thực nước.
  48 │ /* Đọc quân tại một ô và trả ô trống nếu tọa độ ngoài bàn. */
  49 │ caro_cell_t game_get_cell(const game_t *game, int row, int col) {
  50 │     if (!game) return CELL_EMPTY;
  51 │     if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
  52 │         return CELL_EMPTY;
  53 │     }
  54 │     return game->board[row][col];
  55 │ }
```

</details>

#### M23.5 · `game_check_win()`

[`src/server/game/game.c:58–107`](../src/server/game/game.c#L58-L107) · Kiểm thắng qua ô vừa đặt. Từ chối ô ngoài bàn hoặc không có quân.

<details>
<summary>Đọc mã và giải thích dòng 58–107</summary>

```c
// L58–67 · Kiểm thắng qua ô vừa đặt. Từ chối ô ngoài bàn hoặc không có quân.
  57 │ /* Đếm quân liên tiếp theo bốn hướng qua ô vừa đánh để xét thắng. */
  58 │ bool game_check_win(const game_t *game, int row, int col) {
  59 │     if (!game) return false;
  60 │     if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
  61 │         return false;
  62 │     }
  64 │     caro_cell_t target = game->board[row][col];
  65 │     if (target == CELL_EMPTY) return false;
  67 │     /* 4 directions: {dr, dc} */

// L68–73 · Bốn vectơ biểu diễn ngang, dọc và hai đường chéo. Hai chiều của một đường dùng
//   chung bộ đếm.
  68 │     static const int dirs[4][2] = {
  69 │         { 0,  1 }, /* Horizontal (-) */
  70 │         { 1,  0 }, /* Vertical (|) */
  71 │         { 1,  1 }, /* Main diagonal (\) */
  72 │         { -1, 1 }  /* Anti-diagonal (/) */
  73 │     };

// L75–80 · Mỗi hướng bắt đầu bằng 1 cho chính quân vừa đặt.
  75 │     for (int d = 0; d < 4; ++d) {
  76 │         int dr = dirs[d][0];
  77 │         int dc = dirs[d][1];
  78 │         int count = 1; /* Count current placed piece */
  80 │         /* Count forward */

// L81–90 · Đi theo hướng dương tới khi ra biên hoặc gặp ô không cùng quân.
  81 │         int r = row + dr;
  82 │         int c = col + dc;
  83 │         while (r >= 0 && r < CARO_BOARD_SIZE && c >= 0 && c < CARO_BOARD_SIZE &&
  84 │                game->board[r][c] == target) {
  85 │             count++;
  86 │             r += dr;
  87 │             c += dc;
  88 │         }
  90 │         /* Count backward */

// L91–100 · Đổi dấu cả hai thành phần, tiếp tục cộng các quân phía đối diện.
  91 │         r = row - dr;
  92 │         c = col - dc;
  93 │         while (r >= 0 && r < CARO_BOARD_SIZE && c >= 0 && c < CARO_BOARD_SIZE &&
  94 │                game->board[r][c] == target) {
  95 │             count++;
  96 │             r -= dr;
  97 │             c -= dc;
  98 │         }
 100 │         /* Win condition: >= 5 consecutive pieces */

// L101–106 · Từ năm quân trở lên là thắng, kể cả sáu. Không xét điều kiện bị chặn hai đầu.
 101 │         if (count >= CARO_WIN_STREAK) {
 102 │             return true;
 103 │         }
 104 │     }
 106 │     return false;
 107 │ }
```

</details>

#### M23.6 · `game_is_board_full()`

[`src/server/game/game.c:110–120`](../src/server/game/game.c#L110-L120) · Duyệt tới ô trống đầu tiên thì kết luận còn chỗ. Duyệt hết mới báo đầy.

<details>
<summary>Đọc mã và giải thích dòng 110–120</summary>

```c
// L110–119 · Duyệt tới ô trống đầu tiên thì kết luận còn chỗ. Duyệt hết mới báo đầy.
 109 │ /* Kiểm tra bàn cờ đã hết ô trống chưa. */
 110 │ bool game_is_board_full(const game_t *game) {
 111 │     if (!game) return false;
 112 │     for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
 113 │         for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
 114 │             if (game->board[r][c] == CELL_EMPTY) {
 115 │                 return false;
 116 │             }
 117 │         }
 118 │     }
 119 │     return true;
 120 │ }
```

</details>

#### M23.7 · `game_make_move()`

[`src/server/game/game.c:123–149`](../src/server/game/game.c#L123-L149) · Kiểm tra đúng người đến lượt và ô hợp lệ trước khi cập nhật.

<details>
<summary>Đọc mã và giải thích dòng 123–149</summary>

```c
// L123–126 · Kiểm tra đúng người đến lượt và ô hợp lệ trước khi cập nhật.
 122 │ /* Đặt quân đúng lượt, xét thắng hoặc hòa rồi đổi lượt nếu ván còn tiếp. */
 123 │ bool game_make_move(game_t *game, caro_cell_t player, int row, int col) {
 124 │     if (!game) return false;
 125 │     if (player != game->current_turn) return false;
 126 │     if (!game_is_valid_move(game, row, col)) return false;

// L128–132 · Ghi quân, nhớ vị trí, tăng số nước và seq chờ tiếp theo.
 128 │     game->board[row][col] = player;
 129 │     game->last_row = row;
 130 │     game->last_col = col;
 131 │     game->move_count++;
 132 │     game->expected_seq++;

// L134–137 · Kiểm tra thắng trước khi xét hòa, kể cả khi đánh ô cuối cùng.
 134 │     if (game_check_win(game, row, col)) {
 135 │         game->status = GAME_STATUS_FINISHED;
 136 │         game->result = (player == CELL_X) ? GAME_RESULT_X_WON : GAME_RESULT_O_WON;
 137 │         return true;
 138 │     }

// L140–148 · Bàn kín mà chưa thắng thì hòa. Chỉ đổi lượt khi ván vẫn tiếp diễn.
 140 │     if (game_is_board_full(game)) {
 141 │         game->status = GAME_STATUS_FINISHED;
 142 │         game->result = GAME_RESULT_DRAW;
 143 │         return true;
 144 │     }
 146 │     /* Switch turn */
 147 │     game->current_turn = (player == CELL_X) ? CELL_O : CELL_X;
 148 │     return true;
 149 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m24" name="caro-m24"></a>

### M24. Kết thúc, mất kết nối và thông báo điểm

[`src/server/game/match_end.c`](../src/server/game/match_end.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/game/match_end.c</summary>

```c
   1 │ /* Chốt ván đúng một lần; trả người chơi về sảnh sau khi lưu kết quả. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
```

</details>

#### M24.1 · `game_manager_conclude()`

[`src/server/game/match_end.c:6–75`](../src/server/game/match_end.c#L6-L75) · Chuẩn bị một giao dịch kết thúc ván. Kiểm tra mã và tra lại slot hoạt động.

<details>
<summary>Đọc mã và giải thích dòng 6–75</summary>

```c
   5 │ /* Chuẩn bị kết quả ván và yêu cầu SQLite chốt điểm một lần. */
// L6–13 · Chuẩn bị một giao dịch kết thúc ván. Kiểm tra mã và tra lại slot hoạt động.
   6 │ int game_manager_conclude(server_t *srv, uint32_t game_id, const char *outcome,
   7 │                           const char *reason, int winner_idx, int loser_idx, bool is_draw) {
   8 │     if (!srv || game_id == 0) return -1;
  10 │     game_slot_t *slot = server_find_game(srv, game_id);
  11 │     if (!slot) return -1;
  13 │     /* 1. Idempotency guard: ensure conclusion executes exactly once per match */

// L14–19 · Đã chốt hoặc đang chờ chốt thì không tạo thêm công việc.
  14 │     if (slot->settled || slot->pending_settle) {
  15 │         printf("[*] Game %u already settled or pending commit (idempotent no-op)\n", game_id);
  16 │         return 0;
  17 │     }
  19 │     /* 2. Resolve winner and loser IDs and names */

// L20–33 · Mặc định chưa có người thắng. Khi có thắng thua, ưu tiên thông tin trong ván kể cả
//   khi socket đã rời.
  20 │     uint32_t winner_uid = 0;
  21 │     uint32_t loser_uid = 0;
  22 │     const char *winner_name = "NONE";
  24 │     if (!is_draw) {
  25 │         if (winner_idx == slot->player_x_idx) {
  26 │             winner_uid = slot->game.player_x_id;
  27 │             winner_name = slot->game.player_x_name;
  28 │         } else if (winner_idx == slot->player_o_idx) {
  29 │             winner_uid = slot->game.player_o_id;
  30 │             winner_name = slot->game.player_o_name;
  31 │         } else if (winner_idx >= 0 && winner_idx < SERVER_MAX_CLIENTS) {
  32 │             winner_uid = srv->clients[winner_idx].user_id;
  33 │             winner_name = srv->clients[winner_idx].username;
  34 │         }

// L36–47 · Tìm ID người thua từ hai người tham gia. Trường hợp thiếu chỉ số thì suy từ người
//   thắng.
  36 │         if (loser_idx == slot->player_x_idx) {
  37 │             loser_uid = slot->game.player_x_id;
  38 │         } else if (loser_idx == slot->player_o_idx) {
  39 │             loser_uid = slot->game.player_o_id;
  40 │         } else if (winner_uid == slot->game.player_x_id) {
  41 │             loser_uid = slot->game.player_o_id;
  42 │         } else {
  43 │             loser_uid = slot->game.player_x_id;
  44 │         }
  45 │     }
  47 │     /* Authenticated DB-backed match: defer GAME_OVER & LOBBY until DB COMMIT */

// L48–53 · Giữ cờ chờ chốt, kết quả, nguyên nhân và tên để tạo GAME_OVER sau này.
  48 │     slot->pending_settle = true;
  49 │     slot->pending_winner_uid = winner_uid;
  50 │     snprintf(slot->pending_outcome, sizeof(slot->pending_outcome), "%s", outcome ? outcome : "UNKNOWN");
  51 │     snprintf(slot->pending_reason, sizeof(slot->pending_reason), "%s", reason ? reason : "UNKNOWN");
  52 │     snprintf(slot->pending_winner_name, sizeof(slot->pending_winner_name), "%s",
  53 │              winner_name ? winner_name : "NONE");

// L55–63 · Gói thông tin định tuyến và hai ID người chơi vào yêu cầu chốt.
  55 │     db_request_t req;
  56 │     memset(&req, 0, sizeof(req));
  57 │     req.req_id = game_id;
  58 │     req.type = DB_REQ_SETTLE_GAME;
  59 │     req.client_idx = (winner_idx >= 0) ? winner_idx : -1;
  60 │     req.generation = (winner_idx >= 0 && winner_idx < SERVER_MAX_CLIENTS) ? srv->clients[winner_idx].generation : 0;
  61 │     req.game_id = game_id;
  62 │     req.player_x_id = slot->game.player_x_id;
  63 │     req.player_o_id = slot->game.player_o_id;

// L64–68 · Hòa thì ID thắng và thua để 0. Sao chép mô tả trước khi chuyển worker.
  64 │     req.winner_id = is_draw ? 0 : winner_uid;
  65 │     req.loser_id = is_draw ? 0 : loser_uid;
  66 │     req.is_draw = is_draw;
  67 │     snprintf(req.outcome, sizeof(req.outcome), "%s", outcome ? outcome : "");
  68 │     snprintf(req.reason, sizeof(req.reason), "%s", reason ? reason : "");

// L70–74 · Không xếp được việc thì hạ cờ chờ, trả lỗi.
  70 │     if (server_queue_db_request(srv, &req) != 0) {
  71 │         slot->pending_settle = false;
  72 │         return -1;
  73 │     }
  74 │     return 0;
  75 │ }
```

</details>

#### M24.2 · `game_manager_handle_disconnect()`

[`src/server/game/match_end.c:78–98`](../src/server/game/match_end.c#L78-L98) · Nhận chỉ số phiên vừa rời trước khi trường current_game_id bị xóa. Bỏ qua trận đã hoặc đang chốt.

<details>
<summary>Đọc mã và giải thích dòng 78–98</summary>

```c
  77 │ /* Ghi nhận người rời ván và kiểm tra cả hai có rời trong ba giây không. */
// L78–85 · Nhận chỉ số phiên vừa rời trước khi trường current_game_id bị xóa. Bỏ qua trận đã
//   hoặc đang chốt.
  78 │ void game_manager_handle_disconnect(server_t *srv, int disconnected_idx) {
  79 │     if (!srv || disconnected_idx < 0 || disconnected_idx >= SERVER_MAX_CLIENTS) return;
  80 │     client_conn_t *c = &srv->clients[disconnected_idx];
  81 │     if (c->current_game_id == 0) return;
  83 │     uint32_t gid = c->current_game_id;
  84 │     game_slot_t *slot = server_find_game(srv, gid);
  85 │     if (!slot || slot->settled || slot->pending_settle) return;

// L87–91 · Lần rời đầu lưu slot và hạn now + 3000 ms.
  87 │     int64_t now = server_current_time_ms();
  88 │     if (clock_expired(srv, slot, now)) return;
  89 │     if (slot->pending_disconnect_idx < 0) {
  90 │         slot->pending_disconnect_idx = disconnected_idx;
  91 │         slot->disconnect_deadline_ms = now + 3000;
  92 │         /* Đang ghi MOVE thì đồng hồ đã dừng, tránh trừ thời gian lần thứ hai. */
  93 │         if (!slot->pending_move) clock_pause(srv, slot, now);

// L94–96 · Người còn lại cũng rời trong hạn thì bật both_disconnected. Không có bước gắn lại
//   phiên mới vào bàn cũ.
  94 │     } else if (slot->pending_disconnect_idx != disconnected_idx &&
  95 │                now <= slot->disconnect_deadline_ms) {
  96 │         slot->both_disconnected = true;
  97 │     }
  98 │ }
```

</details>

#### M24.3 · `game_check_disconnects()`

[`src/server/game/match_end.c:101–125`](../src/server/game/match_end.c#L101-L125) · Quét các slot sau khixử lý xong sự kiện mạng của lượt hiện tại.

<details>
<summary>Đọc mã và giải thích dòng 101–125</summary>

```c
 100 │ /* Hủy ván nếu cả hai rời đúng hạn hoặc xử thắng cho người còn lại. */
// L101–104 · Quét các slot sau khixử lý xong sự kiện mạng của lượt hiện tại.
 101 │ void game_check_disconnects(server_t *srv) {
 102 │     int64_t now = server_current_time_ms();
 103 │     for (int i = 0; i < CARO_MAX_GAMES; ++i) {
 104 │         game_slot_t *slot = &srv->games[i];

// L105–108 · Đợi xong các thao tác đang chạy. Không can thiệp vào ván chưa có ngắt kết nối.
 105 │         if (!slot->active || slot->pending_create || slot->pending_move ||
 106 │             slot->pending_settle || slot->settled || slot->pending_disconnect_idx < 0)
 107 │             continue;
 108 │         uint32_t gid = slot->game.game_id;

// L109–113 · Cả hai đã rời đúng hạn thì yêu cầu hủy không tính điểm. Có thể gửi yêu cầu ngay
//   khi đủ điều kiện.
 109 │         if (slot->both_disconnected) {
 110 │             db_request_t req = {
 111 │                 .type = DB_REQ_ABORT_GAME, .game_id = gid, .client_idx = -1,
 112 │                 .reason = "BOTH_DISCONNECTED"
 113 │             };

// L114–118 · Chuẩn bị ABORTED, không người thắng. Chỉ đánh dấu pending_settle khi xếp thành
//   công.
 114 │             snprintf(slot->pending_outcome, sizeof(slot->pending_outcome), "ABORTED");
 115 │             snprintf(slot->pending_reason, sizeof(slot->pending_reason), "%s", req.reason);
 116 │             snprintf(slot->pending_winner_name, sizeof(slot->pending_winner_name), "NONE");
 117 │             slot->pending_winner_uid = 0;
 118 │             slot->pending_settle = server_queue_db_request(srv, &req) == 0;

// L119–122 · Nếu chỉ một người rời và đã hết hạn thì người kia thắng với nguyên nhân
//   DISCONNECT.
 119 │         } else if (now >= slot->disconnect_deadline_ms) {
 120 │             int loser = slot->pending_disconnect_idx;
 121 │             int winner = loser == slot->player_x_idx ? slot->player_o_idx : slot->player_x_idx;
 122 │             game_manager_conclude(srv, gid, "DISCONNECT", "DISCONNECT", winner, loser, false);
 123 │         }
 124 │     }
 125 │ }
```

</details>

#### M24.4 · `server_send_stats_update()`

[`src/server/game/match_end.c:128–139`](../src/server/game/match_end.c#L128-L139) · Tạo STATS_UPDATE theo ID tài khoản. Chuyển số thống kê không âm sang kiểu dùng trên dây.

<details>
<summary>Đọc mã và giải thích dòng 128–139</summary>

```c
 127 │ /* Gửi điểm và thành tích mới cho người chơi. */
// L128–137 · Tạo STATS_UPDATE theo ID tài khoản. Chuyển số thống kê không âm sang kiểu dùng
//   trên dây.
 128 │ static void server_send_stats_update(server_t *srv, int idx, uint32_t user_id,
 129 │                                      int points, int wins, int draws, int losses) {
 130 │     if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || user_id == 0) return;
 131 │     char payload[PROTO_MAX_PAYLOAD_SIZE];
 132 │     if (protocol_create_stats_update(user_id, (uint32_t)(points > 0 ? points : 0),
 133 │                                      (uint32_t)(wins > 0 ? wins : 0),
 134 │                                      (uint32_t)(draws > 0 ? draws : 0),
 135 │                                      (uint32_t)(losses > 0 ? losses : 0),
 136 │                                      payload, sizeof(payload)) == PROTO_OK) {
 137 │         server_send_payload_str(srv, idx, payload);
 138 │     }
 139 │ }
```

</details>

#### M24.5 · `game_settled()`

[`src/server/game/match_end.c:142–213`](../src/server/game/match_end.c#L142-L213) · Khi DB trả về, tìm lại ván và xác minh từng phiên còn sống.

<details>
<summary>Đọc mã và giải thích dòng 142–213</summary>

```c
 141 │ /* Xử lý kết quả chốt ván và đưa các phiên còn kết nối về sảnh. */
// L142–151 · Khi DB trả về, tìm lại ván và xác minh từng phiên còn sống.
 142 │ void game_settled(server_t *srv, const db_response_t *resp) {
 143 │     game_slot_t *slot = server_find_game(srv, resp->game_id);
 144 │     if (!slot || !slot->active) {
 145 │         return;
 146 │     }
 148 │     int px = slot->player_x_idx;
 149 │     int po = slot->player_o_idx;
 150 │     bool x_alive = server_client_alive(srv, px, slot->player_x_gen);
 151 │     bool o_alive = server_client_alive(srv, po, slot->player_o_gen);

// L153–161 · Chốt thất bại hạ cờ và báo lỗi DB cho cả hai bên còn kết nối. Chưa phát
//   GAME_OVER theo đường thành công.
 153 │     if (resp->status_code != STORAGE_OK) {
 154 │         slot->pending_settle = false;
 155 │         if (x_alive) {
 156 │             server_send_err_ref(srv, px, resp->game_id, ERR_DATABASE, "Database error settling game");
 157 │         }
 158 │         if (o_alive) {
 159 │             server_send_err_ref(srv, po, resp->game_id, ERR_DATABASE, "Database error settling game");
 160 │         }
 161 │         return;
 162 │     }

// L164–169 · Chốt thành công mới đặt settled, đánh dấu kết thúc và ghi nhật ký.
 164 │     slot->settled = true;
 165 │     slot->pending_settle = false;
 166 │     slot->game.status = GAME_STATUS_FINISHED;
 168 │     game_log_conclude(resp->game_id, slot->pending_outcome, slot->pending_reason,
 169 │                       slot->pending_winner_uid, slot->pending_winner_name, slot->game.move_count);

// L171–176 · Tạo nội dung GAME_OVER một lần từ kết quả, tên người thắng và lý do.
 171 │     char go_payload[256];
 172 │     snprintf(go_payload, sizeof(go_payload), "GAME_OVER\t%u\t%s\t%s\t%s\n",
 173 │              resp->game_id,
 174 │              slot->pending_outcome[0] ? slot->pending_outcome : "UNKNOWN",
 175 │              slot->pending_winner_name[0] ? slot->pending_winner_name : "NONE",
 176 │              slot->pending_reason[0] ? slot->pending_reason : "UNKNOWN");

// L178–189 · Với X còn kết nối, gửi kết quả, thống kê nếu có và lịch sử tự đẩy với req_id 0,
//   sau đó trả về sảnh.
 178 │     if (x_alive) {
 179 │         server_send_payload_str(srv, px, go_payload);
 180 │         if (resp->px_id > 0) {
 181 │             server_send_stats_update(srv, px, resp->px_id, resp->px_points,
 182 │                                      resp->px_wins, resp->px_draws, resp->px_losses);
 183 │         }
 184 │         if (resp->has_game_log) {
 185 │             server_send_game_log_stream(srv, px, 0, &resp->log_summary,
 186 │                                         resp->log_moves, resp->log_move_count);
 187 │         }
 188 │         srv->clients[px].current_game_id = 0;
 189 │         srv->clients[px].state = STATE_IN_LOBBY;
 190 │     }

// L191–202 · Tương tự cho O nhưng dùng thống kê tài khoản O.
 191 │     if (o_alive) {
 192 │         server_send_payload_str(srv, po, go_payload);
 193 │         if (resp->po_id > 0) {
 194 │             server_send_stats_update(srv, po, resp->po_id, resp->po_points,
 195 │                                      resp->po_wins, resp->po_draws, resp->po_losses);
 196 │         }
 197 │         if (resp->has_game_log) {
 198 │             server_send_game_log_stream(srv, po, 0, &resp->log_summary,
 199 │                                         resp->log_moves, resp->log_move_count);
 200 │         }
 201 │         srv->clients[po].current_game_id = 0;
 202 │         srv->clients[po].state = STATE_IN_LOBBY;
 203 │     }

// L205–212 · Nhả slot, giảm bộ đếm ván hoạt động và cập nhật sảnh.
 205 │     slot->active = false;
 206 │     if (srv->active_games_count > 0) {
 207 │         srv->active_games_count--;
 208 │     }
 210 │     server_log_event(stdout, "DB", "settle game=%u outcome=%s reason=%s winner=%s",
 211 │                      resp->game_id, slot->pending_outcome, slot->pending_reason, slot->pending_winner_name);
 212 │     server_broadcast_online_list(srv);
 213 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m25" name="caro-m25"></a>

### M25. Nhật ký văn bản của từng trận

[`src/server/game/match_log.c`](../src/server/game/match_log.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/game/match_log.c</summary>

```c
   1 │ /* Nhật ký dễ đọc trong logs/. Dữ liệu tra cứu chính thức nằm trong SQLite. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   5 │ #if defined(_WIN32)
   6 │ #include <direct.h>
   7 │ #define caro_mkdir(path) _mkdir(path)
   8 │ #else
   9 │ #include <sys/stat.h>
  10 │ #define caro_mkdir(path) mkdir(path, 0755)
  11 │ #endif
```

</details>

#### M25.1 · `open_log()`

[`src/server/game/match_log.c:14–26`](../src/server/game/match_log.c#L14-L26) · Dựng đường dẫn logs/game_&lt;id&gt;.log rồi lấy giờ địa phương và mở theo chế độ bên gọi.

<details>
<summary>Đọc mã và giải thích dòng 14–26</summary>

```c
// L14–25 · Dựng đường dẫn logs/game_<id>.log rồi lấy giờ địa phương và mở theo chế độ bên
//   gọi.
  13 │ /* Mở tệp nhật ký theo mã ván và lấy thời gian hiện tại. */
  14 │ static FILE *open_log(uint32_t game_id, const char *mode, char ts[64]) {
  15 │     char path[128];
  16 │     snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
  17 │     time_t now = time(NULL);
  18 │     struct tm tm_buf;
  19 │ #if defined(_WIN32)
  20 │     localtime_s(&tm_buf, &now);
  21 │ #else
  22 │     localtime_r(&now, &tm_buf);
  23 │ #endif
  24 │     strftime(ts, 64, "%Y-%m-%d %H:%M:%S", &tm_buf);
  25 │     return fopen(path, mode);
  26 │ }
```

</details>

#### M25.2 · `game_log_init()`

[`src/server/game/match_log.c:29–48`](../src/server/game/match_log.c#L29-L48) · Tạo thư mục nếu cần. Mở chế độ ghi mới khi bắt đầu ván.

<details>
<summary>Đọc mã và giải thích dòng 29–48</summary>

```c
// L29–34 · Tạo thư mục nếu cần. Mở chế độ ghi mới khi bắt đầu ván.
  28 │ /* Tạo nhật ký ván mới và ghi thông tin hai người chơi. */
  29 │ int game_log_init(uint32_t game_id, const char *pX_name, uint32_t pX_id,
  30 │                   const char *pO_name, uint32_t pO_id) {
  31 │     caro_mkdir("logs");
  32 │     char ts[64];
  33 │     FILE *f = open_log(game_id, "w", ts);
  34 │     if (!f) return -1;

// L35–47 · Ghi thông tin hai bên, tiêu đề cột và đóng tệp. Đây là bản ghi phục vụ quan sát.
  35 │     fprintf(f, "============================================================\n");
  36 │     fprintf(f, "CARO (GOMOKU 15x15) MATCH LOG\n");
  37 │     fprintf(f, "============================================================\n");
  38 │     fprintf(f, "Match ID   : %u\n", game_id);
  39 │     fprintf(f, "Start Time : %s\n", ts);
  40 │     fprintf(f, "Player X   : %s (ID: %u)\n", pX_name ? pX_name : "Unknown", pX_id);
  41 │     fprintf(f, "Player O   : %s (ID: %u)\n", pO_name ? pO_name : "Unknown", pO_id);
  42 │     fprintf(f, "------------------------------------------------------------\n");
  43 │     fprintf(f, "Seq   Timestamp            Player  Username         Coords\n");
  44 │     fprintf(f, "------------------------------------------------------------\n");
  45 │     fflush(f);
  46 │     fclose(f);
  47 │     return 0;
  48 │ }
```

</details>

#### M25.3 · `game_log_move()`

[`src/server/game/match_log.c:51–62`](../src/server/game/match_log.c#L51-L62) · Mở nối tiếp, ghi một dòng theo seq, giờ, quân, tên và tọa độ. Trường user_id không được in ở đây.

<details>
<summary>Đọc mã và giải thích dòng 51–62</summary>

```c
// L51–61 · Mở nối tiếp, ghi một dòng theo seq, giờ, quân, tên và tọa độ. Trường user_id không
//   được in ở đây.
  50 │ /* Ghi thêm một nước đi vào nhật ký văn bản. */
  51 │ int game_log_move(uint32_t game_id, uint32_t seq, const char *stone,
  52 │                   uint32_t user_id, const char *username, int row, int col) {
  53 │     (void)user_id;
  54 │     char ts[64];
  55 │     FILE *f = open_log(game_id, "a", ts);
  56 │     if (!f) return -1;
  57 │     fprintf(f, "%03u   %s  %-6s  %-16s (%2d, %2d)\n",
  58 │             seq, ts, stone ? stone : "?", username ? username : "Anon", row, col);
  59 │     fflush(f);
  60 │     fclose(f);
  61 │     return 0;
  62 │ }
```

</details>

#### M25.4 · `game_log_conclude()`

[`src/server/game/match_log.c:65–86`](../src/server/game/match_log.c#L65-L86) · Ghi kết quả cuối với nguyên nhân và thời điểm.

<details>
<summary>Đọc mã và giải thích dòng 65–86</summary>

```c
// L65–75 · Ghi kết quả cuối với nguyên nhân và thời điểm.
  64 │ /* Ghi kết quả, lý do và tổng số nước khi ván kết thúc. */
  65 │ int game_log_conclude(uint32_t game_id, const char *outcome, const char *reason,
  66 │                       uint32_t winner_id, const char *winner_name, uint32_t total_moves) {
  67 │     char ts[64];
  68 │     FILE *f = open_log(game_id, "a", ts);
  69 │     if (!f) return -1;
  70 │     fprintf(f, "------------------------------------------------------------\n");
  71 │     fprintf(f, "MATCH CONCLUSION\n");
  72 │     fprintf(f, "------------------------------------------------------------\n");
  73 │     fprintf(f, "End Time   : %s\n", ts);
  74 │     fprintf(f, "Outcome    : %s\n", outcome ? outcome : "UNKNOWN");
  75 │     fprintf(f, "Reason     : %s\n", reason ? reason : "UNKNOWN");

// L76–85 · Có người thắng thì in tên và ID. Trường hợp thiếu ID dùng nhãn mặc định, nên đọc
//   cả outcome để phân biệt hòa với hủy.
  76 │     if (winner_id > 0) {
  77 │         fprintf(f, "Winner     : %s (ID: %u)\n", winner_name ? winner_name : "Unknown", winner_id);
  78 │     } else {
  79 │         fprintf(f, "Winner     : None (Draw)\n");
  80 │     }
  81 │     fprintf(f, "Total Moves: %u\n", total_moves);
  82 │     fprintf(f, "============================================================\n");
  83 │     fflush(f);
  84 │     fclose(f);
  85 │     return 0;
  86 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m26" name="caro-m26"></a>

### M26. Đồng hồ và quan sát tải

[`src/server/diagnostics.c`](../src/server/diagnostics.c) · 7 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/diagnostics.c</summary>

```c
   1 │ /* Thời gian, log sự kiện và số liệu tài nguyên. */
   2 │ #include "server_internal.h"
   3 │ #include <string.h>
   4 │ #include <stdarg.h>
   5 │ #ifndef _WIN32
   6 │ #include <dirent.h>
   7 │ #include <sys/resource.h>
   8 │ #endif
```

</details>

#### M26.1 · `server_current_time_ms()`

[`src/server/diagnostics.c:11–19`](../src/server/diagnostics.c#L11-L19) · Đo khoảng thời gian bằng đồng hồ đơn điệu trên Linux, chuyển giây và nano giây thành mili giây. Windows dùng GetTickCount64.

<details>
<summary>Đọc mã và giải thích dòng 11–19</summary>

```c
// L11–18 · Đo khoảng thời gian bằng đồng hồ đơn điệu trên Linux, chuyển giây và nano giây
//   thành mili giây. Windows dùng GetTickCount64.
  10 │ /* Đọc đồng hồ đơn điệu theo mili giây để kiểm tra thời hạn. */
  11 │ int64_t server_current_time_ms(void) {
  12 │ #if defined(_WIN32)
  13 │     return (int64_t)GetTickCount64();
  14 │ #else
  15 │     struct timespec ts;
  16 │     clock_gettime(CLOCK_MONOTONIC, &ts);
  17 │     return (int64_t)ts.tv_sec * 1000 + (ts.tv_nsec / 1000000);
  18 │ #endif
  19 │ }
```

</details>

#### M26.2 · `server_format_timestamp()`

[`src/server/diagnostics.c:22–42`](../src/server/diagnostics.c#L22-L42) · Tạo thời gian lịch cho log, tách khỏi mốc đo thời lượng.

<details>
<summary>Đọc mã và giải thích dòng 22–42</summary>

```c
// L22–30 · Tạo thời gian lịch cho log, tách khỏi mốc đo thời lượng.
  21 │ /* Định dạng giờ địa phương đến mili giây cho nhật ký. */
  22 │ static void server_format_timestamp(char *buf, size_t len) {
  23 │     if (!buf || len == 0) return;
  24 │ #if defined(_WIN32)
  25 │     SYSTEMTIME st;
  26 │     GetLocalTime(&st);
  27 │     snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u.%03u",
  28 │              st.wYear, st.wMonth, st.wDay,
  29 │              st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
  30 │ #else

// L31–41 · Linux dùng CLOCK_REALTIME và localtime_r để quy đổi, sau đó giới hạn phần mili
//   giây.
  31 │     struct timespec ts;
  32 │     clock_gettime(CLOCK_REALTIME, &ts);
  33 │     struct tm tm_buf;
  34 │     localtime_r(&ts.tv_sec, &tm_buf);
  35 │     long ms = ts.tv_nsec / 1000000L;
  36 │     if (ms < 0) ms = 0;
  37 │     if (ms > 999) ms = 999;
  38 │     snprintf(buf, len, "%04d-%02d-%02d %02d:%02d:%02d.%03ld",
  39 │              tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
  40 │              tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec, ms);
  41 │ #endif
  42 │ }
```

</details>

#### M26.3 · `server_log_event()`

[`src/server/diagnostics.c:45–54`](../src/server/diagnostics.c#L45-L54) · In timestamp, nhãn sự kiện và dữ liệu định dạng biến số đối số vào stream chỉ định.

<details>
<summary>Đọc mã và giải thích dòng 45–54</summary>

```c
// L45–53 · In timestamp, nhãn sự kiện và dữ liệu định dạng biến số đối số vào stream chỉ
//   định.
  44 │ /* Ghi một sự kiện kèm thời gian và nhãn phân loại. */
  45 │ void server_log_event(FILE *stream, const char *tag, const char *fmt, ...) {
  46 │     char ts[64];
  47 │     server_format_timestamp(ts, sizeof(ts));
  48 │     fprintf(stream, "[%s] [%s] ", ts, tag ? tag : "INFO");
  49 │     va_list args;
  50 │     va_start(args, fmt);
  51 │     vfprintf(stream, fmt, args);
  52 │     va_end(args);
  53 │     fputc('\n', stream);
  54 │ }
```

</details>

#### M26.4 · `server_count_open_fds()`

[`src/server/diagnostics.c:57–75`](../src/server/diagnostics.c#L57-L75) · Linux đếm mục trong /proc/self/fd, bỏ dấu chấm và trừ descriptor do chính thao tác đọc thư mục mở.

<details>
<summary>Đọc mã và giải thích dòng 57–75</summary>

```c
// L57–74 · Linux đếm mục trong /proc/self/fd, bỏ dấu chấm và trừ descriptor do chính thao tác
//   đọc thư mục mở.
  56 │ /* Đếm các tệp và socket đang mở của tiến trình trên Linux. */
  57 │ static int server_count_open_fds(void) {
  58 │ #if defined(_WIN32)
  59 │     return -1;
  60 │ #else
  61 │     DIR *dir = opendir("/proc/self/fd");
  62 │     if (!dir) return -1;
  63 │     int count = 0;
  64 │     struct dirent *ent;
  65 │     while ((ent = readdir(dir)) != NULL) {
  66 │         if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
  67 │             continue;
  68 │         }
  69 │         count++;
  70 │     }
  71 │     closedir(dir);
  72 │     /* Exclude the temporary fd opened by opendir("/proc/self/fd") */
  73 │     return (count > 0) ? (count - 1) : 0;
  74 │ #endif
  75 │ }
```

</details>

#### M26.5 · `server_get_rss_kb()`

[`src/server/diagnostics.c:78–101`](../src/server/diagnostics.c#L78-L101) · Ước tính bộ nhớ thường trú bằng số trang đang cư trú nhân kích thước trang rồi đổi sang KiB.

<details>
<summary>Đọc mã và giải thích dòng 78–101</summary>

```c
// L78–91 · Ước tính bộ nhớ thường trú bằng số trang đang cư trú nhân kích thước trang rồi đổi
//   sang KiB.
  77 │ /* Đọc lượng bộ nhớ thường trú của tiến trình theo KiB. */
  78 │ static long server_get_rss_kb(void) {
  79 │ #if defined(_WIN32)
  80 │     return -1;
  81 │ #else
  82 │     FILE *f = fopen("/proc/self/statm", "r");
  83 │     if (f) {
  84 │         unsigned long total_pages = 0;
  85 │         unsigned long rss_pages = 0;
  86 │         int scanned = fscanf(f, "%lu %lu", &total_pages, &rss_pages);
  87 │         fclose(f);
  88 │         if (scanned == 2) {
  89 │             long page_size = sysconf(_SC_PAGESIZE);
  90 │             if (page_size > 0) {
  91 │                 return (long)((rss_pages * (unsigned long)page_size) / 1024UL);
  92 │             }
  93 │         }
  94 │     }

// L95–100 · Dự phòng dùng ru_maxrss, đây là giá trị đỉnh. Không đo được thì báo −1.
  95 │     struct rusage ru;
  96 │     if (getrusage(RUSAGE_SELF, &ru) == 0) {
  97 │         return ru.ru_maxrss;
  98 │     }
  99 │     return -1;
 100 │ #endif
 101 │ }
```

</details>

#### M26.6 · `server_request_diag()`

[`src/server/diagnostics.c:104–108`](../src/server/diagnostics.c#L104-L108) · Đặt cờ yêu cầu in DIAG. Phần in thật được gọi trong event loop.

<details>
<summary>Đọc mã và giải thích dòng 104–108</summary>

```c
// L104–106 · Đặt cờ yêu cầu in DIAG. Phần in thật được gọi trong event loop.
 103 │ /* Đặt cờ yêu cầu in thống kê ở lượt xử lý tiếp theo. */
 104 │ void server_request_diag(server_t *srv) {
 105 │     if (srv) {
 106 │         srv->diag_requested = 1;
 107 │     }
 108 │ }
```

</details>

#### M26.7 · `server_log_diagnostics()`

[`src/server/diagnostics.c:111–148`](../src/server/diagnostics.c#L111-L148) · Chụp số yêu cầu, phản hồi và số phản hồi bị bỏ. Khi worker còn chạy thì giữ mutex trong lúc đọc.

<details>
<summary>Đọc mã và giải thích dòng 111–148</summary>

```c
// L111–126 · Chụp số yêu cầu, phản hồi và số phản hồi bị bỏ. Khi worker còn chạy thì giữ
//   mutex trong lúc đọc.
 110 │ /* Ghi thống kê kết nối, ván đấu, hàng đợi và tài nguyên máy chủ. */
 111 │ void server_log_diagnostics(server_t *srv, const char *trigger) {
 112 │     if (!srv) return;
 113 │     int db_req_q = 0;
 114 │     int db_resp_q = 0;
 115 │     uint64_t db_drop = 0;
 117 │     if (srv->db_worker_started) {
 118 │         pthread_mutex_lock(&srv->db_queue_mutex);
 119 │         db_req_q = srv->db_req_count;
 120 │         db_resp_q = srv->db_resp_count;
 121 │         db_drop = srv->diag_db_resp_dropped;
 122 │         pthread_mutex_unlock(&srv->db_queue_mutex);
 123 │     } else {
 124 │         db_req_q = srv->db_req_count;
 125 │         db_resp_q = srv->db_resp_count;
 126 │         db_drop = srv->diag_db_resp_dropped;
 127 │     }

// L129–147 · Lấy FD và RSS rồi in số phiên, số trận, độ sâu hàng đợi, lỗi và lượng khung. So
//   sánh lúc trước tải và sau khi đóng client.
 129 │     int open_fds = server_count_open_fds();
 130 │     long rss_kb = server_get_rss_kb();
 132 │     server_log_event(stdout, "DIAG",
 133 │                      "trigger=%s clients=%zu/%d games=%zu/%d db_req=%d/%d db_resp=%d/%d "
 134 │                      "db_total=%llu db_rej=%llu db_drop=%llu tx_ovf=%llu rx_err=%llu "
 135 │                      "frames=%llu fds=%d rss_kb=%ld",
 136 │                      trigger ? trigger : "periodic",
 137 │                      srv->active_clients_count, SERVER_MAX_CLIENTS,
 138 │                      srv->active_games_count, CARO_MAX_GAMES,
 139 │                      db_req_q, DB_QUEUE_CAPACITY,
 140 │                      db_resp_q, DB_QUEUE_CAPACITY,
 141 │                      (unsigned long long)srv->diag_db_req_total,
 142 │                      (unsigned long long)srv->diag_db_req_rejected,
 143 │                      (unsigned long long)db_drop,
 144 │                      (unsigned long long)srv->diag_tx_overflow_drops,
 145 │                      (unsigned long long)srv->diag_rx_errors,
 146 │                      (unsigned long long)srv->diag_frames_processed,
 147 │                      open_fds, rss_kb);
 148 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m27" name="caro-m27"></a>

### M27. Chuột, bàn phím và sự kiện ncursesw

[`src/client/tui/tui.c`](../src/client/tui/tui.c) · 13 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/tui/tui.c</summary>

```c
   1 │ /* ncursesw only owns the terminal. Both clients use the same TCP and game logic. */
   2 │ #include "tui.h"
   3 │ #include <locale.h>
   4 │ #include <stdlib.h>
   5 │ #include <string.h>
   6 │ #include <unistd.h>
```

</details>

#### M27.1 · `tui_start()`

[`src/client/tui/tui.c:9–42`](../src/client/tui/tui.c#L9-L42) · TUI cần stdin và stdout là terminal. Cài locale đa byte để hiển thị tiếng Việt.

<details>
<summary>Đọc mã và giải thích dòng 9–42</summary>

```c
   8 │ /* Khởi tạo ncursesw và bật thao tác chuột, bàn phím trên terminal. */
// L9–14 · TUI cần stdin và stdout là terminal. Cài locale đa byte để hiển thị tiếng Việt.
   9 │ bool tui_start(client_ctx_t *ctx) {
  10 │     if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
  11 │         fputs("--tui needs an interactive terminal. Use docker exec -it or omit --tui.\n", stderr);
  12 │         return false;
  13 │     }
  14 │     if (!setlocale(LC_ALL, "") || MB_CUR_MAX == 1) setlocale(LC_ALL, "C.UTF-8");

// L15–21 · Cấp vùng giao diện và tạo màn hình ncursesw. Nếu tạo thất bại, thu hồi vùng nhớ.
  15 │     struct tui *ui = calloc(1, sizeof(*ui));
  16 │     if (!ui) return false;
  17 │     ui->screen = newterm(NULL, stdout, stdin);
  18 │     if (!ui->screen) {
  19 │         free(ui);
  20 │         fputs("Cannot initialize ncursesw. Set TERM=xterm-256color or use the CLI.\n", stderr);
  21 │         return false;
  22 │     }

// L23–27 · cbreak cho phép nhập ngay, noecho tắt tự in, keypad nhận phím đặc biệt, nodelay
//   giữ getch không chặn.
  23 │     ctx->ui = ui;
  24 │     cbreak();
  25 │     noecho();
  26 │     keypad(stdscr, TRUE);
  27 │     nodelay(stdscr, TRUE);

// L28–30 · Đặt khoảng xử lý Esc, đăng ký sự kiện nhấn trái BUTTON1_PRESSED rồi kiểm tra khả
//   năng nhận chuột.
  28 │     set_escdelay(60);
  29 │     mouseinterval(0);
  30 │     ui->mouse = (mousemask(BUTTON1_PRESSED, NULL) & BUTTON1_PRESSED) != 0;

// L31–41 · Tạo màu nếu có hỗ trợ, chọn ô tài khoản và vẽ lần đầu.
  31 │     if (has_colors()) {
  32 │         start_color();
  33 │         use_default_colors();
  34 │         init_pair(1, COLOR_CYAN, -1);
  35 │         init_pair(2, COLOR_YELLOW, -1);
  36 │         init_pair(3, COLOR_GREEN, -1);
  37 │         init_pair(4, COLOR_RED, -1);
  38 │     }
  39 │     ui->focus = USERNAME;
  40 │     tui_draw(ctx);
  41 │     return true;
  42 │ }
```

</details>

#### M27.2 · `tui_end()`

[`src/client/tui/tui.c:45–53`](../src/client/tui/tui.c#L45-L53) · Dừng nhận chuột, khôi phục terminal, giải phóng màn hình và vùng ui.

<details>
<summary>Đọc mã và giải thích dòng 45–53</summary>

```c
  44 │ /* Khôi phục terminal và giải phóng bộ nhớ giao diện. */
// L45–52 · Dừng nhận chuột, khôi phục terminal, giải phóng màn hình và vùng ui.
  45 │ void tui_end(client_ctx_t *ctx) {
  46 │     struct tui *ui = ctx->ui;
  47 │     mousemask(0, NULL);
  48 │     curs_set(1);
  49 │     endwin();
  50 │     delscreen(ui->screen);
  51 │     free(ui);
  52 │     ctx->ui = NULL;
  53 │ }
```

</details>

#### M27.3 · `show_view()`

[`src/client/tui/tui.c:56–61`](../src/client/tui/tui.c#L56-L61) · Khi chuyển trang thì đặt lại vị trí chọn, trang con và trạng thái xác nhận.

<details>
<summary>Đọc mã và giải thích dòng 56–61</summary>

```c
  55 │ /* Chuyển màn hình và đặt lại trang, mục chọn cùng trạng thái xác nhận. */
// L56–60 · Khi chuyển trang thì đặt lại vị trí chọn, trang con và trạng thái xác nhận.
  56 │ static void show_view(struct tui *ui, enum view view) {
  57 │     ui->view = view;
  58 │     ui->focus = NONE;
  59 │     ui->offset = 0;
  60 │     ui->confirming = false;
  61 │ }
```

</details>

#### M27.4 · `update_players()`

[`src/client/tui/tui.c:64–80`](../src/client/tui/tui.c#L64-L80) · Duyệt danh sách từ trường thứ tư, tách tên và trạng thái, bỏ khách IDLE và chính mình.

<details>
<summary>Đọc mã và giải thích dòng 64–80</summary>

```c
  63 │ /* Lọc danh sách trực tuyến để hiển thị đối thủ và trạng thái của họ. */
// L64–74 · Duyệt danh sách từ trường thứ tư, tách tên và trạng thái, bỏ khách IDLE và chính
//   mình.
  64 │ static void update_players(client_ctx_t *ctx, const protocol_msg_t *msg) {
  65 │     struct tui *ui = ctx->ui;
  66 │     ui->player_count = 0;
  67 │     for (int i = 3; i < msg->token_count; ++i) {
  68 │         const char *item = msg->tokens[i], *sep = strrchr(item, ':');
  69 │         if (!sep || sep == item || sep - item >= 32 || !strcmp(sep + 1, "IDLE")) continue;
  70 │         struct player *p = &ui->players[ui->player_count];
  71 │         size_t len = (size_t)(sep - item);
  72 │         memcpy(p->name, item, len);
  73 │         p->name[len] = '\0';
  74 │         if (client_strcasecmp(p->name, ctx->username) == 0) continue;

// L75–79 · Cập nhật số người và điều chỉnh trang đang xem nếu danh sách ngắn lại.
  75 │         p->free = !strcmp(sep + 1, "LOBBY");
  76 │         ++ui->player_count;
  77 │     }
  78 │     if (ui->view == LOBBY && ui->offset >= ui->player_count) ui->offset = 0;
  79 │     if (ui->focus >= PLAYER) ui->focus = NONE;
  80 │ }
```

</details>

#### M27.5 · `tui_event()`

[`src/client/tui/tui.c:83–160`](../src/client/tui/tui.c#L83-L160) · Xử lý phần hiển thị của thông điệp. OK sau đăng nhập xóa bộ đệm mật khẩu, sau đăng ký chọn nút đăng nhập.

<details>
<summary>Đọc mã và giải thích dòng 83–160</summary>

```c
  82 │ /* Cập nhật giao diện trước khi bộ xử lý chung áp dụng phản hồi máy chủ. */
// L83–96 · Xử lý phần hiển thị của thông điệp. OK sau đăng nhập xóa bộ đệm mật khẩu, sau đăng
//   ký chọn nút đăng nhập.
  83 │ void tui_event(client_ctx_t *ctx, const protocol_msg_t *msg) {
  84 │     struct tui *ui = ctx->ui;
  85 │     switch (msg->cmd) {
  86 │         case CMD_OK:
  87 │             ctx->notice[0] = '\0';
  88 │             if (ctx->last_pending_cmd == CMD_LOGIN) {
  89 │                 memset(ui->pass, 0, sizeof(ui->pass));
  90 │                 show_view(ui, LOBBY);
  91 │             } else if (ctx->last_pending_cmd == CMD_REGISTER) {
  92 │                 ui->focus = LOGIN;
  93 │             } else if (ctx->last_pending_cmd == CMD_CHALLENGE) {
  94 │                 show_view(ui, LOBBY);
  95 │             }
  96 │             break;

// L97–105 · Cập nhật danh sách hoặc đổi màn hình, đặt con trỏ giữa bàn khi vào ván.
  97 │         case CMD_ONLINE_LIST:
  98 │             update_players(ctx, msg);
  99 │             break;
 100 │         case CMD_CHALLENGE_REQ:
 101 │         case CMD_GAME_START:
 102 │             show_view(ui, LOBBY);
 103 │             ui->row = ui->col = CARO_BOARD_SIZE / 2;
 104 │             ctx->notice[0] = '\0';
 105 │             break;

// L106–114 · Nhận đề nghị hòa thì rời trạng thái xác nhận khác. Nhận nước mới thì dọn thông
//   báo tạm.
 106 │         case CMD_OFFER_DRAW:
 107 │             ui->confirming = false;
 108 │             ui->focus = NONE;
 109 │             ctx->notice[0] = '\0';
 110 │             break;
 111 │         case CMD_MOVE_ACK:
 112 │         case CMD_MOVE_BROADCAST:
 113 │             ctx->notice[0] = '\0';
 114 │             break;

// L115–128 · Chuyển kết quả GAME_OVER và nguyên nhân thành tiếng Việt.
 115 │         case CMD_GAME_OVER: {
 116 │             show_view(ui, LOBBY);
 117 │             const char *result = !strcmp(msg->tokens[2], "DRAW") ? "Hòa" :
 118 │                                  !strcmp(msg->tokens[2], "ABORTED") ? "Đã hủy" :
 119 │                                  !client_strcasecmp(msg->tokens[3], ctx->username) ? "Bạn thắng" : "Bạn thua";
 120 │             const char *reason = msg->tokens[4];
 121 │             if (!strcmp(reason, "TIMEOUT")) reason = "Hết giờ";
 122 │             else if (!strcmp(reason, "FIVE_IN_A_ROW")) reason = "5 quân liên tiếp";
 123 │             else if (!strcmp(reason, "BOARD_FULL")) reason = "Bàn đầy";
 124 │             else if (!strcmp(reason, "MUTUAL_AGREEMENT")) reason = "Hai bên đồng ý";
 125 │             else if (!strcmp(reason, "RESIGNATION")) reason = "Đầu hàng";
 126 │             else if (!strcmp(reason, "DISCONNECT")) reason = "Mất kết nối";
 127 │             client_notice(ctx, "Ván #%u  •  %s  •  %s", msg->game_id, result, reason);
 128 │             break;
 129 │         }

// L130–141 · Bắt đầu danh sách xếp hạng mới, lưu các dòng đến giới hạn một trang.
 130 │         case CMD_LEADERBOARD_HDR:
 131 │             ui->rank_count = 0;
 132 │             ctx->notice[0] = '\0';
 133 │             break;
 134 │         case CMD_LEADERBOARD_ROW:
 135 │             if (ui->rank_count < VIEW_ROWS) {
 136 │                 const proto_leaderboard_row_t *r = &msg->data.leaderboard_row;
 137 │                 snprintf(ui->ranking[ui->rank_count++], sizeof(ui->ranking[0]),
 138 │                          "%3u  %-18.18s %5u %4u %4u %4u", r->rank, r->username, r->points,
 139 │                          r->wins, r->draws, r->losses);
 140 │             }
 141 │             break;

// L142–158 · Lưu metadata ván cho lịch sử, sau đó lưu các nước đúng ván trong giới hạn số ô.
 142 │         case CMD_GAME_LOG_HDR:
 143 │             ui->history_count = 0;
 144 │             ui->history_id = msg->game_id;
 145 │             snprintf(ui->log_id, sizeof(ui->log_id), "%u", msg->game_id);
 146 │             snprintf(ui->history_title, sizeof(ui->history_title), "#%u  %.12s X / %.12s O  %.12s",
 147 │                      msg->game_id, msg->data.game_log_hdr.player_x, msg->data.game_log_hdr.player_o,
 148 │                      msg->data.game_log_hdr.outcome);
 149 │             if (msg->request_id) ctx->notice[0] = '\0';
 150 │             break;
 151 │         case CMD_GAME_LOG_MOVE:
 152 │             if (msg->game_id == ui->history_id && ui->history_count < CARO_BOARD_SIZE * CARO_BOARD_SIZE) {
 153 │                 snprintf(ui->history[ui->history_count++], sizeof(ui->history[0]),
 154 │                          "%3u    %.1s    %c%-2d   %.28s", msg->seq, msg->data.game_log_move.stone,
 155 │                          'A' + msg->move_col, msg->move_row + 1, msg->data.game_log_move.username);
 156 │             }
 157 │             break;
 158 │         default: break;
 159 │     }
 160 │ }
```

</details>

#### M27.6 · `command()`

[`src/client/tui/tui.c:163–168`](../src/client/tui/tui.c#L163-L168) · Biến thao tác nút thành chuỗi có thể sửa rồi gọi bộ phân tích CLI chung.

<details>
<summary>Đọc mã và giải thích dòng 163–168</summary>

```c
 162 │ /* Chuyển thao tác trên giao diện thành lệnh dùng chung với CLI. */
// L163–167 · Biến thao tác nút thành chuỗi có thể sửa rồi gọi bộ phân tích CLI chung.
 163 │ static void command(client_ctx_t *ctx, const char *text) {
 164 │     char line[160];
 165 │     snprintf(line, sizeof(line), "%s", text);
 166 │     bool running = true;
 167 │     client_dispatch_user_input(ctx, line, &running);
 168 │ }
```

</details>

#### M27.7 · `place()`

[`src/client/tui/tui.c:171–184`](../src/client/tui/tui.c#L171-L184) · Chỉ đi khi không chờ xác nhận, xin hòa từ đối thủ hay ACK của nước trước. Kiểm tra lượt và ô trống.

<details>
<summary>Đọc mã và giải thích dòng 171–184</summary>

```c
 170 │ /* Kiểm tra ô đang chọn và gửi nước đi nếu đến lượt. */
// L171–179 · Chỉ đi khi không chờ xác nhận, xin hòa từ đối thủ hay ACK của nước trước. Kiểm
//   tra lượt và ô trống.
 171 │ static void place(client_ctx_t *ctx) {
 172 │     struct tui *ui = ctx->ui;
 173 │     if (ui->confirming || ctx->draw_offered_to_me || ctx->move_pending) return;
 174 │     if (ctx->current_turn != ctx->my_stone) {
 175 │         client_notice(ctx, "Chưa đến lượt bạn.");
 176 │     } else if (ctx->board[ui->row][ui->col] != CELL_EMPTY) {
 177 │         client_notice(ctx, "Ô này đã có quân.");
 178 │     } else {
 179 │         char coords[24];

// L180–182 · Biến row và col thành chuỗi số cho client_move. Nút chuột và phím Enter đi chung
//   đường.
 180 │         snprintf(coords, sizeof(coords), "%d %d", ui->row, ui->col);
 181 │         client_move(ctx, coords);
 182 │         if (ctx->move_pending) client_notice(ctx, "Đang chờ xác nhận…");
 183 │     }
 184 │ }
```

</details>

#### M27.8 · `activate()`

[`src/client/tui/tui.c:187–237`](../src/client/tui/tui.c#L187-L237) · Nhận mã hành động của nút đang bấm hoặc được Enter chọn.

<details>
<summary>Đọc mã và giải thích dòng 187–237</summary>

```c
 186 │ /* Thực hiện hành động của nút hoặc ô nhập được chọn. */
// L187–192 · Nhận mã hành động của nút đang bấm hoặc được Enter chọn.
 187 │ static void activate(client_ctx_t *ctx, int action, bool *running) {
 188 │     struct tui *ui = ctx->ui;
 189 │     char line[160];
 190 │     ui->focus = NONE;
 191 │     ctx->notice[0] = '\0';
 192 │     switch (action) {

// L193–203 · Ô nhập đổi focus. Nút tài khoản cần đủ hai trường và không có lệnh chờ.
 193 │         case USERNAME: case PASSWORD: case LOG_ID: ui->focus = action; break;
 194 │         case LOGIN: case REGISTER:
 195 │             if (!ui->user[0] || !ui->pass[0]) {
 196 │                 ui->focus = ui->user[0] ? PASSWORD : USERNAME;
 197 │                 client_notice(ctx, "Nhập tài khoản và mật khẩu.");
 198 │             } else if (ctx->last_pending_cmd == CMD_UNKNOWN) {
 199 │                 snprintf(line, sizeof(line), "%s %s %s", action == LOGIN ? "login" : "register",
 200 │                          ui->user, ui->pass);
 201 │                 command(ctx, line);
 202 │             }
 203 │             break;

// L204–218 · Thoát, làm mới, quay về sảnh, mở bảng điểm, lịch sử hoặc chuyển trang.
 204 │         case QUIT: *running = false; break;
 205 │         case REFRESH: command(ctx, "online"); break;
 206 │         case BACK: show_view(ui, LOBBY); break;
 207 │         case RANK:
 208 │             show_view(ui, RANKING);
 209 │             ui->rank_count = 0;
 210 │             command(ctx, "rank 10");
 211 │             break;
 212 │         case HISTORY_TAB: show_view(ui, HISTORY); break;
 213 │         case LOOKUP:
 214 │             ui->offset = 0;
 215 │             client_query(ctx, ui->log_id, false);
 216 │             break;
 217 │         case PREV: ui->offset -= VIEW_ROWS; break;
 218 │         case NEXT: ui->offset += VIEW_ROWS; break;

// L219–227 · Chuyển nút lời mời và hòa thành các lệnh CLI. Đầu hàng phải xác nhận lần nữa.
 219 │         case ACCEPT: command(ctx, "accept"); break;
 220 │         case DECLINE: command(ctx, "decline"); break;
 221 │         case DRAW: command(ctx, "draw"); break;
 222 │         case AGREE: command(ctx, "accept_draw"); break;
 223 │         case REFUSE: command(ctx, "decline_draw"); break;
 224 │         case RESIGN: ui->confirming = true; break;
 225 │         case CONFIRM: ui->confirming = false; command(ctx, "resign"); break;
 226 │         case CANCEL: ui->confirming = false; break;
 227 │         default:

// L228–233 · Nút người chơi chỉ tạo CHALLENGE nếu người đó đang rảnh và không có lệnh chờ.
 228 │             if (action >= PLAYER && action < PLAYER + ui->player_count &&
 229 │                 ctx->last_pending_cmd == CMD_UNKNOWN) {
 230 │                 struct player *p = &ui->players[action - PLAYER];
 231 │                 if (p->free) {
 232 │                     snprintf(line, sizeof(line), "challenge %s", p->name);
 233 │                     command(ctx, line);
 234 │                 }
 235 │             }
 236 │     }
 237 │ }
```

</details>

#### M27.9 · `click()`

[`src/client/tui/tui.c:240–258`](../src/client/tui/tui.c#L240-L258) · Đọc MEVENT và chỉ chấp nhận nhấn chuột trái trên màn hình đủ lớn.

<details>
<summary>Đọc mã và giải thích dòng 240–258</summary>

```c
 239 │ /* Xác định nút hoặc ô cờ từ vị trí bấm chuột trái. */
// L240–243 · Đọc MEVENT và chỉ chấp nhận nhấn chuột trái trên màn hình đủ lớn.
 240 │ static void click(client_ctx_t *ctx, bool *running) {
 241 │     struct tui *ui = ctx->ui;
 242 │     MEVENT e;
 243 │     if (getmouse(&e) != OK || !(e.bstate & BUTTON1_PRESSED) || ui->small) return;

// L244–248 · Kiểm tra các vùng nút trước. Nếu trúng, thực hiện và thoát để không đồng thời
//   đánh quân.
 244 │     for (int i = 0; i < ui->hit_count; ++i) {
 245 │         const struct hit *h = &ui->hits[i];
 246 │         if (e.y == h->y && e.x >= h->x && e.x < h->x + h->width) {
 247 │             activate(ctx, h->action, running);
 248 │             return;
 249 │         }
 250 │     }

// L251–253 · Trừ gốc bàn khỏi tọa độ terminal. Chỉ xử lý nếu đang chơi và điểm bấm nằm trong
//   hình chữ nhật của bàn.
 251 │     int x = e.x - ui->grid_x, y = e.y - ui->grid_y;
 252 │     if (ctx->state == CLI_STATE_IN_GAME && x >= 0 && x < CARO_BOARD_SIZE * CELL_WIDTH &&
 253 │         y >= 0 && y < CARO_BOARD_SIZE) {

// L254–256 · Mỗi hàng chiếm một dòng, mỗi cột rộng ba ký tự. Chia nguyên x cho CELL_WIDTH rồi
//   gọi place.
 254 │         ui->row = y;
 255 │         ui->col = x / CELL_WIDTH;
 256 │         place(ctx);
 257 │     }
 258 │ }
```

</details>

#### M27.10 · `edit()`

[`src/client/tui/tui.c:261–269`](../src/client/tui/tui.c#L261-L269) · Backspace xóa ký tự cuối. Chỉ thêm ASCII in được từ 33 đến 126 nếu còn chỗ cho NUL.

<details>
<summary>Đọc mã và giải thích dòng 261–269</summary>

```c
 260 │ /* Thêm hoặc xóa ký tự trong vùng nhập có giới hạn độ dài. */
// L261–267 · Backspace xóa ký tự cuối. Chỉ thêm ASCII in được từ 33 đến 126 nếu còn chỗ cho
//   NUL.
 261 │ static void edit(char *field, size_t cap, int key) {
 262 │     size_t n = strlen(field);
 263 │     if (key == KEY_BACKSPACE || key == 127 || key == 8) {
 264 │         if (n) field[n - 1] = '\0';
 265 │     } else if (key >= 33 && key <= 126 && n + 1 < cap) {
 266 │         field[n] = (char)key;
 267 │         field[n + 1] = '\0';
 268 │     }
 269 │ }
```

</details>

#### M27.11 · `keypress()`

[`src/client/tui/tui.c:272–309`](../src/client/tui/tui.c#L272-L309) · Nhận sự kiện đổi kích thước, chuột và Esc trước các phím khác.

<details>
<summary>Đọc mã và giải thích dòng 272–309</summary>

```c
 271 │ /* Xử lý phím điều hướng, nhập liệu và sự kiện chuột. */
// L272–284 · Nhận sự kiện đổi kích thước, chuột và Esc trước các phím khác.
 272 │ static void keypress(client_ctx_t *ctx, int key, bool *running) {
 273 │     struct tui *ui = ctx->ui;
 274 │     if (key == KEY_RESIZE) return;
 275 │     if (key == KEY_MOUSE) { click(ctx, running); return; }
 276 │     if (key == 27) {
 277 │         if (ui->confirming || ui->focus) {
 278 │             ui->confirming = false;
 279 │             ui->focus = NONE;
 280 │         } else if (ui->view != LOBBY) show_view(ui, LOBBY);
 281 │         else if (ctx->state != CLI_STATE_IN_GAME) *running = false;
 282 │         return;
 283 │     }
 284 │     if (ui->small) return;

// L285–290 · Tab và Shift+Tab di chuyển focus theo mảng các vùng có thể bấm.
 285 │     if ((key == '\t' || key == KEY_BTAB) && ui->hit_count) {
 286 │         int i = 0;
 287 │         while (i < ui->hit_count && ui->hits[i].action != ui->focus) ++i;
 288 │         if (key == KEY_BTAB) i = (i + ui->hit_count - 1) % ui->hit_count;
 289 │         else i = i == ui->hit_count ? 0 : (i + 1) % ui->hit_count;
 290 │         ui->focus = ui->hits[i].action;

// L291–296 · Enter kích hoạt đúng ô hoặc nút hiện hành. Không có nút được chọn trong ván thì
//   đi quân.
 291 │     } else if (key == '\n' || key == '\r' || key == KEY_ENTER) {
 292 │         if (ui->focus == USERNAME) ui->focus = PASSWORD;
 293 │         else if (ui->focus == PASSWORD) activate(ctx, LOGIN, running);
 294 │         else if (ui->focus == LOG_ID) activate(ctx, LOOKUP, running);
 295 │         else if (ui->focus) activate(ctx, ui->focus, running);
 296 │         else if (ctx->state == CLI_STATE_IN_GAME) place(ctx);

// L297–300 · Sửa trường nhập. Với mã ván chỉ nhận chữ số và phím điều khiển.
 297 │     } else if (ui->focus == USERNAME) edit(ui->user, sizeof(ui->user), key);
 298 │     else if (ui->focus == PASSWORD) edit(ui->pass, sizeof(ui->pass), key);
 299 │     else if (ui->focus == LOG_ID) {
 300 │         if (key < 33 || key > 126 || (key >= '0' && key <= '9')) edit(ui->log_id, sizeof(ui->log_id), key);

// L301–307 · Các mũi tên thay đổi hàng, cột trong giới hạn bàn khi không chờ xác nhận.
 301 │     } else if (ctx->state == CLI_STATE_IN_GAME && !ui->confirming) {
 302 │         ui->focus = NONE;
 303 │         if (key == ' ') place(ctx);
 304 │         if (key == KEY_UP && ui->row > 0) --ui->row;
 305 │         if (key == KEY_DOWN && ui->row < CARO_BOARD_SIZE - 1) ++ui->row;
 306 │         if (key == KEY_LEFT && ui->col > 0) --ui->col;
 307 │         if (key == KEY_RIGHT && ui->col < CARO_BOARD_SIZE - 1) ++ui->col;
 308 │     }
 309 │ }
```

</details>

#### M27.12 · `tui_notice()`

[`src/client/tui/tui.c:312–314`](../src/client/tui/tui.c#L312-L314) · Lưu thông báo vào dòng trạng thái ncursesw.

<details>
<summary>Đọc mã và giải thích dòng 312–314</summary>

```c
 311 │ /* Lưu thông báo vào dòng trạng thái ncursesw. */
 312 │ void tui_notice(client_ctx_t *ctx, const char *text) {
 313 │     snprintf(ctx->notice, sizeof(ctx->notice), "%s", text);
 314 │ }
```

</details>

#### M27.13 · `tui_step()`

[`src/client/tui/tui.c:317–328`](../src/client/tui/tui.c#L317-L328) · Đọc tối đa 32 sự kiện mỗi lượt và vẽ lại khi số giây thay đổi.

<details>
<summary>Đọc mã và giải thích dòng 317–328</summary>

```c
 316 │ /* Đọc tối đa 32 sự kiện mỗi lượt và vẽ lại khi số giây thay đổi. */
 317 │ void tui_step(client_ctx_t *ctx, bool readable, bool redraw, bool *running) {
 318 │     (void)readable; /* getch cũng có thể còn phím trong bộ đệm riêng. */
 319 │     if (ctx->state == CLI_STATE_IN_GAME && client_clock_tick(&ctx->clock)) redraw = true;
 320 │     if (redraw) tui_draw(ctx);
 321 │     /* Return to poll even under sustained input. Never mix read(0) and wgetch. */
 322 │     for (int n = 0; n < 32 && *running; ++n) {
 323 │         int key = getch();
 324 │         if (key == ERR) break;
 325 │         keypress(ctx, key, running);
 326 │         if (*running) tui_draw(ctx);
 327 │     }
 328 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m28" name="caro-m28"></a>

### M28. Từ trạng thái client đến vị trí bấm

[`src/client/tui/tui_draw.c`](../src/client/tui/tui_draw.c) · 10 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/tui/tui_draw.c</summary>

```c
   1 │ /* Single fixed screen. Hit boxes use terminal columns, not UTF-8 byte offsets. */
   2 │ #include "tui.h"
   3 │ #include <stdarg.h>
   4 │ #include <stdlib.h>
   5 │ #include <string.h>
   6 │ #include <wchar.h>
   8 │ #define ACCENT (COLOR_PAIR(1) | A_BOLD)
   9 │ #define GOLD   (COLOR_PAIR(2) | A_BOLD)
  10 │ #define GOOD   (COLOR_PAIR(3) | A_BOLD)
  11 │ #define DANGER (COLOR_PAIR(4) | A_BOLD)
```

</details>

#### M28.1 · `label()`

[`src/client/tui/tui_draw.c:14–27`](../src/client/tui/tui_draw.c#L14-L27) · Định dạng nhãn vào mảng tạm, chuyển văn bản đa byte thành wchar_t cho ncursesw.

<details>
<summary>Đọc mã và giải thích dòng 14–27</summary>

```c
  13 │ /* Vẽ nhãn văn bản hỗ trợ tiếng Việt tại vị trí chỉ định. */
// L14–23 · Định dạng nhãn vào mảng tạm, chuyển văn bản đa byte thành wchar_t cho ncursesw.
  14 │ static void label(struct tui *u, int y, int x, int style, const char *fmt, ...) {
  15 │     char text[256];
  16 │     va_list args;
  17 │     va_start(args, fmt);
  18 │     vsnprintf(text, sizeof(text), fmt, args);
  19 │     va_end(args);
  20 │     wchar_t line[256];
  21 │     size_t n = mbstowcs(line, text, 255);
  22 │     if (n == (size_t)-1) return;
  23 │     line[n] = L'\0';

// L24–26 · Cộng lề trên và trái, giới hạn độ dài vẽ rồi trả kiểu chữ bình thường.
  24 │     attrset(style);
  25 │     mvaddnwstr(u->top + y, u->left + x, line, u->width - x - 1);
  26 │     attrset(A_NORMAL);
  27 │ }
```

</details>

#### M28.2 · `hit()`

[`src/client/tui/tui_draw.c:30–34`](../src/client/tui/tui_draw.c#L30-L34) · Lưu phạm vi nút bằng tọa độ thật của terminal và vị trí con trỏ ngay sau khi vẽ.

<details>
<summary>Đọc mã và giải thích dòng 30–34</summary>

```c
  29 │ /* Lưu vùng bấm và hành động của mục vừa vẽ. */
// L30–33 · Lưu phạm vi nút bằng tọa độ thật của terminal và vị trí con trỏ ngay sau khi vẽ.
  30 │ static void hit(struct tui *u, int y, int x, int action) {
  31 │     if (u->hit_count >= (int)(sizeof(u->hits) / sizeof(u->hits[0]))) return;
  32 │     int start = u->left + x;
  33 │     u->hits[u->hit_count++] = (struct hit){ u->top + y, start, getcurx(stdscr) - start, action };
  34 │ }
```

</details>

#### M28.3 · `button()`

[`src/client/tui/tui_draw.c:37–40`](../src/client/tui/tui_draw.c#L37-L40) · Vẽ nút, đảo màu nếu có focus và đăng ký vùng nhận chuột.

<details>
<summary>Đọc mã và giải thích dòng 37–40</summary>

```c
  36 │ /* Vẽ nút, làm nổi mục đang chọn và đăng ký vùng bấm. */
// L37–39 · Vẽ nút, đảo màu nếu có focus và đăng ký vùng nhận chuột.
  37 │ static void button(struct tui *u, int y, int x, int action, int style, const char *text) {
  38 │     label(u, y, x, style | (u->focus == action ? A_REVERSE : 0), "[ %s ]", text);
  39 │     hit(u, y, x, action);
  40 │ }
```

</details>

#### M28.4 · `field()`

[`src/client/tui/tui_draw.c:43–48`](../src/client/tui/tui_draw.c#L43-L48) · Chỉ hiện đoạn cuối nếu chuỗi nhập dài hơn ô. Đăng ký vùng nhận focus như nút.

<details>
<summary>Đọc mã và giải thích dòng 43–48</summary>

```c
  42 │ /* Vẽ ô nhập liệu và hiển thị phần cuối khi nội dung quá dài. */
// L43–47 · Chỉ hiện đoạn cuối nếu chuỗi nhập dài hơn ô. Đăng ký vùng nhận focus như nút.
  43 │ static void field(struct tui *u, int y, int x, int action, int size, const char *value) {
  44 │     size_t n = strlen(value);
  45 │     const char *end = n > (size_t)size ? value + n - size : value;
  46 │     label(u, y, x, u->focus == action ? ACCENT | A_REVERSE : A_REVERSE, " %-*s ", size, end);
  47 │     hit(u, y, x, action);
  48 │ }
```

</details>

#### M28.5 · `login()`

[`src/client/tui/tui_draw.c:51–65`](../src/client/tui/tui_draw.c#L51-L65) · Che mật khẩu trên màn hình, vẽ hai ô tài khoản và ba nút. Che ký tự chỉ tác động tới giao diện.

<details>
<summary>Đọc mã và giải thích dòng 51–65</summary>

```c
  50 │ /* Vẽ màn hình đăng nhập, đăng ký và che mật khẩu. */
// L51–64 · Che mật khẩu trên màn hình, vẽ hai ô tài khoản và ba nút. Che ký tự chỉ tác động
//   tới giao diện.
  51 │ static void login(struct tui *u) {
  52 │     int x = (u->width - 36) / 2;
  53 │     char mask[sizeof(u->pass)] = {0};
  54 │     memset(mask, '*', strlen(u->pass));
  55 │     label(u, 4, x, ACCENT, "X  O    CARO ONLINE");
  56 │     label(u, 5, x, A_DIM, "15 × 15    /    5 quân liên tiếp");
  57 │     label(u, 8, x, A_BOLD, "Tài khoản");
  58 │     field(u, 9, x, USERNAME, 34, u->user);
  59 │     label(u, 11, x, A_BOLD, "Mật khẩu");
  60 │     field(u, 12, x, PASSWORD, 34, mask);
  61 │     button(u, 15, x, LOGIN, GOOD, "Đăng nhập");
  62 │     button(u, 15, x + 16, REGISTER, ACCENT, "Đăng ký");
  63 │     button(u, 15, x + 29, QUIT, DANGER, "Thoát");
  64 │     label(u, 18, x, A_DIM, "Dùng ký tự ASCII, không có dấu cách.");
  65 │ }
```

</details>

#### M28.6 · `pages()`

[`src/client/tui/tui_draw.c:68–73`](../src/client/tui/tui_draw.c#L68-L73) · Danh sách dài quá một trang mới có nút điều hướng, tính tổng trang bằng chia làm tròn lên.

<details>
<summary>Đọc mã và giải thích dòng 68–73</summary>

```c
  67 │ /* Vẽ số trang và nút chuyển trang khi danh sách dài. */
// L68–72 · Danh sách dài quá một trang mới có nút điều hướng, tính tổng trang bằng chia làm
//   tròn lên.
  68 │ static void pages(struct tui *u, int n) {
  69 │     if (n <= VIEW_ROWS) return;
  70 │     if (u->offset > 0) button(u, 17, 2, PREV, ACCENT, "Trước");
  71 │     label(u, 17, 18, A_DIM, "Trang %d / %d", u->offset / VIEW_ROWS + 1, (n+VIEW_ROWS-1) / VIEW_ROWS);
  72 │     if (u->offset + VIEW_ROWS < n) button(u, 17, u->width-11, NEXT, ACCENT, "Sau");
  73 │ }
```

</details>

#### M28.7 · `lobby()`

[`src/client/tui/tui_draw.c:76–123`](../src/client/tui/tui_draw.c#L76-L123) · Vẽ điểm và chọn giao diện theo trạng thái. Người nhận có ID mời nên thấy hai nút trả lời.

<details>
<summary>Đọc mã và giải thích dòng 76–123</summary>

```c
  75 │ /* Vẽ sảnh, lời mời, bảng xếp hạng hoặc lịch sử theo trạng thái hiện tại. */
// L76–90 · Vẽ điểm và chọn giao diện theo trạng thái. Người nhận có ID mời nên thấy hai nút
//   trả lời.
  76 │ static void lobby(client_ctx_t *ctx) {
  77 │     struct tui *u = ctx->ui;
  78 │     label(u, 2, 2, GOOD, "%d điểm    %d thắng    %d hòa    %d thua",
  79 │           ctx->points, ctx->wins, ctx->draws, ctx->losses);
  80 │     if (ctx->state == CLI_STATE_IN_INVITE) {
  81 │         if (ctx->pending_invite_id) {
  82 │             label(u, 7, 3, GOLD, "LỜI MỜI THÁCH ĐẤU");
  83 │             label(u, 9, 3, A_BOLD, "%.31s mời bạn chơi.", ctx->pending_user);
  84 │             button(u, 12, 3, ACCEPT, GOOD, "Chấp nhận");
  85 │             button(u, 12, 21, DECLINE, DANGER, "Từ chối");
  86 │         } else {
  87 │             label(u, 7, 3, GOLD, "ĐÃ GỬI LỜI MỜI");
  88 │             label(u, 9, 3, A_BOLD, "Đang chờ %.31s trả lời…", ctx->pending_user);
  89 │         }
  90 │         button(u, 19, 2, QUIT, DANGER, "Thoát");

// L91–107 · Trang xếp hạng dùng dữ liệu đã nhận, trang lịch sử có ô mã ván và danh sách phân
//   trang.
  91 │     } else if (u->view == RANKING) {
  92 │         label(u, 4, 2, GOLD, "XẾP HẠNG   /   TOP 10");
  93 │         label(u, 5, 2, A_DIM, "  #  Người chơi           Điểm    T    H    B");
  94 │         for (int i = 0; i < u->rank_count; ++i)
  95 │             label(u, 6+i, 2, i == 0 ? GOLD : A_NORMAL, "%s", u->ranking[i]);
  96 │         button(u, 19, 2, BACK, ACCENT, "Về sảnh");
  97 │     } else if (u->view == HISTORY) {
  98 │         label(u, 4, 2, GOLD, "Mã ván");
  99 │         field(u, 4, 10, LOG_ID, 10, u->log_id);
 100 │         button(u, 4, 24, LOOKUP, ACCENT, "Tra cứu");
 101 │         label(u, 5, 2, A_BOLD, "%s", u->history_id ? u->history_title : "Nhập mã ván để xem lịch sử.");
 102 │         if (u->history_id && !u->history_count) label(u, 7, 2, A_DIM, "Ván này chưa có nước đi.");
 103 │         for (int i = 0; i < VIEW_ROWS && u->offset + i < u->history_count; ++i)
 104 │             label(u, 6+i, 2, A_NORMAL, "%s", u->history[u->offset+i]);
 105 │         pages(u, u->history_count);
 106 │         button(u, 19, 2, BACK, ACCENT, "Về sảnh");
 107 │     } else {

// L108–121 · Sảnh chỉ tạo vùng bấm cho người đang rảnh. Các nút dưới chuyển chế độ hoặc
//   thoát.
 108 │         label(u, 4, 2, A_BOLD, "SẢNH   /   Chọn người đang rảnh để mời");
 109 │         if (!u->player_count) label(u, 8, 2, A_DIM, "Đang chờ người chơi khác đăng nhập…");
 110 │         for (int i = 0; i < VIEW_ROWS && u->offset+i < u->player_count; ++i) {
 111 │             int index = u->offset + i;
 112 │             const struct player *p = &u->players[index];
 113 │             int style = p->free ? (u->focus == PLAYER + index ? GOOD | A_REVERSE : GOOD) : A_DIM;
 114 │             label(u, 6+i, 2, style, " %-31s  %s ", p->name, p->free ? "[ Mời ]" : "Đang bận");
 115 │             if (p->free) hit(u, 6+i, 2, PLAYER + index);
 116 │         }
 117 │         pages(u, u->player_count);
 118 │         button(u, 19, 1, REFRESH, ACCENT, "Làm mới");
 119 │         button(u, 19, 13, RANK, GOLD, "Xếp hạng");
 120 │         button(u, 19, 26, HISTORY_TAB, ACCENT, "Lịch sử");
 121 │         button(u, 19, 38, QUIT, DANGER, "Thoát");
 122 │     }
 123 │ }
```

</details>

#### M28.8 · `draw_clock()`

[`src/client/tui/tui_draw.c:126–130`](../src/client/tui/tui_draw.c#L126-L130) · Tô đỏ đồng hồ ở mười giây cuối của bên đang đi.

<details>
<summary>Đọc mã và giải thích dòng 126–130</summary>

```c
 125 │ /* Tô đỏ đồng hồ ở mười giây cuối của bên đang đi. */
 126 │ static void draw_clock(client_ctx_t *ctx, int x, char stone, int seconds) {
 127 │     bool active = ctx->clock.active == stone;
 128 │     int style = active ? (seconds <= 10 ? DANGER : GOOD) : A_NORMAL;
 129 │     label(ctx->ui, 19, x, style, "%c %c  %02d:%02d", active ? '>' : ' ', stone, seconds/60, seconds%60);
 130 │ }
```

</details>

#### M28.9 · `board()`

[`src/client/tui/tui_draw.c:133–177`](../src/client/tui/tui_draw.c#L133-L177) · Tính gốc bàn trong terminal và lưu grid_x, grid_y. click dùng lại đúng hai giá trị này.

<details>
<summary>Đọc mã và giải thích dòng 133–177</summary>

```c
 132 │ /* Vẽ bàn cờ, đánh dấu nước cuối và lưu gốc bàn để xác định ô bấm. */
// L133–138 · Tính gốc bàn trong terminal và lưu grid_x, grid_y. click dùng lại đúng hai giá
//   trị này.
 133 │ static void board(client_ctx_t *ctx) {
 134 │     struct tui *u = ctx->ui;
 135 │     int gx = (u->width - CARO_BOARD_SIZE * CELL_WIDTH) / 2 + 1;
 136 │     u->grid_y = u->top + 4;
 137 │     u->grid_x = u->left + gx;
 138 │     bool mine = ctx->current_turn == ctx->my_stone;

// L139–145 · Hiển thị tên, quân, lượt và vị trí nước gần nhất theo tọa độ người đọc.
 139 │     label(u, 1, 1, A_BOLD, "#%u  %c %.14s   /   %c %.14s", ctx->current_game_id,
 140 │           ctx->my_stone == CELL_X ? 'X' : 'O', ctx->username,
 141 │           ctx->opp_stone == CELL_X ? 'X' : 'O', ctx->opponent_name);
 142 │     label(u, 2, 1, mine ? GOOD : GOLD, "%s", ctx->move_pending ? "Đang gửi…" :
 143 │           mine ? "Đến lượt bạn" : "Chờ đối thủ");
 144 │     if (ctx->last_seq) label(u, 2, 22, A_BOLD, "Nước %u   %c %c%d", ctx->last_seq,
 145 │         ctx->last_stone == CELL_X ? 'X' : 'O', 'A'+ctx->last_col, ctx->last_row+1);

// L146–156 · Duyệt bàn, đánh dấu vị trí con trỏ và đặt ngoặc vuông quanh nước cuối.
 146 │     for (int c = 0; c < CARO_BOARD_SIZE; ++c)
 147 │         label(u, 3, gx+c*CELL_WIDTH, c == u->col ? ACCENT : A_DIM, " %c ", 'A'+c);
 148 │     for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
 149 │         label(u, 4+r, gx-3, r == u->row ? ACCENT : A_DIM, "%2d", r+1);
 150 │         for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
 151 │             bool last = r == ctx->last_row && c == ctx->last_col;
 152 │             caro_cell_t cell = ctx->board[r][c];
 153 │             int style = cell == CELL_X ? ACCENT : cell == CELL_O ? GOLD : A_DIM;
 154 │             if (r == u->row && c == u->col) style = (style & ~A_DIM) | A_REVERSE;
 155 │             label(u, 4+r, gx+c*CELL_WIDTH, style, last ? "[%s]" : " %s ",
 156 │                   cell == CELL_X ? "X" : cell == CELL_O ? "O" : "·");
 157 │         }
 158 │     }
 159 │     if (ctx->clock.active) {
 160 │         draw_clock(ctx, gx, 'X', ctx->clock.x_seconds);
 161 │         draw_clock(ctx, gx + 24, 'O', ctx->clock.o_seconds);
 162 │     }

// L163–175 · Dòng điều khiển đổi theo trạng thái xác nhận đầu hàng, trả lời hòa hay đang
//   chơi.
 163 │     if (u->confirming) {
 164 │         label(u, 20, 1, DANGER, "Đầu hàng?");
 165 │         button(u, 20, 15, CONFIRM, DANGER, "Xác nhận");
 166 │         button(u, 20, 31, CANCEL, ACCENT, "Quay lại");
 167 │     } else if (ctx->draw_offered_to_me) {
 168 │         label(u, 20, 1, GOLD, "Đề nghị hòa");
 169 │         button(u, 20, 15, AGREE, GOOD, "Đồng ý");
 170 │         button(u, 20, 30, REFUSE, DANGER, "Từ chối");
 171 │     } else {
 172 │         if (ctx->draw_offered_by_me) label(u, 20, 1, GOLD, "Đã xin hòa");
 173 │         else button(u, 20, 1, DRAW, ACCENT, "Xin hòa");
 174 │         button(u, 20, 16, RESIGN, DANGER, "Đầu hàng");
 175 │         label(u, 20, 32, A_DIM, "Chọn  %c%d", 'A'+u->col, u->row+1);
 176 │     }
 177 │ }
```

</details>

#### M28.10 · `tui_draw()`

[`src/client/tui/tui_draw.c:180–221`](../src/client/tui/tui_draw.c#L180-L221) · Dựng lại giao diện từ trạng thái. Khi nhỏ hơn 52 cột hoặc 23 hàng thì chỉ in yêu cầu tăng kích thước.

<details>
<summary>Đọc mã và giải thích dòng 180–221</summary>

```c
 179 │ /* Căn giao diện theo kích thước terminal và vẽ lại màn hình hiện tại. */
// L180–189 · Dựng lại giao diện từ trạng thái. Khi nhỏ hơn 52 cột hoặc 23 hàng thì chỉ in yêu
//   cầu tăng kích thước.
 180 │ void tui_draw(client_ctx_t *ctx) {
 181 │     struct tui *u = ctx->ui;
 182 │     erase();
 183 │     curs_set(0);
 184 │     u->hit_count = 0;
 185 │     u->small = COLS < UI_MIN_WIDTH || LINES < UI_HEIGHT;
 186 │     if (u->small) {
 187 │         mvaddnstr(0, 0, "Caro: resize to 52 x 23", COLS > 1 ? COLS-1 : 0);
 188 │         refresh();
 189 │         return;
 190 │     }

// L191–204 · Tính lề mới để căn giữa, chọn màn đăng nhập, bàn hoặc sảnh và vẽ thông báo.
 191 │     u->width = COLS > 68 ? 68 : COLS;
 192 │     u->top = (LINES - UI_HEIGHT) / 2;
 193 │     u->left = (COLS - u->width) / 2;
 194 │     label(u, 0, 1, ACCENT, "CARO  /  ONLINE");
 195 │     label(u, 0, u->width - 24, A_BOLD, "%22.22s", ctx->logged_in ? ctx->username : "IT4062");
 196 │     if (!ctx->logged_in) login(u);
 197 │     else if (ctx->state == CLI_STATE_IN_GAME) board(ctx);
 198 │     else lobby(ctx);
 199 │     label(u, 21, 1, GOLD, "%s", ctx->notice);
 200 │     if (ctx->state == CLI_STATE_IN_GAME)
 201 │         label(u, 22, 1, A_DIM, "%s", u->mouse ? "Click ô hoặc dùng ↑ ↓ ← → và Enter   •   Tab" :
 202 │               "↑ ↓ ← → chọn ô   •   Enter đặt quân   •   Tab");
 203 │     else label(u, 22, 1, A_DIM, "%s", u->mouse ? "Click để chọn   •   Tab / Enter   •   Esc" :
 204 │                "Tab chọn mục   •   Enter xác nhận   •   Esc");

// L205–220 · Tìm lại focus sau khi các nút đã thay đổi, đặt con trỏ cho ô nhập và refresh màn
//   hình.
 205 │     /* A message may remove a control while it has keyboard focus. */
 206 │     bool found = false;
 207 │     for (int i = 0; i < u->hit_count; ++i) {
 208 │         struct hit *h = &u->hits[i];
 209 │         if (h->action != u->focus) continue;
 210 │         found = true;
 211 │         const char *s = u->focus == PASSWORD ? u->pass : u->focus == USERNAME ? u->user :
 212 │                         u->focus == LOG_ID ? u->log_id : NULL;
 213 │         if (s) {
 214 │             int pos = (int)strlen(s) + 1;
 215 │             move(h->y, h->x + (pos < h->width ? pos : h->width-1));
 216 │             curs_set(1);
 217 │         }
 218 │     }
 219 │     if (!found) u->focus = NONE;
 220 │     refresh();
 221 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m29" name="caro-m29"></a>

### M29. Đầu vào chung cho CLI và nút giao diện

[`src/client/commands/commands.c`](../src/client/commands/commands.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/commands/commands.c</summary>

```c
   1 │ /* Đọc tên lệnh trước khi thử tọa độ rút gọn, để rank và log vẫn chạy trong trận. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include "net.h"
   6 │ #include <ctype.h>
```

</details>

#### M29.1 · `trim_whitespace()`

[`src/client/commands/commands.c:9–22`](../src/client/commands/commands.c#L9-L22) · Tiến qua khoảng trắng đầu rồi rút ngắn cuối bằng NUL. Trả con trỏ vào chuỗi gốc.

<details>
<summary>Đọc mã và giải thích dòng 9–22</summary>

```c
// L9–21 · Tiến qua khoảng trắng đầu rồi rút ngắn cuối bằng NUL. Trả con trỏ vào chuỗi gốc.
   8 │ /* Bỏ khoảng trắng ở đầu và cuối dòng lệnh. */
   9 │ static char *trim_whitespace(char *str) {
  10 │     if (!str) return NULL;
  11 │     while (*str && isspace((unsigned char)*str)) {
  12 │         str++;
  13 │     }
  14 │     if (*str == '\0') return str;
  16 │     char *end = str + strlen(str) - 1;
  17 │     while (end > str && isspace((unsigned char)*end)) {
  18 │         *end = '\0';
  19 │         end--;
  20 │     }
  21 │     return str;
  22 │ }
```

</details>

#### M29.2 · `account()`

[`src/client/commands/commands.c:25–50`](../src/client/commands/commands.c#L25-L50) · Ngăn thao tác tài khoản khi đã đăng nhập. Đọc hai từ theo giới hạn mảng.

<details>
<summary>Đọc mã và giải thích dòng 25–50</summary>

```c
// L25–34 · Ngăn thao tác tài khoản khi đã đăng nhập. Đọc hai từ theo giới hạn mảng.
  24 │ /* Tạo và gửi lệnh đăng ký hoặc đăng nhập. */
  25 │ static int account(client_ctx_t *ctx, const char *args, bool login) {
  26 │     if (ctx->logged_in) {
  27 │         client_notice(ctx, "[!] Already logged in as '%s'.%s\n", ctx->username,
  28 │                login ? "" : " Please quit to create a new account.");
  29 │         return 0;
  30 │     }
  31 │     char user[64], pass[64];
  32 │     if (sscanf(args, "%63s %63s", user, pass) != 2) {
  33 │         client_notice(ctx, "[!] Usage: %s <username> <password>\n", login ? "login" : "register");
  34 │         return 0;
  35 │     }

// L36–39 · Tăng request_id trước khi dùng. Ghi loại yêu cầu và tên đang chờ để hiểu OK sau
//   đó.
  36 │     uint32_t req_id = ++ctx->req_id_counter;
  37 │     ctx->last_pending_cmd = login ? CMD_LOGIN : CMD_REGISTER;
  38 │     snprintf(ctx->pending_username, sizeof(ctx->pending_username), "%.31s", user);
  39 │     char payload[160];

// L40–49 · Dựng LOGIN hoặc REGISTER với TAB. Mật khẩu vẫn là văn bản tại đây. Gửi thất bại
//   thì bỏ cờ chờ.
  40 │     snprintf(payload, sizeof(payload), "%s\t%u\t%s\t%s\n",
  41 │              protocol_cmd_to_str(ctx->last_pending_cmd), req_id, user, pass);
  42 │     if (client_send_msg(ctx->sock_fd, payload) == 0) {
  43 │         if (ctx->ui) client_notice(ctx, login ? "Đang đăng nhập…" : "Đang tạo tài khoản…");
  44 │         else printf(login ? "[*] Logging in as '%s'...\n" : "[*] Registering account '%s'...\n", user);
  45 │     } else {
  46 │         ctx->last_pending_cmd = CMD_UNKNOWN;
  47 │         client_notice(ctx, login ? "[-] Failed to send login request.\n" : "[-] Failed to send registration request.\n");
  48 │     }
  49 │     return 0;
  50 │ }
```

</details>

#### M29.3 · `challenge()`

[`src/client/commands/commands.c:53–89`](../src/client/commands/commands.c#L53-L89) · Chỉ cho mời sau đăng nhập, khi client không đang trong trận hoặc lời mời khác.

<details>
<summary>Đọc mã và giải thích dòng 53–89</summary>

```c
// L53–66 · Chỉ cho mời sau đăng nhập, khi client không đang trong trận hoặc lời mời khác.
  52 │ /* Kiểm tra trạng thái rồi gửi lời mời tới người chơi đã chọn. */
  53 │ static int challenge(client_ctx_t *ctx, const char *args) {
  54 │     if (!ctx->logged_in) {
  55 │         client_notice(ctx, "[!] Please log in first: 'login <username> <password>'.\n");
  56 │         return 0;
  57 │     }
  58 │     if (ctx->state == CLI_STATE_IN_GAME) {
  59 │         client_notice(ctx, "[!] Cannot challenge while in an active match! Finish or resign first.\n");
  60 │         return 0;
  61 │     }
  62 │     if (ctx->state == CLI_STATE_IN_INVITE) {
  63 │         client_notice(ctx, "[!] You already have a pending challenge in progress. Please wait.\n");
  64 │         return 0;
  65 │     }
  66 │     char target[64];

// L67–75 · Đọc tên đối thủ, chặn tự mời ở phía giao diện. Server còn kiểm tra lại.
  67 │     if (sscanf(args, "%63s", target) != 1) {
  68 │         client_notice(ctx, "[!] Usage: challenge <username>\n");
  69 │         return 0;
  70 │     }
  71 │     if (strcmp(target, ctx->username) == 0) {
  72 │         client_notice(ctx, "[!] You cannot challenge yourself.\n");
  73 │         return 0;
  74 │     }
  75 │     uint32_t req_id = ++ctx->req_id_counter;

// L76–88 · Lưu trạng thái chờ, tạo CHALLENGE mang ID mới và tên. Chưa tự chuyển bàn.
  76 │     ctx->last_pending_cmd = CMD_CHALLENGE;
  77 │     strncpy(ctx->pending_user, target, sizeof(ctx->pending_user) - 1);
  78 │     ctx->pending_user[sizeof(ctx->pending_user) - 1] = '\0';
  80 │     char payload[128];
  81 │     snprintf(payload, sizeof(payload), "CHALLENGE\t%u\t%s\n", req_id, target);
  82 │     if (client_send_msg(ctx->sock_fd, payload) == 0) {
  83 │         client_notice(ctx, ctx->ui ? "Đang mời %s…" : "[*] Sending challenge to '%s'...\n", target);
  84 │     } else {
  85 │         ctx->last_pending_cmd = CMD_UNKNOWN;
  86 │         client_notice(ctx, "[-] Failed to send challenge.\n");
  87 │     }
  88 │     return 0;
  89 │ }
```

</details>

#### M29.4 · `answer_invite()`

[`src/client/commands/commands.c:92–115`](../src/client/commands/commands.c#L92-L115) · Mặc định trả lời lời mời hiện tại. Tham số số riêng phải chuyển được thành ID khác 0.

<details>
<summary>Đọc mã và giải thích dòng 92–115</summary>

```c
// L92–102 · Mặc định trả lời lời mời hiện tại. Tham số số riêng phải chuyển được thành ID khác
//   0.
  91 │ /* Gửi quyết định chấp nhận hoặc từ chối theo mã lời mời. */
  92 │ static int answer_invite(client_ctx_t *ctx, const char *args, bool accept) {
  93 │     if (!ctx->logged_in) {
  94 │         client_notice(ctx, "[!] Please log in first.\n");
  95 │         return 0;
  96 │     }
  97 │     uint32_t id = ctx->pending_invite_id;
  98 │     if ((*args && !protocol_parse_uint32(args, &id)) || !id) {
  99 │         client_notice(ctx, "[!] No pending challenge to %s.\n", accept ? "accept" : "decline");
 100 │         return 0;
 101 │     }
 102 │     char payload[64];

// L103–114 · Gửi CHALLENGE_RESP với ID lời mời và 1 hoặc 0. Chấp nhận thì đợi server tạo ván,
//   từ chối thì xóa trạng thái chờ.
 103 │     snprintf(payload, sizeof(payload), "CHALLENGE_RESP\t%u\t%d\n", id, accept);
 104 │     if (client_send_msg(ctx->sock_fd, payload) != 0) return 0;
 105 │     if (accept) {
 106 │         client_notice(ctx, ctx->ui ? "Đã nhận lời mời #%u. Đang tạo ván…" :
 107 │                       "[*] Accepting challenge (Invite #%u). Starting match...\n", id);
 108 │     } else {
 109 │         client_notice(ctx, ctx->ui ? "Đã từ chối lời mời #%u." : "[*] Declined challenge (Invite #%u).\n", id);
 110 │         ctx->pending_invite_id = 0;
 111 │         ctx->pending_user[0] = '\0';
 112 │         if (ctx->state == CLI_STATE_IN_INVITE) ctx->state = CLI_STATE_IN_LOBBY;
 113 │     }
 114 │     return 0;
 115 │ }
```

</details>

#### M29.5 · `client_dispatch_user_input()`

[`src/client/commands/commands.c:118–173`](../src/client/commands/commands.c#L118-L173) · Tách từ khóa và phần đối số của chuỗi cục bộ. Chuỗi lệnh CLI chưa phải payload mạng.

<details>
<summary>Đọc mã và giải thích dòng 118–173</summary>

```c
// L118–125 · Tách từ khóa và phần đối số của chuỗi cục bộ. Chuỗi lệnh CLI chưa phải payload
//   mạng.
 117 │ /* Tách tên lệnh và đối số rồi gọi hàm xử lý tương ứng. */
 118 │ int client_dispatch_user_input(client_ctx_t *ctx, char *line, bool *out_running) {
 119 │     char *cmd = trim_whitespace(line);
 120 │     if (!*cmd) return 0;
 121 │     size_t n = strcspn(cmd, " \t");
 122 │     char verb[32] = {0};
 123 │     if (n < sizeof(verb)) memcpy(verb, cmd, n);
 124 │     const char *args = cmd + n;
 125 │     while (isspace((unsigned char)*args)) args++;

// L127–138 · quit và exit hạ cờ chạy, help chỉ in nội dung cục bộ.
 127 │     if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
 128 │         if (ctx->state == CLI_STATE_IN_GAME) {
 129 │             client_notice(ctx, "[!] Quitting while in match forfeits the game.\n");
 130 │         }
 131 │         client_notice(ctx, "[*] Disconnecting from server and exiting...\n");
 132 │         *out_running = false;
 133 │         return 0;
 134 │     }
 136 │     if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
 137 │         client_print_help(ctx);
 138 │         return 0;
 139 │     }

// L141–149 · ping tạo payload qua bộ mã hóa và gửi đến socket.
 141 │     if (!strcmp(verb, "ping")) {
 142 │         const char *echo = *args ? args : "hello";
 143 │         char payload[PROTO_MAX_PAYLOAD_SIZE];
 144 │         if (protocol_create_ping(echo, payload, sizeof(payload)) == PROTO_OK &&
 145 │             client_send_msg(ctx->sock_fd, payload) == 0)
 146 │             client_notice(ctx, "[*] Sent PING: '%s' -> Waiting for PONG...\n", echo);
 147 │         else
 148 │             client_notice(ctx, "[-] Failed to send PING\n");
 149 │         return 0;
 150 │     }

// L151–157 · Chuyển lệnh tài khoản, lời mời và tra cứu cho hàm chuyên biệt.
 151 │     if (!strcmp(verb, "register")) return account(ctx, args, false);
 152 │     if (!strcmp(verb, "login")) return account(ctx, args, true);
 153 │     if (!strcmp(verb, "challenge")) return challenge(ctx, args);
 154 │     if (!strcmp(verb, "accept")) return answer_invite(ctx, args, true);
 155 │     if (!strcmp(verb, "decline")) return answer_invite(ctx, args, false);
 156 │     if (!strcmp(verb, "rank") || !strcmp(verb, "leaderboard")) return client_query(ctx, args, true);
 157 │     if (!strcmp(verb, "log")) return client_query(ctx, args, false);

// L158–169 · online hoặc list phát GET_ONLINE sau kiểm tra đăng nhập ở client.
 158 │     if (strcmp(cmd, "online") == 0 || strcmp(cmd, "list") == 0) {
 159 │         if (!ctx->logged_in) {
 160 │             client_notice(ctx, "[!] Please log in first: 'login <username> <password>'.\n");
 161 │             return 0;
 162 │         }
 163 │         uint32_t req_id = ++ctx->req_id_counter;
 164 │         char payload[64];
 165 │         snprintf(payload, sizeof(payload), "GET_ONLINE\t%u\n", req_id);
 166 │         if (client_send_msg(ctx->sock_fd, payload) < 0) {
 167 │             client_notice(ctx, "[-] Failed to request online list.\n");
 168 │         }
 169 │         return 0;
 170 │     }

// L171–172 · move đi thẳng vào client_move. Phần còn lại chuyển cho bộ lệnh trong trận.
 171 │     if (!strcmp(verb, "move")) return client_move(ctx, args);
 172 │     return client_match_command(ctx, cmd);
 173 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m30" name="caro-m30"></a>

### M30. Tạo yêu cầu đi quân và điều khiển ván

[`src/client/commands/match_commands.c`](../src/client/commands/match_commands.c) · 2 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/commands/match_commands.c</summary>

```c
   1 │ /* Lệnh trong ván: xem bàn, đi quân, đầu hàng và xin hòa. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include "net.h"
   6 │ #include <ctype.h>
```

</details>

#### M30.1 · `client_move()`

[`src/client/commands/match_commands.c:9–54`](../src/client/commands/match_commands.c#L9-L54) · Kiểm tra đang có trận được cấp mã. Dùng chung cho chuột, phím và CLI.

<details>
<summary>Đọc mã và giải thích dòng 9–54</summary>

```c
// L9–12 · Kiểm tra đang có trận được cấp mã. Dùng chung cho chuột, phím và CLI.
   8 │ /* Kiểm tra lượt và tọa độ rồi gửi MOVE, chờ máy chủ xác nhận. */
   9 │ int client_move(client_ctx_t *ctx, const char *coord_str) {
  10 │     if (ctx->state != CLI_STATE_IN_GAME || ctx->current_game_id == 0) {
  11 │         client_notice(ctx, "[!] You are not currently in a match. Type 'online' or 'challenge <user>' to start.\n");
  12 │         return 0;
  13 │     }

// L15–19 · Chặn bấm hai lần khi chờ phản hồi và chặn đánh sai lượt ngay tại máy.
  15 │     if (ctx->move_pending) return 0;
  16 │     if (ctx->current_turn != ctx->my_stone) {
  17 │         char opp_st = (ctx->opp_stone == CELL_X) ? 'X' : 'O';
  18 │         client_notice(ctx, "[!] It is not your turn! Waiting for %s [%c] to play.\n", ctx->opponent_name, opp_st);
  19 │         return 0;
  20 │     }

// L22–30 · Chuyển tọa độ. Cố phân biệt sai cú pháp với giá trị nằm ngoài bàn để thông báo
//   đúng.
  22 │     int row = -1, col = -1;
  23 │     if (!client_parse_coordinates(coord_str, &row, &col)) {
  24 │         int r = -1, c = -1;
  25 │         if (sscanf(coord_str, "%d %d", &r, &c) == 2 || sscanf(coord_str, "%d,%d", &r, &c) == 2) {
  26 │             client_notice(ctx, "[!] Coordinates (%d, %d) out of bounds! Valid range is [0..14].\n", r, c);
  27 │         } else {
  28 │             client_notice(ctx, "[!] Invalid coordinates '%s'. Usage: move <row> <col> (e.g. 'move 7 7' or 'move H8')\n", coord_str);
  29 │         }
  30 │         return 0;
  31 │     }

// L33–40 · Xác minh lại biên và ô trống trên bản sao cục bộ.
  33 │     if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
  34 │         client_notice(ctx, "[!] Coordinates (%d, %d) out of bounds! Valid range is [0..14].\n", row, col);
  35 │         return 0;
  36 │     }
  38 │     if (ctx->board[row][col] != CELL_EMPTY) {
  39 │         client_notice(ctx, "[!] Cell (%d, %d) is already occupied! Please choose an empty cell.\n", row, col);
  40 │         return 0;
  41 │     }

// L43–45 · Dựng MOVE gồm mã ván, seq dự kiến, hàng, cột. Không đưa quân tự chọn vào payload.
  43 │     char payload[64];
  44 │     snprintf(payload, sizeof(payload), "MOVE\t%u\t%u\t%d\t%d\n",
  45 │              ctx->current_game_id, ctx->expected_seq, row, col);

// L46–53 · Gửi thành công chỉ đặt move_pending. Việc đổi board nằm ở bộ nhận sự kiện.
  46 │     if (client_send_msg(ctx->sock_fd, payload) == 0) {
  47 │         ctx->move_pending = true;
  48 │         client_notice(ctx, "[*] Move sent: (%d, %d) [Seq #%u] -> Waiting for server confirmation...\n",
  49 │                row, col, ctx->expected_seq);
  50 │     } else {
  51 │         client_notice(ctx, "[-] Failed to send move.\n");
  52 │     }
  53 │     return 0;
  54 │ }
```

</details>

#### M30.2 · `client_match_command()`

[`src/client/commands/match_commands.c:57–110`](../src/client/commands/match_commands.c#L57-L110) · board chỉ in bàn của client. Không cần một lượt gửi mạng.

<details>
<summary>Đọc mã và giải thích dòng 57–110</summary>

```c
// L57–64 · board chỉ in bàn của client. Không cần một lượt gửi mạng.
  56 │ /* Xử lý lệnh xem bàn, đi quân, đầu hàng hoặc xin hòa. */
  57 │ int client_match_command(client_ctx_t *ctx, const char *cmd) {
  58 │     if (strcmp(cmd, "board") == 0) {
  59 │         if (ctx->state != CLI_STATE_IN_GAME && ctx->current_game_id == 0) {
  60 │             client_notice(ctx, "[!] Not currently in an active game.\n");
  61 │             return 0;
  62 │         }
  63 │         client_board_render(ctx);
  64 │         return 0;
  65 │     }

// L66–75 · Phân loại đầu hàng hoặc hòa. Trong ván, một dòng tọa độ như H8 cũng có thể gọi
//   client_move.
  67 │     bool resign = !strcmp(cmd, "resign");
  68 │     bool offer = !strcmp(cmd, "draw") || !strcmp(cmd, "offer_draw") || !strcmp(cmd, "draw offer");
  69 │     bool accept = !strcmp(cmd, "accept_draw") || !strcmp(cmd, "draw accept");
  70 │     bool decline = !strcmp(cmd, "decline_draw") || !strcmp(cmd, "draw decline");
  71 │     if (!resign && !offer && !accept && !decline) {
  72 │         if (ctx->state == CLI_STATE_IN_GAME && isalnum((unsigned char)*cmd))
  73 │             return client_move(ctx, cmd);
  74 │         client_notice(ctx, "[!] Unknown command: '%s'. Type 'help' for available commands.\n", cmd);
  75 │         return 0;
  76 │     }

// L77–85 · Kiểm tra mã ván. Đầu hàng gửi RESIGN và đợi kết quả.
  77 │     if (ctx->state != CLI_STATE_IN_GAME || !ctx->current_game_id) {
  78 │         client_notice(ctx, "[!] Not currently in an active match.\n");
  79 │         return 0;
  80 │     }
  81 │     char payload[64];
  82 │     if (resign) {
  83 │         snprintf(payload, sizeof(payload), "RESIGN\t%u\n", ctx->current_game_id);
  84 │         if (client_send_msg(ctx->sock_fd, payload) == 0)
  85 │             client_notice(ctx, ctx->ui ? "Đang kết thúc ván #%u…" : "[*] Resigning from match #%u...\n", ctx->current_game_id);

// L86–95 · Chặn gửi lặp OFFER_DRAW. Gửi thành công mới đặt cờ đã xin hòa.
  86 │     } else if (offer) {
  87 │         if (ctx->draw_offered_by_me) {
  88 │             client_notice(ctx, "[!] You have already offered a draw. Waiting for opponent response.\n");
  89 │             return 0;
  90 │         }
  91 │         snprintf(payload, sizeof(payload), "OFFER_DRAW\t%u\n", ctx->current_game_id);
  92 │         if (client_send_msg(ctx->sock_fd, payload) == 0) {
  93 │             ctx->draw_offered_by_me = true;
  94 │             client_notice(ctx, ctx->ui ? "Đang chờ %s trả lời." :
  95 │                           "[*] Draw offer sent to %s. Waiting for response...\n", ctx->opponent_name);
  96 │         }

// L97–109 · Chỉ mở nhánh phản hồi khi client thấy lời xin hòa. Gửi DRAW_RESP và xóa cờ nhận
//   đề nghị.
  97 │     } else if (!ctx->draw_offered_to_me) {
  98 │         client_notice(ctx, "[!] No draw offer pending to %s.\n", accept ? "accept" : "decline");
  99 │     } else {
 100 │         snprintf(payload, sizeof(payload), "DRAW_RESP\t%u\t%d\n", ctx->current_game_id, accept);
 101 │         if (client_send_msg(ctx->sock_fd, payload) == 0) {
 102 │             if (accept) client_notice(ctx, ctx->ui ? "Đã đồng ý hòa." : "[*] Accepted draw offer. Concluding match in a draw...\n");
 103 │             else {
 104 │                 client_notice(ctx, ctx->ui ? "Đã từ chối hòa." : "[*] Declined draw offer. Continuing match...\n");
 105 │                 ctx->draw_offered_to_me = false;
 106 │             }
 107 │         }
 108 │     }
 109 │     return 0;
 110 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m31" name="caro-m31"></a>

### M31. Tạo truy vấn xếp hạng và lịch sử

[`src/client/commands/queries.c`](../src/client/commands/queries.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/commands/queries.c</summary>

```c
   1 │ /* Kiểm tra tham số truy vấn trước khi gửi GET_LEADERBOARD hoặc GET_GAME_LOG. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include "net.h"
   6 │ #include <ctype.h>
```

</details>

#### M31.1 · `next_number()`

[`src/client/commands/queries.c:9–22`](../src/client/commands/queries.c#L9-L22) · Duyệt một từ số tiếp theo. Kết quả 0 là hết đối số, 1 là hợp lệ, −1 báo sai.

<details>
<summary>Đọc mã và giải thích dòng 9–22</summary>

```c
// L9–21 · Duyệt một từ số tiếp theo. Kết quả 0 là hết đối số, 1 là hợp lệ, −1 báo sai.
   8 │ /* Đọc số nguyên không dấu tiếp theo và dịch con trỏ qua đối số đó. */
   9 │ static int next_number(const char **args, uint32_t *value) {
  10 │     const char *p = *args;
  11 │     while (isspace((unsigned char)*p)) p++;
  12 │     if (!*p) return 0;
  13 │     const char *start = p;
  14 │     while (*p && !isspace((unsigned char)*p)) p++;
  15 │     size_t n = (size_t)(p - start);
  16 │     char token[64];
  17 │     if (n >= sizeof(token)) return -1;
  18 │     memcpy(token, start, n);
  19 │     token[n] = '\0';
  20 │     *args = p;
  21 │     return protocol_parse_uint32(token, value) ? 1 : -1;
  22 │ }
```

</details>

#### M31.2 · `client_parse_rank_args()`

[`src/client/commands/queries.c:25–40`](../src/client/commands/queries.c#L25-L40) · Chuẩn bị mặc định limit và offset của rank, chấp nhận không có đối số.

<details>
<summary>Đọc mã và giải thích dòng 25–40</summary>

```c
// L25–33 · Chuẩn bị mặc định limit và offset của rank, chấp nhận không có đối số.
  24 │ /* Kiểm tra giới hạn và vị trí bắt đầu của trang xếp hạng. */
  25 │ int client_parse_rank_args(const char *args, uint32_t *limit, uint32_t *offset,
  26 │                            char *err, size_t size) {
  27 │     if (!limit || !offset) return -1;
  28 │     *limit = 10;
  29 │     *offset = 0;
  30 │     if (err && size) *err = '\0';
  31 │     if (!args) return 0;
  32 │     uint32_t extra;
  33 │     const char *reason;

// L34–39 · Đọc tối đa hai số, phân biệt sai trường nào với thừa tham số.
  34 │     if (next_number(&args, limit) < 0) reason = "Invalid limit";
  35 │     else if (next_number(&args, offset) < 0) reason = "Invalid offset";
  36 │     else if (next_number(&args, &extra) != 0) reason = "Too many arguments";
  37 │     else return 0;
  38 │     if (err && size) snprintf(err, size, "%s. Usage: rank [limit] [offset]", reason);
  39 │     return -1;
  40 │ }
```

</details>

#### M31.3 · `client_parse_log_args()`

[`src/client/commands/queries.c:43–56`](../src/client/commands/queries.c#L43-L56) · log yêu cầu một game_id dương. Xác định thiếu, sai hoặc còn đối số thừa trước khi gửi.

<details>
<summary>Đọc mã và giải thích dòng 43–56</summary>

```c
// L43–55 · log yêu cầu một game_id dương. Xác định thiếu, sai hoặc còn đối số thừa trước khi
//   gửi.
  42 │ /* Kiểm tra đối số duy nhất của lệnh xem lịch sử là mã ván dương. */
  43 │ int client_parse_log_args(const char *args, uint32_t *id, char *err, size_t size) {
  44 │     if (!id) return -1;
  45 │     *id = 0;
  46 │     if (err && size) *err = '\0';
  47 │     int status = args ? next_number(&args, id) : 0;
  48 │     uint32_t extra;
  49 │     const char *reason;
  50 │     if (!status) reason = "Missing game_id";
  51 │     else if (status < 0 || !*id) reason = "Invalid game_id";
  52 │     else if (next_number(&args, &extra) != 0) reason = "Too many arguments";
  53 │     else return 0;
  54 │     if (err && size) snprintf(err, size, "%s. Usage: log <game_id>", reason);
  55 │     return -1;
  56 │ }
```

</details>

#### M31.4 · `client_query()`

[`src/client/commands/queries.c:59–105`](../src/client/commands/queries.c#L59-L105) · Từ chối truy vấn tại client khi chưa đăng nhập.

<details>
<summary>Đọc mã và giải thích dòng 59–105</summary>

```c
// L59–63 · Từ chối truy vấn tại client khi chưa đăng nhập.
  58 │ /* Gửi yêu cầu xem bảng xếp hạng hoặc lịch sử sau khi kiểm tra đối số. */
  59 │ int client_query(client_ctx_t *ctx, const char *args, bool ranking) {
  60 │     if (!ctx->logged_in) {
  61 │         client_notice(ctx, "[!] Please log in first: 'login <username> <password>'.\n");
  62 │         fflush(stdout);
  63 │         return 0;
  64 │     }

// L65–85 · Phân tích rank, tăng ID và ghép GET_LEADERBOARD với giới hạn và vị trí bắt đầu.
  65 │     if (ranking) {
  66 │         uint32_t limit = 10;
  67 │         uint32_t offset = 0;
  68 │         char err_buf[256];
  69 │         if (client_parse_rank_args(args, &limit, &offset, err_buf, sizeof(err_buf)) < 0) {
  70 │             client_notice(ctx, "[!] %s\n", err_buf);
  71 │             fflush(stdout);
  72 │             return 0;
  73 │         }
  74 │         uint32_t req_id = ++ctx->req_id_counter;
  75 │         char payload[128];
  76 │         snprintf(payload, sizeof(payload), "GET_LEADERBOARD\t%u\t%u\t%u\n",
  77 │                  (unsigned int)req_id, (unsigned int)limit, (unsigned int)offset);
  78 │         if (client_send_msg(ctx->sock_fd, payload) == 0) {
  79 │             if (ctx->ui) client_notice(ctx, "Đang tải xếp hạng…");
  80 │             else printf("[*] Requesting leaderboard (limit=%u, offset=%u)...\n", limit, offset);
  81 │         } else {
  82 │             client_notice(ctx, "[-] Failed to request leaderboard.\n");
  83 │         }
  84 │         fflush(stdout);
  85 │         return 0;
  86 │     }

// L87–104 · Nhánh log kiểm tra mã ván rồi gửi GET_GAME_LOG với mã truy vấn độc lập.
  87 │     uint32_t gid = 0;
  88 │     char err_buf[256];
  89 │     if (client_parse_log_args(args, &gid, err_buf, sizeof(err_buf)) < 0) {
  90 │         client_notice(ctx, ctx->ui ? "Nhập mã ván hợp lệ." : "[!] %s\n", err_buf);
  91 │         fflush(stdout);
  92 │         return 0;
  93 │     }
  94 │     uint32_t req_id = ++ctx->req_id_counter;
  95 │     char payload[96];
  96 │     snprintf(payload, sizeof(payload), "GET_GAME_LOG\t%u\t%u\n",
  97 │              (unsigned int)req_id, (unsigned int)gid);
  98 │     if (client_send_msg(ctx->sock_fd, payload) == 0) {
  99 │         client_notice(ctx, ctx->ui ? "Đang tải ván #%u…" : "[*] Requesting game log for Match #%u...\n", gid);
 100 │     } else {
 101 │         client_notice(ctx, "[-] Failed to request game log.\n");
 102 │     }
 103 │     fflush(stdout);
 104 │     return 0;
 105 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m32" name="caro-m32"></a>

### M32. Đọc phản hồi và cập nhật phiên

[`src/client/events/events.c`](../src/client/events/events.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/events/events.c</summary>

```c
   1 │ /* Phân loại phản hồi của server và cập nhật tài khoản, lời mời, danh sách online. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include <ctype.h>
   6 │ #include <stdlib.h>
```

</details>

#### M32.1 · `client_strcasecmp()`

[`src/client/events/events.c:9–23`](../src/client/events/events.c#L9-L23) · So khớp tên không phân biệt hoa thường. Xử lý con trỏ NULL rồi chuẩn hóa từng ký tự.

<details>
<summary>Đọc mã và giải thích dòng 9–23</summary>

```c
   8 │ /* So sánh hai chuỗi không phân biệt chữ hoa và chữ thường. */
// L9–22 · So khớp tên không phân biệt hoa thường. Xử lý con trỏ NULL rồi chuẩn hóa từng ký
//   tự.
   9 │ int client_strcasecmp(const char *a, const char *b) {
  10 │     if (a == b) return 0;
  11 │     if (!a) return -1;
  12 │     if (!b) return 1;
  13 │     while (*a && *b) {
  14 │         int ca = tolower((unsigned char)*a);
  15 │         int cb = tolower((unsigned char)*b);
  16 │         if (ca != cb) {
  17 │             return ca - cb;
  18 │         }
  19 │         a++;
  20 │         b++;
  21 │     }
  22 │     return tolower((unsigned char)*a) - tolower((unsigned char)*b);
  23 │ }
```

</details>

#### M32.2 · `client_display_error()`

[`src/client/events/events.c:26–73`](../src/client/events/events.c#L26-L73) · TUI dịch mã lỗi sang thông báo tiếng Việt. Một số mã dùng thêm chuỗi lý do để phân biệt tình huống.

<details>
<summary>Đọc mã và giải thích dòng 26–73</summary>

```c
  25 │ /* Giải thích mã lỗi của máy chủ trên giao diện đang dùng. */
// L26–45 · TUI dịch mã lỗi sang thông báo tiếng Việt. Một số mã dùng thêm chuỗi lý do để phân
//   biệt tình huống.
  26 │ static void client_display_error(client_ctx_t *ctx, int code, const char *err_msg) {
  27 │     if (ctx->ui) {
  28 │         const char *message = err_msg;
  29 │         switch (code) {
  30 │             case 201: message = strstr(err_msg, "locked") ? "Thử lại sau 30 giây." : "Sai tài khoản hoặc mật khẩu."; break;
  31 │             case 202: message = "Tên đã tồn tại. Hãy đăng nhập hoặc đổi tên."; break;
  32 │             case 203: message = "Tài khoản đã đăng nhập ở nơi khác."; break;
  33 │             case 300: message = "Người chơi không còn trực tuyến."; break;
  34 │             case 301: message = strstr(err_msg, "declined") ? "Đối thủ đã từ chối." : "Đối thủ đang bận hoặc đã thoát."; break;
  35 │             case 302: case 303: message = "Lời mời đã hết hiệu lực."; break;
  36 │             case 400: message = strstr(err_msg, "disconnected") ? "Đối thủ mất kết nối. Chờ kết quả…" : "Bạn không ở trong ván này."; break;
  37 │             case 401: message = "Chưa đến lượt bạn."; break;
  38 │             case 402: message = "Ô không hợp lệ."; break;
  39 │             case 404: message = "Không tìm thấy ván."; break;
  40 │             case 501: message = "Lỗi lưu dữ liệu. Vui lòng thử lại."; break;
  41 │         }
  42 │         client_notice(ctx, "%s", message);
  43 │         return;
  44 │     }
  45 │     const char *advice = "";

// L46–72 · CLI đưa gợi ý theo từng họ lỗi rồi in mã và thông báo chi tiết. Lời gợi ý đồng bộ
//   chưa phải một giao thức tự đồng bộ lại.
  46 │     switch (code) {
  47 │         case 100: advice = "Communication framing error. Please retry."; break;
  48 │         case 101: advice = "Unknown command. Type 'help' to see available commands."; break;
  49 │         case 102: advice = "Invalid parameter. Please check coordinates or command syntax."; break;
  50 │         case 200: advice = "You must log in first! Use 'login <user> <pass>'."; break;
  51 │         case 201: advice = "Authentication failed: invalid username or password."; break;
  52 │         case 202: advice = "Username already exists. Please choose another username."; break;
  53 │         case 203: advice = "Account is already active on another connection."; break;
  54 │         case 300: advice = "Target user not found. Type 'online' to see available players."; break;
  55 │         case 301: advice = "Player is busy (already in match or handling another invite)."; break;
  56 │         case 302: advice = "Challenge expired (30-second response timeout)."; break;
  57 │         case 303: advice = "Invalid challenge invitation ID."; break;
  58 │         case 400: advice = "You are not currently in this match."; break;
  59 │         case 401: advice = "Not your turn! Please wait for your opponent to move."; break;
  60 │         case 402: advice = "Illegal move: cell occupied or coordinates out of bounds [0..14]."; break;
  61 │         case 403: advice = "Sequence number mismatch; synchronizing state..."; break;
  62 │         case 404: advice = "Match not found or already concluded."; break;
  63 │         case 500: advice = "Internal server error. Please try again."; break;
  64 │         case 501: advice = "Database operation error."; break;
  65 │         default:  advice = ""; break;
  66 │     }
  68 │     printf("\n[-] SERVER ERROR %d: %s\n", code, (err_msg && *err_msg) ? err_msg : "Error");
  69 │     if (advice[0] != '\0') {
  70 │         printf("    -> %s\n", advice);
  71 │     }
  72 │     fflush(stdout);
  73 │ }
```

</details>

#### M32.3 · `client_display_online_list()`

[`src/client/events/events.c:76–108`](../src/client/events/events.c#L76-L108) · Đọc số người trong ONLINE_LIST và xử lý danh sách trống.

<details>
<summary>Đọc mã và giải thích dòng 76–108</summary>

```c
  75 │ /* In tên và trạng thái của người đang trực tuyến trên CLI. */
// L76–91 · Đọc số người trong ONLINE_LIST và xử lý danh sách trống.
  76 │ static void client_display_online_list(const protocol_msg_t *msg) {
  77 │     int count = 0;
  78 │     if (msg->token_count > 2) {
  79 │         count = atoi(msg->tokens[2]);
  80 │     }
  81 │     printf("\n======================================================\n");
  82 │     printf("              ONLINE USERS (Total: %d)                \n", count);
  83 │     printf("======================================================\n");
  84 │     printf("  %-24s | %-15s\n", "Username", "Status");
  85 │     printf("------------------------------------------------------\n");
  87 │     if (msg->token_count <= 3 || count == 0) {
  88 │         printf("  (No other users online)\n");
  89 │     } else {
  90 │         for (int i = 3; i < msg->token_count; ++i) {
  91 │             char entry[64];

// L92–107 · Duyệt các trường tên kèm trạng thái, tách chúng tại dấu hai chấm cho màn hình
//   CLI.
  92 │             strncpy(entry, msg->tokens[i], sizeof(entry) - 1);
  93 │             entry[sizeof(entry) - 1] = '\0';
  95 │             char *colon = strchr(entry, ':');
  96 │             if (colon) {
  97 │                 *colon = '\0';
  98 │                 const char *uname = entry;
  99 │                 const char *st = colon + 1;
 100 │                 printf("  %-24s | %-15s\n", uname, st);
 101 │             } else {
 102 │                 printf("  %-24s |\n", entry);
 103 │             }
 104 │         }
 105 │     }
 106 │     printf("======================================================\n\n");
 107 │     fflush(stdout);
 108 │ }
```

</details>

#### M32.4 · `client_display_server_message()`

[`src/client/events/events.c:111–306`](../src/client/events/events.c#L111-L306) · Điểm nhận một payload từ read_server. Nếu parser từ chối, CLI có thể in chuỗi thô rồi bỏ qua.

<details>
<summary>Đọc mã và giải thích dòng 111–306</summary>

```c
 110 │ /* Phân tích phản hồi máy chủ và cập nhật trạng thái máy khách. */
// L111–116 · Điểm nhận một payload từ read_server. Nếu parser từ chối, CLI có thể in chuỗi
//   thô rồi bỏ qua.
 111 │ void client_display_server_message(client_ctx_t *ctx, const char *payload, size_t len) {
 112 │     protocol_msg_t msg;
 113 │     int parse_res = protocol_parse_msg(payload, len, &msg);
 114 │     if (parse_res != PROTO_OK) {
 115 │         if (!ctx->ui) printf("\n[SERVER RAW] %.*s\n", (int)len, payload);
 116 │         return;
 117 │     }

// L119–137 · Khi có TUI, cập nhật phần hiển thị trước khi switch chung thay đổi trạng thái.
//   PONG được nhận ở đây.
 119 │ #ifdef CARO_TUI
 120 │     if (ctx->ui) {
 121 │         if (msg.cmd == CMD_GAME_START) ctx->clock = (client_clock_t){0};
 122 │         if (msg.cmd == CMD_CLOCK && ctx->state == CLI_STATE_IN_GAME &&
 123 │             msg.game_id == ctx->current_game_id)
 124 │             client_clock_sync(&ctx->clock, &msg);
 125 │         tui_event(ctx, &msg);
 126 │     }
 127 │ #endif
 128 │     switch (msg.cmd) {
 129 │         case CMD_CLOCK:
 130 │             if (!ctx->ui && msg.game_id == ctx->current_game_id && msg.data.clock.active != '-')
 131 │                 printf("[CLOCK] X: %us | O: %us | turn: %c\n", (msg.data.clock.x_ms + 999) / 1000,
 132 │                        (msg.data.clock.o_ms + 999) / 1000, msg.data.clock.active);
 133 │             break;
 134 │         case CMD_PONG: {
 135 │             const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
 136 │             client_notice(ctx, "\n[SERVER] PONG: %s\n", echo_str);
 137 │             break;
 138 │         }

// L140–153 · Phân biệt lỗi có tham chiếu với dạng ngắn, lấy mã và lời mô tả.
 140 │         case CMD_ERR: {
 141 │             int code = 0;
 142 │             const char *err_text = "";
 143 │             if (msg.token_count >= 4) {
 144 │                 code = atoi(msg.tokens[2]);
 145 │                 err_text = msg.tokens[3];
 146 │             } else if (msg.token_count == 3) {
 147 │                 code = atoi(msg.tokens[1]);
 148 │                 err_text = msg.tokens[2];
 149 │             } else if (msg.token_count == 2) {
 150 │                 code = atoi(msg.tokens[1]);
 151 │             }
 153 │             client_display_error(ctx, code, err_text);

// L154–157 · Nếu lỗi phù hợp ván đang chờ, gỡ move_pending để cho phép thao tác tiếp.
 154 │             if (ctx->move_pending && (!msg.request_id || msg.request_id == ctx->current_game_id))
 155 │                 ctx->move_pending = false;
 157 │             /* Reset invite state on invite error / timeout / server DB error */

// L158–166 · Giải phóng trạng thái lời mời cho các lỗi liên quan, xóa ID đang chờ.
 158 │             if (ctx->state == CLI_STATE_IN_INVITE &&
 159 │                 (code == ERR_DATABASE || code == ERR_INTERNAL_SERVER ||
 160 │                  !ctx->pending_invite_id || !msg.request_id || msg.request_id == ctx->pending_invite_id)) {
 161 │                 if (code == ERR_INVITE_EXPIRED || code == ERR_INVITE_INVALID ||
 162 │                     code == ERR_USER_BUSY || code == ERR_USER_NOT_FOUND ||
 163 │                     code == ERR_DATABASE || code == ERR_INTERNAL_SERVER) {
 164 │                     ctx->state = ctx->logged_in ? CLI_STATE_IN_LOBBY : CLI_STATE_UNAUTHENTICATED;
 165 │                     ctx->pending_invite_id = 0;
 166 │                     ctx->pending_user[0] = '\0';
 167 │                 }
 168 │             }

// L169–179 · Dọn dấu lệnh chờ và truy vấn CLI có tham chiếu tương ứng.
 169 │             if (ctx->last_pending_cmd != CMD_UNKNOWN) {
 170 │                 ctx->last_pending_cmd = CMD_UNKNOWN;
 171 │             }
 172 │             if (ctx->lb_active && (msg.request_id == 0 || msg.request_id == ctx->lb_req_id)) {
 173 │                 ctx->lb_active = false;
 174 │             }
 175 │             if (ctx->glog_active && (msg.request_id == 0 || msg.request_id == ctx->glog_req_id)) {
 176 │                 ctx->glog_active = false;
 177 │             }
 178 │             fflush(stdout);
 179 │             break;
 180 │         }

// L182–186 · Phân loại OK dựa vào last_pending_cmd. Thiết kế này phù hợp với thao tác chờ
//   xong từng lệnh.
 182 │         case CMD_OK: {
 183 │             const char *req_id_str = (msg.token_count > 1) ? msg.tokens[1] : "0";
 184 │             uint32_t req_id = (uint32_t)strtoul(req_id_str, NULL, 10);
 186 │             /* 1. Login OK: OK\t<req_id>\t<user_id>\t<points>\t<wins>\t<draws>\t<losses>\n */

// L187–210 · LOGIN thành công lưu ID, tên, điểm và thành tích, chuyển sang sảnh.
 187 │             if (ctx->last_pending_cmd == CMD_LOGIN && msg.token_count >= 6) {
 188 │                 ctx->logged_in = true;
 189 │                 ctx->state = CLI_STATE_IN_LOBBY;
 190 │                 ctx->user_id = (uint32_t)strtoul(msg.tokens[2], NULL, 10);
 191 │                 if (ctx->pending_username[0] != '\0') {
 192 │                     memcpy(ctx->username, ctx->pending_username, sizeof(ctx->username));
 193 │                     ctx->username[sizeof(ctx->username) - 1] = '\0';
 194 │                     ctx->pending_username[0] = '\0';
 195 │                 }
 196 │                 ctx->points = atoi(msg.tokens[3]);
 197 │                 ctx->wins = atoi(msg.tokens[4]);
 198 │                 ctx->draws = atoi(msg.tokens[5]);
 199 │                 ctx->losses = (msg.token_count > 6) ? atoi(msg.tokens[6]) : 0;
 200 │                 ctx->last_pending_cmd = CMD_UNKNOWN;
 201 │                 if (ctx->ui) break;
 203 │                 printf("\n======================================================================\n");
 204 │                 printf("  [+] LOGIN SUCCESSFUL! Welcome, %s (UID: %u)\n", ctx->username, ctx->user_id);
 205 │                 printf("  [STATS] Points: %d | Wins: %d | Draws: %d | Losses: %d\n",
 206 │                        ctx->points, ctx->wins, ctx->draws, ctx->losses);
 207 │                 printf("  Type 'online' to view players, or 'challenge <user>' to play Caro!\n");
 208 │                 printf("======================================================================\n\n");
 209 │             }
 210 │             /* 2. Register OK: OK\t<req_id>\t<user_id>\t<username>\n */

// L211–226 · REGISTER thành công hiển thị thông báo để người chơi thực hiện LOGIN riêng.
 211 │             else if (ctx->last_pending_cmd == CMD_REGISTER && msg.token_count >= 4) {
 212 │                 uint32_t uid = (uint32_t)strtoul(msg.tokens[2], NULL, 10);
 213 │                 const char *uname = msg.tokens[3];
 214 │                 ctx->last_pending_cmd = CMD_UNKNOWN;
 215 │                 if (ctx->ui) {
 216 │                     client_notice(ctx, "Đã tạo tài khoản. Chọn Đăng nhập để vào sảnh.");
 217 │                     break;
 218 │                 }
 220 │                 printf("\n======================================================================\n");
 221 │                 printf("  [+] REGISTRATION SUCCESSFUL!\n");
 222 │                 printf("  Account '%s' created with User ID #%u.\n", uname, uid);
 223 │                 printf("  You can now log in using: login %s <password>\n", uname);
 224 │                 printf("======================================================================\n\n");
 225 │             }
 226 │             /* 3. Challenge OK (sent to challenger upon dispatching invite) */

// L227–239 · OK của CHALLENGE chuyển sang trạng thái đợi đối phương. OK khác được in theo ID.
 227 │             else if (ctx->last_pending_cmd == CMD_CHALLENGE) {
 228 │                 ctx->state = CLI_STATE_IN_INVITE;
 229 │                 ctx->last_pending_cmd = CMD_UNKNOWN;
 230 │                 if (ctx->ui) break;
 232 │                 printf("\n[*] Challenge invitation dispatched to '%s'. Waiting for response (30s timeout)...\n",
 233 │                        ctx->pending_user);
 234 │             }
 235 │             /* 4. Generic OK */
 236 │             else {
 237 │                 if (!ctx->ui) printf("\n[SERVER] OK (request_id=%u)\n", req_id);
 238 │             }
 239 │             break;
 240 │         }

// L242–251 · Chỉ CHALLENGE_END trùng ID lời mời đang nhận mới được xóa nó và đưa về sảnh.
 242 │         case CMD_CHALLENGE_END:
 243 │             if (ctx->state == CLI_STATE_IN_INVITE && ctx->pending_invite_id == msg.request_id) {
 244 │                 ctx->pending_invite_id = 0;
 245 │                 ctx->pending_user[0] = '\0';
 246 │                 ctx->state = CLI_STATE_IN_LOBBY;
 247 │                 bool expired = !strcmp(msg.tokens[2], "EXPIRED");
 248 │                 if (ctx->ui) client_notice(ctx, "%s", expired ? "Lời mời đã hết hạn." : "Người mời đã thoát.");
 249 │                 else printf("\n[*] Invitation %s. Back in lobby.\n", expired ? "expired" : "cancelled");
 250 │             }
 251 │             break;

// L253–275 · Lưu invite_id và tên đối thủ khi có CHALLENGE_REQ. Chuẩn bị nút xác nhận nếu
//   không đang chơi.
 253 │         case CMD_CHALLENGE_REQ: {
 254 │             if (msg.token_count >= 4) {
 255 │                 uint32_t inv_id = (uint32_t)strtoul(msg.tokens[1], NULL, 10);
 256 │                 const char *challenger_uid = msg.tokens[2];
 257 │                 const char *challenger_name = msg.tokens[3];
 259 │                 ctx->pending_invite_id = inv_id;
 260 │                 strncpy(ctx->pending_user, challenger_name, sizeof(ctx->pending_user) - 1);
 261 │                 ctx->pending_user[sizeof(ctx->pending_user) - 1] = '\0';
 262 │                 if (ctx->state != CLI_STATE_IN_GAME) {
 263 │                     ctx->state = CLI_STATE_IN_INVITE;
 264 │                 }
 265 │                 if (ctx->ui) break;
 267 │                 printf("\n======================================================================\n");
 268 │                 printf("  [!] INCOMING CHALLENGE: Player '%s' (UID #%s) has challenged you!\n",
 269 │                        challenger_name, challenger_uid);
 270 │                 printf("      Invite ID: %u (Expires in 30 seconds)\n", inv_id);
 271 │                 printf("      -> Type 'accept' (or 'accept %u') to accept and play\n", inv_id);
 272 │                 printf("      -> Type 'decline' (or 'decline %u') to decline\n", inv_id);
 273 │                 printf("======================================================================\n\n");
 274 │             }
 275 │             break;
 276 │         }

// L278–288 · Các sự kiện của trận chuyển đến client_match_event, danh sách online có nhánh
//   CLI riêng.
 278 │         case CMD_GAME_START:
 279 │         case CMD_MOVE_ACK:
 280 │         case CMD_MOVE_BROADCAST:
 281 │         case CMD_OFFER_DRAW:
 282 │         case CMD_DRAW_RESP:
 283 │         case CMD_GAME_OVER:
 284 │             client_match_event(ctx, &msg);
 285 │             break;
 286 │         case CMD_ONLINE_LIST: {
 287 │             if (!ctx->ui) client_display_online_list(&msg);
 288 │             break;
 289 │         }

// L291–305 · CLI nhận các khung xếp hạng, lịch sử. STATS_UPDATE đi qua logic cập nhật chung
//   cả với TUI.
 291 │         case CMD_LEADERBOARD_HDR:
 292 │         case CMD_LEADERBOARD_ROW:
 293 │         case CMD_LEADERBOARD_END:
 294 │         case CMD_GAME_LOG_HDR:
 295 │         case CMD_GAME_LOG_MOVE:
 296 │         case CMD_GAME_LOG_END:
 297 │         case CMD_STATS_UPDATE:
 298 │             if (!ctx->ui || msg.cmd == CMD_STATS_UPDATE) client_query_event(ctx, &msg);
 299 │             break;
 300 │         default: {
 301 │             if (!ctx->ui) printf("\n[SERVER] %s\n", msg.raw_payload);
 302 │             break;
 303 │         }
 304 │     }
 305 │     fflush(stdout);
 306 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m33" name="caro-m33"></a>

### M33. Đồng bộ hai bản sao của ván

[`src/client/events/match_events.c`](../src/client/events/match_events.c) · 2 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/events/match_events.c</summary>

```c
   1 │ /* Cập nhật bàn cờ từ phản hồi của server. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include <stdlib.h>
```

</details>

#### M33.1 · `client_display_game_over()`

[`src/client/events/match_events.c:8–29`](../src/client/events/match_events.c#L8-L29) · CLI in kết quả theo hòa, tên người thắng hoặc trường hợp còn lại. Đọc thêm trường reason để hiểu nguyên nhân.

<details>
<summary>Đọc mã và giải thích dòng 8–29</summary>

```c
// L8–28 · CLI in kết quả theo hòa, tên người thắng hoặc trường hợp còn lại. Đọc thêm trường
//   reason để hiểu nguyên nhân.
   7 │ /* In kết quả và lý do kết thúc ván trên CLI. */
   8 │ static void client_display_game_over(const client_ctx_t *ctx, const char *outcome,
   9 │                                      const char *winner_name, const char *reason) {
  10 │     printf("\n**********************************************************************\n");
  11 │     if (outcome && strcmp(outcome, "DRAW") == 0) {
  12 │         printf("*                       *** MATCH DRAW ***                           *\n");
  13 │         printf("*  Match #%-6u ended in a DRAW                                       *\n", ctx->current_game_id);
  14 │         printf("*  Reason: %-58s*\n", reason ? reason : "Draw agreement or full board");
  15 │     } else if (ctx->logged_in && winner_name && client_strcasecmp(winner_name, ctx->username) == 0) {
  16 │         printf("*                        *** YOU WON! ***                            *\n");
  17 │         printf("*  Congratulations, %-15s! You won Match #%-6u             *\n", ctx->username, ctx->current_game_id);
  18 │         printf("*  Reason: %-58s*\n", reason ? reason : "Victory condition met");
  19 │     } else {
  20 │         printf("*                        *** YOU LOST ***                            *\n");
  21 │         printf("*  Winner: %-20s  Match #%-6u                        *\n",
  22 │                winner_name ? winner_name : "Opponent", ctx->current_game_id);
  23 │         printf("*  Reason: %-58s*\n", reason ? reason : "Match concluded");
  24 │         printf("*  Better luck next time!                                            *\n");
  25 │     }
  26 │     printf("**********************************************************************\n");
  27 │     printf("[*] Returned to lobby. Type 'online' to view players, or 'challenge <user>' to play again.\n\n");
  28 │     fflush(stdout);
  29 │ }
```

</details>

#### M33.2 · `client_match_event()`

[`src/client/events/match_events.c:32–148`](../src/client/events/match_events.c#L32-L148) · Phân loại sự kiện theo enum. GAME_START cho biết ID ván, quân của mình và tên đối phương.

<details>
<summary>Đọc mã và giải thích dòng 32–148</summary>

```c
// L32–46 · Phân loại sự kiện theo enum. GAME_START cho biết ID ván, quân của mình và tên đối
//   phương.
  31 │ /* Cập nhật bàn cờ, lượt đi và trạng thái ván theo thông báo máy chủ. */
  32 │ void client_match_event(client_ctx_t *ctx, const protocol_msg_t *msg) {
  33 │     switch (msg->cmd) {
  34 │         case CMD_GAME_START: {
  35 │             if (msg->token_count >= 4) {
  36 │                 ctx->current_game_id = msg->game_id;
  37 │                 char stone_char = msg->tokens[2][0];
  38 │                 if (stone_char == 'X' || stone_char == 'x') {
  39 │                     ctx->my_stone = CELL_X;
  40 │                     ctx->opp_stone = CELL_O;
  41 │                 } else {
  42 │                     ctx->my_stone = CELL_O;
  43 │                     ctx->opp_stone = CELL_X;
  44 │                 }
  45 │                 strncpy(ctx->opponent_name, msg->tokens[3], sizeof(ctx->opponent_name) - 1);
  46 │                 ctx->opponent_name[sizeof(ctx->opponent_name) - 1] = '\0';

// L48–56 · Xóa bàn cũ, lấy X đi trước, seq đầu là 1, gỡ lời mời và trạng thái chờ.
  48 │                 client_board_reset(ctx);
  49 │                 ctx->expected_seq = 1;
  50 │                 ctx->current_turn = CELL_X;
  51 │                 ctx->state = CLI_STATE_IN_GAME;
  52 │                 ctx->pending_invite_id = 0;
  53 │                 ctx->pending_user[0] = '\0';
  54 │                 ctx->draw_offered_by_me = false;
  55 │                 ctx->draw_offered_to_me = false;
  56 │                 ctx->move_pending = false;

// L57–69 · TUI sẽ vẽ qua vòng tương tác. CLI in thông tin trận và bàn.
  57 │                 if (ctx->ui) break;
  59 │                 printf("\n======================================================================\n");
  60 │                 printf("  [+] MATCH STARTED! Match #%u\n", ctx->current_game_id);
  61 │                 printf("      Opponent : %s\n", ctx->opponent_name);
  62 │                 printf("      Your Role: %c (%s)\n",
  63 │                        (ctx->my_stone == CELL_X) ? 'X' : 'O',
  64 │                        (ctx->my_stone == CELL_X) ? "Plays First" : "Plays Second");
  65 │                 printf("======================================================================\n");
  67 │                 client_board_render(ctx);
  68 │             }
  69 │             break;
  70 │         }

// L72–85 · MOVE_ACK đúng game_id áp quân của chính mình, tăng số kỳ vọng, chuyển lượt cho đối
//   thủ và hạ cờ chờ.
  72 │         case CMD_MOVE_ACK: {
  73 │             if (ctx->state == CLI_STATE_IN_GAME && msg->game_id == ctx->current_game_id) {
  74 │                 client_board_apply_move(ctx, msg->seq, ctx->my_stone, msg->move_row, msg->move_col);
  75 │                 ctx->expected_seq = msg->seq + 1;
  76 │                 ctx->current_turn = ctx->opp_stone;
  77 │                 ctx->move_pending = false;
  78 │                 if (ctx->ui) break;
  80 │                 client_board_render(ctx);
  81 │                 printf("[+] Move acknowledged: [%c] placed at (%d, %d). Waiting for %s...\n",
  82 │                        (ctx->my_stone == CELL_X) ? 'X' : 'O',
  83 │                        msg->move_row, msg->move_col, ctx->opponent_name);
  84 │             }
  85 │             break;
  86 │         }

// L88–101 · MOVE_BROADCAST cùng bố cục, nhưng đặt quân đối thủ và trả lượt về mình. Hàm dùng
//   seq nhận được cộng 1.
  88 │         case CMD_MOVE_BROADCAST: {
  89 │             if (ctx->state == CLI_STATE_IN_GAME && msg->game_id == ctx->current_game_id) {
  90 │                 client_board_apply_move(ctx, msg->seq, ctx->opp_stone, msg->move_row, msg->move_col);
  91 │                 ctx->expected_seq = msg->seq + 1;
  92 │                 ctx->current_turn = ctx->my_stone;
  93 │                 if (ctx->ui) break;
  95 │                 client_board_render(ctx);
  96 │                 printf("[*] Opponent %s played [%c] at (%d, %d). YOUR TURN!\n",
  97 │                        ctx->opponent_name,
  98 │                        (ctx->opp_stone == CELL_X) ? 'X' : 'O',
  99 │                        msg->move_row, msg->move_col);
 100 │             }
 101 │             break;
 102 │         }

// L104–114 · Khi đối phương xin hòa đúng trận, bật trạng thái chờ người dùng trả lời.
 104 │         case CMD_OFFER_DRAW: {
 105 │             if (ctx->state == CLI_STATE_IN_GAME && msg->game_id == ctx->current_game_id) {
 106 │                 ctx->draw_offered_to_me = true;
 107 │                 if (ctx->ui) break;
 108 │                 printf("\n======================================================================\n");
 109 │                 printf("  [!] DRAW OFFER: Opponent '%s' has offered a draw!\n", ctx->opponent_name);
 110 │                 printf("      -> Type 'accept_draw' (or 'draw accept') to accept the draw\n");
 111 │                 printf("      -> Type 'decline_draw' (or 'draw decline') to decline\n");
 112 │                 printf("======================================================================\n\n");
 113 │             }
 114 │             break;
 115 │         }

// L117–126 · DRAW_RESP giải phóng cờ mình đã đề nghị hòa và thông báo kết quả phản hồi.
 117 │         case CMD_DRAW_RESP: {
 118 │             if (ctx->state == CLI_STATE_IN_GAME) {
 119 │                 ctx->draw_offered_by_me = false;
 120 │                 if (ctx->ui) {
 121 │                     client_notice(ctx, "Đối thủ từ chối hòa.");
 122 │                     break;
 123 │                 }
 124 │                 printf("\n[-] Opponent %s declined your draw offer. Match continues!\n\n", ctx->opponent_name);
 125 │             }
 126 │             break;
 127 │         }

// L129–146 · GAME_OVER lấy kết quả, người thắng và lý do, sau đó dọn cờ và mã ván để trở lại
//   sảnh.
 129 │         case CMD_GAME_OVER: {
 130 │             const char *outcome = (msg->token_count > 2) ? msg->tokens[2] : "OVER";
 131 │             const char *winner = (msg->token_count > 3) ? msg->tokens[3] : "NONE";
 132 │             const char *reason = (msg->token_count > 4) ? msg->tokens[4] : "CONCLUDED";
 134 │             if (!ctx->ui) client_display_game_over(ctx, outcome, winner, reason);
 135 │             ctx->move_pending = false;
 136 │             ctx->pending_invite_id = 0;
 137 │             ctx->pending_user[0] = '\0';
 139 │             ctx->state = ctx->logged_in ? CLI_STATE_IN_LOBBY : CLI_STATE_UNAUTHENTICATED;
 140 │             ctx->current_game_id = 0;
 141 │             ctx->draw_offered_by_me = false;
 142 │             ctx->draw_offered_to_me = false;
 143 │             break;
 144 │         }
 146 │         default: break;
 147 │     }
 148 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m34" name="caro-m34"></a>

### M34. Nhận kết quả gồm nhiều khung trên CLI

[`src/client/events/query_events.c`](../src/client/events/query_events.c) · 1 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/events/query_events.c</summary>

```c
   1 │ /* Hiển thị bảng xếp hạng, lịch sử nước đi và thống kê người chơi. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include <stdlib.h>
```

</details>

#### M34.1 · `client_query_event()`

[`src/client/events/query_events.c:8–177`](../src/client/events/query_events.c#L8-L177) · Dùng thông điệp mở đầu để lưu ID, tổng người, offset và số hàng dự kiến cho trang.

<details>
<summary>Đọc mã và giải thích dòng 8–177</summary>

```c
// L8–23 · Dùng thông điệp mở đầu để lưu ID, tổng người, offset và số hàng dự kiến cho trang.
   7 │ /* Nhận từng phần của bảng xếp hạng, lịch sử và cập nhật thành tích. */
   8 │ void client_query_event(client_ctx_t *ctx, const protocol_msg_t *msg) {
   9 │     switch (msg->cmd) {
  10 │         case CMD_LEADERBOARD_HDR: {
  11 │             ctx->lb_active = true;
  12 │             ctx->lb_req_id = msg->request_id;
  13 │             ctx->lb_total = msg->data.leaderboard_hdr.total;
  14 │             ctx->lb_offset = msg->data.leaderboard_hdr.offset;
  15 │             ctx->lb_expected_count = msg->data.leaderboard_hdr.count;
  16 │             ctx->lb_received_rows = 0;
  18 │             printf("\n======================================================================\n");
  19 │             printf("  LEADERBOARD (Total: %u | Offset: %u | Showing: %u)\n",
  20 │                    (unsigned int)ctx->lb_total,
  21 │                    (unsigned int)ctx->lb_offset,
  22 │                    (unsigned int)ctx->lb_expected_count);
  23 │             printf("======================================================================\n");

// L24–32 · Trang rỗng có cách hiển thị riêng. Luồng vẫn cần END.
  24 │             if (ctx->lb_expected_count == 0) {
  25 │                 printf("  (No leaderboard entries in this range)\n");
  26 │             } else {
  27 │                 printf("  %-6s | %-24s | %-6s | %-5s | %-5s | %-5s\n",
  28 │                        "Rank", "Username", "Points", "W", "D", "L");
  29 │                 printf("----------------------------------------------------------------------\n");
  30 │             }
  31 │             fflush(stdout);
  32 │             break;
  33 │         }

// L35–47 · Chỉ in dòng có cùng request_id khi đang nhận bảng, tăng bộ đếm thực tế.
  35 │         case CMD_LEADERBOARD_ROW: {
  36 │             if (ctx->lb_active && msg->request_id == ctx->lb_req_id) {
  37 │                 ctx->lb_received_rows++;
  38 │             }
  39 │             printf("  #%-5u | %-24s | %-6u | %-5u | %-5u | %-5u\n",
  40 │                    (unsigned int)msg->data.leaderboard_row.rank,
  41 │                    msg->data.leaderboard_row.username,
  42 │                    (unsigned int)msg->data.leaderboard_row.points,
  43 │                    (unsigned int)msg->data.leaderboard_row.wins,
  44 │                    (unsigned int)msg->data.leaderboard_row.draws,
  45 │                    (unsigned int)msg->data.leaderboard_row.losses);
  46 │             fflush(stdout);
  47 │             break;
  48 │         }

// L50–75 · Kết thúc đúng ID thì hiển thị tóm tắt và giải phóng trạng thái nhận.
  50 │         case CMD_LEADERBOARD_END: {
  51 │             uint32_t shown = msg->data.leaderboard_end.count;
  52 │             printf("----------------------------------------------------------------------\n");
  53 │             if (ctx->lb_active && msg->request_id == ctx->lb_req_id) {
  54 │                 if (ctx->lb_total == 0) {
  55 │                     printf("  Leaderboard is empty (0 players).\n");
  56 │                 } else if (shown == 0) {
  57 │                     printf("  Showing 0 of %u players (offset %u).\n",
  58 │                            (unsigned int)ctx->lb_total,
  59 │                            (unsigned int)ctx->lb_offset);
  60 │                 } else {
  61 │                     uint32_t start_rank = ctx->lb_offset + 1;
  62 │                     uint32_t end_rank = ctx->lb_offset + shown;
  63 │                     printf("  Showing %u of %u players (ranks %u-%u).\n",
  64 │                            (unsigned int)shown,
  65 │                            (unsigned int)ctx->lb_total,
  66 │                            (unsigned int)start_rank,
  67 │                            (unsigned int)end_rank);
  68 │                 }
  69 │                 ctx->lb_active = false;
  70 │             } else {
  71 │                 printf("  End of Leaderboard (%u entries).\n", (unsigned int)shown);
  72 │             }
  73 │             printf("======================================================================\n\n");
  74 │             fflush(stdout);
  75 │             break;
  76 │         }

// L78–104 · Tiêu đề lịch sử giữ cả request_id và game_id. Xóa bộ đếm nhận của lần trước.
  78 │         case CMD_GAME_LOG_HDR: {
  79 │             ctx->glog_active = true;
  80 │             ctx->glog_req_id = msg->request_id;
  81 │             ctx->glog_game_id = msg->game_id;
  82 │             ctx->glog_expected_moves = msg->data.game_log_hdr.total_moves;
  83 │             ctx->glog_received_moves = 0;
  85 │             const char *title = (msg->request_id == 0) ? "END-OF-GAME LOG" : "GAME LOG";
  86 │             const char *outcome = msg->data.game_log_hdr.outcome[0] ? msg->data.game_log_hdr.outcome : "NONE";
  87 │             const char *winner = msg->data.game_log_hdr.winner[0] ? msg->data.game_log_hdr.winner : "NONE";
  88 │             const char *reason = msg->data.game_log_hdr.reason[0] ? msg->data.game_log_hdr.reason : "NONE";
  90 │             printf("\n======================================================================\n");
  91 │             printf("  %s | Match #%u\n", title, (unsigned int)msg->game_id);
  92 │             printf("======================================================================\n");
  93 │             printf("  Players     : %s [X]  vs  %s [O]\n",
  94 │                    msg->data.game_log_hdr.player_x,
  95 │                    msg->data.game_log_hdr.player_o);
  96 │             printf("  Status      : %s | Outcome: %s\n",
  97 │                    msg->data.game_log_hdr.status,
  98 │                    outcome);
  99 │             printf("  Winner      : %s | Reason: %s\n",
 100 │                    winner,
 101 │                    reason);
 102 │             printf("  Total Moves : %u\n",
 103 │                    (unsigned int)msg->data.game_log_hdr.total_moves);
 104 │             printf("----------------------------------------------------------------------\n");

// L105–113 · Có thể có ván chấm dứt mà chưa ai đi. In thông báo thay cho danh sách.
 105 │             if (msg->data.game_log_hdr.total_moves == 0) {
 106 │                 printf("  (No moves recorded in this match)\n");
 107 │             } else {
 108 │                 printf("  %-4s | %-5s | %-20s | %-10s | %s\n",
 109 │                        "Seq", "Stone", "Player", "Coord", "Timestamp");
 110 │                 printf("----------------------------------------------------------------------\n");
 111 │             }
 112 │             fflush(stdout);
 113 │             break;
 114 │         }

// L116–131 · Từng GAME_LOG_MOVE được xét theo cả ID yêu cầu và ID ván trước khi in.
 116 │         case CMD_GAME_LOG_MOVE: {
 117 │             if (ctx->glog_active &&
 118 │                 msg->request_id == ctx->glog_req_id &&
 119 │                 msg->game_id == ctx->glog_game_id) {
 120 │                 ctx->glog_received_moves++;
 121 │             }
 122 │             char coord_buf[32];
 123 │             snprintf(coord_buf, sizeof(coord_buf), "(%d, %d)", msg->move_row, msg->move_col);
 124 │             printf("  #%-3u | %-5s | %-20s | %-10s | %s\n",
 125 │                    (unsigned int)msg->seq,
 126 │                    msg->data.game_log_move.stone,
 127 │                    msg->data.game_log_move.username,
 128 │                    coord_buf,
 129 │                    msg->data.game_log_move.created_at);
 130 │             fflush(stdout);
 131 │             break;
 132 │         }

// L134–146 · GAME_LOG_END khớp thì hạ cờ đang nhận lịch sử.
 134 │         case CMD_GAME_LOG_END: {
 135 │             printf("----------------------------------------------------------------------\n");
 136 │             printf("  End of Game Log (Match #%u, %u moves)\n",
 137 │                    (unsigned int)msg->game_id,
 138 │                    (unsigned int)msg->data.game_log_end.total_moves);
 139 │             printf("======================================================================\n\n");
 140 │             if (ctx->glog_active &&
 141 │                 msg->request_id == ctx->glog_req_id &&
 142 │                 msg->game_id == ctx->glog_game_id) {
 143 │                 ctx->glog_active = false;
 144 │             }
 145 │             fflush(stdout);
 146 │             break;
 147 │         }

// L149–175 · STATS_UPDATE có user_id của chính client đang đăng nhập mới được ghi vào điểm và
//   thống kê.
 149 │         case CMD_STATS_UPDATE: {
 150 │             if (ctx->logged_in && msg->data.stats_update.user_id == ctx->user_id) {
 151 │                 ctx->points = (int)msg->data.stats_update.points;
 152 │                 ctx->wins   = (int)msg->data.stats_update.wins;
 153 │                 ctx->draws  = (int)msg->data.stats_update.draws;
 154 │                 ctx->losses = (int)msg->data.stats_update.losses;
 155 │                 if (ctx->ui) break;
 156 │                 printf("\n[STATS UPDATED] %s (UID: %u) -> Points: %u | Wins: %u | Draws: %u | Losses: %u\n",
 157 │                        ctx->username[0] ? ctx->username : "Player",
 158 │                        (unsigned int)msg->data.stats_update.user_id,
 159 │                        (unsigned int)msg->data.stats_update.points,
 160 │                        (unsigned int)msg->data.stats_update.wins,
 161 │                        (unsigned int)msg->data.stats_update.draws,
 162 │                        (unsigned int)msg->data.stats_update.losses);
 163 │             } else if (!ctx->ui) {
 164 │                 printf("\n[STATS UPDATE] UID: %u -> Points: %u | Wins: %u | Draws: %u | Losses: %u\n",
 165 │                        (unsigned int)msg->data.stats_update.user_id,
 166 │                        (unsigned int)msg->data.stats_update.points,
 167 │                        (unsigned int)msg->data.stats_update.wins,
 168 │                        (unsigned int)msg->data.stats_update.draws,
 169 │                        (unsigned int)msg->data.stats_update.losses);
 170 │             }
 171 │             fflush(stdout);
 172 │             break;
 173 │         }
 175 │         default: break;
 176 │     }
 177 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m35" name="caro-m35"></a>

### M35. Bản sao bàn cờ và chuyển tọa độ

[`src/client/board.c`](../src/client/board.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/board.c</summary>

```c
   1 │ /* Quản lý bản sao bàn cờ trên client, hiển thị và đọc tọa độ. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
   5 │ #include <ctype.h>
   6 │ #include <stdlib.h>
```

</details>

#### M35.1 · `client_ctx_init()`

[`src/client/board.c:9–24`](../src/client/board.c#L9-L24) · Khởi tạo ngữ cảnh cho đúng fd. Bộ đếm yêu cầu bắt đầu ở 1000, chưa có nước gần nhất và mọi ô trống.

<details>
<summary>Đọc mã và giải thích dòng 9–24</summary>

```c
// L9–21 · Khởi tạo ngữ cảnh cho đúng fd. Bộ đếm yêu cầu bắt đầu ở 1000, chưa có nước gần nhất
//   và mọi ô trống.
   8 │ /* Khởi tạo trạng thái máy khách cho kết nối TCP vừa mở. */
   9 │ void client_ctx_init(client_ctx_t *ctx, int sock_fd) {
  10 │     if (!ctx) return;
  11 │     memset(ctx, 0, sizeof(*ctx));
  12 │     ctx->sock_fd = sock_fd;
  13 │     ctx->state = CLI_STATE_UNAUTHENTICATED;
  14 │     ctx->req_id_counter = 1000;
  15 │     ctx->last_row = -1;
  16 │     ctx->last_col = -1;
  17 │     ctx->last_stone = CELL_EMPTY;
  18 │     ctx->last_seq = 0;
  19 │     for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
  20 │         for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
  21 │             ctx->board[r][c] = CELL_EMPTY;
  22 │         }
  23 │     }
  24 │ }
```

</details>

#### M35.2 · `client_board_reset()`

[`src/client/board.c:27–38`](../src/client/board.c#L27-L38) · Dọn bàn và dấu nước cuối để dùng cho ván mới mà vẫn giữ tài khoản và kết nối.

<details>
<summary>Đọc mã và giải thích dòng 27–38</summary>

```c
// L27–37 · Dọn bàn và dấu nước cuối để dùng cho ván mới mà vẫn giữ tài khoản và kết nối.
  26 │ /* Xóa bàn cục bộ và dấu nước cuối để chuẩn bị ván mới. */
  27 │ void client_board_reset(client_ctx_t *ctx) {
  28 │     if (!ctx) return;
  29 │     for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
  30 │         for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
  31 │             ctx->board[r][c] = CELL_EMPTY;
  32 │         }
  33 │     }
  34 │     ctx->last_row = -1;
  35 │     ctx->last_col = -1;
  36 │     ctx->last_stone = CELL_EMPTY;
  37 │     ctx->last_seq = 0;
  38 │ }
```

</details>

#### M35.3 · `client_board_apply_move()`

[`src/client/board.c:41–52`](../src/client/board.c#L41-L52) · Kiểm tra chỉ số, ghi quân đã xác nhận vào bản sao và ghi nhớ vị trí, seq, loại quân để vẽ nổi bật.

<details>
<summary>Đọc mã và giải thích dòng 41–52</summary>

```c
// L41–51 · Kiểm tra chỉ số, ghi quân đã xác nhận vào bản sao và ghi nhớ vị trí, seq, loại
//   quân để vẽ nổi bật.
  40 │ /* Ghi nước đã xác nhận vào bàn cục bộ và đánh dấu ô vừa đi. */
  41 │ int client_board_apply_move(client_ctx_t *ctx, uint32_t seq, caro_cell_t stone, int row, int col) {
  42 │     if (!ctx) return -1;
  43 │     if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
  44 │         return -1;
  45 │     }
  46 │     ctx->board[row][col] = stone;
  47 │     ctx->last_row = row;
  48 │     ctx->last_col = col;
  49 │     ctx->last_stone = stone;
  50 │     ctx->last_seq = seq;
  51 │     return 0;
  52 │ }
```

</details>

#### M35.4 · `client_board_render()`

[`src/client/board.c:55–126`](../src/client/board.c#L55-L126) · Trình bày bàn ASCII trong CLI. Không có ván hiện tại thì báo cho người dùng.

<details>
<summary>Đọc mã và giải thích dòng 55–126</summary>

```c
// L55–59 · Trình bày bàn ASCII trong CLI. Không có ván hiện tại thì báo cho người dùng.
  54 │ /* In bàn cờ, nước cuối và lượt hiện tại trên CLI. */
  55 │ void client_board_render(const client_ctx_t *ctx) {
  56 │     if (!ctx) return;
  57 │     if (ctx->state != CLI_STATE_IN_GAME && ctx->current_game_id == 0) {
  58 │         printf("[-] Not currently in an active game.\n");
  59 │         return;
  60 │     }

// L62–78 · In người chơi, quân và tiêu đề cột của bàn.
  62 │     char my_stone_char = (ctx->my_stone == CELL_X) ? 'X' : 'O';
  63 │     char opp_stone_char = (ctx->opp_stone == CELL_X) ? 'X' : 'O';
  65 │     printf("\n======================================================================\n");
  66 │     printf("  MATCH #%u | You: %s [%c]  vs  %s [%c]\n",
  67 │            ctx->current_game_id,
  68 │            (ctx->username[0] != '\0') ? ctx->username : "Player",
  69 │            my_stone_char,
  70 │            (ctx->opponent_name[0] != '\0') ? ctx->opponent_name : "Opponent",
  71 │            opp_stone_char);
  72 │     printf("======================================================================\n");
  74 │     /* Formatted grid with 2-digit column headers (00 01 02 ... 14) */
  75 │     printf("     00 01 02 03 04 05 06 07 08 09 10 11 12 13 14\n");
  76 │     printf("   +---------------------------------------------+\n");
  78 │     /* Row headers (00 | ... to 14 | ...) */

// L79–107 · Hai vòng lặp đọc từng ô. Ô thuộc nước cuối có kiểu hiển thị riêng.
  79 │     for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
  80 │         printf("%02d |", r);
  81 │         for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
  82 │             bool is_last = (r == ctx->last_row && c == ctx->last_col);
  83 │             caro_cell_t cell = ctx->board[r][c];
  85 │             if (is_last) {
  86 │                 if (cell == CELL_X) {
  87 │                     printf("[X]");
  88 │                 } else if (cell == CELL_O) {
  89 │                     printf("[O]");
  90 │                 } else {
  91 │                     printf(" . ");
  92 │                 }
  93 │             } else {
  94 │                 if (cell == CELL_X) {
  95 │                     printf(" X ");
  96 │                 } else if (cell == CELL_O) {
  97 │                     printf(" O ");
  98 │                 } else {
  99 │                     printf(" . ");
 100 │                 }
 101 │             }
 102 │         }
 103 │         printf("|\n");
 104 │     }
 105 │     printf("   +---------------------------------------------+\n");
 107 │     /* Status banner underneath board */

// L108–125 · In nước mới nhất và nhắc người nào đến lượt, sau đó đẩy đầu ra.
 108 │     if (ctx->last_row >= 0 && ctx->last_col >= 0) {
 109 │         char st_c = (ctx->last_stone == CELL_X) ? 'X' : (ctx->last_stone == CELL_O ? 'O' : '?');
 110 │         printf("  Last move: [%c] at (row %d, col %d) [move #%u]\n",
 111 │                st_c, ctx->last_row, ctx->last_col, ctx->last_seq);
 112 │     } else {
 113 │         printf("  Last move: (none - starting board)\n");
 114 │     }
 116 │     /* Turn indicator */
 117 │     if (ctx->current_turn == ctx->my_stone) {
 118 │         printf("  >> YOUR TURN [ %c ] <<  (Enter 'move <row> <col>', e.g. 'move 7 7')\n", my_stone_char);
 119 │     } else {
 120 │         printf("  >> OPPONENT'S TURN [ %c ] <<  (Waiting for %s to move...)\n",
 121 │                opp_stone_char, ctx->opponent_name);
 122 │     }
 123 │     printf("  [Commands: move <row> <col> | resign | draw | board | help]\n");
 124 │     printf("======================================================================\n");
 125 │     fflush(stdout);
 126 │ }
```

</details>

#### M35.5 · `client_parse_coordinates()`

[`src/client/board.c:129–186`](../src/client/board.c#L129-L186) · Chuẩn hóa hai cách nhập tọa độ. Từ chối con trỏ trống và dòng không có dữ liệu.

<details>
<summary>Đọc mã và giải thích dòng 129–186</summary>

```c
// L129–135 · Chuẩn hóa hai cách nhập tọa độ. Từ chối con trỏ trống và dòng không có dữ liệu.
 128 │ /* Đổi tọa độ như H8, 7 7 hoặc 7,7 thành chỉ số hàng và cột từ 0. */
 129 │ bool client_parse_coordinates(const char *input, int *out_row, int *out_col) {
 130 │     if (!input || !out_row || !out_col) return false;
 132 │     while (*input && isspace((unsigned char)*input)) input++;
 133 │     if (*input == '\0') return false;
 135 │     /* 1. Try Gomoku coordinate like 'H8', 'h8', 'A1', 'O15' */

// L136–145 · Dạng chữ dùng A–O cho cột. Đổi sang chữ hoa rồi phân tích số hàng phía sau.
 136 │     if (isalpha((unsigned char)input[0])) {
 137 │         char col_char = (char)toupper((unsigned char)input[0]);
 138 │         if (col_char < 'A' || col_char > 'O') {
 139 │             return false;
 140 │         }
 141 │         int col = col_char - 'A';
 142 │         char *endptr = NULL;
 143 │         long row_num = strtol(input + 1, &endptr, 10);
 144 │         if (endptr == input + 1) {
 145 │             return false;
 146 │         }

// L147–157 · Bác ký tự dư và hàng ngoài 1–15. H8 đổi thành hàng 8 − 1, cột H − A, tức 7 và 7.
 147 │         while (*endptr && isspace((unsigned char)*endptr)) endptr++;
 148 │         if (*endptr != '\0') return false;
 150 │         if (row_num < 1 || row_num > 15) {
 151 │             return false;
 152 │         }
 153 │         int row = (int)row_num - 1;
 155 │         *out_row = row;
 156 │         *out_col = col;
 157 │         return true;
 158 │     }

// L160–173 · Dạng số dùng hàng trước, cột sau ở miền 0–14. Đọc dấu tách và kiểm tra phần còn
//   dư qua %n.
 160 │     /* 2. Try numeric pair 'row col' or 'row,col' */
 161 │     int r = -1, c = -1;
 162 │     char sep = '\0';
 163 │     int n = 0;
 164 │     if (sscanf(input, "%d%c%d%n", &r, &sep, &c, &n) == 3 && (sep == ' ' || sep == ',' || sep == '\t')) {
 165 │         const char *p = input + n;
 166 │         while (*p && isspace((unsigned char)*p)) p++;
 167 │         if (*p == '\0' && r >= 0 && r < CARO_BOARD_SIZE && c >= 0 && c < CARO_BOARD_SIZE) {
 168 │             *out_row = r;
 169 │             *out_col = c;
 170 │             return true;
 171 │         }
 172 │     } else {
 173 │         n = 0;

// L174–185 · Thử cách viết có khoảng trắng quanh dấu phẩy. Chỉ ghi hai đầu ra khi cả hai hợp
//   lệ.
 174 │         if (sscanf(input, "%d %d%n", &r, &c, &n) == 2 || sscanf(input, "%d , %d%n", &r, &c, &n) == 2) {
 175 │             const char *p = input + n;
 176 │             while (*p && isspace((unsigned char)*p)) p++;
 177 │             if (*p == '\0' && r >= 0 && r < CARO_BOARD_SIZE && c >= 0 && c < CARO_BOARD_SIZE) {
 178 │                 *out_row = r;
 179 │                 *out_col = c;
 180 │                 return true;
 181 │             }
 182 │         }
 183 │     }
 185 │     return false;
 186 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m36" name="caro-m36"></a>

### M36. Dấu nhắc và lời trợ giúp CLI

[`src/client/menu.c`](../src/client/menu.c) · 2 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/menu.c</summary>

```c
   1 │ /* Hiển thị dấu nhắc và các lệnh theo trạng thái phiên. */
   2 │ #include "client_internal.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
```

</details>

#### M36.1 · `client_print_prompt()`

[`src/client/menu.c:7–36`](../src/client/menu.c#L7-L36) · Chọn prompt theo trạng thái tài khoản. Khi đang chơi còn hiện quân và lượt.

<details>
<summary>Đọc mã và giải thích dòng 7–36</summary>

```c
// L7–35 · Chọn prompt theo trạng thái tài khoản. Khi đang chơi còn hiện quân và lượt.
   6 │ /* In dấu nhắc phù hợp với trạng thái và lượt của người chơi. */
   7 │ void client_print_prompt(const client_ctx_t *ctx) {
   8 │     if (!ctx) {
   9 │         printf("caro> ");
  10 │     } else {
  11 │         switch (ctx->state) {
  12 │             case CLI_STATE_UNAUTHENTICATED:
  13 │                 printf("caro (guest)> ");
  14 │                 break;
  15 │             case CLI_STATE_IN_LOBBY:
  16 │                 printf("caro [%s@lobby]> ", ctx->username[0] ? ctx->username : "guest");
  17 │                 break;
  18 │             case CLI_STATE_IN_INVITE:
  19 │                 printf("caro [%s@invite]> ", ctx->username[0] ? ctx->username : "guest");
  20 │                 break;
  21 │             case CLI_STATE_IN_GAME: {
  22 │                 char stone = (ctx->my_stone == CELL_X) ? 'X' : 'O';
  23 │                 if (ctx->current_turn == ctx->my_stone) {
  24 │                     printf("caro [%s(%c) TURN #%u]> ", ctx->username, stone, ctx->expected_seq);
  25 │                 } else {
  26 │                     printf("caro [%s(%c) waiting...]> ", ctx->username, stone);
  27 │                 }
  28 │                 break;
  29 │             }
  30 │             default:
  31 │                 printf("caro> ");
  32 │                 break;
  33 │         }
  34 │     }
  35 │     fflush(stdout);
  36 │ }
```

</details>

#### M36.2 · `client_print_help()`

[`src/client/menu.c:39–82`](../src/client/menu.c#L39-L82) · Liệt kê lệnh có thể dùng theo từng trạng thái. Giới hạn ở phần trợ giúp không thay thế kiểm tra phía server.

<details>
<summary>Đọc mã và giải thích dòng 39–82</summary>

```c
// L39–81 · Liệt kê lệnh có thể dùng theo từng trạng thái. Giới hạn ở phần trợ giúp không thay
//   thế kiểm tra phía server.
  38 │ /* Liệt kê các lệnh có thể dùng trong trạng thái hiện tại. */
  39 │ void client_print_help(const client_ctx_t *ctx) {
  40 │     printf("=================== CARO ONLINE CLIENT COMMANDS ===================\n");
  42 │     if (!ctx || ctx->state == CLI_STATE_UNAUTHENTICATED) {
  43 │         printf("  Authentication Commands:\n");
  44 │         printf("    register <username> <password> : Create a new Caro account\n");
  45 │         printf("    login <username> <password>    : Log into your account\n");
  46 │     }
  48 │     if (ctx && (ctx->state == CLI_STATE_IN_LOBBY || ctx->state == CLI_STATE_IN_INVITE)) {
  49 │         printf("  Lobby Commands:\n");
  50 │         printf("    online                         : List active online users and statuses\n");
  51 │         printf("    challenge <username>           : Challenge a player to a match\n");
  52 │     }
  54 │     if (ctx && ctx->state == CLI_STATE_IN_INVITE) {
  55 │         printf("  Invitation Commands:\n");
  56 │         printf("    accept [invite_id]             : Accept pending challenge invitation\n");
  57 │         printf("    decline [invite_id]            : Decline pending challenge invitation\n");
  58 │     }
  60 │     if (ctx && ctx->state == CLI_STATE_IN_GAME) {
  61 │         printf("  In-Game Match Commands:\n");
  62 │         printf("    move <row> <col>               : Place stone (e.g. 'move 7 7' or '7 7')\n");
  63 │         printf("    board                          : Redraw current 15x15 board\n");
  64 │         printf("    draw / offer_draw              : Offer a draw to opponent\n");
  65 │         printf("    accept_draw / draw accept      : Accept opponent's draw offer\n");
  66 │         printf("    decline_draw / draw decline    : Decline opponent's draw offer\n");
  67 │         printf("    resign                         : Forfeit current match\n");
  68 │     }
  70 │     if (ctx && ctx->logged_in) {
  71 │         printf("  Ranking & Match History Commands:\n");
  72 │         printf("    rank [limit] [offset]          : Show player rankings (alias: leaderboard)\n");
  73 │         printf("    log <game_id>                  : View move-by-move log of a match\n");
  74 │     }
  76 │     printf("  General Commands:\n");
  77 │     printf("    help / ?                       : Show this context-sensitive help\n");
  78 │     printf("    ping <msg>                     : Ping the server to test connection\n");
  79 │     printf("    quit / exit                    : Disconnect and exit\n");
  80 │     printf("======================================================================\n");
  81 │     fflush(stdout);
  82 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m37" name="caro-m37"></a>

### M37. Kết nối SQLite và phục hồi

[`src/storage/connection.c`](../src/storage/connection.c) · 8 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/storage/connection.c</summary>

```c
   1 │ /* Mở SQLite, tạo schema và phục hồi các ván bị gián đoạn. */
   2 │ #include "storage_internal.h"
   4 │ #include <errno.h>
   5 │ #include <stdlib.h>
   6 │ #include <limits.h>
   7 │ #include "schema_sql.h"
   9 │ #define STORAGE_DEFAULT_BUSY_TIMEOUT_MS 2000
  11 │ /* Global database handle and serialization mutex */
  12 │ sqlite3 *g_db = NULL;
  13 │ pthread_mutex_t g_storage_mutex = PTHREAD_MUTEX_INITIALIZER;
```

</details>

#### M37.1 · `is_sqlite_busy_or_locked()`

[`src/storage/connection.c:16–19`](../src/storage/connection.c#L16-L19) · Lấy mã SQLite cơ sở từ byte thấp để nhận diện BUSY hoặc LOCKED kể cả khi có mã mở rộng.

<details>
<summary>Đọc mã và giải thích dòng 16–19</summary>

```c
// L16–18 · Lấy mã SQLite cơ sở từ byte thấp để nhận diện BUSY hoặc LOCKED kể cả khi có mã mở
//   rộng.
  15 │ /* Kiểm tra SQLite đang bận hoặc bị khóa qua mã lỗi gốc. */
  16 │ static bool is_sqlite_busy_or_locked(int rc) {
  17 │     int base = rc & 0xFF;
  18 │     return (base == SQLITE_BUSY || base == SQLITE_LOCKED);
  19 │ }
```

</details>

#### M37.2 · `map_sqlite_err()`

[`src/storage/connection.c:22–24`](../src/storage/connection.c#L22-L24) · Quy các lỗi cục bộ về nhóm bận hoặc lỗi chung của tầng lưu trữ.

<details>
<summary>Đọc mã và giải thích dòng 22–24</summary>

```c
// L22–23 · Quy các lỗi cục bộ về nhóm bận hoặc lỗi chung của tầng lưu trữ.
  21 │ /* Chuyển mã lỗi SQLite thành mã lỗi của tầng lưu trữ. */
  22 │ int map_sqlite_err(int rc) {
  23 │     return is_sqlite_busy_or_locked(rc) ? STORAGE_ERR_BUSY : STORAGE_ERR_GENERIC;
  24 │ }
```

</details>

#### M37.3 · `storage_get_initial_busy_timeout_ms()`

[`src/storage/connection.c:27–41`](../src/storage/connection.c#L27-L41) · Đọc CARO_DB_BUSY_TIMEOUT. Không có hoặc không bắt đầu bằng chữ số thì dùng mặc định.

<details>
<summary>Đọc mã và giải thích dòng 27–41</summary>

```c
// L27–30 · Đọc CARO_DB_BUSY_TIMEOUT. Không có hoặc không bắt đầu bằng chữ số thì dùng mặc
//   định.
  26 │ /* Đọc thời gian chờ khi SQLite bận từ cấu hình môi trường. */
  27 │ static int storage_get_initial_busy_timeout_ms(void) {
  28 │     const char *env = getenv("CARO_DB_BUSY_TIMEOUT");
  29 │     if (!env || env[0] == '\0' || env[0] < '0' || env[0] > '9') {
  30 │         return STORAGE_DEFAULT_BUSY_TIMEOUT_MS;
  31 │     }

// L33–40 · Dùng strtol kiểm tra ký tự dư và miền int trước khi trả số mili giây.
  33 │     errno = 0;
  34 │     char *endptr = NULL;
  35 │     long val = strtol(env, &endptr, 10);
  36 │     if (errno == ERANGE || endptr == env || *endptr != '\0' ||
  37 │         val < 0 || val > INT_MAX) {
  38 │         return STORAGE_DEFAULT_BUSY_TIMEOUT_MS;
  39 │     }
  40 │     return (int)val;
  41 │ }
```

</details>

#### M37.4 · `storage_close_locked()`

[`src/storage/connection.c:44–49`](../src/storage/connection.c#L44-L49) · Đóng kết nối nếu có và xóa con trỏ. Hàm này giả định bên gọi đang giữ khóa.

<details>
<summary>Đọc mã và giải thích dòng 44–49</summary>

```c
// L44–47 · Đóng kết nối nếu có và xóa con trỏ. Hàm này giả định bên gọi đang giữ khóa.
  43 │ /* Đóng kết nối SQLite khi bên gọi đang giữ khóa lưu trữ. */
  44 │ static void storage_close_locked(void) {
  45 │     if (g_db) {
  46 │         sqlite3_close(g_db);
  47 │         g_db = NULL;
  48 │     }
  49 │ }
```

</details>

#### M37.5 · `storage_init()`

[`src/storage/connection.c:52–101`](../src/storage/connection.c#L52-L101) · Kiểm tra đường dẫn và thu xếp trạng thái kết nối dưới mutex.

<details>
<summary>Đọc mã và giải thích dòng 52–101</summary>

```c
// L52–59 · Kiểm tra đường dẫn và thu xếp trạng thái kết nối dưới mutex.
  51 │ /* Mở SQLite, cấu hình kết nối và tạo các bảng cần thiết. */
  52 │ int storage_init(const char *db_path) {
  53 │     if (!db_path || db_path[0] == '\0') {
  54 │         return STORAGE_ERR_INVALID;
  55 │     }
  57 │     pthread_mutex_lock(&g_storage_mutex);
  58 │     if (g_db) {
  59 │         storage_close_locked();
  60 │     }

// L62–74 · Mở SQLite để đọc ghi và tạo file nếu chưa có. Đặt thời hạn chờ khi DB bận.
  62 │     int rc = sqlite3_open_v2(db_path, &g_db,
  63 │                              SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
  64 │                              NULL);
  65 │     if (rc != SQLITE_OK || !g_db) {
  66 │         storage_close_locked();
  67 │         pthread_mutex_unlock(&g_storage_mutex);
  68 │         return STORAGE_ERR_GENERIC;
  69 │     }
  71 │     /* Set busy timeout (default 2000 ms, overridable via CARO_DB_BUSY_TIMEOUT) */
  72 │     sqlite3_busy_timeout(g_db, storage_get_initial_busy_timeout_ms());
  74 │     /* Enforce foreign keys on this connection */

// L75–87 · Bật ràng buộc khóa ngoại, yêu cầu WAL cho DB trên đĩa.
  75 │     rc = sqlite3_exec(g_db, "PRAGMA foreign_keys = ON;", NULL, NULL, NULL);
  76 │     if (rc != SQLITE_OK) {
  77 │         storage_close_locked();
  78 │         pthread_mutex_unlock(&g_storage_mutex);
  79 │         return map_sqlite_err(rc);
  80 │     }
  82 │     /* Enable WAL mode for disk files if not in-memory */
  83 │     if (strcmp(db_path, ":memory:") != 0) {
  84 │         sqlite3_exec(g_db, "PRAGMA journal_mode = WAL;", NULL, NULL, NULL);
  85 │     }
  87 │     /* Execute embedded DDL */

// L88–100 · Áp dụng schema nhúng trong lúc build, dọn thông báo SQLite và đóng khi lỗi.
  88 │     char *err_msg = NULL;
  89 │     rc = sqlite3_exec(g_db, SCHEMA_DDL, NULL, NULL, &err_msg);
  90 │     if (rc != SQLITE_OK) {
  91 │         if (err_msg) {
  92 │             sqlite3_free(err_msg);
  93 │         }
  94 │         storage_close_locked();
  95 │         pthread_mutex_unlock(&g_storage_mutex);
  96 │         return map_sqlite_err(rc);
  97 │     }
  99 │     pthread_mutex_unlock(&g_storage_mutex);
 100 │     return STORAGE_OK;
 101 │ }
```

</details>

#### M37.6 · `storage_close()`

[`src/storage/connection.c:104–108`](../src/storage/connection.c#L104-L108) · Bao thao tác đóng bằng mutex để tránh thay đổi kết nối khi đang dùng.

<details>
<summary>Đọc mã và giải thích dòng 104–108</summary>

```c
// L104–107 · Bao thao tác đóng bằng mutex để tránh thay đổi kết nối khi đang dùng.
 103 │ /* Đóng kết nối SQLite dưới sự bảo vệ của mutex. */
 104 │ void storage_close(void) {
 105 │     pthread_mutex_lock(&g_storage_mutex);
 106 │     storage_close_locked();
 107 │     pthread_mutex_unlock(&g_storage_mutex);
 108 │ }
```

</details>

#### M37.7 · `storage_set_busy_timeout()`

[`src/storage/connection.c:111–125`](../src/storage/connection.c#L111-L125) · Thay thời gian chờ khi DB bận. Kiểm tra giá trị và kết nối trước khi gọi SQLite.

<details>
<summary>Đọc mã và giải thích dòng 111–125</summary>

```c
// L111–124 · Thay thời gian chờ khi DB bận. Kiểm tra giá trị và kết nối trước khi gọi SQLite.
 110 │ /* Đặt thời gian chờ khi SQLite bận theo mili giây. */
 111 │ int storage_set_busy_timeout(int ms) {
 112 │     if (ms < 0) {
 113 │         return STORAGE_ERR_INVALID;
 114 │     }
 116 │     pthread_mutex_lock(&g_storage_mutex);
 117 │     if (!g_db) {
 118 │         pthread_mutex_unlock(&g_storage_mutex);
 119 │         return STORAGE_ERR_GENERIC;
 120 │     }
 122 │     int rc = sqlite3_busy_timeout(g_db, ms);
 123 │     pthread_mutex_unlock(&g_storage_mutex);
 124 │     return (rc == SQLITE_OK) ? STORAGE_OK : map_sqlite_err(rc);
 125 │ }
```

</details>

#### M37.8 · `storage_recover_crashed_games()`

[`src/storage/connection.c:128–159`](../src/storage/connection.c#L128-L159) · Khi khởi động lại, tìm các dòng còn ONGOING. Không cố phát lại trạng thái socket cũ.

<details>
<summary>Đọc mã và giải thích dòng 128–159</summary>

```c
// L128–132 · Khi khởi động lại, tìm các dòng còn ONGOING. Không cố phát lại trạng thái socket
//   cũ.
 127 │ /* Đánh dấu các ván còn dang dở là gián đoạn khi máy chủ khởi động lại. */
 128 │ int storage_recover_crashed_games(void) {
 129 │     pthread_mutex_lock(&g_storage_mutex);
 130 │     if (!g_db) {
 131 │         pthread_mutex_unlock(&g_storage_mutex);
 132 │         return STORAGE_ERR_GENERIC;
 133 │     }

// L135–140 · Chuyển những dòng đó thành INTERRUPTED với lý do SERVER_CRASH và thời điểm kết
//   thúc.
 135 │     const char *sql =
 136 │         "UPDATE games "
 137 │         "SET status = 'INTERRUPTED', "
 138 │         "    reason = 'SERVER_CRASH', "
 139 │         "    settled_at = CURRENT_TIMESTAMP "
 140 │         "WHERE status = 'ONGOING';";

// L142–158 · Chạy UPDATE, lấy số dòng đổi, hủy statement rồi trả số thay đổi hoặc lỗi.
 142 │     sqlite3_stmt *stmt = NULL;
 143 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
 144 │     if (rc != SQLITE_OK) {
 145 │         pthread_mutex_unlock(&g_storage_mutex);
 146 │         return map_sqlite_err(rc);
 147 │     }
 149 │     rc = sqlite3_step(stmt);
 150 │     int changes = sqlite3_changes(g_db);
 151 │     sqlite3_finalize(stmt);
 153 │     pthread_mutex_unlock(&g_storage_mutex);
 154 │     if (rc != SQLITE_DONE) {
 155 │         return map_sqlite_err(rc);
 156 │     }
 158 │     return changes;
 159 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m38" name="caro-m38"></a>

### M38. Tài khoản và truy vấn theo ID

[`src/storage/users.c`](../src/storage/users.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/storage/users.c</summary>

```c
   1 │ /* Đăng ký và tra cứu người chơi. */
   2 │ #include "storage_internal.h"
```

</details>

#### M38.1 · `storage_register_user()`

[`src/storage/users.c:5–51`](../src/storage/users.c#L5-L51) · Kiểm tra dữ liệu đăng ký và kết nối dưới khóa dùng chung.

<details>
<summary>Đọc mã và giải thích dòng 5–51</summary>

```c
// L5–16 · Kiểm tra dữ liệu đăng ký và kết nối dưới khóa dùng chung.
   4 │ /* Lưu tài khoản mới cùng salt và mật khẩu đã băm, trả về mã người dùng. */
   5 │ int storage_register_user(const char *username, const char *salt_hex,
   6 │                           const char *hash_hex, uint32_t *out_user_id) {
   7 │     if (!username || username[0] == '\0' ||
   8 │         !salt_hex || salt_hex[0] == '\0' ||
   9 │         !hash_hex || hash_hex[0] == '\0') {
  10 │         return STORAGE_ERR_INVALID;
  11 │     }
  13 │     pthread_mutex_lock(&g_storage_mutex);
  14 │     if (!g_db) {
  15 │         pthread_mutex_unlock(&g_storage_mutex);
  16 │         return STORAGE_ERR_GENERIC;
  17 │     }

// L19–30 · INSERT tên, salt và giá trị băm qua tham số bind.
  19 │     const char *sql =
  20 │         "INSERT INTO users (username, salt, password_hash) VALUES (?, ?, ?);";
  21 │     sqlite3_stmt *stmt = NULL;
  22 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
  23 │     if (rc != SQLITE_OK) {
  24 │         pthread_mutex_unlock(&g_storage_mutex);
  25 │         return map_sqlite_err(rc);
  26 │     }
  28 │     sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);
  29 │     sqlite3_bind_text(stmt, 2, salt_hex, -1, SQLITE_STATIC);
  30 │     sqlite3_bind_text(stmt, 3, hash_hex, -1, SQLITE_STATIC);

// L32–50 · Tạo tài khoản thành công thì lấy ID. Trùng tên được phân biệt bằng mã ràng buộc
//   SQLite.
  32 │     rc = sqlite3_step(stmt);
  33 │     if (rc == SQLITE_DONE) {
  34 │         sqlite3_int64 rowid = sqlite3_last_insert_rowid(g_db);
  35 │         if (out_user_id) {
  36 │             *out_user_id = (uint32_t)rowid;
  37 │         }
  38 │         sqlite3_finalize(stmt);
  39 │         pthread_mutex_unlock(&g_storage_mutex);
  40 │         return STORAGE_OK;
  41 │     }
  43 │     int ext = sqlite3_extended_errcode(g_db);
  44 │     sqlite3_finalize(stmt);
  45 │     pthread_mutex_unlock(&g_storage_mutex);
  47 │     if ((ext & 0xFF) == SQLITE_CONSTRAINT) {
  48 │         return STORAGE_ERR_EXISTS;
  49 │     }
  50 │     return map_sqlite_err(rc);
  51 │ }
```

</details>

#### M38.2 · `storage_get_user_auth()`

[`src/storage/users.c:54–106`](../src/storage/users.c#L54-L106) · Kiểm tra các vùng nhận ID, salt và giá trị băm.

<details>
<summary>Đọc mã và giải thích dòng 54–106</summary>

```c
// L54–69 · Kiểm tra các vùng nhận ID, salt và giá trị băm.
  53 │ /* Tra mã người dùng, salt và giá trị băm theo tên tài khoản. */
  54 │ int storage_get_user_auth(const char *username, uint32_t *out_user_id,
  55 │                           char *out_salt_hex, size_t salt_len,
  56 │                           char *out_hash_hex, size_t hash_len) {
  57 │     if (!username || username[0] == '\0' || !out_salt_hex || !out_hash_hex) {
  58 │         return STORAGE_ERR_INVALID;
  59 │     }
  61 │     /* Require buffer space for 32 hex + null (33) and 64 hex + null (65) */
  62 │     if (salt_len < 33 || hash_len < 65) {
  63 │         return STORAGE_ERR_INVALID;
  64 │     }
  66 │     pthread_mutex_lock(&g_storage_mutex);
  67 │     if (!g_db) {
  68 │         pthread_mutex_unlock(&g_storage_mutex);
  69 │         return STORAGE_ERR_GENERIC;
  70 │     }

// L72–81 · SELECT theo tên, gắn tham số và đọc một dòng.
  72 │     const char *sql =
  73 │         "SELECT id, salt, password_hash FROM users WHERE username = ?;";
  74 │     sqlite3_stmt *stmt = NULL;
  75 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
  76 │     if (rc != SQLITE_OK) {
  77 │         pthread_mutex_unlock(&g_storage_mutex);
  78 │         return map_sqlite_err(rc);
  79 │     }
  81 │     sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);

// L83–105 · Chép giá trị ra ngoài trước khi finalize. Phân biệt không có tài khoản và lỗi cơ
//   sở dữ liệu.
  83 │     rc = sqlite3_step(stmt);
  84 │     if (rc == SQLITE_ROW) {
  85 │         if (out_user_id) {
  86 │             *out_user_id = (uint32_t)sqlite3_column_int64(stmt, 0);
  87 │         }
  88 │         const unsigned char *s = sqlite3_column_text(stmt, 1);
  89 │         const unsigned char *h = sqlite3_column_text(stmt, 2);
  91 │         snprintf(out_salt_hex, salt_len, "%s", s ? (const char *)s : "");
  92 │         snprintf(out_hash_hex, hash_len, "%s", h ? (const char *)h : "");
  94 │         sqlite3_finalize(stmt);
  95 │         pthread_mutex_unlock(&g_storage_mutex);
  96 │         return STORAGE_OK;
  97 │     }
  99 │     sqlite3_finalize(stmt);
 100 │     pthread_mutex_unlock(&g_storage_mutex);
 102 │     if (rc == SQLITE_DONE) {
 103 │         return STORAGE_ERR_NOTFOUND;
 104 │     }
 105 │     return map_sqlite_err(rc);
 106 │ }
```

</details>

#### M38.3 · `storage_get_user_stats()`

[`src/storage/users.c:109–150`](../src/storage/users.c#L109-L150) · Tìm bốn thống kê theo user_id.

<details>
<summary>Đọc mã và giải thích dòng 109–150</summary>

```c
// L109–118 · Tìm bốn thống kê theo user_id.
 108 │ /* Đọc điểm và số trận thắng, hòa, thua theo mã người dùng. */
 109 │ int storage_get_user_stats(uint32_t user_id, int *points, int *wins,
 110 │                            int *draws, int *losses) {
 111 │     if (user_id == 0) {
 112 │         return STORAGE_ERR_INVALID;
 113 │     }
 115 │     pthread_mutex_lock(&g_storage_mutex);
 116 │     if (!g_db) {
 117 │         pthread_mutex_unlock(&g_storage_mutex);
 118 │         return STORAGE_ERR_GENERIC;
 119 │     }

// L121–136 · Chuẩn bị và chạy SELECT. Mỗi con trỏ đầu ra chỉ được ghi nếu người gọi cần nhận.
 121 │     const char *sql =
 122 │         "SELECT points, wins, draws, losses FROM users WHERE id = ?;";
 123 │     sqlite3_stmt *stmt = NULL;
 124 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
 125 │     if (rc != SQLITE_OK) {
 126 │         pthread_mutex_unlock(&g_storage_mutex);
 127 │         return map_sqlite_err(rc);
 128 │     }
 130 │     sqlite3_bind_int64(stmt, 1, (sqlite3_int64)user_id);
 132 │     rc = sqlite3_step(stmt);
 133 │     if (rc == SQLITE_ROW) {
 134 │         if (points) *points = sqlite3_column_int(stmt, 0);
 135 │         if (wins)   *wins   = sqlite3_column_int(stmt, 1);
 136 │         if (draws)  *draws  = sqlite3_column_int(stmt, 2);

// L137–149 · Hủy statement và mở khóa trên các đường có dữ liệu, không tìm thấy hoặc lỗi.
 137 │         if (losses) *losses = sqlite3_column_int(stmt, 3);
 138 │         sqlite3_finalize(stmt);
 139 │         pthread_mutex_unlock(&g_storage_mutex);
 140 │         return STORAGE_OK;
 141 │     }
 143 │     sqlite3_finalize(stmt);
 144 │     pthread_mutex_unlock(&g_storage_mutex);
 146 │     if (rc == SQLITE_DONE) {
 147 │         return STORAGE_ERR_NOTFOUND;
 148 │     }
 149 │     return map_sqlite_err(rc);
 150 │ }
```

</details>

#### M38.4 · `storage_get_username_by_id()`

[`src/storage/users.c:153–205`](../src/storage/users.c#L153-L205) · Đọc tên chuẩn đã lưu, hữu ích khi tên đăng nhập khác chữ hoa thường.

<details>
<summary>Đọc mã và giải thích dòng 153–205</summary>

```c
// L153–162 · Đọc tên chuẩn đã lưu, hữu ích khi tên đăng nhập khác chữ hoa thường.
 152 │ /* Tra tên tài khoản đã lưu theo mã người dùng. */
 153 │ int storage_get_username_by_id(uint32_t user_id, char *username_out, size_t max_len) {
 154 │     if (user_id == 0 || !username_out || max_len == 0) {
 155 │         return STORAGE_ERR_INVALID;
 156 │     }
 157 │     username_out[0] = '\0';
 159 │     pthread_mutex_lock(&g_storage_mutex);
 160 │     if (!g_db) {
 161 │         pthread_mutex_unlock(&g_storage_mutex);
 162 │         return STORAGE_ERR_GENERIC;
 163 │     }

// L165–204 · SELECT username theo khóa chính. Kiểm tra số byte trước khi chép để tránh cắt
//   tên.
 165 │     const char *sql = "SELECT username FROM users WHERE id = ?;";
 166 │     sqlite3_stmt *stmt = NULL;
 167 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
 168 │     if (rc != SQLITE_OK) {
 169 │         pthread_mutex_unlock(&g_storage_mutex);
 170 │         return map_sqlite_err(rc);
 171 │     }
 173 │     sqlite3_bind_int64(stmt, 1, (sqlite3_int64)user_id);
 175 │     rc = sqlite3_step(stmt);
 176 │     if (rc == SQLITE_ROW) {
 177 │         const unsigned char *s = sqlite3_column_text(stmt, 0);
 178 │         int nbytes = sqlite3_column_bytes(stmt, 0);
 179 │         if (!s || nbytes < 0) {
 180 │             username_out[0] = '\0';
 181 │             sqlite3_finalize(stmt);
 182 │             pthread_mutex_unlock(&g_storage_mutex);
 183 │             return STORAGE_ERR_GENERIC;
 184 │         }
 185 │         if ((size_t)nbytes >= max_len) {
 186 │             username_out[0] = '\0';
 187 │             sqlite3_finalize(stmt);
 188 │             pthread_mutex_unlock(&g_storage_mutex);
 189 │             return STORAGE_ERR_INVALID;
 190 │         }
 191 │         memcpy(username_out, s, (size_t)nbytes);
 192 │         username_out[nbytes] = '\0';
 193 │         sqlite3_finalize(stmt);
 194 │         pthread_mutex_unlock(&g_storage_mutex);
 195 │         return STORAGE_OK;
 196 │     }
 198 │     sqlite3_finalize(stmt);
 199 │     pthread_mutex_unlock(&g_storage_mutex);
 201 │     if (rc == SQLITE_DONE) {
 202 │         return STORAGE_ERR_NOTFOUND;
 203 │     }
 204 │     return map_sqlite_err(rc);
 205 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m39" name="caro-m39"></a>

### M39. Tạo ván, lưu nước và hủy

[`src/storage/games.c`](../src/storage/games.c) · 3 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/storage/games.c</summary>

```c
   1 │ /* Tạo ván, ghi nước đi và đánh dấu ván bị gián đoạn. */
   2 │ #include "storage_internal.h"
```

</details>

#### M39.1 · `storage_create_game()`

[`src/storage/games.c:5–49`](../src/storage/games.c#L5-L49) · Kiểm tra hai tài khoản tham gia và nơi trả ID trước khi truy cập kết nối chung.

<details>
<summary>Đọc mã và giải thích dòng 5–49</summary>

```c
// L5–15 · Kiểm tra hai tài khoản tham gia và nơi trả ID trước khi truy cập kết nối chung.
   4 │ /* Tạo bản ghi ván đang chơi và trả mã ván do SQLite cấp. */
   5 │ int storage_create_game(uint32_t player_x_id, uint32_t player_o_id,
   6 │                        uint32_t *out_game_id) {
   7 │     if (player_x_id == 0 || player_o_id == 0 ||
   8 │         player_x_id == player_o_id || !out_game_id) {
   9 │         return STORAGE_ERR_INVALID;
  10 │     }
  12 │     pthread_mutex_lock(&g_storage_mutex);
  13 │     if (!g_db) {
  14 │         pthread_mutex_unlock(&g_storage_mutex);
  15 │         return STORAGE_ERR_GENERIC;
  16 │     }

// L18–28 · INSERT một dòng ONGOING với hai khóa ngoại. Gắn giá trị vào hai dấu hỏi.
  18 │     const char *sql =
  19 │         "INSERT INTO games (player_x_id, player_o_id, status) VALUES (?, ?, 'ONGOING');";
  20 │     sqlite3_stmt *stmt = NULL;
  21 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
  22 │     if (rc != SQLITE_OK) {
  23 │         pthread_mutex_unlock(&g_storage_mutex);
  24 │         return map_sqlite_err(rc);
  25 │     }
  27 │     sqlite3_bind_int64(stmt, 1, (sqlite3_int64)player_x_id);
  28 │     sqlite3_bind_int64(stmt, 2, (sqlite3_int64)player_o_id);

// L30–48 · Nếu thành công, lấy rowid làm mã ván. Phân loại lỗi ràng buộc và giải phóng
//   statement.
  30 │     rc = sqlite3_step(stmt);
  31 │     if (rc == SQLITE_DONE) {
  32 │         *out_game_id = (uint32_t)sqlite3_last_insert_rowid(g_db);
  33 │         sqlite3_finalize(stmt);
  34 │         pthread_mutex_unlock(&g_storage_mutex);
  35 │         return STORAGE_OK;
  36 │     }
  38 │     int ext = sqlite3_extended_errcode(g_db);
  39 │     sqlite3_finalize(stmt);
  40 │     pthread_mutex_unlock(&g_storage_mutex);
  42 │     if (ext == SQLITE_CONSTRAINT_FOREIGNKEY) {
  43 │         return STORAGE_ERR_NOTFOUND;
  44 │     }
  45 │     if (ext == SQLITE_CONSTRAINT_CHECK) {
  46 │         return STORAGE_ERR_INVALID;
  47 │     }
  48 │     return map_sqlite_err(rc);
  49 │ }
```

</details>

#### M39.2 · `storage_record_move()`

[`src/storage/games.c:52–110`](../src/storage/games.c#L52-L110) · Bước lưu bền của MOVE kiểm tra mã, số nước, ký hiệu quân và tọa độ.

<details>
<summary>Đọc mã và giải thích dòng 52–110</summary>

```c
// L52–70 · Bước lưu bền của MOVE kiểm tra mã, số nước, ký hiệu quân và tọa độ.
  51 │ /* Lưu một nước đi cùng thứ tự, người đánh, quân và tọa độ. */
  52 │ int storage_record_move(uint32_t game_id, uint32_t seq, uint32_t user_id,
  53 │                        const char *stone, int row, int col) {
  54 │     if (game_id == 0 || user_id == 0) {
  55 │         return STORAGE_ERR_INVALID;
  56 │     }
  57 │     if (seq < 1 || seq > 225) {
  58 │         return STORAGE_ERR_INVALID;
  59 │     }
  60 │     if (!stone || (strcmp(stone, "X") != 0 && strcmp(stone, "O") != 0)) {
  61 │         return STORAGE_ERR_INVALID;
  62 │     }
  63 │     if (row < 0 || row > 14 || col < 0 || col > 14) {
  64 │         return STORAGE_ERR_INVALID;
  65 │     }
  67 │     pthread_mutex_lock(&g_storage_mutex);
  68 │     if (!g_db) {
  69 │         pthread_mutex_unlock(&g_storage_mutex);
  70 │         return STORAGE_ERR_GENERIC;
  71 │     }

// L73–79 · Chuẩn bị INSERT duy nhất với sáu tham số. Đối chiếu thứ tự với schema.sql.
  73 │     const char *sql =
  74 │         "INSERT INTO moves (game_id, seq, user_id, stone, row, col) VALUES (?, ?, ?, ?, ?, ?);";
  75 │     sqlite3_stmt *stmt = NULL;
  76 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
  77 │     if (rc != SQLITE_OK) {
  78 │         pthread_mutex_unlock(&g_storage_mutex);
  79 │         return map_sqlite_err(rc);
  80 │     }

// L82–87 · Gắn từng giá trị riêng, không ghép tên hoặc số người dùng vào cú pháp SQL.
  82 │     sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);
  83 │     sqlite3_bind_int(stmt, 2, (int)seq);
  84 │     sqlite3_bind_int64(stmt, 3, (sqlite3_int64)user_id);
  85 │     sqlite3_bind_text(stmt, 4, stone, -1, SQLITE_STATIC);
  86 │     sqlite3_bind_int(stmt, 5, row);
  87 │     sqlite3_bind_int(stmt, 6, col);

// L89–93 · sqlite3_step thành công ở SQLITE_DONE. Đây là câu ghi đơn, không có BEGIN và
//   COMMIT tường minh trong hàm này.
  89 │     rc = sqlite3_step(stmt);
  90 │     if (rc == SQLITE_DONE) {
  91 │         sqlite3_finalize(stmt);
  92 │         pthread_mutex_unlock(&g_storage_mutex);
  93 │         return STORAGE_OK;
  94 │     }

// L96–109 · Đọc lỗi mở rộng để phân biệt trùng khóa, ràng buộc và DB bận.
  96 │     int ext = sqlite3_extended_errcode(g_db);
  97 │     sqlite3_finalize(stmt);
  98 │     pthread_mutex_unlock(&g_storage_mutex);
 100 │     if (ext == SQLITE_CONSTRAINT_UNIQUE || ext == SQLITE_CONSTRAINT_PRIMARYKEY) {
 101 │         return STORAGE_ERR_EXISTS;
 102 │     }
 103 │     if (ext == SQLITE_CONSTRAINT_FOREIGNKEY) {
 104 │         return STORAGE_ERR_NOTFOUND;
 105 │     }
 106 │     if (ext == SQLITE_CONSTRAINT_CHECK) {
 107 │         return STORAGE_ERR_INVALID;
 108 │     }
 109 │     return map_sqlite_err(rc);
 110 │ }
```

</details>

#### M39.3 · `storage_abort_game()`

[`src/storage/games.c:113–202`](../src/storage/games.c#L113-L202) · Hủy ván có ID hợp lệ, yêu cầu kết nối đã mở.

<details>
<summary>Đọc mã và giải thích dòng 113–202</summary>

```c
// L113–121 · Hủy ván có ID hợp lệ, yêu cầu kết nối đã mở.
 112 │ /* Đánh dấu ván bị hủy và giữ nguyên điểm của hai người chơi. */
 113 │ int storage_abort_game(uint32_t game_id, const char *reason) {
 114 │     if (game_id == 0 || !reason || reason[0] == '\0') {
 115 │         return STORAGE_ERR_INVALID;
 116 │     }
 118 │     pthread_mutex_lock(&g_storage_mutex);
 119 │     if (!g_db) {
 120 │         pthread_mutex_unlock(&g_storage_mutex);
 121 │         return STORAGE_ERR_GENERIC;
 122 │     }

// L124–140 · Bắt đầu giao dịch ghi rồi đọc trạng thái ván theo ID.
 124 │     int rc = sqlite3_exec(g_db, "BEGIN IMMEDIATE;", NULL, NULL, NULL);
 125 │     if (rc != SQLITE_OK) {
 126 │         pthread_mutex_unlock(&g_storage_mutex);
 127 │         return map_sqlite_err(rc);
 128 │     }
 130 │     const char *check_sql = "SELECT status FROM games WHERE id = ?;";
 131 │     sqlite3_stmt *stmt = NULL;
 132 │     rc = sqlite3_prepare_v2(g_db, check_sql, -1, &stmt, NULL);
 133 │     if (rc != SQLITE_OK) {
 134 │         int err = map_sqlite_err(rc);
 135 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 136 │         pthread_mutex_unlock(&g_storage_mutex);
 137 │         return err;
 138 │     }
 140 │     sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);

// L141–159 · Nếu không có dòng hoặc ván không còn ONGOING thì hủy giao dịch trước khi trả
//   lỗi.
 141 │     rc = sqlite3_step(stmt);
 142 │     if (rc != SQLITE_ROW) {
 143 │         int err = (rc == SQLITE_DONE) ? STORAGE_ERR_NOTFOUND : map_sqlite_err(rc);
 144 │         sqlite3_finalize(stmt);
 145 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 146 │         pthread_mutex_unlock(&g_storage_mutex);
 147 │         return err;
 148 │     }
 150 │     const unsigned char *status_str = sqlite3_column_text(stmt, 0);
 151 │     if (!status_str || strcmp((const char *)status_str, "ONGOING") != 0) {
 152 │         sqlite3_finalize(stmt);
 153 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 154 │         pthread_mutex_unlock(&g_storage_mutex);
 155 │         return STORAGE_ERR_INVALID;
 156 │     }
 158 │     sqlite3_finalize(stmt);
 159 │     stmt = NULL;

// L161–178 · Ghi INTERRUPTED, ABORTED, lý do và winner_id NULL. Không sửa bảng điểm.
 161 │     const char *update_sql =
 162 │         "UPDATE games "
 163 │         "SET status = 'INTERRUPTED', "
 164 │         "    outcome = 'ABORTED', "
 165 │         "    reason = ?, "
 166 │         "    winner_id = NULL, "
 167 │         "    settled_at = CURRENT_TIMESTAMP "
 168 │         "WHERE id = ?;";
 169 │     rc = sqlite3_prepare_v2(g_db, update_sql, -1, &stmt, NULL);
 170 │     if (rc != SQLITE_OK) {
 171 │         int err = map_sqlite_err(rc);
 172 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 173 │         pthread_mutex_unlock(&g_storage_mutex);
 174 │         return err;
 175 │     }
 177 │     sqlite3_bind_text(stmt, 1, reason, -1, SQLITE_STATIC);
 178 │     sqlite3_bind_int64(stmt, 2, (sqlite3_int64)game_id);

// L180–201 · Kiểm tra phải sửa đúng một dòng. COMMIT nếu đủ điều kiện, lỗi thì ROLLBACK và
//   nhả khóa.
 180 │     rc = sqlite3_step(stmt);
 181 │     int ch = sqlite3_changes(g_db);
 182 │     sqlite3_finalize(stmt);
 183 │     stmt = NULL;
 185 │     if (rc != SQLITE_DONE || ch != 1) {
 186 │         int err = (rc != SQLITE_DONE) ? map_sqlite_err(rc) : STORAGE_ERR_GENERIC;
 187 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 188 │         pthread_mutex_unlock(&g_storage_mutex);
 189 │         return err;
 190 │     }
 192 │     rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
 193 │     if (rc != SQLITE_OK) {
 194 │         int err = map_sqlite_err(rc);
 195 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 196 │         pthread_mutex_unlock(&g_storage_mutex);
 197 │         return err;
 198 │     }
 200 │     pthread_mutex_unlock(&g_storage_mutex);
 201 │     return STORAGE_OK;
 202 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m40" name="caro-m40"></a>

### M40. Tính điểm trong một giao dịch

[`src/storage/settlement.c`](../src/storage/settlement.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/storage/settlement.c</summary>

```c
   1 │ /* Ghi kết quả và cộng điểm trong cùng một giao dịch SQLite. */
   2 │ #include "storage_internal.h"
```

</details>

#### M40.1 · `read_players()`

[`src/storage/settlement.c:5–24`](../src/storage/settlement.c#L5-L24) · Đọc trạng thái và hai tài khoản của ván. Kiểm tra lỗi khi chuẩn bị câu lệnh.

<details>
<summary>Đọc mã và giải thích dòng 5–24</summary>

```c
// L5–10 · Đọc trạng thái và hai tài khoản của ván. Kiểm tra lỗi khi chuẩn bị câu lệnh.
   4 │ /* Kiểm tra ván còn diễn ra và đọc mã của hai người chơi. */
   5 │ static int read_players(uint32_t game_id, uint32_t *x, uint32_t *o) {
   6 │     sqlite3_stmt *stmt = NULL;
   7 │     const char *sql = "SELECT status, player_x_id, player_o_id FROM games WHERE id = ?;";
   8 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
   9 │     if (rc != SQLITE_OK) return map_sqlite_err(rc);
  10 │     sqlite3_bind_int64(stmt, 1, game_id);

// L11–23 · Chỉ ván ONGOING mới được tính điểm. Phân biệt mã không tồn tại và trạng thái không
//   phù hợp.
  11 │     rc = sqlite3_step(stmt);
  12 │     int result;
  13 │     if (rc == SQLITE_ROW) {
  14 │         const char *status = (const char *)sqlite3_column_text(stmt, 0);
  15 │         *x = (uint32_t)sqlite3_column_int64(stmt, 1);
  16 │         *o = (uint32_t)sqlite3_column_int64(stmt, 2);
  17 │         /* Ván đã kết thúc không được cộng điểm lần thứ hai. */
  18 │         result = status && !strcmp(status, "ONGOING") ? STORAGE_OK : STORAGE_ERR_INVALID;
  19 │     } else {
  20 │         result = rc == SQLITE_DONE ? STORAGE_ERR_NOTFOUND : map_sqlite_err(rc);
  21 │     }
  22 │     sqlite3_finalize(stmt);
  23 │     return result;
  24 │ }
```

</details>

#### M40.2 · `finish_game()`

[`src/storage/settlement.c:27–41`](../src/storage/settlement.c#L27-L41) · Cập nhật dòng ván thành FINISHED cùng kết quả, lý do và mốc chốt.

<details>
<summary>Đọc mã và giải thích dòng 27–41</summary>

```c
// L27–34 · Cập nhật dòng ván thành FINISHED cùng kết quả, lý do và mốc chốt.
  26 │ /* Ghi kết quả, lý do và thời điểm kết thúc vào bảng ván đấu. */
  27 │ static int finish_game(uint32_t id, const char *outcome, const char *reason, uint32_t winner) {
  28 │     const char *sql = "UPDATE games SET status='FINISHED', outcome=?, reason=?, "
  29 │                       "winner_id=?, settled_at=CURRENT_TIMESTAMP WHERE id=?;";
  30 │     sqlite3_stmt *stmt = NULL;
  31 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
  32 │     if (rc != SQLITE_OK) return map_sqlite_err(rc);
  33 │     sqlite3_bind_text(stmt, 1, outcome, -1, SQLITE_STATIC);
  34 │     sqlite3_bind_text(stmt, 2, reason, -1, SQLITE_STATIC);

// L35–40 · Hòa thì gắn NULL cho người thắng. Chạy câu lệnh và trả trạng thái.
  35 │     if (winner) sqlite3_bind_int64(stmt, 3, winner);
  36 │     else sqlite3_bind_null(stmt, 3);
  37 │     sqlite3_bind_int64(stmt, 4, id);
  38 │     rc = sqlite3_step(stmt);
  39 │     sqlite3_finalize(stmt);
  40 │     return rc == SQLITE_DONE ? STORAGE_OK : map_sqlite_err(rc);
  41 │ }
```

</details>

#### M40.3 · `update_player()`

[`src/storage/settlement.c:44–53`](../src/storage/settlement.c#L44-L53) · Gắn ID vào câu UPDATE đã chọn, thực thi và kiểm tra số dòng thay đổi.

<details>
<summary>Đọc mã và giải thích dòng 44–53</summary>

```c
// L44–52 · Gắn ID vào câu UPDATE đã chọn, thực thi và kiểm tra số dòng thay đổi.
  43 │ /* Thực hiện câu lệnh cập nhật thành tích cho đúng một tài khoản. */
  44 │ static int update_player(uint32_t id, const char *sql) {
  45 │     sqlite3_stmt *stmt = NULL;
  46 │     int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
  47 │     if (rc != SQLITE_OK) return map_sqlite_err(rc);
  48 │     sqlite3_bind_int64(stmt, 1, id);
  49 │     rc = sqlite3_step(stmt);
  50 │     sqlite3_finalize(stmt);
  51 │     if (rc != SQLITE_DONE) return map_sqlite_err(rc);
  52 │     return sqlite3_changes(g_db) == 1 ? STORAGE_OK : STORAGE_ERR_GENERIC;
  53 │ }
```

</details>

#### M40.4 · `score_players()`

[`src/storage/settlement.c:56–63`](../src/storage/settlement.c#L56-L63) · Chuẩn bị ba quy tắc điểm. Hòa mỗi người 1, thắng 3, thua chỉ tăng số trận thua.

<details>
<summary>Đọc mã và giải thích dòng 56–63</summary>

```c
// L56–59 · Chuẩn bị ba quy tắc điểm. Hòa mỗi người 1, thắng 3, thua chỉ tăng số trận thua.
  55 │ /* Cộng điểm và cập nhật số trận thắng, hòa, thua của hai người chơi. */
  56 │ static int score_players(uint32_t first, uint32_t second, bool draw) {
  57 │     const char *tie = "UPDATE users SET points=points+1, draws=draws+1 WHERE id=?;";
  58 │     const char *win = "UPDATE users SET points=points+3, wins=wins+1 WHERE id=?;";
  59 │     const char *loss = "UPDATE users SET losses=losses+1 WHERE id=?;";

// L60–62 · Nếu cập nhật người đầu thất bại thì dừng. Hàm gọi quyết định rollback cả giao
//   dịch.
  60 │     int result = update_player(first, draw ? tie : win);
  61 │     if (result != STORAGE_OK) return result;
  62 │     return update_player(second, draw ? tie : loss);
  63 │ }
```

</details>

#### M40.5 · `storage_settle_game()`

[`src/storage/settlement.c:66–99`](../src/storage/settlement.c#L66-L99) · Kiểm tra dữ liệu đầu vào, cấm trường hợp thắng và thua trùng người.

<details>
<summary>Đọc mã và giải thích dòng 66–99</summary>

```c
// L66–69 · Kiểm tra dữ liệu đầu vào, cấm trường hợp thắng và thua trùng người.
  65 │ /* Chốt ván và cập nhật điểm hai bên trong cùng một giao dịch. */
  66 │ int storage_settle_game(uint32_t game_id, const char *outcome, const char *reason,
  67 │                         uint32_t winner_id, uint32_t loser_id, bool is_draw) {
  68 │     if (!game_id || !outcome || !*outcome || !reason || !*reason) return STORAGE_ERR_INVALID;
  69 │     if (!is_draw && (!winner_id || !loser_id || winner_id == loser_id)) return STORAGE_ERR_INVALID;

// L71–77 · Khóa kết nối và BEGIN IMMEDIATE để chuẩn bị ghi. Lỗi mở giao dịch đi thẳng tới
//   unlock.
  71 │     pthread_mutex_lock(&g_storage_mutex);
  72 │     int result = STORAGE_ERR_GENERIC;
  73 │     if (!g_db) goto unlock;
  74 │     int rc = sqlite3_exec(g_db, "BEGIN IMMEDIATE;", NULL, NULL, NULL);
  75 │     if (rc != SQLITE_OK) {
  76 │         result = map_sqlite_err(rc);
  77 │         goto unlock;
  78 │     }

// L79–84 · Đọc lại trạng thái và xác nhận hai ID thực sự thuộc ván, tránh chấm nhầm.
  79 │     uint32_t x = 0, o = 0;
  80 │     result = read_players(game_id, &x, &o);
  81 │     if (result != STORAGE_OK) goto rollback;
  82 │     if (!is_draw && !((winner_id == x && loser_id == o) || (winner_id == o && loser_id == x))) {
  83 │         result = STORAGE_ERR_INVALID;
  84 │         goto rollback;
  85 │     }

// L86–89 · Chốt ván rồi cập nhật cả hai người. Mọi lỗi ở các bước này cùng đi tới rollback.
  86 │     result = finish_game(game_id, outcome, reason, is_draw ? 0 : winner_id);
  87 │     if (result != STORAGE_OK) goto rollback;
  88 │     result = score_players(is_draw ? x : winner_id, is_draw ? o : loser_id, is_draw);
  89 │     if (result != STORAGE_OK) goto rollback;

// L91–98 · COMMIT thành công mới trả kết quả cuối. Lỗi COMMIT cũng thử ROLLBACK, sau đó luôn
//   nhả mutex.
  91 │     rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
  92 │     if (rc == SQLITE_OK) goto unlock;
  93 │     result = map_sqlite_err(rc);
  94 │ rollback:
  95 │     sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
  96 │ unlock:
  97 │     pthread_mutex_unlock(&g_storage_mutex);
  98 │     return result;
  99 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m41" name="caro-m41"></a>

### M41. Phân trang và dựng lịch sử

[`src/storage/queries.c`](../src/storage/queries.c) · 3 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/storage/queries.c</summary>

```c
   1 │ /* Truy vấn bảng xếp hạng và lịch sử từng ván. */
   2 │ #include "storage_internal.h"
```

</details>

#### M41.1 · `storage_copy_text()`

[`src/storage/queries.c:5–11`](../src/storage/queries.c#L5-L11) · Chuyển một cột text sang chuỗi đích có giới hạn. Cột NULL được biểu diễn bằng chuỗi trống.

<details>
<summary>Đọc mã và giải thích dòng 5–11</summary>

```c
// L5–10 · Chuyển một cột text sang chuỗi đích có giới hạn. Cột NULL được biểu diễn bằng chuỗi
//   trống.
   4 │ /* Chép cột văn bản SQLite vào vùng đích, đổi NULL thành chuỗi rỗng. */
   5 │ static void storage_copy_text(char *dst, size_t dst_len, sqlite3_stmt *stmt, int col) {
   6 │     if (!dst || dst_len == 0) {
   7 │         return;
   8 │     }
   9 │     const unsigned char *s = sqlite3_column_text(stmt, col);
  10 │     snprintf(dst, dst_len, "%s", s ? (const char *)s : "");
  11 │ }
```

</details>

#### M41.2 · `storage_get_leaderboard()`

[`src/storage/queries.c:14–125`](../src/storage/queries.c#L14-L125) · Khởi tạo số hàng và tổng bằng 0. Không ghi vào mảng thiếu dung lượng.

<details>
<summary>Đọc mã và giải thích dòng 14–125</summary>

```c
// L14–27 · Khởi tạo số hàng và tổng bằng 0. Không ghi vào mảng thiếu dung lượng.
  13 │ /* Đọc một trang xếp hạng theo điểm, số trận thắng rồi tên người chơi. */
  14 │ int storage_get_leaderboard(uint32_t limit, uint32_t offset,
  15 │                             storage_leaderboard_entry_t *out_entries,
  16 │                             uint32_t max_entries,
  17 │                             uint32_t *out_count, uint32_t *out_total) {
  18 │     if (!out_count) {
  19 │         return STORAGE_ERR_INVALID;
  20 │     }
  21 │     if (max_entries > 0 && !out_entries) {
  22 │         return STORAGE_ERR_INVALID;
  23 │     }
  25 │     *out_count = 0;
  26 │     if (out_total) {
  27 │         *out_total = 0;
  28 │     }

// L30–39 · Bao lần đếm và lấy trang trong cùng giao dịch đọc.
  30 │     pthread_mutex_lock(&g_storage_mutex);
  31 │     if (!g_db) {
  32 │         pthread_mutex_unlock(&g_storage_mutex);
  33 │         return STORAGE_ERR_GENERIC;
  34 │     }
  36 │     int rc = sqlite3_exec(g_db, "BEGIN;", NULL, NULL, NULL);
  37 │     if (rc != SQLITE_OK) {
  38 │         pthread_mutex_unlock(&g_storage_mutex);
  39 │         return map_sqlite_err(rc);
  40 │     }

// L42–63 · SELECT COUNT(*) xác định tổng số tài khoản độc lập với kích thước trang.
  42 │     const char *count_sql = "SELECT COUNT(*) FROM users;";
  43 │     sqlite3_stmt *stmt = NULL;
  44 │     rc = sqlite3_prepare_v2(g_db, count_sql, -1, &stmt, NULL);
  45 │     if (rc != SQLITE_OK) {
  46 │         int err = map_sqlite_err(rc);
  47 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
  48 │         pthread_mutex_unlock(&g_storage_mutex);
  49 │         return err;
  50 │     }
  52 │     rc = sqlite3_step(stmt);
  53 │     if (rc != SQLITE_ROW) {
  54 │         int err = map_sqlite_err(rc);
  55 │         sqlite3_finalize(stmt);
  56 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
  57 │         pthread_mutex_unlock(&g_storage_mutex);
  58 │         return err;
  59 │     }
  61 │     uint32_t total = (uint32_t)sqlite3_column_int64(stmt, 0);
  62 │     sqlite3_finalize(stmt);
  63 │     stmt = NULL;

// L65–68 · Giới hạn lấy thực tế bằng số nhỏ hơn giữa yêu cầu và sức chứa mảng. Offset quá
//   cuối thì không cần đọc hàng.
  65 │     uint32_t effective_limit = (limit < max_entries) ? limit : max_entries;
  66 │     uint32_t count = 0;
  68 │     if (effective_limit > 0 && total > 0 && offset < total) {

// L69–83 · Sắp điểm giảm dần, số thắng giảm dần rồi tên tăng dần. LIMIT và OFFSET được bind
//   riêng.
  69 │         const char *list_sql =
  70 │             "SELECT id, username, points, wins, draws, losses "
  71 │             "FROM users "
  72 │             "ORDER BY points DESC, wins DESC, username ASC "
  73 │             "LIMIT ? OFFSET ?;";
  74 │         rc = sqlite3_prepare_v2(g_db, list_sql, -1, &stmt, NULL);
  75 │         if (rc != SQLITE_OK) {
  76 │             int err = map_sqlite_err(rc);
  77 │             (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
  78 │             pthread_mutex_unlock(&g_storage_mutex);
  79 │             return err;
  80 │         }
  82 │         sqlite3_bind_int64(stmt, 1, (sqlite3_int64)effective_limit);
  83 │         sqlite3_bind_int64(stmt, 2, (sqlite3_int64)offset);

// L85–95 · Ghi thông tin hàng vào mảng, vị trí hạng bằng offset + số đã đọc + 1.
  85 │         while (count < effective_limit && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
  86 │             storage_leaderboard_entry_t *e = &out_entries[count];
  87 │             memset(e, 0, sizeof(*e));
  88 │             e->user_id = (uint32_t)sqlite3_column_int64(stmt, 0);
  89 │             e->rank = offset + count + 1;
  90 │             storage_copy_text(e->username, sizeof(e->username), stmt, 1);
  91 │             e->points = sqlite3_column_int(stmt, 2);
  92 │             e->wins   = sqlite3_column_int(stmt, 3);
  93 │             e->draws  = sqlite3_column_int(stmt, 4);
  94 │             e->losses = sqlite3_column_int(stmt, 5);
  95 │             count++;
  96 │         }

// L98–124 · Lỗi duyệt thì rollback. Thành công kết thúc giao dịch rồi công bố số lượng.
  98 │         if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
  99 │             int err = map_sqlite_err(rc);
 100 │             sqlite3_finalize(stmt);
 101 │             (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 102 │             pthread_mutex_unlock(&g_storage_mutex);
 103 │             return err;
 104 │         }
 106 │         sqlite3_finalize(stmt);
 107 │         stmt = NULL;
 108 │     }
 110 │     rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
 111 │     if (rc != SQLITE_OK) {
 112 │         int err = map_sqlite_err(rc);
 113 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 114 │         pthread_mutex_unlock(&g_storage_mutex);
 115 │         return err;
 116 │     }
 118 │     *out_count = count;
 119 │     if (out_total) {
 120 │         *out_total = total;
 121 │     }
 123 │     pthread_mutex_unlock(&g_storage_mutex);
 124 │     return STORAGE_OK;
 125 │ }
```

</details>

#### M41.3 · `storage_get_game_log()`

[`src/storage/queries.c:128–279`](../src/storage/queries.c#L128-L279) · Đọc cả tóm tắt và nước đi trong một lần truy vấn lịch sử. Kiểm tra nơi chứa kết quả và mã ván.

<details>
<summary>Đọc mã và giải thích dòng 128–279</summary>

```c
// L128–153 · Đọc cả tóm tắt và nước đi trong một lần truy vấn lịch sử. Kiểm tra nơi chứa kết
//   quả và mã ván.
 127 │ /* Lấy thông tin ván và các nước đi theo thứ tự đã đánh. */
 128 │ int storage_get_game_log(uint32_t game_id,
 129 │                          storage_game_summary_t *out_summary,
 130 │                          storage_move_entry_t *out_moves,
 131 │                          uint32_t max_moves,
 132 │                          uint32_t *out_move_count) {
 133 │     if (game_id == 0) {
 134 │         return STORAGE_ERR_INVALID;
 135 │     }
 136 │     if (max_moves > 0 && (!out_moves || !out_move_count)) {
 137 │         return STORAGE_ERR_INVALID;
 138 │     }
 139 │     if (!out_summary && max_moves == 0 && !out_move_count) {
 140 │         return STORAGE_ERR_INVALID;
 141 │     }
 143 │     if (out_move_count) {
 144 │         *out_move_count = 0;
 145 │     }
 146 │     if (out_summary) {
 147 │         memset(out_summary, 0, sizeof(*out_summary));
 148 │     }
 150 │     pthread_mutex_lock(&g_storage_mutex);
 151 │     if (!g_db) {
 152 │         pthread_mutex_unlock(&g_storage_mutex);
 153 │         return STORAGE_ERR_GENERIC;
 154 │     }

// L156–159 · Mở giao dịch đọc để hai phần cùng dựa trên một trạng thái DB.
 156 │     int rc = sqlite3_exec(g_db, "BEGIN;", NULL, NULL, NULL);
 157 │     if (rc != SQLITE_OK) {
 158 │         pthread_mutex_unlock(&g_storage_mutex);
 159 │         return map_sqlite_err(rc);
 160 │     }

// L162–183 · JOIN tên X và O, LEFT JOIN người chiến thắng vì ván có thể hòa. Truy vấn con đếm
//   nước của ván này.
 162 │     const char *summary_sql =
 163 │         "SELECT g.id, g.player_x_id, g.player_o_id, g.winner_id, "
 164 │         "       ux.username, uo.username, "
 165 │         "       g.status, g.outcome, uw.username, g.reason, "
 166 │         "       g.created_at, g.settled_at, "
 167 │         "       (SELECT COUNT(*) FROM moves m WHERE m.game_id = g.id) AS total_moves "
 168 │         "FROM games g "
 169 │         "JOIN users ux ON ux.id = g.player_x_id "
 170 │         "JOIN users uo ON uo.id = g.player_o_id "
 171 │         "LEFT JOIN users uw ON uw.id = g.winner_id "
 172 │         "WHERE g.id = ?;";
 174 │     sqlite3_stmt *stmt = NULL;
 175 │     rc = sqlite3_prepare_v2(g_db, summary_sql, -1, &stmt, NULL);
 176 │     if (rc != SQLITE_OK) {
 177 │         int err = map_sqlite_err(rc);
 178 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 179 │         pthread_mutex_unlock(&g_storage_mutex);
 180 │         return err;
 181 │     }
 183 │     sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);

// L184–202 · Phân biệt ván không tồn tại và lỗi SQL. Lấy thông tin định danh khi có dòng.
 184 │     rc = sqlite3_step(stmt);
 185 │     if (rc == SQLITE_DONE) {
 186 │         sqlite3_finalize(stmt);
 187 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 188 │         pthread_mutex_unlock(&g_storage_mutex);
 189 │         return STORAGE_ERR_NOTFOUND;
 190 │     }
 191 │     if (rc != SQLITE_ROW) {
 192 │         int err = map_sqlite_err(rc);
 193 │         sqlite3_finalize(stmt);
 194 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 195 │         pthread_mutex_unlock(&g_storage_mutex);
 196 │         return err;
 197 │     }
 199 │     if (out_summary) {
 200 │         out_summary->game_id = (uint32_t)sqlite3_column_int64(stmt, 0);
 201 │         out_summary->player_x_id = (uint32_t)sqlite3_column_int64(stmt, 1);
 202 │         out_summary->player_o_id = (uint32_t)sqlite3_column_int64(stmt, 2);

// L203–218 · Chuyển winner NULL về 0, chép các trường tóm tắt và hủy statement đầu.
 203 │         out_summary->winner_id = (sqlite3_column_type(stmt, 3) == SQLITE_NULL)
 204 │                                  ? 0U
 205 │                                  : (uint32_t)sqlite3_column_int64(stmt, 3);
 206 │         storage_copy_text(out_summary->player_x_name, sizeof(out_summary->player_x_name), stmt, 4);
 207 │         storage_copy_text(out_summary->player_o_name, sizeof(out_summary->player_o_name), stmt, 5);
 208 │         storage_copy_text(out_summary->status, sizeof(out_summary->status), stmt, 6);
 209 │         storage_copy_text(out_summary->outcome, sizeof(out_summary->outcome), stmt, 7);
 210 │         storage_copy_text(out_summary->winner_name, sizeof(out_summary->winner_name), stmt, 8);
 211 │         storage_copy_text(out_summary->reason, sizeof(out_summary->reason), stmt, 9);
 212 │         storage_copy_text(out_summary->created_at, sizeof(out_summary->created_at), stmt, 10);
 213 │         storage_copy_text(out_summary->settled_at, sizeof(out_summary->settled_at), stmt, 11);
 214 │         out_summary->total_moves = (uint32_t)sqlite3_column_int64(stmt, 12);
 215 │     }
 217 │     sqlite3_finalize(stmt);
 218 │     stmt = NULL;

// L220–238 · Đọc các nước theo seq tăng dần, giới hạn số dòng theo sức chứa đích.
 220 │     uint32_t count = 0;
 221 │     if (max_moves > 0) {
 222 │         const char *moves_sql =
 223 │             "SELECT m.seq, m.user_id, u.username, m.stone, m.row, m.col, m.created_at "
 224 │             "FROM moves m "
 225 │             "JOIN users u ON u.id = m.user_id "
 226 │             "WHERE m.game_id = ? "
 227 │             "ORDER BY m.seq ASC "
 228 │             "LIMIT ?;";
 229 │         rc = sqlite3_prepare_v2(g_db, moves_sql, -1, &stmt, NULL);
 230 │         if (rc != SQLITE_OK) {
 231 │             int err = map_sqlite_err(rc);
 232 │             (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 233 │             pthread_mutex_unlock(&g_storage_mutex);
 234 │             return err;
 235 │         }
 237 │         sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);
 238 │         sqlite3_bind_int64(stmt, 2, (sqlite3_int64)max_moves);

// L240–250 · Chuyển từng dòng sang cấu trúc nước đi và tăng bộ đếm.
 240 │         while (count < max_moves && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
 241 │             storage_move_entry_t *m = &out_moves[count];
 242 │             memset(m, 0, sizeof(*m));
 243 │             m->seq = (uint32_t)sqlite3_column_int64(stmt, 0);
 244 │             m->user_id = (uint32_t)sqlite3_column_int64(stmt, 1);
 245 │             storage_copy_text(m->username, sizeof(m->username), stmt, 2);
 246 │             storage_copy_text(m->stone, sizeof(m->stone), stmt, 3);
 247 │             m->row = sqlite3_column_int(stmt, 4);
 248 │             m->col = sqlite3_column_int(stmt, 5);
 249 │             storage_copy_text(m->created_at, sizeof(m->created_at), stmt, 6);
 250 │             count++;
 251 │         }

// L253–278 · Xử lý lỗi đọc hay lỗi COMMIT, công bố số nước khi đọc xong và nhả khóa.
 253 │         if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
 254 │             int err = map_sqlite_err(rc);
 255 │             sqlite3_finalize(stmt);
 256 │             (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 257 │             pthread_mutex_unlock(&g_storage_mutex);
 258 │             return err;
 259 │         }
 261 │         sqlite3_finalize(stmt);
 262 │         stmt = NULL;
 263 │     }
 265 │     rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
 266 │     if (rc != SQLITE_OK) {
 267 │         int err = map_sqlite_err(rc);
 268 │         (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
 269 │         pthread_mutex_unlock(&g_storage_mutex);
 270 │         return err;
 271 │     }
 273 │     if (out_move_count) {
 274 │         *out_move_count = count;
 275 │     }
 277 │     pthread_mutex_unlock(&g_storage_mutex);
 278 │     return STORAGE_OK;
 279 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m42" name="caro-m42"></a>

### M42. Xác thực phía máy chủ

[`src/server/lobby/auth.c`](../src/server/lobby/auth.c) · 3 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/lobby/auth.c</summary>

```c
   1 │ #define _POSIX_C_SOURCE 200809L
   3 │ #include "auth.h"
   4 │ #include "sha256.h"
   5 │ #include <string.h>
   6 │ #include <stdio.h>
   7 │ #include <ctype.h>
   9 │ #if defined(_WIN32)
  10 │ #include <windows.h>
  11 │ #include <wincrypt.h>
  12 │ #else
  13 │ #include <fcntl.h>
  14 │ #include <unistd.h>
  15 │ #include <errno.h>
  16 │ #endif
```

</details>

#### M42.1 · `auth_generate_salt()`

[`src/server/lobby/auth.c:19–69`](../src/server/lobby/auth.c#L19-L69) · Chuẩn bị salt riêng cho tài khoản, yêu cầu đủ dung lượng chuỗi hex.

<details>
<summary>Đọc mã và giải thích dòng 19–69</summary>

```c
// L19–25 · Chuẩn bị salt riêng cho tài khoản, yêu cầu đủ dung lượng chuỗi hex.
  18 │ /* Tạo salt ngẫu nhiên và chuyển sang chuỗi hệ thập lục phân. */
  19 │ int auth_generate_salt(char *salt_hex, size_t max_len) {
  20 │     if (!salt_hex || max_len < AUTH_SALT_STR_SIZE) {
  21 │         return AUTH_ERR_BUFFER;
  22 │     }
  24 │     uint8_t raw_salt[AUTH_SALT_BYTES];
  25 │     memset(raw_salt, 0, sizeof(raw_salt));

// L27–37 · Windows lấy byte ngẫu nhiên bằng API hệ thống và giải phóng ngữ cảnh khi xong.
  27 │ #if defined(_WIN32)
  28 │     HCRYPTPROV hProv = 0;
  29 │     if (!CryptAcquireContext(&hProv, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT)) {
  30 │         return AUTH_ERR_RANDOM;
  31 │     }
  32 │     if (!CryptGenRandom(hProv, sizeof(raw_salt), raw_salt)) {
  33 │         CryptReleaseContext(hProv, 0);
  34 │         return AUTH_ERR_RANDOM;
  35 │     }
  36 │     CryptReleaseContext(hProv, 0);
  37 │ #else

// L38–57 · Linux đọc /dev/urandom đến khi đủ, thử lại EINTR, đóng fd nếu lỗi hoặc EOF.
  38 │     int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
  39 │     if (fd < 0) {
  40 │         return AUTH_ERR_RANDOM;
  41 │     }
  42 │     size_t total_read = 0;
  43 │     while (total_read < sizeof(raw_salt)) {
  44 │         ssize_t n = read(fd, raw_salt + total_read, sizeof(raw_salt) - total_read);
  45 │         if (n < 0) {
  46 │             if (errno == EINTR) continue;
  47 │             close(fd);
  48 │             return AUTH_ERR_RANDOM;
  49 │         }
  50 │         if (n == 0) {
  51 │             close(fd);
  52 │             return AUTH_ERR_RANDOM;
  53 │         }
  54 │         total_read += (size_t)n;
  55 │     }
  56 │     close(fd);
  57 │ #endif

// L59–68 · Mỗi byte trở thành hai chữ số hệ 16, thêm kết thúc chuỗi và dọn bộ đệm tạm.
  59 │     static const char hex_digits[] = "0123456789abcdef";
  60 │     for (size_t i = 0; i < AUTH_SALT_BYTES; ++i) {
  61 │         salt_hex[i * 2]     = hex_digits[(raw_salt[i] >> 4) & 0x0F];
  62 │         salt_hex[i * 2 + 1] = hex_digits[raw_salt[i] & 0x0F];
  63 │     }
  64 │     salt_hex[AUTH_SALT_HEX_LEN] = '\0';
  66 │     /* Sanitize raw random bytes from stack */
  67 │     memset(raw_salt, 0, sizeof(raw_salt));
  68 │     return AUTH_OK;
  69 │ }
```

</details>

#### M42.2 · `auth_hash_password()`

[`src/server/lobby/auth.c:72–95`](../src/server/lobby/auth.c#L72-L95) · Kiểm tra đầu vào và kích thước salt, chuẩn bị ngữ cảnh băm.

<details>
<summary>Đọc mã và giải thích dòng 72–95</summary>

```c
// L72–85 · Kiểm tra đầu vào và kích thước salt, chuẩn bị ngữ cảnh băm.
  71 │ /* Băm mật khẩu cùng chuỗi salt để tạo giá trị lưu cho tài khoản. */
  72 │ int auth_hash_password(const char *password, const char *salt_hex,
  73 │                        char *hash_hex, size_t max_len) {
  74 │     if (!password || !salt_hex || !hash_hex || max_len < AUTH_HASH_STR_SIZE) {
  75 │         return AUTH_ERR_INVALID;
  76 │     }
  78 │     size_t salt_len = strlen(salt_hex);
  79 │     if (salt_len != AUTH_SALT_HEX_LEN) {
  80 │         return AUTH_ERR_INVALID;
  81 │     }
  83 │     /* Stream: SHA-256(password + salt_hex) without intermediate heap allocation */
  84 │     sha256_ctx_t ctx;
  85 │     uint8_t digest[SHA256_DIGEST_SIZE];

// L87–90 · Nạp các byte mật khẩu rồi chuỗi salt dạng hex theo đúng thứ tự. Phía server thực
//   hiện bước này sau khi nhận LOGIN.
  87 │     sha256_init(&ctx);
  88 │     sha256_update(&ctx, password, strlen(password));
  89 │     sha256_update(&ctx, salt_hex, salt_len);
  90 │     sha256_final(&ctx, digest);

// L92–94 · Đổi kết quả sang chữ để lưu, dọn mảng tạm và trả trạng thái.
  92 │     int rc = sha256_to_hex(digest, hash_hex, max_len);
  93 │     memset(digest, 0, sizeof(digest));
  94 │     return (rc == 0) ? AUTH_OK : AUTH_ERR_BUFFER;
  95 │ }
```

</details>

#### M42.3 · `auth_verify_password()`

[`src/server/lobby/auth.c:98–126`](../src/server/lobby/auth.c#L98-L126) · Kiểm tra độ dài trước khi tính giá trị ứng viên từ thông tin đăng nhập.

<details>
<summary>Đọc mã và giải thích dòng 98–126</summary>

```c
// L98–105 · Kiểm tra độ dài trước khi tính giá trị ứng viên từ thông tin đăng nhập.
  97 │ /* Kiểm tra mật khẩu bằng cách đối chiếu giá trị băm với bản đã lưu. */
  98 │ bool auth_verify_password(const char *password, const char *salt_hex,
  99 │                           const char *stored_hash_hex) {
 100 │     if (!password || !salt_hex || !stored_hash_hex) {
 101 │         return false;
 102 │     }
 104 │     if (strlen(salt_hex) != AUTH_SALT_HEX_LEN || strlen(stored_hash_hex) != AUTH_HASH_HEX_LEN) {
 105 │         return false;
 106 │     }

// L108–113 · Dùng đúng hàm tạo giá trị lưu ban đầu, dừng khi tính thất bại.
 108 │     char candidate_hash[AUTH_HASH_STR_SIZE];
 109 │     if (auth_hash_password(password, salt_hex, candidate_hash, sizeof(candidate_hash)) != AUTH_OK) {
 110 │         return false;
 111 │     }
 113 │     /* Constant-time comparison: evaluate all 64 characters unconditionally */

// L114–123 · Duyệt toàn bộ chuỗi hex, chuẩn hóa chữ hoa của giá trị lưu và tích lũy kết quả
//   so sánh.
 114 │     volatile unsigned char diff = 0;
 115 │     for (size_t i = 0; i < AUTH_HASH_HEX_LEN; ++i) {
 116 │         unsigned char c1 = (unsigned char)candidate_hash[i];
 117 │         unsigned char c2 = (unsigned char)stored_hash_hex[i];
 118 │         /* Lowercase normalization in case stored_hash_hex was uppercase */
 119 │         if (c2 >= 'A' && c2 <= 'Z') c2 = (unsigned char)(c2 + ('a' - 'A'));
 120 │         diff |= (c1 ^ c2);
 121 │     }
 123 │     /* Sanitize candidate hash */

// L124–125 · Dọn mảng tạm. Chỉ kết quả khớp toàn bộ mới trả true.
 124 │     memset(candidate_hash, 0, sizeof(candidate_hash));
 125 │     return (diff == 0);
 126 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m43" name="caro-m43"></a>

### M43. Thư viện băm dùng cho tài khoản

[`src/common/sha256.c`](../src/common/sha256.c) · 7 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/common/sha256.c</summary>

```c
   1 │ #include "sha256.h"
   2 │ #include <string.h>
   4 │ #define ROTRIGHT(a, b) (((a) >> (b)) | ((a) << (32 - (b))))
   5 │ #define CH(x, y, z)    (((x) & (y)) ^ (~(x) & (z)))
   6 │ #define MAJ(x, y, z)   (((x) & (y)) ^ ((x) & (z)) ^ ((y) & (z)))
   7 │ #define EP0(x)         (ROTRIGHT(x, 2) ^ ROTRIGHT(x, 13) ^ ROTRIGHT(x, 22))
   8 │ #define EP1(x)         (ROTRIGHT(x, 6) ^ ROTRIGHT(x, 11) ^ ROTRIGHT(x, 25))
   9 │ #define SIG0(x)        (ROTRIGHT(x, 7) ^ ROTRIGHT(x, 18) ^ ((x) >> 3))
  10 │ #define SIG1(x)        (ROTRIGHT(x, 17) ^ ROTRIGHT(x, 19) ^ ((x) >> 10))
  12 │ static const uint32_t K[64] = {
  13 │     0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5,
  14 │     0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
  15 │     0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
  16 │     0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
  17 │     0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
  18 │     0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
  19 │     0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7,
  20 │     0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
  21 │     0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
  22 │     0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
  23 │     0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3,
  24 │     0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
  25 │     0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
  26 │     0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
  27 │     0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
  28 │     0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2
  29 │ };
```

</details>

#### M43.1 · `sha256_transform()`

[`src/common/sha256.c:32–75`](../src/common/sha256.c#L32-L75) · Xử lý một khối dữ liệu theo SHA-256 và cập nhật trạng thái băm. Đây là hàm nội bộ của mô đun tài khoản.

<details>
<summary>Đọc mã và giải thích dòng 32–75</summary>

```c
// L32–74 · Xử lý một khối dữ liệu theo SHA-256 và cập nhật trạng thái băm. Đây là hàm nội bộ
//   của mô đun tài khoản.
  31 │ /* Xử lý một khối 64 byte và cập nhật trạng thái SHA-256. */
  32 │ static void sha256_transform(sha256_ctx_t *ctx, const uint8_t data[64]) {
  33 │     uint32_t a, b, c, d, e, f, g, h, t1, t2, m[64];
  35 │     for (int i = 0, j = 0; i < 16; ++i, j += 4) {
  36 │         m[i] = ((uint32_t)data[j] << 24) |
  37 │                ((uint32_t)data[j + 1] << 16) |
  38 │                ((uint32_t)data[j + 2] << 8) |
  39 │                ((uint32_t)data[j + 3]);
  40 │     }
  41 │     for (int i = 16; i < 64; ++i) {
  42 │         m[i] = SIG1(m[i - 2]) + m[i - 7] + SIG0(m[i - 15]) + m[i - 16];
  43 │     }
  45 │     a = ctx->state[0];
  46 │     b = ctx->state[1];
  47 │     c = ctx->state[2];
  48 │     d = ctx->state[3];
  49 │     e = ctx->state[4];
  50 │     f = ctx->state[5];
  51 │     g = ctx->state[6];
  52 │     h = ctx->state[7];
  54 │     for (int i = 0; i < 64; ++i) {
  55 │         t1 = h + EP1(e) + CH(e, f, g) + K[i] + m[i];
  56 │         t2 = EP0(a) + MAJ(a, b, c);
  57 │         h = g;
  58 │         g = f;
  59 │         f = e;
  60 │         e = d + t1;
  61 │         d = c;
  62 │         c = b;
  63 │         b = a;
  64 │         a = t1 + t2;
  65 │     }
  67 │     ctx->state[0] += a;
  68 │     ctx->state[1] += b;
  69 │     ctx->state[2] += c;
  70 │     ctx->state[3] += d;
  71 │     ctx->state[4] += e;
  72 │     ctx->state[5] += f;
  73 │     ctx->state[6] += g;
  74 │     ctx->state[7] += h;
  75 │ }
```

</details>

#### M43.2 · `sha256_init()`

[`src/common/sha256.c:78–90`](../src/common/sha256.c#L78-L90) · Đặt bộ đếm và trạng thái khởi đầu cho lần tính mới.

<details>
<summary>Đọc mã và giải thích dòng 78–90</summary>

```c
// L78–89 · Đặt bộ đếm và trạng thái khởi đầu cho lần tính mới.
  77 │ /* Đặt trạng thái và bộ đếm ban đầu cho lần băm mới. */
  78 │ void sha256_init(sha256_ctx_t *ctx) {
  79 │     if (!ctx) return;
  80 │     ctx->datalen = 0;
  81 │     ctx->bitlen = 0;
  82 │     ctx->state[0] = 0x6a09e667;
  83 │     ctx->state[1] = 0xbb67ae85;
  84 │     ctx->state[2] = 0x3c6ef372;
  85 │     ctx->state[3] = 0xa54ff53a;
  86 │     ctx->state[4] = 0x510e527f;
  87 │     ctx->state[5] = 0x9b05688c;
  88 │     ctx->state[6] = 0x1f83d9ab;
  89 │     ctx->state[7] = 0x5be0cd19;
  90 │ }
```

</details>

#### M43.3 · `sha256_update()`

[`src/common/sha256.c:93–106`](../src/common/sha256.c#L93-L106) · Nạp dữ liệu theo byte, xử lý mỗi khi đủ 64 byte và cộng 512 bit vào chiều dài đã xử lý.

<details>
<summary>Đọc mã và giải thích dòng 93–106</summary>

```c
// L93–103 · Nạp dữ liệu theo byte, xử lý mỗi khi đủ 64 byte và cộng 512 bit vào chiều dài đã
//   xử lý.
  92 │ /* Nạp thêm dữ liệu và xử lý từng khối đã đủ 64 byte. */
  93 │ void sha256_update(sha256_ctx_t *ctx, const void *data, size_t len) {
  94 │     if (!ctx || !data || len == 0) return;
  95 │     const uint8_t *p = (const uint8_t *)data;
  97 │     for (size_t i = 0; i < len; ++i) {
  98 │         ctx->data[ctx->datalen] = p[i];
  99 │         ctx->datalen++;
 100 │         if (ctx->datalen == 64) {
 101 │             sha256_transform(ctx, ctx->data);
 102 │             ctx->bitlen += 512;
 103 │             ctx->datalen = 0;
 104 │         }
 105 │     }
 106 │ }
```

</details>

#### M43.4 · `sha256_final()`

[`src/common/sha256.c:109–147`](../src/common/sha256.c#L109-L147) · Kết thúc phần còn lại, đệm và ghi độ dài, sau đó xuất kết quả dạng byte.

<details>
<summary>Đọc mã và giải thích dòng 109–147</summary>

```c
// L109–146 · Kết thúc phần còn lại, đệm và ghi độ dài, sau đó xuất kết quả dạng byte.
 108 │ /* Hoàn tất khối cuối và xuất giá trị băm SHA-256. */
 109 │ void sha256_final(sha256_ctx_t *ctx, uint8_t hash[SHA256_DIGEST_SIZE]) {
 110 │     if (!ctx || !hash) return;
 111 │     size_t i = ctx->datalen;
 113 │     /* Pad: append 0x80 */
 114 │     ctx->data[i++] = 0x80;
 116 │     /* If remaining space in block is less than 8 bytes for length, pad and transform */
 117 │     if (i > 56) {
 118 │         while (i < 64) ctx->data[i++] = 0x00;
 119 │         sha256_transform(ctx, ctx->data);
 120 │         memset(ctx->data, 0, 56);
 121 │     } else {
 122 │         while (i < 56) ctx->data[i++] = 0x00;
 123 │     }
 125 │     /* Append total bit length in big-endian */
 126 │     ctx->bitlen += (uint64_t)ctx->datalen * 8;
 127 │     ctx->data[63] = (uint8_t)(ctx->bitlen);
 128 │     ctx->data[62] = (uint8_t)(ctx->bitlen >> 8);
 129 │     ctx->data[61] = (uint8_t)(ctx->bitlen >> 16);
 130 │     ctx->data[60] = (uint8_t)(ctx->bitlen >> 24);
 131 │     ctx->data[59] = (uint8_t)(ctx->bitlen >> 32);
 132 │     ctx->data[58] = (uint8_t)(ctx->bitlen >> 40);
 133 │     ctx->data[57] = (uint8_t)(ctx->bitlen >> 48);
 134 │     ctx->data[56] = (uint8_t)(ctx->bitlen >> 56);
 135 │     sha256_transform(ctx, ctx->data);
 137 │     /* Output final state as big-endian bytes */
 138 │     for (int j = 0; j < 8; ++j) {
 139 │         hash[j * 4 + 0] = (uint8_t)((ctx->state[j] >> 24) & 0xff);
 140 │         hash[j * 4 + 1] = (uint8_t)((ctx->state[j] >> 16) & 0xff);
 141 │         hash[j * 4 + 2] = (uint8_t)((ctx->state[j] >> 8) & 0xff);
 142 │         hash[j * 4 + 3] = (uint8_t)(ctx->state[j] & 0xff);
 143 │     }
 145 │     /* Sanitize context */
 146 │     memset(ctx, 0, sizeof(*ctx));
 147 │ }
```

</details>

#### M43.5 · `sha256_hash()`

[`src/common/sha256.c:150–155`](../src/common/sha256.c#L150-L155) · Gói ba bước khởi tạo, nạp và kết thúc cho một vùng dữ liệu đã có sẵn.

<details>
<summary>Đọc mã và giải thích dòng 150–155</summary>

```c
// L150–154 · Gói ba bước khởi tạo, nạp và kết thúc cho một vùng dữ liệu đã có sẵn.
 149 │ /* Tính SHA-256 cho toàn bộ vùng dữ liệu trong một lần gọi. */
 150 │ void sha256_hash(const void *data, size_t len, uint8_t hash[SHA256_DIGEST_SIZE]) {
 151 │     sha256_ctx_t ctx;
 152 │     sha256_init(&ctx);
 153 │     sha256_update(&ctx, data, len);
 154 │     sha256_final(&ctx, hash);
 155 │ }
```

</details>

#### M43.6 · `sha256_to_hex()`

[`src/common/sha256.c:158–169`](../src/common/sha256.c#L158-L169) · Biểu diễn mỗi byte của digest bằng hai ký tự hex, kiểm tra dung lượng đích và thêm NUL.

<details>
<summary>Đọc mã và giải thích dòng 158–169</summary>

```c
// L158–168 · Biểu diễn mỗi byte của digest bằng hai ký tự hex, kiểm tra dung lượng đích và
//   thêm NUL.
 157 │ /* Chuyển các byte của giá trị băm thành chuỗi thập lục phân. */
 158 │ int sha256_to_hex(const uint8_t hash[SHA256_DIGEST_SIZE], char *out_hex, size_t max_out) {
 159 │     if (!hash || !out_hex || max_out < SHA256_HEX_SIZE) {
 160 │         return -1;
 161 │     }
 162 │     static const char hex_chars[] = "0123456789abcdef";
 163 │     for (size_t i = 0; i < SHA256_DIGEST_SIZE; ++i) {
 164 │         out_hex[i * 2]     = hex_chars[(hash[i] >> 4) & 0x0F];
 165 │         out_hex[i * 2 + 1] = hex_chars[hash[i] & 0x0F];
 166 │     }
 167 │     out_hex[SHA256_DIGEST_SIZE * 2] = '\0';
 168 │     return 0;
 169 │ }
```

</details>

#### M43.7 · `sha256_hash_hex()`

[`src/common/sha256.c:172–176`](../src/common/sha256.c#L172-L176) · Tính giá trị băm rồi trả ở dạng chuỗi hex để tiện dùng trong chương trình.

<details>
<summary>Đọc mã và giải thích dòng 172–176</summary>

```c
// L172–175 · Tính giá trị băm rồi trả ở dạng chuỗi hex để tiện dùng trong chương trình.
 171 │ /* Tính SHA-256 và trả kết quả dưới dạng chuỗi thập lục phân. */
 172 │ int sha256_hash_hex(const void *data, size_t len, char *out_hex, size_t max_out) {
 173 │     uint8_t digest[SHA256_DIGEST_SIZE];
 174 │     sha256_hash(data, len, digest);
 175 │     return sha256_to_hex(digest, out_hex, max_out);
 176 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m44" name="caro-m44"></a>

### M44. Quỹ giờ của từng ván và thời hạn poll

[`src/server/game/match_clock.c`](../src/server/game/match_clock.c) · 9 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/server/game/match_clock.c</summary>

```c
   1 │ /* Đồng hồ tính trên server bằng CLOCK_MONOTONIC. Không tạo luồng riêng cho mỗi ván. */
   2 │ #include "server_internal.h"
```

</details>

#### M44.1 · `ticking()`

[`src/server/game/match_clock.c:5–9`](../src/server/game/match_clock.c#L5-L9) · Chỉ đếm giờ khi bàn cờ đang nhận nước đi.

<details>
<summary>Đọc mã và giải thích dòng 5–9</summary>

```c
   4 │ /* Chỉ đếm giờ khi bàn cờ đang nhận nước đi. */
   5 │ static bool ticking(const game_slot_t *s) {
   6 │     return s && s->active && !s->pending_create && !s->settled &&
   7 │            !s->pending_move && !s->pending_settle && s->pending_disconnect_idx < 0 &&
   8 │            s->game.status == GAME_STATUS_IN_PROGRESS;
   9 │ }
```

</details>

#### M44.2 · `remaining()`

[`src/server/game/match_clock.c:12–15`](../src/server/game/match_clock.c#L12-L15) · Tính quỹ còn lại của bên đang đi tại thời điểm now.

<details>
<summary>Đọc mã và giải thích dòng 12–15</summary>

```c
  11 │ /* Tính quỹ còn lại của bên đang đi tại thời điểm now. */
  12 │ static int64_t remaining(const game_slot_t *s, int64_t now) {
  13 │     uint32_t bank = s->game.current_turn == CELL_X ? s->x_ms : s->o_ms;
  14 │     return (int64_t)bank - (now - s->turn_since_ms);
  15 │ }
```

</details>

#### M44.3 · `publish()`

[`src/server/game/match_clock.c:18–26`](../src/server/game/match_clock.c#L18-L26) · Chỉ gửi mốc thời gian khi đổi trạng thái; client tự vẽ các giây ở giữa.

<details>
<summary>Đọc mã và giải thích dòng 18–26</summary>

```c
  17 │ /* Chỉ gửi mốc thời gian khi đổi trạng thái; client tự vẽ các giây ở giữa. */
  18 │ static void publish(server_t *srv, const game_slot_t *s, char active) {
  19 │     char payload[80];
  20 │     snprintf(payload, sizeof(payload), "CLOCK\t%u\t%u\t%u\t%c\n",
  21 │              s->game.game_id, s->x_ms, s->o_ms, active);
  22 │     if (server_client_alive(srv, s->player_x_idx, s->player_x_gen))
  23 │         server_send_payload_str(srv, s->player_x_idx, payload);
  24 │     if (server_client_alive(srv, s->player_o_idx, s->player_o_gen))
  25 │         server_send_payload_str(srv, s->player_o_idx, payload);
  26 │ }
```

</details>

#### M44.4 · `clock_start()`

[`src/server/game/match_clock.c:29–32`](../src/server/game/match_clock.c#L29-L32) · Cấp quỹ bằng nhau cho X và O khi bắt đầu ván.

<details>
<summary>Đọc mã và giải thích dòng 29–32</summary>

```c
  28 │ /* Cấp quỹ bằng nhau cho X và O khi bắt đầu ván. */
  29 │ void clock_start(server_t *srv, game_slot_t *s) {
  30 │     s->x_ms = s->o_ms = srv->player_time_ms;
  31 │     clock_resume(srv, s);
  32 │ }
```

</details>

#### M44.5 · `clock_resume()`

[`src/server/game/match_clock.c:35–38`](../src/server/game/match_clock.c#L35-L38) · Đặt mốc đầu lượt và đồng bộ hai máy chơi.

<details>
<summary>Đọc mã và giải thích dòng 35–38</summary>

```c
  34 │ /* Đặt mốc đầu lượt và đồng bộ hai máy chơi. */
  35 │ void clock_resume(server_t *srv, game_slot_t *s) {
  36 │     s->turn_since_ms = server_current_time_ms();
  37 │     publish(srv, s, s->game.current_turn == CELL_X ? 'X' : 'O');
  38 │ }
```

</details>

#### M44.6 · `clock_pause()`

[`src/server/game/match_clock.c:41–46`](../src/server/game/match_clock.c#L41-L46) · Đóng băng quỹ khi chờ ghi nước đi hoặc chờ xử lý mất kết nối.

<details>
<summary>Đọc mã và giải thích dòng 41–46</summary>

```c
  40 │ /* Đóng băng quỹ khi chờ ghi nước đi hoặc chờ xử lý mất kết nối. */
  41 │ void clock_pause(server_t *srv, game_slot_t *s, int64_t now) {
  42 │     int64_t left = remaining(s, now);
  43 │     uint32_t *bank = s->game.current_turn == CELL_X ? &s->x_ms : &s->o_ms;
  44 │     *bank = left > 0 ? (uint32_t)left : 0;
  45 │     publish(srv, s, '-');
  46 │ }
```

</details>

#### M44.7 · `clock_expired()`

[`src/server/game/match_clock.c:49–59`](../src/server/game/match_clock.c#L49-L59) · Xử thua khi hết giờ và hạn chế tần suất thử lại nếu SQLite bận.

<details>
<summary>Đọc mã và giải thích dòng 49–59</summary>

```c
  48 │ /* Xử thua khi hết giờ và hạn chế tần suất thử lại nếu SQLite bận. */
  49 │ bool clock_expired(server_t *srv, game_slot_t *s, int64_t now) {
  50 │     if (!ticking(s) || remaining(s, now) > 0) return false;
  51 │     /* Khi SQLite bận, ván vẫn hết giờ. Không nhận thêm nước đi trong lúc thử lại. */
  52 │     if (now < s->timeout_retry_ms) return true;
  53 │     bool x_lost = s->game.current_turn == CELL_X;
  54 │     int loser = x_lost ? s->player_x_idx : s->player_o_idx;
  55 │     int winner = x_lost ? s->player_o_idx : s->player_x_idx;
  56 │     s->timeout_retry_ms = now + 500;
  57 │     game_manager_conclude(srv, s->game.game_id, "WIN", "TIMEOUT", winner, loser, false);
  58 │     return true;
  59 │ }
```

</details>

#### M44.8 · `clock_poll_timeout()`

[`src/server/game/match_clock.c:62–71`](../src/server/game/match_clock.c#L62-L71) · poll() phải thức dậy kể cả khi cả hai người chơi đều không gửi dữ liệu.

<details>
<summary>Đọc mã và giải thích dòng 62–71</summary>

```c
  61 │ /* poll() phải thức dậy kể cả khi cả hai người chơi đều không gửi dữ liệu. */
  62 │ int clock_poll_timeout(server_t *srv, int max_wait) {
  63 │     int64_t now = server_current_time_ms();
  64 │     for (int i = 0; i < CARO_MAX_GAMES && max_wait > 0; i++) {
  65 │         game_slot_t *s = &srv->games[i];
  66 │         if (!ticking(s)) continue;
  67 │         int64_t delay = s->timeout_retry_ms > now ? s->timeout_retry_ms - now : remaining(s, now);
  68 │         if (delay < max_wait) max_wait = delay <= 0 ? 0 : (int)delay;
  69 │     }
  70 │     return max_wait;
  71 │ }
```

</details>

#### M44.9 · `clock_check_all()`

[`src/server/game/match_clock.c:74–78`](../src/server/game/match_clock.c#L74-L78) · Kiểm tra hạn của mọi ván sau khi poll thức dậy.

<details>
<summary>Đọc mã và giải thích dòng 74–78</summary>

```c
  73 │ /* Kiểm tra hạn của mọi ván sau khi poll thức dậy. */
  74 │ void clock_check_all(server_t *srv) {
  75 │     int64_t now = server_current_time_ms();
  76 │     for (int i = 0; i < CARO_MAX_GAMES; i++)
  77 │         clock_expired(srv, &srv->games[i], now);
  78 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m45" name="caro-m45"></a>

### M45. Nội suy quỹ giờ từ bản tin CLOCK

[`src/client/clock.c`](../src/client/clock.c) · 4 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/clock.c</summary>

```c
   1 │ /* Các giao diện chỉ hiển thị giờ, kết quả ván do server quyết định. */
   2 │ #include "client_internal.h"
   3 │ #include <time.h>
```

</details>

#### M45.1 · `now_ms()`

[`src/client/clock.c:6–10`](../src/client/clock.c#L6-L10) · Lấy mốc thời gian đơn điệu của máy khách theo mili giây.

<details>
<summary>Đọc mã và giải thích dòng 6–10</summary>

```c
   5 │ /* Lấy mốc thời gian đơn điệu của máy khách theo mili giây. */
   6 │ static int64_t now_ms(void) {
   7 │     struct timespec t;
   8 │     clock_gettime(CLOCK_MONOTONIC, &t);
   9 │     return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
  10 │ }
```

</details>

#### M45.2 · `seconds_left()`

[`src/client/clock.c:13–15`](../src/client/clock.c#L13-L15) · Làm tròn lên và không hiển thị thời gian âm.

<details>
<summary>Đọc mã và giải thích dòng 13–15</summary>

```c
  12 │ /* Làm tròn lên và không hiển thị thời gian âm. */
  13 │ static int seconds_left(uint32_t bank, int64_t elapsed) {
  14 │     return elapsed >= bank ? 0 : (int)((bank - elapsed + 999) / 1000);
  15 │ }
```

</details>

#### M45.3 · `client_clock_tick()`

[`src/client/clock.c:18–27`](../src/client/clock.c#L18-L27) · Cập nhật số giây hiển thị từ mốc CLOCK gần nhất.

<details>
<summary>Đọc mã và giải thích dòng 18–27</summary>

```c
  17 │ /* Cập nhật số giây hiển thị từ mốc CLOCK gần nhất. */
  18 │ bool client_clock_tick(client_clock_t *c) {
  19 │     if (!c->active) return false;
  20 │     int64_t elapsed = now_ms() - c->synced_ms;
  21 │     int x = seconds_left(c->x_ms, c->active == 'X' ? elapsed : 0);
  22 │     int o = seconds_left(c->o_ms, c->active == 'O' ? elapsed : 0);
  23 │     if (x == c->x_seconds && o == c->o_seconds) return false;
  24 │     c->x_seconds = x;
  25 │     c->o_seconds = o;
  26 │     return true;
  27 │ }
```

</details>

#### M45.4 · `client_clock_sync()`

[`src/client/clock.c:30–36`](../src/client/clock.c#L30-L36) · Thay mốc cũ bằng quỹ giờ server gửi sau mỗi lần đổi trạng thái.

<details>
<summary>Đọc mã và giải thích dòng 30–36</summary>

```c
  29 │ /* Thay mốc cũ bằng quỹ giờ server gửi sau mỗi lần đổi trạng thái. */
  30 │ void client_clock_sync(client_clock_t *c, const protocol_msg_t *msg) {
  31 │     c->x_ms = msg->data.clock.x_ms;
  32 │     c->o_ms = msg->data.clock.o_ms;
  33 │     c->active = msg->data.clock.active;
  34 │     c->synced_ms = now_ms();
  35 │     client_clock_tick(c);
  36 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m46" name="caro-m46"></a>

### M46. Cấu hình terminal ANSI và khôi phục khi thoát

[`src/client/ansi/tui_terminal.c`](../src/client/ansi/tui_terminal.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/ansi/tui_terminal.c</summary>

```c
   1 │ /* Cấu hình terminal Linux/WSL. Tự quay về CLI khi đọc stdin từ pipe. */
   2 │ #include "tui_draw.h"
   3 │ #include <stdio.h>
   4 │ #include <stdlib.h>
   5 │ #include <string.h>
   6 │ #include <errno.h>
   7 │ #include <signal.h>
   8 │ #include <sys/ioctl.h>
   9 │ #include <termios.h>
  10 │ #include <unistd.h>
  12 │ static struct termios saved;
  13 │ static bool enabled;
```

</details>

#### M46.1 · `restore()`

[`src/client/ansi/tui_terminal.c:16–22`](../src/client/ansi/tui_terminal.c#L16-L22) · Trả terminal về cấu hình ban đầu.

<details>
<summary>Đọc mã và giải thích dòng 16–22</summary>

```c
  15 │ /* Trả terminal về cấu hình ban đầu. */
  16 │ static void restore(void) {
  17 │     if (!enabled) return;
  18 │     enabled = false;
  19 │     tcsetattr(STDIN_FILENO, TCSANOW, &saved);
  20 │     fputs("\033[?1006l\033[?1000l\033[0m\033[?25h\033[?1049l", stdout);
  21 │     fflush(stdout);
  22 │ }
```

</details>

#### M46.2 · `tui_start()`

[`src/client/ansi/tui_terminal.c:25–50`](../src/client/ansi/tui_terminal.c#L25-L50) · Bật chế độ nhập trực tiếp và báo chuột SGR.

<details>
<summary>Đọc mã và giải thích dòng 25–50</summary>

```c
  24 │ /* Bật chế độ nhập trực tiếp và báo chuột SGR. */
  25 │ bool tui_start(client_ctx_t *ctx) {
  26 │     if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &saved) < 0) {
  27 │         fputs("--tui needs an interactive terminal (Linux or WSL).\n", stderr);
  28 │         return false;
  29 │     }
  30 │     struct termios raw = saved;
  31 │     raw.c_lflag &= ~(ICANON | ECHO | IEXTEN);
  32 │     raw.c_iflag &= ~(IXON | ICRNL);
  33 │     raw.c_cc[VMIN] = 1;
  34 │     raw.c_cc[VTIME] = 0;
  35 │     raw.c_cc[VSUSP] = _POSIX_VDISABLE;
  36 │     if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) < 0) return false;
  37 │     enabled = true;
  38 │     atexit(restore);
  39 │     signal(SIGHUP, client_request_stop);
  40 │     signal(SIGQUIT, client_request_stop);
  41 │     ctx->ui = calloc(1, sizeof(*ctx->ui));
  42 │     if (!ctx->ui) {
  43 │         restore();
  44 │         return false;
  45 │     }
  46 │     ctx->ui->dirty = true;
  47 │     /* Màn hình riêng, ẩn con trỏ, báo nhấn/nhả chuột ở định dạng SGR. */
  48 │     fputs("\033[?1049h\033[?25l\033[?1000h\033[?1006h", stdout);
  49 │     return true;
  50 │ }
```

</details>

#### M46.3 · `tui_end()`

[`src/client/ansi/tui_terminal.c:53–57`](../src/client/ansi/tui_terminal.c#L53-L57) · Khôi phục terminal và giải phóng giao diện.

<details>
<summary>Đọc mã và giải thích dòng 53–57</summary>

```c
  52 │ /* Khôi phục terminal và giải phóng giao diện. */
  53 │ void tui_end(client_ctx_t *ctx) {
  54 │     restore();
  55 │     free(ctx->ui);
  56 │     ctx->ui = NULL;
  57 │ }
```

</details>

#### M46.4 · `tui_refresh()`

[`src/client/ansi/tui_terminal.c:60–82`](../src/client/ansi/tui_terminal.c#L60-L82) · Cập nhật đồng hồ và vẽ lại khi kích thước thay đổi.

<details>
<summary>Đọc mã và giải thích dòng 60–82</summary>

```c
  59 │ /* Cập nhật đồng hồ và vẽ lại khi kích thước thay đổi. */
  60 │ static void tui_refresh(client_ctx_t *ctx) {
  61 │     terminal_ui_t *ui = ctx->ui;
  62 │     struct winsize size;
  63 │     if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 &&
  64 │         (ui->cols != size.ws_col || ui->rows != size.ws_row)) {
  65 │         ui->cols = size.ws_col;
  66 │         ui->rows = size.ws_row;
  67 │         fputs("\033[0m\033[2J", stdout);
  68 │         ui->dirty = true;
  69 │     }
  70 │     if (ctx->state == CLI_STATE_IN_GAME && client_clock_tick(&ctx->clock)) {
  71 │         if (!ctx->clock.x_seconds || !ctx->clock.o_seconds) ui->dirty = true;
  72 │         if (!ui->dirty && !ui->small && !ui->quit) {
  73 │             draw_clocks(ctx);
  74 │             fflush(stdout);
  75 │         }
  76 │     }
  77 │     if (ui->dirty && !ui->quit) {
  78 │         tui_draw(ctx);
  79 │         fflush(stdout);
  80 │         ui->dirty = false;
  81 │     }
  82 │ }
```

</details>

#### M46.5 · `tui_step()`

[`src/client/ansi/tui_terminal.c:85–97`](../src/client/ansi/tui_terminal.c#L85-L97) · Chỉ gọi read khi poll báo có dữ liệu nhập.

<details>
<summary>Đọc mã và giải thích dòng 85–97</summary>

```c
  84 │ /* Chỉ gọi read khi poll báo có dữ liệu nhập. */
  85 │ void tui_step(client_ctx_t *ctx, bool readable, bool redraw, bool *running) {
  86 │     if (redraw) ctx->ui->dirty = true;
  87 │     tui_refresh(ctx);
  88 │     if (readable) {
  89 │         char input[512];
  90 │         ssize_t n = read(STDIN_FILENO, input, sizeof(input));
  91 │         if (n < 0 && errno == EINTR) return;
  92 │         if (n <= 0) { *running = false; return; }
  93 │         tui_input(ctx, input, (size_t)n);
  94 │         tui_refresh(ctx);
  95 │     }
  96 │     if (ctx->ui->quit) *running = false;
  97 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m47" name="caro-m47"></a>

### M47. Ghép các chuỗi phím và tọa độ SGR

[`src/client/ansi/tui_input.c`](../src/client/ansi/tui_input.c) · 3 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/ansi/tui_input.c</summary>

```c
   1 │ /* Một lần read() có thể nhận nửa chuỗi SGR, nhiều phím, hoặc cả nhấn lẫn nhả. */
   2 │ #include "tui.h"
   3 │ #include <stdio.h>
```

</details>

#### M47.1 · `click()`

[`src/client/ansi/tui_input.c:6–25`](../src/client/ansi/tui_input.c#L6-L25) · Đổi tọa độ chuột thành ô cờ hoặc nút bấm.

<details>
<summary>Đọc mã và giải thích dòng 6–25</summary>

```c
   5 │ /* Đổi tọa độ chuột thành ô cờ hoặc nút bấm. */
   6 │ static void click(client_ctx_t *ctx, int column, int line) {
   7 │     terminal_ui_t *ui = ctx->ui;
   8 │     if (ui->small) return;
   9 │     int x = column - ui->left, y = line - ui->top;
  10 │     if (ctx->state == CLI_STATE_IN_GAME && !ui->confirm &&
  11 │         x >= GRID_X && x < GRID_X + CARO_BOARD_SIZE * CELL_WIDTH &&
  12 │         y >= GRID_Y && y < GRID_Y + CARO_BOARD_SIZE) {
  13 │         ui->col = (x - GRID_X) / CELL_WIDTH;
  14 │         ui->row = y - GRID_Y;
  15 │         tui_place(ctx);
  16 │         return;
  17 │     }
  18 │     for (int i = 0; i < ui->count; i++) {
  19 │         const hit_t *h = &ui->targets[i];
  20 │         if (y == h->y && x >= h->x && x < h->x + h->width) {
  21 │             tui_action(ctx, h->action, h->index);
  22 │             return;
  23 │         }
  24 │     }
  25 │ }
```

</details>

#### M47.2 · `escape_sequence()`

[`src/client/ansi/tui_input.c:28–45`](../src/client/ansi/tui_input.c#L28-L45) · Giải mã chuỗi điều khiển của chuột và phím mũi tên.

<details>
<summary>Đọc mã và giải thích dòng 28–45</summary>

```c
  27 │ /* Giải mã chuỗi điều khiển của chuột và phím mũi tên. */
  28 │ static void escape_sequence(client_ctx_t *ctx) {
  29 │     const char *s = ctx->ui->escape;
  30 │     if (s[1] != '[') return;
  31 │     if (s[2] == '<') {
  32 │         unsigned button, col, row;
  33 │         char type;
  34 │         if (sscanf(s + 3, "%5u;%5u;%5u%c", &button, &col, &row, &type) == 4 &&
  35 │             button == 0 && type == 'M' && col && row)
  36 │             click(ctx, (int)col, (int)row);
  37 │     } else {
  38 │         switch (s[2]) {
  39 │             case 'A': tui_key(ctx, KEY_UP); break;
  40 │             case 'B': tui_key(ctx, KEY_DOWN); break;
  41 │             case 'C': tui_key(ctx, KEY_RIGHT); break;
  42 │             case 'D': tui_key(ctx, KEY_LEFT); break;
  43 │         }
  44 │     }
  45 │ }
```

</details>

#### M47.3 · `tui_input()`

[`src/client/ansi/tui_input.c:48–68`](../src/client/ansi/tui_input.c#L48-L68) · Ghép chuỗi điều khiển qua nhiều lần đọc.

<details>
<summary>Đọc mã và giải thích dòng 48–68</summary>

```c
  47 │ /* Ghép chuỗi điều khiển qua nhiều lần đọc. */
  48 │ void tui_input(client_ctx_t *ctx, const char *bytes, size_t len) {
  49 │     terminal_ui_t *ui = ctx->ui;
  50 │     for (size_t i = 0; i < len && !ui->quit; i++) {
  51 │         unsigned char c = (unsigned char)bytes[i];
  52 │         if (c == 27) {
  53 │             ui->escape[0] = (char)c;
  54 │             ui->esc_len = 1;
  55 │         } else if (!ui->esc_len) {
  56 │             tui_key(ctx, c);
  57 │         } else if (ui->esc_len == sizeof(ui->escape) - 1 || (ui->esc_len == 1 && c != '[')) {
  58 │             ui->esc_len = 0;
  59 │         } else {
  60 │             ui->escape[ui->esc_len++] = (char)c;
  61 │             if (ui->esc_len > 2 && c >= 0x40 && c <= 0x7e) {
  62 │                 ui->escape[ui->esc_len] = 0;
  63 │                 escape_sequence(ctx);
  64 │                 ui->esc_len = 0;
  65 │             }
  66 │         }
  67 │     }
  68 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m48" name="caro-m48"></a>

### M48. Phím tắt và thao tác trên giao diện ANSI

[`src/client/ansi/tui_actions.c`](../src/client/ansi/tui_actions.c) · 7 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/ansi/tui_actions.c</summary>

```c
   1 │ /* Nút và phím tắt gọi chung lệnh với CLI. Click bàn cờ gửi tọa độ đã ánh xạ. */
   2 │ #include "tui.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
```

</details>

#### M48.1 · `command()`

[`src/client/ansi/tui_actions.c:7–13`](../src/client/ansi/tui_actions.c#L7-L13) · Chuyển thao tác thành lệnh dùng chung với CLI.

<details>
<summary>Đọc mã và giải thích dòng 7–13</summary>

```c
   6 │ /* Chuyển thao tác thành lệnh dùng chung với CLI. */
   7 │ static void command(client_ctx_t *ctx, const char *text) {
   8 │     char line[160];
   9 │     bool running = true;
  10 │     snprintf(line, sizeof(line), "%s", text);
  11 │     client_dispatch_user_input(ctx, line, &running);
  12 │     if (!running) ctx->ui->quit = true;
  13 │ }
```

</details>

#### M48.2 · `tui_place()`

[`src/client/ansi/tui_actions.c:16–30`](../src/client/ansi/tui_actions.c#L16-L30) · Kiểm tra ô và gửi nước đi của người chơi.

<details>
<summary>Đọc mã và giải thích dòng 16–30</summary>

```c
  15 │ /* Kiểm tra ô và gửi nước đi của người chơi. */
  16 │ void tui_place(client_ctx_t *ctx) {
  17 │     terminal_ui_t *ui = ctx->ui;
  18 │     if (ctx->state != CLI_STATE_IN_GAME || ui->confirm || ui->move_sent) return;
  19 │     if (ctx->current_turn != ctx->my_stone) {
  20 │         tui_note(ui, "Chờ đối thủ đi quân.");
  21 │     } else if (ctx->board[ui->row][ui->col] != CELL_EMPTY) {
  22 │         tui_note(ui, "Ô này đã có quân.");
  23 │     } else {
  24 │         char coords[24];
  25 │         snprintf(coords, sizeof(coords), "%d %d", ui->row, ui->col);
  26 │         client_move(ctx, coords);
  27 │         ui->move_sent = ctx->move_pending;
  28 │         tui_note(ui, ui->move_sent ? "Đang xác nhận nước đi..." : "Không gửi được nước đi.");
  29 │     }
  30 │ }
```

</details>

#### M48.3 · `credentials()`

[`src/client/ansi/tui_actions.c:33–44`](../src/client/ansi/tui_actions.c#L33-L44) · Gửi thông tin đăng ký hoặc đăng nhập.

<details>
<summary>Đọc mã và giải thích dòng 33–44</summary>

```c
  32 │ /* Gửi thông tin đăng ký hoặc đăng nhập. */
  33 │ static void credentials(client_ctx_t *ctx, bool login) {
  34 │     terminal_ui_t *ui = ctx->ui;
  35 │     if (ctx->logged_in || ctx->last_pending_cmd != CMD_UNKNOWN) return;
  36 │     if (!ui->name[0] || !ui->password[0]) {
  37 │         ui->password_focus = ui->name[0] != 0;
  38 │         tui_note(ui, "Nhập tên và mật khẩu trước.");
  39 │         return;
  40 │     }
  41 │     char line[128];
  42 │     snprintf(line, sizeof(line), "%s %s %s", login ? "login" : "register", ui->name, ui->password);
  43 │     command(ctx, line);
  44 │ }
```

</details>

#### M48.4 · `select_player()`

[`src/client/ansi/tui_actions.c:47–52`](../src/client/ansi/tui_actions.c#L47-L52) · Đặt con trỏ vào trang chứa người chơi đã chọn.

<details>
<summary>Đọc mã và giải thích dòng 47–52</summary>

```c
  46 │ /* Đặt con trỏ vào trang chứa người chơi đã chọn. */
  47 │ static void select_player(terminal_ui_t *ui, int index) {
  48 │     if (index < 0) index = 0;
  49 │     if (index >= ui->players_count && ui->players_count) index = ui->players_count - 1;
  50 │     ui->selected = ui->players_count ? index : 0;
  51 │     ui->page = ui->selected / PAGE_SIZE;
  52 │ }
```

</details>

#### M48.5 · `tui_action()`

[`src/client/ansi/tui_actions.c:55–111`](../src/client/ansi/tui_actions.c#L55-L111) · Xử lý thao tác bấm nút theo màn hình hiện tại.

<details>
<summary>Đọc mã và giải thích dòng 55–111</summary>

```c
  54 │ /* Xử lý thao tác bấm nút theo màn hình hiện tại. */
  55 │ void tui_action(client_ctx_t *ctx, action_t action, int index) {
  56 │     terminal_ui_t *ui = ctx->ui;
  57 │     ui->dirty = true;
  58 │     if (action == A_EXIT && ctx->state != CLI_STATE_IN_GAME) {
  59 │         ui->quit = true;
  60 │         return;
  61 │     }
  62 │     if (action == A_BACK) {
  63 │         ui->ranking = ui->result = false;
  64 │         tui_note(ui, "");
  65 │         return;
  66 │     }
  67 │     if (!ctx->logged_in) {
  68 │         switch (action) {
  69 │             case A_NAME: ui->password_focus = false; break;
  70 │             case A_PASSWORD: ui->password_focus = true; break;
  71 │             case A_LOGIN: credentials(ctx, true); break;
  72 │             case A_REGISTER: credentials(ctx, false); break;
  73 │             default: break;
  74 │         }
  75 │     } else if (ctx->state == CLI_STATE_IN_GAME) {
  76 │         switch (action) {
  77 │             case A_DRAW: command(ctx, "draw"); break;
  78 │             case A_DRAW_YES: command(ctx, "accept_draw"); break;
  79 │             case A_DRAW_NO: command(ctx, "decline_draw"); break;
  80 │             case A_RESIGN: ui->confirm = true; break;
  81 │             case A_CANCEL: ui->confirm = false; break;
  82 │             case A_CONFIRM:
  83 │                 if (ui->confirm) command(ctx, "resign");
  84 │                 ui->confirm = false;
  85 │                 break;
  86 │             default: break;
  87 │         }
  88 │     } else if (ctx->state == CLI_STATE_IN_INVITE && ctx->pending_invite_id) {
  89 │         if (action == A_ACCEPT) command(ctx, "accept");
  90 │         if (action == A_DECLINE) command(ctx, "decline");
  91 │     } else if (ctx->state == CLI_STATE_IN_LOBBY && !ui->result && !ui->ranking) {
  92 │         switch (action) {
  93 │             case A_REFRESH: command(ctx, "online"); break;
  94 │             case A_RANK:
  95 │                 ui->ranking = true;
  96 │                 ui->leaders_count = 0;
  97 │                 command(ctx, "rank 10");
  98 │                 break;
  99 │             case A_PREV: select_player(ui, (ui->page - 1) * PAGE_SIZE); break;
 100 │             case A_NEXT: select_player(ui, (ui->page + 1) * PAGE_SIZE); break;
 101 │             case A_CHALLENGE:
 102 │                 if (index >= 0 && index < ui->players_count && ctx->last_pending_cmd == CMD_UNKNOWN) {
 103 │                     char line[64];
 104 │                     snprintf(line, sizeof(line), "challenge %s", ui->players[index]);
 105 │                     command(ctx, line);
 106 │                 }
 107 │                 break;
 108 │             default: break;
 109 │         }
 110 │     }
 111 │ }
```

</details>

#### M48.6 · `edit_field()`

[`src/client/ansi/tui_actions.c:114–130`](../src/client/ansi/tui_actions.c#L114-L130) · Sửa ô tên đăng nhập hoặc mật khẩu.

<details>
<summary>Đọc mã và giải thích dòng 114–130</summary>

```c
 113 │ /* Sửa ô tên đăng nhập hoặc mật khẩu. */
 114 │ static void edit_field(client_ctx_t *ctx, int key) {
 115 │     terminal_ui_t *ui = ctx->ui;
 116 │     if (ctx->last_pending_cmd != CMD_UNKNOWN) return;
 117 │     char *field = ui->password_focus ? ui->password : ui->name;
 118 │     size_t n = strlen(field);
 119 │     size_t limit = ui->password_focus ? sizeof(ui->password) : sizeof(ui->name);
 120 │     if (key == '\t') ui->password_focus = !ui->password_focus;
 121 │     else if (key == '\r' || key == '\n') {
 122 │         if (!ui->password_focus) ui->password_focus = true;
 123 │         else credentials(ctx, true);
 124 │     } else if (key == 127 || key == 8) {
 125 │         if (n) field[n - 1] = 0;
 126 │     } else if (key >= 33 && key <= 126 && n + 1 < limit) {
 127 │         field[n] = (char)key;
 128 │         field[n + 1] = 0;
 129 │     }
 130 │ }
```

</details>

#### M48.7 · `tui_key()`

[`src/client/ansi/tui_actions.c:133–165`](../src/client/ansi/tui_actions.c#L133-L165) · Xử lý phím tắt theo trạng thái của người chơi.

<details>
<summary>Đọc mã và giải thích dòng 133–165</summary>

```c
 132 │ /* Xử lý phím tắt theo trạng thái của người chơi. */
 133 │ void tui_key(client_ctx_t *ctx, int key) {
 134 │     terminal_ui_t *ui = ctx->ui;
 135 │     bool enter = key == '\r' || key == '\n';
 136 │     ui->dirty = true;
 137 │     if (key == 4) { ui->quit = true; return; }
 138 │     if (ui->small) return;
 139 │     if (!ctx->logged_in) {
 140 │         edit_field(ctx, key);
 141 │     } else if (ui->result || ui->ranking) {
 142 │         if (enter || key == 'b') tui_action(ctx, A_BACK, 0);
 143 │     } else if (ctx->state == CLI_STATE_IN_GAME) {
 144 │         if (ui->confirm) {
 145 │             if (key == 'y') tui_action(ctx, A_CONFIRM, 0);
 146 │             else if (key == 'n') tui_action(ctx, A_CANCEL, 0);
 147 │         } else if (key == KEY_UP && ui->row > 0) ui->row--;
 148 │         else if (key == KEY_DOWN && ui->row < CARO_BOARD_SIZE - 1) ui->row++;
 149 │         else if (key == KEY_LEFT && ui->col > 0) ui->col--;
 150 │         else if (key == KEY_RIGHT && ui->col < CARO_BOARD_SIZE - 1) ui->col++;
 151 │         else if (enter || key == ' ') tui_place(ctx);
 152 │         else if (key == 'r') tui_action(ctx, A_RESIGN, 0);
 153 │         else if (key == 'd') tui_action(ctx, A_DRAW, 0);
 154 │         else if (ctx->draw_offered_to_me && (key == 'y' || key == 'n'))
 155 │             tui_action(ctx, key == 'y' ? A_DRAW_YES : A_DRAW_NO, 0);
 156 │     } else if (key == 'q') ui->quit = true;
 157 │     else if (ctx->state == CLI_STATE_IN_INVITE) {
 158 │         if (key == 'y' || enter) tui_action(ctx, A_ACCEPT, 0);
 159 │         if (key == 'n') tui_action(ctx, A_DECLINE, 0);
 160 │     } else if (key == KEY_DOWN) select_player(ui, ui->selected + 1);
 161 │     else if (key == KEY_UP) select_player(ui, ui->selected - 1);
 162 │     else if (enter) tui_action(ctx, A_CHALLENGE, ui->selected);
 163 │     else if (key == 't') tui_action(ctx, A_RANK, 0);
 164 │     else if (key == 'f') tui_action(ctx, A_REFRESH, 0);
 165 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m49" name="caro-m49"></a>

### M49. Hiển thị sự kiện của server trên giao diện ANSI

[`src/client/ansi/tui_events.c`](../src/client/ansi/tui_events.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/ansi/tui_events.c</summary>

```c
   1 │ /* Dữ liệu riêng của giao diện. Trạng thái phiên và bàn cờ vẫn do events.c xử lý. */
   2 │ #include "tui.h"
   3 │ #include <stdio.h>
   4 │ #include <string.h>
```

</details>

#### M49.1 · `tui_note()`

[`src/client/ansi/tui_events.c:7–10`](../src/client/ansi/tui_events.c#L7-L10) · Lưu thông báo và đánh dấu cần vẽ lại.

<details>
<summary>Đọc mã và giải thích dòng 7–10</summary>

```c
   6 │ /* Lưu thông báo và đánh dấu cần vẽ lại. */
   7 │ void tui_note(terminal_ui_t *ui, const char *text) {
   8 │     snprintf(ui->hint, sizeof(ui->hint), "%s", text);
   9 │     ui->dirty = true;
  10 │ }
```

</details>

#### M49.2 · `tui_notice()`

[`src/client/ansi/tui_events.c:13–15`](../src/client/ansi/tui_events.c#L13-L15) · Chuyển thông báo chung đến giao diện ANSI.

<details>
<summary>Đọc mã và giải thích dòng 13–15</summary>

```c
  12 │ /* Chuyển thông báo chung đến giao diện ANSI. */
  13 │ void tui_notice(client_ctx_t *ctx, const char *text) {
  14 │     tui_note(ctx->ui, text);
  15 │ }
```

</details>

#### M49.3 · `online()`

[`src/client/ansi/tui_events.c:18–41`](../src/client/ansi/tui_events.c#L18-L41) · Cập nhật danh sách người có thể mời.

<details>
<summary>Đọc mã và giải thích dòng 18–41</summary>

```c
  17 │ /* Cập nhật danh sách người có thể mời. */
  18 │ static void online(client_ctx_t *ctx, const protocol_msg_t *m) {
  19 │     terminal_ui_t *ui = ctx->ui;
  20 │     ui->players_count = 0;
  21 │     for (int i = 3; i < m->token_count && ui->players_count < 64; i++) {
  22 │         const char *name = m->tokens[i], *state = strrchr(name, ':');
  23 │         if (!state || strcmp(state, ":LOBBY")) continue;
  24 │         size_t n = (size_t)(state - name);
  25 │         if (!n || n >= sizeof(ui->players[0])) continue;
  26 │         char user[32];
  27 │         memcpy(user, name, n);
  28 │         user[n] = 0;
  29 │         if (!client_strcasecmp(user, ctx->username)) {
  30 │             if (ctx->state == CLI_STATE_IN_INVITE && ctx->pending_invite_id) {
  31 │                 ctx->pending_invite_id = 0;
  32 │                 ctx->state = CLI_STATE_IN_LOBBY;
  33 │                 tui_note(ui, "Lời mời không còn hiệu lực.");
  34 │             }
  35 │             continue;
  36 │         }
  37 │         strcpy(ui->players[ui->players_count++], user);
  38 │     }
  39 │     if (ui->selected >= ui->players_count) ui->selected = 0;
  40 │     ui->page = ui->selected / PAGE_SIZE;
  41 │ }
```

</details>

#### M49.4 · `finish()`

[`src/client/ansi/tui_events.c:44–64`](../src/client/ansi/tui_events.c#L44-L64) · Hiện kết quả và dừng đồng hồ sau khi nhận GAME_OVER.

<details>
<summary>Đọc mã và giải thích dòng 44–64</summary>

```c
  43 │ /* Hiện kết quả và dừng đồng hồ sau khi nhận GAME_OVER. */
  44 │ static void finish(client_ctx_t *ctx, const protocol_msg_t *m) {
  45 │     terminal_ui_t *ui = ctx->ui;
  46 │     if (m->token_count < 5 || m->game_id != ui->game_id) return;
  47 │     bool won = !client_strcasecmp(m->tokens[3], ctx->username);
  48 │     const char *title = !strcmp(m->tokens[2], "DRAW") ? "HÒA" :
  49 │                         !strcmp(m->tokens[2], "ABORTED") ? "ĐÃ HỦY" : won ? "BẠN THẮNG" : "BẠN THUA";
  50 │     const char *reason = m->tokens[4];
  51 │     if (!strcmp(reason, "TIMEOUT")) {
  52 │         if (ctx->current_turn == CELL_X) ctx->clock.x_seconds = 0;
  53 │         else ctx->clock.o_seconds = 0;
  54 │         reason = won ? "Đối thủ hết giờ" : "Bạn đã hết giờ";
  55 │     } else if (!strcmp(reason, "RESIGNATION")) reason = "Đầu hàng";
  56 │     else if (!strcmp(reason, "FIVE_IN_A_ROW")) reason = "Năm quân liên tiếp";
  57 │     else if (!strcmp(reason, "DISCONNECT")) reason = "Mất kết nối";
  58 │     else if (!strcmp(reason, "MUTUAL_AGREEMENT")) reason = "Hai bên đồng ý";
  59 │     else if (!strcmp(reason, "BOARD_FULL")) reason = "Bàn cờ đã đầy";
  60 │     snprintf(ui->hint, sizeof(ui->hint), "%s  /  %.80s", title, reason);
  61 │     ui->result = true;
  62 │     ui->confirm = false;
  63 │     ctx->clock.active = '-';
  64 │ }
```

</details>

#### M49.5 · `tui_event()`

[`src/client/ansi/tui_events.c:67–111`](../src/client/ansi/tui_events.c#L67-L111) · Cập nhật phần riêng của giao diện trước khi xử lý trạng thái chung.

<details>
<summary>Đọc mã và giải thích dòng 67–111</summary>

```c
  66 │ /* Cập nhật phần riêng của giao diện trước khi xử lý trạng thái chung. */
  67 │ void tui_event(client_ctx_t *ctx, const protocol_msg_t *m) {
  68 │     terminal_ui_t *ui = ctx->ui;
  69 │     ui->dirty = true;
  70 │     switch (m->cmd) {
  71 │         case CMD_ONLINE_LIST: online(ctx, m); break;
  72 │         case CMD_LEADERBOARD_HDR: ui->leaders_count = 0; break;
  73 │         case CMD_LEADERBOARD_ROW:
  74 │             if (ui->leaders_count < PAGE_SIZE)
  75 │                 ui->leaders[ui->leaders_count++] = m->data.leaderboard_row;
  76 │             break;
  77 │         case CMD_LEADERBOARD_END:
  78 │         case CMD_GAME_LOG_HDR:
  79 │         case CMD_GAME_LOG_MOVE:
  80 │         case CMD_GAME_LOG_END: break;
  81 │         case CMD_OK:
  82 │             if (ctx->last_pending_cmd == CMD_REGISTER)
  83 │                 tui_note(ui, "Đã tạo tài khoản. Bấm Đăng nhập để chơi.");
  84 │             else {
  85 │                 if (ctx->last_pending_cmd == CMD_LOGIN) memset(ui->password, 0, sizeof(ui->password));
  86 │                 tui_note(ui, "");
  87 │             }
  88 │             break;
  89 │         case CMD_CHALLENGE_REQ:
  90 │             ui->ranking = ui->result = false;
  91 │             tui_note(ui, "");
  92 │             break;
  93 │         case CMD_GAME_START:
  94 │             ui->row = ui->col = CARO_BOARD_SIZE / 2;
  95 │             ui->confirm = ui->result = ui->ranking = ui->move_sent = false;
  96 │             ui->game_id = m->game_id;
  97 │             tui_note(ui, "");
  98 │             break;
  99 │         case CMD_MOVE_ACK:
 100 │         case CMD_MOVE_BROADCAST:
 101 │             ui->move_sent = false;
 102 │             tui_note(ui, "");
 103 │             break;
 104 │         case CMD_GAME_OVER: finish(ctx, m); break;
 105 │         case CMD_DRAW_RESP: tui_note(ui, "Đối thủ từ chối hòa."); break;
 106 │         case CMD_ERR: ui->move_sent = false; break;
 107 │         case CMD_OFFER_DRAW:
 108 │         case CMD_STATS_UPDATE: break;
 109 │         default: break;
 110 │     }
 111 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m50" name="caro-m50"></a>

### M50. Bàn cờ và đồng hồ ANSI

[`src/client/ansi/tui_board.c`](../src/client/ansi/tui_board.c) · 5 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/ansi/tui_board.c</summary>

```c
   1 │ /* Bàn 15 × 15. Mỗi ô rộng ba cột để dễ bấm cả phần bên cạnh quân. */
   2 │ #include "tui_draw.h"
   3 │ #include <stdio.h>
```

</details>

#### M50.1 · `bank()`

[`src/client/ansi/tui_board.c:6–15`](../src/client/ansi/tui_board.c#L6-L15) · Vẽ quỹ giờ của một người chơi.

<details>
<summary>Đọc mã và giải thích dòng 6–15</summary>

```c
   5 │ /* Vẽ quỹ giờ của một người chơi. */
   6 │ static void bank(client_ctx_t *ctx, char mark, int x, int seconds, const char *name) {
   7 │     terminal_ui_t *ui = ctx->ui;
   8 │     bool turn = ctx->clock.active == mark && !ui->result;
   9 │     int color = mark == 'X' ? MINT : GOLD;
  10 │     if (seconds <= 10 && turn) color = RED;
  11 │     char time[24] = "--:--";
  12 │     if (ctx->clock.active) snprintf(time, sizeof(time), "%02d:%02d", seconds / 60, seconds % 60);
  13 │     paint(ui, x, 2, turn ? INK : color, turn ? color : PANEL, " %c %c %-10.10s %s ",
  14 │           turn ? '>' : ' ', mark, name, time);
  15 │ }
```

</details>

#### M50.2 · `draw_clocks()`

[`src/client/ansi/tui_board.c:18–22`](../src/client/ansi/tui_board.c#L18-L22) · Hiển thị thời gian còn lại của cả hai người chơi.

<details>
<summary>Đọc mã và giải thích dòng 18–22</summary>

```c
  17 │ /* Hiển thị thời gian còn lại của cả hai người chơi. */
  18 │ void draw_clocks(client_ctx_t *ctx) {
  19 │     bool x = ctx->my_stone == CELL_X;
  20 │     bank(ctx, 'X', 3, ctx->clock.x_seconds, x ? ctx->username : ctx->opponent_name);
  21 │     bank(ctx, 'O', 28, ctx->clock.o_seconds, x ? ctx->opponent_name : ctx->username);
  22 │ }
```

</details>

#### M50.3 · `board()`

[`src/client/ansi/tui_board.c:25–46`](../src/client/ansi/tui_board.c#L25-L46) · Vẽ bàn cờ và đánh dấu nước vừa đi.

<details>
<summary>Đọc mã và giải thích dòng 25–46</summary>

```c
  24 │ /* Vẽ bàn cờ và đánh dấu nước vừa đi. */
  25 │ static void board(client_ctx_t *ctx) {
  26 │     terminal_ui_t *ui = ctx->ui;
  27 │     for (int col = 0; col < CARO_BOARD_SIZE; col++)
  28 │         paint(ui, GRID_X + col * CELL_WIDTH, GRID_Y - 1, FOG, BG, " %c ", 'A' + col);
  29 │     for (int row = 0; row < CARO_BOARD_SIZE; row++) {
  30 │         paint(ui, 2, GRID_Y + row, FOG, BG, "%2d", row + 1);
  31 │         for (int col = 0; col < CARO_BOARD_SIZE; col++) {
  32 │             caro_cell_t piece = ctx->board[row][col];
  33 │             bool last = row == ctx->last_row && col == ctx->last_col;
  34 │             bool cursor = !ui->result && row == ui->row && col == ui->col;
  35 │             char stone = piece == CELL_X ? 'X' : piece == CELL_O ? 'O' : '.';
  36 │             int color = piece == CELL_X ? MINT : piece == CELL_O ? GOLD : EDGE;
  37 │             int bg = (row + col) % 2 ? ALT : PANEL;
  38 │             if (last) bg = piece == CELL_X ? MINT : GOLD;
  39 │             else if (cursor) bg = ACTIVE;
  40 │             if (last) color = INK;
  41 │             else if (cursor && piece == CELL_EMPTY) color = TEXT;
  42 │             paint(ui, GRID_X + col * CELL_WIDTH, GRID_Y + row, color, bg,
  43 │                   cursor ? "[%c]" : " %c ", stone);
  44 │         }
  45 │     }
  46 │ }
```

</details>

#### M50.4 · `controls()`

[`src/client/ansi/tui_board.c:49–70`](../src/client/ansi/tui_board.c#L49-L70) · Hiện các nút điều khiển trong ván.

<details>
<summary>Đọc mã và giải thích dòng 49–70</summary>

```c
  48 │ /* Hiện các nút điều khiển trong ván. */
  49 │ static void controls(client_ctx_t *ctx) {
  50 │     terminal_ui_t *ui = ctx->ui;
  51 │     if (ui->result) {
  52 │         button(ui, 3, 21, MINT, "Về sảnh [Enter]", A_BACK);
  53 │         button(ui, 26, 21, PANEL, "Thoát", A_EXIT);
  54 │         paint(ui, 3, 23, GOLD, BG, "%s", ui->hint);
  55 │     } else if (ui->confirm) {
  56 │         button(ui, 3, 21, RED, "Đầu hàng [Y]", A_CONFIRM);
  57 │         button(ui, 22, 21, PANEL, "Hủy [N]", A_CANCEL);
  58 │         paint(ui, 3, 23, RED, BG, "Xác nhận bỏ cuộc? Đồng hồ vẫn chạy.");
  59 │     } else if (ctx->draw_offered_to_me) {
  60 │         button(ui, 3, 21, MINT, "Đồng ý hòa [Y]", A_DRAW_YES);
  61 │         button(ui, 24, 21, PANEL, "Từ chối [N]", A_DRAW_NO);
  62 │         paint(ui, 3, 23, GOLD, BG, "Đối thủ đề nghị hòa.");
  63 │     } else {
  64 │         if (!ctx->draw_offered_by_me) button(ui, 3, 21, PANEL, "Xin hòa [D]", A_DRAW);
  65 │         else paint(ui, 3, 21, FOG, BG, "Đã xin hòa");
  66 │         button(ui, 23, 21, PANEL, "Đầu hàng [R]", A_RESIGN);
  67 │         paint(ui, 3, 23, ui->hint[0] ? GOLD : FOG, BG, "%s", ui->hint[0] ? ui->hint :
  68 │               "Bấm ô trống  /  ← ↑ ↓ → chọn  /  Enter đi");
  69 │     }
  70 │ }
```

</details>

#### M50.5 · `draw_match()`

[`src/client/ansi/tui_board.c:73–101`](../src/client/ansi/tui_board.c#L73-L101) · Vẽ lượt, đồng hồ, bàn cờ và các nút trong trận.

<details>
<summary>Đọc mã và giải thích dòng 73–101</summary>

```c
  72 │ /* Vẽ lượt, đồng hồ, bàn cờ và các nút trong trận. */
  73 │ void draw_match(client_ctx_t *ctx) {
  74 │     terminal_ui_t *ui = ctx->ui;
  75 │     bool x = ctx->my_stone == CELL_X;
  76 │     bool my_turn = ctx->current_turn == ctx->my_stone;
  77 │     paint(ui, 21, 1, TEXT, PANEL, "Ván #%u", ui->game_id);
  78 │     paint(ui, ui->width - 10, 1, x ? MINT : GOLD, PANEL, "Bạn: %c", x ? 'X' : 'O');
  79 │     draw_clocks(ctx);
  80 │     const char *status = my_turn ? "ĐẾN LƯỢT BẠN" : "CHỜ ĐỐI THỦ";
  81 │     if (ui->result) status = "ĐÃ KẾT THÚC";
  82 │     else if (ui->move_sent || ctx->clock.active == '-') status = "ĐANG CHỜ SERVER";
  83 │     else if ((ctx->clock.active == 'X' && !ctx->clock.x_seconds) || (ctx->clock.active == 'O' && !ctx->clock.o_seconds))
  84 │         status = "CHỜ KẾT QUẢ";
  85 │     paint(ui, 3, 3, TEXT, BG, "%s", status);
  86 │     paint(ui, 28, 3, FOG, BG, "Đã đi: %u nước", ctx->last_seq);
  87 │     board(ctx);
  88 │     if (ui->width >= 76) {
  89 │         paint(ui, 53, 6, FOG, BG, "NƯỚC VỪA ĐI");
  90 │         if (ctx->last_seq)
  91 │             paint(ui, 53, 8, TEXT, BG, "%c   %c%d", ctx->last_stone == CELL_X ? 'X' : 'O',
  92 │                   'A' + ctx->last_col, ctx->last_row + 1);
  93 │         else paint(ui, 53, 8, TEXT, BG, "X đi trước");
  94 │         paint(ui, 53, 11, FOG, BG, "LUẬT CHƠI");
  95 │         paint(ui, 53, 13, TEXT, BG, "5 quân liền hàng");
  96 │         paint(ui, 53, 14, TEXT, BG, "là thắng.");
  97 │         paint(ui, 53, 16, TEXT, BG, "Hết giờ là thua.");
  98 │         paint(ui, 53, 18, FOG, BG, "Giờ tính cả ván.");
  99 │     }
 100 │     controls(ctx);
 101 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)

<a id="caro-m51" name="caro-m51"></a>

### M51. Màn hình sảnh, đăng nhập và xếp hạng ANSI

[`src/client/ansi/tui_draw.c`](../src/client/ansi/tui_draw.c) · 9 hàm · [Về bảng tra cứu](#caro-phan-12)

<details>
<summary>Khai báo ngoài hàm và thư viện của src/client/ansi/tui_draw.c</summary>

```c
   1 │ /* Các màn hình ngoài ván. Cùng tọa độ dùng để vẽ nút và nhận click. */
   2 │ #include "tui_draw.h"
   3 │ #include <string.h>
   4 │ #include <stdarg.h>
   5 │ #include <stdio.h>
```

</details>

#### M51.1 · `cells()`

[`src/client/ansi/tui_draw.c:8–12`](../src/client/ansi/tui_draw.c#L8-L12) · Nhãn tiếng Việt dùng UTF-8 dựng sẵn. Không in mã điều khiển từ tên người chơi.

<details>
<summary>Đọc mã và giải thích dòng 8–12</summary>

```c
   7 │ /* Nhãn tiếng Việt dùng UTF-8 dựng sẵn. Không in mã điều khiển từ tên người chơi. */
   8 │ static int cells(const char *s) {
   9 │     int width = 0;
  10 │     while (*s) if (((unsigned char)*s++ & 0xc0) != 0x80) width++;
  11 │     return width;
  12 │ }
```

</details>

#### M51.2 · `paint()`

[`src/client/ansi/tui_draw.c:15–26`](../src/client/ansi/tui_draw.c#L15-L26) · In văn bản đúng độ rộng và màu của vùng vẽ.

<details>
<summary>Đọc mã và giải thích dòng 15–26</summary>

```c
  14 │ /* In văn bản đúng độ rộng và màu của vùng vẽ. */
  15 │ void paint(const terminal_ui_t *ui, int x, int y, int fg, int bg, const char *fmt, ...) {
  16 │     char buf[512];
  17 │     va_list args;
  18 │     va_start(args, fmt);
  19 │     vsnprintf(buf, sizeof(buf), fmt, args);
  20 │     va_end(args);
  21 │     printf("\033[%d;%dH\033[38;5;%d;48;5;%dm", ui->top + y, ui->left + x, fg, bg);
  22 │     for (const unsigned char *p = (const unsigned char *)buf; *p; p++) {
  23 │         if ((*p & 0xc0) != 0x80 && x++ > ui->width) break;
  24 │         putchar(*p < 32 || *p == 127 ? '?' : *p);
  25 │     }
  26 │ }
```

</details>

#### M51.3 · `target()`

[`src/client/ansi/tui_draw.c:29–32`](../src/client/ansi/tui_draw.c#L29-L32) · Lưu vị trí nhận chuột cho thao tác tương ứng.

<details>
<summary>Đọc mã và giải thích dòng 29–32</summary>

```c
  28 │ /* Lưu vị trí nhận chuột cho thao tác tương ứng. */
  29 │ static void target(terminal_ui_t *ui, int x, int y, int width, action_t action, int index) {
  30 │     if (ui->count < (int)(sizeof(ui->targets) / sizeof(ui->targets[0])))
  31 │         ui->targets[ui->count++] = (hit_t){x, y, width, action, index};
  32 │ }
```

</details>

#### M51.4 · `button()`

[`src/client/ansi/tui_draw.c:35–38`](../src/client/ansi/tui_draw.c#L35-L38) · Vẽ nút và đăng ký vùng bấm.

<details>
<summary>Đọc mã và giải thích dòng 35–38</summary>

```c
  34 │ /* Vẽ nút và đăng ký vùng bấm. */
  35 │ void button(terminal_ui_t *ui, int x, int y, int color, const char *text, action_t action) {
  36 │     paint(ui, x, y, color == PANEL ? TEXT : INK, color, "  %s  ", text);
  37 │     target(ui, x, y, cells(text) + 4, action, 0);
  38 │ }
```

</details>

#### M51.5 · `field()`

[`src/client/ansi/tui_draw.c:41–45`](../src/client/ansi/tui_draw.c#L41-L45) · Vẽ ô nhập đang được chọn.

<details>
<summary>Đọc mã và giải thích dòng 41–45</summary>

```c
  40 │ /* Vẽ ô nhập đang được chọn. */
  41 │ static void field(terminal_ui_t *ui, int x, int y, action_t act, const char *text, bool focus) {
  42 │     int skip = strlen(text) > 31 ? (int)strlen(text) - 31 : 0;
  43 │     paint(ui, x, y, focus ? MINT : TEXT, PANEL, " %s %-32s ", focus ? ">" : " ", text + skip);
  44 │     target(ui, x, y, 36, act, 0);
  45 │ }
```

</details>

#### M51.6 · `login()`

[`src/client/ansi/tui_draw.c:48–62`](../src/client/ansi/tui_draw.c#L48-L62) · Vẽ màn hình đăng ký và đăng nhập.

<details>
<summary>Đọc mã và giải thích dòng 48–62</summary>

```c
  47 │ /* Vẽ màn hình đăng ký và đăng nhập. */
  48 │ static void login(terminal_ui_t *ui) {
  49 │     int x = (ui->width - 36) / 2 + 1;
  50 │     char mask[64] = {0};
  51 │     memset(mask, '*', strlen(ui->password));
  52 │     paint(ui, x, 4, MINT, BG, "X  O    C  A  R  O    /    15 × 15");
  53 │     paint(ui, x, 6, TEXT, BG, "Đăng nhập hoặc tạo tài khoản");
  54 │     paint(ui, x, 8, FOG, BG, "Tên người chơi");
  55 │     field(ui, x, 9, A_NAME, ui->name, !ui->password_focus);
  56 │     paint(ui, x, 11, FOG, BG, "Mật khẩu");
  57 │     field(ui, x, 12, A_PASSWORD, mask, ui->password_focus);
  58 │     button(ui, x, 15, MINT, "Đăng nhập", A_LOGIN);
  59 │     button(ui, x + 16, 15, GOLD, "Đăng ký", A_REGISTER);
  60 │     paint(ui, x, 17, FOG, BG, "Tab chuyển ô  /  Enter đăng nhập");
  61 │     button(ui, x, 19, PANEL, "Thoát", A_EXIT);
  62 │ }
```

</details>

#### M51.7 · `lobby()`

[`src/client/ansi/tui_draw.c:65–94`](../src/client/ansi/tui_draw.c#L65-L94) · Vẽ danh sách đối thủ và các lời mời.

<details>
<summary>Đọc mã và giải thích dòng 65–94</summary>

```c
  64 │ /* Vẽ danh sách đối thủ và các lời mời. */
  65 │ static void lobby(client_ctx_t *ctx) {
  66 │     terminal_ui_t *ui = ctx->ui;
  67 │     paint(ui, 3, 3, TEXT, BG, "%.18s  /  %d điểm", ctx->username, ctx->points);
  68 │     paint(ui, 3, 4, FOG, BG, "Thắng %d     Hòa %d     Thua %d", ctx->wins, ctx->draws, ctx->losses);
  69 │     if (ctx->state == CLI_STATE_IN_INVITE) {
  70 │         bool incoming = ctx->pending_invite_id != 0;
  71 │         paint(ui, 3, 8, GOLD, BG, incoming ? "LỜI MỜI TỪ" : "ĐANG CHỜ PHẢN HỒI TỪ");
  72 │         paint(ui, 3, 10, TEXT, BG, "%s", ctx->pending_user);
  73 │         if (incoming) {
  74 │             button(ui, 3, 13, MINT, "Nhận lời [Y]", A_ACCEPT);
  75 │             button(ui, 23, 13, PANEL, "Từ chối [N]", A_DECLINE);
  76 │         }
  77 │     } else {
  78 │         paint(ui, 3, 6, MINT, BG, "SẴN SÀNG  /  %d", ui->players_count);
  79 │         paint(ui, 27, 6, FOG, BG, "Bấm tên để mời đấu");
  80 │         int first = ui->page * PAGE_SIZE;
  81 │         if (!ui->players_count) paint(ui, 3, 9, TEXT, BG, "Đang chờ người chơi khác đăng nhập...");
  82 │         for (int i = first; i < ui->players_count && i < first + PAGE_SIZE; i++) {
  83 │             int y = 7 + i - first, bg = ui->selected == i ? ACTIVE : PANEL;
  84 │             paint(ui, 3, y, TEXT, bg, "  %-31s    Mời đấu  ", ui->players[i]);
  85 │             target(ui, 3, y, 46, A_CHALLENGE, i);
  86 │         }
  87 │         if (first > 0) button(ui, 3, 17, PANEL, "< Trước", A_PREV);
  88 │         if (first + PAGE_SIZE < ui->players_count) button(ui, 18, 17, PANEL, "Sau >", A_NEXT);
  89 │         button(ui, 3, 19, MINT, "Làm mới [F]", A_REFRESH);
  90 │         button(ui, 20, 19, GOLD, "Top 10 [T]", A_RANK);
  91 │     }
  92 │     button(ui, 37, 19, PANEL, "Thoát [Q]", A_EXIT);
  93 │     paint(ui, 3, 23, FOG, BG, "Chuột trái  /  ↑ ↓ chọn  /  Enter xác nhận");
  94 │ }
```

</details>

#### M51.8 · `ranking()`

[`src/client/ansi/tui_draw.c:97–105`](../src/client/ansi/tui_draw.c#L97-L105) · Vẽ bảng xếp hạng mười người dẫn đầu.

<details>
<summary>Đọc mã và giải thích dòng 97–105</summary>

```c
  96 │ /* Vẽ bảng xếp hạng mười người dẫn đầu. */
  97 │ static void ranking(terminal_ui_t *ui) {
  98 │     paint(ui, 3, 4, GOLD, BG, "HẠNG   TÊN                 ĐIỂM   T    H    B");
  99 │     for (int i = 0; i < ui->leaders_count; i++) {
 100 │         proto_leaderboard_row_t *r = &ui->leaders[i];
 101 │         paint(ui, 3, 6 + i, TEXT, i % 2 ? PANEL : BG, " %2u    %-17.17s %6u %4u %4u %4u",
 102 │               r->rank, r->username, r->points, r->wins, r->draws, r->losses);
 103 │     }
 104 │     button(ui, 3, 19, MINT, "Về sảnh [Enter]", A_BACK);
 105 │ }
```

</details>

#### M51.9 · `tui_draw()`

[`src/client/ansi/tui_draw.c:108–132`](../src/client/ansi/tui_draw.c#L108-L132) · Vẽ màn hình tương ứng với trạng thái phiên.

<details>
<summary>Đọc mã và giải thích dòng 108–132</summary>

```c
 107 │ /* Vẽ màn hình tương ứng với trạng thái phiên. */
 108 │ void tui_draw(client_ctx_t *ctx) {
 109 │     terminal_ui_t *ui = ctx->ui;
 110 │     ui->count = 0;
 111 │     ui->small = ui->cols < 54 || ui->rows < UI_ROWS;
 112 │     if (ui->small) {
 113 │         fputs("\033[0m\033[2J\033[HResize terminal: min 54 x 23", stdout);
 114 │         return;
 115 │     }
 116 │     ui->width = ui->cols >= 78 ? 76 : 52;
 117 │     ui->left = (ui->cols - ui->width) / 2;
 118 │     ui->top = (ui->rows - UI_ROWS) / 2;
 119 │     for (int y = 1; y <= UI_ROWS; y++)
 120 │         paint(ui, 1, y, TEXT, y == 1 ? PANEL : BG, "%*s", ui->width, "");
 121 │     paint(ui, 2, 1, MINT, PANEL, " CARO  /  ONLINE ");
 122 │     if (ctx->state == CLI_STATE_IN_GAME || ui->result) {
 123 │         draw_match(ctx);
 124 │         return;
 125 │     }
 126 │     const char *title = !ctx->logged_in ? "Tài khoản" : ui->ranking ? "Xếp hạng" : "Sảnh đấu";
 127 │     paint(ui, ui->width - 12, 1, TEXT, PANEL, "%s", title);
 128 │     if (!ctx->logged_in) login(ui);
 129 │     else if (ui->ranking) ranking(ui);
 130 │     else lobby(ctx);
 131 │     if (!ui->ranking) paint(ui, 3, 21, GOLD, BG, "%s", ui->hint);
 132 │ }
```

</details>

[↑ Bảng tệp](#caro-phan-12) · [↑ Mục lục](#caro-muc-luc)
