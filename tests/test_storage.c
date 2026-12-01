#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include <sqlite3.h>
#include "storage.h"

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

/* ========================================================================= */
/* Test 1: Storage Init, Close, and Re-init                                  */
/* ========================================================================= */
static void test_storage_init_and_close(void) {
    /* NULL path should fail */
    int rc = storage_init(NULL);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "storage_init(NULL) returns STORAGE_ERR_INVALID");

    /* In-memory DB should succeed */
    rc = storage_init(":memory:");
    TEST_ASSERT(rc == STORAGE_OK, "storage_init(':memory:') returns STORAGE_OK");

    /* Close DB */
    storage_close();

    /* Subsequent operation on closed DB should return STORAGE_ERR_GENERIC */
    int points = 0, wins = 0, draws = 0, losses = 0;
    rc = storage_get_user_stats(1, &points, &wins, &draws, &losses);
    TEST_ASSERT(rc == STORAGE_ERR_GENERIC, "storage_get_user_stats on closed DB returns STORAGE_ERR_GENERIC");

    /* Safe double-close */
    storage_close();
    TEST_ASSERT(true, "Double storage_close() is safe");

    /* Re-open in-memory DB */
    rc = storage_init(":memory:");
    TEST_ASSERT(rc == STORAGE_OK, "Re-opening storage_init(':memory:') returns STORAGE_OK");
}

/* ========================================================================= */
/* Test 2: User Registration & Duplicate Constraints                         */
/* ========================================================================= */
static void test_storage_register_user(void) {
    const char *salt1 = "11112222333344445555666677778888";
    const char *hash1 = "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const char *salt2 = "99998888777766665555444433332222";
    const char *hash2 = "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb";

    uint32_t uid1 = 0;
    int rc = storage_register_user("alice", salt1, hash1, &uid1);
    TEST_ASSERT(rc == STORAGE_OK, "Register 'alice' succeeds");
    TEST_ASSERT(uid1 == 1, "First user ID is 1");

    uint32_t uid2 = 0;
    rc = storage_register_user("bob", salt2, hash2, &uid2);
    TEST_ASSERT(rc == STORAGE_OK, "Register 'bob' succeeds");
    TEST_ASSERT(uid2 == 2, "Second user ID is 2");

    /* Duplicate username exact match */
    uint32_t dummy_uid = 0;
    rc = storage_register_user("alice", salt1, hash1, &dummy_uid);
    TEST_ASSERT(rc == STORAGE_ERR_EXISTS, "Exact duplicate 'alice' returns STORAGE_ERR_EXISTS");

    /* Case-variant duplicate: COLLATE NOCASE */
    rc = storage_register_user("Alice", salt1, hash1, &dummy_uid);
    TEST_ASSERT(rc == STORAGE_ERR_EXISTS, "Case-variant duplicate 'Alice' returns STORAGE_ERR_EXISTS");

    rc = storage_register_user("ALICE", salt1, hash1, &dummy_uid);
    TEST_ASSERT(rc == STORAGE_ERR_EXISTS, "Case-variant duplicate 'ALICE' returns STORAGE_ERR_EXISTS");

    /* Parameter validation checks */
    rc = storage_register_user(NULL, salt1, hash1, &dummy_uid);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Register NULL username returns STORAGE_ERR_INVALID");

    rc = storage_register_user("", salt1, hash1, &dummy_uid);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Register empty username returns STORAGE_ERR_INVALID");

    rc = storage_register_user("charlie", NULL, hash1, &dummy_uid);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Register NULL salt returns STORAGE_ERR_INVALID");

    rc = storage_register_user("charlie", salt1, NULL, &dummy_uid);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Register NULL hash returns STORAGE_ERR_INVALID");

    /* NULL out_user_id should still succeed */
    rc = storage_register_user("charlie", salt1, hash1, NULL);
    TEST_ASSERT(rc == STORAGE_OK, "Register with NULL out_user_id succeeds");
}

