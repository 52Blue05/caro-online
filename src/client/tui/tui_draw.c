/* Single fixed screen. Hit boxes use terminal columns, not UTF-8 byte offsets. */
#include "tui.h"
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define ACCENT (COLOR_PAIR(1) | A_BOLD)
#define GOLD   (COLOR_PAIR(2) | A_BOLD)
#define GOOD   (COLOR_PAIR(3) | A_BOLD)
#define DANGER (COLOR_PAIR(4) | A_BOLD)

/* Vẽ nhãn văn bản hỗ trợ tiếng Việt tại vị trí chỉ định. */
static void label(struct tui *u, int y, int x, int style, const char *fmt, ...) {
    char text[256];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    wchar_t line[256];
    size_t n = mbstowcs(line, text, 255);
    if (n == (size_t)-1) return;
    line[n] = L'\0';
    attrset(style);
    mvaddnwstr(u->top + y, u->left + x, line, u->width - x - 1);
    attrset(A_NORMAL);
}

/* Lưu vùng bấm và hành động của mục vừa vẽ. */
static void hit(struct tui *u, int y, int x, int action) {
    if (u->hit_count >= (int)(sizeof(u->hits) / sizeof(u->hits[0]))) return;
    int start = u->left + x;
    u->hits[u->hit_count++] = (struct hit){ u->top + y, start, getcurx(stdscr) - start, action };
}

/* Vẽ nút, làm nổi mục đang chọn và đăng ký vùng bấm. */
static void button(struct tui *u, int y, int x, int action, int style, const char *text) {
    label(u, y, x, style | (u->focus == action ? A_REVERSE : 0), "[ %s ]", text);
    hit(u, y, x, action);
}

/* Vẽ ô nhập liệu và hiển thị phần cuối khi nội dung quá dài. */
static void field(struct tui *u, int y, int x, int action, int size, const char *value) {
    size_t n = strlen(value);
    const char *end = n > (size_t)size ? value + n - size : value;
    label(u, y, x, u->focus == action ? ACCENT | A_REVERSE : A_REVERSE, " %-*s ", size, end);
    hit(u, y, x, action);
}

/* Vẽ màn hình đăng nhập, đăng ký và che mật khẩu. */
static void login(struct tui *u) {
    int x = (u->width - 36) / 2;
    char mask[sizeof(u->pass)] = {0};
    memset(mask, '*', strlen(u->pass));
    label(u, 4, x, ACCENT, "X  O    CARO ONLINE");
    label(u, 5, x, A_DIM, "15 × 15    /    5 quân liên tiếp");
    label(u, 8, x, A_BOLD, "Tài khoản");
    field(u, 9, x, USERNAME, 34, u->user);
    label(u, 11, x, A_BOLD, "Mật khẩu");
    field(u, 12, x, PASSWORD, 34, mask);
    button(u, 15, x, LOGIN, GOOD, "Đăng nhập");
    button(u, 15, x + 16, REGISTER, ACCENT, "Đăng ký");
    button(u, 15, x + 29, QUIT, DANGER, "Thoát");
    label(u, 18, x, A_DIM, "Dùng ký tự ASCII, không có dấu cách.");
}

/* Vẽ số trang và nút chuyển trang khi danh sách dài. */
static void pages(struct tui *u, int n) {
    if (n <= VIEW_ROWS) return;
    if (u->offset > 0) button(u, 17, 2, PREV, ACCENT, "Trước");
    label(u, 17, 18, A_DIM, "Trang %d / %d", u->offset / VIEW_ROWS + 1, (n+VIEW_ROWS-1) / VIEW_ROWS);
    if (u->offset + VIEW_ROWS < n) button(u, 17, u->width-11, NEXT, ACCENT, "Sau");
}

