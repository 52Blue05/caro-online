/* Đọc và ghi từng phần; mỗi client giữ riêng bộ đệm RX và TX. */
#include "server_internal.h"
#include <string.h>

/* Xếp dữ liệu vào bộ đệm gửi riêng của một máy khách. */
int server_queue_send(server_t *srv, int idx, const uint8_t *data, size_t len) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !data || len == 0) {
        return -1;
    }
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    /* Nếu đã gửi hết byte trong hàng đợi thì đặt lại offset và độ dài */
    if (c->tx_offset >= c->tx_len) {
        c->tx_len = 0;
        c->tx_offset = 0;
    }

    /* Nếu gần hết không gian còn vùng trống trước tx_offset thì dồn dữ liệu */
    if (c->tx_len + len > sizeof(c->tx_buf) && c->tx_offset > 0) {
        memmove(c->tx_buf, c->tx_buf + c->tx_offset, c->tx_len - c->tx_offset);
        c->tx_len -= c->tx_offset;
        c->tx_offset = 0;
    }

    if (c->tx_len + len > sizeof(c->tx_buf)) {
        srv->diag_tx_overflow_drops++;
        server_log_event(stderr, "TX_OVERFLOW", "client=%d queued=%zu add=%zu cap=%zu",
                         idx, c->tx_len, len, sizeof(c->tx_buf));
        server_disconnect_client(srv, idx, "TX buffer overflow");
        return -1;
    }

    memcpy(c->tx_buf + c->tx_len, data, len);
    c->tx_len += len;
    return 0;
}

/* Tách các khung hoàn chỉnh và giữ phần còn thiếu cho lượt sau. */
int server_process_pending_frames(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    /* Giải mã khung trong rx_buf tích lũy đến giới hạn SERVER_FRAME_BUDGET */
    size_t frames_processed = 0;
    while (c->rx_len > 0 && frames_processed < SERVER_FRAME_BUDGET) {
        char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
        size_t payload_len = 0;
        size_t consumed = 0;

        int status = protocol_unpack_frame(c->rx_buf, c->rx_len,
                                           payload, sizeof(payload),
                                           &payload_len, &consumed);
        if (status == PROTO_NEED_MORE_DATA) {
            break;
        }
        if (status != PROTO_OK) {
            srv->diag_rx_errors++;
            server_log_event(stderr, "FRAMING_ERR", "client=%d status=%d rx_len=%zu",
                             idx, status, c->rx_len);
            server_disconnect_client(srv, idx, "Protocol framing violation");
            return -1;
        }

        /* Dời các byte còn lại trong rx_buf */
        if (consumed > 0 && consumed <= c->rx_len) {
            memmove(c->rx_buf, c->rx_buf + consumed, c->rx_len - consumed);
            c->rx_len -= consumed;
        }

        frames_processed++;
        srv->diag_frames_processed++;
        c->last_active_ts = time(NULL);

        /* Chuyển thông điệp ứng dụng tới hàm xử lý */
        server_handle_client_payload(srv, idx, payload, payload_len);

        /* Kiểm tra hàm xử lý có ngắt kết nối máy khách không */
        if (c->fd < 0) {
            return -1;
        }
    }

    return (int)frames_processed;
}

/* Đọc thêm byte từ socket rồi xử lý các khung đã nhận đủ. */
int server_handle_client_read(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    size_t total_read = 0;

    /* Đọc không chặn cho đến EAGAIN/EWOULDBLOCK hoặc hết SERVER_READ_BUDGET_BYTES */
    while (total_read < SERVER_READ_BUDGET_BYTES) {
        if (c->rx_len >= sizeof(c->rx_buf)) {
            server_disconnect_client(srv, idx, "RX buffer full without valid frame");
            return -1;
        }

        size_t available_space = sizeof(c->rx_buf) - c->rx_len;
        size_t budget_left = SERVER_READ_BUDGET_BYTES - total_read;
        size_t to_read = (available_space < budget_left) ? available_space : budget_left;

        #if defined(_WIN32)
        int n = recv((SOCKET)c->fd, (char *)(c->rx_buf + c->rx_len),
                     (int)to_read, 0);
        #else
        ssize_t n = recv(c->fd, c->rx_buf + c->rx_len,
                         to_read, 0);
        #endif

        if (n > 0) {
            c->rx_len += (size_t)n;
            total_read += (size_t)n;
            c->last_active_ts = time(NULL);
        } else if (n == 0) {
            server_disconnect_client(srv, idx, "Client disconnected (EOF)");
            return -1;
        } else {
            #if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) break;
            if (err == WSAEINTR) continue;
            #else
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            #endif
            server_disconnect_client(srv, idx, "Socket read error");
            return -1;
        }
    }

    if (server_process_pending_frames(srv, idx) < 0) {
        return -1;
    }

    return 0;
}

/* Gửi phần dữ liệu còn lại và cập nhật vị trí gửi tiếp. */
int server_handle_client_write(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    if (c->tx_offset >= c->tx_len) {
        c->tx_len = 0;
        c->tx_offset = 0;
        return 0;
    }

    while (c->tx_len > c->tx_offset) {
        size_t remaining = c->tx_len - c->tx_offset;
        #if defined(_WIN32)
        int flags = 0;
        int sent = send((SOCKET)c->fd, (const char *)(c->tx_buf + c->tx_offset), (int)remaining, flags);
        #else
        #if defined(MSG_NOSIGNAL)
        int flags = MSG_NOSIGNAL;
        #else
        int flags = 0;
        #endif
        ssize_t sent = send(c->fd, c->tx_buf + c->tx_offset, remaining, flags);
        #endif

        if (sent > 0) {
            c->tx_offset += (size_t)sent;
            c->last_active_ts = time(NULL);
            if (c->tx_offset >= c->tx_len) {
                c->tx_len = 0;
                c->tx_offset = 0;
                break;
            }
            break;
        } else if (sent < 0) {
            #if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) break;
            if (err == WSAEINTR) continue;
            #else
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            #endif
            server_disconnect_client(srv, idx, "Socket write error");
            return -1;
        } else {
            break;
        }
    }

    return 0;
}
