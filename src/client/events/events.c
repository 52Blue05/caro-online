/* Phân loại phản hồi của server và cập nhật tài khoản, lời mời, danh sách online. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

/* So sánh hai chuỗi không phân biệt chữ hoa và chữ thường. */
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

/* Giải thích mã lỗi của máy chủ trên giao diện đang dùng. */
static void client_display_error(client_ctx_t *ctx, int code, const char *err_msg) {
    if (ctx->ui) {
        const char *message = err_msg;
        switch (code) {
            case 201: message = strstr(err_msg, "locked") ? "Thử lại sau 30 giây." : "Sai tài khoản hoặc mật khẩu."; break;
            case 202: message = "Tên đã tồn tại. Hãy đăng nhập hoặc đổi tên."; break;
            case 203: message = "Tài khoản đã đăng nhập ở nơi khác."; break;
            case 300: message = "Người chơi không còn trực tuyến."; break;
            case 301: message = strstr(err_msg, "declined") ? "Đối thủ đã từ chối." : "Đối thủ đang bận hoặc đã thoát."; break;
            case 302: case 303: message = "Lời mời đã hết hiệu lực."; break;
            case 400: message = strstr(err_msg, "disconnected") ? "Đối thủ mất kết nối. Chờ kết quả…" : "Bạn không ở trong ván này."; break;
            case 401: message = "Chưa đến lượt bạn."; break;
            case 402: message = "Ô không hợp lệ."; break;
            case 404: message = "Không tìm thấy ván."; break;
            case 501: message = "Lỗi lưu dữ liệu. Vui lòng thử lại."; break;
        }
        client_notice(ctx, "%s", message);
        return;
    }
    const char *advice = "";
    switch (code) {
        case 100: advice = "Communication framing error. Please retry."; break;
        case 101: advice = "Unknown command. Type 'help' to see available commands."; break;
        case 102: advice = "Invalid parameter. Please check coordinates or command syntax."; break;
        case 200: advice = "You must log in first! Use 'login <user> <pass>'."; break;
        case 201: advice = "Authentication failed: invalid username or password."; break;
        case 202: advice = "Username already exists. Please choose another username."; break;
        case 203: advice = "Account is already active on another connection."; break;
        case 300: advice = "Target user not found. Type 'online' to see available players."; break;
        case 301: advice = "Player is busy (already in match or handling another invite)."; break;
        case 302: advice = "Challenge expired (30-second response timeout)."; break;
        case 303: advice = "Invalid challenge invitation ID."; break;
        case 400: advice = "You are not currently in this match."; break;
        case 401: advice = "Not your turn! Please wait for your opponent to move."; break;
        case 402: advice = "Illegal move: cell occupied or coordinates out of bounds [0..14]."; break;
        case 403: advice = "Sequence number mismatch; synchronizing state..."; break;
        case 404: advice = "Match not found or already concluded."; break;
        case 500: advice = "Internal server error. Please try again."; break;
        case 501: advice = "Database operation error."; break;
        default:  advice = ""; break;
    }

    printf("\n[-] SERVER ERROR %d: %s\n", code, (err_msg && *err_msg) ? err_msg : "Error");
    if (advice[0] != '\0') {
        printf("    -> %s\n", advice);
    }
    fflush(stdout);
}

/* In tên và trạng thái của người đang trực tuyến trên CLI. */
static void client_display_online_list(const protocol_msg_t *msg) {
    int count = 0;
    if (msg->token_count > 2) {
        count = atoi(msg->tokens[2]);
    }
    printf("\n======================================================\n");
    printf("              ONLINE USERS (Total: %d)                \n", count);
    printf("======================================================\n");
    printf("  %-24s | %-15s\n", "Username", "Status");
    printf("------------------------------------------------------\n");

    if (msg->token_count <= 3 || count == 0) {
        printf("  (No other users online)\n");
    } else {
        for (int i = 3; i < msg->token_count; ++i) {
            char entry[64];
            strncpy(entry, msg->tokens[i], sizeof(entry) - 1);
            entry[sizeof(entry) - 1] = '\0';

            char *colon = strchr(entry, ':');
            if (colon) {
                *colon = '\0';
                const char *uname = entry;
                const char *st = colon + 1;
                printf("  %-24s | %-15s\n", uname, st);
            } else {
                printf("  %-24s |\n", entry);
            }
        }
    }
    printf("======================================================\n\n");
    fflush(stdout);
}