/* Vẽ sảnh, lời mời, bảng xếp hạng hoặc lịch sử theo trạng thái hiện tại. */
static void lobby(client_ctx_t *ctx) {
    struct tui *u = ctx->ui;
    label(u, 2, 2, GOOD, "%d điểm    %d thắng    %d hòa    %d thua",
          ctx->points, ctx->wins, ctx->draws, ctx->losses);
    if (ctx->state == CLI_STATE_IN_INVITE) {
        if (ctx->pending_invite_id) {
            label(u, 7, 3, GOLD, "LỜI MỜI THÁCH ĐẤU");
            label(u, 9, 3, A_BOLD, "%.31s mời bạn chơi.", ctx->pending_user);
            button(u, 12, 3, ACCEPT, GOOD, "Chấp nhận");
            button(u, 12, 21, DECLINE, DANGER, "Từ chối");
        } else {
            label(u, 7, 3, GOLD, "ĐÃ GỬI LỜI MỜI");
            label(u, 9, 3, A_BOLD, "Đang chờ %.31s trả lời…", ctx->pending_user);
        }
        button(u, 19, 2, QUIT, DANGER, "Thoát");
    } else if (u->view == RANKING) {
        label(u, 4, 2, GOLD, "XẾP HẠNG   /   TOP 10");
        label(u, 5, 2, A_DIM, "  #  Người chơi           Điểm    T    H    B");
        for (int i = 0; i < u->rank_count; ++i)
            label(u, 6+i, 2, i == 0 ? GOLD : A_NORMAL, "%s", u->ranking[i]);
        button(u, 19, 2, BACK, ACCENT, "Về sảnh");
    } else if (u->view == HISTORY) {
        label(u, 4, 2, GOLD, "Mã ván");
        field(u, 4, 10, LOG_ID, 10, u->log_id);
        button(u, 4, 24, LOOKUP, ACCENT, "Tra cứu");
        label(u, 5, 2, A_BOLD, "%s", u->history_id ? u->history_title : "Nhập mã ván để xem lịch sử.");
        if (u->history_id && !u->history_count) label(u, 7, 2, A_DIM, "Ván này chưa có nước đi.");
        for (int i = 0; i < VIEW_ROWS && u->offset + i < u->history_count; ++i)
            label(u, 6+i, 2, A_NORMAL, "%s", u->history[u->offset+i]);
        pages(u, u->history_count);
        button(u, 19, 2, BACK, ACCENT, "Về sảnh");
    } else {
        label(u, 4, 2, A_BOLD, "SẢNH   /   Chọn người đang rảnh để mời");
        if (!u->player_count) label(u, 8, 2, A_DIM, "Đang chờ người chơi khác đăng nhập…");
        for (int i = 0; i < VIEW_ROWS && u->offset+i < u->player_count; ++i) {
            int index = u->offset + i;
            const struct player *p = &u->players[index];
            int style = p->free ? (u->focus == PLAYER + index ? GOOD | A_REVERSE : GOOD) : A_DIM;
            label(u, 6+i, 2, style, " %-31s  %s ", p->name, p->free ? "[ Mời ]" : "Đang bận");
            if (p->free) hit(u, 6+i, 2, PLAYER + index);
        }
        pages(u, u->player_count);
        button(u, 19, 1, REFRESH, ACCENT, "Làm mới");
        button(u, 19, 13, RANK, GOLD, "Xếp hạng");
        button(u, 19, 26, HISTORY_TAB, ACCENT, "Lịch sử");
        button(u, 19, 38, QUIT, DANGER, "Thoát");
    }
}

/* Tô đỏ đồng hồ ở mười giây cuối của bên đang đi. */
static void draw_clock(client_ctx_t *ctx, int x, char stone, int seconds) {
    bool active = ctx->clock.active == stone;
    int style = active ? (seconds <= 10 ? DANGER : GOOD) : A_NORMAL;
    label(ctx->ui, 19, x, style, "%c %c  %02d:%02d", active ? '>' : ' ', stone, seconds/60, seconds%60);
}

