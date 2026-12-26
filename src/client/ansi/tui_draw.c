/* Các màn hình ngoài ván. Cùng tọa độ dùng để vẽ nút và nhận click. */
#include "tui_draw.h"
#include <string.h>
#include <stdarg.h>
#include <stdio.h>

/* Nhãn tiếng Việt dùng UTF-8 dựng sẵn. Không in mã điều khiển từ tên người chơi. */
static int cells(const char *s) {
    int width = 0;
    while (*s) if (((unsigned char)*s++ & 0xc0) != 0x80) width++;
    return width;
}

/* In văn bản đúng độ rộng và màu của vùng vẽ. */
void paint(const terminal_ui_t *ui, int x, int y, int fg, int bg, const char *fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    printf("\033[%d;%dH\033[38;5;%d;48;5;%dm", ui->top + y, ui->left + x, fg, bg);
    for (const unsigned char *p = (const unsigned char *)buf; *p; p++) {
        if ((*p & 0xc0) != 0x80 && x++ > ui->width) break;
        putchar(*p < 32 || *p == 127 ? '?' : *p);
    }
}

/* Lưu vị trí nhận chuột cho thao tác tương ứng. */
static void target(terminal_ui_t *ui, int x, int y, int width, action_t action, int index) {
    if (ui->count < (int)(sizeof(ui->targets) / sizeof(ui->targets[0])))
        ui->targets[ui->count++] = (hit_t){x, y, width, action, index};
}

/* Vẽ nút và đăng ký vùng bấm. */
void button(terminal_ui_t *ui, int x, int y, int color, const char *text, action_t action) {
    paint(ui, x, y, color == PANEL ? TEXT : INK, color, "  %s  ", text);
    target(ui, x, y, cells(text) + 4, action, 0);
}

/* Vẽ ô nhập đang được chọn. */
static void field(terminal_ui_t *ui, int x, int y, action_t act, const char *text, bool focus) {
    int skip = strlen(text) > 31 ? (int)strlen(text) - 31 : 0;
    paint(ui, x, y, focus ? MINT : TEXT, PANEL, " %s %-32s ", focus ? ">" : " ", text + skip);
    target(ui, x, y, 36, act, 0);
}

/* Vẽ màn hình đăng ký và đăng nhập. */
static void login(terminal_ui_t *ui) {
    int x = (ui->width - 36) / 2 + 1;
    char mask[64] = {0};
    memset(mask, '*', strlen(ui->password));
    paint(ui, x, 4, MINT, BG, "X  O    C  A  R  O    /    15 × 15");
    paint(ui, x, 6, TEXT, BG, "Đăng nhập hoặc tạo tài khoản");
    paint(ui, x, 8, FOG, BG, "Tên người chơi");
    field(ui, x, 9, A_NAME, ui->name, !ui->password_focus);
    paint(ui, x, 11, FOG, BG, "Mật khẩu");
    field(ui, x, 12, A_PASSWORD, mask, ui->password_focus);
    button(ui, x, 15, MINT, "Đăng nhập", A_LOGIN);
    button(ui, x + 16, 15, GOLD, "Đăng ký", A_REGISTER);
    paint(ui, x, 17, FOG, BG, "Tab chuyển ô  /  Enter đăng nhập");
    button(ui, x, 19, PANEL, "Thoát", A_EXIT);
}

