/* Lời mời: gửi, trả lời, hết hạn và hủy khi mất kết nối. */
#include "server_internal.h"
#include <string.h>
#include <strings.h>

/* Kiểm tra hai người chơi, tạo lời mời và đặt hạn trả lời. */
int challenge_create(server_t *srv, int challenger_idx, const char *target_name, uint32_t req_id) {
    if (!srv || challenger_idx < 0 || challenger_idx >= SERVER_MAX_CLIENTS || !target_name) {
        return -1;
    }
    client_conn_t *c_src = &srv->clients[challenger_idx];

    /* 1. Người thách đấu phải đang ở SẢNH */
    if (c_src->state == STATE_IN_GAME || c_src->state == STATE_IN_INVITE) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "You are currently busy or in a match");
    }
    if (c_src->state != STATE_IN_LOBBY) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_UNAUTHORIZED, "Login required to challenge");
    }

    /* 2. Tìm người chơi được thách đấu */
    int target_idx = -1;
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0 && strcasecmp(srv->clients[i].username, target_name) == 0) {
            target_idx = i;
            break;
        }
    }
    if (target_idx < 0) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_NOT_FOUND, "Target user not found");
    }

    /* 3. Không thể thách đấu chính mình */
    if (target_idx == challenger_idx) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_INVALID_PARAM, "Cannot challenge yourself");
    }

    /* 4. Người được thách đấu phải đang ở SẢNH */
    client_conn_t *c_tgt = &srv->clients[target_idx];
    if (c_tgt->state != STATE_IN_LOBBY) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "Target user is currently busy or in a match");
    }

    /* 5. Tìm ô lưu lời mời còn trống */
    int slot = -1;
    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_INTERNAL_SERVER, "Server invite capacity reached");
    }

    /* 6. Cấp lời mời và khóa cả hai người tham gia */
    uint32_t inv_id = srv->next_invite_id++;
    if (inv_id == 0) inv_id = srv->next_invite_id++;

    challenge_invite_t *inv = &srv->invites[slot];
    inv->active = true;
    inv->invite_id = inv_id;
    inv->req_id = req_id;
    inv->challenger_idx = challenger_idx;
    inv->challenger_gen = c_src->generation;
    inv->target_idx = target_idx;
    inv->target_gen = c_tgt->generation;
    inv->expires_at_ms = server_current_time_ms() + (srv->invite_timeout_ms > 0 ? srv->invite_timeout_ms : (DEFAULT_INVITE_TIMEOUT_SEC * 1000));

    c_src->state = STATE_IN_INVITE;
    c_src->pending_invite_id = inv_id;
    c_tgt->state = STATE_IN_INVITE;
    c_tgt->pending_invite_id = inv_id;

    /* 7. Gửi OK cho người thách đấu */
    server_send_ok(srv, challenger_idx, req_id, NULL);

    /* 8. Gửi CHALLENGE_REQ cho người được thách đấu */
    char req_payload[PROTO_MAX_PAYLOAD_SIZE];
    snprintf(req_payload, sizeof(req_payload), "CHALLENGE_REQ\t%u\t%u\t%s\n",
                           inv_id, c_src->user_id, c_src->username);
    server_send_payload_str(srv, target_idx, req_payload);

    printf("[CHALLENGE] Created invite %u: '%s' (slot %d) -> '%s' (slot %d)\n",
           inv_id, c_src->username, challenger_idx, c_tgt->username, target_idx);

    server_broadcast_online_list(srv);
    return 0;
}

