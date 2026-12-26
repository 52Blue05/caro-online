/* Bàn 15 × 15. Mỗi ô rộng ba cột để dễ bấm cả phần bên cạnh quân. */
#include "tui_draw.h"
#include <stdio.h>

/* Vẽ quỹ giờ của một người chơi. */
static void bank(client_ctx_t *ctx, char mark, int x, int seconds, const char *name) {
    terminal_ui_t *ui = ctx->ui;
    bool turn = ctx->clock.active == mark && !ui->result;
    int color = mark == 'X' ? MINT : GOLD;
    if (seconds <= 10 && turn) color = RED;
    char time[24] = "--:--";
    if (ctx->clock.active) snprintf(time, sizeof(time), "%02d:%02d", seconds / 60, seconds % 60);
    paint(ui, x, 2, turn ? INK : color, turn ? color : PANEL, " %c %c %-10.10s %s ",
          turn ? '>' : ' ', mark, name, time);
}

/* Hiển thị thời gian còn lại của cả hai người chơi. */
void draw_clocks(client_ctx_t *ctx) {
    bool x = ctx->my_stone == CELL_X;
    bank(ctx, 'X', 3, ctx->clock.x_seconds, x ? ctx->username : ctx->opponent_name);
    bank(ctx, 'O', 28, ctx->clock.o_seconds, x ? ctx->opponent_name : ctx->username);
}

/* Vẽ bàn cờ và đánh dấu nước vừa đi. */
static void board(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    for (int col = 0; col < CARO_BOARD_SIZE; col++)
        paint(ui, GRID_X + col * CELL_WIDTH, GRID_Y - 1, FOG, BG, " %c ", 'A' + col);
    for (int row = 0; row < CARO_BOARD_SIZE; row++) {
        paint(ui, 2, GRID_Y + row, FOG, BG, "%2d", row + 1);
        for (int col = 0; col < CARO_BOARD_SIZE; col++) {
            caro_cell_t piece = ctx->board[row][col];
            bool last = row == ctx->last_row && col == ctx->last_col;
            bool cursor = !ui->result && row == ui->row && col == ui->col;
            char stone = piece == CELL_X ? 'X' : piece == CELL_O ? 'O' : '.';
            int color = piece == CELL_X ? MINT : piece == CELL_O ? GOLD : EDGE;
            int bg = (row + col) % 2 ? ALT : PANEL;
            if (last) bg = piece == CELL_X ? MINT : GOLD;
            else if (cursor) bg = ACTIVE;
            if (last) color = INK;
            else if (cursor && piece == CELL_EMPTY) color = TEXT;
            paint(ui, GRID_X + col * CELL_WIDTH, GRID_Y + row, color, bg,
                  cursor ? "[%c]" : " %c ", stone);
        }
    }
}

/* Hiện các nút điều khiển trong ván. */
static void controls(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    if (ui->result) {
        button(ui, 3, 21, MINT, "Về sảnh [Enter]", A_BACK);
        button(ui, 26, 21, PANEL, "Thoát", A_EXIT);
        paint(ui, 3, 23, GOLD, BG, "%s", ui->hint);
    } else if (ui->confirm) {
        button(ui, 3, 21, RED, "Đầu hàng [Y]", A_CONFIRM);
        button(ui, 22, 21, PANEL, "Hủy [N]", A_CANCEL);
        paint(ui, 3, 23, RED, BG, "Xác nhận bỏ cuộc? Đồng hồ vẫn chạy.");
    } else if (ctx->draw_offered_to_me) {
        button(ui, 3, 21, MINT, "Đồng ý hòa [Y]", A_DRAW_YES);
        button(ui, 24, 21, PANEL, "Từ chối [N]", A_DRAW_NO);
        paint(ui, 3, 23, GOLD, BG, "Đối thủ đề nghị hòa.");
    } else {
        if (!ctx->draw_offered_by_me) button(ui, 3, 21, PANEL, "Xin hòa [D]", A_DRAW);
        else paint(ui, 3, 21, FOG, BG, "Đã xin hòa");
        button(ui, 23, 21, PANEL, "Đầu hàng [R]", A_RESIGN);
        paint(ui, 3, 23, ui->hint[0] ? GOLD : FOG, BG, "%s", ui->hint[0] ? ui->hint :
              "Bấm ô trống  /  ← ↑ ↓ → chọn  /  Enter đi");
    }
}

/* Vẽ lượt, đồng hồ, bàn cờ và các nút trong trận. */
void draw_match(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    bool x = ctx->my_stone == CELL_X;
    bool my_turn = ctx->current_turn == ctx->my_stone;
    paint(ui, 21, 1, TEXT, PANEL, "Ván #%u", ui->game_id);
    paint(ui, ui->width - 10, 1, x ? MINT : GOLD, PANEL, "Bạn: %c", x ? 'X' : 'O');
    draw_clocks(ctx);
    const char *status = my_turn ? "ĐẾN LƯỢT BẠN" : "CHỜ ĐỐI THỦ";
    if (ui->result) status = "ĐÃ KẾT THÚC";
    else if (ui->move_sent || ctx->clock.active == '-') status = "ĐANG CHỜ SERVER";
    else if ((ctx->clock.active == 'X' && !ctx->clock.x_seconds) || (ctx->clock.active == 'O' && !ctx->clock.o_seconds))
        status = "CHỜ KẾT QUẢ";
    paint(ui, 3, 3, TEXT, BG, "%s", status);
    paint(ui, 28, 3, FOG, BG, "Đã đi: %u nước", ctx->last_seq);
    board(ctx);
    if (ui->width >= 76) {
        paint(ui, 53, 6, FOG, BG, "NƯỚC VỪA ĐI");
        if (ctx->last_seq)
            paint(ui, 53, 8, TEXT, BG, "%c   %c%d", ctx->last_stone == CELL_X ? 'X' : 'O',
                  'A' + ctx->last_col, ctx->last_row + 1);
        else paint(ui, 53, 8, TEXT, BG, "X đi trước");
        paint(ui, 53, 11, FOG, BG, "LUẬT CHƠI");
        paint(ui, 53, 13, TEXT, BG, "5 quân liền hàng");
        paint(ui, 53, 14, TEXT, BG, "là thắng.");
        paint(ui, 53, 16, TEXT, BG, "Hết giờ là thua.");
        paint(ui, 53, 18, FOG, BG, "Giờ tính cả ván.");
    }
    controls(ctx);
}
