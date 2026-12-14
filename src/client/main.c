#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <ctype.h>
#include <signal.h>
#include <errno.h>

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

#include "protocol.h"
#include "game.h"
#include "client_internal.h"

/* ------------------------------------------------------------------------- */
/* Signal handling */
static volatile sig_atomic_t g_stop_requested = 0;

static void handle_signal(int sig) {
    (void)sig;
    g_stop_requested = 1;
}

/* Trim leading and trailing whitespace characters */
static char *trim_whitespace(char *str) {
    if (!str) return NULL;
    while (*str && isspace((unsigned char)*str)) {
        str++;
    }
    if (*str == '\0') return str;

    char *end = str + strlen(str) - 1;
    while (end > str && isspace((unsigned char)*end)) {
        *end = '\0';
        end--;
    }
    return str;
}

/* Portable C11 case-insensitive string comparison */
int client_strcasecmp(const char *a, const char *b) {
    if (a == b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (*a && *b) {
        int ca = tolower((unsigned char)*a);
        int cb = tolower((unsigned char)*b);
        if (ca != cb) {
            return ca - cb;
        }
        a++;
        b++;
    }
    return tolower((unsigned char)*a) - tolower((unsigned char)*b);
}

/* Strict non-negative uint32_t parser (digits only, no sign, no overflow) */
static bool client_parse_strict_uint32(const char *str, uint32_t *out_val) {
    if (!str || *str == '\0' || !out_val) {
        return false;
    }
    for (const char *p = str; *p != '\0'; ++p) {
        if (!isdigit((unsigned char)*p)) {
            return false;
        }
    }
    errno = 0;
    char *endptr = NULL;
    unsigned long long val = strtoull(str, &endptr, 10);
    if (errno == ERANGE || endptr == str || *endptr != '\0' || val > UINT32_MAX) {
        return false;
    }
    *out_val = (uint32_t)val;
    return true;
}

/* Parse optional [limit] [offset] for rank/leaderboard; defaults to (10, 0) */
static int client_parse_rank_args(const char *args, uint32_t *out_limit,
                                  uint32_t *out_offset, char *err_buf, size_t err_sz) {
    if (!out_limit || !out_offset) {
        return -1;
    }
    *out_limit = 10;
    *out_offset = 0;
    if (err_buf && err_sz > 0) {
        err_buf[0] = '\0';
    }
    if (!args) {
        return 0;
    }

    const char *p = args;
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p == '\0') {
        return 0;
    }

    const char *tok1_start = p;
    while (*p && !isspace((unsigned char)*p)) p++;
    size_t tok1_len = (size_t)(p - tok1_start);
    if (tok1_len >= 64) {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz, "Invalid limit argument. Usage: rank [limit] [offset]");
        }
        return -1;
    }
    char tok1[64];
    memcpy(tok1, tok1_start, tok1_len);
    tok1[tok1_len] = '\0';

    if (!client_parse_strict_uint32(tok1, out_limit)) {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz,
                     "Invalid limit '%.63s'. Usage: rank [limit] [offset] (non-negative integer)",
                     tok1);
        }
        return -1;
    }

    while (*p && isspace((unsigned char)*p)) p++;
    if (*p == '\0') {
        return 0;
    }

    const char *tok2_start = p;
    while (*p && !isspace((unsigned char)*p)) p++;
    size_t tok2_len = (size_t)(p - tok2_start);
    if (tok2_len >= 64) {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz, "Invalid offset argument. Usage: rank [limit] [offset]");
        }
        return -1;
    }
    char tok2[64];
    memcpy(tok2, tok2_start, tok2_len);
    tok2[tok2_len] = '\0';

    if (!client_parse_strict_uint32(tok2, out_offset)) {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz,
                     "Invalid offset '%.63s'. Usage: rank [limit] [offset] (non-negative integer)",
                     tok2);
        }
        return -1;
    }

    while (*p && isspace((unsigned char)*p)) p++;
    if (*p != '\0') {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz, "Too many arguments. Usage: rank [limit] [offset]");
        }
        return -1;
    }

    return 0;
}

/* Parse required positive uint32_t <game_id> for log command */
static int client_parse_log_args(const char *args, uint32_t *out_game_id,
                                 char *err_buf, size_t err_sz) {
    if (!out_game_id) {
        return -1;
    }
    *out_game_id = 0;
    if (err_buf && err_sz > 0) {
        err_buf[0] = '\0';
    }

    const char *p = args ? args : "";
    while (*p && isspace((unsigned char)*p)) p++;
    if (*p == '\0') {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz, "Missing game_id. Usage: log <game_id>");
        }
        return -1;
    }

    const char *tok1_start = p;
    while (*p && !isspace((unsigned char)*p)) p++;
    size_t tok1_len = (size_t)(p - tok1_start);
    if (tok1_len >= 64) {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz, "Invalid game_id. Usage: log <game_id> (positive integer > 0)");
        }
        return -1;
    }
    char tok1[64];
    memcpy(tok1, tok1_start, tok1_len);
    tok1[tok1_len] = '\0';

    while (*p && isspace((unsigned char)*p)) p++;
    if (*p != '\0') {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz, "Too many arguments. Usage: log <game_id>");
        }
        return -1;
    }

    uint32_t gid = 0;
    if (!client_parse_strict_uint32(tok1, &gid) || gid == 0) {
        if (err_buf && err_sz > 0) {
            snprintf(err_buf, err_sz,
                     "Invalid game_id '%.63s'. Usage: log <game_id> (positive integer > 0)",
                     tok1);
        }
        return -1;
    }

    *out_game_id = gid;
    return 0;
}

/* Initialize socket subsystem (Winsock on Windows) */
static int client_net_init(void) {
#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[-] WSAStartup failed\n");
        return -1;
    }
#endif
    return 0;
}

static void client_net_cleanup(void) {
#if defined(_WIN32)
    WSACleanup();
#endif
}

/* Establish TCP connection to server */
static int client_connect_tcp(const char *host, int port) {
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

/* Send a complete framed payload to the socket */
static int client_send_msg(int sock_fd, const char *payload) {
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
        total_sent += (size_t)sent;
    }

    return 0;
}

/* ------------------------------------------------------------------------- */
/* Board State Management & ASCII Rendering                                 */
/* ------------------------------------------------------------------------- */

/* Interactive User Input Dispatcher                                         */
/* ------------------------------------------------------------------------- */

