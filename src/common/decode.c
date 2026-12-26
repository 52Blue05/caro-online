/* Giải mã payload đã đủ khung. Chỉ kiểm tra cú pháp; luật lượt chơi thuộc về server. */
#include "protocol.h"
#include <string.h>

/* Chép trường văn bản theo sức chứa của vùng đích và thêm ký tự kết thúc. */
static void copy_str_field(char *dst, size_t dst_sz, const char *src) {
    if (!dst || dst_sz == 0) {
        return;
    }
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t len = strlen(src);
    if (len >= dst_sz) {
        len = dst_sz - 1;
    }
    memcpy(dst, src, len);
    dst[len] = '\0';
}

/* Đọc mã ván, thứ tự nước đi và tọa độ từ thông điệp đi quân. */
static int parse_move(protocol_msg_t *msg) {
    if (msg->token_count < 5) {
        return PROTO_ERR_INVALID_PARAM;
    }
    if (!protocol_parse_uint32(msg->tokens[1], &msg->game_id)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    if (!protocol_parse_uint32(msg->tokens[2], &msg->seq)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    uint32_t r, c;
    if (!protocol_parse_uint32(msg->tokens[3], &r) || r > 14) {
        return PROTO_ERR_INVALID_PARAM;
    }
    if (!protocol_parse_uint32(msg->tokens[4], &c) || c > 14) {
        return PROTO_ERR_INVALID_PARAM;
    }
    msg->move_row = (int)r;
    msg->move_col = (int)c;
    return PROTO_OK;
}

/* Đọc lỗi có hoặc không có mã tham chiếu. */
static int parse_err(protocol_msg_t *msg) {
    if (msg->token_count < 3) {
        return PROTO_ERR_INVALID_PARAM;
    }
    /* Format: ERR\t<code>\t<message> (3 tokens)
     * or     ERR\t<ref_id>\t<code>\t<message> (>= 4 tokens) */
    if (msg->token_count == 3) {
        uint32_t code_val;
        if (!protocol_parse_uint32(msg->tokens[1], &code_val)) {
            return PROTO_ERR_INVALID_PARAM;
        }
        msg->request_id = 0;
    } else {
        uint32_t code_val;
        if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
            return PROTO_ERR_INVALID_PARAM;
        }
        if (!protocol_parse_uint32(msg->tokens[2], &code_val)) {
            return PROTO_ERR_INVALID_PARAM;
        }
    }
    return PROTO_OK;
}

/* Đọc mã yêu cầu và tham số phân trang bảng xếp hạng. */
static int parse_ranking_request(protocol_msg_t *msg) {
    if (msg->token_count < 2) {
        return PROTO_ERR_INVALID_PARAM;
    }
    if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    msg->data.get_leaderboard.limit = 10;
    msg->data.get_leaderboard.offset = 0;
    if (msg->token_count >= 3) {
        if (!protocol_parse_uint32(msg->tokens[2], &msg->data.get_leaderboard.limit)) {
            return PROTO_ERR_INVALID_PARAM;
        }
    }
    if (msg->token_count >= 4) {
        if (!protocol_parse_uint32(msg->tokens[3], &msg->data.get_leaderboard.offset)) {
            return PROTO_ERR_INVALID_PARAM;
        }
    }
    return PROTO_OK;
}

/* Đọc thứ hạng, tên và thành tích của một người chơi. */
static int parse_ranking_row(protocol_msg_t *msg) {
    if (msg->token_count < 8) {
        return PROTO_ERR_INVALID_PARAM;
    }
    if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
        !protocol_parse_uint32(msg->tokens[2], &msg->data.leaderboard_row.rank) ||
        msg->data.leaderboard_row.rank == 0 ||
        msg->tokens[3][0] == '\0' ||
        !protocol_parse_uint32(msg->tokens[4], &msg->data.leaderboard_row.points) ||
        !protocol_parse_uint32(msg->tokens[5], &msg->data.leaderboard_row.wins) ||
        !protocol_parse_uint32(msg->tokens[6], &msg->data.leaderboard_row.draws) ||
        !protocol_parse_uint32(msg->tokens[7], &msg->data.leaderboard_row.losses)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    copy_str_field(msg->data.leaderboard_row.username,
                   sizeof(msg->data.leaderboard_row.username),
                   msg->tokens[3]);
    return PROTO_OK;
}

/* Đọc thông tin chung của ván từ phần đầu lịch sử. */
static int parse_log_header(protocol_msg_t *msg) {
    if (msg->token_count < 10) {
        return PROTO_ERR_INVALID_PARAM;
    }
    if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
        !protocol_parse_uint32(msg->tokens[2], &msg->game_id) ||
        msg->game_id == 0 ||
        msg->tokens[3][0] == '\0' ||
        msg->tokens[4][0] == '\0' ||
        msg->tokens[5][0] == '\0' ||
        !protocol_parse_uint32(msg->tokens[9], &msg->data.game_log_hdr.total_moves)) {
        return PROTO_ERR_INVALID_PARAM;
    }
    copy_str_field(msg->data.game_log_hdr.player_x,
                   sizeof(msg->data.game_log_hdr.player_x), msg->tokens[3]);
    copy_str_field(msg->data.game_log_hdr.player_o,
                   sizeof(msg->data.game_log_hdr.player_o), msg->tokens[4]);
    copy_str_field(msg->data.game_log_hdr.status,
                   sizeof(msg->data.game_log_hdr.status), msg->tokens[5]);
    copy_str_field(msg->data.game_log_hdr.outcome,
                   sizeof(msg->data.game_log_hdr.outcome), msg->tokens[6]);
    copy_str_field(msg->data.game_log_hdr.winner,
                   sizeof(msg->data.game_log_hdr.winner), msg->tokens[7]);
    copy_str_field(msg->data.game_log_hdr.reason,
                   sizeof(msg->data.game_log_hdr.reason), msg->tokens[8]);
    return PROTO_OK;
}

