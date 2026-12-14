#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <signal.h>
#include <time.h>
#include "server.h"

#if defined(_WIN32)
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    #include <unistd.h>
    #include <fcntl.h>
    #include <errno.h>
    #include <dirent.h>
    #include <arpa/inet.h>
    #include <sys/socket.h>
    #include <sys/resource.h>
    #include <poll.h>
#endif

    #include "server_internal.h"

int64_t server_current_time_ms(void) {
#if defined(_WIN32)
    return (int64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + (ts.tv_nsec / 1000000);
#endif
}

static void server_format_timestamp(char *buf, size_t len) {
    if (!buf || len == 0) return;
#if defined(_WIN32)
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u.%03u",
             st.wYear, st.wMonth, st.wDay,
             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm_buf;
    localtime_r(&ts.tv_sec, &tm_buf);
    long ms = ts.tv_nsec / 1000000L;
    if (ms < 0) ms = 0;
    if (ms > 999) ms = 999;
    snprintf(buf, len, "%04d-%02d-%02d %02d:%02d:%02d.%03ld",
             tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
             tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec, ms);
#endif
}

void server_log_event(FILE *stream, const char *tag, const char *fmt, ...) {
    char ts[64];
    server_format_timestamp(ts, sizeof(ts));
    fprintf(stream, "[%s] [%s] ", ts, tag ? tag : "INFO");
    va_list args;
    va_start(args, fmt);
    vfprintf(stream, fmt, args);
    va_end(args);
    fputc('\n', stream);
}

int server_count_open_fds(void) {
#if defined(_WIN32)
    return -1;
#else
    DIR *dir = opendir("/proc/self/fd");
    if (!dir) return -1;
    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        count++;
    }
    closedir(dir);
    /* Exclude the temporary fd opened by opendir("/proc/self/fd") */
    return (count > 0) ? (count - 1) : 0;
#endif
}

long server_get_rss_kb(void) {
#if defined(_WIN32)
    return -1;
#else
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) {
        unsigned long total_pages = 0;
        unsigned long rss_pages = 0;
        int scanned = fscanf(f, "%lu %lu", &total_pages, &rss_pages);
        fclose(f);
        if (scanned == 2) {
            long page_size = sysconf(_SC_PAGESIZE);
            if (page_size > 0) {
                return (long)((rss_pages * (unsigned long)page_size) / 1024UL);
            }
        }
    }
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        return ru.ru_maxrss;
    }
    return -1;
#endif
}

void server_request_diag(server_t *srv) {
    if (srv) {
        srv->diag_requested = 1;
    }
}

void server_log_diagnostics(server_t *srv, const char *trigger) {
    if (!srv) return;
    int db_req_q = 0;
    int db_resp_q = 0;
    uint64_t db_drop = 0;

    if (srv->db_worker_started) {
        pthread_mutex_lock(&srv->db_queue_mutex);
        db_req_q = srv->db_req_count;
        db_resp_q = srv->db_resp_count;
        db_drop = srv->diag_db_resp_dropped;
        pthread_mutex_unlock(&srv->db_queue_mutex);
    } else {
        db_req_q = srv->db_req_count;
        db_resp_q = srv->db_resp_count;
        db_drop = srv->diag_db_resp_dropped;
    }

    int open_fds = server_count_open_fds();
    long rss_kb = server_get_rss_kb();

    server_log_event(stdout, "DIAG",
                     "trigger=%s clients=%zu/%d games=%zu/%d db_req=%d/%d db_resp=%d/%d "
                     "db_total=%llu db_rej=%llu db_drop=%llu tx_ovf=%llu rx_err=%llu "
                     "frames=%llu fds=%d rss_kb=%ld",
                     trigger ? trigger : "periodic",
                     srv->active_clients_count, SERVER_MAX_CLIENTS,
                     srv->active_games_count, CARO_MAX_GAMES,
                     db_req_q, DB_QUEUE_CAPACITY,
                     db_resp_q, DB_QUEUE_CAPACITY,
                     (unsigned long long)srv->diag_db_req_total,
                     (unsigned long long)srv->diag_db_req_rejected,
                     (unsigned long long)db_drop,
                     (unsigned long long)srv->diag_tx_overflow_drops,
                     (unsigned long long)srv->diag_rx_errors,
                     (unsigned long long)srv->diag_frames_processed,
                     open_fds, rss_kb);
}

