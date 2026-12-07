#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <signal.h>
#include <time.h>
#include <strings.h>
#include "server.h"

#if defined(_WIN32)
    #include <winsock2.h>
    #include <ws2tcpip.h>
#else
    #include <unistd.h>
    #include <fcntl.h>
    #include <errno.h>
    #include <dirent.h>
    #include <arpa/inet.h>
    #include <sys/socket.h>
    #include <sys/resource.h>
    #include <poll.h>
#endif

#include <sys/stat.h>
#if defined(_WIN32)
    #include <direct.h>
    #define caro_mkdir(p) _mkdir(p)
#else
    #define caro_mkdir(p) mkdir(p, 0755)
#endif

static int64_t current_time_ms(void) {
#if defined(_WIN32)
    return (int64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + (ts.tv_nsec / 1000000);
#endif
}

static void server_format_timestamp(char *buf, size_t len) {
    if (!buf || len == 0) return;
#if defined(_WIN32)
    SYSTEMTIME st;
    GetLocalTime(&st);
    snprintf(buf, len, "%04u-%02u-%02u %02u:%02u:%02u.%03u",
             st.wYear, st.wMonth, st.wDay,
             st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
#else
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    struct tm tm_buf;
    localtime_r(&ts.tv_sec, &tm_buf);
    long ms = ts.tv_nsec / 1000000L;
    if (ms < 0) ms = 0;
    if (ms > 999) ms = 999;
    snprintf(buf, len, "%04d-%02d-%02d %02d:%02d:%02d.%03ld",
             tm_buf.tm_year + 1900, tm_buf.tm_mon + 1, tm_buf.tm_mday,
             tm_buf.tm_hour, tm_buf.tm_min, tm_buf.tm_sec, ms);
#endif
}

static void server_log_event(FILE *stream, const char *tag, const char *fmt, ...) {
    char ts[64];
    server_format_timestamp(ts, sizeof(ts));
    fprintf(stream, "[%s] [%s] ", ts, tag ? tag : "INFO");
    va_list args;
    va_start(args, fmt);
    vfprintf(stream, fmt, args);
    va_end(args);
    fputc('\n', stream);
}

int server_count_open_fds(void) {
#if defined(_WIN32)
    return -1;
#else
    DIR *dir = opendir("/proc/self/fd");
    if (!dir) return -1;
    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        count++;
    }
    closedir(dir);
    /* Exclude the temporary fd opened by opendir("/proc/self/fd") */
    return (count > 0) ? (count - 1) : 0;
#endif
}

long server_get_rss_kb(void) {
#if defined(_WIN32)
    return -1;
#else
    FILE *f = fopen("/proc/self/statm", "r");
    if (f) {
        unsigned long total_pages = 0;
        unsigned long rss_pages = 0;
        int scanned = fscanf(f, "%lu %lu", &total_pages, &rss_pages);
        fclose(f);
        if (scanned == 2) {
            long page_size = sysconf(_SC_PAGESIZE);
            if (page_size > 0) {
                return (long)((rss_pages * (unsigned long)page_size) / 1024UL);
            }
        }
    }
    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        return ru.ru_maxrss;
    }
    return -1;
#endif
}

void server_request_diag(server_t *srv) {
    if (srv) {
        srv->diag_requested = 1;
    }
}

void server_log_diagnostics(server_t *srv, const char *trigger) {
    if (!srv) return;
    int db_req_q = 0;
    int db_resp_q = 0;
    uint64_t db_drop = 0;

    if (srv->db_worker_started) {
        pthread_mutex_lock(&srv->db_queue_mutex);
        db_req_q = srv->db_req_count;
        db_resp_q = srv->db_resp_count;
        db_drop = srv->diag_db_resp_dropped;
        pthread_mutex_unlock(&srv->db_queue_mutex);
    } else {
        db_req_q = srv->db_req_count;
        db_resp_q = srv->db_resp_count;
        db_drop = srv->diag_db_resp_dropped;
    }

    int open_fds = server_count_open_fds();
    long rss_kb = server_get_rss_kb();

    server_log_event(stdout, "DIAG",
                     "trigger=%s clients=%zu/%d games=%zu/%d db_req=%d/%d db_resp=%d/%d "
                     "db_total=%llu db_rej=%llu db_drop=%llu tx_ovf=%llu rx_err=%llu "
                     "frames=%llu fds=%d rss_kb=%ld",
                     trigger ? trigger : "periodic",
                     srv->active_clients_count, SERVER_MAX_CLIENTS,
                     srv->active_games_count, CARO_MAX_GAMES,
                     db_req_q, DB_QUEUE_CAPACITY,
                     db_resp_q, DB_QUEUE_CAPACITY,
                     (unsigned long long)srv->diag_db_req_total,
                     (unsigned long long)srv->diag_db_req_rejected,
                     (unsigned long long)db_drop,
                     (unsigned long long)srv->diag_tx_overflow_drops,
                     (unsigned long long)srv->diag_rx_errors,
                     (unsigned long long)srv->diag_frames_processed,
                     open_fds, rss_kb);
}