/* Kiểm tra và đọc một nước trong lịch sử ván đấu. */
static int parse_log_move(protocol_msg_t *msg) {
    if (msg->token_count < 9) {
        return PROTO_ERR_INVALID_PARAM;
    }
    uint32_t r = 0, c = 0;
    if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
        !protocol_parse_uint32(msg->tokens[2], &msg->game_id) ||
        msg->game_id == 0 ||
        !protocol_parse_uint32(msg->tokens[3], &msg->seq) ||
        msg->seq < 1 || msg->seq > 225 ||
        (strcmp(msg->tokens[4], "X") != 0 && strcmp(msg->tokens[4], "O") != 0) ||
        msg->tokens[5][0] == '\0' ||
        !protocol_parse_uint32(msg->tokens[6], &r) || r > 14 ||
        !protocol_parse_uint32(msg->tokens[7], &c) || c > 14 ||
        msg->tokens[8][0] == '\0') {
        return PROTO_ERR_INVALID_PARAM;
    }
    msg->move_row = (int)r;
    msg->move_col = (int)c;
    copy_str_field(msg->data.game_log_move.stone,
                   sizeof(msg->data.game_log_move.stone), msg->tokens[4]);
    copy_str_field(msg->data.game_log_move.username,
                   sizeof(msg->data.game_log_move.username), msg->tokens[5]);
    copy_str_field(msg->data.game_log_move.created_at,
                   sizeof(msg->data.game_log_move.created_at), msg->tokens[8]);
    return PROTO_OK;
}

