/* Tạo payload cho phản hồi và các chuỗi bản tin nhiều phần. */
#include "protocol.h"
#include <string.h>
#include <stdio.h>

/* Phát hiện TAB hoặc ký tự xuống dòng trong trường văn bản. */
static bool has_invalid_delim(const char *s) {
    if (!s) {
        return false;
    }
    for (const char *p = s; *p != '\0'; ++p) {
        if (*p == '\t' || *p == '\r' || *p == '\n') {
            return true;
        }
    }
    return false;
}

/* Kiểm tra độ dài thông điệp theo sức chứa và giới hạn giao thức. */
static int check_formatted_payload(int written, size_t max_out) {
    if (written < 0 || (size_t)written >= max_out) {
        return PROTO_ERR_BUFFER_OVERFLOW;
    }
    if ((size_t)written > PROTO_MAX_PAYLOAD_SIZE) {
        return PROTO_ERR_PAYLOAD_TOO_LARGE;
    }
    return PROTO_OK;
}

/* Tạo lệnh PING kèm chuỗi cần máy chủ phản hồi. */
int protocol_create_ping(const char *echo_str, char *out_payload, size_t max_out) {
    if (!out_payload || max_out < 6) {
        return PROTO_ERR_INVALID_PARAM;
    }
    const char *payload = echo_str ? echo_str : "";
    int written = snprintf(out_payload, max_out, "PING\t%s\n", payload);
    if (written < 0 || (size_t)written >= max_out) {
        return PROTO_ERR_BUFFER_OVERFLOW;
    }
    return PROTO_OK;
}

/* Tạo phản hồi PONG chứa chuỗi nhận từ PING. */
int protocol_create_pong(const char *echo_str, char *out_payload, size_t max_out) {
    if (!out_payload || max_out < 6) {
        return PROTO_ERR_INVALID_PARAM;
    }
    const char *payload = echo_str ? echo_str : "";
    int written = snprintf(out_payload, max_out, "PONG\t%s\n", payload);
    if (written < 0 || (size_t)written >= max_out) {
        return PROTO_ERR_BUFFER_OVERFLOW;
    }
    return PROTO_OK;
}

/* Tạo thông báo lỗi không kèm mã tham chiếu. */
int protocol_create_err(int err_code, const char *err_msg, char *out_payload, size_t max_out) {
    if (!out_payload || max_out < 8) {
        return PROTO_ERR_INVALID_PARAM;
    }
    const char *msg = err_msg ? err_msg : protocol_err_str(err_code);
    int written = snprintf(out_payload, max_out, "ERR\t%d\t%s\n", err_code, msg);
    if (written < 0 || (size_t)written >= max_out) {
        return PROTO_ERR_BUFFER_OVERFLOW;
    }
    return PROTO_OK;
}

/* Tạo phần mở đầu của một trang xếp hạng. */
int protocol_create_leaderboard_hdr(uint32_t req_id, uint32_t total,
                                    uint32_t offset, uint32_t count,
                                    char *out_payload, size_t max_out) {
    if (!out_payload || max_out == 0) {
        return PROTO_ERR_INVALID_PARAM;
    }
    int written = snprintf(out_payload, max_out, "LEADERBOARD_HDR\t%u\t%u\t%u\t%u\n",
                           (unsigned int)req_id, (unsigned int)total,
                           (unsigned int)offset, (unsigned int)count);
    return check_formatted_payload(written, max_out);
}

