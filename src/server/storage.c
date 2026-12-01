#include "storage.h"
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <pthread.h>
#include <errno.h>
#include <limits.h>

#define STORAGE_DEFAULT_BUSY_TIMEOUT_MS 2000

/* Global database handle and serialization mutex */
static sqlite3 *g_db = NULL;
static pthread_mutex_t g_storage_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Embedded DDL for self-contained database initialization */
static const char *SCHEMA_DDL =
    "PRAGMA foreign_keys = ON;\n"
    "CREATE TABLE IF NOT EXISTS users (\n"
    "    id            INTEGER PRIMARY KEY AUTOINCREMENT,\n"
    "    username      TEXT UNIQUE NOT NULL COLLATE NOCASE,\n"
    "    salt          TEXT NOT NULL,\n"
    "    password_hash TEXT NOT NULL,\n"
    "    points        INTEGER NOT NULL DEFAULT 0 CHECK (points >= 0),\n"
    "    wins          INTEGER NOT NULL DEFAULT 0 CHECK (wins >= 0),\n"
    "    draws         INTEGER NOT NULL DEFAULT 0 CHECK (draws >= 0),\n"
    "    losses        INTEGER NOT NULL DEFAULT 0 CHECK (losses >= 0),\n"
    "    created_at    DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP\n"
    ");\n"
    "CREATE TABLE IF NOT EXISTS games (\n"
    "    id            INTEGER PRIMARY KEY AUTOINCREMENT,\n"
    "    player_x_id   INTEGER NOT NULL REFERENCES users(id),\n"
    "    player_o_id   INTEGER NOT NULL REFERENCES users(id),\n"
    "    status        TEXT NOT NULL DEFAULT 'ONGOING' CHECK (status IN ('ONGOING', 'FINISHED', 'INTERRUPTED')),\n"
    "    outcome       TEXT,\n"
    "    reason        TEXT,\n"
    "    winner_id     INTEGER REFERENCES users(id),\n"
    "    created_at    DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,\n"
    "    settled_at    DATETIME,\n"
    "    CHECK (player_x_id <> player_o_id)\n"
    ");\n"
    "CREATE TABLE IF NOT EXISTS moves (\n"
    "    id            INTEGER PRIMARY KEY AUTOINCREMENT,\n"
    "    game_id       INTEGER NOT NULL REFERENCES games(id) ON DELETE CASCADE,\n"
    "    seq           INTEGER NOT NULL CHECK (seq BETWEEN 1 AND 225),\n"
    "    user_id       INTEGER NOT NULL REFERENCES users(id),\n"
    "    stone         TEXT NOT NULL CHECK (stone IN ('X', 'O')),\n"
    "    row           INTEGER NOT NULL CHECK (row BETWEEN 0 AND 14),\n"
    "    col           INTEGER NOT NULL CHECK (col BETWEEN 0 AND 14),\n"
    "    created_at    DATETIME NOT NULL DEFAULT CURRENT_TIMESTAMP,\n"
    "    UNIQUE (game_id, seq),\n"
    "    UNIQUE (game_id, row, col)\n"
    ");\n"
    "CREATE INDEX IF NOT EXISTS idx_users_username ON users(username);\n"
    "CREATE INDEX IF NOT EXISTS idx_users_ranking  ON users(points DESC, wins DESC, username ASC);\n"
    "CREATE INDEX IF NOT EXISTS idx_games_players  ON games(player_x_id, player_o_id);\n"
    "CREATE INDEX IF NOT EXISTS idx_games_status   ON games(status);\n"
    "CREATE INDEX IF NOT EXISTS idx_moves_game_seq  ON moves(game_id, seq);\n";

/* ========================================================================= */
/* Internal Helpers                                                          */
/* ========================================================================= */

static bool is_sqlite_busy_or_locked(int rc) {
    int base = rc & 0xFF;
    return (base == SQLITE_BUSY || base == SQLITE_LOCKED);
}

static int map_sqlite_err(int rc) {
    return is_sqlite_busy_or_locked(rc) ? STORAGE_ERR_BUSY : STORAGE_ERR_GENERIC;
}

static void storage_copy_text(char *dst, size_t dst_len, sqlite3_stmt *stmt, int col) {
    if (!dst || dst_len == 0) {
        return;
    }
    const unsigned char *s = sqlite3_column_text(stmt, col);
    snprintf(dst, dst_len, "%s", s ? (const char *)s : "");
}

