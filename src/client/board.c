/* Quản lý bản sao bàn cờ trên client, hiển thị và đọc tọa độ. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

/* Khởi tạo trạng thái máy khách cho kết nối TCP vừa mở. */
void client_ctx_init(client_ctx_t *ctx, int sock_fd) {
    if (!ctx) return;
    memset(ctx, 0, sizeof(*ctx));
    ctx->sock_fd = sock_fd;
    ctx->state = CLI_STATE_UNAUTHENTICATED;
    ctx->req_id_counter = 1000;
    ctx->last_row = -1;
    ctx->last_col = -1;
    ctx->last_stone = CELL_EMPTY;
    ctx->last_seq = 0;
    for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
        for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
            ctx->board[r][c] = CELL_EMPTY;
        }
    }
}

/* Xóa bàn cục bộ và dấu nước cuối để chuẩn bị ván mới. */
void client_board_reset(client_ctx_t *ctx) {
    if (!ctx) return;
    for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
        for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
            ctx->board[r][c] = CELL_EMPTY;
        }
    }
    ctx->last_row = -1;
    ctx->last_col = -1;
    ctx->last_stone = CELL_EMPTY;
    ctx->last_seq = 0;
}

/* Ghi nước đã xác nhận vào bàn cục bộ và đánh dấu ô vừa đi. */
int client_board_apply_move(client_ctx_t *ctx, uint32_t seq, caro_cell_t stone, int row, int col) {
    if (!ctx) return -1;
    if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
        return -1;
    }
    ctx->board[row][col] = stone;
    ctx->last_row = row;
    ctx->last_col = col;
    ctx->last_stone = stone;
    ctx->last_seq = seq;
    return 0;
}

/* In bàn cờ, nước cuối và lượt hiện tại trên CLI. */
void client_board_render(const client_ctx_t *ctx) {
    if (!ctx) return;
    if (ctx->state != CLI_STATE_IN_GAME && ctx->current_game_id == 0) {
        printf("[-] Not currently in an active game.\n");
        return;
    }

    char my_stone_char = (ctx->my_stone == CELL_X) ? 'X' : 'O';
    char opp_stone_char = (ctx->opp_stone == CELL_X) ? 'X' : 'O';

    printf("\n======================================================================\n");
    printf("  MATCH #%u | You: %s [%c]  vs  %s [%c]\n",
           ctx->current_game_id,
           (ctx->username[0] != '\0') ? ctx->username : "Player",
           my_stone_char,
           (ctx->opponent_name[0] != '\0') ? ctx->opponent_name : "Opponent",
           opp_stone_char);
    printf("======================================================================\n");

    /* Formatted grid with 2-digit column headers (00 01 02 ... 14) */
    printf("     00 01 02 03 04 05 06 07 08 09 10 11 12 13 14\n");
    printf("   +---------------------------------------------+\n");

    /* Row headers (00 | ... to 14 | ...) */
    for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
        printf("%02d |", r);
        for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
            bool is_last = (r == ctx->last_row && c == ctx->last_col);
            caro_cell_t cell = ctx->board[r][c];

            if (is_last) {
                if (cell == CELL_X) {
                    printf("[X]");
                } else if (cell == CELL_O) {
                    printf("[O]");
                } else {
                    printf(" . ");
                }
            } else {
                if (cell == CELL_X) {
                    printf(" X ");
                } else if (cell == CELL_O) {
                    printf(" O ");
                } else {
                    printf(" . ");
                }
            }
        }
        printf("|\n");
    }
    printf("   +---------------------------------------------+\n");

    /* Status banner underneath board */
    if (ctx->last_row >= 0 && ctx->last_col >= 0) {
        char st_c = (ctx->last_stone == CELL_X) ? 'X' : (ctx->last_stone == CELL_O ? 'O' : '?');
        printf("  Last move: [%c] at (row %d, col %d) [move #%u]\n",
               st_c, ctx->last_row, ctx->last_col, ctx->last_seq);
    } else {
        printf("  Last move: (none - starting board)\n");
    }

    /* Turn indicator */
    if (ctx->current_turn == ctx->my_stone) {
        printf("  >> YOUR TURN [ %c ] <<  (Enter 'move <row> <col>', e.g. 'move 7 7')\n", my_stone_char);
    } else {
        printf("  >> OPPONENT'S TURN [ %c ] <<  (Waiting for %s to move...)\n",
               opp_stone_char, ctx->opponent_name);
    }
    printf("  [Commands: move <row> <col> | resign | draw | board | help]\n");
    printf("======================================================================\n");
    fflush(stdout);
}

/* Đổi tọa độ như H8, 7 7 hoặc 7,7 thành chỉ số hàng và cột từ 0. */
bool client_parse_coordinates(const char *input, int *out_row, int *out_col) {
    if (!input || !out_row || !out_col) return false;

    while (*input && isspace((unsigned char)*input)) input++;
    if (*input == '\0') return false;

    /* 1. Try Gomoku coordinate like 'H8', 'h8', 'A1', 'O15' */
    if (isalpha((unsigned char)input[0])) {
        char col_char = (char)toupper((unsigned char)input[0]);
        if (col_char < 'A' || col_char > 'O') {
            return false;
        }
        int col = col_char - 'A';
        char *endptr = NULL;
        long row_num = strtol(input + 1, &endptr, 10);
        if (endptr == input + 1) {
            return false;
        }
        while (*endptr && isspace((unsigned char)*endptr)) endptr++;
        if (*endptr != '\0') return false;

        if (row_num < 1 || row_num > 15) {
            return false;
        }
        int row = (int)row_num - 1;

        *out_row = row;
        *out_col = col;
        return true;
    }

    /* 2. Try numeric pair 'row col' or 'row,col' */
    int r = -1, c = -1;
    char sep = '\0';
    int n = 0;
    if (sscanf(input, "%d%c%d%n", &r, &sep, &c, &n) == 3 && (sep == ' ' || sep == ',' || sep == '\t')) {
        const char *p = input + n;
        while (*p && isspace((unsigned char)*p)) p++;
        if (*p == '\0' && r >= 0 && r < CARO_BOARD_SIZE && c >= 0 && c < CARO_BOARD_SIZE) {
            *out_row = r;
            *out_col = c;
            return true;
        }
    } else {
        n = 0;
        if (sscanf(input, "%d %d%n", &r, &c, &n) == 2 || sscanf(input, "%d , %d%n", &r, &c, &n) == 2) {
            const char *p = input + n;
            while (*p && isspace((unsigned char)*p)) p++;
            if (*p == '\0' && r >= 0 && r < CARO_BOARD_SIZE && c >= 0 && c < CARO_BOARD_SIZE) {
                *out_row = r;
                *out_col = c;
                return true;
            }
        }
    }

    return false;
}