/* ========================================================================= */
/* Test 3: User Auth Retrieval                                               */
/* ========================================================================= */
static void test_storage_get_user_auth(void) {
    char salt_buf[64] = {0};
    char hash_buf[128] = {0};
    uint32_t uid = 0;

    /* Successful lookup */
    int rc = storage_get_user_auth("alice", &uid, salt_buf, sizeof(salt_buf), hash_buf, sizeof(hash_buf));
    TEST_ASSERT(rc == STORAGE_OK, "Auth lookup for 'alice' returns STORAGE_OK");
    TEST_ASSERT(uid == 1, "Auth lookup returns correct uid (1)");
    TEST_ASSERT(strcmp(salt_buf, "11112222333344445555666677778888") == 0, "Auth salt matches");
    TEST_ASSERT(strcmp(hash_buf, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") == 0, "Auth hash matches");

    /* Case-insensitive lookup */
    memset(salt_buf, 0, sizeof(salt_buf));
    memset(hash_buf, 0, sizeof(hash_buf));
    rc = storage_get_user_auth("ALICE", &uid, salt_buf, sizeof(salt_buf), hash_buf, sizeof(hash_buf));
    TEST_ASSERT(rc == STORAGE_OK, "Case-insensitive auth lookup 'ALICE' returns STORAGE_OK");
    TEST_ASSERT(uid == 1, "Case-insensitive auth returns correct uid (1)");

    /* Non-existent user */
    rc = storage_get_user_auth("nonexistent_user", &uid, salt_buf, sizeof(salt_buf), hash_buf, sizeof(hash_buf));
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND, "Auth lookup for nonexistent user returns STORAGE_ERR_NOTFOUND");

    /* Buffer capacity limits: salt requires >= 33, hash requires >= 65 */
    rc = storage_get_user_auth("alice", &uid, salt_buf, 32, hash_buf, sizeof(hash_buf));
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Undersized salt buffer (<33) returns STORAGE_ERR_INVALID");

    rc = storage_get_user_auth("alice", &uid, salt_buf, sizeof(salt_buf), hash_buf, 64);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Undersized hash buffer (<65) returns STORAGE_ERR_INVALID");

    /* NULL parameters */
    rc = storage_get_user_auth(NULL, &uid, salt_buf, sizeof(salt_buf), hash_buf, sizeof(hash_buf));
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "NULL username returns STORAGE_ERR_INVALID");

    rc = storage_get_user_auth("alice", &uid, NULL, sizeof(salt_buf), hash_buf, sizeof(hash_buf));
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "NULL salt_buf returns STORAGE_ERR_INVALID");

    rc = storage_get_user_auth("alice", &uid, salt_buf, sizeof(salt_buf), NULL, sizeof(hash_buf));
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "NULL hash_buf returns STORAGE_ERR_INVALID");
}

/* ========================================================================= */
/* Test 4: User Stats Retrieval                                              */
/* ========================================================================= */
static void test_storage_get_user_stats(void) {
    int points = -1, wins = -1, draws = -1, losses = -1;

    /* Initial stats for newly registered user should be 0 */
    int rc = storage_get_user_stats(1, &points, &wins, &draws, &losses);
    TEST_ASSERT(rc == STORAGE_OK, "get_user_stats for user 1 returns STORAGE_OK");
    TEST_ASSERT(points == 0, "Initial points == 0");
    TEST_ASSERT(wins == 0, "Initial wins == 0");
    TEST_ASSERT(draws == 0, "Initial draws == 0");
    TEST_ASSERT(losses == 0, "Initial losses == 0");

    /* Partial retrieval with some NULL pointers */
    int points_only = -1;
    rc = storage_get_user_stats(1, &points_only, NULL, NULL, NULL);
    TEST_ASSERT(rc == STORAGE_OK, "Partial get_user_stats (points only) returns STORAGE_OK");
    TEST_ASSERT(points_only == 0, "Partial points value is 0");

    /* Invalid user_id == 0 */
    rc = storage_get_user_stats(0, &points, &wins, &draws, &losses);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "user_id == 0 returns STORAGE_ERR_INVALID");

    /* Non-existent user_id */
    rc = storage_get_user_stats(9999, &points, &wins, &draws, &losses);
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND, "Nonexistent user_id returns STORAGE_ERR_NOTFOUND");
}

/* ========================================================================= */
/* Test 5: Game Creation & Constraints                                       */
/* ========================================================================= */
static void test_storage_create_game(void) {
    uint32_t gid1 = 0;

    /* Valid game creation between alice (1) and bob (2) */
    int rc = storage_create_game(1, 2, &gid1);
    TEST_ASSERT(rc == STORAGE_OK, "storage_create_game(1, 2) succeeds");
    TEST_ASSERT(gid1 == 1, "First game ID is 1");

    /* Same player for X and O rejected by CHECK (player_x_id <> player_o_id) */
    uint32_t dummy_gid = 0;
    rc = storage_create_game(1, 1, &dummy_gid);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Game with same player (1, 1) returns STORAGE_ERR_INVALID");

    /* Player ID == 0 rejected */
    rc = storage_create_game(0, 2, &dummy_gid);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Game with player_x_id == 0 returns STORAGE_ERR_INVALID");

    rc = storage_create_game(1, 0, &dummy_gid);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Game with player_o_id == 0 returns STORAGE_ERR_INVALID");

    /* NULL out_game_id rejected */
    rc = storage_create_game(1, 2, NULL);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Game with NULL out_game_id returns STORAGE_ERR_INVALID");

    /* Non-existent player rejected by Foreign Key constraint */
    rc = storage_create_game(9999, 2, &dummy_gid);
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND, "Game with nonexistent player_x_id returns STORAGE_ERR_NOTFOUND (FK)");

    rc = storage_create_game(1, 9999, &dummy_gid);
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND, "Game with nonexistent player_o_id returns STORAGE_ERR_NOTFOUND (FK)");
}

