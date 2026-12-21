/* Đóng khung một lần tại đây trước khi đưa phản hồi vào hàng đợi TX. */
#include "server_internal.h"
#include <string.h>

/* Đóng khung chuỗi phản hồi và xếp vào bộ đệm gửi. */
int server_send_payload_str(server_t *srv, int idx, const char *payload) {
    if (!srv || !payload || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    uint8_t frame[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t len = 0;
    if (protocol_pack_frame(payload, strlen(payload), frame, sizeof(frame), &len) != PROTO_OK)
        return -1;
    return server_queue_send(srv, idx, frame, len);
}

/* Báo lỗi cho máy khách khi không có mã tham chiếu. */
int server_send_err(server_t *srv, int idx, int err_code, const char *reason) {
    return server_send_err_ref(srv, idx, 0, err_code, reason);
}

/* Gửi lỗi kèm mã tham chiếu nếu có. */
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
    return server_send_payload_str(srv, idx, err_payload);
}

/* Xác nhận yêu cầu thành công và gửi thêm dữ liệu nếu có. */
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
    return server_send_payload_str(srv, idx, ok_payload);
}

/* Gửi lịch sử ván theo thứ tự tiêu đề, từng nước và thông báo kết thúc. */
void server_send_game_log_stream(server_t *srv, int idx, uint32_t req_id,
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

/* Gửi một trang xếp hạng dưới dạng nhiều khung liên tiếp. */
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

/* Trả kết quả truy vấn bảng điểm, lịch sử hoặc lỗi tương ứng. */
void server_send_query_result(server_t *srv, const db_response_t *resp) {
    int idx = resp->client_idx;
    if (resp->type == DB_REQ_GET_LEADERBOARD) {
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
}
