#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "server_internal.h"
#if defined(_WIN32)
#include <direct.h>
#define caro_mkdir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define caro_mkdir(path) mkdir(path, 0755)
#endif
/* ========================================================================= */
/* Structured Per-Game Logging Routines (F20)                               */
/* ========================================================================= */

int game_log_init(uint32_t game_id, const char *pX_name, uint32_t pX_id,
                  const char *pO_name, uint32_t pO_id) {
    caro_mkdir("logs");
    char path[128];
    snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
    FILE *f = fopen(path, "w");
    if (!f) return -1;

    time_t now = time(NULL);
    char ts[64];
    struct tm tm_buf;
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    fprintf(f, "============================================================\n");
    fprintf(f, "CARO (GOMOKU 15x15) MATCH LOG\n");
    fprintf(f, "============================================================\n");
    fprintf(f, "Match ID   : %u\n", game_id);
    fprintf(f, "Start Time : %s\n", ts);
    fprintf(f, "Player X   : %s (ID: %u)\n", pX_name ? pX_name : "Unknown", pX_id);
    fprintf(f, "Player O   : %s (ID: %u)\n", pO_name ? pO_name : "Unknown", pO_id);
    fprintf(f, "------------------------------------------------------------\n");
    fprintf(f, "Seq   Timestamp            Player  Username         Coords\n");
    fprintf(f, "------------------------------------------------------------\n");
    fflush(f);
    fclose(f);
    return 0;
}

int game_log_move(uint32_t game_id, uint32_t seq, const char *stone,
                  uint32_t user_id, const char *username, int row, int col) {
    (void)user_id;
    char path[128];
    snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
    FILE *f = fopen(path, "a");
    if (!f) return -1;

    time_t now = time(NULL);
    char ts[64];
    struct tm tm_buf;
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    fprintf(f, "%03u   %s  %-6s  %-16s (%2d, %2d)\n",
            seq, ts, stone ? stone : "?", username ? username : "Anon", row, col);
    fflush(f);
    fclose(f);
    return 0;
}

int game_log_conclude(uint32_t game_id, const char *outcome, const char *reason,
                      uint32_t winner_id, const char *winner_name, uint32_t total_moves) {
    char path[128];
    snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
    FILE *f = fopen(path, "a");
    if (!f) return -1;

    time_t now = time(NULL);
    char ts[64];
    struct tm tm_buf;
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    fprintf(f, "------------------------------------------------------------\n");
    fprintf(f, "MATCH CONCLUSION\n");
    fprintf(f, "------------------------------------------------------------\n");
    fprintf(f, "End Time   : %s\n", ts);
    fprintf(f, "Outcome    : %s\n", outcome ? outcome : "UNKNOWN");
    fprintf(f, "Reason     : %s\n", reason ? reason : "UNKNOWN");
    if (winner_id > 0) {
        fprintf(f, "Winner     : %s (ID: %u)\n", winner_name ? winner_name : "Unknown", winner_id);
    } else {
        fprintf(f, "Winner     : None (Draw)\n");
    }
    fprintf(f, "Total Moves: %u\n", total_moves);
    fprintf(f, "============================================================\n");
    fflush(f);
    fclose(f);
    return 0;
}

/* ========================================================================= */
/* Active Match Management & Rules Integration (F16-F20)                     */
/* ========================================================================= */

game_slot_t *server_find_game(server_t *srv, uint32_t game_id) {
    if (!srv || game_id == 0) return NULL;
    for (size_t i = 0; i < CARO_MAX_GAMES; ++i) {
        if (srv->games[i].active && srv->games[i].game.game_id == game_id) {
            return &srv->games[i];
        }
    }
    return NULL;
}

int server_find_free_game_slot(server_t *srv) {
    if (!srv) return -1;
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        if (!srv->games[i].active) return i;
    }
    return -1;
}

