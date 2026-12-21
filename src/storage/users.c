/* Đăng ký và tra cứu người chơi. */
#include "storage_internal.h"

/* Lưu tài khoản mới cùng salt và mật khẩu đã băm, trả về mã người dùng. */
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

/* Tra mã người dùng, salt và giá trị băm theo tên tài khoản. */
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

/* Đọc điểm và số trận thắng, hòa, thua theo mã người dùng. */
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

/* Tra tên tài khoản đã lưu theo mã người dùng. */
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
