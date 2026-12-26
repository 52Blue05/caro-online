/* ncursesw only owns the terminal. Both clients use the same TCP and game logic. */
#include "tui.h"
#include <locale.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Khởi tạo ncursesw và bật thao tác chuột, bàn phím trên terminal. */
bool tui_start(client_ctx_t *ctx) {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO)) {
        fputs("--tui needs an interactive terminal. Use docker exec -it or omit --tui.\n", stderr);
        return false;
    }
    if (!setlocale(LC_ALL, "") || MB_CUR_MAX == 1) setlocale(LC_ALL, "C.UTF-8");
    struct tui *ui = calloc(1, sizeof(*ui));
    if (!ui) return false;
    ui->screen = newterm(NULL, stdout, stdin);
    if (!ui->screen) {
        free(ui);
        fputs("Cannot initialize ncursesw. Set TERM=xterm-256color or use the CLI.\n", stderr);
        return false;
    }
    ctx->ui = ui;
    cbreak();
    noecho();
    keypad(stdscr, TRUE);
    nodelay(stdscr, TRUE);
    set_escdelay(60);
    mouseinterval(0);
    ui->mouse = (mousemask(BUTTON1_PRESSED, NULL) & BUTTON1_PRESSED) != 0;
    if (has_colors()) {
        start_color();
        use_default_colors();
        init_pair(1, COLOR_CYAN, -1);
        init_pair(2, COLOR_YELLOW, -1);
        init_pair(3, COLOR_GREEN, -1);
        init_pair(4, COLOR_RED, -1);
    }
    ui->focus = USERNAME;
    tui_draw(ctx);
    return true;
}

/* Khôi phục terminal và giải phóng bộ nhớ giao diện. */
void tui_end(client_ctx_t *ctx) {
    struct tui *ui = ctx->ui;
    mousemask(0, NULL);
    curs_set(1);
    endwin();
    delscreen(ui->screen);
    free(ui);
    ctx->ui = NULL;
}

/* Chuyển màn hình và đặt lại trang, mục chọn cùng trạng thái xác nhận. */
static void show_view(struct tui *ui, enum view view) {
    ui->view = view;
    ui->focus = NONE;
    ui->offset = 0;
    ui->confirming = false;
}

/* Lọc danh sách trực tuyến để hiển thị đối thủ và trạng thái của họ. */
static void update_players(client_ctx_t *ctx, const protocol_msg_t *msg) {
    struct tui *ui = ctx->ui;
    ui->player_count = 0;
    for (int i = 3; i < msg->token_count; ++i) {
        const char *item = msg->tokens[i], *sep = strrchr(item, ':');
        if (!sep || sep == item || sep - item >= 32 || !strcmp(sep + 1, "IDLE")) continue;
        struct player *p = &ui->players[ui->player_count];
        size_t len = (size_t)(sep - item);
        memcpy(p->name, item, len);
        p->name[len] = '\0';
        if (client_strcasecmp(p->name, ctx->username) == 0) continue;
        p->free = !strcmp(sep + 1, "LOBBY");
        ++ui->player_count;
    }
    if (ui->view == LOBBY && ui->offset >= ui->player_count) ui->offset = 0;
    if (ui->focus >= PLAYER) ui->focus = NONE;
}