int game_manager_conclude(server_t *srv, uint32_t game_id, const char *outcome,
                          const char *reason, int winner_idx, int loser_idx, bool is_draw) {
    if (!srv || game_id == 0) return -1;

    game_slot_t *slot = NULL;
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        if (srv->games[i].active && srv->games[i].game.game_id == game_id) {
            slot = &srv->games[i];
            break;
        }
    }
    if (!slot) return -1;

    /* 1. Idempotency guard: ensure conclusion executes exactly once per match */
    if (slot->settled || slot->pending_settle) {
        printf("[*] Game %u already settled or pending commit (idempotent no-op)\n", game_id);
        return 0;
    }

    /* 2. Resolve winner and loser IDs and names */
    uint32_t winner_uid = 0;
    uint32_t loser_uid = 0;
    const char *winner_name = "NONE";

    if (!is_draw) {
        if (winner_idx == slot->player_x_idx) {
            winner_uid = slot->game.player_x_id;
            winner_name = slot->game.player_x_name;
        } else if (winner_idx == slot->player_o_idx) {
            winner_uid = slot->game.player_o_id;
            winner_name = slot->game.player_o_name;
        } else if (winner_idx >= 0 && winner_idx < SERVER_MAX_CLIENTS) {
            winner_uid = srv->clients[winner_idx].user_id;
            winner_name = srv->clients[winner_idx].username;
        }

        if (loser_idx == slot->player_x_idx) {
            loser_uid = slot->game.player_x_id;
        } else if (loser_idx == slot->player_o_idx) {
            loser_uid = slot->game.player_o_id;
        } else if (winner_uid == slot->game.player_x_id) {
            loser_uid = slot->game.player_o_id;
        } else {
            loser_uid = slot->game.player_x_id;
        }
    }

    /* Authenticated DB-backed match: defer GAME_OVER & LOBBY until DB COMMIT */
    if (slot->game.player_x_id > 0 && slot->game.player_o_id > 0) {
        slot->pending_settle = true;
        slot->pending_winner_uid = winner_uid;
        snprintf(slot->pending_outcome, sizeof(slot->pending_outcome), "%s", outcome ? outcome : "UNKNOWN");
        snprintf(slot->pending_reason, sizeof(slot->pending_reason), "%s", reason ? reason : "UNKNOWN");
        snprintf(slot->pending_winner_name, sizeof(slot->pending_winner_name), "%s",
                 winner_name ? winner_name : "NONE");

        db_request_t req;
        memset(&req, 0, sizeof(req));
        req.req_id = game_id;
        req.type = DB_REQ_SETTLE_GAME;
        req.client_idx = (winner_idx >= 0) ? winner_idx : -1;
        req.generation = (winner_idx >= 0 && winner_idx < SERVER_MAX_CLIENTS) ? srv->clients[winner_idx].generation : 0;
        req.game_id = game_id;
        req.player_x_id = slot->game.player_x_id;
        req.player_o_id = slot->game.player_o_id;
        req.winner_id = is_draw ? 0 : winner_uid;
        req.loser_id = is_draw ? 0 : loser_uid;
        req.is_draw = is_draw;
        snprintf(req.outcome, sizeof(req.outcome), "%s", outcome ? outcome : "");
        snprintf(req.reason, sizeof(req.reason), "%s", reason ? reason : "");

        if (server_queue_db_request(srv, &req) != 0) {
            slot->pending_settle = false;
            return -1;
        }
        return 0;
    }

    /* Guest/in-memory match fallback (no DB row) */
    slot->settled = true;
    slot->game.status = GAME_STATUS_FINISHED;
    game_log_conclude(game_id, outcome, reason, winner_uid, winner_name, slot->game.move_count);

    char go_payload[256];
    snprintf(go_payload, sizeof(go_payload), "GAME_OVER\t%u\t%s\t%s\t%s\n",
             game_id, outcome ? outcome : "UNKNOWN", winner_name, reason ? reason : "UNKNOWN");

    int px = slot->player_x_idx;
    if (server_client_alive(srv, px, slot->player_x_gen)) {
        server_send_payload_str(srv, px, go_payload);
        srv->clients[px].current_game_id = 0;
        srv->clients[px].state = STATE_IN_LOBBY;
    }

    int po = slot->player_o_idx;
    if (server_client_alive(srv, po, slot->player_o_gen)) {
        server_send_payload_str(srv, po, go_payload);
        srv->clients[po].current_game_id = 0;
        srv->clients[po].state = STATE_IN_LOBBY;
    }

    slot->active = false;
    if (srv->active_games_count > 0) {
        srv->active_games_count--;
    }

    printf("[GAME] Match concluded: game_id=%u | outcome=%s reason=%s winner=%s\n",
           game_id, outcome ? outcome : "", reason ? reason : "", winner_name);

    server_broadcast_online_list(srv);
    return 0;
}

