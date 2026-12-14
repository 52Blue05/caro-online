#include "storage_checks.h"

/* Test 1: Storage Init, Close, and Re-init */
void test_storage_init_and_close(void) {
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

/* Test 2: User Registration & Duplicate Constraints */
void test_storage_register_user(void) {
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

/* Test 3: User Auth Retrieval */
void test_storage_get_user_auth(void) {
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

/* Test 4: User Stats Retrieval */
void test_storage_get_user_stats(void) {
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

/* Test 5: Game Creation & Constraints */
void test_storage_create_game(void) {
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

/* Test 6: Move Recording, Bounds & Sequence Constraints */
void test_storage_record_move(void) {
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
