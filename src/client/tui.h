#ifndef CARO_TUI_H
#define CARO_TUI_H

#include "client_internal.h"

/* Kích thước tính bằng ô ký tự, không phải pixel. Vẽ và bắt chuột dùng chung tọa độ. */
enum { GRID_X = 5, GRID_Y = 5, CELL_WIDTH = 3, UI_ROWS = 23, PAGE_SIZE = 10 };
enum { KEY_UP = 256, KEY_DOWN, KEY_LEFT, KEY_RIGHT };
typedef enum {
    A_NAME, A_PASSWORD, A_LOGIN, A_REGISTER, A_EXIT, A_REFRESH, A_RANK,
    A_BACK, A_PREV, A_NEXT, A_CHALLENGE, A_ACCEPT, A_DECLINE, A_DRAW,
    A_DRAW_YES, A_DRAW_NO, A_RESIGN, A_CONFIRM, A_CANCEL
} action_t;

typedef struct {
    int x, y, width;
    action_t action;
    int index;
} hit_t;

typedef struct terminal_ui {
    int left, top, width, cols, rows;
    bool dirty, quit, small;
    hit_t targets[32];
    int count;
    char escape[48];
    size_t esc_len;

    char name[32], password[64], hint[192];
    bool password_focus;
    char players[64][32];
    int players_count, selected, page;
    bool ranking;
    proto_leaderboard_row_t leaders[PAGE_SIZE];
    int leaders_count;

    int row, col;
    bool move_sent, confirm, result;
    uint32_t game_id;
    uint32_t x_ms, o_ms;
    int64_t synced_ms;
    char active;
    int x_seconds, o_seconds;
} terminal_ui_t;

/* Thiết bị đầu cuối, hiển thị và nhập liệu. */
int tui_begin(client_ctx_t *ctx, int mode);
void tui_end(client_ctx_t *ctx);
void tui_refresh(client_ctx_t *ctx);
int64_t tui_now_ms(void);
void tui_draw(client_ctx_t *ctx);
void tui_input(client_ctx_t *ctx, const char *bytes, size_t len);
void tui_key(client_ctx_t *ctx, int key);
void tui_action(client_ctx_t *ctx, action_t action, int index);
void tui_place(client_ctx_t *ctx);
bool tui_message(client_ctx_t *ctx, const protocol_msg_t *msg);
void tui_note(terminal_ui_t *ui, const char *text);

#endif
