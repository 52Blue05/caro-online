#include "storage_checks.h"

/* Test 7: Game Settlement — Win (+3/+0) */
void test_storage_settle_game_win(void) {
    /* Create game 2 between player 1 and player 2 */
    uint32_t gid2 = 0;
    int rc = storage_create_game(1, 2, &gid2);
    TEST_ASSERT(rc == STORAGE_OK, "Create game 2 succeeds");

    /* Settle game 2: player 1 wins against player 2 */
    rc = storage_settle_game(gid2, "WIN_X", "FIVE_IN_A_ROW", 1, 2, false);
    TEST_ASSERT(rc == STORAGE_OK, "storage_settle_game(WIN_X) returns STORAGE_OK");

    /* Verify stats: player 1 gets +3 points, +1 win */
    int p1 = 0, w1 = 0, d1 = 0, l1 = 0;
    storage_get_user_stats(1, &p1, &w1, &d1, &l1);
    TEST_ASSERT(p1 == 3, "Winner player 1 points == 3");
    TEST_ASSERT(w1 == 1, "Winner player 1 wins == 1");
    TEST_ASSERT(d1 == 0, "Winner player 1 draws == 0");
    TEST_ASSERT(l1 == 0, "Winner player 1 losses == 0");

    /* Verify stats: player 2 gets +0 points, +1 loss */
    int p2 = 0, w2 = 0, d2 = 0, l2 = 0;
    storage_get_user_stats(2, &p2, &w2, &d2, &l2);
    TEST_ASSERT(p2 == 0, "Loser player 2 points == 0");
    TEST_ASSERT(w2 == 0, "Loser player 2 wins == 0");
    TEST_ASSERT(d2 == 0, "Loser player 2 draws == 0");
    TEST_ASSERT(l2 == 1, "Loser player 2 losses == 1");
}

/* Test 8: Game Settlement — Draw (+1/+1) */
void test_storage_settle_game_draw(void) {
    /* Create game 3 between player 1 and player 2 */
    uint32_t gid3 = 0;
    int rc = storage_create_game(1, 2, &gid3);
    TEST_ASSERT(rc == STORAGE_OK, "Create game 3 succeeds");

    /* Settle game 3: draw */
    rc = storage_settle_game(gid3, "DRAW", "BOARD_FULL", 0, 0, true);
    TEST_ASSERT(rc == STORAGE_OK, "storage_settle_game(DRAW) returns STORAGE_OK");

    /* Verify stats: player 1 gets +1 point, +1 draw (total points: 3+1 = 4) */
    int p1 = 0, w1 = 0, d1 = 0, l1 = 0;
    storage_get_user_stats(1, &p1, &w1, &d1, &l1);
    TEST_ASSERT(p1 == 4, "Player 1 points after draw == 4");
    TEST_ASSERT(w1 == 1, "Player 1 wins after draw == 1");
    TEST_ASSERT(d1 == 1, "Player 1 draws after draw == 1");
    TEST_ASSERT(l1 == 0, "Player 1 losses after draw == 0");

    /* Verify stats: player 2 gets +1 point, +1 draw (total points: 0+1 = 1) */
    int p2 = 0, w2 = 0, d2 = 0, l2 = 0;
    storage_get_user_stats(2, &p2, &w2, &d2, &l2);
    TEST_ASSERT(p2 == 1, "Player 2 points after draw == 1");
    TEST_ASSERT(w2 == 0, "Player 2 wins after draw == 0");
    TEST_ASSERT(d2 == 1, "Player 2 draws after draw == 1");
    TEST_ASSERT(l2 == 1, "Player 2 losses after draw == 1");
}

