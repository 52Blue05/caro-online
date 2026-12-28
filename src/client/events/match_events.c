/* Cập nhật bàn cờ từ phản hồi của server. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* In kết quả và lý do kết thúc ván trên CLI. */
static void client_display_game_over(const client_ctx_t *ctx, const char *outcome,
                                     const char *winner_name, const char *reason) {
    printf("\n**********************************************************************\n");
    if (outcome && strcmp(outcome, "DRAW") == 0) {
        printf("*                       *** MATCH DRAW ***                           *\n");
        printf("*  Match #%-6u ended in a DRAW                                       *\n", ctx->current_game_id);
        printf("*  Reason: %-58s*\n", reason ? reason : "Draw agreement or full board");
    } else if (ctx->logged_in && winner_name && client_strcasecmp(winner_name, ctx->username) == 0) {
        printf("*                        *** YOU WON! ***                            *\n");
        printf("*  Congratulations, %-15s! You won Match #%-6u             *\n", ctx->username, ctx->current_game_id);
        printf("*  Reason: %-58s*\n", reason ? reason : "Victory condition met");
    } else {
        printf("*                        *** YOU LOST ***                            *\n");
        printf("*  Winner: %-20s  Match #%-6u                        *\n",
               winner_name ? winner_name : "Opponent", ctx->current_game_id);
        printf("*  Reason: %-58s*\n", reason ? reason : "Match concluded");
        printf("*  Better luck next time!                                            *\n");
    }
    printf("**********************************************************************\n");
    printf("[*] Returned to lobby. Type 'online' to view players, or 'challenge <user>' to play again.\n\n");
    fflush(stdout);
}

/* Cập nhật bàn cờ, lượt đi và trạng thái ván theo thông báo máy chủ. */
void client_match_event(client_ctx_t *ctx, const protocol_msg_t *msg) {
    switch (msg->cmd) {
        case CMD_GAME_START: {
            if (msg->token_count >= 4) {
                ctx->current_game_id = msg->game_id;
                char stone_char = msg->tokens[2][0];
                if (stone_char == 'X' || stone_char == 'x') {
                    ctx->my_stone = CELL_X;
                    ctx->opp_stone = CELL_O;
                } else {
                    ctx->my_stone = CELL_O;
                    ctx->opp_stone = CELL_X;
                }
                strncpy(ctx->opponent_name, msg->tokens[3], sizeof(ctx->opponent_name) - 1);
                ctx->opponent_name[sizeof(ctx->opponent_name) - 1] = '\0';

                client_board_reset(ctx);
                ctx->expected_seq = 1;
                ctx->current_turn = CELL_X;
                ctx->state = CLI_STATE_IN_GAME;
                ctx->pending_invite_id = 0;
                ctx->pending_user[0] = '\0';
                ctx->draw_offered_by_me = false;
                ctx->draw_offered_to_me = false;
                ctx->move_pending = false;
                if (ctx->ui) break;

                printf("\n======================================================================\n");
                printf("  [+] MATCH STARTED! Match #%u\n", ctx->current_game_id);
                printf("      Opponent : %s\n", ctx->opponent_name);
                printf("      Your Role: %c (%s)\n",
                       (ctx->my_stone == CELL_X) ? 'X' : 'O',
                       (ctx->my_stone == CELL_X) ? "Plays First" : "Plays Second");
                printf("======================================================================\n");

                client_board_render(ctx);
            }
            break;
        }

        case CMD_MOVE_ACK: {
            if (ctx->state == CLI_STATE_IN_GAME && msg->game_id == ctx->current_game_id) {
                client_board_apply_move(ctx, msg->seq, ctx->my_stone, msg->move_row, msg->move_col);
                ctx->expected_seq = msg->seq + 1;
                ctx->current_turn = ctx->opp_stone;
                ctx->move_pending = false;
                if (ctx->ui) break;

                client_board_render(ctx);
                printf("[+] Move acknowledged: [%c] placed at (%d, %d). Waiting for %s...\n",
                       (ctx->my_stone == CELL_X) ? 'X' : 'O',
                       msg->move_row, msg->move_col, ctx->opponent_name);
            }
            break;
        }

        case CMD_MOVE_BROADCAST: {
            if (ctx->state == CLI_STATE_IN_GAME && msg->game_id == ctx->current_game_id) {
                client_board_apply_move(ctx, msg->seq, ctx->opp_stone, msg->move_row, msg->move_col);
                ctx->expected_seq = msg->seq + 1;
                ctx->current_turn = ctx->my_stone;
                if (ctx->ui) break;

                client_board_render(ctx);
                printf("[*] Opponent %s played [%c] at (%d, %d). YOUR TURN!\n",
                       ctx->opponent_name,
                       (ctx->opp_stone == CELL_X) ? 'X' : 'O',
                       msg->move_row, msg->move_col);
            }
            break;
        }

        case CMD_OFFER_DRAW: {
            if (ctx->state == CLI_STATE_IN_GAME && msg->game_id == ctx->current_game_id) {
                /* Nếu hai bên cùng bấm, server chỉ chuyển đề nghị đến trước. */
                ctx->draw_offered_by_me = false;
                ctx->draw_offered_to_me = true;
                if (ctx->ui) break;
                printf("\n======================================================================\n");
                printf("  [!] DRAW OFFER: Opponent '%s' has offered a draw!\n", ctx->opponent_name);
                printf("      -> Type 'accept_draw' (or 'draw accept') to accept the draw\n");
                printf("      -> Type 'decline_draw' (or 'draw decline') to decline\n");
                printf("======================================================================\n\n");
            }
            break;
        }

        case CMD_DRAW_RESP: {
            if (ctx->state == CLI_STATE_IN_GAME) {
                ctx->draw_offered_by_me = false;
                if (ctx->ui) {
                    client_notice(ctx, "Đối thủ từ chối hòa.");
                    break;
                }
                printf("\n[-] Opponent %s declined your draw offer. Match continues!\n\n", ctx->opponent_name);
            }
            break;
        }

        case CMD_GAME_OVER: {
            const char *outcome = (msg->token_count > 2) ? msg->tokens[2] : "OVER";
            const char *winner = (msg->token_count > 3) ? msg->tokens[3] : "NONE";
            const char *reason = (msg->token_count > 4) ? msg->tokens[4] : "CONCLUDED";

            if (!ctx->ui) client_display_game_over(ctx, outcome, winner, reason);
            ctx->move_pending = false;
            ctx->pending_invite_id = 0;
            ctx->pending_user[0] = '\0';

            ctx->state = ctx->logged_in ? CLI_STATE_IN_LOBBY : CLI_STATE_UNAUTHENTICATED;
            ctx->current_game_id = 0;
            ctx->draw_offered_by_me = false;
            ctx->draw_offered_to_me = false;
            break;
        }

        default: break;
    }
}