void game_manager_handle_disconnect(server_t *srv, int disconnected_idx) {
    if (!srv || disconnected_idx < 0 || disconnected_idx >= SERVER_MAX_CLIENTS) return;
    client_conn_t *c = &srv->clients[disconnected_idx];
    if (c->current_game_id == 0) return;

    uint32_t gid = c->current_game_id;
    game_slot_t *slot = NULL;
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        if (srv->games[i].active && srv->games[i].game.game_id == gid) {
            slot = &srv->games[i];
            break;
        }
    }
    if (!slot || slot->settled || slot->pending_settle) return;

    /* If a move DB write is currently in flight, defer disconnect settlement until it completes */
    if (slot->pending_move) {
        slot->pending_disconnect_idx = disconnected_idx;
        printf("[GAME] Disconnect in game %u while move pending DB commit; deferring forfeit\n", gid);
        return;
    }

    int winner_idx = -1;
    int loser_idx = disconnected_idx;
    if (disconnected_idx == slot->player_x_idx) {
        winner_idx = slot->player_o_idx;
    } else if (disconnected_idx == slot->player_o_idx) {
        winner_idx = slot->player_x_idx;
    } else {
        return;
    }

    printf("[GAME] Disconnect forfeit in game %u: slot %d left -> slot %d wins\n",
           gid, disconnected_idx, winner_idx);

    game_manager_conclude(srv, gid, "DISCONNECT", "DISCONNECT", winner_idx, loser_idx, false);
}

