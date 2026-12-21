#include <errno.h>
#include "client_internal.h"
#include "net.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int test_commands(void) {
    /* Test 10: Week 4 strict argument parsing, case-insensitive compare & dispatch framing */
    if (client_strcasecmp("Alice", "aLiCe") != 0 ||
        client_strcasecmp("Alice", "Bob") == 0 ||
        client_strcasecmp("Alice", "Alice2") == 0) {
        fprintf(stderr, "[-] Test 10a failed: client_strcasecmp\n");
        return 1;
    }
    uint32_t u32_val = 0;
    if (!protocol_parse_uint32("0", &u32_val) || u32_val != 0 ||
        !protocol_parse_uint32("4294967295", &u32_val) || u32_val != UINT32_MAX ||
        protocol_parse_uint32(NULL, &u32_val) ||
        protocol_parse_uint32("", &u32_val) ||
        protocol_parse_uint32("-1", &u32_val) ||
        protocol_parse_uint32("+1", &u32_val) ||
        protocol_parse_uint32("12abc", &u32_val) ||
        protocol_parse_uint32("4294967296", &u32_val)) {
        fprintf(stderr, "[-] Test 10b failed: protocol_parse_uint32\n");
        return 1;
    }
    uint32_t lb_lim = 0, lb_off = 0, gid_val = 0;
    char err_buf[256];
    if (client_parse_rank_args("", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 10 || lb_off != 0 ||
        client_parse_rank_args("  25 ", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 25 || lb_off != 0 ||
        client_parse_rank_args("5 10", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 5 || lb_off != 10 ||
        client_parse_rank_args("0 0", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) != 0 ||
        lb_lim != 0 || lb_off != 0) {
        fprintf(stderr, "[-] Test 10c failed: client_parse_rank_args valid inputs\n");
        return 1;
    }
    if (client_parse_rank_args("-1", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("abc", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("10 -5", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("10 20 30", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_rank_args("4294967296", &lb_lim, &lb_off, err_buf, sizeof(err_buf)) == 0) {
        fprintf(stderr, "[-] Test 10d failed: client_parse_rank_args invalid inputs\n");
        return 1;
    }
    if (client_parse_log_args("42", &gid_val, err_buf, sizeof(err_buf)) != 0 || gid_val != 42 ||
        client_parse_log_args(" 7 ", &gid_val, err_buf, sizeof(err_buf)) != 0 || gid_val != 7 ||
        client_parse_log_args("", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("0", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("-5", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("abc", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("1 2", &gid_val, err_buf, sizeof(err_buf)) == 0 ||
        client_parse_log_args("4294967296", &gid_val, err_buf, sizeof(err_buf)) == 0) {
        fprintf(stderr, "[-] Test 10e failed: client_parse_log_args\n");
        return 1;
    }
#if !defined(_WIN32)
    {
        int sv[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) {
            fprintf(stderr, "[-] Test 10f failed: socketpair\n");
            return 1;
        }
        client_ctx_t dctx;
        client_ctx_init(&dctx, sv[0]);
        bool d_running = true;
        char cmd_buf[128];

        /* Pre-login gating: must not send anything */
        snprintf(cmd_buf, sizeof(cmd_buf), "rank");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log 1");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);

        uint8_t sock_rx[2048];
        ssize_t n_pre = recv(sv[1], sock_rx, sizeof(sock_rx), MSG_DONTWAIT);
        if (n_pre >= 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10g failed: pre-login rank/log sent wire data\n");
            return 1;
        }

        /* Logged-in dispatch (even in CLI_STATE_IN_GAME, before is_implicit_move) */
        dctx.logged_in = true;
        dctx.state = CLI_STATE_IN_GAME;
        dctx.current_game_id = 55;
        dctx.last_pending_cmd = CMD_UNKNOWN;

        snprintf(cmd_buf, sizeof(cmd_buf), "rank -1");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log 0");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log abc");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        if (recv(sv[1], sock_rx, sizeof(sock_rx), MSG_DONTWAIT) >= 0) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10h failed: invalid rank/log sent wire data\n");
            return 1;
        }

        snprintf(cmd_buf, sizeof(cmd_buf), "rank");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "leaderboard 5 10");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);
        snprintf(cmd_buf, sizeof(cmd_buf), "log 42");
        client_dispatch_user_input(&dctx, cmd_buf, &d_running);

        if (dctx.last_pending_cmd != CMD_UNKNOWN) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10i failed: last_pending_cmd mutated\n");
            return 1;
        }

        ssize_t n_got = recv(sv[1], sock_rx, sizeof(sock_rx), MSG_DONTWAIT);
        if (n_got <= 0) {
            socket_close(sv[0]);
            socket_close(sv[1]);
            fprintf(stderr, "[-] Test 10j failed: expected framed messages on socketpair\n");
            return 1;
        }

        size_t rx_off = 0;
        const char *expected_cmds[3] = {
            "GET_LEADERBOARD\t1001\t10\t0\n",
            "GET_LEADERBOARD\t1002\t5\t10\n",
            "GET_GAME_LOG\t1003\t42\n"
        };
        for (int k = 0; k < 3; ++k) {
            char out_p[PROTO_MAX_PAYLOAD_SIZE + 1];
            size_t out_len = 0, cons = 0;
            if (protocol_unpack_frame(sock_rx + rx_off, (size_t)n_got - rx_off,
                                      out_p, sizeof(out_p), &out_len, &cons) != PROTO_OK ||
                strcmp(out_p, expected_cmds[k]) != 0) {
                socket_close(sv[0]);
                socket_close(sv[1]);
                fprintf(stderr, "[-] Test 10k failed: frame %d mismatch ('%s')\n", k, out_p);
                return 1;
            }
            rx_off += cons;
        }
        socket_close(sv[0]);
        socket_close(sv[1]);
    }
#endif
    printf("[+] Test 10 passed: Week 4 rank/log arg parsing, validation & wire framing\n");
    return 0;
}

static int test_events(void) {
    /* Test 11: CMD_LEADERBOARD_HDR/ROW/END and CMD_ERR stream/invite recovery */
    {
        client_ctx_t lctx;
        client_ctx_init(&lctx, -1);
        lctx.logged_in = true;
        lctx.state = CLI_STATE_IN_LOBBY;

        const char *lb_hdr = "LEADERBOARD_HDR\t1001\t2\t0\t2\n";
        const char *lb_r1  = "LEADERBOARD_ROW\t1001\t1\talice\t6\t2\t0\t0\n";
        const char *lb_r2  = "LEADERBOARD_ROW\t1001\t2\tbob\t1\t0\t1\t1\n";
        const char *lb_end = "LEADERBOARD_END\t1001\t2\n";

        client_display_server_message(&lctx, lb_hdr, strlen(lb_hdr));
        if (!lctx.lb_active || lctx.lb_req_id != 1001 || lctx.lb_total != 2 || lctx.lb_expected_count != 2) {
            fprintf(stderr, "[-] Test 11a failed: CMD_LEADERBOARD_HDR state\n");
            return 1;
        }
        client_display_server_message(&lctx, lb_r1, strlen(lb_r1));
        client_display_server_message(&lctx, lb_r2, strlen(lb_r2));
        if (!lctx.lb_active || lctx.lb_received_rows != 2) {
            fprintf(stderr, "[-] Test 11b failed: CMD_LEADERBOARD_ROW count\n");
            return 1;
        }
        client_display_server_message(&lctx, lb_end, strlen(lb_end));
        if (lctx.lb_active) {
            fprintf(stderr, "[-] Test 11c failed: CMD_LEADERBOARD_END did not clear lb_active\n");
            return 1;
        }

        const char *lb_empty_hdr = "LEADERBOARD_HDR\t1002\t0\t0\t0\n";
        const char *lb_empty_end = "LEADERBOARD_END\t1002\t0\n";
        client_display_server_message(&lctx, lb_empty_hdr, strlen(lb_empty_hdr));
        client_display_server_message(&lctx, lb_empty_end, strlen(lb_empty_end));
        if (lctx.lb_active || lctx.lb_received_rows != 0) {
            fprintf(stderr, "[-] Test 11d failed: empty leaderboard handling\n");
            return 1;
        }

        /* Invite + stream recovery on ERR_DATABASE (501) */
        lctx.state = CLI_STATE_IN_INVITE;
        lctx.pending_invite_id = 88;
        const char *old = "CHALLENGE_END\t87\tCANCELLED\n";
        client_display_server_message(&lctx, old, strlen(old));
        if (lctx.state != CLI_STATE_IN_INVITE || lctx.pending_invite_id != 88) {
            fprintf(stderr, "[-] Stale notification cancelled a newer invitation\n");
            return 1;
        }
        lctx.lb_active = true;
        lctx.lb_req_id = 1003;
        const char *err_db = "ERR\t1003\t501\tDatabase busy\n";
        client_display_server_message(&lctx, err_db, strlen(err_db));
        if (lctx.state != CLI_STATE_IN_LOBBY || lctx.lb_active) {
            fprintf(stderr, "[-] Test 11e failed: ERR_DATABASE recovery\n");
            return 1;
        }
    }
    printf("[+] Test 11 passed: CMD_LEADERBOARD_* streaming & ERR recovery\n");

    /* Test 12: CMD_GAME_LOG_HDR/MOVE/END (both req_id=0 auto-push & req_id>0 query) */
    {
        client_ctx_t gctx;
        client_ctx_init(&gctx, -1);
        gctx.logged_in = true;
        gctx.state = CLI_STATE_IN_LOBBY;

        const char *gl_push_hdr = "GAME_LOG_HDR\t0\t77\talice\tbob\tFINISHED\tWIN\talice\tRESIGN\t2\n";
        const char *gl_push_m1  = "GAME_LOG_MOVE\t0\t77\t1\tX\talice\t7\t7\t2026-11-30T05:00:00Z\n";
        const char *gl_push_m2  = "GAME_LOG_MOVE\t0\t77\t2\tO\tbob\t7\t8\t2026-11-30T05:00:05Z\n";
        const char *gl_push_end = "GAME_LOG_END\t0\t77\t2\n";

        client_display_server_message(&gctx, gl_push_hdr, strlen(gl_push_hdr));
        if (!gctx.glog_active || gctx.glog_req_id != 0 || gctx.glog_game_id != 77) {
            fprintf(stderr, "[-] Test 12a failed: CMD_GAME_LOG_HDR push state\n");
            return 1;
        }
        client_display_server_message(&gctx, gl_push_m1, strlen(gl_push_m1));
        client_display_server_message(&gctx, gl_push_m2, strlen(gl_push_m2));
        if (!gctx.glog_active || gctx.glog_received_moves != 2) {
            fprintf(stderr, "[-] Test 12b failed: CMD_GAME_LOG_MOVE count\n");
            return 1;
        }
        client_display_server_message(&gctx, gl_push_end, strlen(gl_push_end));
        if (gctx.glog_active) {
            fprintf(stderr, "[-] Test 12c failed: CMD_GAME_LOG_END push did not clear glog_active\n");
            return 1;
        }

        const char *gl_qry_hdr = "GAME_LOG_HDR\t1005\t88\talice\tbob\tINTERRUPTED\tABORTED\tNONE\tSERVER_CRASH\t0\n";
        const char *gl_qry_end = "GAME_LOG_END\t1005\t88\t0\n";
        client_display_server_message(&gctx, gl_qry_hdr, strlen(gl_qry_hdr));
        if (!gctx.glog_active || gctx.glog_req_id != 1005 || gctx.glog_game_id != 88) {
            fprintf(stderr, "[-] Test 12d failed: CMD_GAME_LOG_HDR query state\n");
            return 1;
        }
        client_display_server_message(&gctx, gl_qry_end, strlen(gl_qry_end));
        if (gctx.glog_active) {
            fprintf(stderr, "[-] Test 12e failed: CMD_GAME_LOG_END query did not clear glog_active\n");
            return 1;
        }
    }
    printf("[+] Test 12 passed: CMD_GAME_LOG_* push (req_id=0) & query (req_id>0)\n");

    /* Test 13: CMD_STATS_UPDATE updates matching logged-in user only */
    {
        client_ctx_t sctx;
        client_ctx_init(&sctx, -1);
        sctx.logged_in = true;
        sctx.user_id = 7;
        snprintf(sctx.username, sizeof(sctx.username), "alice");
        sctx.points = 0;
        sctx.wins = 0;
        sctx.draws = 0;
        sctx.losses = 0;

        const char *other_stats = "STATS_UPDATE\t99\t10\t3\t1\t0\n";
        client_display_server_message(&sctx, other_stats, strlen(other_stats));
        if (sctx.points != 0 || sctx.wins != 0 || sctx.draws != 0 || sctx.losses != 0) {
            fprintf(stderr, "[-] Test 13a failed: mismatched user_id modified stats\n");
            return 1;
        }

        const char *my_stats = "STATS_UPDATE\t7\t4\t1\t1\t2\n";
        client_display_server_message(&sctx, my_stats, strlen(my_stats));
        if (sctx.points != 4 || sctx.wins != 1 || sctx.draws != 1 || sctx.losses != 2) {
            fprintf(stderr, "[-] Test 13b failed: matching user_id did not update stats\n");
            return 1;
        }
    }
    printf("[+] Test 13 passed: CMD_STATS_UPDATE updates local player stats accurately\n");
    return 0;
}

int test_client_messages(void) {
    return test_commands() || test_events();
}
