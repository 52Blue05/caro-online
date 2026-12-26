/* Tên lệnh, mã lỗi và các hàm dùng chung để đọc trường dữ liệu. */
#include "protocol.h"
#include <string.h>
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>

/* Command string mapping table */
typedef struct {
    proto_cmd_t cmd;
    const char *str;
} cmd_map_t;

static const cmd_map_t CMD_TABLE[] = {
    { CMD_PING,             "PING" },
    { CMD_PONG,             "PONG" },
    { CMD_ERR,              "ERR" },
    { CMD_REGISTER,         "REGISTER" },
    { CMD_LOGIN,            "LOGIN" },
    { CMD_OK,               "OK" },
    { CMD_GET_ONLINE,       "GET_ONLINE" },
    { CMD_ONLINE_LIST,      "ONLINE_LIST" },
    { CMD_CHALLENGE,        "CHALLENGE" },
    { CMD_CHALLENGE_REQ,    "CHALLENGE_REQ" },
    { CMD_CHALLENGE_RESP,   "CHALLENGE_RESP" },
    { CMD_CHALLENGE_END,    "CHALLENGE_END" },
    { CMD_GAME_START,       "GAME_START" },
    { CMD_MOVE,             "MOVE" },
    { CMD_MOVE_ACK,         "MOVE_ACK" },
    { CMD_MOVE_BROADCAST,   "MOVE_BROADCAST" },
    { CMD_RESIGN,           "RESIGN" },
    { CMD_OFFER_DRAW,       "OFFER_DRAW" },
    { CMD_DRAW_RESP,        "DRAW_RESP" },
    { CMD_GAME_OVER,        "GAME_OVER" },
    { CMD_GET_LEADERBOARD,  "GET_LEADERBOARD" },
    { CMD_GET_GAME_LOG,     "GET_GAME_LOG" },
    { CMD_LEADERBOARD_HDR,  "LEADERBOARD_HDR" },
    { CMD_LEADERBOARD_ROW,  "LEADERBOARD_ROW" },
    { CMD_LEADERBOARD_END,  "LEADERBOARD_END" },
    { CMD_GAME_LOG_HDR,     "GAME_LOG_HDR" },
    { CMD_GAME_LOG_MOVE,    "GAME_LOG_MOVE" },
    { CMD_GAME_LOG_END,     "GAME_LOG_END" },
    { CMD_STATS_UPDATE,     "STATS_UPDATE" },
    { CMD_CLOCK,            "CLOCK" },
    { CMD_UNKNOWN,          NULL }
};

/* Tra mã lệnh theo tên nhận trên mạng. */
proto_cmd_t protocol_cmd_from_str(const char *cmd_str) {
    if (!cmd_str) return CMD_UNKNOWN;
    for (size_t i = 0; CMD_TABLE[i].str != NULL; ++i) {
        if (strcmp(cmd_str, CMD_TABLE[i].str) == 0) {
            return CMD_TABLE[i].cmd;
        }
    }
    return CMD_UNKNOWN;
}

/* Đổi mã lệnh nội bộ thành tên dùng trong giao thức. */
const char *protocol_cmd_to_str(proto_cmd_t cmd) {
    for (size_t i = 0; CMD_TABLE[i].str != NULL; ++i) {
        if (CMD_TABLE[i].cmd == cmd) {
            return CMD_TABLE[i].str;
        }
    }
    return "UNKNOWN";
}

/* Tra thông báo mặc định theo mã lỗi Caro. */
const char *protocol_err_str(int err_code) {
    switch (err_code) {
        case ERR_OK:                  return "OK";
        case ERR_BAD_FRAME:           return "Bad frame format or invalid framing header";
        case ERR_UNKNOWN_CMD:         return "Unknown command";
        case ERR_INVALID_PARAM:       return "Invalid parameter(s)";
        case ERR_PAYLOAD_TOO_LARGE:   return "Payload exceeds maximum allowed size";
        case ERR_UNAUTHORIZED:        return "Unauthorized action; login required";
        case ERR_AUTH_FAILED:         return "Authentication failed; invalid username or password";
        case ERR_USER_EXISTS:         return "Username already exists";
        case ERR_ALREADY_LOGGED_IN:   return "Account is already logged in elsewhere";
        case ERR_USER_NOT_FOUND:      return "Target user not found";
        case ERR_USER_BUSY:           return "Target user is currently busy or in a match";
        case ERR_INVITE_EXPIRED:      return "Challenge invitation expired (30s timeout)";
        case ERR_INVITE_INVALID:      return "Invalid or non-existent challenge invitation";
        case ERR_NOT_IN_GAME:         return "User is not currently in an active game";
        case ERR_NOT_YOUR_TURN:       return "Not your turn to make a move";
        case ERR_INVALID_MOVE:        return "Invalid move: coordinate out of bounds or cell occupied";
        case ERR_SEQ_MISMATCH:        return "Sequence number mismatch; out of sync";
        case ERR_GAME_NOT_FOUND:      return "Game ID not found";
        case ERR_INTERNAL_SERVER:     return "Internal server error";
        case ERR_DATABASE:            return "Database operation failed";
        default:                      return "Unknown error";
    }
}

/* Tách nội dung thông điệp thành các trường ngăn bởi ký tự TAB. */
int protocol_tokenize(const char *payload, size_t payload_len,
                      char tokens[PROTO_MAX_TOKENS][PROTO_MAX_TOKEN_LEN],
                      int *token_count) {
    if (!payload || !tokens || !token_count) {
        return PROTO_ERR_INVALID_PARAM;
    }

    *token_count = 0;

    if (payload_len == 0) {
        payload_len = strlen(payload);
    }

    if (payload_len == 0) {
        return PROTO_ERR_INVALID_FRAME;
    }

    /* Strip trailing '\r' and '\n' */
    size_t clean_len = payload_len;
    while (clean_len > 0 && (payload[clean_len - 1] == '\n' || payload[clean_len - 1] == '\r')) {
        clean_len--;
    }

    if (clean_len == 0) {
        return PROTO_ERR_INVALID_FRAME;
    }

    size_t token_idx = 0;
    size_t char_idx = 0;

    for (size_t i = 0; i < clean_len; ++i) {
        char c = payload[i];

        if (c == '\t') {
            /* Terminate current token */
            tokens[token_idx][char_idx] = '\0';
            token_idx++;
            char_idx = 0;

            if (token_idx >= PROTO_MAX_TOKENS) {
                break;
            }
        } else {
            if (char_idx < PROTO_MAX_TOKEN_LEN - 1) {
                tokens[token_idx][char_idx++] = c;
            }
            /* Silently truncate token if exceeding MAX_TOKEN_LEN */
        }
    }

    /* Terminate final token */
    if (token_idx < PROTO_MAX_TOKENS) {
        tokens[token_idx][char_idx] = '\0';
        token_idx++;
    }

    *token_count = (int)token_idx;
    return PROTO_OK;
}

/* Kiểm tra chuỗi chữ số và chuyển thành số nguyên 32 bit không dấu. */
bool protocol_parse_uint32(const char *str, uint32_t *out_val) {
    if (!str || *str == '\0') {
        return false;
    }
    for (const char *p = str; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p)) {
            return false;
        }
    }
    errno = 0;
    char *endptr = NULL;
    unsigned long long val = strtoull(str, &endptr, 10);
    if (errno == ERANGE || endptr == str || *endptr != '\0') {
        return false;
    }
    if (val > (unsigned long long)UINT32_MAX) {
        return false;
    }
    if (out_val) {
        *out_val = (uint32_t)val;
    }
    return true;
}