/* ------------------------------------------------------------------------- */
/* Pipe Helpers (POSIX pipe on Linux, Loopback TCP Pair on Windows)          */
/* ------------------------------------------------------------------------- */
static int caro_pipe_create(int fds[2]) {
#if defined(_WIN32)
    SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == INVALID_SOCKET) return -1;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(listener);
        return -1;
    }
    int len = sizeof(addr);
    if (getsockname(listener, (struct sockaddr *)&addr, &len) != 0) {
        closesocket(listener);
        return -1;
    }
    if (listen(listener, 1) != 0) {
        closesocket(listener);
        return -1;
    }
    SOCKET write_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (write_sock == INVALID_SOCKET) {
        closesocket(listener);
        return -1;
    }
    if (connect(write_sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(write_sock);
        closesocket(listener);
        return -1;
    }
    SOCKET read_sock = accept(listener, NULL, NULL);
    closesocket(listener);
    if (read_sock == INVALID_SOCKET) {
        closesocket(write_sock);
        return -1;
    }
    u_long mode = 1;
    ioctlsocket(read_sock, FIONBIO, &mode);
    fds[0] = (int)read_sock;
    fds[1] = (int)write_sock;
    return 0;
#else
    if (pipe(fds) != 0) return -1;
    int flags = fcntl(fds[0], F_GETFL, 0);
    if (flags != -1) {
        fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);
    }
    return 0;
#endif
}

void caro_pipe_notify(int fd) {
    uint8_t tok = 1;
#if defined(_WIN32)
    send((SOCKET)fd, (const char *)&tok, 1, 0);
#else
    ssize_t res = write(fd, &tok, 1);
    (void)res;
#endif
}

void caro_pipe_drain(int fd) {
    uint8_t buf[128];
#if defined(_WIN32)
    while (recv((SOCKET)fd, (char *)buf, sizeof(buf), 0) > 0);
#else
    while (read(fd, buf, sizeof(buf)) > 0);
#endif
}

static void caro_pipe_close(int fds[2]) {
    for (int i = 0; i < 2; ++i) {
        if (fds[i] >= 0) {
#if defined(_WIN32)
            closesocket((SOCKET)fds[i]);
#else
            close(fds[i]);
#endif
            fds[i] = -1;
        }
    }
}

