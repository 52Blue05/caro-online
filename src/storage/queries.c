/* Truy vấn bảng xếp hạng và lịch sử từng ván. */
#include "storage_internal.h"

/* Chép cột văn bản SQLite vào vùng đích, đổi NULL thành chuỗi rỗng. */
static void storage_copy_text(char *dst, size_t dst_len, sqlite3_stmt *stmt, int col) {
    if (!dst || dst_len == 0) {
        return;
    }
    const unsigned char *s = sqlite3_column_text(stmt, col);
    snprintf(dst, dst_len, "%s", s ? (const char *)s : "");
}

/* Đọc một trang xếp hạng theo điểm, số trận thắng rồi tên người chơi. */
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

/* Lấy thông tin ván và các nước đi theo thứ tự đã đánh. */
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
