#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "server_internal.h"
#include "protocol.h"

int server_send_err(server_t *srv, int idx, int err_code, const char *reason) {
    return server_send_err_ref(srv, idx, 0, err_code, reason);
}

int server_send_err_ref(server_t *srv, int idx, uint32_t ref_id, int err_code, const char *reason) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;

    const char *msg = reason ? reason : protocol_err_str(err_code);
    char err_payload[PROTO_MAX_PAYLOAD_SIZE];
    int written;
    if (ref_id > 0) {
        written = snprintf(err_payload, sizeof(err_payload), "ERR\t%u\t%d\t%s\n", ref_id, err_code, msg);
    } else {
        written = snprintf(err_payload, sizeof(err_payload), "ERR\t%d\t%s\n", err_code, msg);
    }
    if (written < 0 || (size_t)written >= sizeof(err_payload)) return -1;

    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    int pack_res = protocol_pack_frame(err_payload, (size_t)written,
                                       frame_buf, sizeof(frame_buf), &frame_len);
    if (pack_res != PROTO_OK) {
        return -1;
    }

    return server_queue_send(srv, idx, frame_buf, frame_len);
}

int server_send_ok(server_t *srv, int idx, uint32_t req_id, const char *extra_data) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;

    char ok_payload[PROTO_MAX_PAYLOAD_SIZE];
    int written;
    if (extra_data && *extra_data) {
        written = snprintf(ok_payload, sizeof(ok_payload), "OK\t%u\t%s\n", req_id, extra_data);
    } else {
        written = snprintf(ok_payload, sizeof(ok_payload), "OK\t%u\n", req_id);
    }
    if (written < 0 || (size_t)written >= sizeof(ok_payload)) return -1;

    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    int pack_res = protocol_pack_frame(ok_payload, (size_t)written,
                                       frame_buf, sizeof(frame_buf), &frame_len);
    if (pack_res != PROTO_OK) {
        return -1;
    }

    return server_queue_send(srv, idx, frame_buf, frame_len);
}

