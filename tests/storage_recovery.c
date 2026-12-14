#include "storage_checks.h"

/* Helpers for Tests 18-22 */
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

/* Test 18: Crash Recovery Preserves FINISHED Games, Moves & Stats */
void test_storage_recover_preserves_finished_and_moves(void) {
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

/* Test 19: Abort Game with Recorded Moves Preserves Moves & 0 Stats */
void test_storage_abort_game_with_moves(void) {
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

/* Test 20: Non-BUSY DB Write Error Paths (CANTOPEN & SQLITE_READONLY) */
void test_storage_error_paths(void) {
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

/* Test 21: storage_get_username_by_id */
void test_storage_get_username_by_id(void) {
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

/* Test 22: CARO_DB_BUSY_TIMEOUT Env Var Override & Validation */
void test_storage_busy_timeout_env(void) {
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

/* Main Test Runner */