/* Xử lý chấp nhận hoặc từ chối từ đúng người nhận lời mời. */
int challenge_respond(server_t *srv, int responder_idx, uint32_t invite_id, bool accept) {
    if (!srv || responder_idx < 0 || responder_idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c_resp = &srv->clients[responder_idx];

    /* 1. Tìm lời mời đang hoạt động */
    int slot = -1;
    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (srv->invites[i].active && srv->invites[i].invite_id == invite_id) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_INVITE_INVALID, "Invalid or expired invitation ID");
    }

    challenge_invite_t *inv = &srv->invites[slot];

    /* 2. Kiểm tra danh tính người trả lời (kiểm tra người trả lời không hợp lệ TC-T2-06) */
    if (inv->target_idx != responder_idx || inv->target_gen != c_resp->generation) {
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_INVITE_INVALID, "You are not the recipient of this invitation");
    }

    int c_idx = inv->challenger_idx;
    uint32_t c_gen = inv->challenger_gen;

    /* 3. Xử lý từ chối */
    if (!accept) {
        inv->active = false;
        c_resp->state = STATE_IN_LOBBY;
        c_resp->pending_invite_id = 0;

        if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == c_gen) {
            srv->clients[c_idx].state = STATE_IN_LOBBY;
            srv->clients[c_idx].pending_invite_id = 0;
            server_send_err_ref(srv, c_idx, inv->req_id, ERR_USER_BUSY, "Invitation declined");
        }
        printf("[CHALLENGE] Invite %u declined by '%s'\n", invite_id, c_resp->username);
        server_broadcast_online_list(srv);
        return 0;
    }

    /* 4. Xử lý chấp nhận: kiểm tra người thách đấu vẫn còn kết nối */
    if (srv->clients[c_idx].fd < 0 || srv->clients[c_idx].generation != c_gen) {
        inv->active = false;
        c_resp->state = STATE_IN_LOBBY;
        c_resp->pending_invite_id = 0;
        server_broadcast_online_list(srv);
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_USER_NOT_FOUND, "Challenger disconnected");
    }

    /* Hủy lời mời và mở khóa hai người tham gia */
    inv->active = false;
    c_resp->pending_invite_id = 0;
    srv->clients[c_idx].pending_invite_id = 0;

    /* 5. Bắt đầu ván qua game_manager_start */
    return game_manager_start(srv, c_idx, responder_idx);
}

/* Đưa người nhận về sảnh và báo kết thúc theo đúng mã lời mời. */
static void release_recipient(server_t *srv, const challenge_invite_t *inv, const char *reason) {
    int idx = inv->target_idx;
    if (!server_client_alive(srv, idx, inv->target_gen)) return;
    client_conn_t *target = &srv->clients[idx];
    if (target->pending_invite_id != inv->invite_id) return;
    target->state = STATE_IN_LOBBY;
    target->pending_invite_id = 0;
    char payload[64];
    snprintf(payload, sizeof(payload), "CHALLENGE_END\t%u\t%s\n", inv->invite_id, reason);
    server_send_payload_str(srv, idx, payload);
}

/* Thu hồi lời mời hết hạn và thông báo cho hai bên. */
void challenge_check_timeouts(server_t *srv) {
    if (!srv) return;
    int64_t now_ms = server_current_time_ms();

    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) continue;

        if (now_ms >= srv->invites[i].expires_at_ms) {
            challenge_invite_t *inv = &srv->invites[i];
            int c_idx = inv->challenger_idx;
            inv->active = false;

            printf("[CHALLENGE] Invite %u expired (timeout %ds)\n",
                   inv->invite_id, srv->invite_timeout_sec);

            /* Mở khóa người thách đấu và gửi ERR 302 */
            if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == inv->challenger_gen) {
                srv->clients[c_idx].state = STATE_IN_LOBBY;
                srv->clients[c_idx].pending_invite_id = 0;
                server_send_err_ref(srv, c_idx, inv->req_id, ERR_INVITE_EXPIRED, "Challenge invitation expired");
            }

            release_recipient(srv, inv, "EXPIRED");
            inv->invite_id = 0;
            server_broadcast_online_list(srv);
        }
    }
}

/* Hủy lời mời và báo cho bên còn lại khi một người ngắt kết nối. */
void challenge_handle_disconnect(server_t *srv, int client_idx) {
    if (!srv || client_idx < 0 || client_idx >= SERVER_MAX_CLIENTS) return;

    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) continue;

        /* Nếu máy khách ngắt kết nối là người thách đấu */
        if (srv->invites[i].challenger_idx == client_idx &&
            srv->invites[i].challenger_gen == srv->clients[client_idx].generation) {
            srv->invites[i].active = false;
            release_recipient(srv, &srv->invites[i], "CANCELLED");
        }
        /* Nếu máy khách ngắt kết nối là người được thách đấu */
        else if (srv->invites[i].target_idx == client_idx &&
                 srv->invites[i].target_gen == srv->clients[client_idx].generation) {
            int c_idx = srv->invites[i].challenger_idx;
            if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == srv->invites[i].challenger_gen) {
                srv->clients[c_idx].state = STATE_IN_LOBBY;
                srv->clients[c_idx].pending_invite_id = 0;
                server_send_err_ref(srv, c_idx, srv->invites[i].req_id, ERR_USER_BUSY, "Target user disconnected");
                printf("[CHALLENGE] Challenger slot %d unlocked due to target disconnect\n", c_idx);
            }
            srv->invites[i].active = false;
        }
    }
}
