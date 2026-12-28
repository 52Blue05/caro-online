/* Tách thông điệp đã giải mã theo lệnh. MOVE chuyển thẳng sang match_move.c. */
#include "server_internal.h"
#include <string.h>
#include <strings.h>
#include <stdlib.h>

/* Kiểm tra thông tin đăng ký hoặc đăng nhập trước khi chuyển sang SQLite. */
static int account_request(server_t *srv, int idx, const protocol_msg_t *msg) {
    const char *username = msg->tokens[2];
    const char *password = msg->tokens[3];
    db_request_t req = {
        .type = msg->cmd == CMD_LOGIN ? DB_REQ_LOGIN : DB_REQ_REGISTER,
        .req_id = msg->request_id, .client_idx = idx, .generation = srv->clients[idx].generation
    };
    if (!*username || strlen(username) >= sizeof(req.username) ||
        !*password || strlen(password) >= sizeof(req.password)) {
        return server_send_err_ref(srv, idx, msg->request_id, ERR_INVALID_PARAM,
                                   "Username or password length invalid");
    }
    if (msg->cmd == CMD_LOGIN) {
        time_t now = time(NULL);
        auth_throttle_entry_t *th = server_get_throttle_entry(srv, username);
        if (th && th->lockout_until > now) {
            return server_send_err_ref(srv, idx, msg->request_id, ERR_AUTH_FAILED,
                                       "Account locked out: 5 consecutive failed attempts. Try again in 30s");
        }
        if (th && th->lockout_until > 0 && th->lockout_until <= now) {
            th->failed_attempts = 0;
            th->lockout_until = 0;
        }
    }
    memcpy(req.username, username, strlen(username) + 1);
    memcpy(req.password, password, strlen(password) + 1);
    return server_queue_db_request(srv, &req);
}

/* Mỗi ván chỉ có một đề nghị hòa. Ghi nhận bên đề nghị trước khi chờ trả lời. */
static int handle_draw(server_t *srv, game_slot_t *slot, int idx, const protocol_msg_t *msg) {
    uint32_t gid = slot->game.game_id;
    bool is_x = idx == slot->player_x_idx;
    int opponent = is_x ? slot->player_o_idx : slot->player_x_idx;
    caro_cell_t me = is_x ? CELL_X : CELL_O;
    caro_cell_t other = is_x ? CELL_O : CELL_X;
    bool offer = msg->cmd == CMD_OFFER_DRAW;
    char payload[64];

    if (msg->game_id != gid || msg->token_count != (offer ? 2 : 3))
        return server_send_err_ref(srv, idx, gid, ERR_INVALID_PARAM, "Invalid draw request");
    if (offer) {
        if (slot->draw_offered_by != CELL_EMPTY)
            return server_send_err_ref(srv, idx, gid, ERR_INVALID_PARAM, "Draw offer already pending");
        slot->draw_offered_by = me;
        snprintf(payload, sizeof(payload), "OFFER_DRAW\t%u\n", gid);
    } else {
        if (slot->draw_offered_by != other)
            return server_send_err_ref(srv, idx, gid, ERR_INVALID_PARAM, "No draw offer from opponent");
        const char *answer = msg->tokens[2];
        if (!strcmp(answer, "1") || !strcasecmp(answer, "ACCEPT")) {
            /* Không quyết toán hòa khi nước vừa đi còn có thể kết thúc ván. */
            if (slot->pending_move)
                return server_send_err_ref(srv, idx, gid, ERR_DATABASE, "Move pending; try again");
            return game_manager_conclude(srv, gid, "DRAW", "MUTUAL_AGREEMENT", -1, -1, true);
        }
        if (strcmp(answer, "0") && strcasecmp(answer, "DECLINE"))
            return server_send_err_ref(srv, idx, gid, ERR_INVALID_PARAM, "Invalid draw response");
        slot->draw_offered_by = CELL_EMPTY;
        snprintf(payload, sizeof(payload), "DRAW_RESP\t%u\t0\n", gid);
    }
    uint32_t generation = is_x ? slot->player_o_gen : slot->player_x_gen;
    if (!server_client_alive(srv, opponent, generation)) return 0;
    return server_send_payload_str(srv, opponent, payload);
}

/* Xử lý đầu hàng, đề nghị hòa và trả lời đề nghị hòa. */
static int match_control(server_t *srv, int idx, const protocol_msg_t *msg) {
    client_conn_t *c = &srv->clients[idx];
    if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
        return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
    }
    uint32_t gid = (msg->game_id > 0) ? msg->game_id : c->current_game_id;
    if (gid != c->current_game_id) {
        return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
    }

    game_slot_t *slot = server_find_game(srv, gid);
    if (slot && slot->pending_disconnect_idx >= 0)
        return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Opponent disconnected, awaiting result");

    if (clock_expired(srv, slot, server_current_time_ms())) return 0;

    if (msg->cmd == CMD_RESIGN) {
        if (!slot || slot->pending_create || slot->settled) {
            return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active or already concluded");
        }
        if (slot->pending_settle) {
            return server_send_err_ref(srv, idx, gid, ERR_DATABASE, "Match operation pending DB commit");
        }
        if (slot->pending_move) {
            slot->pending_resign_idx = idx;
            return 0;
        }

        int winner_idx = (idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
        return game_manager_conclude(srv, gid, "RESIGN", "RESIGNATION", winner_idx, idx, false);

    }

    if (!slot || slot->pending_create || slot->settled || slot->pending_settle)
        return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active");

    return handle_draw(srv, slot, idx, msg);
}