/* ------------------------------------------------------------------------- */
/* Pipe Helpers (POSIX pipe on Linux, Loopback TCP Pair on Windows)          */
/* ------------------------------------------------------------------------- */
static int caro_pipe_create(int fds[2]) {
#if defined(_WIN32)
    SOCKET listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener == INVALID_SOCKET) return -1;
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    if (bind(listener, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(listener);
        return -1;
    }
    int len = sizeof(addr);
    if (getsockname(listener, (struct sockaddr *)&addr, &len) != 0) {
        closesocket(listener);
        return -1;
    }
    if (listen(listener, 1) != 0) {
        closesocket(listener);
        return -1;
    }
    SOCKET write_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (write_sock == INVALID_SOCKET) {
        closesocket(listener);
        return -1;
    }
    if (connect(write_sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        closesocket(write_sock);
        closesocket(listener);
        return -1;
    }
    SOCKET read_sock = accept(listener, NULL, NULL);
    closesocket(listener);
    if (read_sock == INVALID_SOCKET) {
        closesocket(write_sock);
        return -1;
    }
    u_long mode = 1;
    ioctlsocket(read_sock, FIONBIO, &mode);
    fds[0] = (int)read_sock;
    fds[1] = (int)write_sock;
    return 0;
#else
    if (pipe(fds) != 0) return -1;
    int flags = fcntl(fds[0], F_GETFL, 0);
    if (flags != -1) {
        fcntl(fds[0], F_SETFL, flags | O_NONBLOCK);
    }
    return 0;
#endif
}

static void caro_pipe_notify(int fd) {
    uint8_t tok = 1;
#if defined(_WIN32)
    send((SOCKET)fd, (const char *)&tok, 1, 0);
#else
    ssize_t res = write(fd, &tok, 1);
    (void)res;
#endif
}

static void caro_pipe_drain(int fd) {
    uint8_t buf[128];
#if defined(_WIN32)
    while (recv((SOCKET)fd, (char *)buf, sizeof(buf), 0) > 0);
#else
    while (read(fd, buf, sizeof(buf)) > 0);
#endif
}

static void caro_pipe_close(int fds[2]) {
    for (int i = 0; i < 2; ++i) {
        if (fds[i] >= 0) {
#if defined(_WIN32)
            closesocket((SOCKET)fds[i]);
#else
            close(fds[i]);
#endif
            fds[i] = -1;
        }
    }
}

/* ------------------------------------------------------------------------- */
/* Auth Throttle Table Management                                            */
/* ------------------------------------------------------------------------- */
static auth_throttle_entry_t *server_get_throttle_entry(server_t *srv, const char *username) {
    if (!srv || !username || !*username) return NULL;
    for (int i = 0; i < MAX_AUTH_THROTTLE_ENTRIES; ++i) {
        if (srv->throttle_table[i].username[0] != '\0' &&
            strcasecmp(srv->throttle_table[i].username, username) == 0) {
            return &srv->throttle_table[i];
        }
    }
    return NULL;
}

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

static void server_send_payload_str(server_t *srv, int idx, const char *payload) {
    if (!srv || !payload || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    if (protocol_pack_frame(payload, strlen(payload), frame_buf, sizeof(frame_buf), &frame_len) == PROTO_OK) {
        server_queue_send(srv, idx, frame_buf, frame_len);
    }
}

static void server_send_stats_update(server_t *srv, int idx, uint32_t user_id,
                                     int points, int wins, int draws, int losses) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || user_id == 0) return;
    char payload[PROTO_MAX_PAYLOAD_SIZE];
    if (protocol_create_stats_update(user_id, (uint32_t)(points > 0 ? points : 0),
                                     (uint32_t)(wins > 0 ? wins : 0),
                                     (uint32_t)(draws > 0 ? draws : 0),
                                     (uint32_t)(losses > 0 ? losses : 0),
                                     payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
}

static void server_send_game_log_stream(server_t *srv, int idx, uint32_t req_id,
                                        const storage_game_summary_t *summary,
                                        const storage_move_entry_t *moves,
                                        uint32_t move_count) {
    if (!srv || !summary || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    char payload[PROTO_MAX_PAYLOAD_SIZE];
    if (protocol_create_game_log_hdr(req_id, summary->game_id,
                                     summary->player_x_name, summary->player_o_name,
                                     summary->status, summary->outcome,
                                     summary->winner_name, summary->reason,
                                     move_count, payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
    for (uint32_t i = 0; i < move_count && moves != NULL; ++i) {
        if (protocol_create_game_log_move(req_id, summary->game_id,
                                          moves[i].seq, moves[i].stone,
                                          moves[i].username, moves[i].row, moves[i].col,
                                          moves[i].created_at, payload, sizeof(payload)) == PROTO_OK) {
            server_send_payload_str(srv, idx, payload);
        }
    }
    if (protocol_create_game_log_end(req_id, summary->game_id, move_count,
                                     payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
}

static void server_send_leaderboard_stream(server_t *srv, int idx, uint32_t req_id,
                                           uint32_t total, uint32_t offset,
                                           const storage_leaderboard_entry_t *entries,
                                           uint32_t count) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    char payload[PROTO_MAX_PAYLOAD_SIZE];
    if (protocol_create_leaderboard_hdr(req_id, total, offset, count,
                                        payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
    for (uint32_t i = 0; i < count && entries != NULL; ++i) {
        if (protocol_create_leaderboard_row(req_id, entries[i].rank,
                                            entries[i].username,
                                            (uint32_t)(entries[i].points > 0 ? entries[i].points : 0),
                                            (uint32_t)(entries[i].wins > 0 ? entries[i].wins : 0),
                                            (uint32_t)(entries[i].draws > 0 ? entries[i].draws : 0),
                                            (uint32_t)(entries[i].losses > 0 ? entries[i].losses : 0),
                                            payload, sizeof(payload)) == PROTO_OK) {
            server_send_payload_str(srv, idx, payload);
        }
    }
    if (protocol_create_leaderboard_end(req_id, count, payload, sizeof(payload)) == PROTO_OK) {
        server_send_payload_str(srv, idx, payload);
    }
}

/* ------------------------------------------------------------------------- */
/* Background Async DB Worker Thread                                         */
/* ------------------------------------------------------------------------- */
static void *db_worker_thread_func(void *arg) {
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
        memset(&resp, 0, sizeof(resp));
        resp.req_id = req.req_id;
        resp.client_idx = req.client_idx;
        resp.generation = req.generation;
        resp.type = req.type;
        resp.game_id = req.game_id;
        resp.game_slot_idx = req.game_slot_idx;
        resp.status_code = -1;

        if (req.type == DB_REQ_REGISTER) {
            char salt[AUTH_SALT_STR_SIZE];
            char hash[AUTH_HASH_STR_SIZE];
            int salt_rc = auth_generate_salt(salt, sizeof(salt));
            int hash_rc = auth_hash_password(req.password, salt, hash, sizeof(hash));
            if (salt_rc != AUTH_OK || hash_rc != AUTH_OK) {
                resp.status_code = -1;
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Cryptographic error");
            } else {
                uint32_t new_uid = 0;
                int db_rc = storage_register_user(req.username, salt, hash, &new_uid);
                resp.status_code = db_rc;
                snprintf(resp.username, sizeof(resp.username), "%s", req.username);
                if (db_rc == STORAGE_OK) {
                    resp.user_id = new_uid;
                } else if (db_rc == STORAGE_ERR_EXISTS) {
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Username already exists");
                } else {
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Registration database error");
                }
            }
        } else if (req.type == DB_REQ_LOGIN) {
            uint32_t uid = 0;
            char db_salt[AUTH_SALT_STR_SIZE];
            char db_hash[AUTH_HASH_STR_SIZE];
            int db_rc = storage_get_user_auth(req.username, &uid, db_salt, sizeof(db_salt),
                                              db_hash, sizeof(db_hash));
            snprintf(resp.username, sizeof(resp.username), "%s", req.username);
            if (db_rc == STORAGE_ERR_NOTFOUND) {
                resp.status_code = -2;
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Authentication failed");
            } else if (db_rc != STORAGE_OK) {
                resp.status_code = -4; /* DB busy or generic error */
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error during login");
            } else {
                bool match = auth_verify_password(req.password, db_salt, db_hash);
                if (!match) {
                    resp.status_code = -3;
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Invalid password");
                } else {
                    char canonical_name[32];
                    if (storage_get_username_by_id(uid, canonical_name, sizeof(canonical_name)) == STORAGE_OK) {
                        snprintf(resp.username, sizeof(resp.username), "%s", canonical_name);
                    }
                    int points = 0, wins = 0, draws = 0, losses = 0;
                    storage_get_user_stats(uid, &points, &wins, &draws, &losses);
                    resp.status_code = 0;
                    resp.user_id = uid;
                    resp.points = points;
                    resp.wins = wins;
                    resp.draws = draws;
                    resp.losses = losses;
                }
            }
        } else if (req.type == DB_REQ_CREATE_GAME) {
            uint32_t new_gid = 0;
            int rc = storage_create_game(req.player_x_id, req.player_o_id, &new_gid);
            resp.status_code = rc;
            resp.game_id = new_gid;
            if (rc != STORAGE_OK) {
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error creating game");
            }
        } else if (req.type == DB_REQ_RECORD_MOVE) {
            int rc = storage_record_move(req.game_id, req.seq, req.move_user_id,
                                         req.stone, req.row, req.col);
            resp.status_code = rc;
            resp.seq = req.seq;
            resp.row = req.row;
            resp.col = req.col;
            snprintf(resp.stone, sizeof(resp.stone), "%s", req.stone);
            if (rc != STORAGE_OK) {
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error recording move");
            }
        } else if (req.type == DB_REQ_SETTLE_GAME) {
            int rc = storage_settle_game(req.game_id, req.outcome, req.reason,
                                         req.winner_id, req.loser_id, req.is_draw);
            resp.status_code = rc;
            if (rc == STORAGE_OK) {
                resp.px_id = req.player_x_id;
                resp.po_id = req.player_o_id;
                if (req.player_x_id > 0) {
                    storage_get_user_stats(req.player_x_id, &resp.px_points, &resp.px_wins,
                                           &resp.px_draws, &resp.px_losses);
                }
                if (req.player_o_id > 0) {
                    storage_get_user_stats(req.player_o_id, &resp.po_points, &resp.po_wins,
                                           &resp.po_draws, &resp.po_losses);
                }
                storage_move_entry_t *moves = calloc(STORAGE_MAX_MOVES, sizeof(storage_move_entry_t));
                if (moves) {
                    uint32_t mcount = 0;
                    if (storage_get_game_log(req.game_id, &resp.log_summary, moves,
                                           STORAGE_MAX_MOVES, &mcount) == STORAGE_OK) {
                        resp.log_moves = moves;
                        resp.log_move_count = mcount;
                        resp.has_game_log = true;
                    } else {
                        free(moves);
                    }
                }
            } else {
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error settling game");
            }
        } else if (req.type == DB_REQ_ABORT_GAME) {
            resp.status_code = storage_abort_game(req.game_id, req.reason);
        } else if (req.type == DB_REQ_GET_LEADERBOARD) {
            uint32_t cap = req.limit;
            if (cap > 512) cap = 512;
            storage_leaderboard_entry_t *entries = NULL;
            if (cap > 0) {
                entries = calloc(cap, sizeof(storage_leaderboard_entry_t));
                if (!entries) {
                    resp.status_code = STORAGE_ERR_GENERIC;
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Out of memory");
                }
            }
            if (cap == 0 || entries != NULL) {
                uint32_t out_count = 0, out_total = 0;
                int rc = storage_get_leaderboard(req.limit, req.offset, entries, cap,
                                                 &out_count, &out_total);
                resp.status_code = rc;
                resp.lb_offset = req.offset;
                if (rc == STORAGE_OK) {
                    resp.lb_entries = entries;
                    resp.lb_count = out_count;
                    resp.lb_total = out_total;
                } else {
                    free(entries);
                    snprintf(resp.error_msg, sizeof(resp.error_msg), "Database error reading leaderboard");
                }
            }
        } else if (req.type == DB_REQ_GET_GAME_LOG) {
            storage_move_entry_t *moves = calloc(STORAGE_MAX_MOVES, sizeof(storage_move_entry_t));
            if (!moves) {
                resp.status_code = STORAGE_ERR_GENERIC;
                snprintf(resp.error_msg, sizeof(resp.error_msg), "Out of memory");
            } else {
                uint32_t mcount = 0;
                int rc = storage_get_game_log(req.game_id, &resp.log_summary, moves,
                                              STORAGE_MAX_MOVES, &mcount);
                resp.status_code = rc;
                if (rc == STORAGE_OK) {
                    resp.log_moves = moves;
                    resp.log_move_count = mcount;
                    resp.has_game_log = true;
                } else {
                    free(moves);
                    snprintf(resp.error_msg, sizeof(resp.error_msg),
                             (rc == STORAGE_ERR_NOTFOUND) ? "Game not found" : "Database error reading game log");
                }
            }
        }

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
            free(resp.lb_entries);
            free(resp.log_moves);
        }
        pthread_mutex_unlock(&srv->db_queue_mutex);
    }

    return NULL;
}

static bool server_client_alive(const server_t *srv, int idx, uint32_t gen) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return false;
    const client_conn_t *c = &srv->clients[idx];
    return (c->fd >= 0 && c->state != STATE_DISCONNECTED && c->generation == gen);
}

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

static void server_free_db_response_mem(db_response_t *resp) {
    if (!resp) return;
    free(resp->lb_entries);
    resp->lb_entries = NULL;
    free(resp->log_moves);
    resp->log_moves = NULL;
}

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

        if (resp->type == DB_REQ_ABORT_GAME) {
            printf("[DB] Abort game %u committed (status=%d)\n", resp->game_id, resp->status_code);
            server_free_db_response_mem(resp);
            continue;
        }

        if (resp->type == DB_REQ_CREATE_GAME) {
            int sidx = resp->game_slot_idx;
            if (sidx < 0 || sidx >= CARO_MAX_GAMES) {
                server_free_db_response_mem(resp);
                continue;
            }
            game_slot_t *slot = &srv->games[sidx];
            if (!slot->active || !slot->pending_create) {
                server_free_db_response_mem(resp);
                continue;
            }

            int px = slot->player_x_idx;
            int po = slot->player_o_idx;
            bool x_alive = server_client_alive(srv, px, slot->player_x_gen);
            bool o_alive = server_client_alive(srv, po, slot->player_o_gen);

            if (resp->status_code != STORAGE_OK || resp->game_id == 0) {
                /* DB create failed: rollback slot & restore clients to LOBBY */
                slot->active = false;
                slot->pending_create = false;
                if (srv->active_games_count > 0) srv->active_games_count--;
                if (x_alive) {
                    srv->clients[px].state = STATE_IN_LOBBY;
                    srv->clients[px].current_game_id = 0;
                    srv->clients[px].pending_game_slot = -1;
                    server_send_err_ref(srv, px, 0, ERR_DATABASE, "Failed to create game in database");
                }
                if (o_alive) {
                    srv->clients[po].state = STATE_IN_LOBBY;
                    srv->clients[po].current_game_id = 0;
                    srv->clients[po].pending_game_slot = -1;
                    server_send_err_ref(srv, po, 0, ERR_DATABASE, "Failed to create game in database");
                }
                server_broadcast_online_list(srv);
                server_free_db_response_mem(resp);
                continue;
            }

            uint32_t gid = resp->game_id;
            if (!x_alive || !o_alive) {
                /* Player disconnected while CREATE_GAME was pending: abort game in DB */
                slot->active = false;
                slot->pending_create = false;
                if (srv->active_games_count > 0) srv->active_games_count--;

                db_request_t areq;
                memset(&areq, 0, sizeof(areq));
                areq.type = DB_REQ_ABORT_GAME;
                areq.client_idx = -1;
                areq.game_id = gid;
                snprintf(areq.reason, sizeof(areq.reason), "DISCONNECT_PENDING");
                server_queue_db_request(srv, &areq);

                char go_payload[256];
                snprintf(go_payload, sizeof(go_payload), "GAME_OVER\t%u\tABORTED\tNONE\tDISCONNECT\n", gid);
                if (x_alive) {
                    srv->clients[px].state = STATE_IN_LOBBY;
                    srv->clients[px].current_game_id = 0;
                    srv->clients[px].pending_game_slot = -1;
                    server_send_payload_str(srv, px, go_payload);
                }
                if (o_alive) {
                    srv->clients[po].state = STATE_IN_LOBBY;
                    srv->clients[po].current_game_id = 0;
                    srv->clients[po].pending_game_slot = -1;
                    server_send_payload_str(srv, po, go_payload);
                }
                server_broadcast_online_list(srv);
                server_free_db_response_mem(resp);
                continue;
            }

            /* Both alive and DB COMMIT succeeded: initialize game & emit GAME_START */
            client_conn_t *cX = &srv->clients[px];
            client_conn_t *cO = &srv->clients[po];
            game_init(&slot->game, gid, cX->fd, cO->fd, cX->user_id, cO->user_id);
            strncpy(slot->game.player_x_name, cX->username, sizeof(slot->game.player_x_name) - 1);
            slot->game.player_x_name[sizeof(slot->game.player_x_name) - 1] = '\0';
            strncpy(slot->game.player_o_name, cO->username, sizeof(slot->game.player_o_name) - 1);
            slot->game.player_o_name[sizeof(slot->game.player_o_name) - 1] = '\0';
            slot->pending_create = false;
            slot->pending_disconnect_idx = -1;
            slot->pending_resign_idx = -1;

            cX->state = STATE_IN_GAME;
            cX->current_game_id = gid;
            cX->pending_game_slot = -1;
            cO->state = STATE_IN_GAME;
            cO->current_game_id = gid;
            cO->pending_game_slot = -1;

            char start_payload[PROTO_MAX_PAYLOAD_SIZE];
            snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tX\t%s\n", gid, cO->username);
            server_send_payload_str(srv, px, start_payload);
            snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tO\t%s\n", gid, cX->username);
            server_send_payload_str(srv, po, start_payload);

            game_log_init(gid, cX->username, cX->user_id, cO->username, cO->user_id);
            server_log_event(stdout, "GAME", "start game=%u px=%s(client=%d) po=%s(client=%d)",
                             gid, cX->username, px, cO->username, po);
            server_broadcast_online_list(srv);
            server_free_db_response_mem(resp);
            continue;
        }

        if (resp->type == DB_REQ_RECORD_MOVE) {
            game_slot_t *slot = server_find_game(srv, resp->game_id);
            if (!slot || !slot->active) {
                server_free_db_response_mem(resp);
                continue;
            }
            slot->pending_move = false;

            int mover_idx = slot->pending_move_idx;
            uint32_t mover_gen = slot->pending_move_gen;
            bool is_x = (slot->pending_move_stone == CELL_X);
            int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
            uint32_t opp_gen = is_x ? slot->player_o_gen : slot->player_x_gen;

            if (resp->status_code != STORAGE_OK) {
                /* DB write failed: do NOT mutate board/turn/seq */
                if (server_client_alive(srv, mover_idx, mover_gen)) {
                    server_send_err_ref(srv, mover_idx, resp->game_id, ERR_DATABASE,
                                        "Database error recording move");
                }
            } else {
                /* DB COMMIT succeeded: apply move, emit ACK/BROADCAST, log, check win/draw */
                game_make_move(&slot->game, slot->pending_move_stone, resp->row, resp->col);

                char payload[PROTO_MAX_PAYLOAD_SIZE];
                if (server_client_alive(srv, mover_idx, mover_gen)) {
                    snprintf(payload, sizeof(payload), "MOVE_ACK\t%u\t%u\t%d\t%d\n",
                             resp->game_id, resp->seq, resp->row, resp->col);
                    server_send_payload_str(srv, mover_idx, payload);
                }
                if (server_client_alive(srv, opp_idx, opp_gen)) {
                    snprintf(payload, sizeof(payload), "MOVE_BROADCAST\t%u\t%u\t%d\t%d\n",
                             resp->game_id, resp->seq, resp->row, resp->col);
                    server_send_payload_str(srv, opp_idx, payload);
                }

                const char *mover_name = is_x ? slot->game.player_x_name : slot->game.player_o_name;
                uint32_t mover_uid = is_x ? slot->game.player_x_id : slot->game.player_o_id;
                game_log_move(resp->game_id, resp->seq, is_x ? "X" : "O",
                              mover_uid, mover_name, resp->row, resp->col);
            }

            /* Handle deferred disconnect, resign, or match conclusion */
            if (slot->pending_disconnect_idx >= 0) {
                int disc_idx = slot->pending_disconnect_idx;
                slot->pending_disconnect_idx = -1;
                slot->pending_resign_idx = -1;
                int win_idx = (disc_idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
                game_manager_conclude(srv, resp->game_id, "DISCONNECT", "DISCONNECT", win_idx, disc_idx, false);
            } else if (slot->pending_resign_idx >= 0) {
                int res_idx = slot->pending_resign_idx;
                slot->pending_resign_idx = -1;
                int win_idx = (res_idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
                game_manager_conclude(srv, resp->game_id, "RESIGN", "RESIGNATION", win_idx, res_idx, false);
            } else if (resp->status_code == STORAGE_OK && slot->game.status == GAME_STATUS_FINISHED) {
                if (slot->game.result == GAME_RESULT_X_WON) {
                    game_manager_conclude(srv, resp->game_id, "WIN", "FIVE_IN_A_ROW",
                                          slot->player_x_idx, slot->player_o_idx, false);
                } else if (slot->game.result == GAME_RESULT_O_WON) {
                    game_manager_conclude(srv, resp->game_id, "WIN", "FIVE_IN_A_ROW",
                                          slot->player_o_idx, slot->player_x_idx, false);
                } else if (slot->game.result == GAME_RESULT_DRAW) {
                    game_manager_conclude(srv, resp->game_id, "DRAW", "BOARD_FULL", -1, -1, true);
                }
            }

            server_free_db_response_mem(resp);
            continue;
        }

        /* Asynchronous game settlement completion */
        if (resp->type == DB_REQ_SETTLE_GAME) {
            game_slot_t *slot = server_find_game(srv, resp->game_id);
            if (!slot || !slot->active) {
                server_free_db_response_mem(resp);
                continue;
            }

            int px = slot->player_x_idx;
            int po = slot->player_o_idx;
            bool x_alive = server_client_alive(srv, px, slot->player_x_gen);
            bool o_alive = server_client_alive(srv, po, slot->player_o_gen);

            if (resp->status_code != STORAGE_OK) {
                slot->pending_settle = false;
                if (x_alive) {
                    server_send_err_ref(srv, px, resp->game_id, ERR_DATABASE, "Database error settling game");
                }
                if (o_alive) {
                    server_send_err_ref(srv, po, resp->game_id, ERR_DATABASE, "Database error settling game");
                }
                server_free_db_response_mem(resp);
                continue;
            }

            slot->settled = true;
            slot->pending_settle = false;
            slot->game.status = GAME_STATUS_FINISHED;

            game_log_conclude(resp->game_id, slot->pending_outcome, slot->pending_reason,
                              slot->pending_winner_uid, slot->pending_winner_name, slot->game.move_count);

            char go_payload[256];
            snprintf(go_payload, sizeof(go_payload), "GAME_OVER\t%u\t%s\t%s\t%s\n",
                     resp->game_id,
                     slot->pending_outcome[0] ? slot->pending_outcome : "UNKNOWN",
                     slot->pending_winner_name[0] ? slot->pending_winner_name : "NONE",
                     slot->pending_reason[0] ? slot->pending_reason : "UNKNOWN");

            if (x_alive) {
                server_send_payload_str(srv, px, go_payload);
                if (resp->px_id > 0) {
                    server_send_stats_update(srv, px, resp->px_id, resp->px_points,
                                             resp->px_wins, resp->px_draws, resp->px_losses);
                }
                if (resp->has_game_log) {
                    server_send_game_log_stream(srv, px, 0, &resp->log_summary,
                                                resp->log_moves, resp->log_move_count);
                }
                srv->clients[px].current_game_id = 0;
                srv->clients[px].state = STATE_IN_LOBBY;
            }
            if (o_alive) {
                server_send_payload_str(srv, po, go_payload);
                if (resp->po_id > 0) {
                    server_send_stats_update(srv, po, resp->po_id, resp->po_points,
                                             resp->po_wins, resp->po_draws, resp->po_losses);
                }
                if (resp->has_game_log) {
                    server_send_game_log_stream(srv, po, 0, &resp->log_summary,
                                                resp->log_moves, resp->log_move_count);
                }
                srv->clients[po].current_game_id = 0;
                srv->clients[po].state = STATE_IN_LOBBY;
            }

            slot->active = false;
            if (srv->active_games_count > 0) {
                srv->active_games_count--;
            }

            server_log_event(stdout, "DB", "settle game=%u outcome=%s reason=%s winner=%s",
                             resp->game_id, slot->pending_outcome, slot->pending_reason, slot->pending_winner_name);
            server_broadcast_online_list(srv);
            server_free_db_response_mem(resp);
            continue;
        }

        int idx = resp->client_idx;
        if (idx < 0 || idx >= SERVER_MAX_CLIENTS) {
            server_free_db_response_mem(resp);
            continue;
        }

        client_conn_t *c = &srv->clients[idx];

        /* Stale result check: verify slot active and generation matches */
        if (c->fd < 0 || c->state == STATE_DISCONNECTED) {
            printf("[*] Stale DB response discarded (client %d already disconnected)\n", idx);
            server_free_db_response_mem(resp);
            continue;
        }
        if (c->generation != resp->generation) {
            printf("[*] Stale DB response discarded (slot %d generation %u != resp generation %u)\n",
                   idx, c->generation, resp->generation);
            server_free_db_response_mem(resp);
            continue;
        }

        if (resp->type == DB_REQ_REGISTER) {
            if (resp->status_code == STORAGE_OK) {
                char extra[64];
                snprintf(extra, sizeof(extra), "%u\t%s", resp->user_id, resp->username);
                server_send_ok(srv, idx, resp->req_id, extra);
            } else if (resp->status_code == STORAGE_ERR_EXISTS) {
                server_send_err_ref(srv, idx, resp->req_id, ERR_USER_EXISTS, "Username already exists");
            } else {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Registration failed");
            }
        } else if (resp->type == DB_REQ_LOGIN) {
            if (resp->status_code == -4) {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error during login");
                server_free_db_response_mem(resp);
                continue;
            }

            auth_throttle_entry_t *th = server_get_or_create_throttle_entry(srv, resp->username);

            if (resp->status_code != 0) {
                /* Login failed: increment failure counter */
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
                server_free_db_response_mem(resp);
                continue;
            }

            /* Single active session check */
            bool already_logged_in = false;
            for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
                if (i != idx && srv->clients[i].fd >= 0 &&
                    (srv->clients[i].state == STATE_AUTHENTICATED ||
                     srv->clients[i].state == STATE_IN_LOBBY ||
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
                server_free_db_response_mem(resp);
                continue;
            }

            /* Login successful: reset throttling counters */
            th->failed_attempts = 0;
            th->lockout_until = 0;

            /* Update client session state */
            c->user_id = resp->user_id;
            snprintf(c->username, sizeof(c->username), "%s", resp->username);
            c->is_guest = false;
            c->state = STATE_IN_LOBBY;

            server_log_event(stdout, "PRESENCE", "login user=%s user_id=%u client=%d req=%u",
                             c->username, c->user_id, idx, resp->req_id);

            char extra[128];
            snprintf(extra, sizeof(extra), "%u\t%d\t%d\t%d\t%d",
                     resp->user_id, resp->points, resp->wins, resp->draws, resp->losses);
            server_send_ok(srv, idx, resp->req_id, extra);

            /* Broadcast updated online list to lobby */
            server_broadcast_online_list(srv);
        } else if (resp->type == DB_REQ_GET_LEADERBOARD) {
            if (resp->status_code == STORAGE_OK) {
                server_send_leaderboard_stream(srv, idx, resp->req_id, resp->lb_total,
                                               resp->lb_offset, resp->lb_entries, resp->lb_count);
            } else {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error reading leaderboard");
            }
        } else if (resp->type == DB_REQ_GET_GAME_LOG) {
            if (resp->status_code == STORAGE_OK && resp->has_game_log) {
                server_send_game_log_stream(srv, idx, resp->req_id, &resp->log_summary,
                                            resp->log_moves, resp->log_move_count);
            } else if (resp->status_code == STORAGE_ERR_NOTFOUND) {
                server_send_err_ref(srv, idx, resp->req_id, ERR_GAME_NOT_FOUND, "Game log not found");
            } else {
                server_send_err_ref(srv, idx, resp->req_id, ERR_DATABASE, "Database error reading game log");
            }
        }

        server_free_db_response_mem(resp);
    }
}

/* ------------------------------------------------------------------------- */
/* Server Lifecycle & Networking                                             */
/* ------------------------------------------------------------------------- */
int server_set_nonblocking(int fd) {
    if (fd < 0) return -1;
#if defined(_WIN32)
    u_long mode = 1;
    if (ioctlsocket((SOCKET)fd, FIONBIO, &mode) != 0) {
        return -1;
    }
#else
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags == -1) return -1;
    if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) == -1) return -1;
#endif
    return 0;
}

int server_init(server_t *srv, const char *host, int port, const char *db_path) {
    if (!srv) return -1;
    memset(srv, 0, sizeof(*srv));
    srv->listen_fd = -1;
    srv->db_pipe[0] = -1;
    srv->db_pipe[1] = -1;
    srv->running = false;
    srv->port = (port > 0) ? port : DEFAULT_SERVER_PORT;

    const char *bind_host = (host && *host) ? host : DEFAULT_SERVER_HOST;
    snprintf(srv->host, sizeof(srv->host), "%s", bind_host);

    const char *actual_db = (db_path && *db_path) ? db_path : getenv("CARO_DB_PATH");
    if (!actual_db || !*actual_db) actual_db = "caro.db";
    snprintf(srv->db_path, sizeof(srv->db_path), "%s", actual_db);

    for (size_t i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        srv->clients[i].fd = -1;
        srv->clients[i].state = STATE_DISCONNECTED;
        srv->clients[i].generation = 1;
        srv->clients[i].pending_game_slot = -1;
        srv->clients[i].pending_invite_id = 0;
    }

    /* Milestone 4: Initialize challenge invites and games */
    srv->next_invite_id = 1;
    srv->invite_timeout_sec = DEFAULT_INVITE_TIMEOUT_SEC;
    srv->invite_timeout_ms = (int64_t)DEFAULT_INVITE_TIMEOUT_SEC * 1000;
    const char *env_to = getenv("CARO_INVITE_TIMEOUT");
    if (env_to && *env_to) {
        double val = atof(env_to);
        if (val > 0.0) {
            srv->invite_timeout_sec = (val < 1.0) ? 1 : (int)val;
            srv->invite_timeout_ms = (int64_t)(val * 1000.0);
            if (srv->invite_timeout_ms <= 1000 && srv->invite_timeout_ms > 200) {
                srv->invite_timeout_ms -= 100;
            }
        }
    }
    memset(srv->invites, 0, sizeof(srv->invites));
    memset(srv->games, 0, sizeof(srv->games));
    srv->active_games_count = 0;
    srv->next_game_id = 1;

    /* Diagnostics configuration (T5N1) */
    srv->diag_interval_sec = 10;
    const char *env_diag = getenv("CARO_DIAG_INTERVAL");
    if (env_diag && *env_diag) {
        int val = atoi(env_diag);
        if (val >= 0) {
            srv->diag_interval_sec = val;
        }
    }
    srv->last_diag_ms = current_time_ms();
    srv->diag_requested = 0;

#if defined(_WIN32)
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        fprintf(stderr, "[-] WSAStartup failed\n");
        return -1;
    }
#else
    signal(SIGPIPE, SIG_IGN);
#endif

    /* Synchronously initialize SQLite storage & recover crashed games */
    if (storage_init(srv->db_path) != STORAGE_OK) {
        fprintf(stderr, "[-] Failed to initialize database: %s\n", srv->db_path);
        return -1;
    }
    storage_recover_crashed_games();

    /* Create DB worker self-pipe */
    if (caro_pipe_create(srv->db_pipe) != 0) {
        fprintf(stderr, "[-] Failed to create DB self-pipe\n");
        storage_close();
        return -1;
    }

    /* Initialize DB worker synchronization */
    pthread_mutex_init(&srv->db_queue_mutex, NULL);
    pthread_cond_init(&srv->db_queue_cond, NULL);
    srv->db_worker_shutdown = false;
    srv->db_req_head = srv->db_req_tail = srv->db_req_count = 0;
    srv->db_resp_head = srv->db_resp_tail = srv->db_resp_count = 0;

    if (pthread_create(&srv->db_worker_thread, NULL, db_worker_thread_func, srv) != 0) {
        fprintf(stderr, "[-] Failed to create DB worker thread\n");
        pthread_mutex_destroy(&srv->db_queue_mutex);
        pthread_cond_destroy(&srv->db_queue_cond);
        caro_pipe_close(srv->db_pipe);
        storage_close();
        return -1;
    }
    srv->db_worker_started = true;

    /* Create TCP listener socket */
    int listen_fd = (int)socket(AF_INET, SOCK_STREAM, 0);
    if (listen_fd < 0) {
        perror("[-] socket creation failed");
        server_cleanup(srv);
        return -1;
    }

    int opt = 1;
#if defined(_WIN32)
    setsockopt((SOCKET)listen_fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&opt, sizeof(opt));
#else
    setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

    if (server_set_nonblocking(listen_fd) < 0) {
        perror("[-] Failed to set listen socket non-blocking");
        socket_close(listen_fd);
        server_cleanup(srv);
        return -1;
    }

    struct sockaddr_in srv_addr;
    memset(&srv_addr, 0, sizeof(srv_addr));
    srv_addr.sin_family = AF_INET;
    srv_addr.sin_port = htons((uint16_t)srv->port);
    if (inet_pton(AF_INET, srv->host, &srv_addr.sin_addr) <= 0) {
        srv_addr.sin_addr.s_addr = INADDR_ANY;
    }

    if (bind(listen_fd, (struct sockaddr *)&srv_addr, sizeof(srv_addr)) < 0) {
        perror("[-] bind failed");
        socket_close(listen_fd);
        server_cleanup(srv);
        return -1;
    }

    if (listen(listen_fd, SERVER_LISTEN_BACKLOG) < 0) {
        perror("[-] listen failed");
        socket_close(listen_fd);
        server_cleanup(srv);
        return -1;
    }

    srv->listen_fd = listen_fd;
    srv->running = true;

    server_log_event(stdout, "INIT", "host=%s port=%d listen_fd=%d db=%s diag_interval=%ds",
                     srv->host, srv->port, srv->listen_fd, srv->db_path, srv->diag_interval_sec);
    server_log_diagnostics(srv, "startup");
    return 0;
}

void server_stop(server_t *srv) {
    if (srv) {
        srv->running = false;
    }
}

int server_broadcast_online_list(server_t *srv) {
    if (!srv) return -1;

    char payload[PROTO_MAX_PAYLOAD_SIZE];
    int count = 0;
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0) {
            count++;
        }
    }

    int offset = snprintf(payload, sizeof(payload), "ONLINE_LIST\t0\t%d", count);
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

    /* Push presence list to clients active in lobby, authenticated, or in invite */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0 &&
            (srv->clients[i].state == STATE_AUTHENTICATED ||
             srv->clients[i].state == STATE_IN_LOBBY ||
             srv->clients[i].state == STATE_IN_INVITE)) {
            server_queue_send(srv, i, frame_buf, frame_len);
        }
    }

    return 0;
}

