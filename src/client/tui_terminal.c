/* Cấu hình terminal Linux/WSL. Tự quay về CLI khi đọc stdin từ pipe. */
#include "tui_draw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
int tui_begin(client_ctx_t *ctx, int mode) {
    (void)ctx;
    if (mode == 1) fputs("Please use a Linux/WSL terminal for --tui.\n", stderr);
    return mode == 1 ? -1 : 0;
}
void tui_end(client_ctx_t *ctx) { (void)ctx; }
void tui_refresh(client_ctx_t *ctx) { (void)ctx; }
int64_t tui_now_ms(void) { return 0; }
#else
#include <signal.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>

static struct termios saved;
static bool enabled;

int64_t tui_now_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static void restore(void) {
    if (!enabled) return;
    enabled = false;
    tcsetattr(STDIN_FILENO, TCSANOW, &saved);
    fputs("\033[?1006l\033[?1000l\033[0m\033[?25h\033[?1049l", stdout);
    fflush(stdout);
}

int tui_begin(client_ctx_t *ctx, int mode) {
    if (mode < 0) return 0;
    const char *term = getenv("TERM");
    if (mode == 0 && term && !strcmp(term, "dumb")) return 0;
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &saved) < 0) {
        if (!mode) return 0;
        fputs("--tui needs an interactive terminal (Linux or WSL).\n", stderr);
        return -1;
    }
    struct termios raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO | IEXTEN);
    raw.c_iflag &= ~(IXON | ICRNL);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    raw.c_cc[VSUSP] = _POSIX_VDISABLE;
    if (tcsetattr(STDIN_FILENO, TCSANOW, &raw) < 0) return -1;
    enabled = true;
    atexit(restore);
    signal(SIGHUP, client_request_stop);
    signal(SIGQUIT, client_request_stop);
    ctx->ui = calloc(1, sizeof(*ctx->ui));
    if (!ctx->ui) {
        restore();
        return -1;
    }
    ctx->ui->dirty = true;
    /* Màn hình riêng, ẩn con trỏ, báo nhấn/nhả chuột ở định dạng SGR. */
    fputs("\033[?1049h\033[?25l\033[?1000h\033[?1006h", stdout);
    return 1;
}

void tui_end(client_ctx_t *ctx) {
    restore();
    free(ctx->ui);
    ctx->ui = NULL;
}

static int seconds_left(uint32_t bank, int64_t elapsed) {
    return elapsed >= bank ? 0 : (int)((bank - elapsed + 999) / 1000);
}

void tui_refresh(client_ctx_t *ctx) {
    terminal_ui_t *ui = ctx->ui;
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 &&
        (ui->cols != size.ws_col || ui->rows != size.ws_row)) {
        ui->cols = size.ws_col;
        ui->rows = size.ws_row;
        fputs("\033[0m\033[2J", stdout);
        ui->dirty = true;
    }
    if (ctx->state == CLI_STATE_IN_GAME) {
        int64_t elapsed = tui_now_ms() - ui->synced_ms;
        int x = seconds_left(ui->x_ms, ui->active == 'X' ? elapsed : 0);
        int o = seconds_left(ui->o_ms, ui->active == 'O' ? elapsed : 0);
        if (x != ui->x_seconds || o != ui->o_seconds) {
            ui->x_seconds = x;
            ui->o_seconds = o;
            /* Mỗi giây chỉ vẽ lại hai đồng hồ; tại 00:00 đổi cả dòng trạng thái. */
            if (!x || !o) ui->dirty = true;
            if (!ui->dirty && !ui->small && !ui->quit) {
                draw_clocks(ctx);
                fflush(stdout);
            }
        }
    }
    if (ui->dirty && !ui->quit) {
        tui_draw(ctx);
        fflush(stdout);
        ui->dirty = false;
    }
}
#endif
