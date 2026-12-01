#include "protocol.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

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
    { CMD_UNKNOWN,          NULL }
};

proto_cmd_t protocol_cmd_from_str(const char *cmd_str) {
    if (!cmd_str) return CMD_UNKNOWN;
    for (size_t i = 0; CMD_TABLE[i].str != NULL; ++i) {
        if (strcmp(cmd_str, CMD_TABLE[i].str) == 0) {
            return CMD_TABLE[i].cmd;
        }
    }
    return CMD_UNKNOWN;
}

const char *protocol_cmd_to_str(proto_cmd_t cmd) {
    for (size_t i = 0; CMD_TABLE[i].str != NULL; ++i) {
        if (CMD_TABLE[i].cmd == cmd) {
            return CMD_TABLE[i].str;
        }
    }
    return "UNKNOWN";
}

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

int protocol_pack_frame(const char *payload, size_t payload_len,
                        uint8_t *out_buf, size_t max_out, size_t *out_len) {
    if (!payload || !out_buf || !out_len) {
        return PROTO_ERR_INVALID_PARAM;
    }

    if (payload_len == 0) {
        payload_len = strlen(payload);
    }

    if (payload_len == 0) {
        return PROTO_ERR_INVALID_PARAM;
    }

    /* Check whether trailing newline '\n' is needed */
    bool needs_newline = (payload[payload_len - 1] != '\n');
    size_t final_payload_len = payload_len + (needs_newline ? 1 : 0);

    if (final_payload_len > PROTO_MAX_PAYLOAD_SIZE) {
        return PROTO_ERR_PAYLOAD_TOO_LARGE;
    }

    size_t total_len = PROTO_HEADER_SIZE + final_payload_len;
    if (max_out < total_len) {
        return PROTO_ERR_BUFFER_OVERFLOW;
    }

    /* Encode 4-byte length in network byte order (big-endian) */
    uint32_t len_be = htonl((uint32_t)final_payload_len);
    memcpy(out_buf, &len_be, PROTO_HEADER_SIZE);

    /* Copy payload body */
    memcpy(out_buf + PROTO_HEADER_SIZE, payload, payload_len);
    if (needs_newline) {
        out_buf[PROTO_HEADER_SIZE + payload_len] = '\n';
    }

    *out_len = total_len;
    return PROTO_OK;
}

int protocol_unpack_frame(const uint8_t *in_buf, size_t in_len,
                          char *out_payload, size_t max_payload,
                          size_t *out_payload_len, size_t *consumed_bytes) {
    if (!in_buf || !out_payload || !out_payload_len || !consumed_bytes) {
        return PROTO_ERR_INVALID_PARAM;
    }

    *consumed_bytes = 0;
    *out_payload_len = 0;

    /* Need at least 4 bytes for header */
    if (in_len < PROTO_HEADER_SIZE) {
        return PROTO_NEED_MORE_DATA;
    }

    /* Decode big-endian length */
    uint32_t len_be;
    memcpy(&len_be, in_buf, PROTO_HEADER_SIZE);
    uint32_t payload_len = ntohl(len_be);

    /* Zero payload length is invalid in Caro protocol */
    if (payload_len == 0) {
        return PROTO_ERR_INVALID_FRAME;
    }

    /* Safety check against gigantic frames / denial of service */
    if (payload_len > PROTO_MAX_PAYLOAD_SIZE) {
        return PROTO_ERR_PAYLOAD_TOO_LARGE;
    }

    size_t total_frame_len = (size_t)PROTO_HEADER_SIZE + (size_t)payload_len;

    /* Check if complete frame has arrived in input buffer */
    if (in_len < total_frame_len) {
        return PROTO_NEED_MORE_DATA;
    }

    /* Check if caller's output buffer can hold payload + null terminator */
    if (max_payload < (size_t)payload_len + 1) {
        return PROTO_ERR_BUFFER_OVERFLOW;
    }

    /* Extract payload */
    memcpy(out_payload, in_buf + PROTO_HEADER_SIZE, payload_len);
    out_payload[payload_len] = '\0';

    /* Verify payload terminates with newline */
    if (out_payload[payload_len - 1] != '\n') {
        return PROTO_ERR_INVALID_FRAME;
    }

    *out_payload_len = (size_t)payload_len;
    *consumed_bytes = total_frame_len;
    return PROTO_OK;
}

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

