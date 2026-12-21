/* Tạo ván, ghi nước đi và đánh dấu ván bị gián đoạn. */
#include "storage_internal.h"

/* Tạo bản ghi ván đang chơi và trả mã ván do SQLite cấp. */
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

/* Lưu một nước đi cùng thứ tự, người đánh, quân và tọa độ. */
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

/* Đánh dấu ván bị hủy và giữ nguyên điểm của hai người chơi. */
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
