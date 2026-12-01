#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "protocol.h"

static int g_tests_run = 0;
static int g_tests_passed = 0;

#define TEST_ASSERT(cond, msg) do { \
    g_tests_run++; \
    if (!(cond)) { \
        printf("[-] FAIL: %s (line %d): %s\n", __func__, __LINE__, msg); \
    } else { \
        g_tests_passed++; \
        printf("[+] PASS: %s: %s\n", __func__, msg); \
    } \
} while(0)

/* Test 1: Standard Packing */
static void test_pack_frame_basic(void) {
    uint8_t out_buf[128];
    size_t out_len = 0;
    const char *payload = "PING\t12345\n";
    size_t payload_len = strlen(payload);

    int res = protocol_pack_frame(payload, payload_len, out_buf, sizeof(out_buf), &out_len);
    TEST_ASSERT(res == PROTO_OK, "Packing valid payload succeeds");
    TEST_ASSERT(out_len == PROTO_HEADER_SIZE + payload_len, "Output length matches header + payload");

    /* Verify big-endian length header */
    uint32_t len_be;
    memcpy(&len_be, out_buf, 4);
    uint32_t decoded_len = ntohl(len_be);
    TEST_ASSERT(decoded_len == (uint32_t)payload_len, "Decoded big-endian header matches payload length");

    /* Verify payload bytes */
    TEST_ASSERT(memcmp(out_buf + 4, payload, payload_len) == 0, "Payload bytes match verbatim");
}

/* Test 2: Packing adds missing newline automatically */
static void test_pack_frame_auto_newline(void) {
    uint8_t out_buf[128];
    size_t out_len = 0;
    const char *payload_no_nl = "PING\ttest";
    size_t raw_len = strlen(payload_no_nl);

    int res = protocol_pack_frame(payload_no_nl, raw_len, out_buf, sizeof(out_buf), &out_len);
    TEST_ASSERT(res == PROTO_OK, "Packing payload without newline succeeds");
    TEST_ASSERT(out_len == PROTO_HEADER_SIZE + raw_len + 1, "Output length accounts for added newline");

    uint32_t len_be;
    memcpy(&len_be, out_buf, 4);
    uint32_t decoded_len = ntohl(len_be);
    TEST_ASSERT(decoded_len == (uint32_t)(raw_len + 1), "Header includes added newline in length");
    TEST_ASSERT(out_buf[out_len - 1] == '\n', "Last byte is newline");
}

/* Test 3: Unpacking complete single frame */
static void test_unpack_frame_complete(void) {
    uint8_t wire[64];
    size_t wire_len = 0;
    protocol_pack_frame("PONG\t12345\n", 0, wire, sizeof(wire), &wire_len);

    char out_payload[64];
    size_t out_payload_len = 0;
    size_t consumed = 0;

    int res = protocol_unpack_frame(wire, wire_len, out_payload, sizeof(out_payload), &out_payload_len, &consumed);
    TEST_ASSERT(res == PROTO_OK, "Unpacking complete frame succeeds");
    TEST_ASSERT(consumed == wire_len, "Consumed bytes equals total wire length");
    TEST_ASSERT(strcmp(out_payload, "PONG\t12345\n") == 0, "Extracted payload content matches");
    TEST_ASSERT(out_payload_len == strlen("PONG\t12345\n"), "Extracted length matches");
}

/* Test 4: Partial frame handling (< 4 bytes header) */
static void test_unpack_partial_header(void) {
    uint8_t wire[64];
    size_t wire_len = 0;
    protocol_pack_frame("PING\tpartial\n", 0, wire, sizeof(wire), &wire_len);

    char out_payload[64];
    size_t out_payload_len = 0;
    size_t consumed = 0;

    /* Feed only 1, 2, 3 bytes */
    for (size_t partial_len = 1; partial_len < PROTO_HEADER_SIZE; ++partial_len) {
        int res = protocol_unpack_frame(wire, partial_len, out_payload, sizeof(out_payload), &out_payload_len, &consumed);
        TEST_ASSERT(res == PROTO_NEED_MORE_DATA, "Header < 4 bytes returns PROTO_NEED_MORE_DATA");
        TEST_ASSERT(consumed == 0, "No bytes consumed when header incomplete");
    }
}

/* Test 5: Partial frame handling (Header complete, payload incomplete) */
static void test_unpack_partial_payload(void) {
    uint8_t wire[64];
    size_t wire_len = 0;
    protocol_pack_frame("PING\tpartial_body\n", 0, wire, sizeof(wire), &wire_len);

    char out_payload[64];
    size_t out_payload_len = 0;
    size_t consumed = 0;

    /* Feed header + half of payload */
    size_t partial_len = PROTO_HEADER_SIZE + 4;
    int res = protocol_unpack_frame(wire, partial_len, out_payload, sizeof(out_payload), &out_payload_len, &consumed);
    TEST_ASSERT(res == PROTO_NEED_MORE_DATA, "Incomplete payload returns PROTO_NEED_MORE_DATA");
    TEST_ASSERT(consumed == 0, "No bytes consumed when payload incomplete");
}

