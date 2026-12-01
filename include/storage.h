#ifndef CARO_STORAGE_H
#define CARO_STORAGE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Return Status Codes */
#define STORAGE_OK           0
#define STORAGE_ERR_GENERIC -1
#define STORAGE_ERR_NOTFOUND -2
#define STORAGE_ERR_EXISTS   -3
#define STORAGE_ERR_BUSY     -4
#define STORAGE_ERR_INVALID  -5

/* Buffer Limits for Query Structs */
#define STORAGE_USERNAME_MAX   64
#define STORAGE_STATUS_MAX     16
#define STORAGE_OUTCOME_MAX    32
#define STORAGE_REASON_MAX     64
#define STORAGE_TIMESTAMP_MAX  32
#define STORAGE_MAX_MOVES      225

typedef struct {
    uint32_t user_id;
    uint32_t rank;
    char     username[STORAGE_USERNAME_MAX];
    int      points;
    int      wins;
    int      draws;
    int      losses;
} storage_leaderboard_entry_t;

typedef struct {
    uint32_t game_id;
    uint32_t player_x_id;
    uint32_t player_o_id;
    uint32_t winner_id; /* 0 if NULL */
    char     player_x_name[STORAGE_USERNAME_MAX];
    char     player_o_name[STORAGE_USERNAME_MAX];
    char     status[STORAGE_STATUS_MAX];
    char     outcome[STORAGE_OUTCOME_MAX];
    char     winner_name[STORAGE_USERNAME_MAX]; /* "" if winner_id is NULL */
    char     reason[STORAGE_REASON_MAX];
    char     created_at[STORAGE_TIMESTAMP_MAX];
    char     settled_at[STORAGE_TIMESTAMP_MAX]; /* "" if NULL */
    uint32_t total_moves;
} storage_game_summary_t;

typedef struct {
    uint32_t seq;
    uint32_t user_id;
    char     username[STORAGE_USERNAME_MAX];
    char     stone[4]; /* "X" or "O" */
    int      row;
    int      col;
    char     created_at[STORAGE_TIMESTAMP_MAX];
} storage_move_entry_t;

/* Lifecycle & Migration */
int storage_init(const char *db_path);
void storage_close(void);
int storage_set_busy_timeout(int ms);
int storage_recover_crashed_games(void);

/* User & Auth Operations */
int storage_register_user(const char *username, const char *salt_hex, const char *hash_hex, uint32_t *out_user_id);
int storage_get_user_auth(const char *username, uint32_t *out_user_id, char *out_salt_hex, size_t salt_len, char *out_hash_hex, size_t hash_len);
int storage_get_user_stats(uint32_t user_id, int *points, int *wins, int *draws, int *losses);
int storage_get_username_by_id(uint32_t user_id, char *username_out, size_t max_len);

/* Gameplay Operations */
int storage_create_game(uint32_t player_x_id, uint32_t player_o_id, uint32_t *out_game_id);
int storage_record_move(uint32_t game_id, uint32_t seq, uint32_t user_id, const char *stone, int row, int col);
int storage_settle_game(uint32_t game_id, const char *outcome, const char *reason, uint32_t winner_id, uint32_t loser_id, bool is_draw);
int storage_abort_game(uint32_t game_id, const char *reason);

/* Ranking & Game Log Queries */
int storage_get_leaderboard(uint32_t limit, uint32_t offset,
                            storage_leaderboard_entry_t *out_entries,
                            uint32_t max_entries,
                            uint32_t *out_count, uint32_t *out_total);
int storage_get_game_log(uint32_t game_id,
                         storage_game_summary_t *out_summary,
                         storage_move_entry_t *out_moves,
                         uint32_t max_moves,
                         uint32_t *out_move_count);

#endif /* CARO_STORAGE_H */
