#include "protocol_checks.h"

void test_leaderboard_protocol(void) {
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

void test_game_log_protocol(void) {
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

void test_stats_update_protocol(void) {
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

void test_cmd_table_roundtrip(void) {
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