/* Phân tích phản hồi máy chủ và cập nhật trạng thái máy khách. */
void client_display_server_message(client_ctx_t *ctx, const char *payload, size_t len) {
    protocol_msg_t msg;
    int parse_res = protocol_parse_msg(payload, len, &msg);
    if (parse_res != PROTO_OK) {
        if (!ctx->ui) printf("\n[SERVER RAW] %.*s\n", (int)len, payload);
        return;
    }

#ifdef CARO_TUI
    if (ctx->ui) {
        if (msg.cmd == CMD_GAME_START) ctx->clock = (client_clock_t){0};
        if (msg.cmd == CMD_CLOCK && ctx->state == CLI_STATE_IN_GAME &&
            msg.game_id == ctx->current_game_id)
            client_clock_sync(&ctx->clock, &msg);
        tui_event(ctx, &msg);
    }
#endif
    switch (msg.cmd) {
        case CMD_CLOCK:
            if (!ctx->ui && msg.game_id == ctx->current_game_id && msg.data.clock.active != '-')
                printf("[CLOCK] X: %us | O: %us | turn: %c\n", (msg.data.clock.x_ms + 999) / 1000,
                       (msg.data.clock.o_ms + 999) / 1000, msg.data.clock.active);
            break;
        case CMD_PONG: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            client_notice(ctx, "\n[SERVER] PONG: %s\n", echo_str);
            break;
        }

        case CMD_ERR: {
            int code = 0;
            const char *err_text = "";
            if (msg.token_count >= 4) {
                code = atoi(msg.tokens[2]);
                err_text = msg.tokens[3];
            } else if (msg.token_count == 3) {
                code = atoi(msg.tokens[1]);
                err_text = msg.tokens[2];
            } else if (msg.token_count == 2) {
                code = atoi(msg.tokens[1]);
            }

            client_display_error(ctx, code, err_text);
            if (ctx->move_pending && (!msg.request_id || msg.request_id == ctx->current_game_id))
                ctx->move_pending = false;

            /* Reset invite state on invite error / timeout / server DB error */
            if (ctx->state == CLI_STATE_IN_INVITE &&
                (code == ERR_DATABASE || code == ERR_INTERNAL_SERVER ||
                 !ctx->pending_invite_id || !msg.request_id || msg.request_id == ctx->pending_invite_id)) {
                if (code == ERR_INVITE_EXPIRED || code == ERR_INVITE_INVALID ||
                    code == ERR_USER_BUSY || code == ERR_USER_NOT_FOUND ||
                    code == ERR_DATABASE || code == ERR_INTERNAL_SERVER) {
                    ctx->state = ctx->logged_in ? CLI_STATE_IN_LOBBY : CLI_STATE_UNAUTHENTICATED;
                    ctx->pending_invite_id = 0;
                    ctx->pending_user[0] = '\0';
                }
            }
            if (ctx->last_pending_cmd != CMD_UNKNOWN) {
                ctx->last_pending_cmd = CMD_UNKNOWN;
            }
            if (ctx->lb_active && (msg.request_id == 0 || msg.request_id == ctx->lb_req_id)) {
                ctx->lb_active = false;
            }
            if (ctx->glog_active && (msg.request_id == 0 || msg.request_id == ctx->glog_req_id)) {
                ctx->glog_active = false;
            }
            fflush(stdout);
            break;
        }

        case CMD_OK: {
            const char *req_id_str = (msg.token_count > 1) ? msg.tokens[1] : "0";
            uint32_t req_id = (uint32_t)strtoul(req_id_str, NULL, 10);

            /* 1. Login OK: OK\t<req_id>\t<user_id>\t<points>\t<wins>\t<draws>\t<losses>\n */
            if (ctx->last_pending_cmd == CMD_LOGIN && msg.token_count >= 6) {
                ctx->logged_in = true;
                ctx->state = CLI_STATE_IN_LOBBY;
                ctx->user_id = (uint32_t)strtoul(msg.tokens[2], NULL, 10);
                if (ctx->pending_username[0] != '\0') {
                    memcpy(ctx->username, ctx->pending_username, sizeof(ctx->username));
                    ctx->username[sizeof(ctx->username) - 1] = '\0';
                    ctx->pending_username[0] = '\0';
                }
                ctx->points = atoi(msg.tokens[3]);
                ctx->wins = atoi(msg.tokens[4]);
                ctx->draws = atoi(msg.tokens[5]);
                ctx->losses = (msg.token_count > 6) ? atoi(msg.tokens[6]) : 0;
                ctx->last_pending_cmd = CMD_UNKNOWN;
                if (ctx->ui) break;

                printf("\n======================================================================\n");
                printf("  [+] LOGIN SUCCESSFUL! Welcome, %s (UID: %u)\n", ctx->username, ctx->user_id);
                printf("  [STATS] Points: %d | Wins: %d | Draws: %d | Losses: %d\n",
                       ctx->points, ctx->wins, ctx->draws, ctx->losses);
                printf("  Type 'online' to view players, or 'challenge <user>' to play Caro!\n");
                printf("======================================================================\n\n");
            }
            /* 2. Register OK: OK\t<req_id>\t<user_id>\t<username>\n */
            else if (ctx->last_pending_cmd == CMD_REGISTER && msg.token_count >= 4) {
                uint32_t uid = (uint32_t)strtoul(msg.tokens[2], NULL, 10);
                const char *uname = msg.tokens[3];
                ctx->last_pending_cmd = CMD_UNKNOWN;
                if (ctx->ui) {
                    client_notice(ctx, "Đã tạo tài khoản. Chọn Đăng nhập để vào sảnh.");
                    break;
                }

                printf("\n======================================================================\n");
                printf("  [+] REGISTRATION SUCCESSFUL!\n");
                printf("  Account '%s' created with User ID #%u.\n", uname, uid);
                printf("  You can now log in using: login %s <password>\n", uname);
                printf("======================================================================\n\n");
            }
            /* 3. Challenge OK (sent to challenger upon dispatching invite) */
            else if (ctx->last_pending_cmd == CMD_CHALLENGE) {
                ctx->state = CLI_STATE_IN_INVITE;
                ctx->last_pending_cmd = CMD_UNKNOWN;
                if (ctx->ui) break;

                printf("\n[*] Challenge invitation dispatched to '%s'. Waiting for response (30s timeout)...\n",
                       ctx->pending_user);
            }
            /* 4. Generic OK */
            else {
                if (!ctx->ui) printf("\n[SERVER] OK (request_id=%u)\n", req_id);
            }
            break;
        }

        case CMD_CHALLENGE_END:
            if (ctx->state == CLI_STATE_IN_INVITE && ctx->pending_invite_id == msg.request_id) {
                ctx->pending_invite_id = 0;
                ctx->pending_user[0] = '\0';
                ctx->state = CLI_STATE_IN_LOBBY;
                bool expired = !strcmp(msg.tokens[2], "EXPIRED");
                if (ctx->ui) client_notice(ctx, "%s", expired ? "Lời mời đã hết hạn." : "Người mời đã thoát.");
                else printf("\n[*] Invitation %s. Back in lobby.\n", expired ? "expired" : "cancelled");
            }
            break;

        case CMD_CHALLENGE_REQ: {
            if (msg.token_count >= 4) {
                uint32_t inv_id = (uint32_t)strtoul(msg.tokens[1], NULL, 10);
                const char *challenger_uid = msg.tokens[2];
                const char *challenger_name = msg.tokens[3];

                ctx->pending_invite_id = inv_id;
                strncpy(ctx->pending_user, challenger_name, sizeof(ctx->pending_user) - 1);
                ctx->pending_user[sizeof(ctx->pending_user) - 1] = '\0';
                if (ctx->state != CLI_STATE_IN_GAME) {
                    ctx->state = CLI_STATE_IN_INVITE;
                }
                if (ctx->ui) break;

                printf("\n======================================================================\n");
                printf("  [!] INCOMING CHALLENGE: Player '%s' (UID #%s) has challenged you!\n",
                       challenger_name, challenger_uid);
                printf("      Invite ID: %u (Expires in 30 seconds)\n", inv_id);
                printf("      -> Type 'accept' (or 'accept %u') to accept and play\n", inv_id);
                printf("      -> Type 'decline' (or 'decline %u') to decline\n", inv_id);
                printf("======================================================================\n\n");
            }
            break;
        }

        case CMD_GAME_START:
        case CMD_MOVE_ACK:
        case CMD_MOVE_BROADCAST:
        case CMD_OFFER_DRAW:
        case CMD_DRAW_RESP:
        case CMD_GAME_OVER:
            client_match_event(ctx, &msg);
            break;
        case CMD_ONLINE_LIST: {
            if (!ctx->ui) client_display_online_list(&msg);
            break;
        }

        case CMD_LEADERBOARD_HDR:
        case CMD_LEADERBOARD_ROW:
        case CMD_LEADERBOARD_END:
        case CMD_GAME_LOG_HDR:
        case CMD_GAME_LOG_MOVE:
        case CMD_GAME_LOG_END:
        case CMD_STATS_UPDATE:
            if (!ctx->ui || msg.cmd == CMD_STATS_UPDATE) client_query_event(ctx, &msg);
            break;
        default: {
            if (!ctx->ui) printf("\n[SERVER] %s\n", msg.raw_payload);
            break;
        }
    }
    fflush(stdout);
}
