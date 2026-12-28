/* Cùng một ONLINE_LIST cho truy vấn riêng và thông báo tự động. */
#include "server_internal.h"
#include <string.h>

/* Tạo danh sách trực tuyến để gửi riêng hoặc phát cho nhiều phiên. */
static int send_presence(server_t *srv, int target, uint32_t request_id) {
    if (!srv) return -1;

    char payload[PROTO_MAX_PAYLOAD_SIZE];
    int count = 0;
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0) {
            count++;
        }
    }

    int offset = snprintf(payload, sizeof(payload), "ONLINE_LIST\t%u\t%d", request_id, count);
    for (int i = 0; i < SERVER_MAX_CLIENTS && offset < (int)(sizeof(payload) - 64); ++i) {
        if (srv->clients[i].fd >= 0) {
            const char *st_str = "IDLE";
            if (srv->clients[i].state == STATE_IN_GAME) {
                st_str = "IN_GAME";
            } else if (srv->clients[i].state == STATE_IN_INVITE) {
                st_str = "BUSY";
            } else if (srv->clients[i].state == STATE_IN_LOBBY) {
                st_str = "LOBBY";
            }
            offset += snprintf(payload + offset, sizeof(payload) - (size_t)offset,
                               "\t%s:%s", srv->clients[i].username, st_str);
        }
    }
    if (offset < (int)(sizeof(payload) - 1)) {
        payload[offset++] = '\n';
        payload[offset] = '\0';
    }

    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    if (protocol_pack_frame(payload, (size_t)offset, frame_buf, sizeof(frame_buf), &frame_len) != PROTO_OK) {
        return -1;
    }

    if (target >= 0) return server_queue_send(srv, target, frame_buf, frame_len);
    /* Gửi danh sách trạng thái tới máy khách đang ở sảnh hoặc đang chờ lời mời */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0 &&
            (srv->clients[i].state == STATE_IN_LOBBY ||
             srv->clients[i].state == STATE_IN_INVITE)) {
            server_queue_send(srv, i, frame_buf, frame_len);
        }
    }

    return 0;
}

/* Trả danh sách trực tuyến cho người vừa yêu cầu. */
int server_send_online_list(server_t *srv, int idx, uint32_t req_id) {
    return send_presence(srv, idx, req_id);
}

/* Báo danh sách mới cho các phiên ở sảnh hoặc đang chờ lời mời. */
int server_broadcast_online_list(server_t *srv) {
    return send_presence(srv, -1, 0);
}