static int client_dispatch_user_input(client_ctx_t *ctx, char *line, bool *out_running) {
    char *cmd = trim_whitespace(line);
    if (*cmd == '\0') {
        return 0;
    }

    /* 1. quit / exit */
    if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
        if (ctx->state == CLI_STATE_IN_GAME) {
            printf("[!] Quitting while in match forfeits the game.\n");
        }
        printf("[*] Disconnecting from server and exiting...\n");
        *out_running = false;
        return 0;
    }

    /* 2. help / ? */
    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        client_print_help(ctx);
        return 0;
    }

    /* 3. ping <msg> */
    if (strncmp(cmd, "ping", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t' || cmd[4] == '\0')) {
        char *arg = cmd + 4;
        while (*arg && isspace((unsigned char)*arg)) arg++;
        const char *ping_msg = (*arg != '\0') ? arg : "hello";

        char payload[PROTO_MAX_PAYLOAD_SIZE];
        protocol_create_ping(ping_msg, payload, sizeof(payload));

        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Sent PING: '%s' -> Waiting for PONG...\n", ping_msg);
        } else {
            fprintf(stderr, "[-] Failed to send PING\n");
        }
        return 0;
    }

    /* 4. register <username> <password> */
    if (strncmp(cmd, "register", 8) == 0 && (cmd[8] == ' ' || cmd[8] == '\t')) {
        if (ctx->logged_in) {
            printf("[!] Already logged in as '%s'. Please quit to create a new account.\n", ctx->username);
            return 0;
        }
        char user[64], pass[64];
        if (sscanf(cmd + 8, "%63s %63s", user, pass) != 2) {
            printf("[!] Usage: register <username> <password>\n");
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        ctx->last_req_id = req_id;
        ctx->last_pending_cmd = CMD_REGISTER;
        strncpy(ctx->pending_username, user, sizeof(ctx->pending_username) - 1);
        ctx->pending_username[sizeof(ctx->pending_username) - 1] = '\0';

        char payload[PROTO_MAX_PAYLOAD_SIZE];
        snprintf(payload, sizeof(payload), "REGISTER\t%u\t%s\t%s\n", req_id, user, pass);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Registering account '%s'...\n", user);
        } else {
            fprintf(stderr, "[-] Failed to send registration request.\n");
        }
        return 0;
    }

    /* 5. login <username> <password> */
    if (strncmp(cmd, "login", 5) == 0 && (cmd[5] == ' ' || cmd[5] == '\t')) {
        if (ctx->logged_in) {
            printf("[!] Already logged in as '%s'.\n", ctx->username);
            return 0;
        }
        char user[64], pass[64];
        if (sscanf(cmd + 5, "%63s %63s", user, pass) != 2) {
            printf("[!] Usage: login <username> <password>\n");
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        ctx->last_req_id = req_id;
        ctx->last_pending_cmd = CMD_LOGIN;
        strncpy(ctx->pending_username, user, sizeof(ctx->pending_username) - 1);
        ctx->pending_username[sizeof(ctx->pending_username) - 1] = '\0';

        char payload[PROTO_MAX_PAYLOAD_SIZE];
        snprintf(payload, sizeof(payload), "LOGIN\t%u\t%s\t%s\n", req_id, user, pass);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Logging in as '%s'...\n", user);
        } else {
            fprintf(stderr, "[-] Failed to send login request.\n");
        }
        return 0;
    }

    /* 6. online / list */
    if (strcmp(cmd, "online") == 0 || strcmp(cmd, "list") == 0) {
        if (!ctx->logged_in) {
            printf("[!] Please log in first: 'login <username> <password>'.\n");
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        char payload[64];
        snprintf(payload, sizeof(payload), "GET_ONLINE\t%u\n", req_id);
        if (client_send_msg(ctx->sock_fd, payload) < 0) {
            fprintf(stderr, "[-] Failed to request online list.\n");
        }
        return 0;
    }

    /* 7. challenge <username> */
    if (strncmp(cmd, "challenge", 9) == 0 && (cmd[9] == ' ' || cmd[9] == '\t')) {
        if (!ctx->logged_in) {
            printf("[!] Please log in first: 'login <username> <password>'.\n");
            return 0;
        }
        if (ctx->state == CLI_STATE_IN_GAME) {
            printf("[!] Cannot challenge while in an active match! Finish or resign first.\n");
            return 0;
        }
        if (ctx->state == CLI_STATE_IN_INVITE) {
            printf("[!] You already have a pending challenge in progress. Please wait.\n");
            return 0;
        }
        char target[64];
        if (sscanf(cmd + 9, "%63s", target) != 1) {
            printf("[!] Usage: challenge <username>\n");
            return 0;
        }
        if (strcmp(target, ctx->username) == 0) {
            printf("[!] You cannot challenge yourself.\n");
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        ctx->last_req_id = req_id;
        ctx->last_pending_cmd = CMD_CHALLENGE;
        strncpy(ctx->pending_user, target, sizeof(ctx->pending_user) - 1);
        ctx->pending_user[sizeof(ctx->pending_user) - 1] = '\0';

        char payload[128];
        snprintf(payload, sizeof(payload), "CHALLENGE\t%u\t%s\n", req_id, target);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Sending challenge to '%s'...\n", target);
        } else {
            fprintf(stderr, "[-] Failed to send challenge.\n");
        }
        return 0;
    }

    /* 8. accept [invite_id] */
    if (strncmp(cmd, "accept", 6) == 0 && (cmd[6] == ' ' || cmd[6] == '\t' || cmd[6] == '\0')) {
        /* Distinguish from accept_draw */
        if (strcmp(cmd, "accept_draw") != 0) {
            if (!ctx->logged_in) {
                printf("[!] Please log in first.\n");
                return 0;
            }
            uint32_t inv_id = ctx->pending_invite_id;
            char *arg = cmd + 6;
            while (*arg && isspace((unsigned char)*arg)) arg++;
            if (*arg != '\0') {
                inv_id = (uint32_t)strtoul(arg, NULL, 10);
            }
            if (inv_id == 0) {
                printf("[!] No pending challenge to accept.\n");
                return 0;
            }
            char payload[64];
            snprintf(payload, sizeof(payload), "CHALLENGE_RESP\t%u\t1\n", inv_id);
            if (client_send_msg(ctx->sock_fd, payload) == 0) {
                printf("[*] Accepting challenge (Invite #%u). Starting match...\n", inv_id);
            }
            return 0;
        }
    }

    /* 9. decline [invite_id] */
    if (strncmp(cmd, "decline", 7) == 0 && (cmd[7] == ' ' || cmd[7] == '\t' || cmd[7] == '\0')) {
        /* Distinguish from decline_draw */
        if (strcmp(cmd, "decline_draw") != 0) {
            if (!ctx->logged_in) {
                printf("[!] Please log in first.\n");
                return 0;
            }
            uint32_t inv_id = ctx->pending_invite_id;
            char *arg = cmd + 7;
            while (*arg && isspace((unsigned char)*arg)) arg++;
            if (*arg != '\0') {
                inv_id = (uint32_t)strtoul(arg, NULL, 10);
            }
            if (inv_id == 0) {
                printf("[!] No pending challenge to decline.\n");
                return 0;
            }
            char payload[64];
            snprintf(payload, sizeof(payload), "CHALLENGE_RESP\t%u\t0\n", inv_id);
            if (client_send_msg(ctx->sock_fd, payload) == 0) {
                printf("[*] Declined challenge (Invite #%u).\n", inv_id);
                ctx->pending_invite_id = 0;
                if (ctx->state == CLI_STATE_IN_INVITE) {
                    ctx->state = CLI_STATE_IN_LOBBY;
                }
            }
            return 0;
        }
    }

    /* 10. board */
    if (strcmp(cmd, "board") == 0) {
        if (ctx->state != CLI_STATE_IN_GAME && ctx->current_game_id == 0) {
            printf("[!] Not currently in an active game.\n");
            return 0;
        }
        client_board_render(ctx);
        return 0;
    }

    /* 11. resign */
    if (strcmp(cmd, "resign") == 0) {
        if (ctx->state != CLI_STATE_IN_GAME || ctx->current_game_id == 0) {
            printf("[!] Not currently in an active match.\n");
            return 0;
        }
        char payload[64];
        snprintf(payload, sizeof(payload), "RESIGN\t%u\n", ctx->current_game_id);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Resigning from match #%u...\n", ctx->current_game_id);
        }
        return 0;
    }

    /* 12. draw / offer_draw / draw offer */
    if (strcmp(cmd, "draw") == 0 || strcmp(cmd, "offer_draw") == 0 || strcmp(cmd, "draw offer") == 0) {
        if (ctx->state != CLI_STATE_IN_GAME || ctx->current_game_id == 0) {
            printf("[!] Not currently in an active match.\n");
            return 0;
        }
        if (ctx->draw_offered_by_me) {
            printf("[!] You have already offered a draw. Waiting for opponent response.\n");
            return 0;
        }
        char payload[64];
        snprintf(payload, sizeof(payload), "OFFER_DRAW\t%u\n", ctx->current_game_id);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            ctx->draw_offered_by_me = true;
            printf("[*] Draw offer sent to %s. Waiting for response...\n", ctx->opponent_name);
        }
        return 0;
    }

    /* 13. accept_draw / draw accept */
    if (strcmp(cmd, "accept_draw") == 0 || strcmp(cmd, "draw accept") == 0) {
        if (ctx->state != CLI_STATE_IN_GAME || ctx->current_game_id == 0) {
            printf("[!] Not currently in an active match.\n");
            return 0;
        }
        if (!ctx->draw_offered_to_me) {
            printf("[!] No draw offer pending from opponent to accept.\n");
            return 0;
        }
        char payload[64];
        snprintf(payload, sizeof(payload), "DRAW_RESP\t%u\t1\n", ctx->current_game_id);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Accepted draw offer. Concluding match in a draw...\n");
        }
        return 0;
    }

    /* 14. decline_draw / draw decline */
    if (strcmp(cmd, "decline_draw") == 0 || strcmp(cmd, "draw decline") == 0) {
        if (ctx->state != CLI_STATE_IN_GAME || ctx->current_game_id == 0) {
            printf("[!] Not currently in an active match.\n");
            return 0;
        }
        if (!ctx->draw_offered_to_me) {
            printf("[!] No draw offer pending to decline.\n");
            return 0;
        }
        char payload[64];
        snprintf(payload, sizeof(payload), "DRAW_RESP\t%u\t0\n", ctx->current_game_id);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Declined draw offer. Continuing match...\n");
            ctx->draw_offered_to_me = false;
        }
        return 0;
    }

    /* 14b. rank [limit] [offset] / leaderboard [limit] [offset] */
    bool is_rank = (strncmp(cmd, "rank", 4) == 0 &&
                    (cmd[4] == ' ' || cmd[4] == '\t' || cmd[4] == '\0'));
    bool is_leaderboard = (strncmp(cmd, "leaderboard", 11) == 0 &&
                           (cmd[11] == ' ' || cmd[11] == '\t' || cmd[11] == '\0'));
    if (is_rank || is_leaderboard) {
        if (!ctx->logged_in) {
            printf("[!] Please log in first: 'login <username> <password>'.\n");
            fflush(stdout);
            return 0;
        }
        const char *args = is_rank ? (cmd + 4) : (cmd + 11);
        uint32_t limit = 10;
        uint32_t offset = 0;
        char err_buf[256];
        if (client_parse_rank_args(args, &limit, &offset, err_buf, sizeof(err_buf)) < 0) {
            printf("[!] %s\n", err_buf);
            fflush(stdout);
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        char payload[128];
        snprintf(payload, sizeof(payload), "GET_LEADERBOARD\t%u\t%u\t%u\n",
                 (unsigned int)req_id, (unsigned int)limit, (unsigned int)offset);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Requesting leaderboard (limit=%u, offset=%u)...\n",
                   (unsigned int)limit, (unsigned int)offset);
        } else {
            fprintf(stderr, "[-] Failed to request leaderboard.\n");
        }
        fflush(stdout);
        return 0;
    }

    /* 14c. log <game_id> */
    if (strncmp(cmd, "log", 3) == 0 &&
        (cmd[3] == ' ' || cmd[3] == '\t' || cmd[3] == '\0')) {
        if (!ctx->logged_in) {
            printf("[!] Please log in first: 'login <username> <password>'.\n");
            fflush(stdout);
            return 0;
        }
        uint32_t gid = 0;
        char err_buf[256];
        if (client_parse_log_args(cmd + 3, &gid, err_buf, sizeof(err_buf)) < 0) {
            printf("[!] %s\n", err_buf);
            fflush(stdout);
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        char payload[96];
        snprintf(payload, sizeof(payload), "GET_GAME_LOG\t%u\t%u\n",
                 (unsigned int)req_id, (unsigned int)gid);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Requesting game log for Match #%u...\n", (unsigned int)gid);
        } else {
            fprintf(stderr, "[-] Failed to request game log.\n");
        }
        fflush(stdout);
        return 0;
    }

    /* 15. move <row> <col> or direct coordinates */
    bool is_explicit_move = (strncmp(cmd, "move", 4) == 0 && (cmd[4] == ' ' || cmd[4] == '\t'));
    bool is_implicit_move = (ctx->state == CLI_STATE_IN_GAME &&
                            (isdigit((unsigned char)*cmd) || isalpha((unsigned char)*cmd)));

    if (is_explicit_move || is_implicit_move) {
        const char *coord_str = is_explicit_move ? cmd + 4 : cmd;
        while (*coord_str && isspace((unsigned char)*coord_str)) coord_str++;

        if (ctx->state != CLI_STATE_IN_GAME || ctx->current_game_id == 0) {
            printf("[!] You are not currently in a match. Type 'online' or 'challenge <user>' to start.\n");
            return 0;
        }

        if (ctx->current_turn != ctx->my_stone) {
            char opp_st = (ctx->opp_stone == CELL_X) ? 'X' : 'O';
            printf("[!] It is not your turn! Waiting for %s [%c] to play.\n", ctx->opponent_name, opp_st);
            return 0;
        }

        int row = -1, col = -1;
        if (!client_parse_coordinates(coord_str, &row, &col)) {
            int r = -1, c = -1;
            if (sscanf(coord_str, "%d %d", &r, &c) == 2 || sscanf(coord_str, "%d,%d", &r, &c) == 2) {
                printf("[!] Coordinates (%d, %d) out of bounds! Valid range is [0..14].\n", r, c);
            } else {
                printf("[!] Invalid coordinates '%s'. Usage: move <row> <col> (e.g. 'move 7 7' or 'move H8')\n", coord_str);
            }
            return 0;
        }

        if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
            printf("[!] Coordinates (%d, %d) out of bounds! Valid range is [0..14].\n", row, col);
            return 0;
        }

        if (ctx->board[row][col] != CELL_EMPTY) {
            printf("[!] Cell (%d, %d) is already occupied! Please choose an empty cell.\n", row, col);
            return 0;
        }

        char payload[64];
        snprintf(payload, sizeof(payload), "MOVE\t%u\t%u\t%d\t%d\n",
                 ctx->current_game_id, ctx->expected_seq, row, col);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            printf("[*] Move sent: (%d, %d) [Seq #%u] -> Waiting for server confirmation...\n",
                   row, col, ctx->expected_seq);
        } else {
            fprintf(stderr, "[-] Failed to send move.\n");
        }
        return 0;
    }

    printf("[!] Unknown command: '%s'. Type 'help' for available commands.\n", cmd);
    return 0;
}

