#ifndef SERVER_INTERNAL_H
#define SERVER_INTERNAL_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "server.h"

/* Kết nối và xử lý khung TCP */
int server_set_nonblocking(int fd);
int server_accept_new_client(server_t *srv);
void server_disconnect_client(server_t *srv, int idx, const char *reason);
bool server_client_alive(const server_t *srv, int idx, uint32_t gen);
int server_handle_client_read(server_t *srv, int idx);
int server_process_pending_frames(server_t *srv, int idx);
int server_handle_client_write(server_t *srv, int idx);
int server_queue_send(server_t *srv, int idx, const uint8_t *data, size_t len);
int server_handle_client_payload(server_t *srv, int idx, const char *payload, size_t len);

/* Gửi phản hồi và danh sách người chơi */
int server_send_payload_str(server_t *srv, int idx, const char *payload);
int server_send_err(server_t *srv, int idx, int err_code, const char *reason);
int server_send_err_ref(server_t *srv, int idx, uint32_t ref_id, int err_code, const char *reason);
int server_send_ok(server_t *srv, int idx, uint32_t req_id, const char *extra_data);
int server_send_online_list(server_t *srv, int idx, uint32_t req_id);
int server_broadcast_online_list(server_t *srv);
void server_send_query_result(server_t *srv, const db_response_t *resp);
void server_send_game_log_stream(server_t *srv, int idx, uint32_t req_id,
                                 const storage_game_summary_t *summary,
                                 const storage_move_entry_t *moves, uint32_t move_count);

/* Tài khoản và lời mời */
auth_throttle_entry_t *server_get_throttle_entry(server_t *srv, const char *username);
void server_apply_client_result(server_t *srv, const db_response_t *resp);
int challenge_create(server_t *srv, int challenger_idx, const char *target_name, uint32_t req_id);
int challenge_respond(server_t *srv, int responder_idx, uint32_t invite_id, bool accept);
void challenge_check_timeouts(server_t *srv);
void challenge_handle_disconnect(server_t *srv, int client_idx);

/* Ván đấu: mỗi thao tác ghi đi kèm hàm nhận kết quả từ worker */
game_slot_t *server_find_game(server_t *srv, uint32_t game_id);
int game_manager_start(server_t *srv, int challenger_idx, int target_idx);
void game_created(server_t *srv, const db_response_t *resp);
int game_manager_handle_move(server_t *srv, int client_idx, uint32_t game_id, uint32_t seq, int row, int col);
void clock_start(server_t *srv, game_slot_t *slot);
void clock_resume(server_t *srv, game_slot_t *slot);
void clock_pause(server_t *srv, game_slot_t *slot, int64_t now);
bool clock_expired(server_t *srv, game_slot_t *slot, int64_t now);
int clock_poll_timeout(server_t *srv, int max_wait);
void clock_check_all(server_t *srv);
void move_recorded(server_t *srv, const db_response_t *resp);
int game_manager_conclude(server_t *srv, uint32_t game_id, const char *outcome, const char *reason,
                          int winner_idx, int loser_idx, bool is_draw);
void game_settled(server_t *srv, const db_response_t *resp);
void game_manager_handle_disconnect(server_t *srv, int disconnected_idx);
void game_check_disconnects(server_t *srv);

/* Nhật ký ván đấu */
int game_log_init(uint32_t game_id, const char *pX_name, uint32_t pX_id, const char *pO_name, uint32_t pO_id);
int game_log_move(uint32_t game_id, uint32_t seq, const char *stone, uint32_t user_id, const char *username, int row, int col);
int game_log_conclude(uint32_t game_id, const char *outcome, const char *reason, uint32_t winner_id, const char *winner_name, uint32_t total_moves);

/* Hàng đợi SQLite và kênh thông báo cho poll() */
int server_queue_db_request(server_t *srv, const db_request_t *req);
void *server_db_worker_thread(void *arg);
void db_execute(const db_request_t *req, db_response_t *resp);
void server_handle_db_responses(server_t *srv);
void server_free_db_response_mem(db_response_t *resp);
int caro_pipe_create(int fds[2]);
void caro_pipe_close(int fds[2]);
void caro_pipe_notify(int fd);
void caro_pipe_drain(int fd);

/* Theo dõi hoạt động */
int64_t server_current_time_ms(void);
void server_log_event(FILE *stream, const char *tag, const char *fmt, ...);
void server_log_diagnostics(server_t *srv, const char *trigger);

#endif
