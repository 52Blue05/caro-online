#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "server_internal.h"
#include "protocol.h"

/* ------------------------------------------------------------------------- */
/* Auth Throttle Table Management                                            */
/* ------------------------------------------------------------------------- */
auth_throttle_entry_t *server_get_throttle_entry(server_t *srv, const char *username) {
    if (!srv || !username || !*username) return NULL;
    for (int i = 0; i < MAX_AUTH_THROTTLE_ENTRIES; ++i) {
        if (srv->throttle_table[i].username[0] != '\0' &&
            strcasecmp(srv->throttle_table[i].username, username) == 0) {
            return &srv->throttle_table[i];
        }
    }
    return NULL;
}

static auth_throttle_entry_t *server_get_or_create_throttle_entry(server_t *srv, const char *username) {
    auth_throttle_entry_t *entry = server_get_throttle_entry(srv, username);
    if (entry) return entry;

    int free_idx = -1;
    time_t oldest_ts = time(NULL);
    int oldest_idx = 0;

    for (int i = 0; i < MAX_AUTH_THROTTLE_ENTRIES; ++i) {
        if (srv->throttle_table[i].username[0] == '\0') {
            free_idx = i;
            break;
        }
        if (srv->throttle_table[i].last_attempt_ts < oldest_ts) {
            oldest_ts = srv->throttle_table[i].last_attempt_ts;
            oldest_idx = i;
        }
    }

    int target_idx = (free_idx >= 0) ? free_idx : oldest_idx;
    entry = &srv->throttle_table[target_idx];
    memset(entry, 0, sizeof(*entry));
    snprintf(entry->username, sizeof(entry->username), "%s", username);
    return entry;
}

