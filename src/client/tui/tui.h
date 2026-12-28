#ifndef CARO_TUI_H
#define CARO_TUI_H

#include "client_internal.h"
#if defined(__has_include)
#if __has_include(<ncursesw/curses.h>)
#include <ncursesw/curses.h>
#elif __has_include(<ncurses.h>)
#include <ncurses.h>
#else
#include <curses.h>
#endif
#else
#include <ncursesw/curses.h>
#endif

void tui_draw(client_ctx_t *ctx);

enum view { LOBBY, RANKING, HISTORY };
enum action {
    NONE, USERNAME, PASSWORD, LOGIN, REGISTER, QUIT, REFRESH, RANK, HISTORY_TAB,
    BACK, PREV, NEXT, LOG_ID, LOOKUP, ACCEPT, DECLINE, DRAW, AGREE, REFUSE,
    RESIGN, CONFIRM, CANCEL, PLAYER = 100
};

enum { VIEW_ROWS = 10, UI_HEIGHT = 23, UI_MIN_WIDTH = 52, CELL_WIDTH = 3 };

struct hit {
    int y, x, width, action;
};

struct player {
    char name[32];
    bool free;
};

/* Coordinates are populated by the renderer, then reused for hit testing. */
struct tui {
    SCREEN *screen;
    bool mouse, small, confirming;
    int top, left, width, grid_x, grid_y;
    struct hit hits[VIEW_ROWS + 12];
    int hit_count, focus, row, col;
    char user[32], pass[64], log_id[11];
    enum view view;
    struct player players[PROTO_MAX_TOKENS];
    int player_count, offset;
    char ranking[VIEW_ROWS][96];
    int rank_count;
    char history[CARO_BOARD_SIZE * CARO_BOARD_SIZE][80];
    int history_count;
    char history_title[96];
    uint32_t history_id;
};

#endif