/* Vẽ danh sách đối thủ và các lời mời. */
static void lobby(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    paint(ui, 3, 3, TEXT, BG, "%.18s  /  %d điểm", ctx->username, ctx->points);
    paint(ui, 3, 4, FOG, BG, "Thắng %d     Hòa %d     Thua %d", ctx->wins, ctx->draws, ctx->losses);
    if (ctx->state == CLI_STATE_IN_INVITE) {
        bool incoming = ctx->pending_invite_id != 0;
        paint(ui, 3, 8, GOLD, BG, incoming ? "LỜI MỜI TỪ" : "ĐANG CHỜ PHẢN HỒI TỪ");
        paint(ui, 3, 10, TEXT, BG, "%s", ctx->pending_user);
        if (incoming) {
            button(ui, 3, 13, MINT, "Nhận lời [Y]", A_ACCEPT);
            button(ui, 23, 13, PANEL, "Từ chối [N]", A_DECLINE);
        }
    } else {
        paint(ui, 3, 6, MINT, BG, "SẴN SÀNG  /  %d", ui->players_count);
        paint(ui, 27, 6, FOG, BG, "Bấm tên để mời đấu");
        int first = ui->page * PAGE_SIZE;
        if (!ui->players_count) paint(ui, 3, 9, TEXT, BG, "Đang chờ người chơi khác đăng nhập...");
        for (int i = first; i < ui->players_count && i < first + PAGE_SIZE; i++) {
            int y = 7 + i - first, bg = ui->selected == i ? ACTIVE : PANEL;
            paint(ui, 3, y, TEXT, bg, "  %-31s    Mời đấu  ", ui->players[i]);
            target(ui, 3, y, 46, A_CHALLENGE, i);
        }
        if (first > 0) button(ui, 3, 17, PANEL, "< Trước", A_PREV);
        if (first + PAGE_SIZE < ui->players_count) button(ui, 18, 17, PANEL, "Sau >", A_NEXT);
        button(ui, 3, 19, MINT, "Làm mới [F]", A_REFRESH);
        button(ui, 20, 19, GOLD, "Top 10 [T]", A_RANK);
    }
    button(ui, 37, 19, PANEL, "Thoát [Q]", A_EXIT);
    paint(ui, 3, 23, FOG, BG, "Chuột trái  /  ↑ ↓ chọn  /  Enter xác nhận");
}

/* Vẽ bảng xếp hạng mười người dẫn đầu. */
static void ranking(terminal_ui_t *ui) {
    paint(ui, 3, 4, GOLD, BG, "HẠNG   TÊN                 ĐIỂM   T    H    B");
    for (int i = 0; i < ui->leaders_count; i++) {
        proto_leaderboard_row_t *r = &ui->leaders[i];
        paint(ui, 3, 6 + i, TEXT, i % 2 ? PANEL : BG, " %2u    %-17.17s %6u %4u %4u %4u",
              r->rank, r->username, r->points, r->wins, r->draws, r->losses);
    }
    button(ui, 3, 19, MINT, "Về sảnh [Enter]", A_BACK);
}

/* Vẽ màn hình tương ứng với trạng thái phiên. */
void tui_draw(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    ui->count = 0;
    ui->small = ui->cols < 54 || ui->rows < UI_ROWS;
    if (ui->small) {
        fputs("\033[0m\033[2J\033[HResize terminal: min 54 x 23", stdout);
        return;
    }
    ui->width = ui->cols >= 78 ? 76 : 52;
    ui->left = (ui->cols - ui->width) / 2;
    ui->top = (ui->rows - UI_ROWS) / 2;
    for (int y = 1; y <= UI_ROWS; y++)
        paint(ui, 1, y, TEXT, y == 1 ? PANEL : BG, "%*s", ui->width, "");
    paint(ui, 2, 1, MINT, PANEL, " CARO  /  ONLINE ");
    if (ctx->state == CLI_STATE_IN_GAME || ui->result) {
        draw_match(ctx);
        return;
    }
    const char *title = !ctx->logged_in ? "Tài khoản" : ui->ranking ? "Xếp hạng" : "Sảnh đấu";
    paint(ui, ui->width - 12, 1, TEXT, PANEL, "%s", title);
    if (!ctx->logged_in) login(ui);
    else if (ui->ranking) ranking(ui);
    else lobby(ctx);
    if (!ui->ranking) paint(ui, 3, 21, GOLD, BG, "%s", ui->hint);
}