/* Test 6: Coalesced frames (multiple frames back-to-back in input buffer) */
static void test_unpack_coalesced_frames(void) {
    uint8_t wire[256];
    size_t len1 = 0, len2 = 0;

    protocol_pack_frame("PING\tframe1\n", 0, wire, sizeof(wire), &len1);
    protocol_pack_frame("PONG\tframe2\n", 0, wire + len1, sizeof(wire) - len1, &len2);
    size_t total_wire = len1 + len2;

    char out_payload[128];
    size_t out_payload_len = 0;
    size_t consumed = 0;

    /* Unpack Frame 1 */
    int res1 = protocol_unpack_frame(wire, total_wire, out_payload, sizeof(out_payload), &out_payload_len, &consumed);
    TEST_ASSERT(res1 == PROTO_OK, "First coalesced frame unpacked successfully");
    TEST_ASSERT(consumed == len1, "First frame consumed exact length of frame 1");
    TEST_ASSERT(strcmp(out_payload, "PING\tframe1\n") == 0, "First frame payload matches");

    /* Advance buffer by consumed bytes */
    const uint8_t *next_ptr = wire + consumed;
    size_t remaining_bytes = total_wire - consumed;

    /* Unpack Frame 2 */
    int res2 = protocol_unpack_frame(next_ptr, remaining_bytes, out_payload, sizeof(out_payload), &out_payload_len, &consumed);
    TEST_ASSERT(res2 == PROTO_OK, "Second coalesced frame unpacked successfully");
    TEST_ASSERT(consumed == len2, "Second frame consumed exact length of frame 2");
    TEST_ASSERT(strcmp(out_payload, "PONG\tframe2\n") == 0, "Second frame payload matches");
    TEST_ASSERT(remaining_bytes - consumed == 0, "All bytes in coalesced stream processed");
}

/* Test 7: Malformed frame without trailing newline rejected */
static void test_unpack_missing_newline_rejected(void) {
    uint8_t wire[32];
    uint32_t len = 5;
    uint32_t len_be = htonl(len);
    memcpy(wire, &len_be, 4);
    memcpy(wire + 4, "HELLO", 5); /* No '\n' */

    char out_payload[32];
    size_t out_payload_len = 0;
    size_t consumed = 0;

    int res = protocol_unpack_frame(wire, 4 + len, out_payload, sizeof(out_payload), &out_payload_len, &consumed);
    TEST_ASSERT(res == PROTO_ERR_INVALID_FRAME, "Frame without trailing newline returns PROTO_ERR_INVALID_FRAME");
}

/* Test 8: Gigantic frame length rejected */
static void test_unpack_gigantic_frame_rejected(void) {
    uint8_t wire[8];
    uint32_t bad_len = 1000000; /* Exceeds 65536 */
    uint32_t len_be = htonl(bad_len);
    memcpy(wire, &len_be, 4);

    char out_payload[32];
    size_t out_payload_len = 0;
    size_t consumed = 0;

    int res = protocol_unpack_frame(wire, 8, out_payload, sizeof(out_payload), &out_payload_len, &consumed);
    TEST_ASSERT(res == PROTO_ERR_PAYLOAD_TOO_LARGE, "Oversized frame length returns PROTO_ERR_PAYLOAD_TOO_LARGE");
}

