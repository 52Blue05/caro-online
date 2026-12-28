/* Giữ chỗ cho hai người chơi. Chỉ gửi GAME_START sau khi SQLite tạo ván thành công. */
#include "server_internal.h"
#include <string.h>

/* Tìm ván đang hoạt động theo mã ván. */
game_slot_t *server_find_game(server_t *srv, uint32_t game_id) {
    if (!srv || game_id == 0) return NULL;
    for (size_t i = 0; i < CARO_MAX_GAMES; ++i) {
        if (srv->games[i].active && srv->games[i].game.game_id == game_id) {
            return &srv->games[i];
        }
    }
    return NULL;
}

/* Tìm vị trí trống trong danh sách ván của máy chủ. */
static int server_find_free_game_slot(server_t *srv) {
    if (!srv) return -1;
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        if (!srv->games[i].active) return i;
    }
    return -1;
}

/* Giữ chỗ cho hai người chơi và yêu cầu SQLite tạo ván. */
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

    if (!cX->user_id || !cO->user_id || cX->user_id == cO->user_id) return -1;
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

    cX->state = STATE_IN_GAME;
    cX->current_game_id = 0;
    cX->pending_invite_id = 0;

    cO->state = STATE_IN_GAME;
    cO->current_game_id = 0;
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

    if (server_queue_db_request(srv, &req) != 0) {
        slot->active = false;
        slot->pending_create = false;
        if (srv->active_games_count > 0) srv->active_games_count--;
        cX->state = STATE_IN_LOBBY;
        cO->state = STATE_IN_LOBBY;
        return -1;
    }
    return 0;
}

/* Kiểm tra hai phiên sau khi tạo ván rồi phát GAME_START hoặc hủy ván. */
void game_created(server_t *srv, const db_response_t *resp) {
    int sidx = resp->game_slot_idx;
    if (sidx < 0 || sidx >= CARO_MAX_GAMES) {
        return;
    }
    game_slot_t *slot = &srv->games[sidx];
    if (!slot->active || !slot->pending_create) {
        return;
    }

    int px = slot->player_x_idx;
    int po = slot->player_o_idx;
    bool x_alive = server_client_alive(srv, px, slot->player_x_gen);
    bool o_alive = server_client_alive(srv, po, slot->player_o_gen);

    uint32_t gid = resp->game_id;
    bool failed = resp->status_code != STORAGE_OK || gid == 0;
    if (failed || !x_alive || !o_alive) {
        slot->active = false;
        slot->pending_create = false;
        if (srv->active_games_count) srv->active_games_count--;

        /* Chỉ hủy trong DB nếu đã tạo được ván nhưng một bên vừa rời mạng. */
        if (!failed) {
            db_request_t abort_req = {
                .type = DB_REQ_ABORT_GAME, .client_idx = -1, .game_id = gid,
                .reason = "DISCONNECT_PENDING"
            };
            server_queue_db_request(srv, &abort_req);
        }
        int players[] = {px, po};
        bool alive[] = {x_alive, o_alive};
        for (int i = 0; i < 2; i++) {
            if (!alive[i]) continue;
            int idx = players[i];
            srv->clients[idx].state = STATE_IN_LOBBY;
            srv->clients[idx].current_game_id = 0;
            if (failed) {
                server_send_err(srv, idx, ERR_DATABASE, "Failed to create game in database");
            } else {
                char payload[96];
                snprintf(payload, sizeof(payload), "GAME_OVER\t%u\tABORTED\tNONE\tDISCONNECT\n", gid);
                server_send_payload_str(srv, idx, payload);
            }
        }
        server_broadcast_online_list(srv);
        return;
    }

    /* Cả hai còn kết nối và DB COMMIT thành công: khởi tạo ván và phát GAME_START */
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
    cO->state = STATE_IN_GAME;
    cO->current_game_id = gid;

    char start_payload[PROTO_MAX_PAYLOAD_SIZE];
    snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tX\t%s\n", gid, cO->username);
    server_send_payload_str(srv, px, start_payload);
    snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tO\t%s\n", gid, cX->username);
    server_send_payload_str(srv, po, start_payload);

    clock_start(srv, slot);
    game_log_init(gid, cX->username, cX->user_id, cO->username, cO->user_id);
    server_log_event(stdout, "GAME", "start game=%u px=%s(client=%d) po=%s(client=%d)",
                     gid, cX->username, px, cO->username, po);
    server_broadcast_online_list(srv);
}