int server_handle_client_payload(server_t *srv, int idx, const char *payload, size_t len) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !payload) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    protocol_msg_t msg;
    int parse_res = protocol_parse_msg(payload, len, &msg);
    if (parse_res != PROTO_OK) {
        /* Check if this was an invalid MOVE command (e.g. coordinates out of bounds >14) */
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
        fprintf(stderr, "[-] Invalid message syntax from client %d: %s\n", idx, payload);
        int err_code = (parse_res == PROTO_ERR_INVALID_PARAM) ? ERR_INVALID_PARAM : ERR_BAD_FRAME;
        return server_send_err(srv, idx, err_code, "Invalid protocol format");
    }

    switch (msg.cmd) {
        case CMD_PING: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            char pong_payload[PROTO_MAX_PAYLOAD_SIZE];
            protocol_create_pong(echo_str, pong_payload, sizeof(pong_payload));

            uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
            size_t frame_len = 0;
            protocol_pack_frame(pong_payload, strlen(pong_payload),
                                frame_buf, sizeof(frame_buf), &frame_len);

            printf("[*] Client [%d] PING received (echo='%s') -> queueing PONG\n", idx, echo_str);
            return server_queue_send(srv, idx, frame_buf, frame_len);
        }

        case CMD_PONG: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            printf("[*] Client [%d] PONG received (echo='%s')\n", idx, echo_str);
            return 0;
        }

        case CMD_GET_ONLINE: {
            uint32_t req_id = (msg.token_count > 1) ? msg.request_id : 0;
            char list_payload[PROTO_MAX_PAYLOAD_SIZE];
            int count = 0;
            for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
                if (srv->clients[i].fd >= 0) count++;
            }
            int offset = snprintf(list_payload, sizeof(list_payload), "ONLINE_LIST\t%u\t%d", req_id, count);
            for (int i = 0; i < SERVER_MAX_CLIENTS && offset < (int)(sizeof(list_payload) - 64); ++i) {
                if (srv->clients[i].fd >= 0) {
                    const char *st_str = (srv->clients[i].state == STATE_IN_GAME) ? "IN_GAME" :
                                         (srv->clients[i].state == STATE_IN_INVITE) ? "BUSY" :
                                         (srv->clients[i].state == STATE_IN_LOBBY) ? "LOBBY" : "IDLE";
                    offset += snprintf(list_payload + offset, sizeof(list_payload) - (size_t)offset,
                                       "\t%s:%s", srv->clients[i].username, st_str);
                }
            }
            if (offset < (int)(sizeof(list_payload) - 1)) {
                list_payload[offset++] = '\n';
                list_payload[offset] = '\0';
            }
            uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
            size_t frame_len = 0;
            if (protocol_pack_frame(list_payload, (size_t)offset, frame_buf, sizeof(frame_buf), &frame_len) == PROTO_OK) {
                server_queue_send(srv, idx, frame_buf, frame_len);
            }
            return 0;
        }

        case CMD_REGISTER: {
            if (msg.token_count < 4) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Invalid parameters for REGISTER");
            }
            const char *username = msg.tokens[2];
            const char *password = msg.tokens[3];
            if (strlen(username) == 0 || strlen(username) >= 32 ||
                strlen(password) == 0 || strlen(password) >= 64) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Username or password length invalid");
            }

            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_REGISTER;
            snprintf(req.username, sizeof(req.username), "%s", username);
            snprintf(req.password, sizeof(req.password), "%s", password);

            return server_queue_db_request(srv, &req);
        }

        case CMD_LOGIN: {
            if (msg.token_count < 4) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Invalid parameters for LOGIN");
            }
            const char *username = msg.tokens[2];
            const char *password = msg.tokens[3];
            if (strlen(username) == 0 || strlen(username) >= 32 ||
                strlen(password) == 0 || strlen(password) >= 64) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Username or password length invalid");
            }

            /* Brute-force throttling check */
            time_t now = time(NULL);
            auth_throttle_entry_t *th = server_get_throttle_entry(srv, username);
            if (th && th->lockout_until > now) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_AUTH_FAILED,
                                           "Account locked out: 5 consecutive failed attempts. Try again in 30s");
            }
            if (th && th->lockout_until > 0 && th->lockout_until <= now) {
                th->failed_attempts = 0;
                th->lockout_until = 0;
            }

            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_LOGIN;
            snprintf(req.username, sizeof(req.username), "%s", username);
            snprintf(req.password, sizeof(req.password), "%s", password);

            return server_queue_db_request(srv, &req);
        }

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

        case CMD_RESIGN: {
            if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
                return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
            }
            uint32_t gid = (msg.game_id > 0) ? msg.game_id : c->current_game_id;
            if (gid != c->current_game_id) {
                return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
            }

            game_slot_t *slot = server_find_game(srv, gid);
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

        case CMD_OFFER_DRAW: {
            if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
                return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
            }
            uint32_t gid = (msg.game_id > 0) ? msg.game_id : c->current_game_id;
            if (gid != c->current_game_id) {
                return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
            }

            game_slot_t *slot = server_find_game(srv, gid);
            if (!slot || slot->pending_create || slot->settled || slot->pending_settle) {
                return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active");
            }

            bool is_x = (idx == slot->player_x_idx);
            slot->draw_offered_by = is_x ? CELL_X : CELL_O;

            int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
            if (opp_idx >= 0 && opp_idx < SERVER_MAX_CLIENTS && srv->clients[opp_idx].fd >= 0) {
                char notify[64];
                snprintf(notify, sizeof(notify), "OFFER_DRAW\t%u\n", gid);
                uint8_t fbuf[128]; size_t flen = 0;
                protocol_pack_frame(notify, strlen(notify), fbuf, sizeof(fbuf), &flen);
                server_queue_send(srv, opp_idx, fbuf, flen);
            }
            return 0;
        }

        case CMD_DRAW_RESP: {
            if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
                return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
            }
            uint32_t gid = (msg.game_id > 0) ? msg.game_id : c->current_game_id;
            if (gid != c->current_game_id) {
                return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
            }

            game_slot_t *slot = server_find_game(srv, gid);
            if (!slot || slot->pending_create || slot->settled || slot->pending_settle) {
                return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active");
            }

            bool accept = false;
            if (msg.token_count > 2) {
                const char *t = msg.tokens[2];
                if (strcmp(t, "1") == 0 || strcasecmp(t, "ACCEPT") == 0) {
                    accept = true;
                }
            }

            if (accept) {
                return game_manager_conclude(srv, gid, "DRAW", "MUTUAL_AGREEMENT", -1, -1, true);
            } else {
                slot->draw_offered_by = CELL_EMPTY;
                int opp_idx = (idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
                if (opp_idx >= 0 && opp_idx < SERVER_MAX_CLIENTS && srv->clients[opp_idx].fd >= 0) {
                    char decl[64];
                    snprintf(decl, sizeof(decl), "DRAW_RESP\t%u\t0\n", gid);
                    uint8_t fbuf[128]; size_t flen = 0;
                    protocol_pack_frame(decl, strlen(decl), fbuf, sizeof(fbuf), &flen);
                    server_queue_send(srv, opp_idx, fbuf, flen);
                }
                return 0;
            }
        }

        case CMD_GET_LEADERBOARD: {
            if (c->user_id == 0 || c->is_guest || c->state < STATE_IN_LOBBY) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_UNAUTHORIZED,
                                           "Authentication required");
            }
            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_GET_LEADERBOARD;
            req.limit = msg.data.get_leaderboard.limit;
            req.offset = msg.data.get_leaderboard.offset;
            return server_queue_db_request(srv, &req);
        }

        case CMD_GET_GAME_LOG: {
            if (c->user_id == 0 || c->is_guest || c->state < STATE_IN_LOBBY) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_UNAUTHORIZED,
                                           "Authentication required");
            }
            if (msg.game_id == 0) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Invalid game_id");
            }
            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_GET_GAME_LOG;
            req.game_id = msg.game_id;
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

