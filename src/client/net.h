#ifndef CARO_CLIENT_NET_H
#define CARO_CLIENT_NET_H

#if defined(_WIN32)
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <io.h>
    #include <conio.h>
    typedef int socklen_t;
    #define socket_close closesocket
    typedef WSAPOLLFD client_pollfd_t;
    #define client_poll(fds, nfds, timeout) WSAPoll((fds), (nfds), (timeout))
#else
    #include <unistd.h>
    #include <fcntl.h>
    #include <arpa/inet.h>
    #include <sys/socket.h>
    #include <poll.h>
    #define socket_close close
    typedef struct pollfd client_pollfd_t;
    #define client_poll(fds, nfds, timeout) poll((fds), (nfds), (timeout))
#endif

int client_net_init(void);
void client_net_cleanup(void);
int client_connect_tcp(const char *host, int port);
int client_send_msg(int sock_fd, const char *payload);
int client_run_batch_ping(const char *host, int port, const char *ping_msg, int timeout_ms);

#endif