/* ========================================================================= */
/* Structured Per-Game Logging Routines (F20)                               */
/* ========================================================================= */

int game_log_init(uint32_t game_id, const char *pX_name, uint32_t pX_id,
                  const char *pO_name, uint32_t pO_id) {
    caro_mkdir("logs");
    char path[128];
    snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
    FILE *f = fopen(path, "w");
    if (!f) return -1;

    time_t now = time(NULL);
    char ts[64];
    struct tm tm_buf;
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    fprintf(f, "============================================================\n");
    fprintf(f, "CARO (GOMOKU 15x15) MATCH LOG\n");
    fprintf(f, "============================================================\n");
    fprintf(f, "Match ID   : %u\n", game_id);
    fprintf(f, "Start Time : %s\n", ts);
    fprintf(f, "Player X   : %s (ID: %u)\n", pX_name ? pX_name : "Unknown", pX_id);
    fprintf(f, "Player O   : %s (ID: %u)\n", pO_name ? pO_name : "Unknown", pO_id);
    fprintf(f, "------------------------------------------------------------\n");
    fprintf(f, "Seq   Timestamp            Player  Username         Coords\n");
    fprintf(f, "------------------------------------------------------------\n");
    fflush(f);
    fclose(f);
    return 0;
}

int game_log_move(uint32_t game_id, uint32_t seq, const char *stone,
                  uint32_t user_id, const char *username, int row, int col) {
    (void)user_id;
    char path[128];
    snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
    FILE *f = fopen(path, "a");
    if (!f) return -1;

    time_t now = time(NULL);
    char ts[64];
    struct tm tm_buf;
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    fprintf(f, "%03u   %s  %-6s  %-16s (%2d, %2d)\n",
            seq, ts, stone ? stone : "?", username ? username : "Anon", row, col);
    fflush(f);
    fclose(f);
    return 0;
}

