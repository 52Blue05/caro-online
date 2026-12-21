/* Kênh đánh thức poll() khi worker đã trả kết quả. */
#include "server_internal.h"
#include <string.h>

/* Tạo kênh nội bộ để luồng SQLite đánh thức vòng lặp mạng. */
int caro_pipe_create(int fds[2]) {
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

/* Ghi một byte báo cho luồng chính biết đã có kết quả SQLite. */
void caro_pipe_notify(int fd) {
    uint8_t tok = 1;
#if defined(_WIN32)
    send((SOCKET)fd, (const char *)&tok, 1, 0);
#else
    ssize_t res = write(fd, &tok, 1);
    (void)res;
#endif
}

/* Đọc hết các byte báo hiệu đang chờ trong kênh nội bộ. */
void caro_pipe_drain(int fd) {
    uint8_t buf[128];
#if defined(_WIN32)
    while (recv((SOCKET)fd, (char *)buf, sizeof(buf), 0) > 0);
#else
    while (read(fd, buf, sizeof(buf)) > 0);
#endif
}

/* Đóng cả hai đầu kênh báo kết quả SQLite. */
void caro_pipe_close(int fds[2]) {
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
