/* Kiểm tra tham số truy vấn trước khi gửi GET_LEADERBOARD hoặc GET_GAME_LOG. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include "net.h"
#include <ctype.h>

static int next_number(const char **args, uint32_t *value) {
    const char *p = *args;
    while (isspace((unsigned char)*p)) p++;
    if (!*p) return 0;
    const char *start = p;
    while (*p && !isspace((unsigned char)*p)) p++;
    size_t n = (size_t)(p - start);
    char token[64];
    if (n >= sizeof(token)) return -1;
    memcpy(token, start, n);
    token[n] = '\0';
    *args = p;
    return protocol_parse_uint32(token, value) ? 1 : -1;
}

int client_parse_rank_args(const char *args, uint32_t *limit, uint32_t *offset,
                           char *err, size_t size) {
    if (!limit || !offset) return -1;
    *limit = 10;
    *offset = 0;
    if (err && size) *err = '\0';
    if (!args) return 0;
    uint32_t extra;
    const char *reason;
    if (next_number(&args, limit) < 0) reason = "Invalid limit";
    else if (next_number(&args, offset) < 0) reason = "Invalid offset";
    else if (next_number(&args, &extra) != 0) reason = "Too many arguments";
    else return 0;
    if (err && size) snprintf(err, size, "%s. Usage: rank [limit] [offset]", reason);
    return -1;
}

int client_parse_log_args(const char *args, uint32_t *id, char *err, size_t size) {
    if (!id) return -1;
    *id = 0;
    if (err && size) *err = '\0';
    int status = args ? next_number(&args, id) : 0;
    uint32_t extra;
    const char *reason;
    if (!status) reason = "Missing game_id";
    else if (status < 0 || !*id) reason = "Invalid game_id";
    else if (next_number(&args, &extra) != 0) reason = "Too many arguments";
    else return 0;
    if (err && size) snprintf(err, size, "%s. Usage: log <game_id>", reason);
    return -1;
}

int client_query(client_ctx_t *ctx, const char *args, bool ranking) {
    if (!ctx->logged_in) {
        client_notice(ctx, "[!] Please log in first: 'login <username> <password>'.\n");
        fflush(stdout);
        return 0;
    }
    if (ranking) {
        uint32_t limit = 10;
        uint32_t offset = 0;
        char err_buf[256];
        if (client_parse_rank_args(args, &limit, &offset, err_buf, sizeof(err_buf)) < 0) {
            client_notice(ctx, "[!] %s\n", err_buf);
            fflush(stdout);
            return 0;
        }
        uint32_t req_id = ++ctx->req_id_counter;
        char payload[128];
        snprintf(payload, sizeof(payload), "GET_LEADERBOARD\t%u\t%u\t%u\n",
                 (unsigned int)req_id, (unsigned int)limit, (unsigned int)offset);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            client_notice(ctx, "[*] Requesting leaderboard (limit=%u, offset=%u)...\n",
                   (unsigned int)limit, (unsigned int)offset);
        } else {
            fprintf(stderr, "[-] Failed to request leaderboard.\n");
        }
        fflush(stdout);
        return 0;
    }
    uint32_t gid = 0;
    char err_buf[256];
    if (client_parse_log_args(args, &gid, err_buf, sizeof(err_buf)) < 0) {
        client_notice(ctx, "[!] %s\n", err_buf);
        fflush(stdout);
        return 0;
    }
    uint32_t req_id = ++ctx->req_id_counter;
    char payload[96];
    snprintf(payload, sizeof(payload), "GET_GAME_LOG\t%u\t%u\n",
             (unsigned int)req_id, (unsigned int)gid);
    if (client_send_msg(ctx->sock_fd, payload) == 0) {
        client_notice(ctx, "[*] Requesting game log for Match #%u...\n", (unsigned int)gid);
    } else {
        fprintf(stderr, "[-] Failed to request game log.\n");
    }
    fflush(stdout);
    return 0;
}