/* ========================================================================= */
/* Test 6: Move Recording, Bounds & Sequence Constraints                     */
/* ========================================================================= */
static void test_storage_record_move(void) {
    /* Valid moves in game 1 */
    int rc = storage_record_move(1, 1, 1, "X", 7, 7);
    TEST_ASSERT(rc == STORAGE_OK, "Record valid move 1 (seq=1, stone='X', row=7, col=7) succeeds");

    rc = storage_record_move(1, 2, 2, "O", 7, 8);
    TEST_ASSERT(rc == STORAGE_OK, "Record valid move 2 (seq=2, stone='O', row=7, col=8) succeeds");

    /* Duplicate sequence number in same game (UNIQUE(game_id, seq)) */
    rc = storage_record_move(1, 2, 1, "X", 8, 8);
    TEST_ASSERT(rc == STORAGE_ERR_EXISTS, "Duplicate seq=2 in game 1 returns STORAGE_ERR_EXISTS");

    /* Duplicate coordinate placement in same game (UNIQUE(game_id, row, col)) */
    rc = storage_record_move(1, 3, 1, "X", 7, 7);
    TEST_ASSERT(rc == STORAGE_ERR_EXISTS, "Duplicate coordinate (7,7) returns STORAGE_ERR_EXISTS");

    /* Corner coordinate tests [0..14] */
    rc = storage_record_move(1, 3, 1, "X", 0, 0);
    TEST_ASSERT(rc == STORAGE_OK, "Boundary move at (0, 0) succeeds");

    rc = storage_record_move(1, 4, 2, "O", 14, 14);
    TEST_ASSERT(rc == STORAGE_OK, "Boundary move at (14, 14) succeeds");

    /* Out of bounds row/col rejected */
    rc = storage_record_move(1, 5, 1, "X", -1, 5);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Negative row (-1) returns STORAGE_ERR_INVALID");

    rc = storage_record_move(1, 5, 1, "X", 15, 5);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Row 15 returns STORAGE_ERR_INVALID");

    rc = storage_record_move(1, 5, 1, "X", 5, -1);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Negative col (-1) returns STORAGE_ERR_INVALID");

    rc = storage_record_move(1, 5, 1, "X", 5, 15);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Col 15 returns STORAGE_ERR_INVALID");

    /* Sequence boundary checks [1..225] */
    rc = storage_record_move(1, 0, 1, "X", 5, 5);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "seq == 0 returns STORAGE_ERR_INVALID");

    rc = storage_record_move(1, 226, 1, "X", 5, 5);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "seq == 226 returns STORAGE_ERR_INVALID");

    /* Invalid stone checks */
    rc = storage_record_move(1, 5, 1, "Z", 5, 5);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Invalid stone 'Z' returns STORAGE_ERR_INVALID");

    rc = storage_record_move(1, 5, 1, "", 5, 5);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "Empty stone string returns STORAGE_ERR_INVALID");

    rc = storage_record_move(1, 5, 1, NULL, 5, 5);
    TEST_ASSERT(rc == STORAGE_ERR_INVALID, "NULL stone pointer returns STORAGE_ERR_INVALID");

    /* Non-existent game_id (FK failure) */
    rc = storage_record_move(9999, 1, 1, "X", 5, 5);
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND, "Move on nonexistent game_id returns STORAGE_ERR_NOTFOUND");

    /* Non-existent user_id (FK failure) */
    rc = storage_record_move(1, 5, 9999, "X", 5, 5);
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND, "Move with nonexistent user_id returns STORAGE_ERR_NOTFOUND");
}