int game_manager_start(server_t *srv, int challenger_idx, int target_idx) {
    if (!srv || challenger_idx < 0 || target_idx < 0 ||
        challenger_idx >= SERVER_MAX_CLIENTS || target_idx >= SERVER_MAX_CLIENTS) {
        return -1;
    }
    int slot_idx = server_find_free_game_slot(srv);
    if (slot_idx < 0) {
        fprintf(stderr, "[-] No free game slots available (max %d)\n", CARO_MAX_GAMES);
        server_send_err_ref(srv, challenger_idx, 0, ERR_INTERNAL_SERVER, "Server game capacity reached");
        server_send_err_ref(srv, target_idx, 0, ERR_INTERNAL_SERVER, "Server game capacity reached");
        srv->clients[challenger_idx].state = STATE_IN_LOBBY;
        srv->clients[target_idx].state = STATE_IN_LOBBY;
        return -1;
    }

    client_conn_t *cX = &srv->clients[challenger_idx];
    client_conn_t *cO = &srv->clients[target_idx];

    /* Authenticated DB-backed match: create game asynchronously on DB worker before GAME_START */
    if (cX->user_id > 0 && cO->user_id > 0 && cX->user_id != cO->user_id) {
        game_slot_t *slot = &srv->games[slot_idx];
        memset(slot, 0, sizeof(*slot));
        slot->active = true;
        slot->pending_create = true;
        slot->pending_disconnect_idx = -1;
        slot->pending_resign_idx = -1;
        slot->player_x_idx = challenger_idx;
        slot->player_o_idx = target_idx;
        slot->player_x_gen = cX->generation;
        slot->player_o_gen = cO->generation;
        slot->draw_offered_by = CELL_EMPTY;
        slot->start_time = time(NULL);

        cX->state = STATE_IN_GAME;
        cX->current_game_id = 0;
        cX->pending_game_slot = slot_idx;
        cX->pending_invite_id = 0;

        cO->state = STATE_IN_GAME;
        cO->current_game_id = 0;
        cO->pending_game_slot = slot_idx;
        cO->pending_invite_id = 0;

        srv->active_games_count++;

        db_request_t req;
        memset(&req, 0, sizeof(req));
        req.type = DB_REQ_CREATE_GAME;
        req.client_idx = challenger_idx;
        req.generation = cX->generation;
        req.game_slot_idx = slot_idx;
        req.player_x_id = cX->user_id;
        req.player_o_id = cO->user_id;
        req.player_x_idx = challenger_idx;
        req.player_x_gen = cX->generation;
        req.player_o_idx = target_idx;
        req.player_o_gen = cO->generation;

        if (server_queue_db_request(srv, &req) != 0) {
            slot->active = false;
            slot->pending_create = false;
            if (srv->active_games_count > 0) srv->active_games_count--;
            cX->state = STATE_IN_LOBBY;
            cX->pending_game_slot = -1;
            cO->state = STATE_IN_LOBBY;
            cO->pending_game_slot = -1;
            return -1;
        }
        return 0;
    }

    /* Guest/in-memory match fallback */
    uint32_t gid = srv->next_game_id++;
    if (gid == 0) gid = srv->next_game_id++;

    game_slot_t *slot = &srv->games[slot_idx];
    memset(slot, 0, sizeof(*slot));
    game_init(&slot->game, gid, cX->fd, cO->fd, cX->user_id, cO->user_id);

    slot->active = true;
    slot->settled = false;
    slot->pending_disconnect_idx = -1;
    slot->pending_resign_idx = -1;
    slot->player_x_idx = challenger_idx;
    slot->player_o_idx = target_idx;
    slot->player_x_gen = cX->generation;
    slot->player_o_gen = cO->generation;
    slot->draw_offered_by = CELL_EMPTY;
    slot->start_time = time(NULL);
    strncpy(slot->game.player_x_name, cX->username, sizeof(slot->game.player_x_name) - 1);
    slot->game.player_x_name[sizeof(slot->game.player_x_name) - 1] = '\0';
    strncpy(slot->game.player_o_name, cO->username, sizeof(slot->game.player_o_name) - 1);
    slot->game.player_o_name[sizeof(slot->game.player_o_name) - 1] = '\0';

    cX->state = STATE_IN_GAME;
    cX->current_game_id = gid;
    cX->pending_game_slot = -1;
    cX->pending_invite_id = 0;

    cO->state = STATE_IN_GAME;
    cO->current_game_id = gid;
    cO->pending_game_slot = -1;
    cO->pending_invite_id = 0;

    srv->active_games_count++;

    char start_payload[PROTO_MAX_PAYLOAD_SIZE];
    snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tX\t%s\n", gid, cO->username);
    server_send_payload_str(srv, challenger_idx, start_payload);
    snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tO\t%s\n", gid, cX->username);
    server_send_payload_str(srv, target_idx, start_payload);

    game_log_init(gid, cX->username, cX->user_id, cO->username, cO->user_id);

    printf("[GAME] Match started: game_id=%u | P1 '%s' (X, slot %d) vs P2 '%s' (O, slot %d)\n",
           gid, cX->username, challenger_idx, cO->username, target_idx);

    server_broadcast_online_list(srv);
    return 0;
}

