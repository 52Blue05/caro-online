/* Ghi kết quả và cộng điểm trong cùng một giao dịch SQLite. */
#include "storage_internal.h"

/* Kiểm tra ván còn diễn ra và đọc mã của hai người chơi. */
static int read_players(uint32_t game_id, uint32_t *x, uint32_t *o) {
    sqlite3_stmt *stmt = NULL;
    const char *sql = "SELECT status, player_x_id, player_o_id FROM games WHERE id = ?;";
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) return map_sqlite_err(rc);
    sqlite3_bind_int64(stmt, 1, game_id);
    rc = sqlite3_step(stmt);
    int result;
    if (rc == SQLITE_ROW) {
        const char *status = (const char *)sqlite3_column_text(stmt, 0);
        *x = (uint32_t)sqlite3_column_int64(stmt, 1);
        *o = (uint32_t)sqlite3_column_int64(stmt, 2);
        /* Ván đã kết thúc không được cộng điểm lần thứ hai. */
        result = status && !strcmp(status, "ONGOING") ? STORAGE_OK : STORAGE_ERR_INVALID;
    } else {
        result = rc == SQLITE_DONE ? STORAGE_ERR_NOTFOUND : map_sqlite_err(rc);
    }
    sqlite3_finalize(stmt);
    return result;
}

/* Ghi kết quả, lý do và thời điểm kết thúc vào bảng ván đấu. */
static int finish_game(uint32_t id, const char *outcome, const char *reason, uint32_t winner) {
    const char *sql = "UPDATE games SET status='FINISHED', outcome=?, reason=?, "
                      "winner_id=?, settled_at=CURRENT_TIMESTAMP WHERE id=?;";
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) return map_sqlite_err(rc);
    sqlite3_bind_text(stmt, 1, outcome, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 2, reason, -1, SQLITE_STATIC);
    if (winner) sqlite3_bind_int64(stmt, 3, winner);
    else sqlite3_bind_null(stmt, 3);
    sqlite3_bind_int64(stmt, 4, id);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE ? STORAGE_OK : map_sqlite_err(rc);
}

/* Thực hiện câu lệnh cập nhật thành tích cho đúng một tài khoản. */
static int update_player(uint32_t id, const char *sql) {
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(g_db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) return map_sqlite_err(rc);
    sqlite3_bind_int64(stmt, 1, id);
    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) return map_sqlite_err(rc);
    return sqlite3_changes(g_db) == 1 ? STORAGE_OK : STORAGE_ERR_GENERIC;
}

/* Cộng điểm và cập nhật số trận thắng, hòa, thua của hai người chơi. */
static int score_players(uint32_t first, uint32_t second, bool draw) {
    const char *tie = "UPDATE users SET points=points+1, draws=draws+1 WHERE id=?;";
    const char *win = "UPDATE users SET points=points+3, wins=wins+1 WHERE id=?;";
    const char *loss = "UPDATE users SET losses=losses+1 WHERE id=?;";
    int result = update_player(first, draw ? tie : win);
    if (result != STORAGE_OK) return result;
    return update_player(second, draw ? tie : loss);
}

/* Chốt ván và cập nhật điểm hai bên trong cùng một giao dịch. */
int storage_settle_game(uint32_t game_id, const char *outcome, const char *reason,
                        uint32_t winner_id, uint32_t loser_id, bool is_draw) {
    if (!game_id || !outcome || !*outcome || !reason || !*reason) return STORAGE_ERR_INVALID;
    if (!is_draw && (!winner_id || !loser_id || winner_id == loser_id)) return STORAGE_ERR_INVALID;

    pthread_mutex_lock(&g_storage_mutex);
    int result = STORAGE_ERR_GENERIC;
    if (!g_db) goto unlock;
    int rc = sqlite3_exec(g_db, "BEGIN IMMEDIATE;", NULL, NULL, NULL);
    if (rc != SQLITE_OK) {
        result = map_sqlite_err(rc);
        goto unlock;
    }
    uint32_t x = 0, o = 0;
    result = read_players(game_id, &x, &o);
    if (result != STORAGE_OK) goto rollback;
    if (!is_draw && !((winner_id == x && loser_id == o) || (winner_id == o && loser_id == x))) {
        result = STORAGE_ERR_INVALID;
        goto rollback;
    }
    result = finish_game(game_id, outcome, reason, is_draw ? 0 : winner_id);
    if (result != STORAGE_OK) goto rollback;
    result = score_players(is_draw ? x : winner_id, is_draw ? o : loser_id, is_draw);
    if (result != STORAGE_OK) goto rollback;

    rc = sqlite3_exec(g_db, "COMMIT;", NULL, NULL, NULL);
    if (rc == SQLITE_OK) goto unlock;
    result = map_sqlite_err(rc);
rollback:
    sqlite3_exec(g_db, "ROLLBACK;", NULL, NULL, NULL);
unlock:
    pthread_mutex_unlock(&g_storage_mutex);
    return result;
}