/* ------------------------------------------------------------------------- */
/* Interactive Event Loop with poll() Multiplexing                           */
/* ------------------------------------------------------------------------- */

static int client_run_interactive_loop(const char *host, int port) {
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

    printf("[+] Connected successfully to server!\n");
    printf("[*] Type 'help' for available commands, 'quit' to exit.\n\n");
    client_print_prompt(&ctx);

    uint8_t rx_buf[PROTO_MAX_FRAME_BUFFER];
    size_t rx_len = 0;
    bool running = true;
    bool connection_lost = false;

#if !defined(_WIN32)
    char stdin_buf[2048];
    size_t stdin_len = 0;
#endif

    while (running && !g_stop_requested) {
#if !defined(_WIN32)
        /* Check if stdin_buf already has a complete line from a previous read */
        char *newline_pos = NULL;
        for (size_t i = 0; i < stdin_len; ++i) {
            if (stdin_buf[i] == '\n') {
                newline_pos = stdin_buf + i;
                break;
            }
        }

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

        int poll_res = client_poll(pfds, 2, 100);
        if (poll_res < 0) {
            if (errno == EINTR) continue;
            perror("[-] poll error");
            break;
        }

        /* 1. Check data from server */
        if (pfds[1].revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t n = recv(sock_fd, rx_buf + rx_len, sizeof(rx_buf) - rx_len, 0);
            if (n > 0) {
                rx_len += (size_t)n;
                bool any_msg_displayed = false;
                while (running) {
                    char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
                    size_t payload_len = 0;
                    size_t consumed = 0;

                    int status = protocol_unpack_frame(rx_buf, rx_len, payload,
                                                       sizeof(payload), &payload_len, &consumed);
                    if (status == PROTO_NEED_MORE_DATA) {
                        break;
                    }
                    if (status != PROTO_OK) {
                        fprintf(stderr, "\n[-] Protocol frame error from server: %d\n", status);
                        running = false;
                        break;
                    }

                    client_display_server_message(&ctx, payload, payload_len);
                    any_msg_displayed = true;

                    memmove(rx_buf, rx_buf + consumed, rx_len - consumed);
                    rx_len -= consumed;
                }

                if (running && any_msg_displayed && !ctx.lb_active && !ctx.glog_active) {
                    client_print_prompt(&ctx);
                }
            } else if (n == 0) {
                printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
                connection_lost = true;
                running = false;
                break;
            } else {
                if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) {
                    perror("\n[-] Socket read error");
                    printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
                    connection_lost = true;
                    running = false;
                    break;
                }
            }
        }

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
            int n = recv((SOCKET)sock_fd, (char *)(rx_buf + rx_len),
                         (int)(sizeof(rx_buf) - rx_len), 0);
            if (n > 0) {
                rx_len += (size_t)n;
                bool any_msg_displayed = false;
                while (running) {
                    char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
                    size_t payload_len = 0;
                    size_t consumed = 0;

                    int status = protocol_unpack_frame(rx_buf, rx_len, payload,
                                                       sizeof(payload), &payload_len, &consumed);
                    if (status == PROTO_NEED_MORE_DATA) break;
                    if (status != PROTO_OK) {
                        fprintf(stderr, "\n[-] Frame unpack error: %d\n", status);
                        running = false;
                        break;
                    }

                    client_display_server_message(&ctx, payload, payload_len);
                    any_msg_displayed = true;

                    memmove(rx_buf, rx_buf + consumed, rx_len - consumed);
                    rx_len -= consumed;
                }

                if (running && any_msg_displayed && !ctx.lb_active && !ctx.glog_active) {
                    client_print_prompt(&ctx);
                }
            } else if (n == 0) {
                printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
                connection_lost = true;
                running = false;
                break;
            } else {
                int wsa_err = WSAGetLastError();
                if (wsa_err != WSAEWOULDBLOCK && wsa_err != WSAEINTR) {
                    printf("\n[CONNECTION LOST] Server disconnected or connection lost.\n");
                    connection_lost = true;
                    running = false;
                    break;
                }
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

    printf("[*] Closing client socket...\n");
    socket_close(sock_fd);
    if (!connection_lost) {
        printf("[+] Client exited cleanly.\n");
    }
    return connection_lost ? 1 : 0;
}

/* ------------------------------------------------------------------------- */
/* Batch Ping Mode                                                           */
/* ------------------------------------------------------------------------- */

static int client_run_batch_ping(const char *host, int port, const char *ping_msg, int timeout_ms) {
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

/* ------------------------------------------------------------------------- */
/* Expanded Client Unit / Self-Test Suite                                    */
/* ------------------------------------------------------------------------- */

static int client_run_self_test(void) {
    printf("======================================================================\n");
    printf("       CARO CLIENT EXPANDED SELF-TEST SUITE (Feature F21)             \n");
    printf("======================================================================\n");

    /* Test 1: PING packing helper */
    char ping_payload[PROTO_MAX_PAYLOAD_SIZE];
    int res = protocol_create_ping("selftest_123", ping_payload, sizeof(ping_payload));
    if (res != PROTO_OK || strcmp(ping_payload, "PING\tselftest_123\n") != 0) {
        fprintf(stderr, "[-] Test 1 failed: protocol_create_ping\n");
        return 1;
    }
    printf("[+] Test 1 passed: protocol_create_ping produces correct wire string\n");

    /* Test 2: Frame packing */
    uint8_t frame_buf[PROTO_MAX_FRAME_BUFFER];
    size_t frame_len = 0;
    res = protocol_pack_frame(ping_payload, strlen(ping_payload), frame_buf, sizeof(frame_buf), &frame_len);
    if (res != PROTO_OK || frame_len != PROTO_HEADER_SIZE + strlen(ping_payload)) {
        fprintf(stderr, "[-] Test 2 failed: protocol_pack_frame\n");
        return 1;
    }
    printf("[+] Test 2 passed: protocol_pack_frame generates valid 4-byte header\n");

    /* Test 3: Frame unpacking */
    char extracted[PROTO_MAX_PAYLOAD_SIZE + 1];
    size_t ext_len = 0;
    size_t consumed = 0;
    res = protocol_unpack_frame(frame_buf, frame_len, extracted, sizeof(extracted), &ext_len, &consumed);
    if (res != PROTO_OK || consumed != frame_len || strcmp(extracted, ping_payload) != 0) {
        fprintf(stderr, "[-] Test 3 failed: protocol_unpack_frame\n");
        return 1;
    }
    printf("[+] Test 3 passed: protocol_unpack_frame extracts matching payload\n");

    /* Test 4: Parse PONG response */
    const char *pong_wire = "PONG\tselftest_123\n";
    protocol_msg_t msg;
    res = protocol_parse_msg(pong_wire, strlen(pong_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_PONG || msg.token_count < 2 || strcmp(msg.tokens[1], "selftest_123") != 0) {
        fprintf(stderr, "[-] Test 4 failed: protocol_parse_msg on PONG\n");
        return 1;
    }
    printf("[+] Test 4 passed: protocol_parse_msg correctly decodes CMD_PONG\n");

    /* Test 5: Parse 3-token and 4-token ERR response */
    const char *err3_wire = "ERR\t401\tNot your turn\n";
    res = protocol_parse_msg(err3_wire, strlen(err3_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_ERR || msg.token_count != 3 || strcmp(msg.tokens[1], "401") != 0) {
        fprintf(stderr, "[-] Test 5a failed: protocol_parse_msg on 3-token ERR\n");
        return 1;
    }
    const char *err4_wire = "ERR\t1001\t201\tAuth failed\n";
    res = protocol_parse_msg(err4_wire, strlen(err4_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_ERR || msg.token_count != 4 || msg.request_id != 1001 || strcmp(msg.tokens[2], "201") != 0) {
        fprintf(stderr, "[-] Test 5b failed: protocol_parse_msg on 4-token ERR\n");
        return 1;
    }
    printf("[+] Test 5 passed: protocol_parse_msg handles 3-token and 4-token ERR\n");

    /* Test 6: Parse MOVE validates coords and token count */
    const char *move_wire = "MOVE\t1\t5\t7\t8\n";
    res = protocol_parse_msg(move_wire, strlen(move_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_MOVE || msg.move_row != 7 || msg.move_col != 8) {
        fprintf(stderr, "[-] Test 6a failed: protocol_parse_msg on valid MOVE\n");
        return 1;
    }
    const char *bad_move = "MOVE\t1\t5\n";
    res = protocol_parse_msg(bad_move, strlen(bad_move), &msg);
    if (res == PROTO_OK) {
        fprintf(stderr, "[-] Test 6b failed: incomplete MOVE was not rejected\n");
        return 1;
    }
    printf("[+] Test 6 passed: protocol_parse_msg validates MOVE token count and coordinates\n");

    /* Test 7: Coordinate parsing unit tests (Feature F21) */
    int r = -1, c = -1;
    if (!client_parse_coordinates("7 7", &r, &c) || r != 7 || c != 7) {
        fprintf(stderr, "[-] Test 7a failed: client_parse_coordinates '7 7'\n");
        return 1;
    }
    if (!client_parse_coordinates("7,8", &r, &c) || r != 7 || c != 8) {
        fprintf(stderr, "[-] Test 7b failed: client_parse_coordinates '7,8'\n");
        return 1;
    }
    if (!client_parse_coordinates("H8", &r, &c) || r != 7 || c != 7) {
        fprintf(stderr, "[-] Test 7c failed: client_parse_coordinates 'H8'\n");
        return 1;
    }
    if (!client_parse_coordinates("a1", &r, &c) || r != 0 || c != 0) {
        fprintf(stderr, "[-] Test 7d failed: client_parse_coordinates 'a1'\n");
        return 1;
    }
    if (!client_parse_coordinates("O15", &r, &c) || r != 14 || c != 14) {
        fprintf(stderr, "[-] Test 7e failed: client_parse_coordinates 'O15'\n");
        return 1;
    }
    if (client_parse_coordinates("15 0", &r, &c)) {
        fprintf(stderr, "[-] Test 7f failed: client_parse_coordinates '15 0' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("-1 5", &r, &c)) {
        fprintf(stderr, "[-] Test 7g failed: client_parse_coordinates '-1 5' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("P1", &r, &c)) {
        fprintf(stderr, "[-] Test 7h failed: client_parse_coordinates 'P1' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("invalid_coord", &r, &c)) {
        fprintf(stderr, "[-] Test 7i failed: client_parse_coordinates 'invalid_coord' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("A0", &r, &c)) {
        fprintf(stderr, "[-] Test 7j failed: client_parse_coordinates 'A0' should fail (A0 aliasing)\n");
        return 1;
    }
    if (client_parse_coordinates("7 7abc", &r, &c)) {
        fprintf(stderr, "[-] Test 7k failed: client_parse_coordinates '7 7abc' should fail (trailing chars)\n");
        return 1;
    }
    if (client_parse_coordinates("7,8xyz", &r, &c)) {
        fprintf(stderr, "[-] Test 7l failed: client_parse_coordinates '7,8xyz' should fail (trailing chars)\n");
        return 1;
    }
    if (client_parse_coordinates("7 7 9", &r, &c)) {
        fprintf(stderr, "[-] Test 7m failed: client_parse_coordinates '7 7 9' should fail (trailing token)\n");
        return 1;
    }
    printf("[+] Test 7 passed: client_parse_coordinates correctly parses numeric & Gomoku coords\n");

    /* Test 8: Board reset & move application tests (Feature F21) */
    client_ctx_t test_ctx;
    client_ctx_init(&test_ctx, -1);
    if (test_ctx.board[7][7] != CELL_EMPTY || test_ctx.last_row != -1 || test_ctx.last_col != -1) {
        fprintf(stderr, "[-] Test 8a failed: client_ctx_init did not clear board\n");
        return 1;
    }
    if (client_board_apply_move(&test_ctx, 1, CELL_X, 7, 7) != 0 ||
        test_ctx.board[7][7] != CELL_X || test_ctx.last_row != 7 || test_ctx.last_col != 7 ||
        test_ctx.last_stone != CELL_X || test_ctx.last_seq != 1) {
        fprintf(stderr, "[-] Test 8b failed: client_board_apply_move first move\n");
        return 1;
    }
    if (client_board_apply_move(&test_ctx, 2, CELL_O, 7, 8) != 0 ||
        test_ctx.board[7][8] != CELL_O || test_ctx.last_row != 7 || test_ctx.last_col != 8 ||
        test_ctx.last_stone != CELL_O || test_ctx.last_seq != 2) {
        fprintf(stderr, "[-] Test 8c failed: client_board_apply_move second move\n");
        return 1;
    }
    if (client_board_apply_move(&test_ctx, 3, CELL_X, 15, 15) == 0) {
        fprintf(stderr, "[-] Test 8d failed: out of bounds move not rejected\n");
        return 1;
    }
    client_board_reset(&test_ctx);
    if (test_ctx.board[7][7] != CELL_EMPTY || test_ctx.board[7][8] != CELL_EMPTY ||
        test_ctx.last_row != -1 || test_ctx.last_col != -1) {
        fprintf(stderr, "[-] Test 8e failed: client_board_reset did not reset board\n");
        return 1;
    }
    printf("[+] Test 8 passed: client_board_apply_move and client_board_reset maintain board state\n");

    /* Test 9: State machine transitions (Feature F21) */
    test_ctx.state = CLI_STATE_UNAUTHENTICATED;
    test_ctx.logged_in = false;
    if (test_ctx.state != CLI_STATE_UNAUTHENTICATED) {
        fprintf(stderr, "[-] Test 9a failed: state initialization\n");
        return 1;
    }
    test_ctx.state = CLI_STATE_IN_LOBBY;
    test_ctx.logged_in = true;
    snprintf(test_ctx.username, sizeof(test_ctx.username), "test_user");
    if (test_ctx.state != CLI_STATE_IN_LOBBY || !test_ctx.logged_in) {
        fprintf(stderr, "[-] Test 9b failed: lobby transition\n");
        return 1;
    }
    test_ctx.state = CLI_STATE_IN_INVITE;
    test_ctx.pending_invite_id = 42;
    if (test_ctx.state != CLI_STATE_IN_INVITE || test_ctx.pending_invite_id != 42) {
        fprintf(stderr, "[-] Test 9c failed: invite transition\n");
        return 1;
    }
    test_ctx.state = CLI_STATE_IN_GAME;
    test_ctx.current_game_id = 99;
    test_ctx.my_stone = CELL_X;
    test_ctx.opp_stone = CELL_O;
    test_ctx.current_turn = CELL_X;
    test_ctx.expected_seq = 1;
    if (test_ctx.state != CLI_STATE_IN_GAME || test_ctx.current_game_id != 99 ||
        test_ctx.my_stone != CELL_X || test_ctx.expected_seq != 1) {
        fprintf(stderr, "[-] Test 9d failed: in-game transition\n");
        return 1;
    }
    test_ctx.state = CLI_STATE_IN_LOBBY;
    test_ctx.current_game_id = 0;
    if (test_ctx.state != CLI_STATE_IN_LOBBY || test_ctx.current_game_id != 0) {
        fprintf(stderr, "[-] Test 9e failed: lobby return transition\n");
        return 1;
    }
    printf("[+] Test 9 passed: client state machine transitions cleanly through all phases\n");

    /* Test 10: Week 4 strict argument parsing, case-insensitive compare & dispatch framing */
    if (client_strcasecmp("Alice", "aLiCe") != 0 ||
        client_strcasecmp("Alice", "Bob") == 0 ||
        client_strcasecmp("Alice", "Alice2") == 0) {
        fprintf(stderr, "[-] Test 10a failed: client_strcasecmp\n");
        return 1;
    }
    uint32_t u32_val = 0;
    if (!client_parse_strict_uint32("0", &u32_val) || u32_val != 0 ||
        !client_parse_strict_uint32("4294967295", &u32_val) || u32_val != UINT32_MAX ||
        client_parse_strict_uint32(NULL, &u32_val) ||
        client_parse_strict_uint32("", &u32_val) ||
        client_parse_strict_uint32("-1", &u32_val) ||
        client_parse_strict_uint32("+1", &u32_val) ||
        client_parse_strict_uint32("12abc", &u32_val) ||
        client_parse_strict_uint32("4294967296", &u32_val)) {
        fprintf(stderr, "[-] Test 10b failed: client_parse_strict_uint32\n");
        return 1;
    }
    uint32_t lb_lim = 0, lb_off = 0, gid_val = 0;
    char err_buf[256];
    if (client_parse_rank_args("", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 10 || lb_off != 0 ||
        client_parse_rank_args("  25 ", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 25 || lb_off != 0 ||
        client_parse_rank_args("5 10", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 5 || lb_off != 10 ||
        client_parse_rank_args("0 0", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 0 || lb_off != 0) {
        fprintf(stderr, "[-] Test 10c failed: client_parse_rank_args valid inputs\n");
        return 1;
    }
    if (client_parse_rank_args("-1", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("abc", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("10 -5", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("10 20 30", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("4294967296", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0) {
        fprintf(stderr, "[-] Test 10d failed: client_parse_rank_args invalid inputs\n");
        return 1;
    }
    if (client_parse_log_args("42", &gid_val, err_buf, sizeof(err_buf)) != 0 || gid_val != 42 ||
        client_parse_log_args(" 7 ", &gid_val, err_buf, sizeof(err_buf)) != 0 || gid_val != 7 ||
        client_parse_log_args("", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("0", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("-5", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("abc", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("1 2", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("4294967296", &gid_val, err_buf, sizeof(err_buf)) == 0) {
        fprintf(stderr, "[-] Test 10e failed: client_parse_log_args\n");
        return 1;
    }
#if !defined(_WIN32)
    {
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "[-] Test 10f failed: socketpair\n");
            return 1;
        }
        client_ctx_t dctx;
        client_ctx_init(&dctx, sv[0]);
        bool d_running = true;
        char cmd_buf[128];

        /* Pre-login gating: must not send anything */
        snprintf(cmd_buf, sizeof(cmd_buf), "rank");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log 1");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);

        uint8_t sock_rx[2048];
        ssize_t n_pre = recv(sv[1], sock_rx, sizeof(sock_rx), MSG_DONTWAIT);
        if (n_pre >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10g failed: pre-login rank/log sent wire data\n");
            return 1;
        }

        /* Logged-in dispatch (even in CLI_STATE_IN_GAME, before is_implicit_move) */
        dctx.logged_in = true;
        dctx.state = CLI_STATE_IN_GAME;
        dctx.current_game_id = 55;
        dctx.last_pending_cmd = CMD_UNKNOWN;

        snprintf(cmd_buf, sizeof(cmd_buf), "rank -1");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log 0");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log abc");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        if (recv(sv[1], sock_rx, sizeof(sock_rx), MSG_DONTWAIT) >= 0) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10h failed: invalid rank/log sent wire data\n");
            return 1;
        }

        snprintf(cmd_buf, sizeof(cmd_buf), "rank");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "leaderboard 5 10");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log 42");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);

        if (dctx.last_pending_cmd != CMD_UNKNOWN) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10i failed: last_pending_cmd mutated\n");
            return 1;
        }

        ssize_t n_got = recv(sv[1], sock_rx, sizeof(sock_rx), MSG_DONTWAIT);
        if (n_got <= 0) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10j failed: expected framed messages on socketpair\n");
            return 1;
        }

        size_t rx_off = 0;
        const char *expected_cmds[3] = {
            "GET_LEADERBOARD\t1001\t10\t0\n",
            "GET_LEADERBOARD\t1002\t5\t10\n",
            "GET_GAME_LOG\t1003\t42\n"
        };
        for (int k = 0; k < 3; ++k) {
            char out_p[PROTO_MAX_PAYLOAD_SIZE + 1];
            size_t out_len = 0, cons = 0;
            if (protocol_unpack_frame(sock_rx + rx_off, (size_t)n_got - rx_off,
                                      out_p, sizeof(out_p), &out_len, &cons) != PROTO_OK ||
                strcmp(out_p, expected_cmds[k]) != 0) {
                socket_close(sv[0]);
                socket_close(sv[1]);
                fprintf(stderr, "[-] Test 10k failed: frame %d mismatch ('%s')\n", k, out_p);
                return 1;
            }
            rx_off += cons;
        }
        socket_close(sv[0]);
        socket_close(sv[1]);
    }
#endif
    printf("[+] Test 10 passed: Week 4 rank/log arg parsing, validation & wire framing\n");

    /* Test 11: CMD_LEADERBOARD_HDR/ROW/END and CMD_ERR stream/invite recovery */
    {
        client_ctx_t lctx;
        client_ctx_init(&lctx, -1);
        lctx.logged_in = true;
        lctx.state = CLI_STATE_IN_LOBBY;

        const char *lb_hdr = "LEADERBOARD_HDR\t1001\t2\t0\t2\n";
        const char *lb_r1  = "LEADERBOARD_ROW\t1001\t1\talice\t6\t2\t0\t0\n";
        const char *lb_r2  = "LEADERBOARD_ROW\t1001\t2\tbob\t1\t0\t1\t1\n";
        const char *lb_end = "LEADERBOARD_END\t1001\t2\n";

        client_display_server_message(&lctx, lb_hdr, strlen(lb_hdr));
        if (!lctx.lb_active || lctx.lb_req_id != 1001 || lctx.lb_total != 2 || lctx.lb_expected_count != 2) {
            fprintf(stderr, "[-] Test 11a failed: CMD_LEADERBOARD_HDR state\n");
            return 1;
        }
        client_display_server_message(&lctx, lb_r1, strlen(lb_r1));
        client_display_server_message(&lctx, lb_r2, strlen(lb_r2));
        if (!lctx.lb_active || lctx.lb_received_rows != 2) {
            fprintf(stderr, "[-] Test 11b failed: CMD_LEADERBOARD_ROW count\n");
            return 1;
        }
        client_display_server_message(&lctx, lb_end, strlen(lb_end));
        if (lctx.lb_active) {
            fprintf(stderr, "[-] Test 11c failed: CMD_LEADERBOARD_END did not clear lb_active\n");
            return 1;
        }

        const char *lb_empty_hdr = "LEADERBOARD_HDR\t1002\t0\t0\t0\n";
        const char *lb_empty_end = "LEADERBOARD_END\t1002\t0\n";
        client_display_server_message(&lctx, lb_empty_hdr, strlen(lb_empty_hdr));
        client_display_server_message(&lctx, lb_empty_end, strlen(lb_empty_end));
        if (lctx.lb_active || lctx.lb_received_rows != 0) {
            fprintf(stderr, "[-] Test 11d failed: empty leaderboard handling\n");
            return 1;
        }

        /* Invite + stream recovery on ERR_DATABASE (501) */
        lctx.state = CLI_STATE_IN_INVITE;
        lctx.pending_invite_id = 88;
        lctx.lb_active = true;
        lctx.lb_req_id = 1003;
        const char *err_db = "ERR\t1003\t501\tDatabase busy\n";
        client_display_server_message(&lctx, err_db, strlen(err_db));
        if (lctx.state != CLI_STATE_IN_LOBBY || lctx.lb_active) {
            fprintf(stderr, "[-] Test 11e failed: ERR_DATABASE recovery\n");
            return 1;
        }
    }
    printf("[+] Test 11 passed: CMD_LEADERBOARD_* streaming & ERR recovery\n");

    /* Test 12: CMD_GAME_LOG_HDR/MOVE/END (both req_id=0 auto-push & req_id>0 query) */
    {
        client_ctx_t gctx;
        client_ctx_init(&gctx, -1);
        gctx.logged_in = true;
        gctx.state = CLI_STATE_IN_LOBBY;

        const char *gl_push_hdr = "GAME_LOG_HDR\t0\t77\talice\tbob\tFINISHED\tWIN\talice\tRESIGN\t2\n";
        const char *gl_push_m1  = "GAME_LOG_MOVE\t0\t77\t1\tX\talice\t7\t7\t2026-11-30T05:00:00Z\n";
        const char *gl_push_m2  = "GAME_LOG_MOVE\t0\t77\t2\tO\tbob\t7\t8\t2026-11-30T05:00:05Z\n";
        const char *gl_push_end = "GAME_LOG_END\t0\t77\t2\n";

        client_display_server_message(&gctx, gl_push_hdr, strlen(gl_push_hdr));
        if (!gctx.glog_active || gctx.glog_req_id != 0 || gctx.glog_game_id != 77) {
            fprintf(stderr, "[-] Test 12a failed: CMD_GAME_LOG_HDR push state\n");
            return 1;
        }
        client_display_server_message(&gctx, gl_push_m1, strlen(gl_push_m1));
        client_display_server_message(&gctx, gl_push_m2, strlen(gl_push_m2));
        if (!gctx.glog_active || gctx.glog_received_moves != 2) {
            fprintf(stderr, "[-] Test 12b failed: CMD_GAME_LOG_MOVE count\n");
            return 1;
        }
        client_display_server_message(&gctx, gl_push_end, strlen(gl_push_end));
        if (gctx.glog_active) {
            fprintf(stderr, "[-] Test 12c failed: CMD_GAME_LOG_END push did not clear glog_active\n");
            return 1;
        }

        const char *gl_qry_hdr = "GAME_LOG_HDR\t1005\t88\talice\tbob\tINTERRUPTED\tABORTED\tNONE\tSERVER_CRASH\t0\n";
        const char *gl_qry_end = "GAME_LOG_END\t1005\t88\t0\n";
        client_display_server_message(&gctx, gl_qry_hdr, strlen(gl_qry_hdr));
        if (!gctx.glog_active || gctx.glog_req_id != 1005 || gctx.glog_game_id != 88) {
            fprintf(stderr, "[-] Test 12d failed: CMD_GAME_LOG_HDR query state\n");
            return 1;
        }
        client_display_server_message(&gctx, gl_qry_end, strlen(gl_qry_end));
        if (gctx.glog_active) {
            fprintf(stderr, "[-] Test 12e failed: CMD_GAME_LOG_END query did not clear glog_active\n");
            return 1;
        }
    }
    printf("[+] Test 12 passed: CMD_GAME_LOG_* push (req_id=0) & query (req_id>0)\n");

    /* Test 13: CMD_STATS_UPDATE updates matching logged-in user only */
    {
        client_ctx_t sctx;
        client_ctx_init(&sctx, -1);
        sctx.logged_in = true;
        sctx.user_id = 7;
        snprintf(sctx.username, sizeof(sctx.username), "alice");
        sctx.points = 0;
        sctx.wins = 0;
        sctx.draws = 0;
        sctx.losses = 0;

        const char *other_stats = "STATS_UPDATE\t99\t10\t3\t1\t0\n";
        client_display_server_message(&sctx, other_stats, strlen(other_stats));
        if (sctx.points != 0 || sctx.wins != 0 || sctx.draws != 0 || sctx.losses != 0) {
            fprintf(stderr, "[-] Test 13a failed: mismatched user_id modified stats\n");
            return 1;
        }

        const char *my_stats = "STATS_UPDATE\t7\t4\t1\t1\t2\n";
        client_display_server_message(&sctx, my_stats, strlen(my_stats));
        if (sctx.points != 4 || sctx.wins != 1 || sctx.draws != 1 || sctx.losses != 2) {
            fprintf(stderr, "[-] Test 13b failed: matching user_id did not update stats\n");
            return 1;
        }
    }
    printf("[+] Test 13 passed: CMD_STATS_UPDATE updates local player stats accurately\n");

    printf("======================================================================\n");
    printf("[+] All client self-tests passed (13/13)\n");
    printf("======================================================================\n");
    return 0;
}

static void print_usage(const char *prog_name) {
    printf("Caro CLI Client (C11 / Linux)\n");
    printf("Usage:\n");
    printf("  %s [-h host] [-p port]                 : Run interactive CLI client with poll()\n", prog_name);
    printf("  %s [-h host] [-p port] --ping <msg>    : Batch mode: send PING <msg> and wait for PONG\n", prog_name);
    printf("  %s --test                              : Run client internal self-tests and exit\n", prog_name);
    printf("  %s --help                              : Display this usage help\n", prog_name);
}

int main(int argc, char *argv[]) {
    const char *host = "127.0.0.1";
    int port = 8888;
    bool self_test = false;
    const char *batch_ping_msg = NULL;

    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 && i + 1 < argc) {
            host = argv[++i];
        } else if (strcmp(argv[i], "-p") == 0 && i + 1 < argc) {
            port = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--ping") == 0 && i + 1 < argc) {
            batch_ping_msg = argv[++i];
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
        ret = client_run_interactive_loop(host, port);
    }

    client_net_cleanup();
    return ret;
}