int game_manager_handle_move(server_t *srv, int idx, uint32_t game_id, uint32_t seq, int row, int col) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];

    /* Step 1: Session state validation */
    if (c->state != STATE_IN_GAME || c->current_game_id != game_id || game_id == 0) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Not currently in this game");
    }

    game_slot_t *slot = server_find_game(srv, game_id);
    if (!slot || !slot->active || slot->pending_create || slot->settled ||
        slot->pending_settle || slot->game.status != GAME_STATUS_IN_PROGRESS) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Game not found or finished");
    }

    if (slot->pending_move) {
        return server_send_err_ref(srv, idx, game_id, ERR_DATABASE, "Previous move pending DB commit");
    }

    /* Step 2: Game membership check */
    bool is_x = (slot->player_x_idx == idx && slot->player_x_gen == c->generation);
    bool is_o = (slot->player_o_idx == idx && slot->player_o_gen == c->generation);
    if (!is_x && !is_o) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Player not assigned to this match");
    }

    /* Step 3: Turn validation */
    caro_cell_t mover_stone = is_x ? CELL_X : CELL_O;
    if (slot->game.current_turn != mover_stone) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_YOUR_TURN, "Not your turn");
    }

    /* Step 4: Sequence validation */
    if (seq != slot->game.expected_seq) {
        return server_send_err_ref(srv, idx, game_id, ERR_SEQ_MISMATCH, "Sequence number mismatch");
    }

    /* Step 5: Coordinate bounds validation [0..14] */
    if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Coordinates out of bounds");
    }

    /* Step 6: Empty cell validation */
    if (slot->game.board[row][col] != CELL_EMPTY) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Cell is already occupied");
    }

    /* Authenticated DB-backed match: persist move asynchronously BEFORE mutating board/turn/ACK */
    if (c->user_id > 0) {
        slot->pending_move = true;
        slot->pending_move_seq = seq;
        slot->pending_move_row = row;
        slot->pending_move_col = col;
        slot->pending_move_idx = idx;
        slot->pending_move_gen = c->generation;
        slot->pending_move_stone = mover_stone;

        db_request_t req;
        memset(&req, 0, sizeof(req));
        req.req_id = game_id;
        req.client_idx = idx;
        req.generation = c->generation;
        req.type = DB_REQ_RECORD_MOVE;
        req.game_id = game_id;
        req.seq = seq;
        req.move_user_id = c->user_id;
        snprintf(req.stone, sizeof(req.stone), "%s", is_x ? "X" : "O");
        req.row = row;
        req.col = col;

        if (server_queue_db_request(srv, &req) != 0) {
            slot->pending_move = false;
            return -1;
        }
        return 0;
    }

    /* Guest/in-memory match fallback */
    if (!game_make_move(&slot->game, mover_stone, row, col)) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Illegal move");
    }

    char payload[PROTO_MAX_PAYLOAD_SIZE];
    snprintf(payload, sizeof(payload), "MOVE_ACK\t%u\t%u\t%d\t%d\n", game_id, seq, row, col);
    server_send_payload_str(srv, idx, payload);

    int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
    uint32_t opp_gen = is_x ? slot->player_o_gen : slot->player_x_gen;
    if (server_client_alive(srv, opp_idx, opp_gen)) {
        snprintf(payload, sizeof(payload), "MOVE_BROADCAST\t%u\t%u\t%d\t%d\n", game_id, seq, row, col);
        server_send_payload_str(srv, opp_idx, payload);
    }

    game_log_move(game_id, seq, is_x ? "X" : "O", c->user_id, c->username, row, col);

    if (slot->game.status == GAME_STATUS_FINISHED) {
        if (slot->game.result == GAME_RESULT_X_WON) {
            game_manager_conclude(srv, game_id, "WIN", "FIVE_IN_A_ROW", slot->player_x_idx, slot->player_o_idx, false);
        } else if (slot->game.result == GAME_RESULT_O_WON) {
            game_manager_conclude(srv, game_id, "WIN", "FIVE_IN_A_ROW", slot->player_o_idx, slot->player_x_idx, false);
        } else if (slot->game.result == GAME_RESULT_DRAW) {
            game_manager_conclude(srv, game_id, "DRAW", "BOARD_FULL", -1, -1, true);
        }
    }

    return 0;
}

/* ========================================================================= */
/* Challenge & Invitation Flow (F15)                                         */
/* ========================================================================= */

