/* Hàng đợi hai chiều giữa poll() và worker. Không giữ khóa khi thực thi SQL. */
#include "server_internal.h"
#include <string.h>
#include <stdlib.h>

/* Xếp yêu cầu vào hàng đợi và đánh thức luồng SQLite. */
int server_queue_db_request(server_t *srv, const db_request_t *req) {
    if (!srv || !req) return -1;

    srv->diag_db_req_total++;

    pthread_mutex_lock(&srv->db_queue_mutex);
    if (srv->db_req_count >= DB_QUEUE_CAPACITY) {
        int qcount = srv->db_req_count;
        pthread_mutex_unlock(&srv->db_queue_mutex);
        srv->diag_db_req_rejected++;
        server_log_event(stderr, "DB_OVERLOAD",
                         "req_queue_full count=%d/%d client=%d game=%u seq=%u req=%u type=%d",
                         qcount, DB_QUEUE_CAPACITY, req->client_idx,
                         req->game_id, req->seq, req->req_id, (int)req->type);
        /* Reject on full: immediate non-blocking 500 error */
        if (req->client_idx >= 0 && req->client_idx < SERVER_MAX_CLIENTS &&
            srv->clients[req->client_idx].fd >= 0) {
            server_send_err_ref(srv, req->client_idx, req->req_id, ERR_INTERNAL_SERVER, "Server busy, please retry");
        }
        return -1;
    }

    srv->db_req_queue[srv->db_req_tail] = *req;
    srv->db_req_tail = (srv->db_req_tail + 1) % DB_QUEUE_CAPACITY;
    srv->db_req_count++;
    pthread_cond_signal(&srv->db_queue_cond);
    pthread_mutex_unlock(&srv->db_queue_mutex);
    return 0;
}

/* Giải phóng mảng xếp hạng và nước đi trong phản hồi SQLite. */
void server_free_db_response_mem(db_response_t *resp) {
    if (!resp) return;
    free(resp->lb_entries);
    resp->lb_entries = NULL;
    free(resp->log_moves);
    resp->log_moves = NULL;
}

/* Lấy yêu cầu, thực hiện thao tác SQLite và báo kết quả cho luồng chính. */
void *server_db_worker_thread(void *arg) {
    server_t *srv = (server_t *)arg;
    if (!srv) return NULL;

    while (1) {
        pthread_mutex_lock(&srv->db_queue_mutex);
        while (!srv->db_worker_shutdown && srv->db_req_count == 0) {
            pthread_cond_wait(&srv->db_queue_cond, &srv->db_queue_mutex);
        }

        if (srv->db_worker_shutdown && srv->db_req_count == 0) {
            pthread_mutex_unlock(&srv->db_queue_mutex);
            break;
        }

        /* Pop request from bounded circular queue */
        db_request_t req = srv->db_req_queue[srv->db_req_head];
        srv->db_req_head = (srv->db_req_head + 1) % DB_QUEUE_CAPACITY;
        srv->db_req_count--;
        pthread_mutex_unlock(&srv->db_queue_mutex);

        /* Process request outside lock: main thread never blocked */
        db_response_t resp;
        db_execute(&req, &resp);

        /* Push response and notify main loop via self-pipe */
        pthread_mutex_lock(&srv->db_queue_mutex);
        if (srv->db_resp_count < DB_QUEUE_CAPACITY) {
            srv->db_resp_queue[srv->db_resp_tail] = resp;
            srv->db_resp_tail = (srv->db_resp_tail + 1) % DB_QUEUE_CAPACITY;
            srv->db_resp_count++;
            caro_pipe_notify(srv->db_pipe[1]);
        } else {
            srv->diag_db_resp_dropped++;
            server_log_event(stderr, "DB_OVERLOAD",
                             "resp_queue_full cap=%d client=%d game=%u seq=%u",
                             DB_QUEUE_CAPACITY, resp.client_idx, resp.game_id, resp.seq);
            server_free_db_response_mem(&resp);
        }
        pthread_mutex_unlock(&srv->db_queue_mutex);
    }

    return NULL;
}

/* Lấy các kết quả SQLite đang chờ và cập nhật phiên hoặc ván tương ứng. */
void server_handle_db_responses(server_t *srv) {
    if (!srv) return;

    /* Drain notification tokens from self-pipe */
    caro_pipe_drain(srv->db_pipe[0]);

    /* Drain completed responses into stack buffer under mutex */
    db_response_t batch[DB_QUEUE_CAPACITY];
    int batch_count = 0;

    pthread_mutex_lock(&srv->db_queue_mutex);
    while (srv->db_resp_count > 0 && batch_count < DB_QUEUE_CAPACITY) {
        batch[batch_count++] = srv->db_resp_queue[srv->db_resp_head];
        srv->db_resp_head = (srv->db_resp_head + 1) % DB_QUEUE_CAPACITY;
        srv->db_resp_count--;
    }
    pthread_mutex_unlock(&srv->db_queue_mutex);

    /* Process batch on main event loop thread */
    for (int b = 0; b < batch_count; ++b) {
        db_response_t *resp = &batch[b];

        switch (resp->type) {
            case DB_REQ_CREATE_GAME: game_created(srv, resp); break;
            case DB_REQ_RECORD_MOVE: move_recorded(srv, resp); break;
            case DB_REQ_SETTLE_GAME: game_settled(srv, resp); break;
            case DB_REQ_ABORT_GAME:
                /* An aborted active match owns a slot until SQLite confirms it.
                   A failed pending creation has already released its slot. */
                if (server_find_game(srv, resp->game_id)) game_settled(srv, resp);
                printf("[DB] Abort game %u (status=%d)\n", resp->game_id, resp->status_code);
                break;
            default: server_apply_client_result(srv, resp); break;
        }
        /* Mỗi phản hồi chỉ có một nơi giải phóng, kể cả khi phiên đã hết hạn. */
        server_free_db_response_mem(resp);
    }
}