int game_log_conclude(uint32_t game_id, const char *outcome, const char *reason,
                      uint32_t winner_id, const char *winner_name, uint32_t total_moves) {
    char path[128];
    snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
    FILE *f = fopen(path, "a");
    if (!f) return -1;

    time_t now = time(NULL);
    char ts[64];
    struct tm tm_buf;
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm_buf);

    fprintf(f, "------------------------------------------------------------\n");
    fprintf(f, "MATCH CONCLUSION\n");
    fprintf(f, "------------------------------------------------------------\n");
    fprintf(f, "End Time   : %s\n", ts);
    fprintf(f, "Outcome    : %s\n", outcome ? outcome : "UNKNOWN");
    fprintf(f, "Reason     : %s\n", reason ? reason : "UNKNOWN");
    if (winner_id > 0) {
        fprintf(f, "Winner     : %s (ID: %u)\n", winner_name ? winner_name : "Unknown", winner_id);
    } else {
        fprintf(f, "Winner     : None (Draw)\n");
    }
    fprintf(f, "Total Moves: %u\n", total_moves);
    fprintf(f, "============================================================\n");
    fflush(f);
    fclose(f);
    return 0;
}

/* ========================================================================= */
/* Active Match Management & Rules Integration (F16-F20)                     */
/* ========================================================================= */

game_slot_t *server_find_game(server_t *srv, uint32_t game_id) {
    if (!srv || game_id == 0) return NULL;
    for (size_t i = 0; i < CARO_MAX_GAMES; ++i) {
        if (srv->games[i].active && srv->games[i].game.game_id == game_id) {
            return &srv->games[i];
        }
    }
    return NULL;
}

int server_find_free_game_slot(server_t *srv) {
    if (!srv) return -1;
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        if (!srv->games[i].active) return i;
    }
    return -1;
}

int game_manager_conclude(server_t *srv, uint32_t game_id, const char *outcome,
                          const char *reason, int winner_idx, int loser_idx, bool is_draw) {
    if (!srv || game_id == 0) return -1;

    game_slot_t *slot = NULL;
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        if (srv->games[i].active && srv->games[i].game.game_id == game_id) {
            slot = &srv->games[i];
            break;
        }
    }
    if (!slot) return -1;

    /* 1. Idempotency guard: ensure conclusion executes exactly once per match */
    if (slot->settled || slot->pending_settle) {
        printf("[*] Game %u already settled or pending commit (idempotent no-op)\n", game_id);
        return 0;
    }

    /* 2. Resolve winner and loser IDs and names */
    uint32_t winner_uid = 0;
    uint32_t loser_uid = 0;
    const char *winner_name = "NONE";

    if (!is_draw) {
        if (winner_idx == slot->player_x_idx) {
            winner_uid = slot->game.player_x_id;
            winner_name = slot->game.player_x_name;
        } else if (winner_idx == slot->player_o_idx) {
            winner_uid = slot->game.player_o_id;
            winner_name = slot->game.player_o_name;
        } else if (winner_idx >= 0 && winner_idx < SERVER_MAX_CLIENTS) {
            winner_uid = srv->clients[winner_idx].user_id;
            winner_name = srv->clients[winner_idx].username;
        }

        if (loser_idx == slot->player_x_idx) {
            loser_uid = slot->game.player_x_id;
        } else if (loser_idx == slot->player_o_idx) {
            loser_uid = slot->game.player_o_id;
        } else if (winner_uid == slot->game.player_x_id) {
            loser_uid = slot->game.player_o_id;
        } else {
            loser_uid = slot->game.player_x_id;
        }
    }

    /* Authenticated DB-backed match: defer GAME_OVER & LOBBY until DB COMMIT */
    if (slot->game.player_x_id > 0 && slot->game.player_o_id > 0) {
        slot->pending_settle = true;
        slot->pending_winner_uid = winner_uid;
        snprintf(slot->pending_outcome, sizeof(slot->pending_outcome), "%s", outcome ? outcome : "UNKNOWN");
        snprintf(slot->pending_reason, sizeof(slot->pending_reason), "%s", reason ? reason : "UNKNOWN");
        snprintf(slot->pending_winner_name, sizeof(slot->pending_winner_name), "%s",
                 winner_name ? winner_name : "NONE");

        db_request_t req;
        memset(&req, 0, sizeof(req));
        req.req_id = game_id;
        req.type = DB_REQ_SETTLE_GAME;
        req.client_idx = (winner_idx >= 0) ? winner_idx : -1;
        req.generation = (winner_idx >= 0 && winner_idx < SERVER_MAX_CLIENTS) ? srv->clients[winner_idx].generation : 0;
        req.game_id = game_id;
        req.player_x_id = slot->game.player_x_id;
        req.player_o_id = slot->game.player_o_id;
        req.winner_id = is_draw ? 0 : winner_uid;
        req.loser_id = is_draw ? 0 : loser_uid;
        req.is_draw = is_draw;
        snprintf(req.outcome, sizeof(req.outcome), "%s", outcome ? outcome : "");
        snprintf(req.reason, sizeof(req.reason), "%s", reason ? reason : "");

        if (server_queue_db_request(srv, &req) != 0) {
            slot->pending_settle = false;
            return -1;
        }
        return 0;
    }

    /* Guest/in-memory match fallback (no DB row) */
    slot->settled = true;
    slot->game.status = GAME_STATUS_FINISHED;
    game_log_conclude(game_id, outcome, reason, winner_uid, winner_name, slot->game.move_count);

    char go_payload[256];
    snprintf(go_payload, sizeof(go_payload), "GAME_OVER\t%u\t%s\t%s\t%s\n",
             game_id, outcome ? outcome : "UNKNOWN", winner_name, reason ? reason : "UNKNOWN");

    int px = slot->player_x_idx;
    if (server_client_alive(srv, px, slot->player_x_gen)) {
        server_send_payload_str(srv, px, go_payload);
        srv->clients[px].current_game_id = 0;
        srv->clients[px].state = STATE_IN_LOBBY;
    }

    int po = slot->player_o_idx;
    if (server_client_alive(srv, po, slot->player_o_gen)) {
        server_send_payload_str(srv, po, go_payload);
        srv->clients[po].current_game_id = 0;
        srv->clients[po].state = STATE_IN_LOBBY;
    }

    slot->active = false;
    if (srv->active_games_count > 0) {
        srv->active_games_count--;
    }

    printf("[GAME] Match concluded: game_id=%u | outcome=%s reason=%s winner=%s\n",
           game_id, outcome ? outcome : "", reason ? reason : "", winner_name);

    server_broadcast_online_list(srv);
    return 0;
}