int challenge_create(server_t *srv, int challenger_idx, const char *target_name, uint32_t req_id) {
    if (!srv || challenger_idx < 0 || challenger_idx >= SERVER_MAX_CLIENTS || !target_name) {
        return -1;
    }
    client_conn_t *c_src = &srv->clients[challenger_idx];

    /* 1. Challenger must be in LOBBY */
    if (c_src->state == STATE_IN_GAME || c_src->state == STATE_IN_INVITE) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "You are currently busy or in a match");
    }
    if (c_src->state != STATE_IN_LOBBY) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_UNAUTHORIZED, "Login required to challenge");
    }

    /* 2. Locate target user */
    int target_idx = -1;
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0 && strcasecmp(srv->clients[i].username, target_name) == 0) {
            target_idx = i;
            break;
        }
    }
    if (target_idx < 0) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_NOT_FOUND, "Target user not found");
    }

    /* 3. Cannot challenge self */
    if (target_idx == challenger_idx) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_INVALID_PARAM, "Cannot challenge yourself");
    }

    /* 4. Target must be in LOBBY */
    client_conn_t *c_tgt = &srv->clients[target_idx];
    if (c_tgt->state != STATE_IN_LOBBY) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "Target user is currently busy or in a match");
    }

    /* 5. Find free invite slot */
    int slot = -1;
    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_INTERNAL_SERVER, "Server invite capacity reached");
    }

    /* 6. Allocate invite and lock both participants */
    uint32_t inv_id = srv->next_invite_id++;
    if (inv_id == 0) inv_id = srv->next_invite_id++;

    challenge_invite_t *inv = &srv->invites[slot];
    inv->active = true;
    inv->invite_id = inv_id;
    inv->req_id = req_id;
    inv->challenger_idx = challenger_idx;
    inv->challenger_gen = c_src->generation;
    inv->target_idx = target_idx;
    inv->target_gen = c_tgt->generation;
    inv->created_at = time(NULL);
    inv->expires_at = inv->created_at + (srv->invite_timeout_sec > 0 ? srv->invite_timeout_sec : DEFAULT_INVITE_TIMEOUT_SEC);
    inv->expires_at_ms = server_current_time_ms() + (srv->invite_timeout_ms > 0 ? srv->invite_timeout_ms : (DEFAULT_INVITE_TIMEOUT_SEC * 1000));

    c_src->state = STATE_IN_INVITE;
    c_src->pending_invite_id = inv_id;
    c_tgt->state = STATE_IN_INVITE;
    c_tgt->pending_invite_id = inv_id;

    /* 7. Send OK to challenger */
    server_send_ok(srv, challenger_idx, req_id, NULL);

    /* 8. Send CHALLENGE_REQ to target */
    char req_payload[PROTO_MAX_PAYLOAD_SIZE];
    int written = snprintf(req_payload, sizeof(req_payload), "CHALLENGE_REQ\t%u\t%u\t%s\n",
                           inv_id, c_src->user_id, c_src->username);
    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    if (protocol_pack_frame(req_payload, (size_t)written, frame_buf, sizeof(frame_buf), &frame_len) == PROTO_OK) {
        server_queue_send(srv, target_idx, frame_buf, frame_len);
    }

    printf("[CHALLENGE] Created invite %u: '%s' (slot %d) -> '%s' (slot %d)\n",
           inv_id, c_src->username, challenger_idx, c_tgt->username, target_idx);

    server_broadcast_online_list(srv);
    return 0;
}

