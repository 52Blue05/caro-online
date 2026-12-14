#include "storage_checks.h"

/* Test 15: Leaderboard Ordering, Ties & Pagination */
void test_storage_get_leaderboard(void) {
    int rc = storage_init(":memory:");
    TEST_ASSERT(rc == STORAGE_OK, "Init ':memory:' for leaderboard test succeeds");

    storage_leaderboard_entry_t entries[10];
    uint32_t cnt = 99, tot = 99;

    /* Empty DB */
    rc = storage_get_leaderboard(10, 0, entries, 10, &cnt, &tot);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 0 && tot == 0,
                "Empty leaderboard returns STORAGE_OK with count=0, total=0");

    /* Validation */
    TEST_ASSERT(storage_get_leaderboard(10, 0, entries, 10, NULL, &tot) == STORAGE_ERR_INVALID,
                "NULL out_count returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_get_leaderboard(10, 0, NULL, 5, &cnt, &tot) == STORAGE_ERR_INVALID,
                "NULL out_entries with max_entries > 0 returns STORAGE_ERR_INVALID");

    /* Register 5 users with controlled tie-breakers:
     * alice: 6 pts, 2 wins
     * bob: 3 pts, 1 win (ties charlie on pts & wins; bob < charlie)
     * charlie: 3 pts, 1 win
     * dave: 3 pts, 0 wins, 3 draws (behind bob/charlie on wins)
     * Eve: 0 pts (last)
 */
    uint32_t u_alice = 0, u_bob = 0, u_charlie = 0, u_dave = 0, u_eve = 0;
    TEST_ASSERT(storage_register_user("charlie", "s", "h", &u_charlie) == STORAGE_OK, "reg charlie");
    TEST_ASSERT(storage_register_user("Eve", "s", "h", &u_eve) == STORAGE_OK, "reg Eve");
    TEST_ASSERT(storage_register_user("dave", "s", "h", &u_dave) == STORAGE_OK, "reg dave");
    TEST_ASSERT(storage_register_user("bob", "s", "h", &u_bob) == STORAGE_OK, "reg bob");
    TEST_ASSERT(storage_register_user("alice", "s", "h", &u_alice) == STORAGE_OK, "reg alice");

    uint32_t g = 0;
    /* alice beats Eve twice (+6 pts, 2 wins) */
    TEST_ASSERT(storage_create_game(u_alice, u_eve, &g) == STORAGE_OK &&
                storage_settle_game(g, "WIN_X", "FIVE", u_alice, u_eve, false) == STORAGE_OK, "alice win 1");
    TEST_ASSERT(storage_create_game(u_alice, u_eve, &g) == STORAGE_OK &&
                storage_settle_game(g, "WIN_X", "FIVE", u_alice, u_eve, false) == STORAGE_OK, "alice win 2");
    /* bob beats Eve once (+3 pts, 1 win) */
    TEST_ASSERT(storage_create_game(u_bob, u_eve, &g) == STORAGE_OK &&
                storage_settle_game(g, "WIN_X", "FIVE", u_bob, u_eve, false) == STORAGE_OK, "bob win 1");
    /* charlie beats Eve once (+3 pts, 1 win) */
    TEST_ASSERT(storage_create_game(u_charlie, u_eve, &g) == STORAGE_OK &&
                storage_settle_game(g, "WIN_X", "FIVE", u_charlie, u_eve, false) == STORAGE_OK, "charlie win 1");
    /* dave draws 3 times against alice/bob/charlie? Wait: that would add +1 to them!
     * Use dedicated dummy sparring partner? Better: register temp? No, dummy would appear in leaderboard!
     * Wait: if we draw dave vs Eve 3 times, Eve gets 3 pts and 3 draws (ties dave, 'dave' < 'Eve' wait: ASCII 'E' < 'd'!).
     * Instead, make alice beat Eve 3 times (9 pts), bob beat Eve (3 pts, 1 win), charlie beat Eve (3 pts, 1 win),
     * wait: how to give dave 3 pts / 0 wins / 3 draws without changing Eve?
     * Make dave draw against alice, bob, charlie:
     * Then alice: 6 + 1 = 7 pts (2W, 1D), bob: 3 + 1 = 4 pts (1W, 1D), charlie: 3 + 1 = 4 pts (1W, 1D), dave: 3 pts (0W, 3D), Eve: 0 pts!
     * Wait: to test pts tie (bob=charlie=dave=3 pts), register 2 more wins for bob/charlie? No:
     * alice vs dave draw (+1 each), bob vs dave draw (+1 each), charlie vs dave draw (+1 each):
     * Now alice=7(2W,1D), bob=4(1W,1D), charlie=4(1W,1D), dave=3(0W,3D), Eve=0(0W,0D)!
     * What if we ALSO want exact points tie between 1W and 3D? Have bob/charlie/alice? Wait:
     * Give dave 3 draws vs alice/bob/charlie -> dave has 3 pts. Give bob 1 win vs Eve -> bob has 3+1=4;
     * Wait: if bob does NOT draw dave, and instead dave draws vs alice (alice=7), charlie? No, dave needs 3 draws with 3 pts!
     * Easy: alice=9 (3 wins vs Eve), bob=4 (1W vs Eve, 1D vs dave), charlie=4 (1W vs Eve, 1D vs dave),
     * Wait: if dave only draws alice twice and bob once: alice=7(2W,2D), bob=4(1W,1D), charlie=3(1W,0D), dave=3(0W,3D), Eve=0!
     * Check that!
     * - alice: 2 wins vs Eve (+6) + 2 draws vs dave (+2) = 8 pts, 2 wins
     * - bob: 1 win vs Eve (+3) + 1 draw vs dave (+1) = 4 pts, 1 win
     * - charlie: 1 win vs Eve (+3) = 3 pts, 1 win
     * - dave: 3 draws (2 vs alice, 1 vs bob) = 3 pts, 0 wins, 3 draws!
     * - Eve: 0 pts, 4 losses
     * And to ALSO test points+wins alphabetical tie, add one more win for charlie? No, wait: we can register zed or just check bob vs charlie when charlie also draws?
     * Even cleaner: let's have 6th user 'anna' or keep 5 users:
     * - alice: 2 wins vs Eve (6 pts) + 1 draw vs dave (1 pt) = 7 pts, 2 wins
     * - bob: 1 win vs Eve (3 pts) = 3 pts, 1 win
     * - charlie: 1 win vs Eve (3 pts) = 3 pts, 1 win
     * - dave: 1 draw vs alice (1 pt) + 2 draws vs ... wait if dave draws vs bob/charlie they'd become 4.
     * Wait: if dave draws 3 times vs alice (alice=9, 2W+3D), then:
     * alice = 9 pts (2W, 3D)
     * bob = 3 pts (1W, 0D)
     * charlie = 3 pts (1W, 0D)
     * dave = 3 pts (0W, 3D)
     * Eve = 0 pts (0W, 0D, 4L)
     * Brilliant! Same 5 users, tests BOTH (1) points DESC, (2) wins DESC tiebreak (bob/charlie 3 pts 1W > dave 3 pts 0W), AND (3) username ASC tiebreak (bob < charlie)!
 */
    TEST_ASSERT(storage_create_game(u_alice, u_dave, &g) == STORAGE_OK &&
                storage_settle_game(g, "DRAW", "MUTUAL", 0, 0, true) == STORAGE_OK, "dave draw 1");
    TEST_ASSERT(storage_create_game(u_alice, u_dave, &g) == STORAGE_OK &&
                storage_settle_game(g, "DRAW", "MUTUAL", 0, 0, true) == STORAGE_OK, "dave draw 2");
    TEST_ASSERT(storage_create_game(u_alice, u_dave, &g) == STORAGE_OK &&
                storage_settle_game(g, "DRAW", "MUTUAL", 0, 0, true) == STORAGE_OK, "dave draw 3");

    rc = storage_get_leaderboard(10, 0, entries, 10, &cnt, &tot);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 5 && tot == 5, "Full leaderboard returns 5 of 5");
    TEST_ASSERT(entries[0].rank == 1 && strcmp(entries[0].username, "alice") == 0 && entries[0].points == 9,
                "Rank 1 is alice (9 pts)");
    TEST_ASSERT(entries[1].rank == 2 && strcmp(entries[1].username, "bob") == 0 && entries[1].points == 3 && entries[1].wins == 1,
                "Rank 2 is bob (3 pts, 1 win)");
    TEST_ASSERT(entries[2].rank == 3 && strcmp(entries[2].username, "charlie") == 0 && entries[2].points == 3 && entries[2].wins == 1,
                "Rank 3 is charlie (3 pts, 1 win, after bob alphabetically)");
    TEST_ASSERT(entries[3].rank == 4 && strcmp(entries[3].username, "dave") == 0 && entries[3].points == 3 && entries[3].wins == 0 && entries[3].draws == 3,
                "Rank 4 is dave (3 pts, 0 wins, 3 draws)");
    TEST_ASSERT(entries[4].rank == 5 && strcmp(entries[4].username, "Eve") == 0 && entries[4].points == 0 && entries[4].losses == 4,
                "Rank 5 is Eve (0 pts, 4 losses)");

    /* Pagination checks */
    rc = storage_get_leaderboard(2, 2, entries, 10, &cnt, &tot);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 2 && tot == 5, "Page offset=2 limit=2 returns 2 of 5");
    TEST_ASSERT(entries[0].rank == 3 && strcmp(entries[0].username, "charlie") == 0, "Page rank 3 is charlie");
    TEST_ASSERT(entries[1].rank == 4 && strcmp(entries[1].username, "dave") == 0, "Page rank 4 is dave");

    rc = storage_get_leaderboard(2, 4, entries, 10, &cnt, &tot);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 1 && tot == 5, "Page offset=4 limit=2 returns 1 of 5");
    TEST_ASSERT(entries[0].rank == 5 && strcmp(entries[0].username, "Eve") == 0, "Page rank 5 is Eve");

    rc = storage_get_leaderboard(10, 5, entries, 10, &cnt, &tot);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 0 && tot == 5, "Offset beyond total returns 0 entries, total=5");

    rc = storage_get_leaderboard(0, 0, entries, 10, &cnt, &tot);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 0 && tot == 5, "limit=0 returns 0 entries, total=5");

    rc = storage_get_leaderboard(10, 0, entries, 2, &cnt, NULL);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 2, "max_entries caps result count even with NULL out_total");

    rc = storage_get_leaderboard(10, 0, NULL, 0, &cnt, &tot);
    TEST_ASSERT(rc == STORAGE_OK && cnt == 0 && tot == 5, "max_entries=0 with NULL out_entries returns total=5");

    storage_close();
}

