#ifndef SERVER_H
#define SERVER_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <time.h>
#include <signal.h>
#include <pthread.h>

#if defined(_WIN32)
    #include <winsock2.h>
    #include <ws2tcpip.h>
    typedef int socklen_t;
    typedef ULONG nfds_t;
    #define socket_close closesocket
    typedef WSAPOLLFD caro_pollfd_t;
    #define caro_poll(fds, nfds, timeout) WSAPoll((fds), (nfds), (timeout))
#else
    #include <sys/types.h>
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <arpa/inet.h>
    #include <poll.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <errno.h>
    #define socket_close close
    typedef struct pollfd caro_pollfd_t;
    #define caro_poll(fds, nfds, timeout) poll((fds), (nfds), (timeout))
#endif

#include "session.h"
#include "db_messages.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Default Server Configuration */
#define DEFAULT_GAME_SECONDS    300
#define DEFAULT_SERVER_PORT      8888
#define DEFAULT_SERVER_HOST      "0.0.0.0"
#define SERVER_MAX_CLIENTS       64
#define SERVER_LISTEN_BACKLOG    16

/* Resource & Work Limits */
#define SERVER_READ_BUDGET_BYTES    32768
#define SERVER_FRAME_BUDGET         16
#define SERVER_FRAME_TIMEOUT_SEC    10

/* Event Loop & Queue Limits */
#define SERVER_MAX_POLL_FDS         (SERVER_MAX_CLIENTS + 2) /* index 0=listener, 1=db_pipe, 2..65=clients */
#define DB_QUEUE_CAPACITY           64
#define AUTH_MAX_FAILED_ATTEMPTS    5
#define AUTH_LOCKOUT_DURATION_SEC   30
#define MAX_AUTH_THROTTLE_ENTRIES   64

/* Server master structure */
typedef struct {
    int             listen_fd;
    char            host[64];
    int             port;
    char            db_path[256];
    volatile sig_atomic_t running;

    /* Clients tracking */
    client_conn_t   clients[SERVER_MAX_CLIENTS];
    size_t          active_clients_count;

    /* Pollfd array: index 0 is listen_fd, 1 is db_pipe[0], 2..SERVER_MAX_CLIENTS+1 are clients */
    caro_pollfd_t   poll_fds[SERVER_MAX_POLL_FDS];
    nfds_t          poll_count;
    int             client_map[SERVER_MAX_POLL_FDS]; /* Maps poll_fds index -> clients[] index */

    /* Database Worker & Synchronization */
    pthread_t       db_worker_thread;
    bool            db_worker_started;
    bool            db_worker_shutdown;
    pthread_mutex_t db_queue_mutex;
    pthread_cond_t  db_queue_cond;
    int             db_pipe[2]; /* Self-pipe for worker -> main thread notification */

    /* Request queue */
    db_request_t    db_req_queue[DB_QUEUE_CAPACITY];
    int             db_req_head;
    int             db_req_tail;
    int             db_req_count;

    /* Response queue */
    db_response_t   db_resp_queue[DB_QUEUE_CAPACITY];
    int             db_resp_head;
    int             db_resp_tail;
    int             db_resp_count;

    /* Auth throttle table */
    auth_throttle_entry_t throttle_table[MAX_AUTH_THROTTLE_ENTRIES];

    /* Challenge invites tracking */
    challenge_invite_t  invites[SERVER_MAX_INVITES];
    uint32_t            next_invite_id;
    int                 invite_timeout_sec;
    int64_t             invite_timeout_ms;

    /* Match tracking */
    uint32_t            player_time_ms;
    game_slot_t         games[CARO_MAX_GAMES];
    size_t              active_games_count;

    /* Diagnostics & Instrumentation */
    int                 diag_interval_sec;
    int64_t             last_diag_ms;
    volatile sig_atomic_t diag_requested;
    uint64_t            diag_db_req_total;
    uint64_t            diag_db_req_rejected;
    uint64_t            diag_db_resp_dropped;
    uint64_t            diag_tx_overflow_drops;
    uint64_t            diag_rx_errors;
    uint64_t            diag_frames_processed;
} server_t;

/* Điểm vào của máy chủ. Các hàm liên mô-đun ở server_internal.h. */
int server_init(server_t *srv, const char *host, int port, const char *db_path);
int server_run(server_t *srv);
void server_stop(server_t *srv);
void server_cleanup(server_t *srv);
void server_request_diag(server_t *srv);

#ifdef __cplusplus
}
#endif
#endif
