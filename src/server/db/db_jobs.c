/* Chỉ chạy trong worker. Nhận bản sao yêu cầu, không giữ con trỏ tới phiên hay bàn cờ. */
#include "server_internal.h"
#include <string.h>
#include "auth.h"
#include <stdlib.h>

/* Tạo salt, băm mật khẩu và lưu tài khoản mới. */
static void register_user(const db_request_t *req, db_response_t *resp) {
    char salt[AUTH_SALT_STR_SIZE], hash[AUTH_HASH_STR_SIZE];
    if (auth_generate_salt(salt, sizeof(salt)) != AUTH_OK ||
        auth_hash_password(req->password, salt, hash, sizeof(hash)) != AUTH_OK) {
        resp->status_code = STORAGE_ERR_GENERIC;
        return;
    }
    snprintf(resp->username, sizeof(resp->username), "%s", req->username);
    resp->status_code = storage_register_user(req->username, salt, hash, &resp->user_id);
}

/* Xác minh mật khẩu và lấy thành tích của tài khoản. */
static void login_user(const db_request_t *req, db_response_t *resp) {
    char salt[AUTH_SALT_STR_SIZE], hash[AUTH_HASH_STR_SIZE];
    uint32_t uid = 0;
    snprintf(resp->username, sizeof(resp->username), "%s", req->username);
    int rc = storage_get_user_auth(req->username, &uid, salt, sizeof(salt), hash, sizeof(hash));
    if (rc != STORAGE_OK && rc != STORAGE_ERR_NOTFOUND) {
        resp->status_code = LOGIN_DB_ERROR;
        return;
    }
    if (rc == STORAGE_ERR_NOTFOUND || !auth_verify_password(req->password, salt, hash)) {
        resp->status_code = LOGIN_DENIED;
        return;
    }
    char canonical[sizeof(resp->username)];
    if (storage_get_username_by_id(uid, canonical, sizeof(canonical)) == STORAGE_OK)
        snprintf(resp->username, sizeof(resp->username), "%s", canonical);
    storage_get_user_stats(uid, &resp->points, &resp->wins, &resp->draws, &resp->losses);
    resp->user_id = uid;
    resp->status_code = STORAGE_OK;
}

/* Đọc thông tin ván và các nước đi vào phản hồi SQLite. */
static int read_log(db_response_t *resp) {
    resp->log_moves = calloc(STORAGE_MAX_MOVES, sizeof(*resp->log_moves));
    if (!resp->log_moves) return STORAGE_ERR_GENERIC;
    int rc = storage_get_game_log(resp->game_id, &resp->log_summary, resp->log_moves,
                                  STORAGE_MAX_MOVES, &resp->log_move_count);
    resp->has_game_log = rc == STORAGE_OK;
    return rc;
}

/* Chốt ván rồi lấy điểm mới và lịch sử để gửi cho hai người chơi. */
static void settle_game(const db_request_t *req, db_response_t *resp) {
    resp->status_code = storage_settle_game(req->game_id, req->outcome, req->reason,
                                            req->winner_id, req->loser_id, req->is_draw);
    if (resp->status_code != STORAGE_OK) return;
    resp->px_id = req->player_x_id;
    resp->po_id = req->player_o_id;
    storage_get_user_stats(resp->px_id, &resp->px_points, &resp->px_wins,
                           &resp->px_draws, &resp->px_losses);
    storage_get_user_stats(resp->po_id, &resp->po_points, &resp->po_wins,
                           &resp->po_draws, &resp->po_losses);
    /* Không đổi trạng thái giao dịch đã commit nếu không đọc được log để đẩy kèm. */
    read_log(resp);
}

/* Đọc một trang xếp hạng và tổng số tài khoản. */
static void read_ranking(const db_request_t *req, db_response_t *resp) {
    uint32_t cap = req->limit > 512 ? 512 : req->limit;
    if (cap) {
        resp->lb_entries = calloc(cap, sizeof(*resp->lb_entries));
        if (!resp->lb_entries) return;
    }
    resp->lb_offset = req->offset;
    resp->status_code = storage_get_leaderboard(req->limit, req->offset, resp->lb_entries,
                                                cap, &resp->lb_count, &resp->lb_total);
}

/* Chọn thao tác SQLite theo loại yêu cầu và điền kết quả trả về. */
void db_execute(const db_request_t *req, db_response_t *resp) {
    *resp = (db_response_t){
        .req_id = req->req_id, .client_idx = req->client_idx, .generation = req->generation,
        .type = req->type, .game_id = req->game_id, .game_slot_idx = req->game_slot_idx,
        .status_code = STORAGE_ERR_GENERIC
    };
    switch (req->type) {
        case DB_REQ_REGISTER: register_user(req, resp); break;
        case DB_REQ_LOGIN: login_user(req, resp); break;
        case DB_REQ_CREATE_GAME:
            resp->status_code = storage_create_game(req->player_x_id, req->player_o_id, &resp->game_id);
            break;
        case DB_REQ_RECORD_MOVE:
            resp->seq = req->seq;
            resp->row = req->row;
            resp->col = req->col;
            resp->status_code = storage_record_move(req->game_id, req->seq, req->move_user_id,
                                                    req->stone, req->row, req->col);
            break;
        case DB_REQ_SETTLE_GAME: settle_game(req, resp); break;
        case DB_REQ_ABORT_GAME:
            resp->status_code = storage_abort_game(req->game_id, req->reason);
            break;
        case DB_REQ_GET_LEADERBOARD: read_ranking(req, resp); break;
        case DB_REQ_GET_GAME_LOG: resp->status_code = read_log(resp); break;
    }
}
