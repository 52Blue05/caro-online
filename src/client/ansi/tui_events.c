/* Dữ liệu riêng của giao diện. Trạng thái phiên và bàn cờ vẫn do events.c xử lý. */
#include "tui.h"
#include <stdio.h>
#include <string.h>

/* Lưu thông báo và đánh dấu cần vẽ lại. */
void tui_note(terminal_ui_t *ui, const char *text) {
    snprintf(ui->hint, sizeof(ui->hint), "%s", text);
    ui->dirty = true;
}

/* Chuyển thông báo chung đến giao diện ANSI. */
void tui_notice(client_ctx_t *ctx, const char *text) {
    tui_note(ctx->ui, text);
}

/* Cập nhật danh sách người có thể mời. */
static void online(client_ctx_t *ctx, const protocol_msg_t *m) {
    terminal_ui_t *ui = ctx->ui;
    ui->players_count = 0;
    for (int i = 3; i < m->token_count && ui->players_count < 64; i++) {
        const char *name = m->tokens[i], *state = strrchr(name, ':');
        if (!state || strcmp(state, ":LOBBY")) continue;
        size_t n = (size_t)(state - name);
        if (!n || n >= sizeof(ui->players[0])) continue;
        char user[32];
        memcpy(user, name, n);
        user[n] = 0;
        if (!client_strcasecmp(user, ctx->username)) {
            if (ctx->state == CLI_STATE_IN_INVITE && ctx->pending_invite_id) {
                ctx->pending_invite_id = 0;
                ctx->state = CLI_STATE_IN_LOBBY;
                tui_note(ui, "Lời mời không còn hiệu lực.");
            }
            continue;
        }
        strcpy(ui->players[ui->players_count++], user);
    }
    if (ui->selected >= ui->players_count) ui->selected = 0;
    ui->page = ui->selected / PAGE_SIZE;
}

/* Hiện kết quả và dừng đồng hồ sau khi nhận GAME_OVER. */
static void finish(client_ctx_t *ctx, const protocol_msg_t *m) {
    terminal_ui_t *ui = ctx->ui;
    if (m->token_count < 5 || m->game_id != ui->game_id) return;
    bool won = !client_strcasecmp(m->tokens[3], ctx->username);
    const char *title = !strcmp(m->tokens[2], "DRAW") ? "HÒA" :
                        !strcmp(m->tokens[2], "ABORTED") ? "ĐÃ HỦY" : won ? "BẠN THẮNG" : "BẠN THUA";
    const char *reason = m->tokens[4];
    if (!strcmp(reason, "TIMEOUT")) {
        if (ctx->current_turn == CELL_X) ctx->clock.x_seconds = 0;
        else ctx->clock.o_seconds = 0;
        reason = won ? "Đối thủ hết giờ" : "Bạn đã hết giờ";
    } else if (!strcmp(reason, "RESIGNATION")) reason = "Đầu hàng";
    else if (!strcmp(reason, "FIVE_IN_A_ROW")) reason = "Năm quân liên tiếp";
    else if (!strcmp(reason, "DISCONNECT")) reason = "Mất kết nối";
    else if (!strcmp(reason, "MUTUAL_AGREEMENT")) reason = "Hai bên đồng ý";
    else if (!strcmp(reason, "BOARD_FULL")) reason = "Bàn cờ đã đầy";
    snprintf(ui->hint, sizeof(ui->hint), "%s  /  %.80s", title, reason);
    ui->result = true;
    ui->confirm = false;
    ctx->clock.active = '-';
}

/* Cập nhật phần riêng của giao diện trước khi xử lý trạng thái chung. */
void tui_event(client_ctx_t *ctx, const protocol_msg_t *m) {
    terminal_ui_t *ui = ctx->ui;
    ui->dirty = true;
    switch (m->cmd) {
        case CMD_ONLINE_LIST: online(ctx, m); break;
        case CMD_LEADERBOARD_HDR: ui->leaders_count = 0; break;
        case CMD_LEADERBOARD_ROW:
            if (ui->leaders_count < PAGE_SIZE)
                ui->leaders[ui->leaders_count++] = m->data.leaderboard_row;
            break;
        case CMD_LEADERBOARD_END:
        case CMD_GAME_LOG_HDR:
        case CMD_GAME_LOG_MOVE:
        case CMD_GAME_LOG_END: break;
        case CMD_OK:
            if (ctx->last_pending_cmd == CMD_REGISTER)
                tui_note(ui, "Đã tạo tài khoản. Bấm Đăng nhập để chơi.");
            else {
                if (ctx->last_pending_cmd == CMD_LOGIN) memset(ui->password, 0, sizeof(ui->password));
                tui_note(ui, "");
            }
            break;
        case CMD_CHALLENGE_REQ:
            ui->ranking = ui->result = false;
            tui_note(ui, "");
            break;
        case CMD_GAME_START:
            ui->row = ui->col = CARO_BOARD_SIZE / 2;
            ui->confirm = ui->result = ui->ranking = ui->move_sent = false;
            ui->game_id = m->game_id;
            tui_note(ui, "");
            break;
        case CMD_MOVE_ACK:
        case CMD_MOVE_BROADCAST:
            ui->move_sent = false;
            tui_note(ui, "");
            break;
        case CMD_GAME_OVER: finish(ctx, m); break;
        case CMD_DRAW_RESP: tui_note(ui, "Đối thủ từ chối hòa."); break;
        case CMD_ERR: ui->move_sent = false; break;
        case CMD_OFFER_DRAW:
        case CMD_STATS_UPDATE: break;
        default: break;
    }
}
