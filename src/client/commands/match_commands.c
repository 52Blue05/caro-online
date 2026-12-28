/* Lệnh trong ván: xem bàn, đi quân, đầu hàng và xin hòa. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include "net.h"
#include <ctype.h>

/* Kiểm tra lượt và tọa độ rồi gửi MOVE, chờ máy chủ xác nhận. */
int client_move(client_ctx_t *ctx, const char *coord_str) {
    if (ctx->state != CLI_STATE_IN_GAME || ctx->current_game_id == 0) {
        client_notice(ctx, "[!] You are not currently in a match. Type 'online' or 'challenge <user>' to start.\n");
        return 0;
    }

    if (ctx->move_pending) return 0;
    if (ctx->current_turn != ctx->my_stone) {
        char opp_st = (ctx->opp_stone == CELL_X) ? 'X' : 'O';
        client_notice(ctx, "[!] It is not your turn! Waiting for %s [%c] to play.\n", ctx->opponent_name, opp_st);
        return 0;
    }

    int row = -1, col = -1;
    if (!client_parse_coordinates(coord_str, &row, &col)) {
        int r = -1, c = -1;
        if (sscanf(coord_str, "%d %d", &r, &c) == 2 || sscanf(coord_str, "%d,%d", &r, &c) == 2) {
            client_notice(ctx, "[!] Coordinates (%d, %d) out of bounds! Valid range is [0..14].\n", r, c);
        } else {
            client_notice(ctx, "[!] Invalid coordinates '%s'. Usage: move <row> <col> (e.g. 'move 7 7' or 'move H8')\n", coord_str);
        }
        return 0;
    }

    if (row < 0 || row >= CARO_BOARD_SIZE || col < 0 || col >= CARO_BOARD_SIZE) {
        client_notice(ctx, "[!] Coordinates (%d, %d) out of bounds! Valid range is [0..14].\n", row, col);
        return 0;
    }

    if (ctx->board[row][col] != CELL_EMPTY) {
        client_notice(ctx, "[!] Cell (%d, %d) is already occupied! Please choose an empty cell.\n", row, col);
        return 0;
    }

    char payload[64];
    snprintf(payload, sizeof(payload), "MOVE\t%u\t%u\t%d\t%d\n",
             ctx->current_game_id, ctx->expected_seq, row, col);
    if (client_send_msg(ctx->sock_fd, payload) == 0) {
        ctx->move_pending = true;
        client_notice(ctx, "[*] Move sent: (%d, %d) [Seq #%u] -> Waiting for server confirmation...\n",
               row, col, ctx->expected_seq);
    } else {
        client_notice(ctx, "[-] Failed to send move.\n");
    }
    return 0;
}

/* Xử lý lệnh xem bàn, đi quân, đầu hàng hoặc xin hòa. */
int client_match_command(client_ctx_t *ctx, const char *cmd) {
    if (strcmp(cmd, "board") == 0) {
        if (ctx->state != CLI_STATE_IN_GAME && ctx->current_game_id == 0) {
            client_notice(ctx, "[!] Not currently in an active game.\n");
            return 0;
        }
        client_board_render(ctx);
        return 0;
    }

    bool resign = !strcmp(cmd, "resign");
    bool offer = !strcmp(cmd, "draw") || !strcmp(cmd, "offer_draw") || !strcmp(cmd, "draw offer");
    bool accept = !strcmp(cmd, "accept_draw") || !strcmp(cmd, "draw accept");
    bool decline = !strcmp(cmd, "decline_draw") || !strcmp(cmd, "draw decline");
    if (!resign && !offer && !accept && !decline) {
        if (ctx->state == CLI_STATE_IN_GAME && isalnum((unsigned char)*cmd))
            return client_move(ctx, cmd);
        client_notice(ctx, "[!] Unknown command: '%s'. Type 'help' for available commands.\n", cmd);
        return 0;
    }
    if (ctx->state != CLI_STATE_IN_GAME || !ctx->current_game_id) {
        client_notice(ctx, "[!] Not currently in an active match.\n");
        return 0;
    }
    char payload[64];
    if (resign) {
        snprintf(payload, sizeof(payload), "RESIGN\t%u\n", ctx->current_game_id);
        if (client_send_msg(ctx->sock_fd, payload) == 0)
            client_notice(ctx, ctx->ui ? "Đang kết thúc ván #%u…" : "[*] Resigning from match #%u...\n", ctx->current_game_id);
    } else if (offer) {
        if (ctx->draw_offered_to_me) {
            client_notice(ctx, "Please accept or decline the existing draw offer first.\n");
            return 0;
        }
        if (ctx->draw_offered_by_me) {
            client_notice(ctx, "[!] You have already offered a draw. Waiting for opponent response.\n");
            return 0;
        }
        snprintf(payload, sizeof(payload), "OFFER_DRAW\t%u\n", ctx->current_game_id);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            ctx->draw_offered_by_me = true;
            client_notice(ctx, ctx->ui ? "Đang chờ %s trả lời." :
                          "[*] Draw offer sent to %s. Waiting for response...\n", ctx->opponent_name);
        }
    } else if (!ctx->draw_offered_to_me) {
        client_notice(ctx, "[!] No draw offer pending to %s.\n", accept ? "accept" : "decline");
    } else {
        snprintf(payload, sizeof(payload), "DRAW_RESP\t%u\t%d\n", ctx->current_game_id, accept);
        if (client_send_msg(ctx->sock_fd, payload) == 0) {
            if (accept) client_notice(ctx, ctx->ui ? "Đã đồng ý hòa." : "[*] Accepted draw offer. Concluding match in a draw...\n");
            else {
                client_notice(ctx, ctx->ui ? "Đã từ chối hòa." : "[*] Declined draw offer. Continuing match...\n");
                ctx->draw_offered_to_me = false;
            }
        }
    }
    return 0;
}