/* Vẽ bàn cờ, đánh dấu nước cuối và lưu gốc bàn để xác định ô bấm. */
static void board(client_ctx_t *ctx) {
    struct tui *u = ctx->ui;
    int gx = (u->width - CARO_BOARD_SIZE * CELL_WIDTH) / 2 + 1;
    u->grid_y = u->top + 4;
    u->grid_x = u->left + gx;
    bool mine = ctx->current_turn == ctx->my_stone;
    label(u, 1, 1, A_BOLD, "#%u  %c %.14s   /   %c %.14s", ctx->current_game_id,
          ctx->my_stone == CELL_X ? 'X' : 'O', ctx->username,
          ctx->opp_stone == CELL_X ? 'X' : 'O', ctx->opponent_name);
    label(u, 2, 1, mine ? GOOD : GOLD, "%s", ctx->move_pending ? "Đang gửi…" :
          mine ? "Đến lượt bạn" : "Chờ đối thủ");
    if (ctx->last_seq) label(u, 2, 22, A_BOLD, "Nước %u   %c %c%d", ctx->last_seq,
        ctx->last_stone == CELL_X ? 'X' : 'O', 'A'+ctx->last_col, ctx->last_row+1);
    for (int c = 0; c < CARO_BOARD_SIZE; ++c)
        label(u, 3, gx+c*CELL_WIDTH, c == u->col ? ACCENT : A_DIM, " %c ", 'A'+c);
    for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
        label(u, 4+r, gx-3, r == u->row ? ACCENT : A_DIM, "%2d", r+1);
        for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
            bool last = r == ctx->last_row && c == ctx->last_col;
            caro_cell_t cell = ctx->board[r][c];
            int style = cell == CELL_X ? ACCENT : cell == CELL_O ? GOLD : A_DIM;
            if (r == u->row && c == u->col) style = (style & ~A_DIM) | A_REVERSE;
            label(u, 4+r, gx+c*CELL_WIDTH, style, last ? "[%s]" : " %s ",
                  cell == CELL_X ? "X" : cell == CELL_O ? "O" : "·");
        }
    }
    if (ctx->clock.active) {
        draw_clock(ctx, gx, 'X', ctx->clock.x_seconds);
        draw_clock(ctx, gx + 24, 'O', ctx->clock.o_seconds);
    }
    if (u->confirming) {
        label(u, 20, 1, DANGER, "Đầu hàng?");
        button(u, 20, 15, CONFIRM, DANGER, "Xác nhận");
        button(u, 20, 31, CANCEL, ACCENT, "Quay lại");
    } else if (ctx->draw_offered_to_me) {
        label(u, 20, 1, GOLD, "Đề nghị hòa");
        button(u, 20, 15, AGREE, GOOD, "Đồng ý");
        button(u, 20, 30, REFUSE, DANGER, "Từ chối");
    } else {
        if (ctx->draw_offered_by_me) label(u, 20, 1, GOLD, "Đã xin hòa");
        else button(u, 20, 1, DRAW, ACCENT, "Xin hòa");
        button(u, 20, 16, RESIGN, DANGER, "Đầu hàng");
        label(u, 20, 32, A_DIM, "Chọn  %c%d", 'A'+u->col, u->row+1);
    }
}

/* Căn giao diện theo kích thước terminal và vẽ lại màn hình hiện tại. */
void tui_draw(client_ctx_t *ctx) {
    struct tui *u = ctx->ui;
    erase();
    curs_set(0);
    u->hit_count = 0;
    u->small = COLS < UI_MIN_WIDTH || LINES < UI_HEIGHT;
    if (u->small) {
        mvaddnstr(0, 0, "Caro: resize to 52 x 23", COLS > 1 ? COLS-1 : 0);
        refresh();
        return;
    }
    u->width = COLS > 68 ? 68 : COLS;
    u->top = (LINES - UI_HEIGHT) / 2;
    u->left = (COLS - u->width) / 2;
    label(u, 0, 1, ACCENT, "CARO  /  ONLINE");
    label(u, 0, u->width - 24, A_BOLD, "%22.22s", ctx->logged_in ? ctx->username : "IT4062");
    if (!ctx->logged_in) login(u);
    else if (ctx->state == CLI_STATE_IN_GAME) board(ctx);
    else lobby(ctx);
    label(u, 21, 1, GOLD, "%s", ctx->notice);
    if (ctx->state == CLI_STATE_IN_GAME)
        label(u, 22, 1, A_DIM, "%s", u->mouse ? "Click ô hoặc dùng ↑ ↓ ← → và Enter   •   Tab" :
              "↑ ↓ ← → chọn ô   •   Enter đặt quân   •   Tab");
    else label(u, 22, 1, A_DIM, "%s", u->mouse ? "Click để chọn   •   Tab / Enter   •   Esc" :
               "Tab chọn mục   •   Enter xác nhận   •   Esc");
    /* A message may remove a control while it has keyboard focus. */
    bool found = false;
    for (int i = 0; i < u->hit_count; ++i) {
        struct hit *h = &u->hits[i];
        if (h->action != u->focus) continue;
        found = true;
        const char *s = u->focus == PASSWORD ? u->pass : u->focus == USERNAME ? u->user :
                        u->focus == LOG_ID ? u->log_id : NULL;
        if (s) {
            int pos = (int)strlen(s) + 1;
            move(h->y, h->x + (pos < h->width ? pos : h->width-1));
            curs_set(1);
        }
    }
    if (!found) u->focus = NONE;
    refresh();
}