/* Test 9: Tokenization and message parsing */
static void test_parse_msg_various(void) {
    protocol_msg_t msg;

    /* Test PING */
    int res = protocol_parse_msg("PING\t1731770000\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "Parse PING succeeds");
    TEST_ASSERT(msg.cmd == CMD_PING, "Identified CMD_PING");
    TEST_ASSERT(msg.token_count == 2, "PING has 2 tokens");
    TEST_ASSERT(strcmp(msg.tokens[1], "1731770000") == 0, "PING token 1 matches");

    /* Test ERR */
    res = protocol_parse_msg("ERR\t101\tUnknown command\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "Parse ERR succeeds");
    TEST_ASSERT(msg.cmd == CMD_ERR, "Identified CMD_ERR");
    TEST_ASSERT(msg.token_count == 3, "ERR has 3 tokens");
    TEST_ASSERT(strcmp(msg.tokens[1], "101") == 0, "ERR code matches 101");
    TEST_ASSERT(strcmp(msg.tokens[2], "Unknown command") == 0, "ERR msg matches");

    /* Test MOVE with game_id and seq */
    res = protocol_parse_msg("MOVE\t42\t7\t8\t9\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "Parse MOVE succeeds");
    TEST_ASSERT(msg.cmd == CMD_MOVE, "Identified CMD_MOVE");
    TEST_ASSERT(msg.game_id == 42, "Parsed game_id == 42");
    TEST_ASSERT(msg.seq == 7, "Parsed seq == 7");
    TEST_ASSERT(strcmp(msg.tokens[3], "8") == 0, "Parsed x == 8");
    TEST_ASSERT(strcmp(msg.tokens[4], "9") == 0, "Parsed y == 9");
    TEST_ASSERT(msg.move_row == 8, "Parsed move_row == 8");
    TEST_ASSERT(msg.move_col == 9, "Parsed move_col == 9");

    /* Test LOGIN with request_id */
    res = protocol_parse_msg("LOGIN\t1001\talice\tsecret\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "Parse LOGIN succeeds");
    TEST_ASSERT(msg.cmd == CMD_LOGIN, "Identified CMD_LOGIN");
    TEST_ASSERT(msg.request_id == 1001, "Parsed request_id == 1001");
    TEST_ASSERT(strcmp(msg.tokens[2], "alice") == 0, "Parsed username == alice");
}

/* Test 10: Helper functions */
static void test_helpers(void) {
    char buf[128];

    protocol_create_ping("hello", buf, sizeof(buf));
    TEST_ASSERT(strcmp(buf, "PING\thello\n") == 0, "create_ping produces correct string");

    protocol_create_pong("hello", buf, sizeof(buf));
    TEST_ASSERT(strcmp(buf, "PONG\thello\n") == 0, "create_pong produces correct string");

    protocol_create_err(ERR_NOT_YOUR_TURN, NULL, buf, sizeof(buf));
    TEST_ASSERT(strstr(buf, "ERR\t401\t") != NULL, "create_err uses default message for 401");

    const char *err_str = protocol_err_str(ERR_BAD_FRAME);
    TEST_ASSERT(err_str != NULL && strlen(err_str) > 0, "protocol_err_str returns valid string");
}

/* Test 11: Missing required tokens rejected */
static void test_parse_msg_missing_tokens(void) {
    protocol_msg_t msg;

    /* CMD_MOVE requires at least 5 tokens */
    TEST_ASSERT(protocol_parse_msg("MOVE\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with 1 token rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with 2 tokens rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with 3 tokens rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with 4 tokens rejected");

    /* CMD_LOGIN and CMD_REGISTER require at least 4 tokens */
    TEST_ASSERT(protocol_parse_msg("LOGIN\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "LOGIN with 1 token rejected");
    TEST_ASSERT(protocol_parse_msg("LOGIN\t1001\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "LOGIN with 2 tokens rejected");
    TEST_ASSERT(protocol_parse_msg("LOGIN\t1001\talice\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "LOGIN with 3 tokens rejected");
    TEST_ASSERT(protocol_parse_msg("REGISTER\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "REGISTER with 1 token rejected");
    TEST_ASSERT(protocol_parse_msg("REGISTER\t1001\talice\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "REGISTER with 3 tokens rejected");

    /* CMD_CHALLENGE requires at least 3 tokens */
    TEST_ASSERT(protocol_parse_msg("CHALLENGE\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "CHALLENGE with 1 token rejected");
    TEST_ASSERT(protocol_parse_msg("CHALLENGE\t1001\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "CHALLENGE with 2 tokens rejected");

    /* CMD_ERR requires at least 3 tokens */
    TEST_ASSERT(protocol_parse_msg("ERR\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "ERR with 1 token rejected");
    TEST_ASSERT(protocol_parse_msg("ERR\t101\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "ERR with 2 tokens rejected");
}

/* Test 12: Integer overflow rejected */
static void test_parse_msg_integer_overflow(void) {
    protocol_msg_t msg;

    /* game_id > UINT32_MAX (4294967296) */
    TEST_ASSERT(protocol_parse_msg("MOVE\t4294967296\t1\t7\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with game_id > UINT32_MAX rejected");

    /* seq extreme overflow (> ULLONG_MAX / ERANGE) */
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t99999999999999999999999999999999\t7\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with seq overflow (ERANGE) rejected");

    /* request_id 5 billion > UINT32_MAX */
    TEST_ASSERT(protocol_parse_msg("LOGIN\t5000000000\talice\tsecret\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "LOGIN with request_id = 5000000000 rejected");

    /* Exact boundary UINT32_MAX (4294967295) should succeed */
    int res = protocol_parse_msg("MOVE\t4294967295\t4294967295\t7\t7\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "MOVE with UINT32_MAX values succeeds");
    TEST_ASSERT(msg.game_id == 4294967295U, "game_id parsed as UINT32_MAX");
    TEST_ASSERT(msg.seq == 4294967295U, "seq parsed as UINT32_MAX");
}

/* Test 13: Negative numbers rejected */
static void test_parse_msg_negative_numbers(void) {
    protocol_msg_t msg;

    TEST_ASSERT(protocol_parse_msg("MOVE\t-1\t1\t7\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Negative game_id rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t-100\t7\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Negative seq rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t-1\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Negative row rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t7\t-5\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Negative col rejected");
    TEST_ASSERT(protocol_parse_msg("LOGIN\t-1\talice\tsecret\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Negative request_id rejected");
    TEST_ASSERT(protocol_parse_msg("ERR\t-101\tNegative error\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Negative error code rejected");
}

/* Test 14: Non-numeric strings rejected */
static void test_parse_msg_non_numeric(void) {
    protocol_msg_t msg;

    TEST_ASSERT(protocol_parse_msg("MOVE\tabc\t1\t7\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Non-numeric game_id rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\txyz\t7\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Non-numeric seq rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\trow\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Non-numeric row rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t7\tcol\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Non-numeric col rejected");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t12a\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Trailing alphanumeric row rejected");
    TEST_ASSERT(protocol_parse_msg("LOGIN\tabc\talice\tsecret\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Non-numeric request_id rejected");
    TEST_ASSERT(protocol_parse_msg("ERR\tbad_code\tBad\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "Non-numeric ERR code rejected");
}

/* Test 15: Out-of-range Caro board coordinates (0..14) */
static void test_parse_msg_out_of_range_coords(void) {
    protocol_msg_t msg;

    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t15\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with row 15 rejected (board is 15x15, valid is 0..14)");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t7\t15\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with col 15 rejected (board is 15x15, valid is 0..14)");
    TEST_ASSERT(protocol_parse_msg("MOVE\t1\t1\t100\t7\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "MOVE with row 100 rejected");

    /* Boundary 0 and 14 must pass */
    int res = protocol_parse_msg("MOVE\t1\t1\t0\t0\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "MOVE with (0,0) succeeds");
    TEST_ASSERT(msg.move_row == 0 && msg.move_col == 0, "Parsed (0,0) correctly");

    res = protocol_parse_msg("MOVE\t1\t1\t14\t14\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "MOVE with (14,14) succeeds");
    TEST_ASSERT(msg.move_row == 14 && msg.move_col == 14, "Parsed (14,14) correctly");
}

/* Test 16: Oversized payload header (> 4096) immediately rejected */
static void test_unpack_oversized_payload_header(void) {
    uint8_t wire[8];
    char out_payload[32];
    size_t out_len = 0;
    size_t consumed = 0;

    /* 4097 bytes header (exceeds PROTO_MAX_PAYLOAD_SIZE 4096) */
    uint32_t len_4097 = htonl(4097);
    memcpy(wire, &len_4097, 4);
    int res = protocol_unpack_frame(wire, 4, out_payload, sizeof(out_payload), &out_len, &consumed);
    TEST_ASSERT(res == PROTO_ERR_PAYLOAD_TOO_LARGE,
                "Header declaring 4097 bytes rejected immediately with PROTO_ERR_PAYLOAD_TOO_LARGE");

    /* 5000 bytes header */
    uint32_t len_5000 = htonl(5000);
    memcpy(wire, &len_5000, 4);
    res = protocol_unpack_frame(wire, 4, out_payload, sizeof(out_payload), &out_len, &consumed);
    TEST_ASSERT(res == PROTO_ERR_PAYLOAD_TOO_LARGE,
                "Header declaring 5000 bytes rejected immediately with PROTO_ERR_PAYLOAD_TOO_LARGE");

    /* 65536 bytes header */
    uint32_t len_65536 = htonl(65536);
    memcpy(wire, &len_65536, 4);
    res = protocol_unpack_frame(wire, 4, out_payload, sizeof(out_payload), &out_len, &consumed);
    TEST_ASSERT(res == PROTO_ERR_PAYLOAD_TOO_LARGE,
                "Header declaring 65536 bytes rejected immediately with PROTO_ERR_PAYLOAD_TOO_LARGE");

    /* Exactly 4096 bytes header: valid length, waiting for payload */
    uint32_t len_4096 = htonl(4096);
    memcpy(wire, &len_4096, 4);
    res = protocol_unpack_frame(wire, 4, out_payload, sizeof(out_payload), &out_len, &consumed);
    TEST_ASSERT(res == PROTO_NEED_MORE_DATA,
                "Header declaring exactly 4096 bytes accepted as valid, returns PROTO_NEED_MORE_DATA");
}

/* Test 17: 3-token and 4-token ERR message parsing */
static void test_parse_msg_err_formats(void) {
    protocol_msg_t msg;

    /* 3-token: ERR\t<code>\t<message>\n */
    int res = protocol_parse_msg("ERR\t402\tInvalid move\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "3-token ERR succeeds");
    TEST_ASSERT(msg.cmd == CMD_ERR, "Parsed CMD_ERR");
    TEST_ASSERT(msg.token_count == 3, "token_count is 3");
    TEST_ASSERT(msg.request_id == 0, "request_id is 0 for 3-token ERR");
    TEST_ASSERT(strcmp(msg.tokens[1], "402") == 0, "Error code is 402");
    TEST_ASSERT(strcmp(msg.tokens[2], "Invalid move") == 0, "Error msg is 'Invalid move'");

    /* 4-token: ERR\t<ref_id>\t<code>\t<message>\n */
    res = protocol_parse_msg("ERR\t1001\t201\tAuthentication failed\n", 0, &msg);
    TEST_ASSERT(res == PROTO_OK, "4-token ERR succeeds");
    TEST_ASSERT(msg.cmd == CMD_ERR, "Parsed CMD_ERR");
    TEST_ASSERT(msg.token_count == 4, "token_count is 4");
    TEST_ASSERT(msg.request_id == 1001, "Parsed ref_id (request_id) == 1001");
    TEST_ASSERT(strcmp(msg.tokens[2], "201") == 0, "Error code is 201");
    TEST_ASSERT(strcmp(msg.tokens[3], "Authentication failed") == 0, "Error msg is 'Authentication failed'");
}

/* Test 18: ONLINE_LIST supports 25 and 64 online users without truncation */
static void test_online_list_many_users(void) {
    char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
    uint8_t wire[PROTO_HEADER_SIZE + PROTO_MAX_PAYLOAD_SIZE + 16];
    char unpacked[PROTO_MAX_PAYLOAD_SIZE + 1];
    protocol_msg_t msg;

    /* 25 users -> 3 + 25 = 28 tokens */
    int pos = snprintf(payload, sizeof(payload), "ONLINE_LIST\t42\t25");
    for (int i = 1; i <= 25; ++i) {
        pos += snprintf(payload + pos, sizeof(payload) - (size_t)pos, "\tuser%02d:LOBBY", i);
    }
    snprintf(payload + pos, sizeof(payload) - (size_t)pos, "\n");

    size_t wire_len = 0, out_len = 0, consumed = 0;
    TEST_ASSERT(protocol_pack_frame(payload, 0, wire, sizeof(wire), &wire_len) == PROTO_OK,
                "Pack 25-user ONLINE_LIST succeeds");
    TEST_ASSERT(protocol_unpack_frame(wire, wire_len, unpacked, sizeof(unpacked), &out_len, &consumed) == PROTO_OK,
                "Unpack 25-user ONLINE_LIST succeeds");
    TEST_ASSERT(protocol_parse_msg(unpacked, out_len, &msg) == PROTO_OK,
                "Parse 25-user ONLINE_LIST succeeds");
    TEST_ASSERT(msg.cmd == CMD_ONLINE_LIST && msg.request_id == 42,
                "25-user ONLINE_LIST command and request_id match");
    TEST_ASSERT(msg.token_count == 28, "25-user ONLINE_LIST has all 28 tokens (no truncation at 16)");
    TEST_ASSERT(strcmp(msg.tokens[27], "user25:LOBBY") == 0, "25th user token intact");

    /* 64 users -> 3 + 64 = 67 tokens */
    pos = snprintf(payload, sizeof(payload), "ONLINE_LIST\t99\t64");
    for (int i = 1; i <= 64; ++i) {
        pos += snprintf(payload + pos, sizeof(payload) - (size_t)pos, "\tp%02d:IN_GAME", i);
    }
    snprintf(payload + pos, sizeof(payload) - (size_t)pos, "\n");

    TEST_ASSERT(protocol_pack_frame(payload, 0, wire, sizeof(wire), &wire_len) == PROTO_OK,
                "Pack 64-user ONLINE_LIST succeeds within 4096 bytes");
    TEST_ASSERT(protocol_unpack_frame(wire, wire_len, unpacked, sizeof(unpacked), &out_len, &consumed) == PROTO_OK,
                "Unpack 64-user ONLINE_LIST succeeds");
    TEST_ASSERT(protocol_parse_msg(unpacked, out_len, &msg) == PROTO_OK,
                "Parse 64-user ONLINE_LIST succeeds");
    TEST_ASSERT(msg.token_count == 67, "64-user ONLINE_LIST has all 67 tokens");
    TEST_ASSERT(strcmp(msg.tokens[66], "p64:IN_GAME") == 0, "64th user token intact");

    /* Exceeding PROTO_MAX_TOKENS stays safely bounded */
    pos = snprintf(payload, sizeof(payload), "ONLINE_LIST\t100\t90");
    for (int i = 1; i <= 90; ++i) {
        pos += snprintf(payload + pos, sizeof(payload) - (size_t)pos, "\tu%02d:L", i);
    }
    snprintf(payload + pos, sizeof(payload) - (size_t)pos, "\n");
    TEST_ASSERT(protocol_parse_msg(payload, 0, &msg) == PROTO_OK,
                "Over-max-token ONLINE_LIST does not crash or overflow");
    TEST_ASSERT(msg.token_count == PROTO_MAX_TOKENS,
                "Token count safely capped at PROTO_MAX_TOKENS");
}

/* Test 19: Leaderboard Protocol Roundtrips & Validation */
static void test_leaderboard_protocol(void) {
    protocol_msg_t msg;
    char buf[512];
    uint8_t wire[1024];
    char unpacked[512];
    size_t wire_len = 0, out_len = 0, consumed = 0;

    /* GET_LEADERBOARD with defaults and explicit limit/offset */
    TEST_ASSERT(protocol_parse_msg("GET_LEADERBOARD\t10\n", 0, &msg) == PROTO_OK &&
                msg.cmd == CMD_GET_LEADERBOARD && msg.request_id == 10 &&
                msg.data.get_leaderboard.limit == 10 && msg.data.get_leaderboard.offset == 0,
                "GET_LEADERBOARD defaults limit=10, offset=0");
    TEST_ASSERT(protocol_parse_msg("GET_LEADERBOARD\t11\t25\t50\n", 0, &msg) == PROTO_OK &&
                msg.request_id == 11 && msg.data.get_leaderboard.limit == 25 &&
                msg.data.get_leaderboard.offset == 50,
                "GET_LEADERBOARD parses explicit limit=25, offset=50");
    TEST_ASSERT(protocol_parse_msg("GET_LEADERBOARD\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "GET_LEADERBOARD missing req_id rejected");
    TEST_ASSERT(protocol_parse_msg("GET_LEADERBOARD\t11\t-5\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "GET_LEADERBOARD negative limit rejected");

    /* LEADERBOARD_HDR roundtrip */
    TEST_ASSERT(protocol_create_leaderboard_hdr(11, 100, 20, 10, buf, sizeof(buf)) == PROTO_OK,
                "Create LEADERBOARD_HDR succeeds");
    TEST_ASSERT(protocol_pack_frame(buf, 0, wire, sizeof(wire), &wire_len) == PROTO_OK &&
                protocol_unpack_frame(wire, wire_len, unpacked, sizeof(unpacked), &out_len, &consumed) == PROTO_OK &&
                protocol_parse_msg(unpacked, out_len, &msg) == PROTO_OK,
                "LEADERBOARD_HDR frame roundtrip succeeds");
    TEST_ASSERT(msg.cmd == CMD_LEADERBOARD_HDR && msg.request_id == 11 &&
                msg.data.leaderboard_hdr.total == 100 &&
                msg.data.leaderboard_hdr.offset == 20 &&
                msg.data.leaderboard_hdr.count == 10,
                "LEADERBOARD_HDR parsed fields match");

    /* LEADERBOARD_ROW roundtrip */
    TEST_ASSERT(protocol_create_leaderboard_row(11, 1, "alice", 15, 5, 0, 1, buf, sizeof(buf)) == PROTO_OK,
                "Create LEADERBOARD_ROW succeeds");
    TEST_ASSERT(protocol_parse_msg(buf, 0, &msg) == PROTO_OK &&
                msg.cmd == CMD_LEADERBOARD_ROW && msg.request_id == 11 &&
                msg.data.leaderboard_row.rank == 1 &&
                strcmp(msg.data.leaderboard_row.username, "alice") == 0 &&
                msg.data.leaderboard_row.points == 15 &&
                msg.data.leaderboard_row.wins == 5 &&
                msg.data.leaderboard_row.draws == 0 &&
                msg.data.leaderboard_row.losses == 1,
                "LEADERBOARD_ROW parsed fields match");

    /* LEADERBOARD_END roundtrip */
    TEST_ASSERT(protocol_create_leaderboard_end(11, 10, buf, sizeof(buf)) == PROTO_OK,
                "Create LEADERBOARD_END succeeds");
    TEST_ASSERT(protocol_parse_msg(buf, 0, &msg) == PROTO_OK &&
                msg.cmd == CMD_LEADERBOARD_END && msg.request_id == 11 &&
                msg.data.leaderboard_end.count == 10,
                "LEADERBOARD_END parsed fields match");

    /* Rejections & injection & buffer overflow */
    TEST_ASSERT(protocol_create_leaderboard_row(11, 0, "alice", 0, 0, 0, 0, buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_leaderboard_row rank=0 rejected");
    TEST_ASSERT(protocol_create_leaderboard_row(11, 1, "", 0, 0, 0, 0, buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_leaderboard_row empty username rejected");
    TEST_ASSERT(protocol_create_leaderboard_row(11, 1, "bad\tuser", 0, 0, 0, 0, buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_leaderboard_row TAB injection rejected");
    TEST_ASSERT(protocol_create_leaderboard_row(11, 1, "alice", 0, 0, 0, 0, buf, 8) == PROTO_ERR_BUFFER_OVERFLOW,
                "create_leaderboard_row small buffer returns PROTO_ERR_BUFFER_OVERFLOW");
    TEST_ASSERT(protocol_parse_msg("LEADERBOARD_ROW\t11\t0\talice\t1\t0\t0\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse LEADERBOARD_ROW rank=0 rejected");
    TEST_ASSERT(protocol_parse_msg("LEADERBOARD_ROW\t11\t1\t\t1\t0\t0\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse LEADERBOARD_ROW empty username rejected");
    TEST_ASSERT(protocol_parse_msg("LEADERBOARD_ROW\t11\t1\talice\t4294967296\t0\t0\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse LEADERBOARD_ROW points overflow rejected");
    TEST_ASSERT(protocol_parse_msg("LEADERBOARD_HDR\t11\t10\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse LEADERBOARD_HDR missing tokens rejected");
    TEST_ASSERT(protocol_parse_msg("LEADERBOARD_END\t11\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse LEADERBOARD_END missing tokens rejected");
}

/* Test 20: Game Log Protocol Roundtrips & Validation */
static void test_game_log_protocol(void) {
    protocol_msg_t msg;
    char buf[512];

    /* GET_GAME_LOG */
    TEST_ASSERT(protocol_parse_msg("GET_GAME_LOG\t77\t5\n", 0, &msg) == PROTO_OK &&
                msg.cmd == CMD_GET_GAME_LOG && msg.request_id == 77 && msg.game_id == 5,
                "GET_GAME_LOG parses req_id=77, game_id=5");
    TEST_ASSERT(protocol_parse_msg("GET_GAME_LOG\t77\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "GET_GAME_LOG game_id=0 rejected");
    TEST_ASSERT(protocol_parse_msg("GET_GAME_LOG\t77\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "GET_GAME_LOG missing game_id rejected");

    /* GAME_LOG_HDR: server push req_id=0 with NULL optional fields -> NONE */
    TEST_ASSERT(protocol_create_game_log_hdr(0, 5, "alice", "bob", "ONGOING",
                                             NULL, "", NULL, 0, buf, sizeof(buf)) == PROTO_OK,
                "Create GAME_LOG_HDR with req_id=0 and NULL/empty optionals succeeds");
    TEST_ASSERT(strstr(buf, "\tNONE\tNONE\tNONE\t0\n") != NULL,
                "Optional NULL/empty fields normalized to NONE");
    TEST_ASSERT(protocol_parse_msg(buf, 0, &msg) == PROTO_OK &&
                msg.cmd == CMD_GAME_LOG_HDR && msg.request_id == 0 && msg.game_id == 5 &&
                strcmp(msg.data.game_log_hdr.player_x, "alice") == 0 &&
                strcmp(msg.data.game_log_hdr.player_o, "bob") == 0 &&
                strcmp(msg.data.game_log_hdr.status, "ONGOING") == 0 &&
                strcmp(msg.data.game_log_hdr.outcome, "NONE") == 0 &&
                msg.data.game_log_hdr.total_moves == 0,
                "GAME_LOG_HDR req_id=0 roundtrip succeeds");

    /* GAME_LOG_HDR: req_id > 0 and raw empty tokens accepted by parser */
    TEST_ASSERT(protocol_parse_msg("GAME_LOG_HDR\t88\t5\talice\tbob\tONGOING\t\t\t\t0\n", 0, &msg) == PROTO_OK &&
                msg.request_id == 88 && msg.game_id == 5 &&
                msg.data.game_log_hdr.outcome[0] == '\0' &&
                msg.data.game_log_hdr.winner[0] == '\0' &&
                msg.data.game_log_hdr.reason[0] == '\0',
                "GAME_LOG_HDR parser accepts raw empty optional tokens");

    /* GAME_LOG_MOVE across seq 1..225 */
    bool seq_ok = true;
    for (uint32_t seq = 1; seq <= 225; ++seq) {
        const char *st = (seq % 2 == 1) ? "X" : "O";
        const char *un = (seq % 2 == 1) ? "alice" : "bob";
        int r = (int)((seq - 1) / 15);
        int c = (int)((seq - 1) % 15);
        if (protocol_create_game_log_move(88, 5, seq, st, un, r, c,
                                          "2026-11-29 10:00:00", buf, sizeof(buf)) != PROTO_OK ||
            protocol_parse_msg(buf, 0, &msg) != PROTO_OK ||
            msg.cmd != CMD_GAME_LOG_MOVE || msg.seq != seq ||
            msg.move_row != r || msg.move_col != c ||
            strcmp(msg.data.game_log_move.stone, st) != 0 ||
            strcmp(msg.data.game_log_move.username, un) != 0 ||
            strcmp(msg.data.game_log_move.created_at, "2026-11-29 10:00:00") != 0) {
            seq_ok = false;
            break;
        }
    }
    TEST_ASSERT(seq_ok, "GAME_LOG_MOVE roundtrip succeeds for all seq=1..225");

    /* GAME_LOG_END */
    TEST_ASSERT(protocol_create_game_log_end(88, 5, 225, buf, sizeof(buf)) == PROTO_OK &&
                protocol_parse_msg(buf, 0, &msg) == PROTO_OK &&
                msg.cmd == CMD_GAME_LOG_END && msg.request_id == 88 &&
                msg.game_id == 5 && msg.data.game_log_end.total_moves == 225,
                "GAME_LOG_END roundtrip succeeds");

    /* Error & injection rejections */
    TEST_ASSERT(protocol_create_game_log_hdr(1, 0, "a", "b", "ONGOING", NULL, NULL, NULL, 0, buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_game_log_hdr game_id=0 rejected");
    TEST_ASSERT(protocol_create_game_log_hdr(1, 5, "a", "b", "ONGOING", "WIN\n", NULL, NULL, 0, buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_game_log_hdr newline injection rejected");
    TEST_ASSERT(protocol_create_game_log_move(1, 5, 0, "X", "a", 0, 0, "ts", buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_game_log_move seq=0 rejected");
    TEST_ASSERT(protocol_create_game_log_move(1, 5, 226, "X", "a", 0, 0, "ts", buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_game_log_move seq=226 rejected");
    TEST_ASSERT(protocol_create_game_log_move(1, 5, 1, "Z", "a", 0, 0, "ts", buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_game_log_move stone='Z' rejected");
    TEST_ASSERT(protocol_create_game_log_move(1, 5, 1, "X", "a", 15, 0, "ts", buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_game_log_move row=15 rejected");
    TEST_ASSERT(protocol_create_game_log_move(1, 5, 1, "X", "a", 0, 15, "ts", buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_game_log_move col=15 rejected");
    TEST_ASSERT(protocol_parse_msg("GAME_LOG_MOVE\t1\t5\t1\tZ\ta\t0\t0\tts\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse GAME_LOG_MOVE stone='Z' rejected");
    TEST_ASSERT(protocol_parse_msg("GAME_LOG_MOVE\t1\t5\t226\tX\ta\t0\t0\tts\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse GAME_LOG_MOVE seq=226 rejected");
    TEST_ASSERT(protocol_parse_msg("GAME_LOG_MOVE\t1\t5\t1\tX\ta\t15\t0\tts\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse GAME_LOG_MOVE row=15 rejected");
    TEST_ASSERT(protocol_parse_msg("GAME_LOG_END\t1\t5\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse GAME_LOG_END missing token rejected");
}

/* Test 21: STATS_UPDATE Protocol Roundtrip & Validation */
static void test_stats_update_protocol(void) {
    protocol_msg_t msg;
    char buf[256];

    TEST_ASSERT(protocol_create_stats_update(42, 13, 4, 1, 2, buf, sizeof(buf)) == PROTO_OK,
                "Create STATS_UPDATE succeeds");
    TEST_ASSERT(protocol_parse_msg(buf, 0, &msg) == PROTO_OK &&
                msg.cmd == CMD_STATS_UPDATE &&
                msg.data.stats_update.user_id == 42 &&
                msg.data.stats_update.points == 13 &&
                msg.data.stats_update.wins == 4 &&
                msg.data.stats_update.draws == 1 &&
                msg.data.stats_update.losses == 2,
                "STATS_UPDATE roundtrip fields match");

    TEST_ASSERT(protocol_create_stats_update(0, 1, 0, 0, 0, buf, sizeof(buf)) == PROTO_ERR_INVALID_PARAM,
                "create_stats_update user_id=0 rejected");
    TEST_ASSERT(protocol_parse_msg("STATS_UPDATE\t0\t1\t0\t0\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse STATS_UPDATE user_id=0 rejected");
    TEST_ASSERT(protocol_parse_msg("STATS_UPDATE\t42\t-1\t0\t0\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse STATS_UPDATE negative points rejected");
    TEST_ASSERT(protocol_parse_msg("STATS_UPDATE\t42\t4294967296\t0\t0\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse STATS_UPDATE points overflow rejected");
    TEST_ASSERT(protocol_parse_msg("STATS_UPDATE\t42\t1\t0\t0\n", 0, &msg) == PROTO_ERR_INVALID_PARAM,
                "parse STATS_UPDATE missing token rejected");
}

/* Test 22: CMD_TABLE Roundtrip for All Week 4 Commands */
static void test_cmd_table_roundtrip(void) {
    const struct {
        proto_cmd_t cmd;
        const char *name;
    } cases[] = {
        { CMD_GET_LEADERBOARD, "GET_LEADERBOARD" },
        { CMD_GET_GAME_LOG,    "GET_GAME_LOG" },
        { CMD_LEADERBOARD_HDR, "LEADERBOARD_HDR" },
        { CMD_LEADERBOARD_ROW, "LEADERBOARD_ROW" },
        { CMD_LEADERBOARD_END, "LEADERBOARD_END" },
        { CMD_GAME_LOG_HDR,    "GAME_LOG_HDR" },
        { CMD_GAME_LOG_MOVE,   "GAME_LOG_MOVE" },
        { CMD_GAME_LOG_END,    "GAME_LOG_END" },
        { CMD_STATS_UPDATE,    "STATS_UPDATE" }
    };

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        TEST_ASSERT(protocol_cmd_from_str(cases[i].name) == cases[i].cmd,
                    "protocol_cmd_from_str matches Week 4 command");
        TEST_ASSERT(strcmp(protocol_cmd_to_str(cases[i].cmd), cases[i].name) == 0,
                    "protocol_cmd_to_str matches Week 4 command");
    }
}

int main(void) {
    printf("=========================================\n");
    printf("   RUNNING PROTOCOL UNIT TESTS (T1H2)   \n");
    printf("=========================================\n");

    test_pack_frame_basic();
    test_pack_frame_auto_newline();
    test_unpack_frame_complete();
    test_unpack_partial_header();
    test_unpack_partial_payload();
    test_unpack_coalesced_frames();
    test_unpack_missing_newline_rejected();
    test_unpack_gigantic_frame_rejected();
    test_parse_msg_various();
    test_helpers();
    test_parse_msg_missing_tokens();
    test_parse_msg_integer_overflow();
    test_parse_msg_negative_numbers();
    test_parse_msg_non_numeric();
    test_parse_msg_out_of_range_coords();
    test_unpack_oversized_payload_header();
    test_parse_msg_err_formats();
    test_online_list_many_users();
    test_leaderboard_protocol();
    test_game_log_protocol();
    test_stats_update_protocol();
    test_cmd_table_roundtrip();

    printf("=========================================\n");
    printf("   RESULTS: %d / %d tests passed\n", g_tests_passed, g_tests_run);
    printf("=========================================\n");

    return (g_tests_passed == g_tests_run) ? 0 : 1;
}