void server_send_payload_str(server_t *srv, int idx, const char *payload) {
    if (!srv || !payload || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    if (protocol_pack_frame(payload, strlen(payload), frame_buf, sizeof(frame_buf), &frame_len) == PROTO_OK) {
        server_queue_send(srv, idx, frame_buf, frame_len);
    }
}

/* ------------------------------------------------------------------------- */
/* Server Lifecycle & Networking                                             */
/* ------------------------------------------------------------------------- */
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

int server_init(server_t *srv, const char *host, int port, const char *db_path) {
    if (!srv) return -1;
    memset(srv, 0, sizeof(*srv));
    srv->listen_fd = -1;
    srv->db_pipe[0] = -1;
    srv->db_pipe[1] = -1;
    srv->running = false;
    srv->port = (port > 0) ? port : DEFAULT_SERVER_PORT;

    const char *bind_host = (host && *host) ? host : DEFAULT_SERVER_HOST;
    snprintf(srv->host, sizeof(srv->host), "%s", bind_host);

    const char *actual_db = (db_path && *db_path) ? db_path : getenv("CARO_DB_PATH");
    if (!actual_db || !*actual_db) actual_db = "caro.db";
    snprintf(srv->db_path, sizeof(srv->db_path), "%s", actual_db);

    for (size_t i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        srv->clients[i].fd = -1;
        srv->clients[i].state = STATE_DISCONNECTED;
        srv->clients[i].generation = 1;
        srv->clients[i].pending_game_slot = -1;
        srv->clients[i].pending_invite_id = 0;
    }

    /* Milestone 4: Initialize challenge invites and games */
    srv->next_invite_id = 1;
    srv->invite_timeout_sec = DEFAULT_INVITE_TIMEOUT_SEC;
    srv->invite_timeout_ms = (int64_t)DEFAULT_INVITE_TIMEOUT_SEC * 1000;
    const char *env_to = getenv("CARO_INVITE_TIMEOUT");
    if (env_to && *env_to) {
        double val = atof(env_to);
        if (val > 0.0) {
            srv->invite_timeout_sec = (val < 1.0) ? 1 : (int)val;
            srv->invite_timeout_ms = (int64_t)(val * 1000.0);
            if (srv->invite_timeout_ms <= 1000 && srv->invite_timeout_ms > 200) {
                srv->invite_timeout_ms -= 100;
            }
        }
    }
    memset(srv->invites, 0, sizeof(srv->invites));
    memset(srv->games, 0, sizeof(srv->games));
    srv->active_games_count = 0;
    srv->next_game_id = 1;

    /* Diagnostics configuration (T5N1) */
    srv->diag_interval_sec = 10;
    const char *env_diag = getenv("CARO_DIAG_INTERVAL");
    if (env_diag && *env_diag) {
        int val = atoi(env_diag);
        if (val >= 0) {
            srv->diag_interval_sec = val;
        }
    }
    srv->last_diag_ms = server_current_time_ms();
    srv->diag_requested = 0;

#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[-] WSAStartup failed\n");
        return -1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    /* Synchronously initialize SQLite storage & recover crashed games */
    if (storage_init(srv->db_path) != STORAGE_OK) {
        fprintf(stderr, "[-] Failed to initialize database: %s\n", srv->db_path);
        return -1;
    }
    storage_recover_crashed_games();

    /* Create DB worker self-pipe */
    if (caro_pipe_create(srv->db_pipe) != 0) {
        fprintf(stderr, "[-] Failed to create DB self-pipe\n");
        storage_close();
        return -1;
    }

    /* Initialize DB worker synchronization */
    pthread_mutex_init(&srv->db_queue_mutex, NULL);
    pthread_cond_init(&srv->db_queue_cond, NULL);
    srv->db_worker_shutdown = false;
    srv->db_req_head = srv->db_req_tail = srv->db_req_count = 0;
    srv->db_resp_head = srv->db_resp_tail = srv->db_resp_count = 0;

    if (pthread_create(&srv->db_worker_thread, NULL, server_db_worker_thread, srv) != 0) {
        fprintf(stderr, "[-] Failed to create DB worker thread\n");
        pthread_mutex_destroy(&srv->db_queue_mutex);
        pthread_cond_destroy(&srv->db_queue_cond);
        caro_pipe_close(srv->db_pipe);
        storage_close();
        return -1;
    }
    srv->db_worker_started = true;

    /* Create TCP listener socket */
    int listen_fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("[-] socket creation failed");
        server_cleanup(srv);
        return -1;
    }

    int opt = 1;
#if defined(_WIN32)
    setsockopt((SOCKET)listen_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
#else
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

    if (server_set_nonblocking(listen_fd) < 0) {
        perror("[-] Failed to set listen socket non-blocking");
        socket_close(listen_fd);
        server_cleanup(srv);
        return -1;
    }

    struct sockaddr_in srv_addr;
    memset(&srv_addr, 0, sizeof(srv_addr));
    srv_addr.sin_family = AF_INET;
    srv_addr.sin_port = htons((uint16_t)srv->port);
    if (inet_pton(AF_INET, srv->host, &srv_addr.sin_addr) <= 0) {
        srv_addr.sin_addr.s_addr = INADDR_ANY;
    }

    if (bind(listen_fd, (struct sockaddr *)&srv_addr, sizeof(srv_addr)) < 0) {
        perror("[-] bind failed");
        socket_close(listen_fd);
        server_cleanup(srv);
        return -1;
    }

    if (listen(listen_fd, SERVER_LISTEN_BACKLOG) < 0) {
        perror("[-] listen failed");
        socket_close(listen_fd);
        server_cleanup(srv);
        return -1;
    }

    srv->listen_fd = listen_fd;
    srv->running = true;

    server_log_event(stdout, "INIT", "host=%s port=%d listen_fd=%d db=%s diag_interval=%ds",
                     srv->host, srv->port, srv->listen_fd, srv->db_path, srv->diag_interval_sec);
    server_log_diagnostics(srv, "startup");
    return 0;
}

void server_stop(server_t *srv) {
    if (srv) {
        srv->running = false;
    }
}

int server_broadcast_online_list(server_t *srv) {
    if (!srv) return -1;

    char payload[PROTO_MAX_PAYLOAD_SIZE];
    int count = 0;
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0) {
            count++;
        }
    }

    int offset = snprintf(payload, sizeof(payload), "ONLINE_LIST\t0\t%d", count);
    for (int i = 0; i < SERVER_MAX_CLIENTS && offset < (int)(sizeof(payload) - 64); ++i) {
        if (srv->clients[i].fd >= 0) {
            const char *st_str = "IDLE";
            if (srv->clients[i].state == STATE_IN_GAME) {
                st_str = "IN_GAME";
            } else if (srv->clients[i].state == STATE_IN_INVITE) {
                st_str = "BUSY";
            } else if (srv->clients[i].state == STATE_IN_LOBBY) {
                st_str = "LOBBY";
            }
            offset += snprintf(payload + offset, sizeof(payload) - (size_t)offset,
                               "\t%s:%s", srv->clients[i].username, st_str);
        }
    }
    if (offset < (int)(sizeof(payload) - 1)) {
        payload[offset++] = '\n';
        payload[offset] = '\0';
    }

    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    if (protocol_pack_frame(payload, (size_t)offset, frame_buf, sizeof(frame_buf), &frame_len) != PROTO_OK) {
        return -1;
    }

    /* Push presence list to clients active in lobby, authenticated, or in invite */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0 &&
            (srv->clients[i].state == STATE_AUTHENTICATED ||
             srv->clients[i].state == STATE_IN_LOBBY ||
             srv->clients[i].state == STATE_IN_INVITE)) {
            server_queue_send(srv, i, frame_buf, frame_len);
        }
    }

    return 0;
}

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

    /* Handle challenge disconnect cleanup (F15) */
    challenge_handle_disconnect(srv, idx);

    /* If client was in an active game, forfeit cleanly and notify opponent via GAME_OVER (F19) */
    if (gid > 0) {
        game_manager_handle_disconnect(srv, idx);
        c->current_game_id = 0;
    }

    c->generation++; /* Monotonically increment generation counter to discard stale results */
    c->last_active_ts = 0;
    c->user_id = 0;
    c->username[0] = '\0';
    c->is_guest = false;
    c->current_game_id = 0;
    c->pending_game_slot = -1;
    c->pending_invite_id = 0;
    memset(c->rx_buf, 0, sizeof(c->rx_buf));
    memset(c->tx_buf, 0, sizeof(c->tx_buf));

    /* Broadcast updated presence list to lobby */
    server_broadcast_online_list(srv);
}

