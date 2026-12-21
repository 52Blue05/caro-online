/* Đọc tên lệnh trước khi thử tọa độ rút gọn, để rank và log vẫn chạy trong trận. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include "net.h"
#include <ctype.h>

/* Bỏ khoảng trắng ở đầu và cuối dòng lệnh. */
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

/* Tạo và gửi lệnh đăng ký hoặc đăng nhập. */
static int account(client_ctx_t *ctx, const char *args, bool login) {
    if (ctx->logged_in) {
        client_notice(ctx, "[!] Already logged in as '%s'.%s\n", ctx->username,
               login ? "" : " Please quit to create a new account.");
        return 0;
    }
    char user[64], pass[64];
    if (sscanf(args, "%63s %63s", user, pass) != 2) {
        client_notice(ctx, "[!] Usage: %s <username> <password>\n", login ? "login" : "register");
        return 0;
    }
    uint32_t req_id = ++ctx->req_id_counter;
    ctx->last_pending_cmd = login ? CMD_LOGIN : CMD_REGISTER;
    snprintf(ctx->pending_username, sizeof(ctx->pending_username), "%.31s", user);
    char payload[160];
    snprintf(payload, sizeof(payload), "%s\t%u\t%s\t%s\n",
             protocol_cmd_to_str(ctx->last_pending_cmd), req_id, user, pass);
    if (client_send_msg(ctx->sock_fd, payload) == 0) {
        if (ctx->ui) client_notice(ctx, login ? "Đang đăng nhập…" : "Đang tạo tài khoản…");
        else printf(login ? "[*] Logging in as '%s'...\n" : "[*] Registering account '%s'...\n", user);
    } else {
        ctx->last_pending_cmd = CMD_UNKNOWN;
        client_notice(ctx, login ? "[-] Failed to send login request.\n" : "[-] Failed to send registration request.\n");
    }
    return 0;
}

/* Kiểm tra trạng thái rồi gửi lời mời tới người chơi đã chọn. */
static int challenge(client_ctx_t *ctx, const char *args) {
    if (!ctx->logged_in) {
        client_notice(ctx, "[!] Please log in first: 'login <username> <password>'.\n");
        return 0;
    }
    if (ctx->state == CLI_STATE_IN_GAME) {
        client_notice(ctx, "[!] Cannot challenge while in an active match! Finish or resign first.\n");
        return 0;
    }
    if (ctx->state == CLI_STATE_IN_INVITE) {
        client_notice(ctx, "[!] You already have a pending challenge in progress. Please wait.\n");
        return 0;
    }
    char target[64];
    if (sscanf(args, "%63s", target) != 1) {
        client_notice(ctx, "[!] Usage: challenge <username>\n");
        return 0;
    }
    if (strcmp(target, ctx->username) == 0) {
        client_notice(ctx, "[!] You cannot challenge yourself.\n");
        return 0;
    }
    uint32_t req_id = ++ctx->req_id_counter;
    ctx->last_pending_cmd = CMD_CHALLENGE;
    strncpy(ctx->pending_user, target, sizeof(ctx->pending_user) - 1);
    ctx->pending_user[sizeof(ctx->pending_user) - 1] = '\0';

    char payload[128];
    snprintf(payload, sizeof(payload), "CHALLENGE\t%u\t%s\n", req_id, target);
    if (client_send_msg(ctx->sock_fd, payload) == 0) {
        client_notice(ctx, ctx->ui ? "Đang mời %s…" : "[*] Sending challenge to '%s'...\n", target);
    } else {
        ctx->last_pending_cmd = CMD_UNKNOWN;
        client_notice(ctx, "[-] Failed to send challenge.\n");
    }
    return 0;
}