/* ========================================================================= */
/* Lifecycle & Migration                                                     */
/* ========================================================================= */

static int storage_get_initial_busy_timeout_ms(void) {
    const char *env = getenv("CARO_DB_BUSY_TIMEOUT");
    if (!env || env[0] == '\0' || env[0] < '0' || env[0] > '9') {
        return STORAGE_DEFAULT_BUSY_TIMEOUT_MS;
    }

    errno = 0;
    char *endptr = NULL;
    long val = strtol(env, &endptr, 10);
    if (errno == ERANGE || endptr == env || *endptr != '\0' ||
        val < 0 || val > INT_MAX) {
        return STORAGE_DEFAULT_BUSY_TIMEOUT_MS;
    }
    return (int)val;
}

static void storage_close_locked(void) {
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
}

int storage_init(const char *db_path) {
    if (!db_path || db_path[0] == '\0') {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (g_db) {
        storage_close_locked();
    }

    int rc = sqlite3_open_v2(db_path, &g_db,
                             SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE,
                             NULL);
    if (rc != SQLITE_OK || !g_db) {
        storage_close_locked();
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    /* Set busy timeout (default 2000 ms, overridable via CARO_DB_BUSY_TIMEOUT) */
    sqlite3_busy_timeout(g_db, storage_get_initial_busy_timeout_ms());

    /* Enforce foreign keys on this connection */
    rc = sqlite3_exec(g_db, "PRAGMA foreign_keys = ON;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        storage_close_locked();
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    /* Enable WAL mode for disk files if not in-memory */
    if (strcmp(db_path, ":memory:") != 0) {
        sqlite3_exec(g_db, "PRAGMA journal_mode = WAL;", NULL, NULL, NULL);
    }

    /* Execute embedded DDL */
    char *err_msg = NULL;
    rc = sqlite3_exec(g_db, SCHEMA_DDL, NULL, NULL, &err_msg);
    if (rc != SQLITE_OK) {
        if (err_msg) {
            sqlite3_free(err_msg);
        }
        storage_close_locked();
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    pthread_mutex_unlock(&g_storage_mutex);
    return STORAGE_OK;
}

void storage_close(void) {
    pthread_mutex_lock(&g_storage_mutex);
    storage_close_locked();
    pthread_mutex_unlock(&g_storage_mutex);
}

int storage_set_busy_timeout(int ms) {
    if (ms < 0) {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    int rc = sqlite3_busy_timeout(g_db, ms);
    pthread_mutex_unlock(&g_storage_mutex);
    return (rc == SQLITE_OK) ? STORAGE_OK : map_sqlite_err(rc);
}

int storage_recover_crashed_games(void) {
    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    const char *sql =
        "UPDATE games "
        "SET status = 'INTERRUPTED', "
        "    reason = 'SERVER_CRASH', "
        "    settled_at = CURRENT_TIMESTAMP "
        "WHERE status = 'ONGOING';";

    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    rc = sqlite3_step(stmt);
    int changes = sqlite3_changes(g_db);
    sqlite3_finalize(stmt);

    pthread_mutex_unlock(&g_storage_mutex);
    if (rc != SQLITE_DONE) {
        return map_sqlite_err(rc);
    }

    return changes;
}

/* ========================================================================= */
/* User & Auth Operations                                                    */
/* ========================================================================= */

int storage_register_user(const char *username, const char *salt_hex,
                          const char *hash_hex, uint32_t *out_user_id) {
    if (!username || username[0] == '\0' ||
        !salt_hex || salt_hex[0] == '\0' ||
        !hash_hex || hash_hex[0] == '\0') {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    const char *sql =
        "INSERT INTO users (username, salt, password_hash) VALUES (?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, salt_hex, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, hash_hex, -1, SQLITE_STATIC);

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        sqlite3_int64 rowid = sqlite3_last_insert_rowid(g_db);
        if (out_user_id) {
            *out_user_id = (uint32_t)rowid;
        }
        sqlite3_finalize(stmt);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_OK;
    }

    int ext = sqlite3_extended_errcode(g_db);
    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&g_storage_mutex);

    if ((ext & 0xFF) == SQLITE_CONSTRAINT) {
        return STORAGE_ERR_EXISTS;
    }
    return map_sqlite_err(rc);
}

int storage_get_user_auth(const char *username, uint32_t *out_user_id,
                          char *out_salt_hex, size_t salt_len,
                          char *out_hash_hex, size_t hash_len) {
    if (!username || username[0] == '\0' || !out_salt_hex || !out_hash_hex) {
        return STORAGE_ERR_INVALID;
    }

    /* Require buffer space for 32 hex + null (33) and 64 hex + null (65) */
    if (salt_len < 33 || hash_len < 65) {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    const char *sql =
        "SELECT id, salt, password_hash FROM users WHERE username = ?;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    sqlite3_bind_text(stmt, 1, username, -1, SQLITE_STATIC);

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        if (out_user_id) {
            *out_user_id = (uint32_t)sqlite3_column_int64(stmt, 0);
        }
        const unsigned char *s = sqlite3_column_text(stmt, 1);
        const unsigned char *h = sqlite3_column_text(stmt, 2);

        snprintf(out_salt_hex, salt_len, "%s", s ? (const char *)s : "");
        snprintf(out_hash_hex, hash_len, "%s", h ? (const char *)h : "");

        sqlite3_finalize(stmt);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_OK;
    }

    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&g_storage_mutex);

    if (rc == SQLITE_DONE) {
        return STORAGE_ERR_NOTFOUND;
    }
    return map_sqlite_err(rc);
}

int storage_get_user_stats(uint32_t user_id, int *points, int *wins,
                           int *draws, int *losses) {
    if (user_id == 0) {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    const char *sql =
        "SELECT points, wins, draws, losses FROM users WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)user_id);

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        if (points) *points = sqlite3_column_int(stmt, 0);
        if (wins)   *wins   = sqlite3_column_int(stmt, 1);
        if (draws)  *draws  = sqlite3_column_int(stmt, 2);
        if (losses) *losses = sqlite3_column_int(stmt, 3);
        sqlite3_finalize(stmt);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_OK;
    }

    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&g_storage_mutex);

    if (rc == SQLITE_DONE) {
        return STORAGE_ERR_NOTFOUND;
    }
    return map_sqlite_err(rc);
}

int storage_get_username_by_id(uint32_t user_id, char *username_out, size_t max_len) {
    if (user_id == 0 || !username_out || max_len == 0) {
        return STORAGE_ERR_INVALID;
    }
    username_out[0] = '\0';

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    const char *sql = "SELECT username FROM users WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)user_id);

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_ROW) {
        const unsigned char *s = sqlite3_column_text(stmt, 0);
        int nbytes = sqlite3_column_bytes(stmt, 0);
        if (!s || nbytes < 0) {
            username_out[0] = '\0';
            sqlite3_finalize(stmt);
            pthread_mutex_unlock(&g_storage_mutex);
            return STORAGE_ERR_GENERIC;
        }
        if ((size_t)nbytes >= max_len) {
            username_out[0] = '\0';
            sqlite3_finalize(stmt);
            pthread_mutex_unlock(&g_storage_mutex);
            return STORAGE_ERR_INVALID;
        }
        memcpy(username_out, s, (size_t)nbytes);
        username_out[nbytes] = '\0';
        sqlite3_finalize(stmt);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_OK;
    }

    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&g_storage_mutex);

    if (rc == SQLITE_DONE) {
        return STORAGE_ERR_NOTFOUND;
    }
    return map_sqlite_err(rc);
}