/* ========================================================================= */
/* Test 7: Game Settlement — Win (+3/+0)                                     */
/* ========================================================================= */
static void test_storage_settle_game_win(void) {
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

/* ========================================================================= */
/* Test 8: Game Settlement — Draw (+1/+1)                                    */
/* ========================================================================= */
static void test_storage_settle_game_draw(void) {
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

/* ========================================================================= */
/* Test 9: Double Settlement & Re-settle Rejection (Idempotency)             */
/* ========================================================================= */
static void test_storage_settle_game_double_settle(void) {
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

/* ========================================================================= */
/* Test 10: Settle Validation & Participant Mismatch                         */
/* ========================================================================= */
static void test_storage_settle_game_validation(void) {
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

/* ========================================================================= */
/* Test 11: Crash Recovery of Ongoing Games                                  */
/* ========================================================================= */
static void test_storage_recover_crashed_games(void) {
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

/* ========================================================================= */
/* Test 12: SQL Injection Defense via Prepared Statements                    */
/* ========================================================================= */
static void test_storage_sql_injection_defense(void) {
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

/* ========================================================================= */
/* Test 13: Disk-File Database Persistence                                   */
/* ========================================================================= */
static void test_storage_file_db_persistence(void) {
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

/* ========================================================================= */
/* Test 14: Abort Game Lifecycle & Validation                                */
/* ========================================================================= */
static void test_storage_abort_game(void) {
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

/* ========================================================================= */
/* Test 15: Leaderboard Ordering, Ties & Pagination                          */
/* ========================================================================= */
static void test_storage_get_leaderboard(void) {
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

/* ========================================================================= */
/* Test 16: Game Log Summary & Ordered Moves (0 .. 225 moves)                */
/* ========================================================================= */
static void test_storage_get_game_log(void) {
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

/* ========================================================================= */
/* Test 17: SQLITE_BUSY Contention & Transaction Safety                      */
/* ========================================================================= */
static void test_storage_busy_contention(void) {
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

/* ========================================================================= */
/* Helpers for Tests 18-22                                                   */
/* ========================================================================= */
static void cleanup_db_files(const char *db_path) {
    char wal[256], shm[256];
    snprintf(wal, sizeof(wal), "%s-wal", db_path);
    snprintf(shm, sizeof(shm), "%s-shm", db_path);
    chmod(db_path, 0644);
    chmod(wal, 0644);
    chmod(shm, 0644);
    unlink(db_path);
    unlink(wal);
    unlink(shm);
}

static void *delayed_unlock_thread(void *arg) {
    sqlite3 *ext_db = (sqlite3 *)arg;
    struct timespec ts = { 0, 200 * 1000 * 1000L };
    nanosleep(&ts, NULL);
    (void)sqlite3_exec(ext_db, "ROLLBACK;", NULL, NULL, NULL);
    sqlite3_close(ext_db);
    return NULL;
}

static long elapsed_ms(const struct timespec *start, const struct timespec *end) {
    return (long)((end->tv_sec - start->tv_sec) * 1000L +
                  (end->tv_nsec - start->tv_nsec) / 1000000L);
}

/* ========================================================================= */
/* Test 18: Crash Recovery Preserves FINISHED Games, Moves & Stats           */
/* ========================================================================= */
static void test_storage_recover_preserves_finished_and_moves(void) {
    char db_path[128];
    snprintf(db_path, sizeof(db_path), "/tmp/test_caro_recover_%ld.db", (long)getpid());
    cleanup_db_files(db_path);

    int rc = storage_init(db_path);
    TEST_ASSERT(rc == STORAGE_OK, "storage_init(recover_db) returns STORAGE_OK");

    uint32_t ux1 = 0, uo1 = 0, ux2 = 0, uo2 = 0;
    TEST_ASSERT(storage_register_user("rec_x1", "s1", "h1", &ux1) == STORAGE_OK, "reg rec_x1");
    TEST_ASSERT(storage_register_user("rec_o1", "s2", "h2", &uo1) == STORAGE_OK, "reg rec_o1");
    TEST_ASSERT(storage_register_user("rec_x2", "s3", "h3", &ux2) == STORAGE_OK, "reg rec_x2");
    TEST_ASSERT(storage_register_user("rec_o2", "s4", "h4", &uo2) == STORAGE_OK, "reg rec_o2");

    uint32_t gid_fin = 0, gid_ong = 0;
    TEST_ASSERT(storage_create_game(ux1, uo1, &gid_fin) == STORAGE_OK, "create finished game");
    TEST_ASSERT(storage_record_move(gid_fin, 1, ux1, "X", 7, 7) == STORAGE_OK, "fin move 1");
    TEST_ASSERT(storage_record_move(gid_fin, 2, uo1, "O", 7, 8) == STORAGE_OK, "fin move 2");
    TEST_ASSERT(storage_settle_game(gid_fin, "WIN_X", "FIVE_IN_A_ROW", ux1, uo1, false) == STORAGE_OK,
                "settle finished game");

    TEST_ASSERT(storage_create_game(ux2, uo2, &gid_ong) == STORAGE_OK, "create ongoing game");
    TEST_ASSERT(storage_record_move(gid_ong, 1, ux2, "X", 5, 5) == STORAGE_OK, "ong move 1");
    TEST_ASSERT(storage_record_move(gid_ong, 2, uo2, "O", 5, 6) == STORAGE_OK, "ong move 2");

    /* Simulate server crash & restart */
    storage_close();
    rc = storage_init(db_path);
    TEST_ASSERT(rc == STORAGE_OK, "Re-open recover_db after restart succeeds");

    int recovered = storage_recover_crashed_games();
    TEST_ASSERT(recovered == 1, "Recover crashed games converts exactly 1 ONGOING game");

    /* FINISHED game and its moves must be completely preserved */
    storage_game_summary_t sum_fin;
    storage_move_entry_t moves_fin[8];
    uint32_t cnt_fin = 0;
    rc = storage_get_game_log(gid_fin, &sum_fin, moves_fin, 8, &cnt_fin);
    TEST_ASSERT(rc == STORAGE_OK, "Read FINISHED game log after recovery");
    TEST_ASSERT(strcmp(sum_fin.status, "FINISHED") == 0, "FINISHED status preserved");
    TEST_ASSERT(strcmp(sum_fin.outcome, "WIN_X") == 0, "FINISHED outcome preserved");
    TEST_ASSERT(strcmp(sum_fin.reason, "FIVE_IN_A_ROW") == 0, "FINISHED reason preserved");
    TEST_ASSERT(sum_fin.winner_id == ux1, "FINISHED winner_id preserved");
    TEST_ASSERT(sum_fin.total_moves == 2 && cnt_fin == 2, "FINISHED 2 moves preserved");
    TEST_ASSERT(moves_fin[0].seq == 1 && moves_fin[0].row == 7 && moves_fin[0].col == 7 &&
                moves_fin[1].seq == 2 && moves_fin[1].row == 7 && moves_fin[1].col == 8,
                "FINISHED move coordinates intact");

    /* ONGOING game must be INTERRUPTED / SERVER_CRASH with moves intact */
    storage_game_summary_t sum_ong;
    storage_move_entry_t moves_ong[8];
    uint32_t cnt_ong = 0;
    rc = storage_get_game_log(gid_ong, &sum_ong, moves_ong, 8, &cnt_ong);
    TEST_ASSERT(rc == STORAGE_OK, "Read recovered game log succeeds");
    TEST_ASSERT(strcmp(sum_ong.status, "INTERRUPTED") == 0, "Recovered status == INTERRUPTED");
    TEST_ASSERT(strcmp(sum_ong.reason, "SERVER_CRASH") == 0, "Recovered reason == SERVER_CRASH");
    TEST_ASSERT(sum_ong.outcome[0] == '\0', "Recovered outcome empty");
    TEST_ASSERT(sum_ong.winner_id == 0, "Recovered winner_id == 0");
    TEST_ASSERT(sum_ong.settled_at[0] != '\0', "Recovered settled_at populated");
    TEST_ASSERT(sum_ong.total_moves == 2 && cnt_ong == 2, "Recovered game 2 moves preserved");
    TEST_ASSERT(moves_ong[0].seq == 1 && moves_ong[0].row == 5 && moves_ong[0].col == 5 &&
                moves_ong[1].seq == 2 && moves_ong[1].row == 5 && moves_ong[1].col == 6,
                "Recovered move coordinates intact");

    /* User stats: FINISHED preserved, ONGOING/INTERRUPTED zero stats */
    int p = -1, w = -1, d = -1, l = -1;
    TEST_ASSERT(storage_get_user_stats(ux1, &p, &w, &d, &l) == STORAGE_OK &&
                p == 3 && w == 1 && d == 0 && l == 0, "ux1 stats (3,1,0,0) preserved");
    TEST_ASSERT(storage_get_user_stats(uo1, &p, &w, &d, &l) == STORAGE_OK &&
                p == 0 && w == 0 && d == 0 && l == 1, "uo1 stats (0,0,0,1) preserved");
    TEST_ASSERT(storage_get_user_stats(ux2, &p, &w, &d, &l) == STORAGE_OK &&
                p == 0 && w == 0 && d == 0 && l == 0, "ux2 stats remain (0,0,0,0)");
    TEST_ASSERT(storage_get_user_stats(uo2, &p, &w, &d, &l) == STORAGE_OK &&
                p == 0 && w == 0 && d == 0 && l == 0, "uo2 stats remain (0,0,0,0)");

    storage_close();
    cleanup_db_files(db_path);
}

/* ========================================================================= */
/* Test 19: Abort Game with Recorded Moves Preserves Moves & 0 Stats         */
/* ========================================================================= */
static void test_storage_abort_game_with_moves(void) {
    int rc = storage_init(":memory:");
    TEST_ASSERT(rc == STORAGE_OK, "Init ':memory:' for abort-with-moves test");

    uint32_t u1 = 0, u2 = 0, gid = 0;
    TEST_ASSERT(storage_register_user("abm_x", "sx", "hx", &u1) == STORAGE_OK, "reg abm_x");
    TEST_ASSERT(storage_register_user("abm_o", "so", "ho", &u2) == STORAGE_OK, "reg abm_o");
    TEST_ASSERT(storage_create_game(u1, u2, &gid) == STORAGE_OK, "create game");

    TEST_ASSERT(storage_record_move(gid, 1, u1, "X", 7, 7) == STORAGE_OK, "move 1");
    TEST_ASSERT(storage_record_move(gid, 2, u2, "O", 7, 8) == STORAGE_OK, "move 2");
    TEST_ASSERT(storage_record_move(gid, 3, u1, "X", 8, 8) == STORAGE_OK, "move 3");

    rc = storage_abort_game(gid, "PLAYER_DISCONNECT");
    TEST_ASSERT(rc == STORAGE_OK, "storage_abort_game with recorded moves succeeds");

    int p = -1, w = -1, d = -1, l = -1;
    TEST_ASSERT(storage_get_user_stats(u1, &p, &w, &d, &l) == STORAGE_OK &&
                p == 0 && w == 0 && d == 0 && l == 0, "u1 has 0 stats after abort");
    TEST_ASSERT(storage_get_user_stats(u2, &p, &w, &d, &l) == STORAGE_OK &&
                p == 0 && w == 0 && d == 0 && l == 0, "u2 has 0 stats after abort");

    storage_game_summary_t summary;
    storage_move_entry_t moves[10];
    uint32_t move_cnt = 0;
    rc = storage_get_game_log(gid, &summary, moves, 10, &move_cnt);
    TEST_ASSERT(rc == STORAGE_OK, "get_game_log after abort succeeds");
    TEST_ASSERT(strcmp(summary.status, "INTERRUPTED") == 0, "aborted status == INTERRUPTED");
    TEST_ASSERT(strcmp(summary.outcome, "ABORTED") == 0, "aborted outcome == ABORTED");
    TEST_ASSERT(strcmp(summary.reason, "PLAYER_DISCONNECT") == 0, "aborted reason == PLAYER_DISCONNECT");
    TEST_ASSERT(summary.winner_id == 0, "aborted winner_id == 0");
    TEST_ASSERT(summary.total_moves == 3 && move_cnt == 3, "all 3 moves preserved");
    TEST_ASSERT(moves[0].seq == 1 && strcmp(moves[0].stone, "X") == 0 &&
                moves[0].row == 7 && moves[0].col == 7, "move 1 intact");
    TEST_ASSERT(moves[1].seq == 2 && strcmp(moves[1].stone, "O") == 0 &&
                moves[1].row == 7 && moves[1].col == 8, "move 2 intact");
    TEST_ASSERT(moves[2].seq == 3 && strcmp(moves[2].stone, "X") == 0 &&
                moves[2].row == 8 && moves[2].col == 8, "move 3 intact");

    storage_close();
}

/* ========================================================================= */
/* Test 20: Non-BUSY DB Write Error Paths (CANTOPEN & SQLITE_READONLY)       */
/* ========================================================================= */
static void test_storage_error_paths(void) {
    /* Empty path -> STORAGE_ERR_INVALID */
    TEST_ASSERT(storage_init("") == STORAGE_ERR_INVALID,
                "storage_init('') returns STORAGE_ERR_INVALID");

    /* Non-existent directory -> STORAGE_ERR_GENERIC and g_db remains NULL */
    int rc = storage_init("/tmp/caro_nonexistent_dir_xyz_99999/cannot_open.db");
    TEST_ASSERT(rc == STORAGE_ERR_GENERIC,
                "storage_init on unwritable nonexistent dir returns STORAGE_ERR_GENERIC");
    int p = 0, w = 0, d = 0, l = 0;
    TEST_ASSERT(storage_get_user_stats(1, &p, &w, &d, &l) == STORAGE_ERR_GENERIC,
                "g_db remains closed after failed storage_init");

    /* Read-only SQLite file on /tmp (tmpfs supports POSIX chmod 0444) */
    char ro_db[128];
    snprintf(ro_db, sizeof(ro_db), "/tmp/test_caro_ro_%ld.db", (long)getpid());
    cleanup_db_files(ro_db);

    TEST_ASSERT(storage_init(ro_db) == STORAGE_OK, "Init ro_db before chmod");
    uint32_t u1 = 0, u2 = 0, gid = 0;
    TEST_ASSERT(storage_register_user("ro_p1", "s1", "h1", &u1) == STORAGE_OK, "reg ro_p1");
    TEST_ASSERT(storage_register_user("ro_p2", "s2", "h2", &u2) == STORAGE_OK, "reg ro_p2");
    TEST_ASSERT(storage_create_game(u1, u2, &gid) == STORAGE_OK, "create ro game");
    TEST_ASSERT(storage_record_move(gid, 1, u1, "X", 7, 7) == STORAGE_OK, "record ro move");
    storage_close();

    if (geteuid() != 0) {
        TEST_ASSERT(chmod(ro_db, 0444) == 0, "chmod 0444 on ro_db succeeds");
        TEST_ASSERT(storage_init(ro_db) == STORAGE_OK,
                    "storage_init on existing 0444 DB succeeds (DDL no-op)");

        uint32_t dummy_id = 0;
        TEST_ASSERT(storage_register_user("ro_p3", "s3", "h3", &dummy_id) == STORAGE_ERR_GENERIC,
                    "storage_register_user on read-only DB returns STORAGE_ERR_GENERIC");
        TEST_ASSERT(storage_create_game(u1, u2, &dummy_id) == STORAGE_ERR_GENERIC,
                    "storage_create_game on read-only DB returns STORAGE_ERR_GENERIC");
        TEST_ASSERT(storage_record_move(gid, 2, u2, "O", 7, 8) == STORAGE_ERR_GENERIC,
                    "storage_record_move on read-only DB returns STORAGE_ERR_GENERIC");
        TEST_ASSERT(storage_settle_game(gid, "WIN_X", "RESIGN", u1, u2, false) == STORAGE_ERR_GENERIC,
                    "storage_settle_game on read-only DB returns STORAGE_ERR_GENERIC");
        TEST_ASSERT(storage_abort_game(gid, "ABORT") == STORAGE_ERR_GENERIC,
                    "storage_abort_game on read-only DB returns STORAGE_ERR_GENERIC");
        TEST_ASSERT(storage_recover_crashed_games() == STORAGE_ERR_GENERIC,
                    "storage_recover_crashed_games on read-only DB returns STORAGE_ERR_GENERIC");

        /* Reads still succeed cleanly */
        TEST_ASSERT(storage_get_user_stats(u1, &p, &w, &d, &l) == STORAGE_OK && p == 0,
                    "storage_get_user_stats still succeeds on read-only DB");
        storage_game_summary_t summary;
        uint32_t move_cnt = 0;
        TEST_ASSERT(storage_get_game_log(gid, &summary, NULL, 0, &move_cnt) == STORAGE_OK &&
                    strcmp(summary.status, "ONGOING") == 0 && summary.total_moves == 1,
                    "storage_get_game_log still succeeds with untouched data on read-only DB");

        storage_close();
    }

    cleanup_db_files(ro_db);
}

/* ========================================================================= */
/* Test 21: storage_get_username_by_id                                       */
/* ========================================================================= */
static void test_storage_get_username_by_id(void) {
    char buf[64];
    storage_close();
    TEST_ASSERT(storage_get_username_by_id(1, buf, sizeof(buf)) == STORAGE_ERR_GENERIC,
                "storage_get_username_by_id on closed DB returns STORAGE_ERR_GENERIC");

    TEST_ASSERT(storage_init(":memory:") == STORAGE_OK, "Init ':memory:' for username lookup");

    /* Invalid arguments */
    TEST_ASSERT(storage_get_username_by_id(0, buf, sizeof(buf)) == STORAGE_ERR_INVALID,
                "user_id == 0 returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_get_username_by_id(1, NULL, sizeof(buf)) == STORAGE_ERR_INVALID,
                "NULL username_out returns STORAGE_ERR_INVALID");
    TEST_ASSERT(storage_get_username_by_id(1, buf, 0) == STORAGE_ERR_INVALID,
                "max_len == 0 returns STORAGE_ERR_INVALID");

    uint32_t uid = 0;
    TEST_ASSERT(storage_register_user("MixedCase_Alice", "s1", "h1", &uid) == STORAGE_OK,
                "Register MixedCase_Alice succeeds");

    /* Normal lookup preserves exact stored casing */
    memset(buf, 'Z', sizeof(buf));
    int rc = storage_get_username_by_id(uid, buf, sizeof(buf));
    TEST_ASSERT(rc == STORAGE_OK && strcmp(buf, "MixedCase_Alice") == 0,
                "Lookup preserves canonical mixed case username");

    /* Exact fit buffer: strlen("MixedCase_Alice") == 15 -> max_len == 16 */
    char exact_buf[16];
    memset(exact_buf, 'Z', sizeof(exact_buf));
    rc = storage_get_username_by_id(uid, exact_buf, sizeof(exact_buf));
    TEST_ASSERT(rc == STORAGE_OK && strcmp(exact_buf, "MixedCase_Alice") == 0,
                "Exact fit buffer (16 bytes) returns STORAGE_OK");

    /* Undersized buffers must fail cleanly and clear output */
    char tiny[5];
    memset(tiny, 'Z', sizeof(tiny));
    rc = storage_get_username_by_id(uid, tiny, sizeof(tiny));
    TEST_ASSERT(rc == STORAGE_ERR_INVALID && tiny[0] == '\0',
                "Undersized buffer (5 bytes) returns STORAGE_ERR_INVALID and NULs buf[0]");

    char almost[15];
    memset(almost, 'Z', sizeof(almost));
    rc = storage_get_username_by_id(uid, almost, sizeof(almost));
    TEST_ASSERT(rc == STORAGE_ERR_INVALID && almost[0] == '\0',
                "Off-by-one undersized buffer (15 bytes) returns STORAGE_ERR_INVALID");

    /* Missing user ID */
    memset(buf, 'Z', sizeof(buf));
    rc = storage_get_username_by_id(99999, buf, sizeof(buf));
    TEST_ASSERT(rc == STORAGE_ERR_NOTFOUND && buf[0] == '\0',
                "Nonexistent user_id returns STORAGE_ERR_NOTFOUND");

    storage_close();
}

/* ========================================================================= */
/* Test 22: CARO_DB_BUSY_TIMEOUT Env Var Override & Validation               */
/* ========================================================================= */
static void test_storage_busy_timeout_env(void) {
    char env_db[128];
    snprintf(env_db, sizeof(env_db), "/tmp/test_caro_env_%ld.db", (long)getpid());
    cleanup_db_files(env_db);

    unsetenv("CARO_DB_BUSY_TIMEOUT");
    TEST_ASSERT(storage_init(env_db) == STORAGE_OK, "Init env_db");
    uint32_t seed_id = 0;
    TEST_ASSERT(storage_register_user("env_seed", "s", "h", &seed_id) == STORAGE_OK, "Seed env_db");
    storage_close();

    /* Case A: CARO_DB_BUSY_TIMEOUT=50 fails with BUSY well under 500ms */
    TEST_ASSERT(setenv("CARO_DB_BUSY_TIMEOUT", "50", 1) == 0, "setenv CARO_DB_BUSY_TIMEOUT=50");
    TEST_ASSERT(storage_init(env_db) == STORAGE_OK, "Init with CARO_DB_BUSY_TIMEOUT=50");

    sqlite3 *ext_db = NULL;
    TEST_ASSERT(sqlite3_open_v2(env_db, &ext_db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK,
                "Open ext_db for 50ms test");
    TEST_ASSERT(sqlite3_exec(ext_db, "BEGIN EXCLUSIVE;", NULL, NULL, NULL) == SQLITE_OK,
                "Acquire exclusive lock for 50ms test");

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    uint32_t dummy_id = 0;
    int rc = storage_register_user("env_u50", "s", "h", &dummy_id);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    TEST_ASSERT(rc == STORAGE_ERR_BUSY && elapsed_ms(&t0, &t1) < 500,
                "CARO_DB_BUSY_TIMEOUT=50 returns STORAGE_ERR_BUSY in < 500ms");

    (void)sqlite3_exec(ext_db, "ROLLBACK;", NULL, NULL, NULL);
    sqlite3_close(ext_db);
    storage_close();

    /* Case B: CARO_DB_BUSY_TIMEOUT=0 fails immediately (< 100ms) */
    TEST_ASSERT(setenv("CARO_DB_BUSY_TIMEOUT", "0", 1) == 0, "setenv CARO_DB_BUSY_TIMEOUT=0");
    TEST_ASSERT(storage_init(env_db) == STORAGE_OK, "Init with CARO_DB_BUSY_TIMEOUT=0");

    ext_db = NULL;
    TEST_ASSERT(sqlite3_open_v2(env_db, &ext_db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK,
                "Open ext_db for 0ms test");
    TEST_ASSERT(sqlite3_exec(ext_db, "BEGIN EXCLUSIVE;", NULL, NULL, NULL) == SQLITE_OK,
                "Acquire exclusive lock for 0ms test");

    clock_gettime(CLOCK_MONOTONIC, &t0);
    rc = storage_register_user("env_u0", "s", "h", &dummy_id);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    TEST_ASSERT(rc == STORAGE_ERR_BUSY && elapsed_ms(&t0, &t1) < 100,
                "CARO_DB_BUSY_TIMEOUT=0 returns STORAGE_ERR_BUSY immediately (< 100ms)");

    (void)sqlite3_exec(ext_db, "ROLLBACK;", NULL, NULL, NULL);
    sqlite3_close(ext_db);
    storage_close();

    /* Case C: Invalid env values fall back to default (wait out 200ms lock) */
    const char *invalid_vals[2] = { "abc", "-10" };
    const char *invalid_users[2] = { "env_u_abc", "env_u_neg" };
    for (int i = 0; i < 2; i++) {
        TEST_ASSERT(setenv("CARO_DB_BUSY_TIMEOUT", invalid_vals[i], 1) == 0,
                    "setenv invalid CARO_DB_BUSY_TIMEOUT");
        TEST_ASSERT(storage_init(env_db) == STORAGE_OK,
                    "Init with invalid CARO_DB_BUSY_TIMEOUT falls back cleanly");

        ext_db = NULL;
        TEST_ASSERT(sqlite3_open_v2(env_db, &ext_db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK,
                    "Open ext_db for fallback test");
        TEST_ASSERT(sqlite3_exec(ext_db, "BEGIN EXCLUSIVE;", NULL, NULL, NULL) == SQLITE_OK,
                    "Acquire exclusive lock for 200ms fallback test");

        pthread_t th;
        TEST_ASSERT(pthread_create(&th, NULL, delayed_unlock_thread, ext_db) == 0,
                    "Spawn 200ms delayed_unlock_thread");

        rc = storage_register_user(invalid_users[i], "s", "h", &dummy_id);
        pthread_join(th, NULL);
        TEST_ASSERT(rc == STORAGE_OK,
                    "Invalid CARO_DB_BUSY_TIMEOUT falls back to >=200ms default and succeeds");
        storage_close();
    }

    /* Case D: Unset env var uses default (waits out 200ms lock) */
    unsetenv("CARO_DB_BUSY_TIMEOUT");
    TEST_ASSERT(storage_init(env_db) == STORAGE_OK, "Init with unset CARO_DB_BUSY_TIMEOUT");
    ext_db = NULL;
    TEST_ASSERT(sqlite3_open_v2(env_db, &ext_db, SQLITE_OPEN_READWRITE, NULL) == SQLITE_OK,
                "Open ext_db for default test");
    TEST_ASSERT(sqlite3_exec(ext_db, "BEGIN EXCLUSIVE;", NULL, NULL, NULL) == SQLITE_OK,
                "Acquire exclusive lock for 200ms default test");

    pthread_t th_def;
    TEST_ASSERT(pthread_create(&th_def, NULL, delayed_unlock_thread, ext_db) == 0,
                "Spawn 200ms delayed_unlock_thread for default test");
    rc = storage_register_user("env_u_def", "s", "h", &dummy_id);
    pthread_join(th_def, NULL);
    TEST_ASSERT(rc == STORAGE_OK, "Default busy timeout waits out 200ms lock and succeeds");

    storage_close();
    unsetenv("CARO_DB_BUSY_TIMEOUT");
    cleanup_db_files(env_db);
}

/* ========================================================================= */
/* Main Test Runner                                                          */
/* ========================================================================= */
int main(void) {
    printf("=========================================\n");
    printf("     RUNNING STORAGE UNIT TESTS (M2)     \n");
    printf("=========================================\n");

    test_storage_init_and_close();
    test_storage_register_user();
    test_storage_get_user_auth();
    test_storage_get_user_stats();
    test_storage_create_game();
    test_storage_record_move();
    test_storage_settle_game_win();
    test_storage_settle_game_draw();
    test_storage_settle_game_double_settle();
    test_storage_settle_game_validation();
    test_storage_recover_crashed_games();
    test_storage_sql_injection_defense();
    test_storage_file_db_persistence();
    test_storage_abort_game();
    test_storage_get_leaderboard();
    test_storage_get_game_log();
    test_storage_busy_contention();
    test_storage_recover_preserves_finished_and_moves();
    test_storage_abort_game_with_moves();
    test_storage_error_paths();
    test_storage_get_username_by_id();
    test_storage_busy_timeout_env();

    printf("=========================================\n");
    printf("   RESULTS: %d / %d tests passed\n", g_tests_passed, g_tests_run);
    printf("=========================================\n");

    return (g_tests_passed == g_tests_run) ? 0 : 1;
}
