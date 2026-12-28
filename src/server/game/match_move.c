/* MOVE: kiểm tra lượt và ô → đợi SQLite → cập nhật bàn cờ và báo cho hai bên. */
#include "server_internal.h"
#include <string.h>

/* Kiểm tra người chơi, lượt, số thứ tự và ô cờ trước khi yêu cầu lưu. */
int game_manager_handle_move(server_t *srv, int idx, uint32_t game_id, uint32_t seq, int row, int col) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];

    /* Bước 1: Kiểm tra trạng thái phiên */
    if (c->state != STATE_IN_GAME || c->current_game_id != game_id || game_id == 0) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Not currently in this game");
    }

    game_slot_t *slot = server_find_game(srv, game_id);
    if (!slot || !slot->active || slot->pending_create || slot->settled ||
        slot->pending_settle || slot->game.status != GAME_STATUS_IN_PROGRESS) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Game not found or finished");
    }

    if (slot->pending_disconnect_idx >= 0)
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Opponent disconnected, awaiting result");

    if (slot->pending_move) {
        return server_send_err_ref(srv, idx, game_id, ERR_DATABASE, "Previous move pending DB commit");
    }

    int64_t now = server_current_time_ms();
    if (clock_expired(srv, slot, now)) return 0;

    /* Bước 2: Kiểm tra người chơi thuộc ván đấu */
    bool is_x = (slot->player_x_idx == idx && slot->player_x_gen == c->generation);
    bool is_o = (slot->player_o_idx == idx && slot->player_o_gen == c->generation);
    if (!is_x && !is_o) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Player not assigned to this match");
    }

    /* Bước 3: Kiểm tra đúng lượt */
    caro_cell_t mover_stone = is_x ? CELL_X : CELL_O;
    if (slot->game.current_turn != mover_stone) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_YOUR_TURN, "Not your turn");
    }

    /* Bước 4: Kiểm tra số thứ tự nước đi */
    if (seq != slot->game.expected_seq) {
        return server_send_err_ref(srv, idx, game_id, ERR_SEQ_MISMATCH, "Sequence number mismatch");
    }

    /* Bước 5: Kiểm tra tọa độ nằm trong phạm vi [0..14] */
    if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Coordinates out of bounds");
    }

    /* Bước 6: Kiểm tra ô cờ còn trống */
    if (slot->game.board[row][col] != CELL_EMPTY) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Cell is already occupied");
    }

    /* Chưa đổi lượt ở bước này: nếu ghi lỗi, người chơi được thử lại. */
    slot->pending_move = true;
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
    clock_pause(srv, slot, now);
    return 0;
}

/* Chỉ đặt quân và báo cho hai bên khi SQLite đã lưu nước đi thành công. */
void move_recorded(server_t *srv, const db_response_t *resp) {
    game_slot_t *slot = server_find_game(srv, resp->game_id);
    if (!slot || !slot->active) {
        return;
    }
    slot->pending_move = false;

    int mover_idx = slot->pending_move_idx;
    uint32_t mover_gen = slot->pending_move_gen;
    bool is_x = (slot->pending_move_stone == CELL_X);
    int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
    uint32_t opp_gen = is_x ? slot->player_o_gen : slot->player_x_gen;

    if (resp->status_code != STORAGE_OK) {
        /* Ghi cơ sở dữ liệu thất bại: KHÔNG thay đổi bàn cờ, lượt hoặc số thứ tự */
        if (server_client_alive(srv, mover_idx, mover_gen)) {
            server_send_err_ref(srv, mover_idx, resp->game_id, ERR_DATABASE,
                                "Database error recording move");
        }
    } else {
        /* COMMIT cơ sở dữ liệu thành công: áp dụng nước đi, gửi ACK/PHÁT TIN, ghi nhật ký, kiểm tra thắng/hòa */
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

    /* Trừ thời gian suy nghĩ, loại thời gian chờ SQLite và xử lý ngắt kết nối. */
    if (slot->game.status == GAME_STATUS_IN_PROGRESS && !slot->pending_settle &&
        slot->pending_disconnect_idx < 0 && slot->pending_resign_idx < 0) {
        clock_resume(srv, slot);
    }

    /* Nước đi thắng đã được ghi thành công được ưu tiên xử lý trước.
       Vòng lặp sự kiện sẽ kiểm tra ngắt kết nối đang chờ sau khi luồng worker hoàn tất nước đi này. */
    if (slot->pending_resign_idx >= 0 && slot->game.status != GAME_STATUS_FINISHED) {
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
}
