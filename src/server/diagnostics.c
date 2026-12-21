/* Thời gian, log sự kiện và số liệu tài nguyên. */
#include "server_internal.h"
#include <string.h>
#include <stdarg.h>
#ifndef _WIN32
#include <dirent.h>
#include <sys/resource.h>
#endif

/* Đọc đồng hồ đơn điệu theo mili giây để kiểm tra thời hạn. */
int64_t server_current_time_ms(void) {
#if defined(_WIN32)
    return (int64_t)GetTickCount64();
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000 + (ts.tv_nsec / 1000000);
#endif
}

/* Định dạng giờ địa phương đến mili giây cho nhật ký. */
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

/* Ghi một sự kiện kèm thời gian và nhãn phân loại. */
void server_log_event(FILE *stream, const char *tag, const char *fmt, ...) {
    char ts[64];
    server_format_timestamp(ts, sizeof(ts));
    fprintf(stream, "[%s] [%s] ", ts, tag ? tag : "INFO");
    va_list args;
    va_start(args, fmt);
    vfprintf(stream, fmt, args);
    va_end(args);
    fputc('\n', stream);
}

/* Đếm các tệp và socket đang mở của tiến trình trên Linux. */
static int server_count_open_fds(void) {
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

/* Đọc lượng bộ nhớ thường trú của tiến trình theo KiB. */
static long server_get_rss_kb(void) {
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

/* Đặt cờ yêu cầu in thống kê ở lượt xử lý tiếp theo. */
void server_request_diag(server_t *srv) {
    if (srv) {
        srv->diag_requested = 1;
    }
}

/* Ghi thống kê kết nối, ván đấu, hàng đợi và tài nguyên máy chủ. */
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