/* Phân tích thông điệp nhận được và gọi hàm xử lý lệnh tương ứng. */
int server_handle_client_payload(server_t *srv, int idx, const char *payload, size_t len) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !payload) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    protocol_msg_t msg;
    int parse_res = protocol_parse_msg(payload, len, &msg);
    if (parse_res != PROTO_OK) {
        /* Kiểm tra xem đây có phải là lệnh MOVE không hợp lệ không (ví dụ tọa độ vượt quá 14) */
        char temp_tokens[PROTO_MAX_TOKENS][PROTO_MAX_TOKEN_LEN];
        int tok_count = 0;
        if (protocol_tokenize(payload, len, temp_tokens, &tok_count) == PROTO_OK && tok_count >= 2) {
            if (strcmp(temp_tokens[0], "MOVE") == 0) {
                uint32_t gid = (uint32_t)strtoul(temp_tokens[1], NULL, 10);
                return server_send_err_ref(srv, idx, gid, ERR_INVALID_PARAM, "Invalid move parameters");
            }
            if (strcmp(temp_tokens[0], "GET_LEADERBOARD") == 0 || strcmp(temp_tokens[0], "GET_GAME_LOG") == 0) {
                uint32_t rid = (uint32_t)strtoul(temp_tokens[1], NULL, 10);
                return server_send_err_ref(srv, idx, rid, ERR_INVALID_PARAM, "Invalid query parameters");
            }
        }
        fprintf(stderr, "[-] Invalid message syntax from client %d\n", idx);
        int err_code = (parse_res == PROTO_ERR_INVALID_PARAM) ? ERR_INVALID_PARAM : ERR_BAD_FRAME;
        return server_send_err(srv, idx, err_code, "Invalid protocol format");
    }

    switch (msg.cmd) {
        case CMD_PING: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            char pong_payload[PROTO_MAX_PAYLOAD_SIZE];
            protocol_create_pong(echo_str, pong_payload, sizeof(pong_payload));
            printf("[*] Client [%d] PING received (echo='%s') -> queueing PONG\n", idx, echo_str);
            return server_send_payload_str(srv, idx, pong_payload);
        }

        case CMD_PONG: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            printf("[*] Client [%d] PONG received (echo='%s')\n", idx, echo_str);
            return 0;
        }

        case CMD_GET_ONLINE:
            return server_send_online_list(srv, idx, msg.request_id);
        case CMD_REGISTER:
        case CMD_LOGIN:
            return account_request(srv, idx, &msg);

        case CMD_CHALLENGE: {
            if (msg.token_count < 3) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM, "Invalid parameters for CHALLENGE");
            }
            return challenge_create(srv, idx, msg.tokens[2], msg.request_id);
        }

        case CMD_CHALLENGE_RESP: {
            if (msg.token_count < 3) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM, "Invalid parameters for CHALLENGE_RESP");
            }
            uint32_t invite_id = msg.request_id;
            bool accept = false;
            if (strcmp(msg.tokens[2], "1") == 0 || strcasecmp(msg.tokens[2], "ACCEPT") == 0) {
                accept = true;
            } else if (strcmp(msg.tokens[2], "0") == 0 || strcasecmp(msg.tokens[2], "DECLINE") == 0) {
                accept = false;
            } else {
                return server_send_err_ref(srv, idx, invite_id, ERR_INVALID_PARAM, "Invalid accept token (must be 0 or 1)");
            }
            return challenge_respond(srv, idx, invite_id, accept);
        }

        case CMD_MOVE: {
            return game_manager_handle_move(srv, idx, msg.game_id, msg.seq, msg.move_row, msg.move_col);
        }

        case CMD_RESIGN:
        case CMD_OFFER_DRAW:
        case CMD_DRAW_RESP:
            return match_control(srv, idx, &msg);

        case CMD_GET_LEADERBOARD:
        case CMD_GET_GAME_LOG: {
            if (!c->user_id || c->state < STATE_IN_LOBBY)
                return server_send_err_ref(srv, idx, msg.request_id, ERR_UNAUTHORIZED,
                                           "Authentication required");
            db_request_t req = {
                .req_id = msg.request_id, .client_idx = idx, .generation = c->generation
            };
            if (msg.cmd == CMD_GET_LEADERBOARD) {
                req.type = DB_REQ_GET_LEADERBOARD;
                req.limit = msg.data.get_leaderboard.limit;
                req.offset = msg.data.get_leaderboard.offset;
            } else {
                req.type = DB_REQ_GET_GAME_LOG;
                req.game_id = msg.game_id;
            }
            return server_queue_db_request(srv, &req);
        }

        case CMD_ERR: {
            const char *code_str = (msg.token_count > 1) ? msg.tokens[1] : "0";
            const char *err_text = (msg.token_count > 2) ? msg.tokens[2] : "";
            fprintf(stderr, "[-] Client [%d] reported ERR %s: %s\n", idx, code_str, err_text);
            return 0;
        }

        default: {
            printf("[*] Client [%d] sent unhandled cmd '%s'\n", idx, msg.cmd_str);
            return server_send_err_ref(srv, idx, msg.request_id, ERR_UNKNOWN_CMD, "Command not implemented");
        }
    }
}