static void server_send_stats_update(server_t *srv, int idx, uint32_t user_id,
                                     int points, int wins, int draws, int losses) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || user_id == 0) return;
    char payload[PROTO_MAX_PAYLOAD_SIZE];
    if (protocol_create_stats_update(user_id, (uint32_t)(points > 0 ? points : 0),
                                     (uint32_t)(wins > 0 ? wins : 0),
                                     (uint32_t)(draws > 0 ? draws : 0),
                                     (uint32_t)(losses > 0 ? losses : 0),
                                     payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
}

static void server_send_game_log_stream(server_t *srv, int idx, uint32_t req_id,
                                        const storage_game_summary_t *summary,
                                        const storage_move_entry_t *moves,
                                        uint32_t move_count) {
    if (!srv || !summary || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    char payload[PROTO_MAX_PAYLOAD_SIZE];
    if (protocol_create_game_log_hdr(req_id, summary->game_id,
                                     summary->player_x_name, summary->player_o_name,
                                     summary->status, summary->outcome,
                                     summary->winner_name, summary->reason,
                                     move_count, payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
    for (uint32_t i = 0; i < move_count && moves != NULL; ++i) {
        if (protocol_create_game_log_move(req_id, summary->game_id,
                                          moves[i].seq, moves[i].stone,
                                          moves[i].username, moves[i].row, moves[i].col,
                                          moves[i].created_at, payload, sizeof(payload)) == PROTO_OK) {
            server_send_payload_str(srv, idx, payload);
        }
    }
    if (protocol_create_game_log_end(req_id, summary->game_id, move_count,
                                     payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
}

static void server_send_leaderboard_stream(server_t *srv, int idx, uint32_t req_id,
                                           uint32_t total, uint32_t offset,
                                           const storage_leaderboard_entry_t *entries,
                                           uint32_t count) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    char payload[PROTO_MAX_PAYLOAD_SIZE];
    if (protocol_create_leaderboard_hdr(req_id, total, offset, count,
                                        payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
    for (uint32_t i = 0; i < count && entries != NULL; ++i) {
        if (protocol_create_leaderboard_row(req_id, entries[i].rank,
                                            entries[i].username,
                                            (uint32_t)(entries[i].points > 0 ? entries[i].points : 0),
                                            (uint32_t)(entries[i].wins > 0 ? entries[i].wins : 0),
                                            (uint32_t)(entries[i].draws > 0 ? entries[i].draws : 0),
                                            (uint32_t)(entries[i].losses > 0 ? entries[i].losses : 0),
                                            payload, sizeof(payload)) == PROTO_OK) {
            server_send_payload_str(srv, idx, payload);
        }
    }
    if (protocol_create_leaderboard_end(req_id, count, payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
}

/* ------------------------------------------------------------------------- */
/* Background Async DB Worker Thread                                         */
/* ------------------------------------------------------------------------- */
void *server_db_worker_thread(void *arg) {
    server_t *srv = (server_t *)arg;
    if (!srv) return NULL;

    while (1) {
        pthread_mutex_lock(&srv->db_queue_mutex);
        while (!srv->db_worker_shutdown && srv->db_req_count == 0) {
            pthread_cond_wait(&srv->db_queue_cond, &srv->db_queue_mutex);
        }

        if (srv->db_worker_shutdown && srv->db_req_count == 0) {
            pthread_mutex_unlock(&srv->db_queue_mutex);
            break;
        }

        /* Pop request from bounded circular queue */
        db_request_t req = srv->db_req_queue[srv->db_req_head];
        srv->db_req_head = (srv->db_req_head + 1) % DB_QUEUE_CAPACITY;
        srv->db_req_count--;
        pthread_mutex_unlock(&srv->db_queue_mutex);

        /* Process request outside lock: main thread never blocked */
        db_response_t resp;
        memset(&resp, 0, sizeof(resp));
        resp.req_id = req.req_id;
        resp.client_idx = req.client_idx;
        resp.generation = req.generation;
        resp.type = req.type;
        resp.game_id = req.game_id;
        resp.game_slot_idx = req.game_slot_idx;
        resp.status_code = -1;

        if (req.type == DB_REQ_REGISTER) {
            char salt[AUTH_SALT_STR_SIZE];
            char hash[AUTH_HASH_STR_SIZE];
            int salt_rc = auth_generate_salt(salt, sizeof(salt));
            int hash_rc = auth_hash_password(req.password, salt, hash, sizeof(hash));
            if (salt_rc != AUTH_OK || hash_rc != AUTH_OK) {
                resp.status_code = -1;
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Cryptographic error");
            } else {
                uint32_t new_uid = 0;
                int db_rc = storage_register_user(req.username, salt, hash, &new_uid);
                resp.status_code = db_rc;
                snprintf(resp.username, sizeof(resp.username), "%s", req.username);
                if (db_rc == STORAGE_OK) {
                    resp.user_id = new_uid;
                } else if (db_rc == STORAGE_ERR_EXISTS) {
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Username already exists");
                } else {
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Registration database error");
                }
            }
        } else if (req.type == DB_REQ_LOGIN) {
            uint32_t uid = 0;
            char db_salt[AUTH_SALT_STR_SIZE];
            char db_hash[AUTH_HASH_STR_SIZE];
            int db_rc = storage_get_user_auth(req.username, &uid, db_salt, sizeof(db_salt),
                                              db_hash, sizeof(db_hash));
            snprintf(resp.username, sizeof(resp.username), "%s", req.username);
            if (db_rc == STORAGE_ERR_NOTFOUND) {
                resp.status_code = -2;
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Authentication failed");
            } else if (db_rc != STORAGE_OK) {
                resp.status_code = -4; /* DB busy or generic error */
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error during login");
            } else {
                bool match = auth_verify_password(req.password, db_salt, db_hash);
                if (!match) {
                    resp.status_code = -3;
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Invalid password");
                } else {
                    char canonical_name[32];
                    if (storage_get_username_by_id(uid, canonical_name, sizeof(canonical_name)) == STORAGE_OK) {
                        snprintf(resp.username, sizeof(resp.username), "%s", canonical_name);
                    }
                    int points = 0, wins = 0, draws = 0, losses = 0;
                    storage_get_user_stats(uid, &points, &wins, &draws, &losses);
                    resp.status_code = 0;
                    resp.user_id = uid;
                    resp.points = points;
                    resp.wins = wins;
                    resp.draws = draws;
                    resp.losses = losses;
                }
            }
        } else if (req.type == DB_REQ_CREATE_GAME) {
            uint32_t new_gid = 0;
            int rc = storage_create_game(req.player_x_id, req.player_o_id, &new_gid);
            resp.status_code = rc;
            resp.game_id = new_gid;
            if (rc != STORAGE_OK) {
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error creating game");
            }
        } else if (req.type == DB_REQ_RECORD_MOVE) {
            int rc = storage_record_move(req.game_id, req.seq, req.move_user_id,
                                         req.stone, req.row, req.col);
            resp.status_code = rc;
            resp.seq = req.seq;
            resp.row = req.row;
            resp.col = req.col;
            snprintf(resp.stone, sizeof(resp.stone), "%s", req.stone);
            if (rc != STORAGE_OK) {
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error recording move");
            }
        } else if (req.type == DB_REQ_SETTLE_GAME) {
            int rc = storage_settle_game(req.game_id, req.outcome, req.reason,
                                         req.winner_id, req.loser_id, req.is_draw);
            resp.status_code = rc;
            if (rc == STORAGE_OK) {
                resp.px_id = req.player_x_id;
                resp.po_id = req.player_o_id;
                if (req.player_x_id > 0) {
                    storage_get_user_stats(req.player_x_id, &resp.px_points, &resp.px_wins,
                                           &resp.px_draws, &resp.px_losses);
                }
                if (req.player_o_id > 0) {
                    storage_get_user_stats(req.player_o_id, &resp.po_points, &resp.po_wins,
                                           &resp.po_draws, &resp.po_losses);
                }
                storage_move_entry_t *moves = calloc(STORAGE_MAX_MOVES, sizeof(storage_move_entry_t));
                if (moves) {
                    uint32_t mcount = 0;
                    if (storage_get_game_log(req.game_id, &resp.log_summary, moves,
                                           STORAGE_MAX_MOVES, &mcount) == STORAGE_OK) {
                        resp.log_moves = moves;
                        resp.log_move_count = mcount;
                        resp.has_game_log = true;
                    } else {
                        free(moves);
                    }
                }
            } else {
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error settling game");
            }
        } else if (req.type == DB_REQ_ABORT_GAME) {
            resp.status_code = storage_abort_game(req.game_id, req.reason);
        } else if (req.type == DB_REQ_GET_LEADERBOARD) {
            uint32_t cap = req.limit;
            if (cap > 512) cap = 512;
            storage_leaderboard_entry_t *entries = NULL;
            if (cap > 0) {
                entries = calloc(cap, sizeof(storage_leaderboard_entry_t));
                if (!entries) {
                    resp.status_code = STORAGE_ERR_GENERIC;
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Out of memory");
                }
            }
            if (cap == 0 || entries != NULL) {
                uint32_t out_count = 0, out_total = 0;
                int rc = storage_get_leaderboard(req.limit, req.offset, entries, cap,
                                                 &out_count, &out_total);
                resp.status_code = rc;
                resp.lb_offset = req.offset;
                if (rc == STORAGE_OK) {
                    resp.lb_entries = entries;
                    resp.lb_count = out_count;
                    resp.lb_total = out_total;
                } else {
                    free(entries);
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error reading leaderboard");
                }
            }
        } else if (req.type == DB_REQ_GET_GAME_LOG) {
            storage_move_entry_t *moves = calloc(STORAGE_MAX_MOVES, sizeof(storage_move_entry_t));
            if (!moves) {
                resp.status_code = STORAGE_ERR_GENERIC;
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Out of memory");
            } else {
                uint32_t mcount = 0;
                int rc = storage_get_game_log(req.game_id, &resp.log_summary, moves,
                                              STORAGE_MAX_MOVES, &mcount);
                resp.status_code = rc;
                if (rc == STORAGE_OK) {
                    resp.log_moves = moves;
                    resp.log_move_count = mcount;
                    resp.has_game_log = true;
                } else {
                    free(moves);
                    snprintf(resp.error_msg, sizeof(resp.error_msg),
                             (rc == STORAGE_ERR_NOTFOUND) ? "Game not found" : "Database error reading game log");
                }
            }
        }

        /* Push response and notify main loop via self-pipe */
        pthread_mutex_lock(&srv->db_queue_mutex);
        if (srv->db_resp_count < DB_QUEUE_CAPACITY) {
            srv->db_resp_queue[srv->db_resp_tail] = resp;
            srv->db_resp_tail = (srv->db_resp_tail + 1) % DB_QUEUE_CAPACITY;
            srv->db_resp_count++;
            caro_pipe_notify(srv->db_pipe[1]);
        } else {
            srv->diag_db_resp_dropped++;
            server_log_event(stderr, "DB_OVERLOAD",
                             "resp_queue_full cap=%d client=%d game=%u seq=%u",
                             DB_QUEUE_CAPACITY, resp.client_idx, resp.game_id, resp.seq);
            free(resp.lb_entries);
            free(resp.log_moves);
        }
        pthread_mutex_unlock(&srv->db_queue_mutex);
    }

    return NULL;
}

bool server_client_alive(const server_t *srv, int idx, uint32_t gen) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return false;
    const client_conn_t *c = &srv->clients[idx];
    return (c->fd >= 0 && c->state != STATE_DISCONNECTED && c->generation == gen);
}

int server_queue_db_request(server_t *srv, const db_request_t *req) {
    if (!srv || !req) return -1;

    srv->diag_db_req_total++;

    pthread_mutex_lock(&srv->db_queue_mutex);
    if (srv->db_req_count >= DB_QUEUE_CAPACITY) {
        int qcount = srv->db_req_count;
        pthread_mutex_unlock(&srv->db_queue_mutex);
        srv->diag_db_req_rejected++;
        server_log_event(stderr, "DB_OVERLOAD",
                         "req_queue_full count=%d/%d client=%d game=%u seq=%u req=%u type=%d",
                         qcount, DB_QUEUE_CAPACITY, req->client_idx,
                         req->game_id, req->seq, req->req_id, (int)req->type);
        /* Reject on full: immediate non-blocking 500 error */
        if (req->client_idx >= 0 && req->client_idx < SERVER_MAX_CLIENTS &&
            srv->clients[req->client_idx].fd >= 0) {
            server_send_err_ref(srv, req->client_idx, req->req_id, ERR_INTERNAL_SERVER, "Server busy, please retry");
        }
        return -1;
    }

    srv->db_req_queue[srv->db_req_tail] = *req;
    srv->db_req_tail = (srv->db_req_tail + 1) % DB_QUEUE_CAPACITY;
    srv->db_req_count++;
    pthread_cond_signal(&srv->db_queue_cond);
    pthread_mutex_unlock(&srv->db_queue_mutex);
    return 0;
}

void server_free_db_response_mem(db_response_t *resp) {
    if (!resp) return;
    free(resp->lb_entries);
    resp->lb_entries = NULL;
    free(resp->log_moves);
    resp->log_moves = NULL;
}

void server_handle_db_responses(server_t *srv) {
    if (!srv) return;

    /* Drain notification tokens from self-pipe */
    caro_pipe_drain(srv->db_pipe[0]);

    /* Drain completed responses into stack buffer under mutex */
    db_response_t batch[DB_QUEUE_CAPACITY];
    int batch_count = 0;

    pthread_mutex_lock(&srv->db_queue_mutex);
    while (srv->db_resp_count > 0 && batch_count < DB_QUEUE_CAPACITY) {
        batch[batch_count++] = srv->db_resp_queue[srv->db_resp_head];
        srv->db_resp_head = (srv->db_resp_head + 1) % DB_QUEUE_CAPACITY;
        srv->db_resp_count--;
    }
    pthread_mutex_unlock(&srv->db_queue_mutex);

    /* Process batch on main event loop thread */
    for (int b = 0; b < batch_count; ++b) {
        db_response_t *resp = &batch[b];

        if (resp->type == DB_REQ_ABORT_GAME) {
            printf("[DB] Abort game %u committed (status=%d)\n", resp->game_id, resp->status_code);
            server_free_db_response_mem(resp);
            continue;
        }

        if (resp->type == DB_REQ_CREATE_GAME) {
            int sidx = resp->game_slot_idx;
            if (sidx < 0 || sidx >= CARO_MAX_GAMES) {
                server_free_db_response_mem(resp);
                continue;
            }
            game_slot_t *slot = &srv->games[sidx];
            if (!slot->active || !slot->pending_create) {
                server_free_db_response_mem(resp);
                continue;
            }

            int px = slot->player_x_idx;
            int po = slot->player_o_idx;
            bool x_alive = server_client_alive(srv, px, slot->player_x_gen);
            bool o_alive = server_client_alive(srv, po, slot->player_o_gen);

            if (resp->status_code != STORAGE_OK || resp->game_id == 0) {
                /* DB create failed: rollback slot & restore clients to LOBBY */
                slot->active = false;
                slot->pending_create = false;
                if (srv->active_games_count > 0) srv->active_games_count--;
                if (x_alive) {
                    srv->clients[px].state = STATE_IN_LOBBY;
                    srv->clients[px].current_game_id = 0;
                    srv->clients[px].pending_game_slot = -1;
                    server_send_err_ref(srv, px, 0, ERR_DATABASE, "Failed to create game in database");
                }
                if (o_alive) {
                    srv->clients[po].state = STATE_IN_LOBBY;
                    srv->clients[po].current_game_id = 0;
                    srv->clients[po].pending_game_slot = -1;
                    server_send_err_ref(srv, po, 0, ERR_DATABASE, "Failed to create game in database");
                }
                server_broadcast_online_list(srv);
                server_free_db_response_mem(resp);
                continue;
            }

            uint32_t gid = resp->game_id;
            if (!x_alive || !o_alive) {
                /* Player disconnected while CREATE_GAME was pending: abort game in DB */
                slot->active = false;
                slot->pending_create = false;
                if (srv->active_games_count > 0) srv->active_games_count--;

                db_request_t areq;
                memset(&areq, 0, sizeof(areq));
                areq.type = DB_REQ_ABORT_GAME;
                areq.client_idx = -1;
                areq.game_id = gid;
                snprintf(areq.reason, sizeof(areq.reason), "DISCONNECT_PENDING");
                server_queue_db_request(srv, &areq);

                char go_payload[256];
                snprintf(go_payload, sizeof(go_payload), "GAME_OVER\t%u\tABORTED\tNONE\tDISCONNECT\n", gid);
                if (x_alive) {
                    srv->clients[px].state = STATE_IN_LOBBY;
                    srv->clients[px].current_game_id = 0;
                    srv->clients[px].pending_game_slot = -1;
                    server_send_payload_str(srv, px, go_payload);
                }
                if (o_alive) {
                    srv->clients[po].state = STATE_IN_LOBBY;
                    srv->clients[po].current_game_id = 0;
                    srv->clients[po].pending_game_slot = -1;
                    server_send_payload_str(srv, po, go_payload);
                }
                server_broadcast_online_list(srv);
                server_free_db_response_mem(resp);
                continue;
            }

            /* Both alive and DB COMMIT succeeded: initialize game & emit GAME_START */
            client_conn_t *cX = &srv->clients[px];
            client_conn_t *cO = &srv->clients[po];
            game_init(&slot->game, gid, cX->fd, cO->fd, cX->user_id, cO->user_id);
            strncpy(slot->game.player_x_name, cX->username, sizeof(slot->game.player_x_name) - 1);
            slot->game.player_x_name[sizeof(slot->game.player_x_name) - 1] = '\0';
            strncpy(slot->game.player_o_name, cO->username, sizeof(slot->game.player_o_name) - 1);
            slot->game.player_o_name[sizeof(slot->game.player_o_name) - 1] = '\0';
            slot->pending_create = false;
            slot->pending_disconnect_idx = -1;
            slot->pending_resign_idx = -1;

            cX->state = STATE_IN_GAME;
            cX->current_game_id = gid;
            cX->pending_game_slot = -1;
            cO->state = STATE_IN_GAME;
            cO->current_game_id = gid;
            cO->pending_game_slot = -1;

            char start_payload[PROTO_MAX_PAYLOAD_SIZE];
            snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tX\t%s\n", gid, cO->username);
            server_send_payload_str(srv, px, start_payload);
            snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tO\t%s\n", gid, cX->username);
            server_send_payload_str(srv, po, start_payload);

            game_log_init(gid, cX->username, cX->user_id, cO->username, cO->user_id);
            server_log_event(stdout, "GAME", "start game=%u px=%s(client=%d) po=%s(client=%d)",
                             gid, cX->username, px, cO->username, po);
            server_broadcast_online_list(srv);
            server_free_db_response_mem(resp);
            continue;
        }

        if (resp->type == DB_REQ_RECORD_MOVE) {
            game_slot_t *slot = server_find_game(srv, resp->game_id);
            if (!slot || !slot->active) {
                server_free_db_response_mem(resp);
                continue;
            }
            slot->pending_move = false;

            int mover_idx = slot->pending_move_idx;
            uint32_t mover_gen = slot->pending_move_gen;
            bool is_x = (slot->pending_move_stone == CELL_X);
            int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
            uint32_t opp_gen = is_x ? slot->player_o_gen : slot->player_x_gen;

            if (resp->status_code != STORAGE_OK) {
                /* DB write failed: do NOT mutate board/turn/seq */
                if (server_client_alive(srv, mover_idx, mover_gen)) {
                    server_send_err_ref(srv, mover_idx, resp->game_id, ERR_DATABASE,
                                        "Database error recording move");
                }
            } else {
                /* DB COMMIT succeeded: apply move, emit ACK/BROADCAST, log, check win/draw */
                game_make_move(&slot->game, slot->pending_move_stone, resp->row, resp->col);

                char payload[PROTO_MAX_PAYLOAD_SIZE];
                if (server_client_alive(srv, mover_idx, mover_gen)) {
                    snprintf(payload, sizeof(payload), "MOVE_ACK\t%u\t%u\t%d\t%d\n",
                             resp->game_id, resp->seq, resp->row, resp->col);
                    server_send_payload_str(srv, mover_idx, payload);
                }
                if (server_client_alive(srv, opp_idx, opp_gen)) {
                    snprintf(payload, sizeof(payload), "MOVE_BROADCAST\t%u\t%u\t%d\t%d\n",
                             resp->game_id, resp->seq, resp->row, resp->col);
                    server_send_payload_str(srv, opp_idx, payload);
                }

                const char *mover_name = is_x ? slot->game.player_x_name : slot->game.player_o_name;
                uint32_t mover_uid = is_x ? slot->game.player_x_id : slot->game.player_o_id;
                game_log_move(resp->game_id, resp->seq, is_x ? "X" : "O",
                              mover_uid, mover_name, resp->row, resp->col);
            }

            /* Handle deferred disconnect, resign, or match conclusion */
            if (slot->pending_disconnect_idx >= 0) {
                int disc_idx = slot->pending_disconnect_idx;
                slot->pending_disconnect_idx = -1;
                slot->pending_resign_idx = -1;
                int win_idx = (disc_idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
                game_manager_conclude(srv, resp->game_id, "DISCONNECT", "DISCONNECT", win_idx, disc_idx, false);
            } else if (slot->pending_resign_idx >= 0) {
                int res_idx = slot->pending_resign_idx;
                slot->pending_resign_idx = -1;
                int win_idx = (res_idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
                game_manager_conclude(srv, resp->game_id, "RESIGN", "RESIGNATION", win_idx, res_idx, false);
            } else if (resp->status_code == STORAGE_OK && slot->game.status == GAME_STATUS_FINISHED) {
                if (slot->game.result == GAME_RESULT_X_WON) {
                    game_manager_conclude(srv, resp->game_id, "WIN", "FIVE_IN_A_ROW",
                                          slot->player_x_idx, slot->player_o_idx, false);
                } else if (slot->game.result == GAME_RESULT_O_WON) {
                    game_manager_conclude(srv, resp->game_id, "WIN", "FIVE_IN_A_ROW",
                                          slot->player_o_idx, slot->player_x_idx, false);
                } else if (slot->game.result == GAME_RESULT_DRAW) {
                    game_manager_conclude(srv, resp->game_id, "DRAW", "BOARD_FULL", -1, -1, true);
                }
            }

            server_free_db_response_mem(resp);
            continue;
        }

        /* Asynchronous game settlement completion */
        if (resp->type == DB_REQ_SETTLE_GAME) {
            game_slot_t *slot = server_find_game(srv, resp->game_id);
            if (!slot || !slot->active) {
                server_free_db_response_mem(resp);
                continue;
            }

            int px = slot->player_x_idx;
            int po = slot->player_o_idx;
            bool x_alive = server_client_alive(srv, px, slot->player_x_gen);
            bool o_alive = server_client_alive(srv, po, slot->player_o_gen);

            if (resp->status_code != STORAGE_OK) {
                slot->pending_settle = false;
                if (x_alive) {
                    server_send_err_ref(srv, px, resp->game_id, ERR_DATABASE, "Database error settling game");
                }
                if (o_alive) {
                    server_send_err_ref(srv, po, resp->game_id, ERR_DATABASE, "Database error settling game");
                }
                server_free_db_response_mem(resp);
                continue;
            }

            slot->settled = true;
            slot->pending_settle = false;
            slot->game.status = GAME_STATUS_FINISHED;

            game_log_conclude(resp->game_id, slot->pending_outcome, slot->pending_reason,
                              slot->pending_winner_uid, slot->pending_winner_name, slot->game.move_count);

            char go_payload[256];
            snprintf(go_payload, sizeof(go_payload), "GAME_OVER\t%u\t%s\t%s\t%s\n",
                     resp->game_id,
                     slot->pending_outcome[0] ? slot->pending_outcome : "UNKNOWN",
                     slot->pending_winner_name[0] ? slot->pending_winner_name : "NONE",
                     slot->pending_reason[0] ? slot->pending_reason : "UNKNOWN");

            if (x_alive) {
                server_send_payload_str(srv, px, go_payload);
                if (resp->px_id > 0) {
                    server_send_stats_update(srv, px, resp->px_id, resp->px_points,
                                             resp->px_wins, resp->px_draws, resp->px_losses);
                }
                if (resp->has_game_log) {
                    server_send_game_log_stream(srv, px, 0, &resp->log_summary,
                                                resp->log_moves, resp->log_move_count);
                }
                srv->clients[px].current_game_id = 0;
                srv->clients[px].state = STATE_IN_LOBBY;
            }
            if (o_alive) {
                server_send_payload_str(srv, po, go_payload);
                if (resp->po_id > 0) {
                    server_send_stats_update(srv, po, resp->po_id, resp->po_points,
                                             resp->po_wins, resp->po_draws, resp->po_losses);
                }
                if (resp->has_game_log) {
                    server_send_game_log_stream(srv, po, 0, &resp->log_summary,
                                                resp->log_moves, resp->log_move_count);
                }
                srv->clients[po].current_game_id = 0;
                srv->clients[po].state = STATE_IN_LOBBY;
            }

            slot->active = false;
            if (srv->active_games_count > 0) {
                srv->active_games_count--;
            }

            server_log_event(stdout, "DB", "settle game=%u outcome=%s reason=%s winner=%s",
                             resp->game_id, slot->pending_outcome, slot->pending_reason, slot->pending_winner_name);
            server_broadcast_online_list(srv);
            server_free_db_response_mem(resp);
            continue;
        }

        int idx = resp->client_idx;
        if (idx < 0 || idx >= SERVER_MAX_CLIENTS) {
            server_free_db_response_mem(resp);
            continue;
        }

        client_conn_t *c = &srv->clients[idx];

        /* Stale result check: verify slot active and generation matches */
        if (c->fd < 0 || c->state == STATE_DISCONNECTED) {
            printf("[*] Stale DB response discarded (client %d already disconnected)\n", idx);
            server_free_db_response_mem(resp);
            continue;
        }
        if (c->generation != resp->generation) {
            printf("[*] Stale DB response discarded (slot %d generation %u != resp generation %u)\n",
                   idx, c->generation, resp->generation);
            server_free_db_response_mem(resp);
            continue;
        }

        if (resp->type == DB_REQ_REGISTER) {
            if (resp->status_code == STORAGE_OK) {
                char extra[64];
                snprintf(extra, sizeof(extra), "%u\t%s", resp->user_id, resp->username);
                server_send_ok(srv, idx, resp->req_id, extra);
            } else if (resp->status_code == STORAGE_ERR_EXISTS) {
                server_send_err_ref(srv, idx, resp->req_id, ERR_USER_EXISTS, "Username already exists");
            } else {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Registration failed");
            }
        } else if (resp->type == DB_REQ_LOGIN) {
            if (resp->status_code == -4) {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error during login");
                server_free_db_response_mem(resp);
                continue;
            }

            auth_throttle_entry_t *th = server_get_or_create_throttle_entry(srv, resp->username);

            if (resp->status_code != 0) {
                /* Login failed: increment failure counter */
                time_t now = time(NULL);
                th->failed_attempts++;
                th->last_attempt_ts = now;
                if (th->failed_attempts >= AUTH_MAX_FAILED_ATTEMPTS) {
                    th->lockout_until = now + AUTH_LOCKOUT_DURATION_SEC;
                    server_send_err_ref(srv, idx, resp->req_id, ERR_AUTH_FAILED,
                                        "Account locked out: 5 consecutive failed attempts. Try again in 30s");
                } else {
                    server_send_err_ref(srv, idx, resp->req_id, ERR_AUTH_FAILED,
                                        "Authentication failed; invalid username or password");
                }
                server_free_db_response_mem(resp);
                continue;
            }

            /* Single active session check */
            bool already_logged_in = false;
            for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
                if (i != idx && srv->clients[i].fd >= 0 &&
                    (srv->clients[i].state == STATE_AUTHENTICATED ||
                     srv->clients[i].state == STATE_IN_LOBBY ||
                     srv->clients[i].state == STATE_IN_INVITE ||
                     srv->clients[i].state == STATE_IN_GAME)) {
                    if (srv->clients[i].user_id == resp->user_id ||
                        strcasecmp(srv->clients[i].username, resp->username) == 0) {
                        already_logged_in = true;
                        break;
                    }
                }
            }

            if (already_logged_in) {
                server_send_err_ref(srv, idx, resp->req_id, ERR_ALREADY_LOGGED_IN,
                                    "Account already logged in");
                server_free_db_response_mem(resp);
                continue;
            }

            /* Login successful: reset throttling counters */
            th->failed_attempts = 0;
            th->lockout_until = 0;

            /* Update client session state */
            c->user_id = resp->user_id;
            snprintf(c->username, sizeof(c->username), "%s", resp->username);
            c->is_guest = false;
            c->state = STATE_IN_LOBBY;

            server_log_event(stdout, "PRESENCE", "login user=%s user_id=%u client=%d req=%u",
                             c->username, c->user_id, idx, resp->req_id);

            char extra[128];
            snprintf(extra, sizeof(extra), "%u\t%d\t%d\t%d\t%d",
                     resp->user_id, resp->points, resp->wins, resp->draws, resp->losses);
            server_send_ok(srv, idx, resp->req_id, extra);

            /* Broadcast updated online list to lobby */
            server_broadcast_online_list(srv);
        } else if (resp->type == DB_REQ_GET_LEADERBOARD) {
            if (resp->status_code == STORAGE_OK) {
                server_send_leaderboard_stream(srv, idx, resp->req_id, resp->lb_total,
                                               resp->lb_offset, resp->lb_entries, resp->lb_count);
            } else {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error reading leaderboard");
            }
        } else if (resp->type == DB_REQ_GET_GAME_LOG) {
            if (resp->status_code == STORAGE_OK && resp->has_game_log) {
                server_send_game_log_stream(srv, idx, resp->req_id, &resp->log_summary,
                                            resp->log_moves, resp->log_move_count);
            } else if (resp->status_code == STORAGE_ERR_NOTFOUND) {
                server_send_err_ref(srv, idx, resp->req_id, ERR_GAME_NOT_FOUND, "Game log not found");
            } else {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error reading game log");
            }
        }

        server_free_db_response_mem(resp);
    }
}

