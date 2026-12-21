#ifndef CARO_TUI_DRAW_H
#define CARO_TUI_DRAW_H

#include "tui.h"

/* Bảng màu ANSI 256 màu. Các vị trí bắt đầu từ 1 ở góc trái của khung. */
enum { BG = 234, PANEL = 236, ALT = 237, FOG = 246, TEXT = 255, MINT = 79,
       GOLD = 221, RED = 210, INK = 233, ACTIVE = 24, EDGE = 240 };
void paint(const terminal_ui_t *ui, int x, int y, int fg, int bg, const char *fmt, ...);
void button(terminal_ui_t *ui, int x, int y, int color, const char *text, action_t action);
void draw_clocks(client_ctx_t *ctx);
void draw_match(client_ctx_t *ctx);

#endif