void game_manager_handle_disconnect(server_t *srv, int disconnected_idx) {
    if (!srv || disconnected_idx < 0 || disconnected_idx >= SERVER_MAX_CLIENTS) return;
    client_conn_t *c = &srv->clients[disconnected_idx];
    if (c->current_game_id == 0) return;

    uint32_t gid = c->current_game_id;
    game_slot_t *slot = NULL;
    for (int i = 0; i < CARO_MAX_GAMES; ++i) {
        if (srv->games[i].active && srv->games[i].game.game_id == gid) {
            slot = &srv->games[i];
            break;
        }
    }
    if (!slot || slot->settled || slot->pending_settle) return;

    /* If a move DB write is currently in flight, defer disconnect settlement until it completes */
    if (slot->pending_move) {
        slot->pending_disconnect_idx = disconnected_idx;
        printf("[GAME] Disconnect in game %u while move pending DB commit; deferring forfeit\n", gid);
        return;
    }

    int winner_idx = -1;
    int loser_idx = disconnected_idx;
    if (disconnected_idx == slot->player_x_idx) {
        winner_idx = slot->player_o_idx;
    } else if (disconnected_idx == slot->player_o_idx) {
        winner_idx = slot->player_x_idx;
    } else {
        return;
    }

    printf("[GAME] Disconnect forfeit in game %u: slot %d left -> slot %d wins\n",
           gid, disconnected_idx, winner_idx);

    game_manager_conclude(srv, gid, "DISCONNECT", "DISCONNECT", winner_idx, loser_idx, false);
}

int game_manager_start(server_t *srv, int challenger_idx, int target_idx) {
    if (!srv || challenger_idx < 0 || target_idx < 0 ||
        challenger_idx >= SERVER_MAX_CLIENTS || target_idx >= SERVER_MAX_CLIENTS) {
        return -1;
    }
    int slot_idx = server_find_free_game_slot(srv);
    if (slot_idx < 0) {
        fprintf(stderr, "[-] No free game slots available (max %d)\n", CARO_MAX_GAMES);
        server_send_err_ref(srv, challenger_idx, 0, ERR_INTERNAL_SERVER, "Server game capacity reached");
        server_send_err_ref(srv, target_idx, 0, ERR_INTERNAL_SERVER, "Server game capacity reached");
        srv->clients[challenger_idx].state = STATE_IN_LOBBY;
        srv->clients[target_idx].state = STATE_IN_LOBBY;
        return -1;
    }

    client_conn_t *cX = &srv->clients[challenger_idx];
    client_conn_t *cO = &srv->clients[target_idx];

    /* Authenticated DB-backed match: create game asynchronously on DB worker before GAME_START */
    if (cX->user_id > 0 && cO->user_id > 0 && cX->user_id != cO->user_id) {
        game_slot_t *slot = &srv->games[slot_idx];
        memset(slot, 0, sizeof(*slot));
        slot->active = true;
        slot->pending_create = true;
        slot->pending_disconnect_idx = -1;
        slot->pending_resign_idx = -1;
        slot->player_x_idx = challenger_idx;
        slot->player_o_idx = target_idx;
        slot->player_x_gen = cX->generation;
        slot->player_o_gen = cO->generation;
        slot->draw_offered_by = CELL_EMPTY;
        slot->start_time = time(NULL);

        cX->state = STATE_IN_GAME;
        cX->current_game_id = 0;
        cX->pending_game_slot = slot_idx;
        cX->pending_invite_id = 0;

        cO->state = STATE_IN_GAME;
        cO->current_game_id = 0;
        cO->pending_game_slot = slot_idx;
        cO->pending_invite_id = 0;

        srv->active_games_count++;

        db_request_t req;
        memset(&req, 0, sizeof(req));
        req.type = DB_REQ_CREATE_GAME;
        req.client_idx = challenger_idx;
        req.generation = cX->generation;
        req.game_slot_idx = slot_idx;
        req.player_x_id = cX->user_id;
        req.player_o_id = cO->user_id;
        req.player_x_idx = challenger_idx;
        req.player_x_gen = cX->generation;
        req.player_o_idx = target_idx;
        req.player_o_gen = cO->generation;

        if (server_queue_db_request(srv, &req) != 0) {
            slot->active = false;
            slot->pending_create = false;
            if (srv->active_games_count > 0) srv->active_games_count--;
            cX->state = STATE_IN_LOBBY;
            cX->pending_game_slot = -1;
            cO->state = STATE_IN_LOBBY;
            cO->pending_game_slot = -1;
            return -1;
        }
        return 0;
    }

    /* Guest/in-memory match fallback */
    uint32_t gid = srv->next_game_id++;
    if (gid == 0) gid = srv->next_game_id++;

    game_slot_t *slot = &srv->games[slot_idx];
    memset(slot, 0, sizeof(*slot));
    game_init(&slot->game, gid, cX->fd, cO->fd, cX->user_id, cO->user_id);

    slot->active = true;
    slot->settled = false;
    slot->pending_disconnect_idx = -1;
    slot->pending_resign_idx = -1;
    slot->player_x_idx = challenger_idx;
    slot->player_o_idx = target_idx;
    slot->player_x_gen = cX->generation;
    slot->player_o_gen = cO->generation;
    slot->draw_offered_by = CELL_EMPTY;
    slot->start_time = time(NULL);
    strncpy(slot->game.player_x_name, cX->username, sizeof(slot->game.player_x_name) - 1);
    slot->game.player_x_name[sizeof(slot->game.player_x_name) - 1] = '\0';
    strncpy(slot->game.player_o_name, cO->username, sizeof(slot->game.player_o_name) - 1);
    slot->game.player_o_name[sizeof(slot->game.player_o_name) - 1] = '\0';

    cX->state = STATE_IN_GAME;
    cX->current_game_id = gid;
    cX->pending_game_slot = -1;
    cX->pending_invite_id = 0;

    cO->state = STATE_IN_GAME;
    cO->current_game_id = gid;
    cO->pending_game_slot = -1;
    cO->pending_invite_id = 0;

    srv->active_games_count++;

    char start_payload[PROTO_MAX_PAYLOAD_SIZE];
    snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tX\t%s\n", gid, cO->username);
    server_send_payload_str(srv, challenger_idx, start_payload);
    snprintf(start_payload, sizeof(start_payload), "GAME_START\t%u\tO\t%s\n", gid, cX->username);
    server_send_payload_str(srv, target_idx, start_payload);

    game_log_init(gid, cX->username, cX->user_id, cO->username, cO->user_id);

    printf("[GAME] Match started: game_id=%u | P1 '%s' (X, slot %d) vs P2 '%s' (O, slot %d)\n",
           gid, cX->username, challenger_idx, cO->username, target_idx);

    server_broadcast_online_list(srv);
    return 0;
}

int game_manager_handle_move(server_t *srv, int idx, uint32_t game_id, uint32_t seq, int row, int col) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];

    /* Step 1: Session state validation */
    if (c->state != STATE_IN_GAME || c->current_game_id != game_id || game_id == 0) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Not currently in this game");
    }

    game_slot_t *slot = server_find_game(srv, game_id);
    if (!slot || !slot->active || slot->pending_create || slot->settled ||
        slot->pending_settle || slot->game.status != GAME_STATUS_IN_PROGRESS) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Game not found or finished");
    }

    if (slot->pending_move) {
        return server_send_err_ref(srv, idx, game_id, ERR_DATABASE, "Previous move pending DB commit");
    }

    /* Step 2: Game membership check */
    bool is_x = (slot->player_x_idx == idx && slot->player_x_gen == c->generation);
    bool is_o = (slot->player_o_idx == idx && slot->player_o_gen == c->generation);
    if (!is_x && !is_o) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_IN_GAME, "Player not assigned to this match");
    }

    /* Step 3: Turn validation */
    caro_cell_t mover_stone = is_x ? CELL_X : CELL_O;
    if (slot->game.current_turn != mover_stone) {
        return server_send_err_ref(srv, idx, game_id, ERR_NOT_YOUR_TURN, "Not your turn");
    }

    /* Step 4: Sequence validation */
    if (seq != slot->game.expected_seq) {
        return server_send_err_ref(srv, idx, game_id, ERR_SEQ_MISMATCH, "Sequence number mismatch");
    }

    /* Step 5: Coordinate bounds validation [0..14] */
    if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Coordinates out of bounds");
    }

    /* Step 6: Empty cell validation */
    if (slot->game.board[row][col] != CELL_EMPTY) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Cell is already occupied");
    }

    /* Authenticated DB-backed match: persist move asynchronously BEFORE mutating board/turn/ACK */
    if (c->user_id > 0) {
        slot->pending_move = true;
        slot->pending_move_seq = seq;
        slot->pending_move_row = row;
        slot->pending_move_col = col;
        slot->pending_move_idx = idx;
        slot->pending_move_gen = c->generation;
        slot->pending_move_stone = mover_stone;

        db_request_t req;
        memset(&req, 0, sizeof(req));
        req.req_id = game_id;
        req.client_idx = idx;
        req.generation = c->generation;
        req.type = DB_REQ_RECORD_MOVE;
        req.game_id = game_id;
        req.seq = seq;
        req.move_user_id = c->user_id;
        snprintf(req.stone, sizeof(req.stone), "%s", is_x ? "X" : "O");
        req.row = row;
        req.col = col;

        if (server_queue_db_request(srv, &req) != 0) {
            slot->pending_move = false;
            return -1;
        }
        return 0;
    }

    /* Guest/in-memory match fallback */
    if (!game_make_move(&slot->game, mover_stone, row, col)) {
        return server_send_err_ref(srv, idx, game_id, ERR_INVALID_MOVE, "Illegal move");
    }

    char payload[PROTO_MAX_PAYLOAD_SIZE];
    snprintf(payload, sizeof(payload), "MOVE_ACK\t%u\t%u\t%d\t%d\n", game_id, seq, row, col);
    server_send_payload_str(srv, idx, payload);

    int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
    uint32_t opp_gen = is_x ? slot->player_o_gen : slot->player_x_gen;
    if (server_client_alive(srv, opp_idx, opp_gen)) {
        snprintf(payload, sizeof(payload), "MOVE_BROADCAST\t%u\t%u\t%d\t%d\n", game_id, seq, row, col);
        server_send_payload_str(srv, opp_idx, payload);
    }

    game_log_move(game_id, seq, is_x ? "X" : "O", c->user_id, c->username, row, col);

    if (slot->game.status == GAME_STATUS_FINISHED) {
        if (slot->game.result == GAME_RESULT_X_WON) {
            game_manager_conclude(srv, game_id, "WIN", "FIVE_IN_A_ROW", slot->player_x_idx, slot->player_o_idx, false);
        } else if (slot->game.result == GAME_RESULT_O_WON) {
            game_manager_conclude(srv, game_id, "WIN", "FIVE_IN_A_ROW", slot->player_o_idx, slot->player_x_idx, false);
        } else if (slot->game.result == GAME_RESULT_DRAW) {
            game_manager_conclude(srv, game_id, "DRAW", "BOARD_FULL", -1, -1, true);
        }
    }

    return 0;
}

/* ========================================================================= */
/* Challenge & Invitation Flow (F15)                                         */
/* ========================================================================= */

