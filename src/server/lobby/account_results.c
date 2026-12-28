/* Áp dụng kết quả vào đúng phiên: đăng ký, đăng nhập và truy vấn cá nhân. */
#include "server_internal.h"
#include <string.h>
#include <strings.h>

/* Tìm bản ghi số lần đăng nhập sai theo tên tài khoản. */
auth_throttle_entry_t *server_get_throttle_entry(server_t *srv, const char *username) {
    if (!srv || !username || !*username) return NULL;
    for (int i = 0; i < MAX_AUTH_THROTTLE_ENTRIES; ++i) {
        if (srv->throttle_table[i].username[0] != '\0' &&
            strcasecmp(srv->throttle_table[i].username, username) == 0) {
            return &srv->throttle_table[i];
        }
    }
    return NULL;
}

/* Tìm hoặc cấp chỗ theo dõi số lần đăng nhập sai. */
static auth_throttle_entry_t *server_get_or_create_throttle_entry(server_t *srv, const char *username) {
    auth_throttle_entry_t *entry = server_get_throttle_entry(srv, username);
    if (entry) return entry;

    int free_idx = -1;
    time_t oldest_ts = time(NULL);
    int oldest_idx = 0;

    for (int i = 0; i < MAX_AUTH_THROTTLE_ENTRIES; ++i) {
        if (srv->throttle_table[i].username[0] == '\0') {
            free_idx = i;
            break;
        }
        if (srv->throttle_table[i].last_attempt_ts < oldest_ts) {
            oldest_ts = srv->throttle_table[i].last_attempt_ts;
            oldest_idx = i;
        }
    }

    int target_idx = (free_idx >= 0) ? free_idx : oldest_idx;
    entry = &srv->throttle_table[target_idx];
    memset(entry, 0, sizeof(*entry));
    snprintf(entry->username, sizeof(entry->username), "%s", username);
    return entry;
}

/* Trả mã tài khoản mới hoặc báo lỗi đăng ký. */
static void registration_result(server_t *srv, const db_response_t *resp) {
    int idx = resp->client_idx;
    if (resp->status_code == STORAGE_OK) {
        char extra[64];
        snprintf(extra, sizeof(extra), "%u\t%s", resp->user_id, resp->username);
        server_send_ok(srv, idx, resp->req_id, extra);
    } else if (resp->status_code == STORAGE_ERR_EXISTS) {
        server_send_err_ref(srv, idx, resp->req_id, ERR_USER_EXISTS, "Username already exists");
    } else {
        server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Registration failed");
    }
}

/* Xử lý đăng nhập sai, kiểm tra trùng phiên và đưa người chơi vào sảnh. */
static void login_result(server_t *srv, const db_response_t *resp) {
    int idx = resp->client_idx;
    client_conn_t *c = &srv->clients[idx];
    if (resp->status_code == LOGIN_DB_ERROR) {
        server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error during login");
        return;
    }

    auth_throttle_entry_t *th = server_get_or_create_throttle_entry(srv, resp->username);

    if (resp->status_code != 0) {
        /* Đăng nhập thất bại: tăng bộ đếm lần đăng nhập sai */
        time_t now = time(NULL);
        th->failed_attempts++;
        th->last_attempt_ts = now;
        if (th->failed_attempts >= AUTH_MAX_FAILED_ATTEMPTS) {
            th->lockout_until = now + AUTH_LOCKOUT_DURATION_SEC;
            server_send_err_ref(srv, idx, resp->req_id, ERR_AUTH_FAILED,
                                "Account locked out: 5 consecutive failed attempts. Try again in 30s");
        } else {
            server_send_err_ref(srv, idx, resp->req_id, ERR_AUTH_FAILED,
                                "Authentication failed; invalid username or password");
        }
        return;
    }

    /* Kiểm tra chỉ có một phiên hoạt động */
    bool already_logged_in = false;
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (i != idx && srv->clients[i].fd >= 0 &&
            (srv->clients[i].state == STATE_IN_LOBBY ||
             srv->clients[i].state == STATE_IN_INVITE ||
             srv->clients[i].state == STATE_IN_GAME)) {
            if (srv->clients[i].user_id == resp->user_id ||
                strcasecmp(srv->clients[i].username, resp->username) == 0) {
                already_logged_in = true;
                break;
            }
        }
    }

    if (already_logged_in) {
        server_send_err_ref(srv, idx, resp->req_id, ERR_ALREADY_LOGGED_IN,
                            "Account already logged in");
        return;
    }

    /* Đăng nhập thành công: đặt lại bộ đếm giới hạn đăng nhập sai */
    th->failed_attempts = 0;
    th->lockout_until = 0;

    /* Cập nhật trạng thái phiên của máy khách */
    c->user_id = resp->user_id;
    snprintf(c->username, sizeof(c->username), "%s", resp->username);
    c->state = STATE_IN_LOBBY;

    server_log_event(stdout, "PRESENCE", "login user=%s user_id=%u client=%d req=%u",
                     c->username, c->user_id, idx, resp->req_id);

    char extra[128];
    snprintf(extra, sizeof(extra), "%u\t%d\t%d\t%d\t%d",
             resp->user_id, resp->points, resp->wins, resp->draws, resp->losses);
    server_send_ok(srv, idx, resp->req_id, extra);

    /* Phát danh sách người trực tuyến đã cập nhật tới sảnh */
    server_broadcast_online_list(srv);
}

/* Chỉ áp dụng kết quả tài khoản hoặc truy vấn cho đúng phiên còn mở. */
void server_apply_client_result(server_t *srv, const db_response_t *resp) {
    /* Có thể socket đã đóng và cùng vị trí được cấp cho một người chơi mới. */
    if (!server_client_alive(srv, resp->client_idx, resp->generation)) return;

    switch (resp->type) {
        case DB_REQ_REGISTER: registration_result(srv, resp); break;
        case DB_REQ_LOGIN: login_result(srv, resp); break;
        case DB_REQ_GET_LEADERBOARD:
        case DB_REQ_GET_GAME_LOG: server_send_query_result(srv, resp); break;
        default: break;
    }
}
