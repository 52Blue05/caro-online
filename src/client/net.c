/* Kết nối TCP, gửi trọn một khung và chạy --ping. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include "net.h"
#include <errno.h>

/* Khởi tạo thư viện mạng trên Windows. */
int client_net_init(void) {
#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[-] WSAStartup failed\n");
        return -1;
    }
#endif
    return 0;
}

/* Giải phóng tài nguyên Winsock trên Windows. */
void client_net_cleanup(void) {
#if defined(_WIN32)
    WSACleanup();
#endif
}

/* Kết nối TCP tới địa chỉ IPv4 và cổng của máy chủ. */
int client_connect_tcp(const char *host, int port) {
    int sock_fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (sock_fd < 0) {
        perror("[-] Failed to create socket");
        return -1;
    }

    struct sockaddr_in srv_addr;
    memset(&srv_addr, 0, sizeof(srv_addr));
    srv_addr.sin_family = AF_INET;
    srv_addr.sin_port = htons((uint16_t)port);

    if (inet_pton(AF_INET, host, &srv_addr.sin_addr) <= 0) {
        fprintf(stderr, "[-] Invalid IP address: %s\n", host);
        socket_close(sock_fd);
        return -1;
    }

    if (connect(sock_fd, (struct sockaddr *)&srv_addr, sizeof(srv_addr)) < 0) {
        perror("[-] Connection failed");
        socket_close(sock_fd);
        return -1;
    }

    return sock_fd;
}

/* Đóng khung thông điệp và gửi đến khi đủ số byte hoặc gặp lỗi. */
int client_send_msg(int sock_fd, const char *payload) {
    if (sock_fd < 0 || !payload) return -1;

    uint8_t frame_buf[PROTO_MAX_FRAME_BUFFER];
    size_t frame_len = 0;
    size_t payload_len = strlen(payload);

    int pack_res = protocol_pack_frame(payload, payload_len, frame_buf, sizeof(frame_buf), &frame_len);
    if (pack_res != PROTO_OK) {
        fprintf(stderr, "[-] Failed to pack frame: %s\n", protocol_err_str((protocol_err_t)pack_res));
        return -1;
    }

    size_t total_sent = 0;
    while (total_sent < frame_len) {
#if defined(_WIN32)
        int sent = send((SOCKET)sock_fd, (const char *)(frame_buf + total_sent),
                        (int)(frame_len - total_sent), 0);
#else
#if defined(MSG_NOSIGNAL)
        int flags = MSG_NOSIGNAL;
#else
        int flags = 0;
#endif
        ssize_t sent = send(sock_fd, frame_buf + total_sent, frame_len - total_sent, flags);
#endif
        if (sent < 0) {
#if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEINTR) continue;
#else
            if (errno == EINTR) continue;
#endif
            perror("[-] Failed to send frame to server");
            return -1;
        }
        if (sent == 0) return -1;
        total_sent += (size_t)sent;
    }

    return 0;
}

/* Gửi PING một lần và kiểm tra nội dung PONG trả về. */
int client_run_batch_ping(const char *host, int port, const char *ping_msg, int timeout_ms) {
    printf("[*] Connecting to %s:%d (Batch Mode)...\n", host, port);
    int sock_fd = client_connect_tcp(host, port);
    if (sock_fd < 0) {
        return 1;
    }

    char payload[PROTO_MAX_PAYLOAD_SIZE];
    protocol_create_ping(ping_msg, payload, sizeof(payload));

    printf("[*] Sending PING frame (echo='%s')...\n", ping_msg);
    if (client_send_msg(sock_fd, payload) < 0) {
        socket_close(sock_fd);
        return 1;
    }

    uint8_t rx_buf[PROTO_MAX_FRAME_BUFFER];
    size_t rx_len = 0;
    bool pong_received = false;
    int exit_code = 1;

    client_pollfd_t pfd;
    pfd.fd = sock_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;

    int ret = client_poll(&pfd, 1, timeout_ms);
    if (ret <= 0) {
        fprintf(stderr, "[-] Timeout or error waiting for PONG from server\n");
        socket_close(sock_fd);
        return 1;
    }

    if (pfd.revents & POLLIN) {
#if defined(_WIN32)
        int n = recv((SOCKET)sock_fd, (char *)(rx_buf + rx_len),
                     (int)(sizeof(rx_buf) - rx_len), 0);
#else
        ssize_t n = recv(sock_fd, rx_buf + rx_len, sizeof(rx_buf) - rx_len, 0);
#endif
        if (n > 0) {
            rx_len += (size_t)n;

            char extracted[PROTO_MAX_PAYLOAD_SIZE + 1];
            size_t ext_len = 0;
            size_t consumed = 0;

            int unpack_st = protocol_unpack_frame(rx_buf, rx_len, extracted,
                                                  sizeof(extracted), &ext_len, &consumed);
            if (unpack_st == PROTO_OK) {
                protocol_msg_t msg;
                if (protocol_parse_msg(extracted, ext_len, &msg) == PROTO_OK) {
                    if (msg.cmd == CMD_PONG) {
                        const char *echo = (msg.token_count > 1) ? msg.tokens[1] : "";
                        printf("[+] PONG received from server: '%s'\n", echo);
                        if (strcmp(echo, ping_msg) == 0) {
                            printf("[+] Verified: PONG echo matches PING request successfully!\n");
                            pong_received = true;
                            exit_code = 0;
                        } else {
                            fprintf(stderr, "[-] Echo mismatch: expected '%s', got '%s'\n", ping_msg, echo);
                        }
                    } else if (msg.cmd == CMD_ERR) {
                        fprintf(stderr, "[-] Server returned ERR response\n");
                    }
                }
            } else {
                fprintf(stderr, "[-] Failed to unpack frame from server (code %d)\n", unpack_st);
            }
        } else {
            fprintf(stderr, "[-] Connection closed by server\n");
            printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
        }
    }

    socket_close(sock_fd);
    return pong_received ? exit_code : 1;
}