/* Tạo một dòng xếp hạng với tên, điểm và thành tích. */
int protocol_create_leaderboard_row(uint32_t req_id, uint32_t rank,
                                    const char *username, uint32_t points,
                                    uint32_t wins, uint32_t draws,
                                    uint32_t losses, char *out_payload,
                                    size_t max_out) {
    if (!out_payload || max_out == 0 || rank == 0 ||
        !username || username[0] == '\0' || has_invalid_delim(username)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    int written = snprintf(out_payload, max_out,
                           "LEADERBOARD_ROW\t%u\t%u\t%s\t%u\t%u\t%u\t%u\n",
                           (unsigned int)req_id, (unsigned int)rank, username,
                           (unsigned int)points, (unsigned int)wins,
                           (unsigned int)draws, (unsigned int)losses);
    return check_formatted_payload(written, max_out);
}

/* Tạo thông báo kết thúc trang xếp hạng kèm số dòng. */
int protocol_create_leaderboard_end(uint32_t req_id, uint32_t count,
                                    char *out_payload, size_t max_out) {
    if (!out_payload || max_out == 0) {
        return PROTO_ERR_INVALID_PARAM;
    }
    int written = snprintf(out_payload, max_out, "LEADERBOARD_END\t%u\t%u\n",
                           (unsigned int)req_id, (unsigned int)count);
    return check_formatted_payload(written, max_out);
}

/* Tạo phần mở đầu lịch sử với hai người chơi, kết quả và số nước. */
int protocol_create_game_log_hdr(uint32_t req_id, uint32_t game_id,
                                 const char *player_x, const char *player_o,
                                 const char *status, const char *outcome,
                                 const char *winner, const char *reason,
                                 uint32_t total_moves, char *out_payload,
                                 size_t max_out) {
    if (!out_payload || max_out == 0 || game_id == 0 ||
        !player_x || player_x[0] == '\0' || has_invalid_delim(player_x) ||
        !player_o || player_o[0] == '\0' || has_invalid_delim(player_o) ||
        !status || status[0] == '\0' || has_invalid_delim(status) ||
        has_invalid_delim(outcome) || has_invalid_delim(winner) ||
        has_invalid_delim(reason)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    const char *out_str = (outcome && outcome[0] != '\0') ? outcome : "NONE";
    const char *win_str = (winner && winner[0] != '\0') ? winner : "NONE";
    const char *rsn_str = (reason && reason[0] != '\0') ? reason : "NONE";
    int written = snprintf(out_payload, max_out,
                           "GAME_LOG_HDR\t%u\t%u\t%s\t%s\t%s\t%s\t%s\t%s\t%u\n",
                           (unsigned int)req_id, (unsigned int)game_id,
                           player_x, player_o, status, out_str, win_str,
                           rsn_str, (unsigned int)total_moves);
    return check_formatted_payload(written, max_out);
}

/* Tạo bản ghi một nước đi để gửi trong lịch sử ván đấu. */
int protocol_create_game_log_move(uint32_t req_id, uint32_t game_id,
                                  uint32_t seq, const char *stone,
                                  const char *username, int row, int col,
                                  const char *created_at, char *out_payload,
                                  size_t max_out) {
    if (!out_payload || max_out == 0 || game_id == 0 ||
        seq < 1 || seq > 225 ||
        !stone || (strcmp(stone, "X") != 0 && strcmp(stone, "O") != 0) ||
        !username || username[0] == '\0' || has_invalid_delim(username) ||
        row < 0 || row > 14 || col < 0 || col > 14 ||
        has_invalid_delim(created_at)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    const char *ts_str = (created_at && created_at[0] != '\0') ? created_at : "N/A";
    int written = snprintf(out_payload, max_out,
                           "GAME_LOG_MOVE\t%u\t%u\t%u\t%s\t%s\t%d\t%d\t%s\n",
                           (unsigned int)req_id, (unsigned int)game_id,
                           (unsigned int)seq, stone, username, row, col, ts_str);
    return check_formatted_payload(written, max_out);
}

/* Tạo thông báo kết thúc lịch sử kèm mã ván và tổng số nước. */
int protocol_create_game_log_end(uint32_t req_id, uint32_t game_id,
                                 uint32_t total_moves, char *out_payload,
                                 size_t max_out) {
    if (!out_payload || max_out == 0 || game_id == 0) {
        return PROTO_ERR_INVALID_PARAM;
    }
    int written = snprintf(out_payload, max_out, "GAME_LOG_END\t%u\t%u\t%u\n",
                           (unsigned int)req_id, (unsigned int)game_id,
                           (unsigned int)total_moves);
    return check_formatted_payload(written, max_out);
}

/* Tạo thông báo cập nhật điểm và thành tích của một tài khoản. */
int protocol_create_stats_update(uint32_t user_id, uint32_t points,
                                 uint32_t wins, uint32_t draws,
                                 uint32_t losses, char *out_payload,
                                 size_t max_out) {
    if (!out_payload || max_out == 0 || user_id == 0) {
        return PROTO_ERR_INVALID_PARAM;
    }
    int written = snprintf(out_payload, max_out,
                           "STATS_UPDATE\t%u\t%u\t%u\t%u\t%u\n",
                           (unsigned int)user_id, (unsigned int)points,
                           (unsigned int)wins, (unsigned int)draws,
                           (unsigned int)losses);
    return check_formatted_payload(written, max_out);
}
