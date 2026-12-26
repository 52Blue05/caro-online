#ifndef CLIENT_INTERNAL_H
#define CLIENT_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "game.h"
#include "protocol.h"

typedef enum {
    CLI_STATE_UNAUTHENTICATED = 0,
    CLI_STATE_IN_LOBBY = 1,
    CLI_STATE_IN_INVITE = 2,
    CLI_STATE_IN_GAME = 3
} client_cli_state_t;

typedef struct {
    uint32_t x_ms, o_ms;
    int64_t synced_ms;
    int x_seconds, o_seconds;
    char active;
} client_clock_t;

typedef struct {
    struct tui *ui;
    client_clock_t clock;
    char notice[192];
    bool move_pending;
    int sock_fd;
    client_cli_state_t state;
    uint32_t req_id_counter;

    bool logged_in;
    uint32_t user_id;
    char username[32];
    int points;
    int wins;
    int draws;
    int losses;

    uint32_t pending_invite_id;
    char pending_user[32];

    uint32_t current_game_id;
    caro_cell_t my_stone;
    caro_cell_t opp_stone;
    char opponent_name[32];
    caro_cell_t current_turn;
    uint32_t expected_seq;
    caro_cell_t board[CARO_BOARD_SIZE][CARO_BOARD_SIZE];
    int last_row;
    int last_col;
    uint32_t last_seq;
    caro_cell_t last_stone;
    bool draw_offered_by_me;
    bool draw_offered_to_me;

    proto_cmd_t last_pending_cmd;
    char pending_username[32];

    bool lb_active;
    uint32_t lb_req_id;
    uint32_t lb_total;
    uint32_t lb_offset;
    uint32_t lb_expected_count;
    uint32_t lb_received_rows;

    bool glog_active;
    uint32_t glog_req_id;
    uint32_t glog_game_id;
    uint32_t glog_expected_moves;
    uint32_t glog_received_moves;
} client_ctx_t;

/* Bàn cờ và giao diện */
int client_strcasecmp(const char *a, const char *b);
void client_ctx_init(client_ctx_t *ctx, int sock_fd);
void client_board_reset(client_ctx_t *ctx);
int client_board_apply_move(client_ctx_t *ctx, uint32_t seq, caro_cell_t stone, int row, int col);
void client_board_render(const client_ctx_t *ctx);
bool client_parse_coordinates(const char *input, int *out_row, int *out_col);
void client_print_prompt(const client_ctx_t *ctx);
void client_print_help(const client_ctx_t *ctx);
void client_display_server_message(client_ctx_t *ctx, const char *payload, size_t len);

/* Điểm vào và xử lý lệnh */
int client_run_self_test(void);
int client_run_interactive_loop(const char *host, int port, bool use_tui);
void client_notice(client_ctx_t *ctx, const char *fmt, ...);
#ifdef CARO_TUI
bool tui_start(client_ctx_t *ctx);
void tui_end(client_ctx_t *ctx);
void tui_step(client_ctx_t *ctx, bool readable, bool redraw, bool *running);
void tui_notice(client_ctx_t *ctx, const char *text);
void client_clock_sync(client_clock_t *clock, const protocol_msg_t *msg);
bool client_clock_tick(client_clock_t *clock);
void tui_event(client_ctx_t *ctx, const protocol_msg_t *msg);
#endif
void client_request_stop(int sig);
int client_dispatch_user_input(client_ctx_t *ctx, char *line, bool *running);
int client_parse_rank_args(const char *args, uint32_t *limit, uint32_t *offset, char *err, size_t size);
int client_parse_log_args(const char *args, uint32_t *id, char *err, size_t size);
int client_query(client_ctx_t *ctx, const char *args, bool ranking);
int client_move(client_ctx_t *ctx, const char *coords);
int client_match_command(client_ctx_t *ctx, const char *cmd);

/* Phản hồi từ server */
void client_match_event(client_ctx_t *ctx, const protocol_msg_t *msg);
void client_query_event(client_ctx_t *ctx, const protocol_msg_t *msg);
#endif