/* Cập nhật giao diện trước khi bộ xử lý chung áp dụng phản hồi máy chủ. */
void tui_event(client_ctx_t *ctx, const protocol_msg_t *msg) {
    struct tui *ui = ctx->ui;
    switch (msg->cmd) {
        case CMD_OK:
            ctx->notice[0] = '\0';
            if (ctx->last_pending_cmd == CMD_LOGIN) {
                memset(ui->pass, 0, sizeof(ui->pass));
                show_view(ui, LOBBY);
            } else if (ctx->last_pending_cmd == CMD_REGISTER) {
                ui->focus = LOGIN;
            } else if (ctx->last_pending_cmd == CMD_CHALLENGE) {
                show_view(ui, LOBBY);
            }
            break;
        case CMD_ONLINE_LIST:
            update_players(ctx, msg);
            break;
        case CMD_CHALLENGE_REQ:
        case CMD_GAME_START:
            show_view(ui, LOBBY);
            ui->row = ui->col = CARO_BOARD_SIZE / 2;
            ctx->notice[0] = '\0';
            break;
        case CMD_OFFER_DRAW:
            ui->confirming = false;
            ui->focus = NONE;
            ctx->notice[0] = '\0';
            break;
        case CMD_MOVE_ACK:
        case CMD_MOVE_BROADCAST:
            ctx->notice[0] = '\0';
            break;
        case CMD_GAME_OVER: {
            show_view(ui, LOBBY);
            const char *result = !strcmp(msg->tokens[2], "DRAW") ? "Hòa" :
                                 !strcmp(msg->tokens[2], "ABORTED") ? "Đã hủy" :
                                 !client_strcasecmp(msg->tokens[3], ctx->username) ? "Bạn thắng" : "Bạn thua";
            const char *reason = msg->tokens[4];
            if (!strcmp(reason, "TIMEOUT")) reason = "Hết giờ";
            else if (!strcmp(reason, "FIVE_IN_A_ROW")) reason = "5 quân liên tiếp";
            else if (!strcmp(reason, "BOARD_FULL")) reason = "Bàn đầy";
            else if (!strcmp(reason, "MUTUAL_AGREEMENT")) reason = "Hai bên đồng ý";
            else if (!strcmp(reason, "RESIGNATION")) reason = "Đầu hàng";
            else if (!strcmp(reason, "DISCONNECT")) reason = "Mất kết nối";
            client_notice(ctx, "Ván #%u  •  %s  •  %s", msg->game_id, result, reason);
            break;
        }
        case CMD_LEADERBOARD_HDR:
            ui->rank_count = 0;
            ctx->notice[0] = '\0';
            break;
        case CMD_LEADERBOARD_ROW:
            if (ui->rank_count < VIEW_ROWS) {
                const proto_leaderboard_row_t *r = &msg->data.leaderboard_row;
                snprintf(ui->ranking[ui->rank_count++], sizeof(ui->ranking[0]),
                         "%3u  %-18.18s %5u %4u %4u %4u", r->rank, r->username, r->points,
                         r->wins, r->draws, r->losses);
            }
            break;
        case CMD_GAME_LOG_HDR:
            ui->history_count = 0;
            ui->history_id = msg->game_id;
            snprintf(ui->log_id, sizeof(ui->log_id), "%u", msg->game_id);
            snprintf(ui->history_title, sizeof(ui->history_title), "#%u  %.12s X / %.12s O  %.12s",
                     msg->game_id, msg->data.game_log_hdr.player_x, msg->data.game_log_hdr.player_o,
                     msg->data.game_log_hdr.outcome);
            if (msg->request_id) ctx->notice[0] = '\0';
            break;
        case CMD_GAME_LOG_MOVE:
            if (msg->game_id == ui->history_id && ui->history_count < CARO_BOARD_SIZE * CARO_BOARD_SIZE) {
                snprintf(ui->history[ui->history_count++], sizeof(ui->history[0]),
                         "%3u    %.1s    %c%-2d   %.28s", msg->seq, msg->data.game_log_move.stone,
                         'A' + msg->move_col, msg->move_row + 1, msg->data.game_log_move.username);
            }
            break;
        default: break;
    }
}

/* Chuyển thao tác trên giao diện thành lệnh dùng chung với CLI. */
static void command(client_ctx_t *ctx, const char *text) {
    char line[160];
    snprintf(line, sizeof(line), "%s", text);
    bool running = true;
    client_dispatch_user_input(ctx, line, &running);
}

