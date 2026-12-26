/* Chọn chế độ: tương tác, ping một lần hoặc tự kiểm tra. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include "net.h"
#include <stdlib.h>
#include <signal.h>

/* In các tùy chọn khởi chạy máy khách. */
static void print_usage(const char *prog_name) {
    printf("Caro Online Client (C11 / Linux)\n");
    printf("Usage:\n");
    printf("  %s [-h host] [-p port] --tui           : Mouse and keyboard on Linux/WSL\n", prog_name);
    printf("  %s [-h host] [-p port] --cli           : Plain CLI (default for pipes)\n", prog_name);
    printf("  %s [-h host] [-p port]                 : Auto-detect terminal\n", prog_name);
    printf("  %s [-h host] [-p port] --ping <msg>    : Batch mode: send PING <msg> and wait for PONG\n", prog_name);
    printf("  %s --test                              : Run client internal self-tests and exit\n", prog_name);
    printf("  %s --help                              : Display this usage help\n", prog_name);
}

/* Chọn chế độ tự kiểm tra, thử kết nối hoặc chơi tương tác. */
int main(int argc, char *argv[]) {
    const char *host = "127.0.0.1";
    int port = 8888;
    bool self_test = false;
    bool use_tui = false;
#ifdef CARO_TUI
    const char *term = getenv("TERM");
    use_tui = isatty(STDIN_FILENO) && isatty(STDOUT_FILENO) && term && strcmp(term, "dumb");
#endif
    const char *batch_ping_msg = NULL;

    signal(SIGINT, client_request_stop);
    signal(SIGTERM, client_request_stop);

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--ping") == 0 && i + 1 < argc) {
            batch_ping_msg = argv[++i];
        } else if (strcmp(argv[i], "--tui") == 0) {
            use_tui = true;
        } else if (strcmp(argv[i], "--cli") == 0) {
            use_tui = false;
        } else if (strcmp(argv[i], "--test") == 0) {
            self_test = true;
        } else if (strcmp(argv[i], "--help") == 0) {
            print_usage(argv[0]);
            return 0;
        }
    }

    if (client_net_init() < 0) {
        return 1;
    }

    int ret = 0;
    if (self_test) {
        ret = client_run_self_test();
    } else if (batch_ping_msg != NULL) {
        ret = client_run_batch_ping(host, port, batch_ping_msg, 5000);
    } else {
        ret = client_run_interactive_loop(host, port, use_tui);
    }

    client_net_cleanup();
    return ret;
}
