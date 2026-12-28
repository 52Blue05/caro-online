/* Chốt ván đúng một lần; trả người chơi về sảnh sau khi lưu kết quả. */
#include "server_internal.h"
#include <string.h>

/* Chuẩn bị kết quả ván và yêu cầu SQLite chốt điểm một lần. */
int game_manager_conclude(server_t *srv, uint32_t game_id, const char *outcome,
                          const char *reason, int winner_idx, int loser_idx, bool is_draw) {
    if (!srv || game_id == 0) return -1;

    game_slot_t *slot = server_find_game(srv, game_id);
    if (!slot) return -1;

    /* 1. Cơ chế bảo vệ tính nhất quán: kết luận ván chỉ được thực thi một lần */
    if (slot->settled || slot->pending_settle) {
        printf("[*] Game %u already settled or pending commit (idempotent no-op)\n", game_id);
        return 0;
    }

    /* 2. Xác định mã và tên người thắng, người thua */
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

    /* Ván dùng cơ sở dữ liệu đã xác thực: trì hoãn GAME_OVER và LOBBY đến khi DB COMMIT */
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

/* Ghi nhận người rời ván và kiểm tra cả hai có rời trong ba giây không. */
void game_manager_handle_disconnect(server_t *srv, int disconnected_idx) {
    if (!srv || disconnected_idx < 0 || disconnected_idx >= SERVER_MAX_CLIENTS) return;
    client_conn_t *c = &srv->clients[disconnected_idx];
    if (c->current_game_id == 0) return;

    uint32_t gid = c->current_game_id;
    game_slot_t *slot = server_find_game(srv, gid);
    if (!slot || slot->settled || slot->pending_settle) return;

    int64_t now = server_current_time_ms();
    if (clock_expired(srv, slot, now)) return;
    if (slot->pending_disconnect_idx < 0) {
        slot->pending_disconnect_idx = disconnected_idx;
        slot->disconnect_deadline_ms = now + 3000;
        /* Đang ghi MOVE thì đồng hồ đã dừng, tránh trừ thời gian lần thứ hai. */
        if (!slot->pending_move) clock_pause(srv, slot, now);
    } else if (slot->pending_disconnect_idx != disconnected_idx &&
               now <= slot->disconnect_deadline_ms) {
        slot->both_disconnected = true;
    }
}

/* Hủy ván nếu cả hai rời đúng hạn hoặc xử thắng cho người còn lại. */
void game_check_disconnects(server_t *srv) {
    int64_t now = server_current_time_ms();
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        game_slot_t *slot = &srv->games[i];
        if (!slot->active || slot->pending_create || slot->pending_move ||
            slot->pending_settle || slot->settled || slot->pending_disconnect_idx < 0)
            continue;
        uint32_t gid = slot->game.game_id;
        if (slot->both_disconnected) {
            db_request_t req = {
                .type = DB_REQ_ABORT_GAME, .game_id = gid, .client_idx = -1,
                .reason = "BOTH_DISCONNECTED"
            };
            snprintf(slot->pending_outcome, sizeof(slot->pending_outcome), "ABORTED");
            snprintf(slot->pending_reason, sizeof(slot->pending_reason), "%s", req.reason);
            snprintf(slot->pending_winner_name, sizeof(slot->pending_winner_name), "NONE");
            slot->pending_winner_uid = 0;
            slot->pending_settle = server_queue_db_request(srv, &req) == 0;
        } else if (now >= slot->disconnect_deadline_ms) {
            int loser = slot->pending_disconnect_idx;
            int winner = loser == slot->player_x_idx ? slot->player_o_idx : slot->player_x_idx;
            game_manager_conclude(srv, gid, "DISCONNECT", "DISCONNECT", winner, loser, false);
        }
    }
}

/* Gửi điểm và thành tích mới cho người chơi. */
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

/* Xử lý kết quả chốt ván và đưa các phiên còn kết nối về sảnh. */
void game_settled(server_t *srv, const db_response_t *resp) {
    game_slot_t *slot = server_find_game(srv, resp->game_id);
    if (!slot || !slot->active) {
        return;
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
        return;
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
}
