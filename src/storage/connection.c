/* Mở SQLite, tạo schema và phục hồi các ván bị gián đoạn. */
#include "storage_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <limits.h>
#include "schema_sql.h"

#define STORAGE_DEFAULT_BUSY_TIMEOUT_MS 2000

/* Global database handle and serialization mutex */
sqlite3 *g_db = NULL;
pthread_mutex_t g_storage_mutex = PTHREAD_MUTEX_INITIALIZER;

/* Kiểm tra SQLite đang bận hoặc bị khóa qua mã lỗi gốc. */
static bool is_sqlite_busy_or_locked(int rc) {
    int base = rc & 0xFF;
    return (base == SQLITE_BUSY || base == SQLITE_LOCKED);
}

/* Chuyển mã lỗi SQLite thành mã lỗi của tầng lưu trữ. */
int map_sqlite_err(int rc) {
    return is_sqlite_busy_or_locked(rc) ? STORAGE_ERR_BUSY : STORAGE_ERR_GENERIC;
}

/* Đọc thời gian chờ khi SQLite bận từ cấu hình môi trường. */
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

/* Đóng kết nối SQLite khi bên gọi đang giữ khóa lưu trữ. */
static void storage_close_locked(void) {
    if (g_db) {
        sqlite3_close(g_db);
        g_db = NULL;
    }
}

/* Mở SQLite, cấu hình kết nối và tạo các bảng cần thiết. */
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

/* Đóng kết nối SQLite dưới sự bảo vệ của mutex. */
void storage_close(void) {
    pthread_mutex_lock(&g_storage_mutex);
    storage_close_locked();
    pthread_mutex_unlock(&g_storage_mutex);
}

/* Đặt thời gian chờ khi SQLite bận theo mili giây. */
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

/* Đánh dấu các ván còn dang dở là gián đoạn khi máy chủ khởi động lại. */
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
