/* Khởi tạo và giải phóng server. Vòng lặp chính nằm ở event_loop.c. */
#include "server_internal.h"
#include <string.h>
#include <stdlib.h>

/* Thiết lập địa chỉ, cơ sở dữ liệu và trạng thái ban đầu của máy chủ. */
static void configure(server_t *srv, const char *host, int port, const char *db_path) {
    memset(srv, 0, sizeof(*srv));
    srv->listen_fd = -1;
    srv->db_pipe[0] = -1;
    srv->db_pipe[1] = -1;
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
    }

    /* Thời hạn phản hồi lời mời */
    srv->player_time_ms = DEFAULT_GAME_SECONDS * 1000;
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

    /* Cấu hình chẩn đoán */
    srv->diag_interval_sec = 10;
    const char *env_diag = getenv("CARO_DIAG_INTERVAL");
    if (env_diag && *env_diag) {
        int val = atoi(env_diag);
        if (val >= 0) {
            srv->diag_interval_sec = val;
        }
    }
    srv->last_diag_ms = server_current_time_ms();
}

/* Mở SQLite, xử lý ván dở và khởi động luồng cơ sở dữ liệu. */
static int start_database(server_t *srv) {
    /* Khởi tạo SQLite đồng bộ và khôi phục các ván bị gián đoạn */
    if (storage_init(srv->db_path) != STORAGE_OK) {
        fprintf(stderr, "[-] Failed to initialize database: %s\n", srv->db_path);
        return -1;
    }
    storage_recover_crashed_games();

    /* Tạo đường ống tự đánh thức cho luồng cơ sở dữ liệu */
    if (caro_pipe_create(srv->db_pipe) != 0) {
        fprintf(stderr, "[-] Failed to create DB self-pipe\n");
        storage_close();
        return -1;
    }

    /* Khởi tạo cơ chế đồng bộ của luồng cơ sở dữ liệu */
    pthread_mutex_init(&srv->db_queue_mutex, NULL);
    pthread_cond_init(&srv->db_queue_cond, NULL);

    if (pthread_create(&srv->db_worker_thread, NULL, server_db_worker_thread, srv) != 0) {
        fprintf(stderr, "[-] Failed to create DB worker thread\n");
        pthread_mutex_destroy(&srv->db_queue_mutex);
        pthread_cond_destroy(&srv->db_queue_cond);
        caro_pipe_close(srv->db_pipe);
        storage_close();
        return -1;
    }
    srv->db_worker_started = true;
    return 0;
}

/* Tạo socket TCP không chặn để lắng nghe kết nối mới. */
static int start_listener(server_t *srv) {
    /* Tạo socket lắng nghe TCP */
    int listen_fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("[-] socket creation failed");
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
        return -1;
    }

    if (listen(listen_fd, SERVER_LISTEN_BACKLOG) < 0) {
        perror("[-] listen failed");
        socket_close(listen_fd);
        return -1;
    }

    srv->listen_fd = listen_fd;
    return 0;
}

/* Khởi tạo máy chủ, luồng SQLite và socket lắng nghe. */
int server_init(server_t *srv, const char *host, int port, const char *db_path) {
    if (!srv) return -1;
    configure(srv, host, port, db_path);

#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[-] WSAStartup failed\n");
        return -1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    if (start_database(srv) < 0) {
#ifdef _WIN32
        WSACleanup();
#endif
        return -1;
    }
    if (start_listener(srv) < 0) {
        server_cleanup(srv);
        return -1;
    }
    srv->running = true;

    server_log_event(stdout, "INIT", "host=%s port=%d listen_fd=%d db=%s diag_interval=%ds",
                     srv->host, srv->port, srv->listen_fd, srv->db_path, srv->diag_interval_sec);
    server_log_diagnostics(srv, "startup");
    return 0;
}

/* Hạ cờ chạy để máy chủ thoát vòng lặp sự kiện. */
void server_stop(server_t *srv) {
    if (srv) {
        srv->running = false;
    }
}

/* Đóng các kết nối, đợi luồng SQLite và giải phóng tài nguyên. */
void server_cleanup(server_t *srv) {
    if (!srv) return;

    server_log_diagnostics(srv, "shutdown");

    /* 1. Ngắt kết nối toàn bộ máy khách */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0) {
            server_disconnect_client(srv, i, "Server shutting down");
        }
    }

    /* 2. Đóng socket lắng nghe TCP */
    if (srv->listen_fd >= 0) {
        socket_close(srv->listen_fd);
        srv->listen_fd = -1;
    }

    /* 3. Dừng luồng cơ sở dữ liệu một cách an toàn */
    if (srv->db_worker_started) {
        pthread_mutex_lock(&srv->db_queue_mutex);
        srv->db_worker_shutdown = true;
        pthread_cond_broadcast(&srv->db_queue_cond);
        pthread_mutex_unlock(&srv->db_queue_mutex);

        pthread_join(srv->db_worker_thread, NULL);
        srv->db_worker_started = false;
    }

    /* 4. Đóng đường ống tự đánh thức */
    caro_pipe_close(srv->db_pipe);

    /* 4b. Giải phóng kết quả truy vấn cấp phát trên heap còn chưa đọc trong db_resp_queue */
    while (srv->db_resp_count > 0) {
        server_free_db_response_mem(&srv->db_resp_queue[srv->db_resp_head]);
        srv->db_resp_head = (srv->db_resp_head + 1) % DB_QUEUE_CAPACITY;
        srv->db_resp_count--;
    }

    /* 5. Hủy mutex và biến điều kiện */
    pthread_mutex_destroy(&srv->db_queue_mutex);
    pthread_cond_destroy(&srv->db_queue_cond);

    /* 6. Đóng SQLite; luồng worker đã được chờ và tuần tự hóa */
    storage_close();

    srv->running = false;
    srv->active_clients_count = 0;

    server_log_diagnostics(srv, "cleanup_done");

#if defined(_WIN32)
    WSACleanup();
#endif
    server_log_event(stdout, "SHUTDOWN", "Server cleanup completed");
}