int challenge_create(server_t *srv, int challenger_idx, const char *target_name, uint32_t req_id) {
    if (!srv || challenger_idx < 0 || challenger_idx >= SERVER_MAX_CLIENTS || !target_name) {
        return -1;
    }
    client_conn_t *c_src = &srv->clients[challenger_idx];

    /* 1. Challenger must be in LOBBY */
    if (c_src->state == STATE_IN_GAME || c_src->state == STATE_IN_INVITE) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "You are currently busy or in a match");
    }
    if (c_src->state != STATE_IN_LOBBY) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_UNAUTHORIZED, "Login required to challenge");
    }

    /* 2. Locate target user */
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

    /* 3. Cannot challenge self */
    if (target_idx == challenger_idx) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_INVALID_PARAM, "Cannot challenge yourself");
    }

    /* 4. Target must be in LOBBY */
    client_conn_t *c_tgt = &srv->clients[target_idx];
    if (c_tgt->state != STATE_IN_LOBBY) {
        return server_send_err_ref(srv, challenger_idx, req_id, ERR_USER_BUSY, "Target user is currently busy or in a match");
    }

    /* 5. Find free invite slot */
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

    /* 6. Allocate invite and lock both participants */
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
    inv->created_at = time(NULL);
    inv->expires_at = inv->created_at + (srv->invite_timeout_sec > 0 ? srv->invite_timeout_sec : DEFAULT_INVITE_TIMEOUT_SEC);
    inv->expires_at_ms = current_time_ms() + (srv->invite_timeout_ms > 0 ? srv->invite_timeout_ms : (DEFAULT_INVITE_TIMEOUT_SEC * 1000));

    c_src->state = STATE_IN_INVITE;
    c_src->pending_invite_id = inv_id;
    c_tgt->state = STATE_IN_INVITE;
    c_tgt->pending_invite_id = inv_id;

    /* 7. Send OK to challenger */
    server_send_ok(srv, challenger_idx, req_id, NULL);

    /* 8. Send CHALLENGE_REQ to target */
    char req_payload[PROTO_MAX_PAYLOAD_SIZE];
    int written = snprintf(req_payload, sizeof(req_payload), "CHALLENGE_REQ\t%u\t%u\t%s\n",
                           inv_id, c_src->user_id, c_src->username);
    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    if (protocol_pack_frame(req_payload, (size_t)written, frame_buf, sizeof(frame_buf), &frame_len) == PROTO_OK) {
        server_queue_send(srv, target_idx, frame_buf, frame_len);
    }

    printf("[CHALLENGE] Created invite %u: '%s' (slot %d) -> '%s' (slot %d)\n",
           inv_id, c_src->username, challenger_idx, c_tgt->username, target_idx);

    server_broadcast_online_list(srv);
    return 0;
}

int challenge_respond(server_t *srv, int responder_idx, uint32_t invite_id, bool accept) {
    if (!srv || responder_idx < 0 || responder_idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c_resp = &srv->clients[responder_idx];

    /* 1. Find active invite */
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

    /* 2. Validate responder identity (Invalid Responder check TC-T2-06) */
    if (inv->target_idx != responder_idx || inv->target_gen != c_resp->generation) {
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_INVITE_INVALID, "You are not the recipient of this invitation");
    }

    int c_idx = inv->challenger_idx;
    uint32_t c_gen = inv->challenger_gen;

    /* 3. Handle Decline */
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

    /* 4. Handle Accept: Check challenger still connected */
    if (srv->clients[c_idx].fd < 0 || srv->clients[c_idx].generation != c_gen) {
        inv->active = false;
        c_resp->state = STATE_IN_LOBBY;
        c_resp->pending_invite_id = 0;
        server_broadcast_online_list(srv);
        return server_send_err_ref(srv, responder_idx, invite_id, ERR_USER_NOT_FOUND, "Challenger disconnected");
    }

    /* Deactivate invite & unlock participants */
    inv->active = false;
    c_resp->pending_invite_id = 0;
    srv->clients[c_idx].pending_invite_id = 0;

    /* 5. Start match via game_manager_start */
    return game_manager_start(srv, c_idx, responder_idx);
}

void challenge_check_timeouts(server_t *srv) {
    if (!srv) return;
    int64_t now_ms = current_time_ms();

    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) continue;

        if (now_ms >= srv->invites[i].expires_at_ms) {
            challenge_invite_t *inv = &srv->invites[i];
            int c_idx = inv->challenger_idx;
            int t_idx = inv->target_idx;

            printf("[CHALLENGE] Invite %u expired (timeout %ds)\n",
                   inv->invite_id, srv->invite_timeout_sec);

            /* Unlock challenger and send ERR 302 */
            if (srv->clients[c_idx].fd >= 0 && srv->clients[c_idx].generation == inv->challenger_gen) {
                srv->clients[c_idx].state = STATE_IN_LOBBY;
                srv->clients[c_idx].pending_invite_id = 0;
                server_send_err_ref(srv, c_idx, inv->req_id, ERR_INVITE_EXPIRED, "Challenge invitation expired (30s timeout)");
            }

            /* Unlock target */
            if (srv->clients[t_idx].fd >= 0 && srv->clients[t_idx].generation == inv->target_gen) {
                srv->clients[t_idx].state = STATE_IN_LOBBY;
                srv->clients[t_idx].pending_invite_id = 0;
            }

            inv->active = false;
            inv->invite_id = 0;
            server_broadcast_online_list(srv);
        }
    }
}

void challenge_handle_disconnect(server_t *srv, int client_idx) {
    if (!srv || client_idx < 0 || client_idx >= SERVER_MAX_CLIENTS) return;

    for (int i = 0; i < SERVER_MAX_INVITES; ++i) {
        if (!srv->invites[i].active) continue;

        /* If disconnected client was challenger */
        if (srv->invites[i].challenger_idx == client_idx &&
            srv->invites[i].challenger_gen == srv->clients[client_idx].generation) {
            int t_idx = srv->invites[i].target_idx;
            if (srv->clients[t_idx].fd >= 0 && srv->clients[t_idx].generation == srv->invites[i].target_gen) {
                srv->clients[t_idx].state = STATE_IN_LOBBY;
                srv->clients[t_idx].pending_invite_id = 0;
                printf("[CHALLENGE] Target slot %d unlocked due to challenger disconnect\n", t_idx);
            }
            srv->invites[i].active = false;
        }
        /* If disconnected client was target */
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

void server_disconnect_client(server_t *srv, int idx, const char *reason) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return;

    int old_fd = c->fd;
    uint32_t old_gen = c->generation;
    uint32_t gid = c->current_game_id;

    server_log_event(stdout, "DISCONNECT", "client=%d fd=%d gen=%u addr=%s:%u game=%u reason=%s",
                     idx, old_fd, old_gen, c->ip_str, c->port, gid,
                     reason ? reason : "Unknown reason");

    /* Close socket and mark disconnected early to prevent re-entrant broadcasts/sends */
    socket_close(old_fd);
    c->fd = -1;
    c->state = STATE_DISCONNECTED;
    c->rx_len = 0;
    c->tx_len = 0;
    c->tx_offset = 0;
    if (srv->active_clients_count > 0) {
        srv->active_clients_count--;
    }

    /* Handle challenge disconnect cleanup (F15) */
    challenge_handle_disconnect(srv, idx);

    /* If client was in an active game, forfeit cleanly and notify opponent via GAME_OVER (F19) */
    if (gid > 0) {
        game_manager_handle_disconnect(srv, idx);
        c->current_game_id = 0;
    }

    c->generation++; /* Monotonically increment generation counter to discard stale results */
    c->last_active_ts = 0;
    c->user_id = 0;
    c->username[0] = '\0';
    c->is_guest = false;
    c->current_game_id = 0;
    c->pending_game_slot = -1;
    c->pending_invite_id = 0;
    memset(c->rx_buf, 0, sizeof(c->rx_buf));
    memset(c->tx_buf, 0, sizeof(c->tx_buf));

    /* Broadcast updated presence list to lobby */
    server_broadcast_online_list(srv);
}

void server_cleanup(server_t *srv) {
    if (!srv) return;

    server_log_diagnostics(srv, "shutdown");

    /* 1. Disconnect all clients */
    for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
        if (srv->clients[i].fd >= 0) {
            server_disconnect_client(srv, i, "Server shutting down");
        }
    }

    /* 2. Close TCP listener */
    if (srv->listen_fd >= 0) {
        socket_close(srv->listen_fd);
        srv->listen_fd = -1;
    }

    /* 3. Stop DB worker thread cleanly */
    if (srv->db_worker_started) {
        pthread_mutex_lock(&srv->db_queue_mutex);
        srv->db_worker_shutdown = true;
        pthread_cond_broadcast(&srv->db_queue_cond);
        pthread_mutex_unlock(&srv->db_queue_mutex);

        pthread_join(srv->db_worker_thread, NULL);
        srv->db_worker_started = false;
    }

    /* 4. Close self-pipe */
    caro_pipe_close(srv->db_pipe);

    /* 4b. Free any unread heap-allocated query results in db_resp_queue */
    while (srv->db_resp_count > 0) {
        server_free_db_response_mem(&srv->db_resp_queue[srv->db_resp_head]);
        srv->db_resp_head = (srv->db_resp_head + 1) % DB_QUEUE_CAPACITY;
        srv->db_resp_count--;
    }

    /* 5. Destroy mutex and condition variable */
    pthread_mutex_destroy(&srv->db_queue_mutex);
    pthread_cond_destroy(&srv->db_queue_cond);

    /* 6. Close SQLite storage (worker thread joined, serialized) */
    storage_close();

    srv->running = false;
    srv->active_clients_count = 0;

    server_log_diagnostics(srv, "cleanup_done");

#if defined(_WIN32)
    WSACleanup();
#endif
    server_log_event(stdout, "SHUTDOWN", "Server cleanup completed");
}

int server_queue_send(server_t *srv, int idx, const uint8_t *data, size_t len) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !data || len == 0) {
        return -1;
    }
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    /* If all queued bytes were already sent, reset offset and length */
    if (c->tx_offset >= c->tx_len) {
        c->tx_len = 0;
        c->tx_offset = 0;
    }

    /* If space is tight and dead space exists before tx_offset, compact */
    if (c->tx_len + len > sizeof(c->tx_buf) && c->tx_offset > 0) {
        memmove(c->tx_buf, c->tx_buf + c->tx_offset, c->tx_len - c->tx_offset);
        c->tx_len -= c->tx_offset;
        c->tx_offset = 0;
    }

    if (c->tx_len + len > sizeof(c->tx_buf)) {
        srv->diag_tx_overflow_drops++;
        server_log_event(stderr, "TX_OVERFLOW", "client=%d queued=%zu add=%zu cap=%zu",
                         idx, c->tx_len, len, sizeof(c->tx_buf));
        server_disconnect_client(srv, idx, "TX buffer overflow");
        return -1;
    }

    memcpy(c->tx_buf + c->tx_len, data, len);
    c->tx_len += len;
    return 0;
}

int server_send_err(server_t *srv, int idx, int err_code, const char *reason) {
    return server_send_err_ref(srv, idx, 0, err_code, reason);
}

int server_send_err_ref(server_t *srv, int idx, uint32_t ref_id, int err_code, const char *reason) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;

    const char *msg = reason ? reason : protocol_err_str(err_code);
    char err_payload[PROTO_MAX_PAYLOAD_SIZE];
    int written;
    if (ref_id > 0) {
        written = snprintf(err_payload, sizeof(err_payload), "ERR\t%u\t%d\t%s\n", ref_id, err_code, msg);
    } else {
        written = snprintf(err_payload, sizeof(err_payload), "ERR\t%d\t%s\n", err_code, msg);
    }
    if (written < 0 || (size_t)written >= sizeof(err_payload)) return -1;

    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    int pack_res = protocol_pack_frame(err_payload, (size_t)written,
                                       frame_buf, sizeof(frame_buf), &frame_len);
    if (pack_res != PROTO_OK) {
        return -1;
    }

    return server_queue_send(srv, idx, frame_buf, frame_len);
}

int server_send_ok(server_t *srv, int idx, uint32_t req_id, const char *extra_data) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;

    char ok_payload[PROTO_MAX_PAYLOAD_SIZE];
    int written;
    if (extra_data && *extra_data) {
        written = snprintf(ok_payload, sizeof(ok_payload), "OK\t%u\t%s\n", req_id, extra_data);
    } else {
        written = snprintf(ok_payload, sizeof(ok_payload), "OK\t%u\n", req_id);
    }
    if (written < 0 || (size_t)written >= sizeof(ok_payload)) return -1;

    uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
    size_t frame_len = 0;
    int pack_res = protocol_pack_frame(ok_payload, (size_t)written,
                                       frame_buf, sizeof(frame_buf), &frame_len);
    if (pack_res != PROTO_OK) {
        return -1;
    }

    return server_queue_send(srv, idx, frame_buf, frame_len);
}