/* Test 9: Double Settlement & Re-settle Rejection (Idempotency) */
void test_storage_settle_game_double_settle(void) {
    /* Attempt to re-settle game 2 (already FINISHED) */
    int rc = storage_settle_game(2, "WIN_X", "FIVE_IN_A_ROW", 1, 2, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Double settlement on game 2 returns STORAGE_ERR_INVALID");

    /* Attempt to re-settle game 3 (already FINISHED) */
    rc = storage_settle_game(3, "DRAW", "BOARD_FULL", 0, 0, true);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Double settlement on game 3 returns STORAGE_ERR_INVALID");

    /* Verify stats are unchanged */
    int p1 = 0, w1 = 0, d1 = 0, l1 = 0;
    storage_get_user_stats(1, &p1, &w1, &d1, &l1);
    TEST_ASSERT(p1 == 4 && w1 == 1 && d1 == 1 && l1 == 0, "Player 1 stats unchanged after rejected re-settle");

    int p2 = 0, w2 = 0, d2 = 0, l2 = 0;
    storage_get_user_stats(2, &p2, &w2, &d2, &l2);
    TEST_ASSERT(p2 == 1 && w2 == 0 && d2 == 1 && l2 == 1, "Player 2 stats unchanged after rejected re-settle");
}

/* Test 10: Settle Validation & Participant Mismatch */
void test_storage_settle_game_validation(void) {
    /* Register user 3 */
    uint32_t uid3 = 0;
    int rc = storage_register_user("david", "salt3", "hash3", &uid3);
    TEST_ASSERT(rc == STORAGE_OK, "Register 'david' succeeds");

    /* Create game 4 between player 1 and player 2 */
    uint32_t gid4 = 0;
    rc = storage_create_game(1, 2, &gid4);
    TEST_ASSERT(rc == STORAGE_OK, "Create game 4 succeeds");

    /* Settle with user 3 as winner (not a participant) */
    rc = storage_settle_game(gid4, "WIN_X", "RESIGN", uid3, 2, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Settle with non-participant winner returns STORAGE_ERR_INVALID");

    /* Settle with user 3 as loser (not a participant) */
    rc = storage_settle_game(gid4, "WIN_X", "RESIGN", 1, uid3, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Settle with non-participant loser returns STORAGE_ERR_INVALID");

    /* Non-existent game ID */
    rc = storage_settle_game(9999, "WIN_X", "RESIGN", 1, 2, false);
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND, "Settle nonexistent game_id returns STORAGE_ERR_NOTFOUND");

    /* NULL outcome / reason */
    rc = storage_settle_game(gid4, NULL, "RESIGN", 1, 2, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "NULL outcome returns STORAGE_ERR_INVALID");

    rc = storage_settle_game(gid4, "WIN_X", NULL, 1, 2, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "NULL reason returns STORAGE_ERR_INVALID");

    rc = storage_settle_game(gid4, "", "RESIGN", 1, 2, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Empty outcome returns STORAGE_ERR_INVALID");

    /* Win mode with winner_id == 0 or winner == loser */
    rc = storage_settle_game(gid4, "WIN_X", "RESIGN", 0, 2, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Win mode with winner_id == 0 returns STORAGE_ERR_INVALID");

    rc = storage_settle_game(gid4, "WIN_X", "RESIGN", 1, 1, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Win mode with winner == loser returns STORAGE_ERR_INVALID");
}

/* Test 11: Crash Recovery of Ongoing Games */
void test_storage_recover_crashed_games(void) {
    /* At this point, game 1 and game 4 are ONGOING */
    /* Create game 5 between player 2 and player 3 (also ONGOING) */
    uint32_t gid5 = 0;
    int rc = storage_create_game(2, 4, &gid5);
    TEST_ASSERT(rc == STORAGE_OK, "Create game 5 succeeds");

    /* Recover crashed games */
    int recovered = storage_recover_crashed_games();
    /* Games 1, 4, and 5 were ONGOING -> 3 recovered */
    TEST_ASSERT(recovered == 3, "storage_recover_crashed_games recovered 3 ongoing games");

    /* Re-running recovery should find 0 ongoing games */
    recovered = storage_recover_crashed_games();
    TEST_ASSERT(recovered == 0, "Subsequent recovery finds 0 ongoing games");

    /* Settling an interrupted game should be rejected */
    rc = storage_settle_game(gid5, "WIN_X", "RESIGN", 2, 4, false);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Settling an INTERRUPTED game returns STORAGE_ERR_INVALID");
}

/* Test 12: SQL Injection Defense via Prepared Statements */
void test_storage_sql_injection_defense(void) {
    /* Register users with SQL injection payloads */
    const char *payload1 = "admin' OR '1'='1";
    const char *payload2 = "'); DROP TABLE users; --";
    uint32_t uid_inj1 = 0;
    uint32_t uid_inj2 = 0;

    int rc = storage_register_user(payload1, "salt_inj", "hash_inj", &uid_inj1);
    TEST_ASSERT(rc == STORAGE_OK, "Register username with quotes succeeds as literal string");

    rc = storage_register_user(payload2, "salt_inj2", "hash_inj2", &uid_inj2);
    TEST_ASSERT(rc == STORAGE_OK, "Register username with DROP TABLE payload succeeds as literal string");

    /* Lookup user with payload */
    char salt[64] = {0};
    char hash[128] = {0};
    uint32_t found_uid = 0;
    rc = storage_get_user_auth(payload1, &found_uid, salt, sizeof(salt), hash, sizeof(hash));
    TEST_ASSERT(rc == STORAGE_OK, "Auth lookup with SQL payload succeeds");
    TEST_ASSERT(found_uid == uid_inj1, "Found correct UID for SQL payload user");

    /* Verify table users still exists and normal user is intact */
    int p = 0, w = 0, d = 0, l = 0;
    rc = storage_get_user_stats(1, &p, &w, &d, &l);
    TEST_ASSERT(rc == STORAGE_OK, "Table users intact: user 1 stats query succeeds");
}

/* Test 13: Disk-File Database Persistence */
void test_storage_file_db_persistence(void) {
    const char *temp_db = "tests/test_storage_persist.db";
    unlink(temp_db);
    unlink("tests/test_storage_persist.db-wal");
    unlink("tests/test_storage_persist.db-shm");

    /* Open disk DB */
    int rc = storage_init(temp_db);
    TEST_ASSERT(rc == STORAGE_OK, "storage_init(file) returns STORAGE_OK");

    uint32_t persist_uid = 0;
    rc = storage_register_user("persist_guy", "salt_p", "hash_p", &persist_uid);
    TEST_ASSERT(rc == STORAGE_OK, "Register user in file DB succeeds");

    /* Close and reopen */
    storage_close();

    rc = storage_init(temp_db);
    TEST_ASSERT(rc == STORAGE_OK, "Re-opening file DB returns STORAGE_OK");

    char salt[64] = {0};
    char hash[128] = {0};
    uint32_t verify_uid = 0;
    rc = storage_get_user_auth("persist_guy", &verify_uid, salt, sizeof(salt), hash, sizeof(hash));
    TEST_ASSERT(rc == STORAGE_OK, "Query user after reopening file DB succeeds");
    TEST_ASSERT(verify_uid == persist_uid, "Verified UID matches persisted UID");
    TEST_ASSERT(strcmp(salt, "salt_p") == 0, "Persisted salt matches");
    TEST_ASSERT(strcmp(hash, "hash_p") == 0, "Persisted hash matches");

    storage_close();
    unlink(temp_db);
    unlink("tests/test_storage_persist.db-wal");
    unlink("tests/test_storage_persist.db-shm");
}

/* Test 14: Abort Game Lifecycle & Validation */
void test_storage_abort_game(void) {
    int rc = storage_init(":memory:");
    TEST_ASSERT(rc == STORAGE_OK, "Re-init ':memory:' for abort tests succeeds");

    uint32_t u1 = 0, u2 = 0;
    rc = storage_register_user("abort_p1", "s1", "h1", &u1);
    TEST_ASSERT(rc == STORAGE_OK, "Register abort_p1 succeeds");
    rc = storage_register_user("abort_p2", "s2", "h2", &u2);
    TEST_ASSERT(rc == STORAGE_OK, "Register abort_p2 succeeds");

    uint32_t gid = 0;
    rc = storage_create_game(u1, u2, &gid);
    TEST_ASSERT(rc == STORAGE_OK, "Create ongoing game for abort succeeds");

    /* Invalid parameters */
    TEST_ASSERT(storage_abort_game(0, "PLAYER_DISCONNECT") == STORAGE_ERR_INVALID,
                "storage_abort_game(0, ...) returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_abort_game(gid, NULL) == STORAGE_ERR_INVALID,
                "storage_abort_game(gid, NULL) returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_abort_game(gid, "") == STORAGE_ERR_INVALID,
                "storage_abort_game(gid, '') returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_abort_game(99999, "PLAYER_DISCONNECT") == STORAGE_ERR_NOTFOUND,
                "storage_abort_game(nonexistent) returns STORAGE_ERR_NOTFOUND");

    /* Valid abort */
    rc = storage_abort_game(gid, "PLAYER_DISCONNECT");
    TEST_ASSERT(rc == STORAGE_OK, "storage_abort_game succeeds on ONGOING game");

    /* Verify 0 points / wins / draws / losses awarded */
    int p = -1, w = -1, d = -1, l = -1;
    rc = storage_get_user_stats(u1, &p, &w, &d, &l);
    TEST_ASSERT(rc == STORAGE_OK && p == 0 && w == 0 && d == 0 && l == 0,
                "Player 1 has 0 stats after abort");
    rc = storage_get_user_stats(u2, &p, &w, &d, &l);
    TEST_ASSERT(rc == STORAGE_OK && p == 0 && w == 0 && d == 0 && l == 0,
                "Player 2 has 0 stats after abort");

    /* Verify summary via storage_get_game_log */
    storage_game_summary_t summary;
    uint32_t move_cnt = 99;
    rc = storage_get_game_log(gid, &summary, NULL, 0, &move_cnt);
    TEST_ASSERT(rc == STORAGE_OK, "Get summary of aborted game succeeds");
    TEST_ASSERT(strcmp(summary.status, "INTERRUPTED") == 0, "Aborted status == INTERRUPTED");
    TEST_ASSERT(strcmp(summary.outcome, "ABORTED") == 0, "Aborted outcome == ABORTED");
    TEST_ASSERT(summary.winner_id == 0, "Aborted winner_id == 0");
    TEST_ASSERT(summary.winner_name[0] == '\0', "Aborted winner_name == ''");
    TEST_ASSERT(strcmp(summary.reason, "PLAYER_DISCONNECT") == 0, "Aborted reason matches");
    TEST_ASSERT(summary.settled_at[0] != '\0', "Aborted settled_at populated");
    TEST_ASSERT(move_cnt == 0, "Aborted move_cnt == 0");

    /* Re-abort and settle on aborted game must both fail */
    TEST_ASSERT(storage_abort_game(gid, "AGAIN") == STORAGE_ERR_INVALID,
                "Re-aborting INTERRUPTED game returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_settle_game(gid, "WIN_X", "RESIGN", u1, u2, false) == STORAGE_ERR_INVALID,
                "Settling INTERRUPTED game returns STORAGE_ERR_INVALID");

    /* Aborting an already FINISHED game must fail */
    uint32_t gid_fin = 0;
    TEST_ASSERT(storage_create_game(u1, u2, &gid_fin) == STORAGE_OK, "Create game for finish test");
    TEST_ASSERT(storage_settle_game(gid_fin, "WIN_X", "FIVE_IN_A_ROW", u1, u2, false) == STORAGE_OK,
                "Settle game succeeds");
    TEST_ASSERT(storage_abort_game(gid_fin, "LATE_ABORT") == STORAGE_ERR_INVALID,
                "Aborting FINISHED game returns STORAGE_ERR_INVALID");

    storage_close();
}