void server_cleanup(server_t *srv) {
    if (!srv) return;

    server_log_diagnostics(srv, "shutdown");

    /* 1. Disconnect all clients */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0) {
            server_disconnect_client(srv, i, "Server shutting down");
        }
    }

    /* 2. Close TCP listener */
    if (srv->listen_fd >= 0) {
        socket_close(srv->listen_fd);
        srv->listen_fd = -1;
    }

    /* 3. Stop DB worker thread cleanly */
    if (srv->db_worker_started) {
        pthread_mutex_lock(&srv->db_queue_mutex);
        srv->db_worker_shutdown = true;
        pthread_cond_broadcast(&srv->db_queue_cond);
        pthread_mutex_unlock(&srv->db_queue_mutex);

        pthread_join(srv->db_worker_thread, NULL);
        srv->db_worker_started = false;
    }

    /* 4. Close self-pipe */
    caro_pipe_close(srv->db_pipe);

    /* 4b. Free any unread heap-allocated query results in db_resp_queue */
    while (srv->db_resp_count > 0) {
        server_free_db_response_mem(&srv->db_resp_queue[srv->db_resp_head]);
        srv->db_resp_head = (srv->db_resp_head + 1) % DB_QUEUE_CAPACITY;
        srv->db_resp_count--;
    }

    /* 5. Destroy mutex and condition variable */
    pthread_mutex_destroy(&srv->db_queue_mutex);
    pthread_cond_destroy(&srv->db_queue_cond);

    /* 6. Close SQLite storage (worker thread joined, serialized) */
    storage_close();

    srv->running = false;
    srv->active_clients_count = 0;

    server_log_diagnostics(srv, "cleanup_done");