/* Kiểm tra ô đang chọn và gửi nước đi nếu đến lượt. */
static void place(client_ctx_t *ctx) {
    struct tui *ui = ctx->ui;
    if (ui->confirming || ctx->draw_offered_to_me || ctx->move_pending) return;
    if (ctx->current_turn != ctx->my_stone) {
        client_notice(ctx, "Chưa đến lượt bạn.");
    } else if (ctx->board[ui->row][ui->col] != CELL_EMPTY) {
        client_notice(ctx, "Ô này đã có quân.");
    } else {
        char coords[24];
        snprintf(coords, sizeof(coords), "%d %d", ui->row, ui->col);
        client_move(ctx, coords);
        if (ctx->move_pending) client_notice(ctx, "Đang chờ xác nhận…");
    }
}

/* Thực hiện hành động của nút hoặc ô nhập được chọn. */
static void activate(client_ctx_t *ctx, int action, bool *running) {
    struct tui *ui = ctx->ui;
    char line[160];
    ui->focus = NONE;
    ctx->notice[0] = '\0';
    switch (action) {
        case USERNAME: case PASSWORD: case LOG_ID: ui->focus = action; break;
        case LOGIN: case REGISTER:
            if (!ui->user[0] || !ui->pass[0]) {
                ui->focus = ui->user[0] ? PASSWORD : USERNAME;
                client_notice(ctx, "Nhập tài khoản và mật khẩu.");
            } else if (ctx->last_pending_cmd == CMD_UNKNOWN) {
                snprintf(line, sizeof(line), "%s %s %s", action == LOGIN ? "login" : "register",
                         ui->user, ui->pass);
                command(ctx, line);
            }
            break;
        case QUIT: *running = false; break;
        case REFRESH: command(ctx, "online"); break;
        case BACK: show_view(ui, LOBBY); break;
        case RANK:
            show_view(ui, RANKING);
            ui->rank_count = 0;
            command(ctx, "rank 10");
            break;
        case HISTORY_TAB: show_view(ui, HISTORY); break;
        case LOOKUP:
            ui->offset = 0;
            client_query(ctx, ui->log_id, false);
            break;
        case PREV: ui->offset -= VIEW_ROWS; break;
        case NEXT: ui->offset += VIEW_ROWS; break;
        case ACCEPT: command(ctx, "accept"); break;
        case DECLINE: command(ctx, "decline"); break;
        case DRAW: command(ctx, "draw"); break;
        case AGREE: command(ctx, "accept_draw"); break;
        case REFUSE: command(ctx, "decline_draw"); break;
        case RESIGN: ui->confirming = true; break;
        case CONFIRM: ui->confirming = false; command(ctx, "resign"); break;
        case CANCEL: ui->confirming = false; break;
        default:
            if (action >= PLAYER && action < PLAYER + ui->player_count &&
                ctx->last_pending_cmd == CMD_UNKNOWN) {
                struct player *p = &ui->players[action - PLAYER];
                if (p->free) {
                    snprintf(line, sizeof(line), "challenge %s", p->name);
                    command(ctx, line);
                }
            }
    }
}

/* Xác định nút hoặc ô cờ từ vị trí bấm chuột trái. */
static void click(client_ctx_t *ctx, bool *running) {
    struct tui *ui = ctx->ui;
    MEVENT e;
    if (getmouse(&e) != OK || !(e.bstate & BUTTON1_PRESSED) || ui->small) return;
    for (int i = 0; i < ui->hit_count; ++i) {
        const struct hit *h = &ui->hits[i];
        if (e.y == h->y && e.x >= h->x && e.x < h->x + h->width) {
            activate(ctx, h->action, running);
            return;
        }
    }
    int x = e.x - ui->grid_x, y = e.y - ui->grid_y;
    if (ctx->state == CLI_STATE_IN_GAME && x >= 0 && x < CARO_BOARD_SIZE * CELL_WIDTH &&
        y >= 0 && y < CARO_BOARD_SIZE) {
        ui->row = y;
        ui->col = x / CELL_WIDTH;
        place(ctx);
    }
}