/* Test 16: Game Log Summary & Ordered Moves (0 .. 225 moves) */
void test_storage_get_game_log(void) {
    int rc = storage_init(":memory:");
    TEST_ASSERT(rc == STORAGE_OK, "Init ':memory:' for game log test succeeds");

    uint32_t ux = 0, uo = 0;
    TEST_ASSERT(storage_register_user("log_x", "sx", "hx", &ux) == STORAGE_OK, "reg log_x");
    TEST_ASSERT(storage_register_user("log_o", "so", "ho", &uo) == STORAGE_OK, "reg log_o");

    /* Validation checks */
    storage_game_summary_t summary;
    storage_move_entry_t moves[225];
    uint32_t move_cnt = 0;
    TEST_ASSERT(storage_get_game_log(0, &summary, moves, 225, &move_cnt) == STORAGE_ERR_INVALID,
                "game_id=0 returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_get_game_log(1, &summary, NULL, 10, &move_cnt) == STORAGE_ERR_INVALID,
                "max_moves>0 with NULL out_moves returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_get_game_log(1, &summary, moves, 10, NULL) == STORAGE_ERR_INVALID,
                "max_moves>0 with NULL out_move_count returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_get_game_log(1, NULL, NULL, 0, NULL) == STORAGE_ERR_INVALID,
                "all outputs NULL returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_get_game_log(99999, &summary, moves, 225, &move_cnt) == STORAGE_ERR_NOTFOUND,
                "nonexistent game_id returns STORAGE_ERR_NOTFOUND");

    /* 0-move ongoing game */
    uint32_t g0 = 0;
    TEST_ASSERT(storage_create_game(ux, uo, &g0) == STORAGE_OK, "Create 0-move game");
    rc = storage_get_game_log(g0, &summary, moves, 225, &move_cnt);
    TEST_ASSERT(rc == STORAGE_OK, "0-move game log returns STORAGE_OK");
    TEST_ASSERT(summary.game_id == g0 && summary.player_x_id == ux && summary.player_o_id == uo,
                "Summary IDs match");
    TEST_ASSERT(strcmp(summary.player_x_name, "log_x") == 0 && strcmp(summary.player_o_name, "log_o") == 0,
                "Summary player names match");
    TEST_ASSERT(strcmp(summary.status, "ONGOING") == 0, "Ongoing status == ONGOING");
    TEST_ASSERT(summary.winner_id == 0 && summary.winner_name[0] == '\0', "Ongoing winner empty");
    TEST_ASSERT(summary.outcome[0] == '\0' && summary.reason[0] == '\0' && summary.settled_at[0] == '\0',
                "Ongoing outcome/reason/settled_at empty");
    TEST_ASSERT(summary.total_moves == 0 && move_cnt == 0, "0 moves reported");

    /* Full 225-move draw game */
    uint32_t g225 = 0;
    TEST_ASSERT(storage_create_game(ux, uo, &g225) == STORAGE_OK, "Create 225-move game");
    bool all_ok = true;
    for (uint32_t seq = 1; seq <= 225; ++seq) {
        int r = (int)((seq - 1) / 15);
        int c = (int)((seq - 1) % 15);
        bool is_x = (seq % 2 == 1);
        int mrc = storage_record_move(g225, seq, is_x ? ux : uo, is_x ? "X" : "O", r, c);
        if (mrc != STORAGE_OK) {
            all_ok = false;
            break;
        }
    }
    TEST_ASSERT(all_ok, "Recorded all 225 moves (seq 1..225)");
    TEST_ASSERT(storage_settle_game(g225, "DRAW", "BOARD_FULL", 0, 0, true) == STORAGE_OK,
                "Settle 225-move draw game");

    rc = storage_get_game_log(g225, &summary, moves, 225, &move_cnt);
    TEST_ASSERT(rc == STORAGE_OK, "Get full 225-move game log succeeds");
    TEST_ASSERT(strcmp(summary.status, "FINISHED") == 0, "Draw status == FINISHED");
    TEST_ASSERT(strcmp(summary.outcome, "DRAW") == 0 && strcmp(summary.reason, "BOARD_FULL") == 0,
                "Draw outcome/reason match");
    TEST_ASSERT(summary.winner_id == 0 && summary.winner_name[0] == '\0', "Draw winner_id=0 and winner_name=''");
    TEST_ASSERT(summary.total_moves == 225 && move_cnt == 225, "total_moves == 225 and move_cnt == 225");

    bool order_ok = true;
    for (uint32_t i = 0; i < move_cnt; ++i) {
        uint32_t exp_seq = i + 1;
        int exp_r = (int)(i / 15);
        int exp_c = (int)(i % 15);
        const char *exp_stone = (exp_seq % 2 == 1) ? "X" : "O";
        const char *exp_user = (exp_seq % 2 == 1) ? "log_x" : "log_o";
        if (moves[i].seq != exp_seq || moves[i].row != exp_r || moves[i].col != exp_c ||
            strcmp(moves[i].stone, exp_stone) != 0 || strcmp(moves[i].username, exp_user) != 0 ||
            moves[i].created_at[0] == '\0') {
            order_ok = false;
            break;
        }
    }
    TEST_ASSERT(order_ok, "All 225 moves ordered by seq ASC with accurate fields");

    /* Truncated read (max_moves = 10) */
    memset(moves, 0, sizeof(moves));
    rc = storage_get_game_log(g225, &summary, moves, 10, &move_cnt);
    TEST_ASSERT(rc == STORAGE_OK && move_cnt == 10 && summary.total_moves == 225,
                "Truncated read max_moves=10 returns 10 moves while total_moves=225");
    TEST_ASSERT(moves[0].seq == 1 && moves[9].seq == 10, "Truncated read returns seq 1..10");

    /* Summary-only read (max_moves = 0, out_moves = NULL) */
    move_cnt = 99;
    rc = storage_get_game_log(g225, &summary, NULL, 0, &move_cnt);
    TEST_ASSERT(rc == STORAGE_OK && move_cnt == 0 && summary.total_moves == 225,
                "Summary-only read (max_moves=0) succeeds with move_cnt=0 and total_moves=225");

    storage_close();
}

