#ifndef SERVER_INTERNAL_H
#define SERVER_INTERNAL_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "server.h"

int64_t server_current_time_ms(void);
void *server_db_worker_thread(void *arg);
void server_log_event(FILE *stream, const char *tag, const char *fmt, ...);
void caro_pipe_notify(int fd);
void caro_pipe_drain(int fd);
void server_send_payload_str(server_t *srv, int idx, const char *payload);
bool server_client_alive(const server_t *srv, int idx, uint32_t gen);
void server_free_db_response_mem(db_response_t *resp);
auth_throttle_entry_t *server_get_throttle_entry(server_t *srv, const char *username);

#endif