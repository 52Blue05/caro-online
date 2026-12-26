/* Nút và phím tắt gọi chung lệnh với CLI. Click bàn cờ gửi tọa độ đã ánh xạ. */
#include "tui.h"
#include <stdio.h>
#include <string.h>

/* Chuyển thao tác thành lệnh dùng chung với CLI. */
static void command(client_ctx_t *ctx, const char *text) {
    char line[160];
    bool running = true;
    snprintf(line, sizeof(line), "%s", text);
    client_dispatch_user_input(ctx, line, &running);
    if (!running) ctx->ui->quit = true;
}

/* Kiểm tra ô và gửi nước đi của người chơi. */
void tui_place(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    if (ctx->state != CLI_STATE_IN_GAME || ui->confirm || ui->move_sent) return;
    if (ctx->current_turn != ctx->my_stone) {
        tui_note(ui, "Chờ đối thủ đi quân.");
    } else if (ctx->board[ui->row][ui->col] != CELL_EMPTY) {
        tui_note(ui, "Ô này đã có quân.");
    } else {
        char coords[24];
        snprintf(coords, sizeof(coords), "%d %d", ui->row, ui->col);
        client_move(ctx, coords);
        ui->move_sent = ctx->move_pending;
        tui_note(ui, ui->move_sent ? "Đang xác nhận nước đi..." : "Không gửi được nước đi.");
    }
}

/* Gửi thông tin đăng ký hoặc đăng nhập. */
static void credentials(client_ctx_t *ctx, bool login) {
    terminal_ui_t *ui = ctx->ui;
    if (ctx->logged_in || ctx->last_pending_cmd != CMD_UNKNOWN) return;
    if (!ui->name[0] || !ui->password[0]) {
        ui->password_focus = ui->name[0] != 0;
        tui_note(ui, "Nhập tên và mật khẩu trước.");
        return;
    }
    char line[128];
    snprintf(line, sizeof(line), "%s %s %s", login ? "login" : "register", ui->name, ui->password);
    command(ctx, line);
}

/* Đặt con trỏ vào trang chứa người chơi đã chọn. */
static void select_player(terminal_ui_t *ui, int index) {
    if (index < 0) index = 0;
    if (index >= ui->players_count && ui->players_count) index = ui->players_count - 1;
    ui->selected = ui->players_count ? index : 0;
    ui->page = ui->selected / PAGE_SIZE;
}

/* Xử lý thao tác bấm nút theo màn hình hiện tại. */
void tui_action(client_ctx_t *ctx, action_t action, int index) {
    terminal_ui_t *ui = ctx->ui;
    ui->dirty = true;
    if (action == A_EXIT && ctx->state != CLI_STATE_IN_GAME) {
        ui->quit = true;
        return;
    }
    if (action == A_BACK) {
        ui->ranking = ui->result = false;
        tui_note(ui, "");
        return;
    }
    if (!ctx->logged_in) {
        switch (action) {
            case A_NAME: ui->password_focus = false; break;
            case A_PASSWORD: ui->password_focus = true; break;
            case A_LOGIN: credentials(ctx, true); break;
            case A_REGISTER: credentials(ctx, false); break;
            default: break;
        }
    } else if (ctx->state == CLI_STATE_IN_GAME) {
        switch (action) {
            case A_DRAW: command(ctx, "draw"); break;
            case A_DRAW_YES: command(ctx, "accept_draw"); break;
            case A_DRAW_NO: command(ctx, "decline_draw"); break;
            case A_RESIGN: ui->confirm = true; break;
            case A_CANCEL: ui->confirm = false; break;
            case A_CONFIRM:
                if (ui->confirm) command(ctx, "resign");
                ui->confirm = false;
                break;
            default: break;
        }
    } else if (ctx->state == CLI_STATE_IN_INVITE && ctx->pending_invite_id) {
        if (action == A_ACCEPT) command(ctx, "accept");
        if (action == A_DECLINE) command(ctx, "decline");
    } else if (ctx->state == CLI_STATE_IN_LOBBY && !ui->result && !ui->ranking) {
        switch (action) {
            case A_REFRESH: command(ctx, "online"); break;
            case A_RANK:
                ui->ranking = true;
                ui->leaders_count = 0;
                command(ctx, "rank 10");
                break;
            case A_PREV: select_player(ui, (ui->page - 1) * PAGE_SIZE); break;
            case A_NEXT: select_player(ui, (ui->page + 1) * PAGE_SIZE); break;
            case A_CHALLENGE:
                if (index >= 0 && index < ui->players_count && ctx->last_pending_cmd == CMD_UNKNOWN) {
                    char line[64];
                    snprintf(line, sizeof(line), "challenge %s", ui->players[index]);
                    command(ctx, line);
                }
                break;
            default: break;
        }
    }
}

