#include "client_internal.h"
#include "net.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

int test_client_messages(void);

static int test_protocol(void) {
    /* Test 1: PING packing helper */
    char ping_payload[PROTO_MAX_PAYLOAD_SIZE];
    int res = protocol_create_ping("selftest_123", ping_payload, sizeof(ping_payload));
    if (res != PROTO_OK || strcmp(ping_payload, "PING\tselftest_123\n") != 0) {
        fprintf(stderr, "[-] Test 1 failed: protocol_create_ping\n");
        return 1;
    }
    printf("[+] Test 1 passed: protocol_create_ping produces correct wire string\n");

    /* Test 2: Frame packing */
    uint8_t frame_buf[PROTO_MAX_FRAME_BUFFER];
    size_t frame_len = 0;
    res = protocol_pack_frame(ping_payload, strlen(ping_payload), frame_buf, sizeof(frame_buf), &frame_len);
    if (res != PROTO_OK || frame_len != PROTO_HEADER_SIZE + strlen(ping_payload)) {
        fprintf(stderr, "[-] Test 2 failed: protocol_pack_frame\n");
        return 1;
    }
    printf("[+] Test 2 passed: protocol_pack_frame generates valid 4-byte header\n");

    /* Test 3: Frame unpacking */
    char extracted[PROTO_MAX_PAYLOAD_SIZE + 1];
    size_t ext_len = 0;
    size_t consumed = 0;
    res = protocol_unpack_frame(frame_buf, frame_len, extracted, sizeof(extracted), &ext_len, &consumed);
    if (res != PROTO_OK || consumed != frame_len || strcmp(extracted, ping_payload) != 0) {
        fprintf(stderr, "[-] Test 3 failed: protocol_unpack_frame\n");
        return 1;
    }
    printf("[+] Test 3 passed: protocol_unpack_frame extracts matching payload\n");

    /* Test 4: Parse PONG response */
    const char *pong_wire = "PONG\tselftest_123\n";
    protocol_msg_t msg;
    res = protocol_parse_msg(pong_wire, strlen(pong_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_PONG || msg.token_count < 2 || strcmp(msg.tokens[1], "selftest_123") != 0) {
        fprintf(stderr, "[-] Test 4 failed: protocol_parse_msg on PONG\n");
        return 1;
    }
    printf("[+] Test 4 passed: protocol_parse_msg correctly decodes CMD_PONG\n");

    /* Test 5: Parse 3-token and 4-token ERR response */
    const char *err3_wire = "ERR\t401\tNot your turn\n";
    res = protocol_parse_msg(err3_wire, strlen(err3_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_ERR || msg.token_count != 3 || strcmp(msg.tokens[1], "401") != 0) {
        fprintf(stderr, "[-] Test 5a failed: protocol_parse_msg on 3-token ERR\n");
        return 1;
    }
    const char *err4_wire = "ERR\t1001\t201\tAuth failed\n";
    res = protocol_parse_msg(err4_wire, strlen(err4_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_ERR || msg.token_count != 4 || msg.request_id != 1001 || strcmp(msg.tokens[2], "201") != 0) {
        fprintf(stderr, "[-] Test 5b failed: protocol_parse_msg on 4-token ERR\n");
        return 1;
    }
    printf("[+] Test 5 passed: protocol_parse_msg handles 3-token and 4-token ERR\n");

    /* Test 6: Parse MOVE validates coords and token count */
    const char *move_wire = "MOVE\t1\t5\t7\t8\n";
    res = protocol_parse_msg(move_wire, strlen(move_wire), &msg);
    if (res != PROTO_OK || msg.cmd != CMD_MOVE || msg.move_row != 7 || msg.move_col != 8) {
        fprintf(stderr, "[-] Test 6a failed: protocol_parse_msg on valid MOVE\n");
        return 1;
    }
    const char *bad_move = "MOVE\t1\t5\n";
    res = protocol_parse_msg(bad_move, strlen(bad_move), &msg);
    if (res == PROTO_OK) {
        fprintf(stderr, "[-] Test 6b failed: incomplete MOVE was not rejected\n");
        return 1;
    }
    printf("[+] Test 6 passed: protocol_parse_msg validates MOVE token count and coordinates\n");
    return 0;
}

static void receive_message(client_ctx_t *ctx, const char *msg) {
    client_display_server_message(ctx, msg, strlen(msg));
}

static int test_board(void) {
    /* Test 7: Coordinate parsing unit tests (Feature F21) */
    int r = -1, c = -1;
    if (!client_parse_coordinates("7 7", &r, &c) || r != 7 || c != 7) {
        fprintf(stderr, "[-] Test 7a failed: client_parse_coordinates '7 7'\n");
        return 1;
    }
    if (!client_parse_coordinates("7,8", &r, &c) || r != 7 || c != 8) {
        fprintf(stderr, "[-] Test 7b failed: client_parse_coordinates '7,8'\n");
        return 1;
    }
    if (!client_parse_coordinates("H8", &r, &c) || r != 7 || c != 7) {
        fprintf(stderr, "[-] Test 7c failed: client_parse_coordinates 'H8'\n");
        return 1;
    }
    if (!client_parse_coordinates("a1", &r, &c) || r != 0 || c != 0) {
        fprintf(stderr, "[-] Test 7d failed: client_parse_coordinates 'a1'\n");
        return 1;
    }
    if (!client_parse_coordinates("O15", &r, &c) || r != 14 || c != 14) {
        fprintf(stderr, "[-] Test 7e failed: client_parse_coordinates 'O15'\n");
        return 1;
    }
    if (client_parse_coordinates("15 0", &r, &c)) {
        fprintf(stderr, "[-] Test 7f failed: client_parse_coordinates '15 0' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("-1 5", &r, &c)) {
        fprintf(stderr, "[-] Test 7g failed: client_parse_coordinates '-1 5' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("P1", &r, &c)) {
        fprintf(stderr, "[-] Test 7h failed: client_parse_coordinates 'P1' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("invalid_coord", &r, &c)) {
        fprintf(stderr, "[-] Test 7i failed: client_parse_coordinates 'invalid_coord' should fail\n");
        return 1;
    }
    if (client_parse_coordinates("A0", &r, &c)) {
        fprintf(stderr, "[-] Test 7j failed: client_parse_coordinates 'A0' should fail (A0 aliasing)\n");
        return 1;
    }
    if (client_parse_coordinates("7 7abc", &r, &c)) {
        fprintf(stderr, "[-] Test 7k failed: client_parse_coordinates '7 7abc' should fail (trailing chars)\n");
        return 1;
    }
    if (client_parse_coordinates("7,8xyz", &r, &c)) {
        fprintf(stderr, "[-] Test 7l failed: client_parse_coordinates '7,8xyz' should fail (trailing chars)\n");
        return 1;
    }
    if (client_parse_coordinates("7 7 9", &r, &c)) {
        fprintf(stderr, "[-] Test 7m failed: client_parse_coordinates '7 7 9' should fail (trailing token)\n");
        return 1;
    }
    printf("[+] Test 7 passed: client_parse_coordinates correctly parses numeric & Gomoku coords\n");

    /* Test 8: Board reset & move application tests (Feature F21) */
    client_ctx_t test_ctx;
    client_ctx_init(&test_ctx, -1);
    if (test_ctx.board[7][7] != CELL_EMPTY || test_ctx.last_row != -1 || test_ctx.last_col != -1) {
        fprintf(stderr, "[-] Test 8a failed: client_ctx_init did not clear board\n");
        return 1;
    }
    if (client_board_apply_move(&test_ctx, 1, CELL_X, 7, 7) != 0 ||
        test_ctx.board[7][7] != CELL_X || test_ctx.last_row != 7 || test_ctx.last_col != 7 ||
        test_ctx.last_stone != CELL_X || test_ctx.last_seq != 1) {
        fprintf(stderr, "[-] Test 8b failed: client_board_apply_move first move\n");
        return 1;
    }
    if (client_board_apply_move(&test_ctx, 2, CELL_O, 7, 8) != 0 ||
        test_ctx.board[7][8] != CELL_O || test_ctx.last_row != 7 || test_ctx.last_col != 8 ||
        test_ctx.last_stone != CELL_O || test_ctx.last_seq != 2) {
        fprintf(stderr, "[-] Test 8c failed: client_board_apply_move second move\n");
        return 1;
    }
    if (client_board_apply_move(&test_ctx, 3, CELL_X, 15, 15) == 0) {
        fprintf(stderr, "[-] Test 8d failed: out of bounds move not rejected\n");
        return 1;
    }
    client_board_reset(&test_ctx);
    if (test_ctx.board[7][7] != CELL_EMPTY || test_ctx.board[7][8] != CELL_EMPTY ||
        test_ctx.last_row != -1 || test_ctx.last_col != -1) {
        fprintf(stderr, "[-] Test 8e failed: client_board_reset did not reset board\n");
        return 1;
    }
    printf("[+] Test 8 passed: client_board_apply_move and client_board_reset maintain board state\n");

    /* Test 9: State machine transitions (Feature F21) */
    client_ctx_init(&test_ctx, -1);
    if (test_ctx.state != CLI_STATE_UNAUTHENTICATED) {
        fprintf(stderr, "[-] Test 9a failed: state initialization\n");
        return 1;
    }
    test_ctx.last_pending_cmd = CMD_LOGIN;
    strcpy(test_ctx.pending_username, "test_user");
    receive_message(&test_ctx, "OK\t1\t7\t0\t0\t0\t0\n");
    if (test_ctx.state != CLI_STATE_IN_LOBBY || !test_ctx.logged_in) {
        fprintf(stderr, "[-] Test 9b failed: lobby transition\n");
        return 1;
    }
    receive_message(&test_ctx, "CHALLENGE_REQ\t42\t8\tpeer\n");
    if (test_ctx.state != CLI_STATE_IN_INVITE || test_ctx.pending_invite_id != 42) {
        fprintf(stderr, "[-] Test 9c failed: invite transition\n");
        return 1;
    }
    receive_message(&test_ctx, "GAME_START\t99\tX\tpeer\n");
    if (test_ctx.state != CLI_STATE_IN_GAME || test_ctx.current_game_id != 99 ||
        test_ctx.my_stone != CELL_X || test_ctx.expected_seq != 1) {
        fprintf(stderr, "[-] Test 9d failed: in-game transition\n");
        return 1;
    }
    receive_message(&test_ctx, "GAME_OVER\t99\tDRAW\tNONE\tMUTUAL_AGREEMENT\n");
    if (test_ctx.state != CLI_STATE_IN_LOBBY || test_ctx.current_game_id != 0) {
        fprintf(stderr, "[-] Test 9e failed: lobby return transition\n");
        return 1;
    }
    printf("[+] Test 9 passed: client state machine transitions cleanly through all phases\n");
    return 0;
}

int client_run_self_test(void) {
    printf("======================================================================\n");
    printf("       CARO CLIENT EXPANDED SELF-TEST SUITE (Feature F21)             \n");
    printf("======================================================================\n");

    if (test_protocol() || test_board() || test_client_messages()) return 1;
    printf("======================================================================\n");
    printf("[+] All client self-tests passed (13/13)\n");
    printf("======================================================================\n");
    return 0;
}
