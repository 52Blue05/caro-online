/* Đọc tham số, khởi tạo server rồi chạy server_run() trong event_loop.c. */
#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include "server.h"

static server_t g_server;

/* Yêu cầu dừng máy chủ khi nhận SIGINT hoặc SIGTERM. */
static void handle_signal(int sig) {
    (void)sig;
    server_stop(&g_server);
}

#if defined(SIGUSR1)
/* Yêu cầu in thống kê máy chủ khi nhận SIGUSR1. */
static void handle_diag_signal(int sig) {
    (void)sig;
    server_request_diag(&g_server);
}
#endif

/* Đọc tham số, chạy vòng lặp mạng và dọn tài nguyên máy chủ. */
int main(int argc, char *argv[]) {
    int port = DEFAULT_SERVER_PORT;
    const char *host = DEFAULT_SERVER_HOST;
    const char *db_path = NULL;
    bool test_mode = false;
    int diag_interval_sec = -1;
    uint32_t seconds = DEFAULT_GAME_SECONDS;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            db_path = argv[++i];
        } else if (strcmp(argv[i], "--diag-interval") == 0 && i + 1 < argc) {
            diag_interval_sec = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--time") == 0) {
            if (++i == argc || !protocol_parse_uint32(argv[i], &seconds) ||
                seconds < 1 || seconds > 86400) {
                fputs("Expected --time <1..86400 seconds per player>\n", stderr);
                return 1;
            }
        } else if (strcmp(argv[i], "--test") == 0) {
            test_mode = true;
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("Caro Server (C/Linux)\n");
            printf("Usage: %s [-h host] [-p port] [-d db_path] [--time seconds-per-player] [--diag-interval sec] [--test]\n", argv[0]);
            return 0;
        }
    }

    printf("====================================================\n");
    printf("     CARO ONLINE TCP SERVER - EVENT LOOP & FRAMING  \n");
    printf("====================================================\n");

#if defined(SIGUSR1)
    signal(SIGUSR1, handle_diag_signal);
#endif
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    if (server_init(&g_server, host, port, db_path) != 0) {
        fprintf(stderr, "[-] Failed to initialize server\n");
        return 1;
    }
    g_server.player_time_ms = seconds * 1000;
    printf("[CLOCK] %u seconds per player per game\n", seconds);
    if (diag_interval_sec >= 0) {
        g_server.diag_interval_sec = diag_interval_sec;
    }

    if (test_mode) {
        printf("[+] Test mode: Server initialized and bound successfully!\n");
        server_cleanup(&g_server);
        return 0;
    }

    server_run(&g_server);
    server_cleanup(&g_server);

    return 0;
}