/* Tách trường, nhận diện lệnh và phân tích nội dung theo loại thông điệp. */
int protocol_parse_msg(const char *payload, size_t payload_len, protocol_msg_t *msg) {
    if (!payload || !msg) {
        return PROTO_ERR_INVALID_PARAM;
    }

    memset(msg, 0, sizeof(*msg));
    msg->move_row = -1;
    msg->move_col = -1;

    if (payload_len == 0) {
        payload_len = strlen(payload);
    }

    /* Copy raw payload (stripping trailing newline) */
    size_t copy_len = payload_len;
    while (copy_len > 0 && (payload[copy_len - 1] == '\n' || payload[copy_len - 1] == '\r')) {
        copy_len--;
    }

    if (copy_len > PROTO_MAX_PAYLOAD_SIZE) {
        copy_len = PROTO_MAX_PAYLOAD_SIZE;
    }
    memcpy(msg->raw_payload, payload, copy_len);
    msg->raw_payload[copy_len] = '\0';
    msg->raw_payload_len = copy_len;

    int tok_res = protocol_tokenize(payload, payload_len, msg->tokens, &msg->token_count);
    if (tok_res != PROTO_OK || msg->token_count < 1) {
        return PROTO_ERR_INVALID_FRAME;
    }

    /* First token is always command name */
    size_t tok0_len = strlen(msg->tokens[0]);
    if (tok0_len >= sizeof(msg->cmd_str)) {
        tok0_len = sizeof(msg->cmd_str) - 1;
    }
    memcpy(msg->cmd_str, msg->tokens[0], tok0_len);
    msg->cmd_str[tok0_len] = '\0';
    msg->cmd = protocol_cmd_from_str(msg->cmd_str);

    /* Command-specific parsing and strict validation of extended fields */
    switch (msg->cmd) {
        case CMD_CLOCK:
            if (msg->token_count != 5 ||
                !protocol_parse_uint32(msg->tokens[1], &msg->game_id) || !msg->game_id ||
                !protocol_parse_uint32(msg->tokens[2], &msg->data.clock.x_ms) ||
                !protocol_parse_uint32(msg->tokens[3], &msg->data.clock.o_ms) ||
                strlen(msg->tokens[4]) != 1 || !strchr("XO-", msg->tokens[4][0]))
                return PROTO_ERR_INVALID_PARAM;
            msg->data.clock.active = msg->tokens[4][0];
            return PROTO_OK;
        case CMD_MOVE:
        case CMD_MOVE_ACK:
        case CMD_MOVE_BROADCAST:
            return parse_move(msg);
        case CMD_ERR:
            return parse_err(msg);
        case CMD_GET_LEADERBOARD:
            return parse_ranking_request(msg);
        case CMD_LEADERBOARD_ROW:
            return parse_ranking_row(msg);
        case CMD_GAME_LOG_HDR:
            return parse_log_header(msg);
        case CMD_GAME_LOG_MOVE:
            return parse_log_move(msg);
        case CMD_LOGIN:
        case CMD_REGISTER: {
            if (msg->token_count < 4) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_CHALLENGE: {
            if (msg->token_count < 3) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_OK:
        case CMD_GET_ONLINE:
        case CMD_ONLINE_LIST: {
            if (msg->token_count >= 2) {
                if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
            }
            break;
        }

        case CMD_GET_GAME_LOG: {
            if (msg->token_count < 3) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[2], &msg->game_id) || msg->game_id == 0) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_LEADERBOARD_HDR: {
            if (msg->token_count < 5) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
                !protocol_parse_uint32(msg->tokens[2], &msg->data.leaderboard_hdr.total) ||
                !protocol_parse_uint32(msg->tokens[3], &msg->data.leaderboard_hdr.offset) ||
                !protocol_parse_uint32(msg->tokens[4], &msg->data.leaderboard_hdr.count)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_LEADERBOARD_END: {
            if (msg->token_count < 3) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
                !protocol_parse_uint32(msg->tokens[2], &msg->data.leaderboard_end.count)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_GAME_LOG_END: {
            if (msg->token_count < 4) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id) ||
                !protocol_parse_uint32(msg->tokens[2], &msg->game_id) ||
                msg->game_id == 0 ||
                !protocol_parse_uint32(msg->tokens[3], &msg->data.game_log_end.total_moves)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_STATS_UPDATE: {
            if (msg->token_count < 6) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!protocol_parse_uint32(msg->tokens[1], &msg->data.stats_update.user_id) ||
                msg->data.stats_update.user_id == 0 ||
                !protocol_parse_uint32(msg->tokens[2], &msg->data.stats_update.points) ||
                !protocol_parse_uint32(msg->tokens[3], &msg->data.stats_update.wins) ||
                !protocol_parse_uint32(msg->tokens[4], &msg->data.stats_update.draws) ||
                !protocol_parse_uint32(msg->tokens[5], &msg->data.stats_update.losses)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_CHALLENGE_END:
            if (msg->token_count != 3 ||
                !protocol_parse_uint32(msg->tokens[1], &msg->request_id) || !msg->request_id ||
                (strcmp(msg->tokens[2], "EXPIRED") && strcmp(msg->tokens[2], "CANCELLED")))
                return PROTO_ERR_INVALID_PARAM;
            break;
        case CMD_CHALLENGE_REQ:
        case CMD_CHALLENGE_RESP: {
            if (msg->token_count >= 2) {
                if (!protocol_parse_uint32(msg->tokens[1], &msg->request_id)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
            }
            break;
        }

        case CMD_GAME_START:
        case CMD_RESIGN:
        case CMD_OFFER_DRAW:
        case CMD_DRAW_RESP:
        case CMD_GAME_OVER: {
            if (msg->token_count >= 2) {
                if (!protocol_parse_uint32(msg->tokens[1], &msg->game_id)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
            }
            break;
        }

        default:
            break;
    }

    return PROTO_OK;
}