/* ========================================================================= */
/* Gameplay Operations                                                       */
/* ========================================================================= */

int storage_create_game(uint32_t player_x_id, uint32_t player_o_id,
                       uint32_t *out_game_id) {
    if (player_x_id == 0 || player_o_id == 0 ||
        player_x_id == player_o_id || !out_game_id) {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    const char *sql =
        "INSERT INTO games (player_x_id, player_o_id, status) VALUES (?, ?, 'ONGOING');";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)player_x_id);
    sqlite3_bind_int64(stmt, 2, (sqlite3_int64)player_o_id);

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        *out_game_id = (uint32_t)sqlite3_last_insert_rowid(g_db);
        sqlite3_finalize(stmt);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_OK;
    }

    int ext = sqlite3_extended_errcode(g_db);
    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&g_storage_mutex);

    if (ext == SQLITE_CONSTRAINT_FOREIGNKEY) {
        return STORAGE_ERR_NOTFOUND;
    }
    if (ext == SQLITE_CONSTRAINT_CHECK) {
        return STORAGE_ERR_INVALID;
    }
    return map_sqlite_err(rc);
}

int storage_record_move(uint32_t game_id, uint32_t seq, uint32_t user_id,
                       const char *stone, int row, int col) {
    if (game_id == 0 || user_id == 0) {
        return STORAGE_ERR_INVALID;
    }
    if (seq < 1 || seq > 225) {
        return STORAGE_ERR_INVALID;
    }
    if (!stone || (strcmp(stone, "X") != 0 && strcmp(stone, "O") != 0)) {
        return STORAGE_ERR_INVALID;
    }
    if (row < 0 || row > 14 || col < 0 || col > 14) {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    const char *sql =
        "INSERT INTO moves (game_id, seq, user_id, stone, row, col) VALUES (?, ?, ?, ?, ?, ?);";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);
    sqlite3_bind_int(stmt, 2, (int)seq);
    sqlite3_bind_int64(stmt, 3, (sqlite3_int64)user_id);
    sqlite3_bind_text(stmt, 4, stone, -1, SQLITE_STATIC);
    sqlite3_bind_int(stmt, 5, row);
    sqlite3_bind_int(stmt, 6, col);

    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        sqlite3_finalize(stmt);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_OK;
    }

    int ext = sqlite3_extended_errcode(g_db);
    sqlite3_finalize(stmt);
    pthread_mutex_unlock(&g_storage_mutex);

    if (ext == SQLITE_CONSTRAINT_UNIQUE || ext == SQLITE_CONSTRAINT_PRIMARYKEY) {
        return STORAGE_ERR_EXISTS;
    }
    if (ext == SQLITE_CONSTRAINT_FOREIGNKEY) {
        return STORAGE_ERR_NOTFOUND;
    }
    if (ext == SQLITE_CONSTRAINT_CHECK) {
        return STORAGE_ERR_INVALID;
    }
    return map_sqlite_err(rc);
}

