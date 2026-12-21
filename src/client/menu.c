/* Hiển thị dấu nhắc và các lệnh theo trạng thái phiên. */
#include "client_internal.h"
#include <stdio.h>
#include <string.h>

/* In dấu nhắc phù hợp với trạng thái và lượt của người chơi. */
void client_print_prompt(const client_ctx_t *ctx) {
    if (!ctx) {
        printf("caro> ");
    } else {
        switch (ctx->state) {
            case CLI_STATE_UNAUTHENTICATED:
                printf("caro (guest)> ");
                break;
            case CLI_STATE_IN_LOBBY:
                printf("caro [%s@lobby]> ", ctx->username[0] ? ctx->username : "guest");
                break;
            case CLI_STATE_IN_INVITE:
                printf("caro [%s@invite]> ", ctx->username[0] ? ctx->username : "guest");
                break;
            case CLI_STATE_IN_GAME: {
                char stone = (ctx->my_stone == CELL_X) ? 'X' : 'O';
                if (ctx->current_turn == ctx->my_stone) {
                    printf("caro [%s(%c) TURN #%u]> ", ctx->username, stone, ctx->expected_seq);
                } else {
                    printf("caro [%s(%c) waiting...]> ", ctx->username, stone);
                }
                break;
            }
            default:
                printf("caro> ");
                break;
        }
    }
    fflush(stdout);
}

/* Liệt kê các lệnh có thể dùng trong trạng thái hiện tại. */
void client_print_help(const client_ctx_t *ctx) {
    printf("=================== CARO ONLINE CLIENT COMMANDS ===================\n");

    if (!ctx || ctx->state == CLI_STATE_UNAUTHENTICATED) {
        printf("  Authentication Commands:\n");
        printf("    register <username> <password> : Create a new Caro account\n");
        printf("    login <username> <password>    : Log into your account\n");
    }

    if (ctx && (ctx->state == CLI_STATE_IN_LOBBY || ctx->state == CLI_STATE_IN_INVITE)) {
        printf("  Lobby Commands:\n");
        printf("    online                         : List active online users and statuses\n");
        printf("    challenge <username>           : Challenge a player to a match\n");
    }

    if (ctx && ctx->state == CLI_STATE_IN_INVITE) {
        printf("  Invitation Commands:\n");
        printf("    accept [invite_id]             : Accept pending challenge invitation\n");
        printf("    decline [invite_id]            : Decline pending challenge invitation\n");
    }

    if (ctx && ctx->state == CLI_STATE_IN_GAME) {
        printf("  In-Game Match Commands:\n");
        printf("    move <row> <col>               : Place stone (e.g. 'move 7 7' or '7 7')\n");
        printf("    board                          : Redraw current 15x15 board\n");
        printf("    draw / offer_draw              : Offer a draw to opponent\n");
        printf("    accept_draw / draw accept      : Accept opponent's draw offer\n");
        printf("    decline_draw / draw decline    : Decline opponent's draw offer\n");
        printf("    resign                         : Forfeit current match\n");
    }

    if (ctx && ctx->logged_in) {
        printf("  Ranking & Match History Commands:\n");
        printf("    rank [limit] [offset]          : Show player rankings (alias: leaderboard)\n");
        printf("    log <game_id>                  : View move-by-move log of a match\n");
    }

    printf("  General Commands:\n");
    printf("    help / ?                       : Show this context-sensitive help\n");
    printf("    ping <msg>                     : Ping the server to test connection\n");
    printf("    quit / exit                    : Disconnect and exit\n");
    printf("======================================================================\n");
    fflush(stdout);
}