int server_handle_client_payload(server_t *srv, int idx, const char *payload, size_t len) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS || !payload) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    protocol_msg_t msg;
    int parse_res = protocol_parse_msg(payload, len, &msg);
    if (parse_res != PROTO_OK) {
        /* Check if this was an invalid MOVE command (e.g. coordinates out of bounds >14) */
        char temp_tokens[PROTO_MAX_TOKENS][PROTO_MAX_TOKEN_LEN];
        int tok_count = 0;
        if (protocol_tokenize(payload, len, temp_tokens, &tok_count) == PROTO_OK && tok_count >= 2) {
            if (strcmp(temp_tokens[0], "MOVE") == 0) {
                uint32_t gid = (uint32_t)strtoul(temp_tokens[1], NULL, 10);
                return server_send_err_ref(srv, idx, gid, ERR_INVALID_PARAM, "Invalid move parameters");
            }
            if (strcmp(temp_tokens[0], "GET_LEADERBOARD") == 0 || strcmp(temp_tokens[0], "GET_GAME_LOG") == 0) {
                uint32_t rid = (uint32_t)strtoul(temp_tokens[1], NULL, 10);
                return server_send_err_ref(srv, idx, rid, ERR_INVALID_PARAM, "Invalid query parameters");
            }
        }
        fprintf(stderr, "[-] Invalid message syntax from client %d: %s\n", idx, payload);
        int err_code = (parse_res == PROTO_ERR_INVALID_PARAM) ? ERR_INVALID_PARAM : ERR_BAD_FRAME;
        return server_send_err(srv, idx, err_code, "Invalid protocol format");
    }

    switch (msg.cmd) {
        case CMD_PING: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            char pong_payload[PROTO_MAX_PAYLOAD_SIZE];
            protocol_create_pong(echo_str, pong_payload, sizeof(pong_payload));

            uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
            size_t frame_len = 0;
            protocol_pack_frame(pong_payload, strlen(pong_payload),
                                frame_buf, sizeof(frame_buf), &frame_len);

            printf("[*] Client [%d] PING received (echo='%s') -> queueing PONG\n", idx, echo_str);
            return server_queue_send(srv, idx, frame_buf, frame_len);
        }

        case CMD_PONG: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            printf("[*] Client [%d] PONG received (echo='%s')\n", idx, echo_str);
            return 0;
        }

        case CMD_GET_ONLINE: {
            uint32_t req_id = (msg.token_count > 1) ? msg.request_id : 0;
            char list_payload[PROTO_MAX_PAYLOAD_SIZE];
            int count = 0;
            for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
                if (srv->clients[i].fd >= 0) count++;
            }
            int offset = snprintf(list_payload, sizeof(list_payload), "ONLINE_LIST\t%u\t%d", req_id, count);
            for (int i = 0; i < SERVER_MAX_CLIENTS && offset < (int)(sizeof(list_payload) - 64); ++i) {
                if (srv->clients[i].fd >= 0) {
                    const char *st_str = (srv->clients[i].state == STATE_IN_GAME) ? "IN_GAME" :
                                         (srv->clients[i].state == STATE_IN_INVITE) ? "BUSY" :
                                         (srv->clients[i].state == STATE_IN_LOBBY) ? "LOBBY" : "IDLE";
                    offset += snprintf(list_payload + offset, sizeof(list_payload) - (size_t)offset,
                                       "\t%s:%s", srv->clients[i].username, st_str);
                }
            }
            if (offset < (int)(sizeof(list_payload) - 1)) {
                list_payload[offset++] = '\n';
                list_payload[offset] = '\0';
            }
            uint8_t frame_buf[PROTO_MAX_PAYLOAD_SIZE + PROTO_HEADER_SIZE];
            size_t frame_len = 0;
            if (protocol_pack_frame(list_payload, (size_t)offset, frame_buf, sizeof(frame_buf), &frame_len) == PROTO_OK) {
                server_queue_send(srv, idx, frame_buf, frame_len);
            }
            return 0;
        }

        case CMD_REGISTER: {
            if (msg.token_count < 4) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Invalid parameters for REGISTER");
            }
            const char *username = msg.tokens[2];
            const char *password = msg.tokens[3];
            if (strlen(username) == 0 || strlen(username) >= 32 ||
                strlen(password) == 0 || strlen(password) >= 64) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Username or password length invalid");
            }

            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_REGISTER;
            snprintf(req.username, sizeof(req.username), "%s", username);
            snprintf(req.password, sizeof(req.password), "%s", password);

            return server_queue_db_request(srv, &req);
        }

        case CMD_LOGIN: {
            if (msg.token_count < 4) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Invalid parameters for LOGIN");
            }
            const char *username = msg.tokens[2];
            const char *password = msg.tokens[3];
            if (strlen(username) == 0 || strlen(username) >= 32 ||
                strlen(password) == 0 || strlen(password) >= 64) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Username or password length invalid");
            }

            /* Brute-force throttling check */
            time_t now = time(NULL);
            auth_throttle_entry_t *th = server_get_throttle_entry(srv, username);
            if (th && th->lockout_until > now) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_AUTH_FAILED,
                                           "Account locked out: 5 consecutive failed attempts. Try again in 30s");
            }
            if (th && th->lockout_until > 0 && th->lockout_until <= now) {
                th->failed_attempts = 0;
                th->lockout_until = 0;
            }

            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_LOGIN;
            snprintf(req.username, sizeof(req.username), "%s", username);
            snprintf(req.password, sizeof(req.password), "%s", password);

            return server_queue_db_request(srv, &req);
        }

        case CMD_CHALLENGE: {
            if (msg.token_count < 3) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM, "Invalid parameters for CHALLENGE");
            }
            return challenge_create(srv, idx, msg.tokens[2], msg.request_id);
        }

        case CMD_CHALLENGE_RESP: {
            if (msg.token_count < 3) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM, "Invalid parameters for CHALLENGE_RESP");
            }
            uint32_t invite_id = msg.request_id;
            bool accept = false;
            if (strcmp(msg.tokens[2], "1") == 0 || strcasecmp(msg.tokens[2], "ACCEPT") == 0) {
                accept = true;
            } else if (strcmp(msg.tokens[2], "0") == 0 || strcasecmp(msg.tokens[2], "DECLINE") == 0) {
                accept = false;
            } else {
                return server_send_err_ref(srv, idx, invite_id, ERR_INVALID_PARAM, "Invalid accept token (must be 0 or 1)");
            }
            return challenge_respond(srv, idx, invite_id, accept);
        }

        case CMD_MOVE: {
            return game_manager_handle_move(srv, idx, msg.game_id, msg.seq, msg.move_row, msg.move_col);
        }

        case CMD_RESIGN: {
            if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
                return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
            }
            uint32_t gid = (msg.game_id > 0) ? msg.game_id : c->current_game_id;
            if (gid != c->current_game_id) {
                return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
            }

            game_slot_t *slot = server_find_game(srv, gid);
            if (!slot || slot->pending_create || slot->settled) {
                return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active or already concluded");
            }
            if (slot->pending_settle) {
                return server_send_err_ref(srv, idx, gid, ERR_DATABASE, "Match operation pending DB commit");
            }
            if (slot->pending_move) {
                slot->pending_resign_idx = idx;
                return 0;
            }

            int winner_idx = (idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
            return game_manager_conclude(srv, gid, "RESIGN", "RESIGNATION", winner_idx, idx, false);
        }

        case CMD_OFFER_DRAW: {
            if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
                return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
            }
            uint32_t gid = (msg.game_id > 0) ? msg.game_id : c->current_game_id;
            if (gid != c->current_game_id) {
                return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
            }

            game_slot_t *slot = server_find_game(srv, gid);
            if (!slot || slot->pending_create || slot->settled || slot->pending_settle) {
                return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active");
            }

            bool is_x = (idx == slot->player_x_idx);
            slot->draw_offered_by = is_x ? CELL_X : CELL_O;

            int opp_idx = is_x ? slot->player_o_idx : slot->player_x_idx;
            if (opp_idx >= 0 && opp_idx < SERVER_MAX_CLIENTS && srv->clients[opp_idx].fd >= 0) {
                char notify[64];
                snprintf(notify, sizeof(notify), "OFFER_DRAW\t%u\n", gid);
                uint8_t fbuf[128]; size_t flen = 0;
                protocol_pack_frame(notify, strlen(notify), fbuf, sizeof(fbuf), &flen);
                server_queue_send(srv, opp_idx, fbuf, flen);
            }
            return 0;
        }

        case CMD_DRAW_RESP: {
            if (c->state != STATE_IN_GAME || c->current_game_id == 0) {
                return server_send_err(srv, idx, ERR_NOT_IN_GAME, "Not currently in a match");
            }
            uint32_t gid = (msg.game_id > 0) ? msg.game_id : c->current_game_id;
            if (gid != c->current_game_id) {
                return server_send_err_ref(srv, idx, gid, ERR_NOT_IN_GAME, "Not a participant in this game");
            }

            game_slot_t *slot = server_find_game(srv, gid);
            if (!slot || slot->pending_create || slot->settled || slot->pending_settle) {
                return server_send_err_ref(srv, idx, gid, ERR_GAME_NOT_FOUND, "Game not active");
            }

            bool accept = false;
            if (msg.token_count > 2) {
                const char *t = msg.tokens[2];
                if (strcmp(t, "1") == 0 || strcasecmp(t, "ACCEPT") == 0) {
                    accept = true;
                }
            }

            if (accept) {
                return game_manager_conclude(srv, gid, "DRAW", "MUTUAL_AGREEMENT", -1, -1, true);
            } else {
                slot->draw_offered_by = CELL_EMPTY;
                int opp_idx = (idx == slot->player_x_idx) ? slot->player_o_idx : slot->player_x_idx;
                if (opp_idx >= 0 && opp_idx < SERVER_MAX_CLIENTS && srv->clients[opp_idx].fd >= 0) {
                    char decl[64];
                    snprintf(decl, sizeof(decl), "DRAW_RESP\t%u\t0\n", gid);
                    uint8_t fbuf[128]; size_t flen = 0;
                    protocol_pack_frame(decl, strlen(decl), fbuf, sizeof(fbuf), &flen);
                    server_queue_send(srv, opp_idx, fbuf, flen);
                }
                return 0;
            }
        }

        case CMD_GET_LEADERBOARD: {
            if (c->user_id == 0 || c->is_guest || c->state < STATE_IN_LOBBY) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_UNAUTHORIZED,
                                           "Authentication required");
            }
            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_GET_LEADERBOARD;
            req.limit = msg.data.get_leaderboard.limit;
            req.offset = msg.data.get_leaderboard.offset;
            return server_queue_db_request(srv, &req);
        }

        case CMD_GET_GAME_LOG: {
            if (c->user_id == 0 || c->is_guest || c->state < STATE_IN_LOBBY) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_UNAUTHORIZED,
                                           "Authentication required");
            }
            if (msg.game_id == 0) {
                return server_send_err_ref(srv, idx, msg.request_id, ERR_INVALID_PARAM,
                                           "Invalid game_id");
            }
            db_request_t req;
            memset(&req, 0, sizeof(req));
            req.req_id = msg.request_id;
            req.client_idx = idx;
            req.generation = c->generation;
            req.type = DB_REQ_GET_GAME_LOG;
            req.game_id = msg.game_id;
            return server_queue_db_request(srv, &req);
        }

        case CMD_ERR: {
            const char *code_str = (msg.token_count > 1) ? msg.tokens[1] : "0";
            const char *err_text = (msg.token_count > 2) ? msg.tokens[2] : "";
            fprintf(stderr, "[-] Client [%d] reported ERR %s: %s\n", idx, code_str, err_text);
            return 0;
        }

        default: {
            printf("[*] Client [%d] sent unhandled cmd '%s'\n", idx, msg.cmd_str);
            return server_send_err_ref(srv, idx, msg.request_id, ERR_UNKNOWN_CMD, "Command not implemented");
        }
    }
}