/* Test 17: SQLITE_BUSY Contention & Transaction Safety */
void test_storage_busy_contention(void) {
    const char *busy_db = "tests/test_storage_busy.db";
    unlink(busy_db);
    unlink("tests/test_storage_busy.db-wal");
    unlink("tests/test_storage_busy.db-shm");

    int rc = storage_init(busy_db);
    TEST_ASSERT(rc == STORAGE_OK, "storage_init(busy_db) succeeds");

    uint32_t u1 = 0, u2 = 0, gid = 0;
    TEST_ASSERT(storage_register_user("busy_p1", "s1", "h1", &u1) == STORAGE_OK, "reg busy_p1");
    TEST_ASSERT(storage_register_user("busy_p2", "s2", "h2", &u2) == STORAGE_OK, "reg busy_p2");
    TEST_ASSERT(storage_create_game(u1, u2, &gid) == STORAGE_OK, "create busy game");
    TEST_ASSERT(storage_record_move(gid, 1, u1, "X", 7, 7) == STORAGE_OK, "record move 1");

    TEST_ASSERT(storage_set_busy_timeout(-1) == STORAGE_ERR_INVALID,
                "storage_set_busy_timeout(-1) returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_set_busy_timeout(10) == STORAGE_OK,
                "storage_set_busy_timeout(10) returns STORAGE_OK");

    /* Acquire exclusive write lock from a second SQLite connection */
    sqlite3 *ext_db = NULL;
    int ext_rc = sqlite3_open_v2(busy_db, &ext_db, SQLITE_OPEN_READWRITE, NULL);
    TEST_ASSERT(ext_rc == SQLITE_OK && ext_db != NULL, "Open second SQLite connection succeeds");
    ext_rc = sqlite3_exec(ext_db, "BEGIN EXCLUSIVE;", NULL, NULL, NULL);
    TEST_ASSERT(ext_rc == SQLITE_OK, "Second connection acquires BEGIN EXCLUSIVE lock");

    uint32_t dummy_id = 0;
    TEST_ASSERT(storage_register_user("busy_p3", "s3", "h3", &dummy_id) == STORAGE_ERR_BUSY,
                "storage_register_user under write lock returns STORAGE_ERR_BUSY");
    TEST_ASSERT(storage_create_game(u1, u2, &dummy_id) == STORAGE_ERR_BUSY,
                "storage_create_game under write lock returns STORAGE_ERR_BUSY");
    TEST_ASSERT(storage_record_move(gid, 2, u2, "O", 7, 8) == STORAGE_ERR_BUSY,
                "storage_record_move under write lock returns STORAGE_ERR_BUSY");
    TEST_ASSERT(storage_settle_game(gid, "WIN_X", "RESIGN", u1, u2, false) == STORAGE_ERR_BUSY,
                "storage_settle_game under write lock returns STORAGE_ERR_BUSY");
    TEST_ASSERT(storage_abort_game(gid, "DISCONNECT") == STORAGE_ERR_BUSY,
                "storage_abort_game under write lock returns STORAGE_ERR_BUSY");
    TEST_ASSERT(storage_recover_crashed_games() == STORAGE_ERR_BUSY,
                "storage_recover_crashed_games under write lock returns STORAGE_ERR_BUSY");

    /* Release external lock and restore normal busy timeout */
    sqlite3_exec(ext_db, "ROLLBACK;", NULL, NULL, NULL);
    sqlite3_close(ext_db);
    TEST_ASSERT(storage_set_busy_timeout(5000) == STORAGE_OK,
                "Restore storage_set_busy_timeout(5000) succeeds");

    /* Verify no dangling transaction, game still ONGOING, stats still 0 */
    storage_game_summary_t summary;
    uint32_t move_cnt = 0;
    TEST_ASSERT(storage_get_game_log(gid, &summary, NULL, 0, &move_cnt) == STORAGE_OK &&
                strcmp(summary.status, "ONGOING") == 0,
                "Game remains ONGOING after BUSY rollback");

    int p1 = -1, w1 = -1, d1 = -1, l1 = -1;
    TEST_ASSERT(storage_get_user_stats(u1, &p1, &w1, &d1, &l1) == STORAGE_OK && p1 == 0 && w1 == 0,
                "Player 1 stats remain 0 after BUSY rollback");

    /* Now settlement succeeds cleanly and awards +3 once */
    TEST_ASSERT(storage_settle_game(gid, "WIN_X", "RESIGN", u1, u2, false) == STORAGE_OK,
                "storage_settle_game succeeds once lock is released");
    TEST_ASSERT(storage_get_user_stats(u1, &p1, &w1, &d1, &l1) == STORAGE_OK && p1 == 3 && w1 == 1,
                "Player 1 receives +3 points and +1 win after settlement");

    storage_close();
    unlink(busy_db);
    unlink("tests/test_storage_busy.db-wal");
    unlink("tests/test_storage_busy.db-shm");
}
