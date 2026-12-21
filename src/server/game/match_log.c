/* Nhật ký dễ đọc trong logs/. Dữ liệu tra cứu chính thức nằm trong SQLite. */
#include "server_internal.h"
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define caro_mkdir(path) _mkdir(path)
#else
#include <sys/stat.h>
#define caro_mkdir(path) mkdir(path, 0755)
#endif

/* Mở tệp nhật ký theo mã ván và lấy thời gian hiện tại. */
static FILE *open_log(uint32_t game_id, const char *mode, char ts[64]) {
    char path[128];
    snprintf(path, sizeof(path), "logs/game_%u.log", game_id);
    time_t now = time(NULL);
    struct tm tm_buf;
#if defined(_WIN32)
    localtime_s(&tm_buf, &now);
#else
    localtime_r(&now, &tm_buf);
#endif
    strftime(ts, 64, "%Y-%m-%d %H:%M:%S", &tm_buf);
    return fopen(path, mode);
}

/* Tạo nhật ký ván mới và ghi thông tin hai người chơi. */
int game_log_init(uint32_t game_id, const char *pX_name, uint32_t pX_id,
                  const char *pO_name, uint32_t pO_id) {
    caro_mkdir("logs");
    char ts[64];
    FILE *f = open_log(game_id, "w", ts);
    if (!f) return -1;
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

/* Ghi thêm một nước đi vào nhật ký văn bản. */
int game_log_move(uint32_t game_id, uint32_t seq, const char *stone,
                  uint32_t user_id, const char *username, int row, int col) {
    (void)user_id;
    char ts[64];
    FILE *f = open_log(game_id, "a", ts);
    if (!f) return -1;
    fprintf(f, "%03u   %s  %-6s  %-16s (%2d, %2d)\n",
            seq, ts, stone ? stone : "?", username ? username : "Anon", row, col);
    fflush(f);
    fclose(f);
    return 0;
}

/* Ghi kết quả, lý do và tổng số nước khi ván kết thúc. */
int game_log_conclude(uint32_t game_id, const char *outcome, const char *reason,
                      uint32_t winner_id, const char *winner_name, uint32_t total_moves) {
    char ts[64];
    FILE *f = open_log(game_id, "a", ts);
    if (!f) return -1;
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