int server_process_pending_frames(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    /* Unpack frames from accumulated rx_buf up to SERVER_FRAME_BUDGET */
    size_t frames_processed = 0;
    while (c->rx_len > 0 && frames_processed < SERVER_FRAME_BUDGET) {
        char payload[PROTO_MAX_PAYLOAD_SIZE + 1];
        size_t payload_len = 0;
        size_t consumed = 0;

        int status = protocol_unpack_frame(c->rx_buf, c->rx_len,
                                           payload, sizeof(payload),
                                           &payload_len, &consumed);
        if (status == PROTO_NEED_MORE_DATA) {
            break;
        }
        if (status != PROTO_OK) {
            srv->diag_rx_errors++;
            server_log_event(stderr, "FRAMING_ERR", "client=%d status=%d rx_len=%zu",
                             idx, status, c->rx_len);
            server_disconnect_client(srv, idx, "Protocol framing violation");
            return -1;
        }

        /* Slide remaining bytes in rx_buf */
        if (consumed > 0 && consumed <= c->rx_len) {
            memmove(c->rx_buf, c->rx_buf + consumed, c->rx_len - consumed);
            c->rx_len -= consumed;
        }

        frames_processed++;
        srv->diag_frames_processed++;
        c->last_active_ts = time(NULL);

        /* Dispatch application message */
        server_handle_client_payload(srv, idx, payload, payload_len);

        /* Check if handler disconnected the client */
        if (c->fd < 0) {
            return -1;
        }
    }

    return (int)frames_processed;
}

int server_handle_client_read(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    size_t total_read = 0;

    /* Non-blocking read until EAGAIN / EWOULDBLOCK or SERVER_READ_BUDGET_BYTES */
    while (total_read < SERVER_READ_BUDGET_BYTES) {
        if (c->rx_len >= sizeof(c->rx_buf)) {
            server_disconnect_client(srv, idx, "RX buffer full without valid frame");
            return -1;
        }

        size_t available_space = sizeof(c->rx_buf) - c->rx_len;
        size_t budget_left = SERVER_READ_BUDGET_BYTES - total_read;
        size_t to_read = (available_space < budget_left) ? available_space : budget_left;

        #if defined(_WIN32)
        int n = recv((SOCKET)c->fd, (char *)(c->rx_buf + c->rx_len),
                     (int)to_read, 0);
        #else
        ssize_t n = recv(c->fd, c->rx_buf + c->rx_len,
                         to_read, 0);
        #endif

        if (n > 0) {
            c->rx_len += (size_t)n;
            total_read += (size_t)n;
            c->last_active_ts = time(NULL);
        } else if (n == 0) {
            server_disconnect_client(srv, idx, "Client disconnected (EOF)");
            return -1;
        } else {
            #if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) break;
            if (err == WSAEINTR) continue;
            #else
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            #endif
            server_disconnect_client(srv, idx, "Socket read error");
            return -1;
        }
    }

    if (server_process_pending_frames(srv, idx) < 0) {
        return -1;
    }

    return 0;
}

int server_handle_client_write(server_t *srv, int idx) {
    if (!srv || idx < 0 || idx >= SERVER_MAX_CLIENTS) return -1;
    client_conn_t *c = &srv->clients[idx];
    if (c->fd < 0) return -1;

    if (c->tx_offset >= c->tx_len) {
        c->tx_len = 0;
        c->tx_offset = 0;
        return 0;
    }

    while (c->tx_len > c->tx_offset) {
        size_t remaining = c->tx_len - c->tx_offset;
        #if defined(_WIN32)
        int flags = 0;
        int sent = send((SOCKET)c->fd, (const char *)(c->tx_buf + c->tx_offset), (int)remaining, flags);
        #else
        #if defined(MSG_NOSIGNAL)
        int flags = MSG_NOSIGNAL;
        #else
        int flags = 0;
        #endif
        ssize_t sent = send(c->fd, c->tx_buf + c->tx_offset, remaining, flags);
        #endif

        if (sent > 0) {
            c->tx_offset += (size_t)sent;
            c->last_active_ts = time(NULL);
            if (c->tx_offset >= c->tx_len) {
                c->tx_len = 0;
                c->tx_offset = 0;
                break;
            }
            break;
        } else if (sent < 0) {
            #if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) break;
            if (err == WSAEINTR) continue;
            #else
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            #endif
            server_disconnect_client(srv, idx, "Socket write error");
            return -1;
        } else {
            break;
        }
    }

    return 0;
}

int server_accept_new_client(server_t *srv) {
    if (!srv || srv->listen_fd < 0) return -1;

    int accepted_count = 0;
    while (1) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        #if defined(_WIN32)
        int client_fd = (int)accept((SOCKET)srv->listen_fd, (struct sockaddr *)&client_addr, &client_len);
        #else
        int client_fd = accept(srv->listen_fd, (struct sockaddr *)&client_addr, &client_len);
        #endif

        if (client_fd < 0) {
            #if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) break;
            if (err == WSAEINTR) continue;
            #else
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            #endif
            perror("[-] accept error");
            break;
        }

        if (server_set_nonblocking(client_fd) < 0) {
            perror("[-] failed to set client non-blocking");
            socket_close(client_fd);
            continue;
        }

        int slot = -1;
        for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            if (srv->clients[i].fd < 0) {
                slot = i;
                break;
            }
        }

        if (slot >= 0) {
            client_conn_t *c = &srv->clients[slot];
            uint32_t saved_generation = c->generation + 1;
            memset(c, 0, sizeof(*c));
            c->fd = client_fd;
            c->generation = saved_generation;
            c->state = STATE_UNAUTHENTICATED;
            c->client_id = (uint32_t)(slot + 1);
            c->user_id = 0;
            c->is_guest = true;
            snprintf(c->username, sizeof(c->username), "Guest_%d", slot);
            c->current_game_id = 0;
            c->rx_len = 0;
            c->tx_len = 0;
            c->tx_offset = 0;
            c->last_active_ts = time(NULL);
            inet_ntop(AF_INET, &client_addr.sin_addr, c->ip_str, sizeof(c->ip_str));
            c->port = ntohs(client_addr.sin_port);
            srv->active_clients_count++;
            accepted_count++;
            server_log_event(stdout, "ACCEPT", "client=%d fd=%d gen=%u addr=%s:%u name=%s",
                             slot, client_fd, c->generation, c->ip_str, c->port, c->username);

            /* Broadcast updated presence list to lobby */
            server_broadcast_online_list(srv);
        } else {
            server_log_event(stderr, "OVERLOAD", "server_full max_clients=%d rejected_fd=%d",
                             SERVER_MAX_CLIENTS, client_fd);
            socket_close(client_fd);
        }
    }

    return accepted_count;
}

static bool server_client_has_pending_frame(const client_conn_t *c) {
    if (!c || c->fd < 0 || c->rx_len < PROTO_HEADER_SIZE) {
        return false;
    }
    uint32_t len_be;
    memcpy(&len_be, c->rx_buf, PROTO_HEADER_SIZE);
    uint32_t payload_len = ntohl(len_be);
    if (payload_len == 0 || payload_len > PROTO_MAX_PAYLOAD_SIZE) {
        return true;
    }
    return c->rx_len >= (size_t)PROTO_HEADER_SIZE + (size_t)payload_len;
}

int server_run(server_t *srv) {
    if (!srv || srv->listen_fd < 0) return -1;

    printf("[+] Server event loop started (Max clients: %d)\n", SERVER_MAX_CLIENTS);

    while (srv->running) {
        /* Rebuild poll array: Index 0 = listen_fd, Index 1 = db_pipe[0] */
        srv->poll_fds[0].fd = srv->listen_fd;
        srv->poll_fds[0].events = POLLIN;
        srv->poll_fds[0].revents = 0;
        srv->client_map[0] = -1;

        srv->poll_fds[1].fd = srv->db_pipe[0];
        srv->poll_fds[1].events = POLLIN;
        srv->poll_fds[1].revents = 0;
        srv->client_map[1] = -2;

        nfds_t nfds = 2;

        /* Compact active clients into poll_fds starting at index 2 */
        for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            if (srv->clients[i].fd >= 0) {
                srv->poll_fds[nfds].fd = srv->clients[i].fd;
                srv->poll_fds[nfds].events = POLLIN;
                if (srv->clients[i].tx_len > srv->clients[i].tx_offset) {
                    srv->poll_fds[nfds].events |= POLLOUT;
                }
                srv->poll_fds[nfds].revents = 0;
                srv->client_map[nfds] = i;
                nfds++;
            }
        }
        srv->poll_count = nfds;

        int poll_timeout = 100;
        for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            if (srv->clients[i].fd >= 0 && server_client_has_pending_frame(&srv->clients[i])) {
                poll_timeout = 0;
                break;
            }
        }

        int ret = caro_poll(srv->poll_fds, srv->poll_count, poll_timeout);
        if (ret < 0) {
#if defined(_WIN32)
            int err = WSAGetLastError();
            if (err == WSAEINTR) continue;
#else
            if (errno == EINTR) continue;
#endif
            perror("[-] poll error");
            break;
        }

        /* Slowloris attack mitigation: check only clients holding an incomplete frame */
        time_t now = time(NULL);
        for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            client_conn_t *c = &srv->clients[i];
            if (c->fd >= 0 && c->rx_len > 0 && !server_client_has_pending_frame(c)) {
                if (now - c->last_active_ts > SERVER_FRAME_TIMEOUT_SEC) {
                    server_log_event(stderr, "TIMEOUT",
                                     "client=%d incomplete_frame_sec=%ld rx_len=%zu",
                                     i, (long)(now - c->last_active_ts), c->rx_len);
                    server_disconnect_client(srv, i, "Incomplete frame timeout");
                }
            }
        }

        /* On-demand or periodic server diagnostics (T5N1) */
        if (srv->diag_requested) {
            srv->diag_requested = 0;
            srv->last_diag_ms = current_time_ms();
            server_log_diagnostics(srv, "signal");
        } else if (srv->diag_interval_sec > 0) {
            int64_t now_ms = current_time_ms();
            if (now_ms - srv->last_diag_ms >= (int64_t)srv->diag_interval_sec * 1000) {
                srv->last_diag_ms = now_ms;
                server_log_diagnostics(srv, "periodic");
            }
        }

        /* Check challenge invite timeouts (F15) */
        challenge_check_timeouts(srv);

        /* 1. Handle incoming connections on listener */
        if (ret > 0 && (srv->poll_fds[0].revents & POLLIN)) {
            server_accept_new_client(srv);
        }

        /* 2. Handle DB worker responses on self-pipe */
        if (ret > 0 && (srv->poll_fds[1].revents & POLLIN)) {
            server_handle_db_responses(srv);
        }

        /* 3. Handle I/O events on active client sockets (indices 2 .. poll_count - 1) */
        bool client_read_handled[SERVER_MAX_CLIENTS] = {false};

        if (ret > 0) {
            for (nfds_t p = 2; p < srv->poll_count; ++p) {
                int idx = srv->client_map[p];
                if (idx < 0 || idx >= SERVER_MAX_CLIENTS) continue;
                client_conn_t *c = &srv->clients[idx];
                if (c->fd < 0) continue;

                short revents = srv->poll_fds[p].revents;
                if (revents == 0) continue;

                if (revents & (POLLERR | POLLNVAL)) {
                    server_disconnect_client(srv, idx, "Socket poll error (POLLERR/POLLNVAL)");
                    continue;
                }

                if (revents & (POLLIN | POLLHUP)) {
                    server_handle_client_read(srv, idx);
                    client_read_handled[idx] = true;
                    if (c->fd < 0) continue;
                }

                if (revents & POLLOUT) {
                    server_handle_client_write(srv, idx);
                }
            }
        }

        /* 4. Process pending complete frames */
        for (int i = 0; i < SERVER_MAX_CLIENTS; ++i) {
            if (srv->clients[i].fd >= 0 && !client_read_handled[i]) {
                if (server_client_has_pending_frame(&srv->clients[i])) {
                    server_process_pending_frames(srv, i);
                }
            }
        }
    }

    return 0;
}