/**
 * @brief Strictly parses a non-negative integer string into uint32_t.
 * 
 * Rejects NULL, empty strings, non-digits (including negative sign and whitespace),
 * integer overflow (ERANGE or > UINT32_MAX), and unparsed trailing characters.
 */
static bool parse_strict_uint32(const char *str, uint32_t *out_val) {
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

static int check_formatted_payload(int written, size_t max_out) {
    if (written < 0 || (size_t)written >= max_out) {
        return PROTO_ERR_BUFFER_OVERFLOW;
    }
    if ((size_t)written > PROTO_MAX_PAYLOAD_SIZE) {
        return PROTO_ERR_PAYLOAD_TOO_LARGE;
    }
    return PROTO_OK;
}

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
        case CMD_MOVE:
        case CMD_MOVE_ACK:
        case CMD_MOVE_BROADCAST: {
            if (msg->token_count < 5) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->game_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[2], &msg->seq)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            uint32_t r, c;
            if (!parse_strict_uint32(msg->tokens[3], &r) || r > 14) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[4], &c) || c > 14) {
                return PROTO_ERR_INVALID_PARAM;
            }
            msg->move_row = (int)r;
            msg->move_col = (int)c;
            break;
        }

        case CMD_LOGIN:
        case CMD_REGISTER: {
            if (msg->token_count < 4) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_CHALLENGE: {
            if (msg->token_count < 3) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_ERR: {
            if (msg->token_count < 3) {
                return PROTO_ERR_INVALID_PARAM;
            }
            /* Format: ERR\t<code>\t<message> (3 tokens)
             * or     ERR\t<ref_id>\t<code>\t<message> (>= 4 tokens) */
            if (msg->token_count == 3) {
                uint32_t code_val;
                if (!parse_strict_uint32(msg->tokens[1], &code_val)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
                msg->request_id = 0;
            } else {
                uint32_t code_val;
                if (!parse_strict_uint32(msg->tokens[1], &msg->request_id)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
                if (!parse_strict_uint32(msg->tokens[2], &code_val)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
            }
            break;
        }

        case CMD_OK:
        case CMD_GET_ONLINE:
        case CMD_ONLINE_LIST: {
            if (msg->token_count >= 2) {
                if (!parse_strict_uint32(msg->tokens[1], &msg->request_id)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
            }
            break;
        }

        case CMD_GET_LEADERBOARD: {
            if (msg->token_count < 2) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            msg->data.get_leaderboard.limit = 10;
            msg->data.get_leaderboard.offset = 0;
            if (msg->token_count >= 3) {
                if (!parse_strict_uint32(msg->tokens[2], &msg->data.get_leaderboard.limit)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
            }
            if (msg->token_count >= 4) {
                if (!parse_strict_uint32(msg->tokens[3], &msg->data.get_leaderboard.offset)) {
                    return PROTO_ERR_INVALID_PARAM;
                }
            }
            break;
        }

        case CMD_GET_GAME_LOG: {
            if (msg->token_count < 3) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[2], &msg->game_id) || msg->game_id == 0) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_LEADERBOARD_HDR: {
            if (msg->token_count < 5) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id) ||
                !parse_strict_uint32(msg->tokens[2], &msg->data.leaderboard_hdr.total) ||
                !parse_strict_uint32(msg->tokens[3], &msg->data.leaderboard_hdr.offset) ||
                !parse_strict_uint32(msg->tokens[4], &msg->data.leaderboard_hdr.count)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_LEADERBOARD_ROW: {
            if (msg->token_count < 8) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id) ||
                !parse_strict_uint32(msg->tokens[2], &msg->data.leaderboard_row.rank) ||
                msg->data.leaderboard_row.rank == 0 ||
                msg->tokens[3][0] == '\0' ||
                !parse_strict_uint32(msg->tokens[4], &msg->data.leaderboard_row.points) ||
                !parse_strict_uint32(msg->tokens[5], &msg->data.leaderboard_row.wins) ||
                !parse_strict_uint32(msg->tokens[6], &msg->data.leaderboard_row.draws) ||
                !parse_strict_uint32(msg->tokens[7], &msg->data.leaderboard_row.losses)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            copy_str_field(msg->data.leaderboard_row.username,
                           sizeof(msg->data.leaderboard_row.username),
                           msg->tokens[3]);
            break;
        }

        case CMD_LEADERBOARD_END: {
            if (msg->token_count < 3) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id) ||
                !parse_strict_uint32(msg->tokens[2], &msg->data.leaderboard_end.count)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_GAME_LOG_HDR: {
            if (msg->token_count < 10) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id) ||
                !parse_strict_uint32(msg->tokens[2], &msg->game_id) ||
                msg->game_id == 0 ||
                msg->tokens[3][0] == '\0' ||
                msg->tokens[4][0] == '\0' ||
                msg->tokens[5][0] == '\0' ||
                !parse_strict_uint32(msg->tokens[9], &msg->data.game_log_hdr.total_moves)) {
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
            break;
        }

        case CMD_GAME_LOG_MOVE: {
            if (msg->token_count < 9) {
                return PROTO_ERR_INVALID_PARAM;
            }
            uint32_t r = 0, c = 0;
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id) ||
                !parse_strict_uint32(msg->tokens[2], &msg->game_id) ||
                msg->game_id == 0 ||
                !parse_strict_uint32(msg->tokens[3], &msg->seq) ||
                msg->seq < 1 || msg->seq > 225 ||
                (strcmp(msg->tokens[4], "X") != 0 && strcmp(msg->tokens[4], "O") != 0) ||
                msg->tokens[5][0] == '\0' ||
                !parse_strict_uint32(msg->tokens[6], &r) || r > 14 ||
                !parse_strict_uint32(msg->tokens[7], &c) || c > 14 ||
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
            break;
        }

        case CMD_GAME_LOG_END: {
            if (msg->token_count < 4) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->request_id) ||
                !parse_strict_uint32(msg->tokens[2], &msg->game_id) ||
                msg->game_id == 0 ||
                !parse_strict_uint32(msg->tokens[3], &msg->data.game_log_end.total_moves)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_STATS_UPDATE: {
            if (msg->token_count < 6) {
                return PROTO_ERR_INVALID_PARAM;
            }
            if (!parse_strict_uint32(msg->tokens[1], &msg->data.stats_update.user_id) ||
                msg->data.stats_update.user_id == 0 ||
                !parse_strict_uint32(msg->tokens[2], &msg->data.stats_update.points) ||
                !parse_strict_uint32(msg->tokens[3], &msg->data.stats_update.wins) ||
                !parse_strict_uint32(msg->tokens[4], &msg->data.stats_update.draws) ||
                !parse_strict_uint32(msg->tokens[5], &msg->data.stats_update.losses)) {
                return PROTO_ERR_INVALID_PARAM;
            }
            break;
        }

        case CMD_CHALLENGE_REQ:
        case CMD_CHALLENGE_RESP: {
            if (msg->token_count >= 2) {
                if (!parse_strict_uint32(msg->tokens[1], &msg->request_id)) {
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
                if (!parse_strict_uint32(msg->tokens[1], &msg->game_id)) {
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

int protocol_create_leaderboard_end(uint32_t req_id, uint32_t count,
                                    char *out_payload, size_t max_out) {
    if (!out_payload || max_out == 0) {
        return PROTO_ERR_INVALID_PARAM;
    }
    int written = snprintf(out_payload, max_out, "LEADERBOARD_END\t%u\t%u\n",
                           (unsigned int)req_id, (unsigned int)count);
    return check_formatted_payload(written, max_out);
}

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
