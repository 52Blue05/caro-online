/* Vòng lặp CLI: nhận sự kiện từ mạng kể cả khi người chơi chưa gõ lệnh. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include "net.h"
#include <signal.h>
#include <errno.h>
#include <stdarg.h>

/* Hiện thông báo trên giao diện ncursesw hoặc dòng lệnh. */
void client_notice(client_ctx_t *ctx, const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    if (ctx->ui) {
        while (*fmt == '\n') ++fmt;
        char text[sizeof(ctx->notice)];
        vsnprintf(text, sizeof(text), fmt, args);
        text[strcspn(text, "\r\n")] = '\0';
#ifdef CARO_TUI
        tui_notice(ctx, text);
#endif
    } else {
        vprintf(fmt, args);
    }
    va_end(args);
}

static volatile sig_atomic_t g_stop_requested = 0;

/* Đặt cờ thoát khi máy khách nhận tín hiệu dừng. */
void client_request_stop(int sig) {
    (void)sig;
    g_stop_requested = 1;
}

typedef struct {
    uint8_t data[PROTO_MAX_FRAME_BUFFER];
    size_t len;
} input_buffer_t;

/* Đọc dữ liệu máy chủ, xử lý khung đủ và giữ phần khung dở. */
static bool read_server(client_ctx_t *ctx, input_buffer_t *buf) {
    int n = (int)recv(ctx->sock_fd, (char *)buf->data + buf->len,
                      (int)(sizeof(buf->data) - buf->len), 0);
    if (n < 0) {
#ifdef _WIN32
        int err = WSAGetLastError();
        if (err == WSAEWOULDBLOCK || err == WSAEINTR) return true;
#else
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return true;
#endif
    }
    if (n <= 0) {
        return false;
    }
    buf->len += (size_t)n;
    size_t offset = 0;
    while (offset < buf->len) {
        char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
        size_t len = 0, consumed = 0;
        int rc = protocol_unpack_frame(buf->data + offset, buf->len - offset, payload,
                                       sizeof(payload), &len, &consumed);
        if (rc == PROTO_NEED_MORE_DATA) break;
        if (rc != PROTO_OK) {
            fprintf(stderr, "\n[-] Protocol frame error from server: %d\n", rc);
            return false;
        }
        client_display_server_message(ctx, payload, len);
        offset += consumed;
    }
    if (offset) {
        buf->len -= offset;
        memmove(buf->data, buf->data + offset, buf->len);
        if (!ctx->ui && !ctx->lb_active && !ctx->glog_active) client_print_prompt(ctx);
    }
    return true;
}

/* Theo dõi đồng thời socket và thao tác của người chơi trên terminal. */
int client_run_interactive_loop(const char *host, int port, bool use_tui) {
#ifndef CARO_TUI
    if (use_tui) {
        fputs("Rebuild on Linux with libncurses-dev and make clean && make TUI=1 client.\n", stderr);
        return 1;
    }
#endif
    printf("======================================================================\n");
    printf("                CARO ONLINE CLI CLIENT (C11 / Linux)                  \n");
    printf("======================================================================\n");
    printf("[*] Connecting to server at %s:%d...\n", host, port);

    int sock_fd = client_connect_tcp(host, port);
    if (sock_fd < 0) {
        return 1;
    }

    client_ctx_t ctx;
    client_ctx_init(&ctx, sock_fd);

#ifdef CARO_TUI
    if (use_tui && !tui_start(&ctx)) {
        socket_close(sock_fd);
        return 1;
    }
#endif
    if (!use_tui) {
        printf("[+] Connected successfully to server!\n");
        printf("[*] Type 'help' for available commands, 'quit' to exit.\n\n");
        client_print_prompt(&ctx);
    }

    input_buffer_t rx = {0};
    bool running = true;
    bool connection_lost = false;

#if !defined(_WIN32)
    char stdin_buf[2048];
    size_t stdin_len = 0;
#endif

    while (running && !g_stop_requested) {
#if !defined(_WIN32)
        /* Check if stdin_buf already has a complete line from a previous read */
        char *newline_pos = memchr(stdin_buf, '\n', stdin_len);

        if (newline_pos != NULL) {
            size_t line_len = (size_t)(newline_pos - stdin_buf);
            char line[1024];
            size_t copy_len = (line_len < sizeof(line) - 1) ? line_len : sizeof(line) - 1;
            memcpy(line, stdin_buf, copy_len);
            line[copy_len] = '\0';

            size_t consumed = line_len + 1;
            memmove(stdin_buf, stdin_buf + consumed, stdin_len - consumed);
            stdin_len -= consumed;

            client_dispatch_user_input(&ctx, line, &running);
            if (running) {
                client_print_prompt(&ctx);
            }
            continue;
        }

        /* POSIX: poll() monitors both stdin (fd 0) and socket_fd */
        client_pollfd_t pfds[2];
        pfds[0].fd = STDIN_FILENO;
        pfds[0].events = POLLIN;
        pfds[0].revents = 0;

        pfds[1].fd = sock_fd;
        pfds[1].events = POLLIN;
        pfds[1].revents = 0;

        int poll_res = client_poll(pfds, 2, use_tui ? 40 : 100);
        if (poll_res < 0) {
            if (errno == EINTR) continue;
            perror("[-] poll error");
            break;
        }

        /* 1. Check data from server */
        if (pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            if (!read_server(&ctx, &rx)) {
                connection_lost = true;
                break;
            }
        }

#ifdef CARO_TUI
        if (use_tui) {
            if (pfds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) break;
            /* wgetch also drains buffered keys and delivers KEY_RESIZE. */
            tui_step(&ctx, (pfds[0].revents & POLLIN) != 0, pfds[1].revents != 0, &running);
            continue;
        }
#endif
        /* 2. Check user input from stdin */
        if (running && (pfds[0].revents & (POLLIN | POLLHUP))) {
            ssize_t n = read(STDIN_FILENO, stdin_buf + stdin_len, sizeof(stdin_buf) - stdin_len - 1);
            if (n > 0) {
                stdin_len += (size_t)n;
                stdin_buf[stdin_len] = '\0';
            } else if (n == 0) {
                if (stdin_len > 0) {
                    char line[1024];
                    size_t copy_len = (stdin_len < sizeof(line) - 1) ? stdin_len : sizeof(line) - 1;
                    memcpy(line, stdin_buf, copy_len);
                    line[copy_len] = '\0';
                    stdin_len = 0;
                    client_dispatch_user_input(&ctx, line, &running);
                }
                printf("\n[*] Stdin EOF detected. Exiting...\n");
                running = false;
                break;
            }
        }
#else
        /* Windows fallback */
        client_pollfd_t pfd;
        pfd.fd = sock_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;

        int poll_res = client_poll(&pfd, 1, 50);
        if (poll_res > 0 && (pfd.revents & (POLLIN | POLLHUP | POLLERR))) {
            if (!read_server(&ctx, &rx)) {
                connection_lost = true;
                break;
            }
        }

        if (_kbhit()) {
            char line[1024];
            if (fgets(line, sizeof(line), stdin) != NULL) {
                client_dispatch_user_input(&ctx, line, &running);
                if (running) {
                    client_print_prompt(&ctx);
                }
            }
        }
#endif
    }

#ifdef CARO_TUI
    if (ctx.ui) tui_end(&ctx);
#endif
    if (connection_lost) printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
    printf("[*] Closing client socket...\n");
    socket_close(sock_fd);
    if (!connection_lost) {
        printf("[+] Client exited cleanly.\n");
    }
    return connection_lost ? 1 : 0;
}