/* Gửi quyết định chấp nhận hoặc từ chối theo mã lời mời. */
static int answer_invite(client_ctx_t *ctx, const char *args, bool accept) {
    if (!ctx->logged_in) {
        client_notice(ctx, "[!] Please log in first.\n");
        return 0;
    }
    uint32_t id = ctx->pending_invite_id;
    if ((*args && !protocol_parse_uint32(args, &id)) || !id) {
        client_notice(ctx, "[!] No pending challenge to %s.\n", accept ? "accept" : "decline");
        return 0;
    }
    char payload[64];
    snprintf(payload, sizeof(payload), "CHALLENGE_RESP\t%u\t%d\n", id, accept);
    if (client_send_msg(ctx->sock_fd, payload) != 0) return 0;
    if (accept) {
        client_notice(ctx, ctx->ui ? "Đã nhận lời mời #%u. Đang tạo ván…" :
                      "[*] Accepting challenge (Invite #%u). Starting match...\n", id);
    } else {
        client_notice(ctx, ctx->ui ? "Đã từ chối lời mời #%u." : "[*] Declined challenge (Invite #%u).\n", id);
        ctx->pending_invite_id = 0;
        ctx->pending_user[0] = '\0';
        if (ctx->state == CLI_STATE_IN_INVITE) ctx->state = CLI_STATE_IN_LOBBY;
    }
    return 0;
}

/* Tách tên lệnh và đối số rồi gọi hàm xử lý tương ứng. */
int client_dispatch_user_input(client_ctx_t *ctx, char *line, bool *out_running) {
    char *cmd = trim_whitespace(line);
    if (!*cmd) return 0;
    size_t n = strcspn(cmd, " \t");
    char verb[32] = {0};
    if (n < sizeof(verb)) memcpy(verb, cmd, n);
    const char *args = cmd + n;
    while (isspace((unsigned char)*args)) args++;

    if (strcmp(cmd, "quit") == 0 || strcmp(cmd, "exit") == 0) {
        if (ctx->state == CLI_STATE_IN_GAME) {
            client_notice(ctx, "[!] Quitting while in match forfeits the game.\n");
        }
        client_notice(ctx, "[*] Disconnecting from server and exiting...\n");
        *out_running = false;
        return 0;
    }

    if (strcmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) {
        client_print_help(ctx);
        return 0;
    }

    if (!strcmp(verb, "ping")) {
        const char *echo = *args ? args : "hello";
        char payload[PROTO_MAX_PAYLOAD_SIZE];
        if (protocol_create_ping(echo, payload, sizeof(payload)) == PROTO_OK &&
            client_send_msg(ctx->sock_fd, payload) == 0)
            client_notice(ctx, "[*] Sent PING: '%s' -> Waiting for PONG...\n", echo);
        else
            client_notice(ctx, "[-] Failed to send PING\n");
        return 0;
    }
    if (!strcmp(verb, "register")) return account(ctx, args, false);
    if (!strcmp(verb, "login")) return account(ctx, args, true);
    if (!strcmp(verb, "challenge")) return challenge(ctx, args);
    if (!strcmp(verb, "accept")) return answer_invite(ctx, args, true);
    if (!strcmp(verb, "decline")) return answer_invite(ctx, args, false);
    if (!strcmp(verb, "rank") || !strcmp(verb, "leaderboard")) return client_query(ctx, args, true);
    if (!strcmp(verb, "log")) return client_query(ctx, args, false);
    if (strcmp(cmd, "online") == 0 || strcmp(cmd, "list") == 0) {
        if (!ctx->logged_in) {
            client_notice(ctx, "[!] Please log in first: 'login <username> <password>'.\n");
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        char payload[64];
        snprintf(payload, sizeof(payload), "GET_ONLINE\t%u\n", req_id);
        if (client_send_msg(ctx->sock_fd, payload) < 0) {
            client_notice(ctx, "[-] Failed to request online list.\n");
        }
        return 0;
    }
    if (!strcmp(verb, "move")) return client_move(ctx, args);
    return client_match_command(ctx, cmd);
}