/* Sửa ô tên đăng nhập hoặc mật khẩu. */
static void edit_field(client_ctx_t *ctx, int key) {
    terminal_ui_t *ui = ctx->ui;
    if (ctx->last_pending_cmd != CMD_UNKNOWN) return;
    char *field = ui->password_focus ? ui->password : ui->name;
    size_t n = strlen(field);
    size_t limit = ui->password_focus ? sizeof(ui->password) : sizeof(ui->name);
    if (key == '\t') ui->password_focus = !ui->password_focus;
    else if (key == '\r' || key == '\n') {
        if (!ui->password_focus) ui->password_focus = true;
        else credentials(ctx, true);
    } else if (key == 127 || key == 8) {
        if (n) field[n - 1] = 0;
    } else if (key >= 33 && key <= 126 && n + 1 < limit) {
        field[n] = (char)key;
        field[n + 1] = 0;
    }
}

/* Xử lý phím tắt theo trạng thái của người chơi. */
void tui_key(client_ctx_t *ctx, int key) {
    terminal_ui_t *ui = ctx->ui;
    bool enter = key == '\r' || key == '\n';
    ui->dirty = true;
    if (key == 4) { ui->quit = true; return; }
    if (ui->small) return;
    if (!ctx->logged_in) {
        edit_field(ctx, key);
    } else if (ui->result || ui->ranking) {
        if (enter || key == 'b') tui_action(ctx, A_BACK, 0);
    } else if (ctx->state == CLI_STATE_IN_GAME) {
        if (ui->confirm) {
            if (key == 'y') tui_action(ctx, A_CONFIRM, 0);
            else if (key == 'n') tui_action(ctx, A_CANCEL, 0);
        } else if (key == KEY_UP && ui->row > 0) ui->row--;
        else if (key == KEY_DOWN && ui->row < CARO_BOARD_SIZE - 1) ui->row++;
        else if (key == KEY_LEFT && ui->col > 0) ui->col--;
        else if (key == KEY_RIGHT && ui->col < CARO_BOARD_SIZE - 1) ui->col++;
        else if (enter || key == ' ') tui_place(ctx);
        else if (key == 'r') tui_action(ctx, A_RESIGN, 0);
        else if (key == 'd') tui_action(ctx, A_DRAW, 0);
        else if (ctx->draw_offered_to_me && (key == 'y' || key == 'n'))
            tui_action(ctx, key == 'y' ? A_DRAW_YES : A_DRAW_NO, 0);
    } else if (key == 'q') ui->quit = true;
    else if (ctx->state == CLI_STATE_IN_INVITE) {
        if (key == 'y' || enter) tui_action(ctx, A_ACCEPT, 0);
        if (key == 'n') tui_action(ctx, A_DECLINE, 0);
    } else if (key == KEY_DOWN) select_player(ui, ui->selected + 1);
    else if (key == KEY_UP) select_player(ui, ui->selected - 1);
    else if (enter) tui_action(ctx, A_CHALLENGE, ui->selected);
    else if (key == 't') tui_action(ctx, A_RANK, 0);
    else if (key == 'f') tui_action(ctx, A_REFRESH, 0);
}
