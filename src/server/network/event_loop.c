/* poll(): listener → kết quả SQLite → socket người chơi → khung còn trong bộ đệm. */
#include "server_internal.h"
#include <string.h>

/* Kiểm tra bộ đệm đã đủ dữ liệu để bóc khung hoặc báo lỗi chưa. */
static bool server_client_has_pending_frame(const client_conn_t *c) {
    if (!c || c->fd < 0 || c->rx_len < PROTO_HEADER_SIZE) {
        return false;
    }
    uint32_t len_be;
    memcpy(&len_be, c->rx_buf, PROTO_HEADER_SIZE);
    uint32_t payload_len = ntohl(len_be);
    if (payload_len == 0 || payload_len > PROTO_MAX_PAYLOAD_SIZE) {
        return true;
    }
    return c->rx_len >= (size_t)PROTO_HEADER_SIZE + (size_t)payload_len;
}

/* Lập danh sách cần theo dõi và chọn thời gian chờ cho poll. */
static int prepare_poll(server_t *srv) {
    /* Tái dựng mảng poll: chỉ mục 0 là listen_fd, chỉ mục 1 là db_pipe[0] */
    srv->poll_fds[0].fd = srv->listen_fd;
    srv->poll_fds[0].events = POLLIN;
    srv->poll_fds[0].revents = 0;
    srv->client_map[0] = -1;

    srv->poll_fds[1].fd = srv->db_pipe[0];
    srv->poll_fds[1].events = POLLIN;
    srv->poll_fds[1].revents = 0;
    srv->client_map[1] = -2;

    nfds_t nfds = 2;

    /* Dồn các máy khách hoạt động vào poll_fds bắt đầu từ chỉ mục 2 */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0) {
            srv->poll_fds[nfds].fd = srv->clients[i].fd;
            srv->poll_fds[nfds].events = POLLIN;
            if (srv->clients[i].tx_len > srv->clients[i].tx_offset) {
                srv->poll_fds[nfds].events |= POLLOUT;
            }
            srv->poll_fds[nfds].revents = 0;
            srv->client_map[nfds] = i;
            nfds++;
        }
    }
    srv->poll_count = nfds;

    int poll_timeout = 100;
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0 && server_client_has_pending_frame(&srv->clients[i])) {
            poll_timeout = 0;
            break;
        }
    }

    return clock_poll_timeout(srv, poll_timeout);
}

/* Kiểm tra khung dở, lời mời hết hạn và yêu cầu in thống kê. */
static void check_timeouts_and_diagnostics(server_t *srv) {
    /* Giảm thiểu tấn công Slowloris: chỉ kiểm tra máy khách đang giữ khung chưa hoàn chỉnh */
    time_t now = time(NULL);
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        client_conn_t *c = &srv->clients[i];
        if (c->fd >= 0 && c->rx_len > 0 && !server_client_has_pending_frame(c)) {
            if (now - c->last_active_ts > SERVER_FRAME_TIMEOUT_SEC) {
                server_log_event(stderr, "TIMEOUT",
                                 "client=%d incomplete_frame_sec=%ld rx_len=%zu",
                                 i, (long)(now - c->last_active_ts), c->rx_len);
                server_disconnect_client(srv, i, "Incomplete frame timeout");
            }
        }
    }

    /* Chẩn đoán máy chủ theo yêu cầu hoặc định kỳ */
    if (srv->diag_requested) {
        srv->diag_requested = 0;
        srv->last_diag_ms = server_current_time_ms();
        server_log_diagnostics(srv, "signal");
    } else if (srv->diag_interval_sec > 0) {
        int64_t now_ms = server_current_time_ms();
        if (now_ms - srv->last_diag_ms >= (int64_t)srv->diag_interval_sec * 1000) {
            srv->last_diag_ms = now_ms;
            server_log_diagnostics(srv, "periodic");
        }
    }

    /* Kiểm tra lời mời thách đấu hết hạn */
    challenge_check_timeouts(srv);
}

/* Xử lý sự kiện đọc, ghi và các khung còn trong bộ đệm. */
static void process_client_events(server_t *srv, int ret) {
    /* 3. Xử lý sự kiện I/O trên socket máy khách đang hoạt động (chỉ mục 2 .. poll_count - 1) */
    bool client_read_handled[SERVER_MAX_CLIENTS] = {false};

    if (ret > 0) {
        for (nfds_t p = 2; p < srv->poll_count; ++p) {
            int idx = srv->client_map[p];
            if (idx < 0 || idx >= SERVER_MAX_CLIENTS) continue;
            client_conn_t *c = &srv->clients[idx];
            if (c->fd < 0) continue;

            short revents = srv->poll_fds[p].revents;
            if (revents == 0) continue;

            if (revents & (POLLERR | POLLNVAL)) {
                server_disconnect_client(srv, idx, "Socket poll error (POLLERR/POLLNVAL)");
                continue;
            }

            if (revents & (POLLIN | POLLHUP)) {
                server_handle_client_read(srv, idx);
                client_read_handled[idx] = true;
                if (c->fd < 0) continue;
            }

            if (revents & POLLOUT) {
                server_handle_client_write(srv, idx);
            }
        }
    }

    /* 4. Xử lý các khung hoàn chỉnh đang chờ */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0 && !client_read_handled[i]) {
            if (server_client_has_pending_frame(&srv->clients[i])) {
                server_process_pending_frames(srv, i);
            }
        }
    }
}

/* Dùng poll để điều phối kết nối, dữ liệu mạng và kết quả SQLite. */
int server_run(server_t *srv) {
    if (!srv || srv->listen_fd < 0) return -1;

    printf("[+] Server event loop started (Max clients: %d)\n", SERVER_MAX_CLIENTS);

    while (srv->running) {
        int poll_timeout = prepare_poll(srv);
        int ret = caro_poll(srv->poll_fds, srv->poll_count, poll_timeout);
        if (ret < 0) {
#if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEINTR) continue;
#else
            if (errno == EINTR) continue;
#endif
            perror("[-] poll error");
            break;
        }

        clock_check_all(srv);
        check_timeouts_and_diagnostics(srv);
        /* 1. Xử lý kết nối mới đến trên socket lắng nghe */
        if (ret > 0 && (srv->poll_fds[0].revents & POLLIN)) {
            server_accept_new_client(srv);
        }

        /* 2. Xử lý phản hồi của luồng cơ sở dữ liệu qua đường ống tự đánh thức */
        if (ret > 0 && (srv->poll_fds[1].revents & POLLIN)) {
            server_handle_db_responses(srv);
        }

        process_client_events(srv, ret);
        game_check_disconnects(srv);
    }

    return 0;
}