#if defined(_WIN32)
    WSACleanup();
#endif
    server_log_event(stdout, "SHUTDOWN", "Server cleanup completed");
}

int server_queue_send(server_t *srv, int idx, const uint8_t *data, size_t len) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !data || len == 0) {
        return -1;
    }
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    /* If all queued bytes were already sent, reset offset and length */
    if (c->tx_offset >= c->tx_len) {
        c->tx_len = 0;
        c->tx_offset = 0;
    }

    /* If space is tight and dead space exists before tx_offset, compact */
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

int server_process_pending_frames(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    /* Unpack frames from accumulated rx_buf up to SERVER_FRAME_BUDGET */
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

        /* Slide remaining bytes in rx_buf */
        if (consumed > 0 && consumed <= c->rx_len) {
            memmove(c->rx_buf, c->rx_buf + consumed, c->rx_len - consumed);
            c->rx_len -= consumed;
        }

        frames_processed++;
        srv->diag_frames_processed++;
        c->last_active_ts = time(NULL);

        /* Dispatch application message */
        server_handle_client_payload(srv, idx, payload, payload_len);

        /* Check if handler disconnected the client */
        if (c->fd < 0) {
            return -1;
        }
    }

    return (int)frames_processed;
}

int server_handle_client_read(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    size_t total_read = 0;

    /* Non-blocking read until EAGAIN / EWOULDBLOCK or SERVER_READ_BUDGET_BYTES */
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
            client_conn_t *c = &srv->clients[slot];
            uint32_t saved_generation = c->generation + 1;
            memset(c, 0, sizeof(*c));
            c->fd = client_fd;
            c->generation = saved_generation;
            c->state = STATE_UNAUTHENTICATED;
            c->client_id = (uint32_t)(slot + 1);
            c->user_id = 0;
            c->is_guest = true;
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

int server_run(server_t *srv) {
    if (!srv || srv->listen_fd < 0) return -1;

    printf("[+] Server event loop started (Max clients: %d)\n", SERVER_MAX_CLIENTS);

    while (srv->running) {
        /* Rebuild poll array: Index 0 = listen_fd, Index 1 = db_pipe[0] */
        srv->poll_fds[0].fd = srv->listen_fd;
        srv->poll_fds[0].events = POLLIN;
        srv->poll_fds[0].revents = 0;
        srv->client_map[0] = -1;

        srv->poll_fds[1].fd = srv->db_pipe[0];
        srv->poll_fds[1].events = POLLIN;
        srv->poll_fds[1].revents = 0;
        srv->client_map[1] = -2;

        nfds_t nfds = 2;

        /* Compact active clients into poll_fds starting at index 2 */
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

        /* Slowloris attack mitigation: check only clients holding an incomplete frame */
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

        /* On-demand or periodic server diagnostics (T5N1) */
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

        /* Check challenge invite timeouts (F15) */
        challenge_check_timeouts(srv);

        /* 1. Handle incoming connections on listener */
        if (ret > 0 && (srv->poll_fds[0].revents & POLLIN)) {
            server_accept_new_client(srv);
        }

        /* 2. Handle DB worker responses on self-pipe */
        if (ret > 0 && (srv->poll_fds[1].revents & POLLIN)) {
            server_handle_db_responses(srv);
        }

        /* 3. Handle I/O events on active client sockets (indices 2 .. poll_count - 1) */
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

        /* 4. Process pending complete frames */
        for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            if (srv->clients[i].fd >= 0 && !client_read_handled[i]) {
                if (server_client_has_pending_frame(&srv->clients[i])) {
                    server_process_pending_frames(srv, i);
                }
            }
        }
    }

    return 0;
}
