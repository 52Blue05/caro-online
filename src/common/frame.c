/* Khung TCP: 4 byte độ dài theo thứ tự mạng, tiếp theo là payload kết thúc bằng LF. */
#include "protocol.h"
#include <string.h>

/* Thêm độ dài 4 byte và bảo đảm nội dung khung kết thúc bằng LF. */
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

/* Tách một khung hoàn chỉnh và trả số byte đã dùng trong bộ đệm. */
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
