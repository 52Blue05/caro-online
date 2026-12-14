#ifndef CARO_DB_MESSAGES_H
#define CARO_DB_MESSAGES_H

#include "storage.h"

enum { LOGIN_DENIED = -2, LOGIN_DB_ERROR = -4 };

/* Dữ liệu chuyển giữa vòng lặp mạng và luồng SQLite. */
typedef enum {
    DB_REQ_REGISTER,
    DB_REQ_LOGIN,
    DB_REQ_CREATE_GAME,
    DB_REQ_RECORD_MOVE,
    DB_REQ_SETTLE_GAME,
    DB_REQ_ABORT_GAME,
    DB_REQ_GET_LEADERBOARD,
    DB_REQ_GET_GAME_LOG
} db_req_type_t;

typedef struct {
    uint32_t        req_id;
    int             client_idx;
    uint32_t        generation;
    db_req_type_t   type;
    char            username[32];
    char            password[64];
    /* game / move / settlement fields */
    uint32_t        game_id;
    int             game_slot_idx;
    uint32_t        player_x_id;
    uint32_t        player_o_id;
    uint32_t        seq;
    uint32_t        move_user_id;
    char            stone[4];
    int             row;
    int             col;
    uint32_t        winner_id;
    uint32_t        loser_id;
    bool            is_draw;
    char            outcome[16];
    char            reason[32];
    /* leaderboard query fields */
    uint32_t        limit;
    uint32_t        offset;
} db_request_t;

typedef struct {
    uint32_t        req_id;
    int             client_idx;
    uint32_t        generation;
    db_req_type_t   type;
    int             status_code;    /* 0 on success, error code otherwise */
    uint32_t        user_id;
    char            username[32];
    int             points;
    int             wins;
    int             draws;
    int             losses;
    /* game / move / settlement fields */
    uint32_t        game_id;
    int             game_slot_idx;
    uint32_t        seq;
    int             row;
    int             col;
    /* post-settlement stats for both players */
    uint32_t        px_id;
    int             px_points;
    int             px_wins;
    int             px_draws;
    int             px_losses;
    uint32_t        po_id;
    int             po_points;
    int             po_wins;
    int             po_draws;
    int             po_losses;
    /* heap-allocated leaderboard response */
    storage_leaderboard_entry_t *lb_entries;
    uint32_t        lb_count;
    uint32_t        lb_total;
    uint32_t        lb_offset;
    /* heap-allocated game log response */
    bool            has_game_log;
    storage_game_summary_t log_summary;
    storage_move_entry_t *log_moves;
    uint32_t        log_move_count;
} db_response_t;

#endif
