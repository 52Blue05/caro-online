/* Một lần read() có thể nhận nửa chuỗi SGR, nhiều phím, hoặc cả nhấn lẫn nhả. */
#include "tui.h"
#include <stdio.h>

/* Đổi tọa độ chuột thành ô cờ hoặc nút bấm. */
static void click(client_ctx_t *ctx, int column, int line) {
    terminal_ui_t *ui = ctx->ui;
    if (ui->small) return;
    int x = column - ui->left, y = line - ui->top;
    if (ctx->state == CLI_STATE_IN_GAME && !ui->confirm &&
        x >= GRID_X && x < GRID_X + CARO_BOARD_SIZE * CELL_WIDTH &&
        y >= GRID_Y && y < GRID_Y + CARO_BOARD_SIZE) {
        ui->col = (x - GRID_X) / CELL_WIDTH;
        ui->row = y - GRID_Y;
        tui_place(ctx);
        return;
    }
    for (int i = 0; i < ui->count; i++) {
        const hit_t *h = &ui->targets[i];
        if (y == h->y && x >= h->x && x < h->x + h->width) {
            tui_action(ctx, h->action, h->index);
            return;
        }
    }
}

/* Giải mã chuỗi điều khiển của chuột và phím mũi tên. */
static void escape_sequence(client_ctx_t *ctx) {
    const char *s = ctx->ui->escape;
    if (s[1] != '[') return;
    if (s[2] == '<') {
        unsigned button, col, row;
        char type;
        if (sscanf(s + 3, "%5u;%5u;%5u%c", &button, &col, &row, &type) == 4 &&
            button == 0 && type == 'M' && col && row)
            click(ctx, (int)col, (int)row);
    } else {
        switch (s[2]) {
            case 'A': tui_key(ctx, KEY_UP); break;
            case 'B': tui_key(ctx, KEY_DOWN); break;
            case 'C': tui_key(ctx, KEY_RIGHT); break;
            case 'D': tui_key(ctx, KEY_LEFT); break;
        }
    }
}

/* Ghép chuỗi điều khiển qua nhiều lần đọc. */
void tui_input(client_ctx_t *ctx, const char *bytes, size_t len) {
    terminal_ui_t *ui = ctx->ui;
    for (size_t i = 0; i < len && !ui->quit; i++) {
        unsigned char c = (unsigned char)bytes[i];
        if (c == 27) {
            ui->escape[0] = (char)c;
            ui->esc_len = 1;
        } else if (!ui->esc_len) {
            tui_key(ctx, c);
        } else if (ui->esc_len == sizeof(ui->escape) - 1 || (ui->esc_len == 1 && c != '[')) {
            ui->esc_len = 0;
        } else {
            ui->escape[ui->esc_len++] = (char)c;
            if (ui->esc_len > 2 && c >= 0x40 && c <= 0x7e) {
                ui->escape[ui->esc_len] = 0;
                escape_sequence(ctx);
                ui->esc_len = 0;
            }
        }
    }
}