int storage_settle_game(uint32_t game_id, const char *outcome,
                       const char *reason, uint32_t winner_id,
                       uint32_t loser_id, bool is_draw) {
    if (game_id == 0 || !outcome || outcome[0] == '\0' ||
        !reason || reason[0] == '\0') {
        return STORAGE_ERR_INVALID;
    }
    if (!is_draw) {
        if (winner_id == 0 || loser_id == 0 || winner_id == loser_id) {
            return STORAGE_ERR_INVALID;
        }
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    /* Atomic transaction */
    int rc = sqlite3_exec(g_db, "BEGIN IMMEDIATE;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    /* Step 1: Verify game existence, status, and participants */
    const char *check_sql =
        "SELECT status, player_x_id, player_o_id FROM games WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    rc = sqlite3_prepare_v2(g_db, check_sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        int err = (rc == SQLITE_DONE) ? STORAGE_ERR_NOTFOUND : map_sqlite_err(rc);
        sqlite3_finalize(stmt);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    const unsigned char *status_str = sqlite3_column_text(stmt, 0);
    uint32_t px = (uint32_t)sqlite3_column_int64(stmt, 1);
    uint32_t po = (uint32_t)sqlite3_column_int64(stmt, 2);

    /* Must be ONGOING - reject double settlement */
    if (!status_str || strcmp((const char *)status_str, "ONGOING") != 0) {
        sqlite3_finalize(stmt);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_INVALID;
    }

    /* If not draw, participants must match */
    if (!is_draw) {
        if (!((winner_id == px && loser_id == po) ||
              (winner_id == po && loser_id == px))) {
            sqlite3_finalize(stmt);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return STORAGE_ERR_INVALID;
        }
    }

    sqlite3_finalize(stmt);
    stmt = NULL;

    /* Step 2: Update games record */
    const char *update_game_sql =
        "UPDATE games "
        "SET status = 'FINISHED', "
        "    outcome = ?, "
        "    reason = ?, "
        "    winner_id = ?, "
        "    settled_at = CURRENT_TIMESTAMP "
        "WHERE id = ?;";
    rc = sqlite3_prepare_v2(g_db, update_game_sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    sqlite3_bind_text(stmt, 1, outcome, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, reason, -1, SQLITE_STATIC);
    if (is_draw || winner_id == 0) {
        sqlite3_bind_null(stmt, 3);
    } else {
        sqlite3_bind_int64(stmt, 3, (sqlite3_int64)winner_id);
    }
    sqlite3_bind_int64(stmt, 4, (sqlite3_int64)game_id);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    stmt = NULL;

    if (rc != SQLITE_DONE) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    /* Step 3: Update user stats */
    if (is_draw) {
        /* Both players get +1 point, +1 draw */
        const char *draw_sql =
            "UPDATE users SET points = points + 1, draws = draws + 1 WHERE id IN (?, ?);";
        rc = sqlite3_prepare_v2(g_db, draw_sql, -1, &stmt, NULL);
        if (rc != SQLITE_OK) {
            int err = map_sqlite_err(rc);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        sqlite3_bind_int64(stmt, 1, (sqlite3_int64)px);
        sqlite3_bind_int64(stmt, 2, (sqlite3_int64)po);

        rc = sqlite3_step(stmt);
        int ch = sqlite3_changes(g_db);
        sqlite3_finalize(stmt);
        stmt = NULL;

        if (rc != SQLITE_DONE || ch != 2) {
            int err = (rc != SQLITE_DONE) ? map_sqlite_err(rc) : STORAGE_ERR_GENERIC;
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }
    } else {
        /* Winner gets +3 points, +1 win */
        const char *win_sql =
            "UPDATE users SET points = points + 3, wins = wins + 1 WHERE id = ?;";
        rc = sqlite3_prepare_v2(g_db, win_sql, -1, &stmt, NULL);
        if (rc != SQLITE_OK) {
            int err = map_sqlite_err(rc);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        sqlite3_bind_int64(stmt, 1, (sqlite3_int64)winner_id);
        rc = sqlite3_step(stmt);
        int ch = sqlite3_changes(g_db);
        sqlite3_finalize(stmt);
        stmt = NULL;

        if (rc != SQLITE_DONE || ch != 1) {
            int err = (rc != SQLITE_DONE) ? map_sqlite_err(rc) : STORAGE_ERR_GENERIC;
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        /* Loser gets +1 loss (points unchanged) */
        const char *lose_sql =
            "UPDATE users SET losses = losses + 1 WHERE id = ?;";
        rc = sqlite3_prepare_v2(g_db, lose_sql, -1, &stmt, NULL);
        if (rc != SQLITE_OK) {
            int err = map_sqlite_err(rc);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        sqlite3_bind_int64(stmt, 1, (sqlite3_int64)loser_id);
        rc = sqlite3_step(stmt);
        ch = sqlite3_changes(g_db);
        sqlite3_finalize(stmt);
        stmt = NULL;

        if (rc != SQLITE_DONE || ch != 1) {
            int err = (rc != SQLITE_DONE) ? map_sqlite_err(rc) : STORAGE_ERR_GENERIC;
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }
    }

    /* Step 4: Commit transaction */
    rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    pthread_mutex_unlock(&g_storage_mutex);
    return STORAGE_OK;
}

int storage_abort_game(uint32_t game_id, const char *reason) {
    if (game_id == 0 || !reason || reason[0] == '\0') {
        return STORAGE_ERR_INVALID;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    int rc = sqlite3_exec(g_db, "BEGIN IMMEDIATE;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    const char *check_sql = "SELECT status FROM games WHERE id = ?;";
    sqlite3_stmt *stmt = NULL;
    rc = sqlite3_prepare_v2(g_db, check_sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);
    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        int err = (rc == SQLITE_DONE) ? STORAGE_ERR_NOTFOUND : map_sqlite_err(rc);
        sqlite3_finalize(stmt);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    const unsigned char *status_str = sqlite3_column_text(stmt, 0);
    if (!status_str || strcmp((const char *)status_str, "ONGOING") != 0) {
        sqlite3_finalize(stmt);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_INVALID;
    }

    sqlite3_finalize(stmt);
    stmt = NULL;

    const char *update_sql =
        "UPDATE games "
        "SET status = 'INTERRUPTED', "
        "    outcome = 'ABORTED', "
        "    reason = ?, "
        "    winner_id = NULL, "
        "    settled_at = CURRENT_TIMESTAMP "
        "WHERE id = ?;";
    rc = sqlite3_prepare_v2(g_db, update_sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    sqlite3_bind_text(stmt, 1, reason, -1, SQLITE_STATIC);
    sqlite3_bind_int64(stmt, 2, (sqlite3_int64)game_id);

    rc = sqlite3_step(stmt);
    int ch = sqlite3_changes(g_db);
    sqlite3_finalize(stmt);
    stmt = NULL;

    if (rc != SQLITE_DONE || ch != 1) {
        int err = (rc != SQLITE_DONE) ? map_sqlite_err(rc) : STORAGE_ERR_GENERIC;
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    pthread_mutex_unlock(&g_storage_mutex);
    return STORAGE_OK;
}

/* ========================================================================= */
/* Ranking & Game Log Queries                                                */
/* ========================================================================= */

int storage_get_leaderboard(uint32_t limit, uint32_t offset,
                            storage_leaderboard_entry_t *out_entries,
                            uint32_t max_entries,
                            uint32_t *out_count, uint32_t *out_total) {
    if (!out_count) {
        return STORAGE_ERR_INVALID;
    }
    if (max_entries > 0 && !out_entries) {
        return STORAGE_ERR_INVALID;
    }

    *out_count = 0;
    if (out_total) {
        *out_total = 0;
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    int rc = sqlite3_exec(g_db, "BEGIN;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    const char *count_sql = "SELECT COUNT(*) FROM users;";
    sqlite3_stmt *stmt = NULL;
    rc = sqlite3_prepare_v2(g_db, count_sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    rc = sqlite3_step(stmt);
    if (rc != SQLITE_ROW) {
        int err = map_sqlite_err(rc);
        sqlite3_finalize(stmt);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    uint32_t total = (uint32_t)sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    stmt = NULL;

    uint32_t effective_limit = (limit < max_entries) ? limit : max_entries;
    uint32_t count = 0;

    if (effective_limit > 0 && total > 0 && offset < total) {
        const char *list_sql =
            "SELECT id, username, points, wins, draws, losses "
            "FROM users "
            "ORDER BY points DESC, wins DESC, username ASC "
            "LIMIT ? OFFSET ?;";
        rc = sqlite3_prepare_v2(g_db, list_sql, -1, &stmt, NULL);
        if (rc != SQLITE_OK) {
            int err = map_sqlite_err(rc);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        sqlite3_bind_int64(stmt, 1, (sqlite3_int64)effective_limit);
        sqlite3_bind_int64(stmt, 2, (sqlite3_int64)offset);

        while (count < effective_limit && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            storage_leaderboard_entry_t *e = &out_entries[count];
            memset(e, 0, sizeof(*e));
            e->user_id = (uint32_t)sqlite3_column_int64(stmt, 0);
            e->rank = offset + count + 1;
            storage_copy_text(e->username, sizeof(e->username), stmt, 1);
            e->points = sqlite3_column_int(stmt, 2);
            e->wins   = sqlite3_column_int(stmt, 3);
            e->draws  = sqlite3_column_int(stmt, 4);
            e->losses = sqlite3_column_int(stmt, 5);
            count++;
        }

        if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
            int err = map_sqlite_err(rc);
            sqlite3_finalize(stmt);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        sqlite3_finalize(stmt);
        stmt = NULL;
    }

    rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    *out_count = count;
    if (out_total) {
        *out_total = total;
    }

    pthread_mutex_unlock(&g_storage_mutex);
    return STORAGE_OK;
}

int storage_get_game_log(uint32_t game_id,
                         storage_game_summary_t *out_summary,
                         storage_move_entry_t *out_moves,
                         uint32_t max_moves,
                         uint32_t *out_move_count) {
    if (game_id == 0) {
        return STORAGE_ERR_INVALID;
    }
    if (max_moves > 0 && (!out_moves || !out_move_count)) {
        return STORAGE_ERR_INVALID;
    }
    if (!out_summary && max_moves == 0 && !out_move_count) {
        return STORAGE_ERR_INVALID;
    }

    if (out_move_count) {
        *out_move_count = 0;
    }
    if (out_summary) {
        memset(out_summary, 0, sizeof(*out_summary));
    }

    pthread_mutex_lock(&g_storage_mutex);
    if (!g_db) {
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_GENERIC;
    }

    int rc = sqlite3_exec(g_db, "BEGIN;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        pthread_mutex_unlock(&g_storage_mutex);
        return map_sqlite_err(rc);
    }

    const char *summary_sql =
        "SELECT g.id, g.player_x_id, g.player_o_id, g.winner_id, "
        "       ux.username, uo.username, "
        "       g.status, g.outcome, uw.username, g.reason, "
        "       g.created_at, g.settled_at, "
        "       (SELECT COUNT(*) FROM moves m WHERE m.game_id = g.id) AS total_moves "
        "FROM games g "
        "JOIN users ux ON ux.id = g.player_x_id "
        "JOIN users uo ON uo.id = g.player_o_id "
        "LEFT JOIN users uw ON uw.id = g.winner_id "
        "WHERE g.id = ?;";

    sqlite3_stmt *stmt = NULL;
    rc = sqlite3_prepare_v2(g_db, summary_sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);
    rc = sqlite3_step(stmt);
    if (rc == SQLITE_DONE) {
        sqlite3_finalize(stmt);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return STORAGE_ERR_NOTFOUND;
    }
    if (rc != SQLITE_ROW) {
        int err = map_sqlite_err(rc);
        sqlite3_finalize(stmt);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    if (out_summary) {
        out_summary->game_id = (uint32_t)sqlite3_column_int64(stmt, 0);
        out_summary->player_x_id = (uint32_t)sqlite3_column_int64(stmt, 1);
        out_summary->player_o_id = (uint32_t)sqlite3_column_int64(stmt, 2);
        out_summary->winner_id = (sqlite3_column_type(stmt, 3) == SQLITE_NULL)
                                 ? 0U
                                 : (uint32_t)sqlite3_column_int64(stmt, 3);
        storage_copy_text(out_summary->player_x_name, sizeof(out_summary->player_x_name), stmt, 4);
        storage_copy_text(out_summary->player_o_name, sizeof(out_summary->player_o_name), stmt, 5);
        storage_copy_text(out_summary->status, sizeof(out_summary->status), stmt, 6);
        storage_copy_text(out_summary->outcome, sizeof(out_summary->outcome), stmt, 7);
        storage_copy_text(out_summary->winner_name, sizeof(out_summary->winner_name), stmt, 8);
        storage_copy_text(out_summary->reason, sizeof(out_summary->reason), stmt, 9);
        storage_copy_text(out_summary->created_at, sizeof(out_summary->created_at), stmt, 10);
        storage_copy_text(out_summary->settled_at, sizeof(out_summary->settled_at), stmt, 11);
        out_summary->total_moves = (uint32_t)sqlite3_column_int64(stmt, 12);
    }

    sqlite3_finalize(stmt);
    stmt = NULL;

    uint32_t count = 0;
    if (max_moves > 0) {
        const char *moves_sql =
            "SELECT m.seq, m.user_id, u.username, m.stone, m.row, m.col, m.created_at "
            "FROM moves m "
            "JOIN users u ON u.id = m.user_id "
            "WHERE m.game_id = ? "
            "ORDER BY m.seq ASC "
            "LIMIT ?;";
        rc = sqlite3_prepare_v2(g_db, moves_sql, -1, &stmt, NULL);
        if (rc != SQLITE_OK) {
            int err = map_sqlite_err(rc);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        sqlite3_bind_int64(stmt, 1, (sqlite3_int64)game_id);
        sqlite3_bind_int64(stmt, 2, (sqlite3_int64)max_moves);

        while (count < max_moves && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            storage_move_entry_t *m = &out_moves[count];
            memset(m, 0, sizeof(*m));
            m->seq = (uint32_t)sqlite3_column_int64(stmt, 0);
            m->user_id = (uint32_t)sqlite3_column_int64(stmt, 1);
            storage_copy_text(m->username, sizeof(m->username), stmt, 2);
            storage_copy_text(m->stone, sizeof(m->stone), stmt, 3);
            m->row = sqlite3_column_int(stmt, 4);
            m->col = sqlite3_column_int(stmt, 5);
            storage_copy_text(m->created_at, sizeof(m->created_at), stmt, 6);
            count++;
        }

        if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
            int err = map_sqlite_err(rc);
            sqlite3_finalize(stmt);
            (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
            pthread_mutex_unlock(&g_storage_mutex);
            return err;
        }

        sqlite3_finalize(stmt);
        stmt = NULL;
    }

    rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        int err = map_sqlite_err(rc);
        (void)sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
        pthread_mutex_unlock(&g_storage_mutex);
        return err;
    }

    if (out_move_count) {
        *out_move_count = count;
    }

    pthread_mutex_unlock(&g_storage_mutex);
    return STORAGE_OK;
}
