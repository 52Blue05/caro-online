/* Cấu hình terminal Linux/WSL. Tự quay về CLI khi đọc stdin từ pipe. */
#include "tui_draw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios saved;
static bool enabled;

/* Trả terminal về cấu hình ban đầu. */
static void restore(void) {
    if (!enabled) return;
    enabled = false;
    tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    fputs("\033[?1006l\033[?1000l\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
}

/* Bật chế độ nhập trực tiếp và báo chuột SGR. */
bool tui_start(client_ctx_t *ctx) {
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &saved) < 0) {
        fputs("--tui needs an interactive terminal (Linux or WSL).\n", stderr);
        return false;
    }
    struct termios raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO | IEXTEN);
    raw.c_iflag &= ~(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    raw.c_cc[VSUSP] = _POSIX_VDISABLE;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) < 0) return false;
    enabled = true;
    atexit(restore);
    signal(SIGHUP, client_request_stop);
    signal(SIGQUIT, client_request_stop);
    ctx->ui = calloc(1, sizeof(*ctx->ui));
    if (!ctx->ui) {
        restore();
        return false;
    }
    ctx->ui->dirty = true;
    /* Màn hình riêng, ẩn con trỏ, báo nhấn/nhả chuột ở định dạng SGR. */
    fputs("\033[?1049h\033[?25l\033[?1000h\033[?1006h", stdout);
    return true;
}

/* Khôi phục terminal và giải phóng giao diện. */
void tui_end(client_ctx_t *ctx) {
    restore();
    free(ctx->ui);
    ctx->ui = NULL;
}

/* Cập nhật đồng hồ và vẽ lại khi kích thước thay đổi. */
static void tui_refresh(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 &&
        (ui->cols != size.ws_col || ui->rows != size.ws_row)) {
        ui->cols = size.ws_col;
        ui->rows = size.ws_row;
        fputs("\033[0m\033[2J", stdout);
        ui->dirty = true;
    }
    if (ctx->state == CLI_STATE_IN_GAME && client_clock_tick(&ctx->clock)) {
        if (!ctx->clock.x_seconds || !ctx->clock.o_seconds) ui->dirty = true;
        if (!ui->dirty && !ui->small && !ui->quit) {
            draw_clocks(ctx);
            fflush(stdout);
        }
    }
    if (ui->dirty && !ui->quit) {
        tui_draw(ctx);
        fflush(stdout);
        ui->dirty = false;
    }
}

/* Chỉ gọi read khi poll báo có dữ liệu nhập. */
void tui_step(client_ctx_t *ctx, bool readable, bool redraw, bool *running) {
    if (redraw) ctx->ui->dirty = true;
    tui_refresh(ctx);
    if (readable) {
        char input[512];
        ssize_t n = read(STDIN_FILENO, input, sizeof(input));
        if (n < 0 && errno == EINTR) return;
        if (n <= 0) { *running = false; return; }
        tui_input(ctx, input, (size_t)n);
        tui_refresh(ctx);
    }
    if (ctx->ui->quit) *running = false;
}