/* Thêm hoặc xóa ký tự trong vùng nhập có giới hạn độ dài. */
static void edit(char *field, size_t cap, int key) {
    size_t n = strlen(field);
    if (key == KEY_BACKSPACE || key == 127 || key == 8) {
        if (n) field[n - 1] = '\0';
    } else if (key >= 33 && key <= 126 && n + 1 < cap) {
        field[n] = (char)key;
        field[n + 1] = '\0';
    }
}

/* Xử lý phím điều hướng, nhập liệu và sự kiện chuột. */
static void keypress(client_ctx_t *ctx, int key, bool *running) {
    struct tui *ui = ctx->ui;
    if (key == KEY_RESIZE) return;
    if (key == KEY_MOUSE) { click(ctx, running); return; }
    if (key == 27) {
        if (ui->confirming || ui->focus) {
            ui->confirming = false;
            ui->focus = NONE;
        } else if (ui->view != LOBBY) show_view(ui, LOBBY);
        else if (ctx->state != CLI_STATE_IN_GAME) *running = false;
        return;
    }
    if (ui->small) return;
    if ((key == '\t' || key == KEY_BTAB) && ui->hit_count) {
        int i = 0;
        while (i < ui->hit_count && ui->hits[i].action != ui->focus) ++i;
        if (key == KEY_BTAB) i = (i + ui->hit_count - 1) % ui->hit_count;
        else i = i == ui->hit_count ? 0 : (i + 1) % ui->hit_count;
        ui->focus = ui->hits[i].action;
    } else if (key == '\n' || key == '\r' || key == KEY_ENTER) {
        if (ui->focus == USERNAME) ui->focus = PASSWORD;
        else if (ui->focus == PASSWORD) activate(ctx, LOGIN, running);
        else if (ui->focus == LOG_ID) activate(ctx, LOOKUP, running);
        else if (ui->focus) activate(ctx, ui->focus, running);
        else if (ctx->state == CLI_STATE_IN_GAME) place(ctx);
    } else if (ui->focus == USERNAME) edit(ui->user, sizeof(ui->user), key);
    else if (ui->focus == PASSWORD) edit(ui->pass, sizeof(ui->pass), key);
    else if (ui->focus == LOG_ID) {
        if (key < 33 || key > 126 || (key >= '0' && key <= '9')) edit(ui->log_id, sizeof(ui->log_id), key);
    } else if (ctx->state == CLI_STATE_IN_GAME && !ui->confirming) {
        ui->focus = NONE;
        if (key == ' ') place(ctx);
        if (key == KEY_UP && ui->row > 0) --ui->row;
        if (key == KEY_DOWN && ui->row < CARO_BOARD_SIZE - 1) ++ui->row;
        if (key == KEY_LEFT && ui->col > 0) --ui->col;
        if (key == KEY_RIGHT && ui->col < CARO_BOARD_SIZE - 1) ++ui->col;
    }
}

/* Lưu thông báo vào dòng trạng thái ncursesw. */
void tui_notice(client_ctx_t *ctx, const char *text) {
    snprintf(ctx->notice, sizeof(ctx->notice), "%s", text);
}

/* Đọc tối đa 32 sự kiện mỗi lượt và vẽ lại khi số giây thay đổi. */
void tui_step(client_ctx_t *ctx, bool readable, bool redraw, bool *running) {
    (void)readable; /* getch cũng có thể còn phím trong bộ đệm riêng. */
    if (ctx->state == CLI_STATE_IN_GAME && client_clock_tick(&ctx->clock)) redraw = true;
    if (redraw) tui_draw(ctx);
    /* Return to poll even under sustained input. Never mix read(0) and wgetch. */
    for (int n = 0; n < 32 && *running; ++n) {
        int key = getch();
        if (key == ERR) break;
        keypress(ctx, key, running);
        if (*running) tui_draw(ctx);
    }
}
