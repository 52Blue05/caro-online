/* Nhận kết nối và dọn phiên. generation phân biệt các lần dùng lại cùng một slot. */
#include "server_internal.h"
#include <string.h>
#ifndef _WIN32
#include <netinet/tcp.h>
#endif

/* Chuyển socket sang chế độ không chặn. */
int server_set_nonblocking(int fd) {
    if (fd < 0) return -1;
#if defined(_WIN32)
    u_long mode = 1;
    if (ioctlsocket((SOCKET)fd, FIONBIO, &mode) != 0) {
        return -1;
    }
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) return -1;
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) return -1;
#endif
    return 0;
}

/* Kiểm tra kết nối còn mở và đúng thế hệ của phiên. */
bool server_client_alive(const server_t *srv, int idx, uint32_t gen) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return false;
    const client_conn_t *c = &srv->clients[idx];
    return (c->fd >= 0 && c->state != STATE_DISCONNECTED && c->generation == gen);
}

/* Nhận các kết nối TCP đang chờ và cấp phiên cho từng máy khách. */
int server_accept_new_client(server_t *srv) {
    if (!srv || srv->listen_fd < 0) return -1;

    int accepted_count = 0;
    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        #if defined(_WIN32)
        int client_fd = (int)accept((SOCKET)srv->listen_fd, (struct sockaddr *)&client_addr, &client_len);
        #else
        int client_fd = accept(srv->listen_fd, (struct sockaddr *)&client_addr, &client_len);
        #endif

        if (client_fd < 0) {
            #if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) break;
            if (err == WSAEINTR) continue;
            #else
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            #endif
            perror("[-] accept error");
            break;
        }

        if (server_set_nonblocking(client_fd) < 0) {
            perror("[-] failed to set client non-blocking");
            socket_close(client_fd);
            continue;
        }

        int slot = -1;
        for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            if (srv->clients[i].fd < 0) {
                slot = i;
                break;
            }
        }

        if (slot >= 0) {
            /* CLOCK và MOVE_ACK là các khung nhỏ liên tiếp. Không chờ ACK TCP
               của khung trước mới gửi thông báo đổi lượt. */
            int on = 1;
            setsockopt(client_fd, IPPROTO_TCP, TCP_NODELAY, (const char *)&on, sizeof(on));
            client_conn_t *c = &srv->clients[slot];
            uint32_t saved_generation = c->generation + 1;
            memset(c, 0, sizeof(*c));
            c->fd = client_fd;
            c->generation = saved_generation;
            c->state = STATE_UNAUTHENTICATED;
            c->user_id = 0;
            snprintf(c->username, sizeof(c->username), "Guest_%d", slot);
            c->current_game_id = 0;
            c->rx_len = 0;
            c->tx_len = 0;
            c->tx_offset = 0;
            c->last_active_ts = time(NULL);
            inet_ntop(AF_INET, &client_addr.sin_addr, c->ip_str, sizeof(c->ip_str));
            c->port = ntohs(client_addr.sin_port);
            srv->active_clients_count++;
            accepted_count++;
            server_log_event(stdout, "ACCEPT", "client=%d fd=%d gen=%u addr=%s:%u name=%s",
                             slot, client_fd, c->generation, c->ip_str, c->port, c->username);

            /* Broadcast updated presence list to lobby */
            server_broadcast_online_list(srv);
        } else {
            server_log_event(stderr, "OVERLOAD", "server_full max_clients=%d rejected_fd=%d",
                             SERVER_MAX_CLIENTS, client_fd);
            socket_close(client_fd);
        }
    }

    return accepted_count;
}

/* Đóng kết nối, xử lý lời mời hoặc ván dở và thu hồi phiên. */
void server_disconnect_client(server_t *srv, int idx, const char *reason) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return;

    int old_fd = c->fd;
    uint32_t old_gen = c->generation;
    uint32_t gid = c->current_game_id;

    server_log_event(stdout, "DISCONNECT", "client=%d fd=%d gen=%u addr=%s:%u game=%u reason=%s",
                     idx, old_fd, old_gen, c->ip_str, c->port, gid,
                     reason ? reason : "Unknown reason");

    /* Close socket and mark disconnected early to prevent re-entrant broadcasts/sends */
    socket_close(old_fd);
    c->fd = -1;
    c->state = STATE_DISCONNECTED;
    c->rx_len = 0;
    c->tx_len = 0;
    c->tx_offset = 0;
    if (srv->active_clients_count > 0) {
        srv->active_clients_count--;
    }

    /* Handle challenge disconnect cleanup */
    challenge_handle_disconnect(srv, idx);

    /* If client was in an active game, forfeit cleanly and notify opponent via GAME_OVER */
    if (gid > 0) {
        game_manager_handle_disconnect(srv, idx);
    }

    c->generation++; /* Monotonically increment generation counter to discard stale results */
    c->last_active_ts = 0;
    c->user_id = 0;
    c->username[0] = '\0';
    c->current_game_id = 0;
    c->pending_invite_id = 0;
    memset(c->rx_buf, 0, sizeof(c->rx_buf));
    memset(c->tx_buf, 0, sizeof(c->tx_buf));

    /* Broadcast updated presence list to lobby */
    server_broadcast_online_list(srv);
}