int challenge_respond(server_t *srv, int responder_idx, uint32_t invite_id, bool accept) {
    if (!srv || responder_idx < 0 || responder_idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c_resp = &srv->clients[responder_idx];

    /* 1. Find active invite */
    int slot = -1;
    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (srv->invites[i].active && srv->invites[i].invite_id == invite_id) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_INVITE_INVALID, "Invalid or expired invitation ID");
    }

    challenge_invite_t *inv = &srv->invites[slot];

    /* 2. Validate responder identity (Invalid Responder check TC-T2-06) */
    if (inv->target_idx != responder_idx || inv->target_gen != c_resp->generation) {
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_INVITE_INVALID, "You are not the recipient of this invitation");
    }

    int c_idx = inv->challenger_idx;
    uint32_t c_gen = inv->challenger_gen;

    /* 3. Handle Decline */
    if (!accept) {
        inv->active = false;
        c_resp->state = STATE_IN_LOBBY;
        c_resp->pending_invite_id = 0;

        if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == c_gen) {
            srv->clients[c_idx].state = STATE_IN_LOBBY;
            srv->clients[c_idx].pending_invite_id = 0;
            server_send_err_ref(srv, c_idx, inv->req_id, ERR_USER_BUSY, "Invitation declined");
        }
        printf("[CHALLENGE] Invite %u declined by '%s'\n", invite_id, c_resp->username);
        server_broadcast_online_list(srv);
        return 0;
    }

    /* 4. Handle Accept: Check challenger still connected */
    if (srv->clients[c_idx].fd < 0 || srv->clients[c_idx].generation != c_gen) {
        inv->active = false;
        c_resp->state = STATE_IN_LOBBY;
        c_resp->pending_invite_id = 0;
        server_broadcast_online_list(srv);
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_USER_NOT_FOUND, "Challenger disconnected");
    }

    /* Deactivate invite & unlock participants */
    inv->active = false;
    c_resp->pending_invite_id = 0;
    srv->clients[c_idx].pending_invite_id = 0;

    /* 5. Start match via game_manager_start */
    return game_manager_start(srv, c_idx, responder_idx);
}

void challenge_check_timeouts(server_t *srv) {
    if (!srv) return;
    int64_t now_ms = server_current_time_ms();

    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) continue;

        if (now_ms >= srv->invites[i].expires_at_ms) {
            challenge_invite_t *inv = &srv->invites[i];
            int c_idx = inv->challenger_idx;
            int t_idx = inv->target_idx;

            printf("[CHALLENGE] Invite %u expired (timeout %ds)\n",
                   inv->invite_id, srv->invite_timeout_sec);

            /* Unlock challenger and send ERR 302 */
            if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == inv->challenger_gen) {
                srv->clients[c_idx].state = STATE_IN_LOBBY;
                srv->clients[c_idx].pending_invite_id = 0;
                server_send_err_ref(srv, c_idx, inv->req_id, ERR_INVITE_EXPIRED, "Challenge invitation expired (30s timeout)");
            }

            /* Unlock target */
            if (srv->clients[t_idx].fd >= 0 && srv->clients[t_idx].generation == inv->target_gen) {
                srv->clients[t_idx].state = STATE_IN_LOBBY;
                srv->clients[t_idx].pending_invite_id = 0;
            }

            inv->active = false;
            inv->invite_id = 0;
            server_broadcast_online_list(srv);
        }
    }
}

void challenge_handle_disconnect(server_t *srv, int client_idx) {
    if (!srv || client_idx < 0 || client_idx >= SERVER_MAX_CLIENTS) return;

    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) continue;

        /* If disconnected client was challenger */
        if (srv->invites[i].challenger_idx == client_idx &&
            srv->invites[i].challenger_gen == srv->clients[client_idx].generation) {
            int t_idx = srv->invites[i].target_idx;
            if (srv->clients[t_idx].fd >= 0 && srv->clients[t_idx].generation == srv->invites[i].target_gen) {
                srv->clients[t_idx].state = STATE_IN_LOBBY;
                srv->clients[t_idx].pending_invite_id = 0;
                printf("[CHALLENGE] Target slot %d unlocked due to challenger disconnect\n", t_idx);
            }
            srv->invites[i].active = false;
        }
        /* If disconnected client was target */
        else if (srv->invites[i].target_idx == client_idx &&
                 srv->invites[i].target_gen == srv->clients[client_idx].generation) {
            int c_idx = srv->invites[i].challenger_idx;
            if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == srv->invites[i].challenger_gen) {
                srv->clients[c_idx].state = STATE_IN_LOBBY;
                srv->clients[c_idx].pending_invite_id = 0;
                server_send_err_ref(srv, c_idx, srv->invites[i].req_id, ERR_USER_BUSY, "Target user disconnected");
                printf("[CHALLENGE] Challenger slot %d unlocked due to target disconnect\n", c_idx);
            }
            srv->invites[i].active = false;
        }
    }
}

