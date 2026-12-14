#define _POSIX_C_SOURCE 200809L

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <ctype.h>

#include "client_internal.h"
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

/**
 * @brief Render the 15x15 Gomoku board with 2-digit column headers, row headers,
 * cell intersections, last-move indicator, and status/turn banners.
 */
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

/**
 * @brief Parse user coordinate input. Supports numeric pairs "7 7" / "7,7"
 * and Gomoku coordinates like "H8", "h8", "A1", "O15".
 */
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

/* ------------------------------------------------------------------------- */
/* Error Formatting & Game Outcome Presentation                              */
/* ------------------------------------------------------------------------- */

static void client_display_error(int code, const char *err_msg) {
    const char *advice = "";
    switch (code) {
        case 100: advice = "Communication framing error. Please retry."; break;
        case 101: advice = "Unknown command. Type 'help' to see available commands."; break;
        case 102: advice = "Invalid parameter. Please check coordinates or command syntax."; break;
        case 200: advice = "You must log in first! Use 'login <user> <pass>'."; break;
        case 201: advice = "Authentication failed: invalid username or password."; break;
        case 202: advice = "Username already exists. Please choose another username."; break;
        case 203: advice = "Account is already active on another connection."; break;
        case 300: advice = "Target user not found. Type 'online' to see available players."; break;
        case 301: advice = "Player is busy (already in match or handling another invite)."; break;
        case 302: advice = "Challenge expired (30-second response timeout)."; break;
        case 303: advice = "Invalid challenge invitation ID."; break;
        case 400: advice = "You are not currently in this match."; break;
        case 401: advice = "Not your turn! Please wait for your opponent to move."; break;
        case 402: advice = "Illegal move: cell occupied or coordinates out of bounds [0..14]."; break;
        case 403: advice = "Sequence number mismatch; synchronizing state..."; break;
        case 404: advice = "Match not found or already concluded."; break;
        case 500: advice = "Internal server error. Please try again."; break;
        case 501: advice = "Database operation error."; break;
        default:  advice = ""; break;
    }

    printf("\n[-] SERVER ERROR %d: %s\n", code, (err_msg && *err_msg) ? err_msg : "Error");
    if (advice[0] != '\0') {
        printf("    -> %s\n", advice);
    }
    fflush(stdout);
}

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

static void client_display_online_list(const protocol_msg_t *msg) {
    int count = 0;
    if (msg->token_count > 2) {
        count = atoi(msg->tokens[2]);
    }
    printf("\n======================================================\n");
    printf("              ONLINE USERS (Total: %d)                \n", count);
    printf("======================================================\n");
    printf("  %-24s | %-15s\n", "Username", "Status");
    printf("------------------------------------------------------\n");

    if (msg->token_count <= 3 || count == 0) {
        printf("  (No other users online)\n");
    } else {
        for (int i = 3; i < msg->token_count; ++i) {
            char entry[64];
            strncpy(entry, msg->tokens[i], sizeof(entry) - 1);
            entry[sizeof(entry) - 1] = '\0';

            char *colon = strchr(entry, ':');
            if (colon) {
                *colon = '\0';
                const char *uname = entry;
                const char *st = colon + 1;
                printf("  %-24s | %-15s\n", uname, st);
            } else {
                printf("  %-24s |\n", entry);
            }
        }
    }
    printf("======================================================\n\n");
    fflush(stdout);
}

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

/* ------------------------------------------------------------------------- */
/* Server Message Demultiplexer & State Sync                                 */
/* ------------------------------------------------------------------------- */

void client_display_server_message(client_ctx_t *ctx, const char *payload, size_t len) {
    protocol_msg_t msg;
    int parse_res = protocol_parse_msg(payload, len, &msg);
    if (parse_res != PROTO_OK) {
        printf("\n[SERVER RAW] %.*s\n", (int)len, payload);
        return;
    }

    switch (msg.cmd) {
        case CMD_PONG: {
            const char *echo_str = (msg.token_count > 1) ? msg.tokens[1] : "";
            printf("\n[SERVER] PONG: %s\n", echo_str);
            break;
        }

        case CMD_ERR: {
            int code = 0;
            const char *err_text = "";
            if (msg.token_count >= 4) {
                code = atoi(msg.tokens[2]);
                err_text = msg.tokens[3];
            } else if (msg.token_count == 3) {
                code = atoi(msg.tokens[1]);
                err_text = msg.tokens[2];
            } else if (msg.token_count == 2) {
                code = atoi(msg.tokens[1]);
            }

            client_display_error(code, err_text);

            /* Reset invite state on invite error / timeout / server DB error */
            if (ctx->state == CLI_STATE_IN_INVITE) {
                if (code == ERR_INVITE_EXPIRED || code == ERR_INVITE_INVALID ||
                    code == ERR_USER_BUSY || code == ERR_USER_NOT_FOUND ||
                    code == ERR_DATABASE || code == ERR_INTERNAL_SERVER) {
                    ctx->state = ctx->logged_in ? CLI_STATE_IN_LOBBY : CLI_STATE_UNAUTHENTICATED;
                    ctx->pending_invite_id = 0;
                    ctx->pending_user[0] = '\0';
                    ctx->is_challenger = false;
                }
            }
            if (ctx->last_pending_cmd != CMD_UNKNOWN) {
                ctx->last_pending_cmd = CMD_UNKNOWN;
            }
            if (ctx->lb_active && (msg.request_id == 0 || msg.request_id == ctx->lb_req_id)) {
                ctx->lb_active = false;
            }
            if (ctx->glog_active && (msg.request_id == 0 || msg.request_id == ctx->glog_req_id)) {
                ctx->glog_active = false;
            }
            fflush(stdout);
            break;
        }

        case CMD_OK: {
            const char *req_id_str = (msg.token_count > 1) ? msg.tokens[1] : "0";
            uint32_t req_id = (uint32_t)strtoul(req_id_str, NULL, 10);

            /* 1. Login OK: OK\t<req_id>\t<user_id>\t<points>\t<wins>\t<draws>\t<losses>\n */
            if (ctx->last_pending_cmd == CMD_LOGIN && msg.token_count >= 6) {
                ctx->logged_in = true;
                ctx->state = CLI_STATE_IN_LOBBY;
                ctx->user_id = (uint32_t)strtoul(msg.tokens[2], NULL, 10);
                if (ctx->pending_username[0] != '\0') {
                    memcpy(ctx->username, ctx->pending_username, sizeof(ctx->username));
                    ctx->username[sizeof(ctx->username) - 1] = '\0';
                    ctx->pending_username[0] = '\0';
                }
                ctx->points = atoi(msg.tokens[3]);
                ctx->wins = atoi(msg.tokens[4]);
                ctx->draws = atoi(msg.tokens[5]);
                ctx->losses = (msg.token_count > 6) ? atoi(msg.tokens[6]) : 0;
                ctx->last_pending_cmd = CMD_UNKNOWN;

                printf("\n======================================================================\n");
                printf("  [+] LOGIN SUCCESSFUL! Welcome, %s (UID: %u)\n", ctx->username, ctx->user_id);
                printf("  [STATS] Points: %d | Wins: %d | Draws: %d | Losses: %d\n",
                       ctx->points, ctx->wins, ctx->draws, ctx->losses);
                printf("  Type 'online' to view players, or 'challenge <user>' to play Caro!\n");
                printf("======================================================================\n\n");
            }
            /* 2. Register OK: OK\t<req_id>\t<user_id>\t<username>\n */
            else if (ctx->last_pending_cmd == CMD_REGISTER && msg.token_count >= 4) {
                uint32_t uid = (uint32_t)strtoul(msg.tokens[2], NULL, 10);
                const char *uname = msg.tokens[3];
                ctx->last_pending_cmd = CMD_UNKNOWN;

                printf("\n======================================================================\n");
                printf("  [+] REGISTRATION SUCCESSFUL!\n");
                printf("  Account '%s' created with User ID #%u.\n", uname, uid);
                printf("  You can now log in using: login %s <password>\n", uname);
                printf("======================================================================\n\n");
            }
            /* 3. Challenge OK (sent to challenger upon dispatching invite) */
            else if (ctx->last_pending_cmd == CMD_CHALLENGE) {
                ctx->state = CLI_STATE_IN_INVITE;
                ctx->is_challenger = true;
                ctx->last_pending_cmd = CMD_UNKNOWN;

                printf("\n[*] Challenge invitation dispatched to '%s'. Waiting for response (30s timeout)...\n",
                       ctx->pending_user);
            }
            /* 4. Generic OK */
            else {
                printf("\n[SERVER] OK (request_id=%u)\n", req_id);
            }
            break;
        }

        case CMD_CHALLENGE_REQ: {
            if (msg.token_count >= 4) {
                uint32_t inv_id = (uint32_t)strtoul(msg.tokens[1], NULL, 10);
                const char *challenger_uid = msg.tokens[2];
                const char *challenger_name = msg.tokens[3];

                ctx->pending_invite_id = inv_id;
                strncpy(ctx->pending_user, challenger_name, sizeof(ctx->pending_user) - 1);
                ctx->pending_user[sizeof(ctx->pending_user) - 1] = '\0';
                ctx->is_challenger = false;
                if (ctx->state != CLI_STATE_IN_GAME) {
                    ctx->state = CLI_STATE_IN_INVITE;
                }

                printf("\n======================================================================\n");
                printf("  [!] INCOMING CHALLENGE: Player '%s' (UID #%s) has challenged you!\n",
                       challenger_name, challenger_uid);
                printf("      Invite ID: %u (Expires in 30 seconds)\n", inv_id);
                printf("      -> Type 'accept' (or 'accept %u') to accept and play\n", inv_id);
                printf("      -> Type 'decline' (or 'decline %u') to decline\n", inv_id);
                printf("======================================================================\n\n");
            }
            break;
        }

        case CMD_GAME_START: {
            if (msg.token_count >= 4) {
                ctx->current_game_id = msg.game_id;
                char stone_char = msg.tokens[2][0];
                if (stone_char == 'X' || stone_char == 'x') {
                    ctx->my_stone = CELL_X;
                    ctx->opp_stone = CELL_O;
                } else {
                    ctx->my_stone = CELL_O;
                    ctx->opp_stone = CELL_X;
                }
                strncpy(ctx->opponent_name, msg.tokens[3], sizeof(ctx->opponent_name) - 1);
                ctx->opponent_name[sizeof(ctx->opponent_name) - 1] = '\0';

                client_board_reset(ctx);
                ctx->expected_seq = 1;
                ctx->current_turn = CELL_X;
                ctx->state = CLI_STATE_IN_GAME;
                ctx->pending_invite_id = 0;
                ctx->pending_user[0] = '\0';
                ctx->is_challenger = false;
                ctx->draw_offered_by_me = false;
                ctx->draw_offered_to_me = false;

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
            if (ctx->state == CLI_STATE_IN_GAME && msg.game_id == ctx->current_game_id) {
                client_board_apply_move(ctx, msg.seq, ctx->my_stone, msg.move_row, msg.move_col);
                ctx->expected_seq = msg.seq + 1;
                ctx->current_turn = ctx->opp_stone;

                client_board_render(ctx);
                printf("[+] Move acknowledged: [%c] placed at (%d, %d). Waiting for %s...\n",
                       (ctx->my_stone == CELL_X) ? 'X' : 'O',
                       msg.move_row, msg.move_col, ctx->opponent_name);
            }
            break;
        }

        case CMD_MOVE_BROADCAST: {
            if (ctx->state == CLI_STATE_IN_GAME && msg.game_id == ctx->current_game_id) {
                client_board_apply_move(ctx, msg.seq, ctx->opp_stone, msg.move_row, msg.move_col);
                ctx->expected_seq = msg.seq + 1;
                ctx->current_turn = ctx->my_stone;

                client_board_render(ctx);
                printf("[*] Opponent %s played [%c] at (%d, %d). YOUR TURN!\n",
                       ctx->opponent_name,
                       (ctx->opp_stone == CELL_X) ? 'X' : 'O',
                       msg.move_row, msg.move_col);
            }
            break;
        }

        case CMD_OFFER_DRAW: {
            if (ctx->state == CLI_STATE_IN_GAME && msg.game_id == ctx->current_game_id) {
                ctx->draw_offered_to_me = true;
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
                printf("\n[-] Opponent %s declined your draw offer. Match continues!\n\n", ctx->opponent_name);
            }
            break;
        }

        case CMD_GAME_OVER: {
            const char *outcome = (msg.token_count > 2) ? msg.tokens[2] : "OVER";
            const char *winner = (msg.token_count > 3) ? msg.tokens[3] : "NONE";
            const char *reason = (msg.token_count > 4) ? msg.tokens[4] : "CONCLUDED";

            client_display_game_over(ctx, outcome, winner, reason);

            ctx->state = ctx->logged_in ? CLI_STATE_IN_LOBBY : CLI_STATE_UNAUTHENTICATED;
            ctx->current_game_id = 0;
            ctx->draw_offered_by_me = false;
            ctx->draw_offered_to_me = false;
            break;
        }

        case CMD_ONLINE_LIST: {
            client_display_online_list(&msg);
            break;
        }

        case CMD_LEADERBOARD_HDR: {
            ctx->lb_active = true;
            ctx->lb_req_id = msg.request_id;
            ctx->lb_total = msg.data.leaderboard_hdr.total;
            ctx->lb_offset = msg.data.leaderboard_hdr.offset;
            ctx->lb_expected_count = msg.data.leaderboard_hdr.count;
            ctx->lb_received_rows = 0;

            printf("\n======================================================================\n");
            printf("  LEADERBOARD (Total: %u | Offset: %u | Showing: %u)\n",
                   (unsigned int)ctx->lb_total,
                   (unsigned int)ctx->lb_offset,
                   (unsigned int)ctx->lb_expected_count);
            printf("======================================================================\n");
            if (ctx->lb_expected_count == 0) {
                printf("  (No leaderboard entries in this range)\n");
            } else {
                printf("  %-6s | %-24s | %-6s | %-5s | %-5s | %-5s\n",
                       "Rank", "Username", "Points", "W", "D", "L");
                printf("----------------------------------------------------------------------\n");
            }
            fflush(stdout);
            break;
        }

        case CMD_LEADERBOARD_ROW: {
            if (ctx->lb_active && msg.request_id == ctx->lb_req_id) {
                ctx->lb_received_rows++;
            }
            printf("  #%-5u | %-24s | %-6u | %-5u | %-5u | %-5u\n",
                   (unsigned int)msg.data.leaderboard_row.rank,
                   msg.data.leaderboard_row.username,
                   (unsigned int)msg.data.leaderboard_row.points,
                   (unsigned int)msg.data.leaderboard_row.wins,
                   (unsigned int)msg.data.leaderboard_row.draws,
                   (unsigned int)msg.data.leaderboard_row.losses);
            fflush(stdout);
            break;
        }

        case CMD_LEADERBOARD_END: {
            uint32_t shown = msg.data.leaderboard_end.count;
            printf("----------------------------------------------------------------------\n");
            if (ctx->lb_active && msg.request_id == ctx->lb_req_id) {
                if (ctx->lb_total == 0) {
                    printf("  Leaderboard is empty (0 players).\n");
                } else if (shown == 0) {
                    printf("  Showing 0 of %u players (offset %u).\n",
                           (unsigned int)ctx->lb_total,
                           (unsigned int)ctx->lb_offset);
                } else {
                    uint32_t start_rank = ctx->lb_offset + 1;
                    uint32_t end_rank = ctx->lb_offset + shown;
                    printf("  Showing %u of %u players (ranks %u-%u).\n",
                           (unsigned int)shown,
                           (unsigned int)ctx->lb_total,
                           (unsigned int)start_rank,
                           (unsigned int)end_rank);
                }
                ctx->lb_active = false;
            } else {
                printf("  End of Leaderboard (%u entries).\n", (unsigned int)shown);
            }
            printf("======================================================================\n\n");
            fflush(stdout);
            break;
        }

        case CMD_GAME_LOG_HDR: {
            ctx->glog_active = true;
            ctx->glog_req_id = msg.request_id;
            ctx->glog_game_id = msg.game_id;
            ctx->glog_expected_moves = msg.data.game_log_hdr.total_moves;
            ctx->glog_received_moves = 0;

            const char *title = (msg.request_id == 0) ? "END-OF-GAME LOG" : "GAME LOG";
            const char *outcome = msg.data.game_log_hdr.outcome[0] ? msg.data.game_log_hdr.outcome : "NONE";
            const char *winner = msg.data.game_log_hdr.winner[0] ? msg.data.game_log_hdr.winner : "NONE";
            const char *reason = msg.data.game_log_hdr.reason[0] ? msg.data.game_log_hdr.reason : "NONE";

            printf("\n======================================================================\n");
            printf("  %s | Match #%u\n", title, (unsigned int)msg.game_id);
            printf("======================================================================\n");
            printf("  Players     : %s [X]  vs  %s [O]\n",
                   msg.data.game_log_hdr.player_x,
                   msg.data.game_log_hdr.player_o);
            printf("  Status      : %s | Outcome: %s\n",
                   msg.data.game_log_hdr.status,
                   outcome);
            printf("  Winner      : %s | Reason: %s\n",
                   winner,
                   reason);
            printf("  Total Moves : %u\n",
                   (unsigned int)msg.data.game_log_hdr.total_moves);
            printf("----------------------------------------------------------------------\n");
            if (msg.data.game_log_hdr.total_moves == 0) {
                printf("  (No moves recorded in this match)\n");
            } else {
                printf("  %-4s | %-5s | %-20s | %-10s | %s\n",
                       "Seq", "Stone", "Player", "Coord", "Timestamp");
                printf("----------------------------------------------------------------------\n");
            }
            fflush(stdout);
            break;
        }

        case CMD_GAME_LOG_MOVE: {
            if (ctx->glog_active &&
                msg.request_id == ctx->glog_req_id &&
                msg.game_id == ctx->glog_game_id) {
                ctx->glog_received_moves++;
            }
            char coord_buf[32];
            snprintf(coord_buf, sizeof(coord_buf), "(%d, %d)", msg.move_row, msg.move_col);
            printf("  #%-3u | %-5s | %-20s | %-10s | %s\n",
                   (unsigned int)msg.seq,
                   msg.data.game_log_move.stone,
                   msg.data.game_log_move.username,
                   coord_buf,
                   msg.data.game_log_move.created_at);
            fflush(stdout);
            break;
        }

        case CMD_GAME_LOG_END: {
            printf("----------------------------------------------------------------------\n");
            printf("  End of Game Log (Match #%u, %u moves)\n",
                   (unsigned int)msg.game_id,
                   (unsigned int)msg.data.game_log_end.total_moves);
            printf("======================================================================\n\n");
            if (ctx->glog_active &&
                msg.request_id == ctx->glog_req_id &&
                msg.game_id == ctx->glog_game_id) {
                ctx->glog_active = false;
            }
            fflush(stdout);
            break;
        }

        case CMD_STATS_UPDATE: {
            if (ctx->logged_in && msg.data.stats_update.user_id == ctx->user_id) {
                ctx->points = (int)msg.data.stats_update.points;
                ctx->wins   = (int)msg.data.stats_update.wins;
                ctx->draws  = (int)msg.data.stats_update.draws;
                ctx->losses = (int)msg.data.stats_update.losses;
                printf("\n[STATS UPDATED] %s (UID: %u) -> Points: %u | Wins: %u | Draws: %u | Losses: %u\n",
                       ctx->username[0] ? ctx->username : "Player",
                       (unsigned int)msg.data.stats_update.user_id,
                       (unsigned int)msg.data.stats_update.points,
                       (unsigned int)msg.data.stats_update.wins,
                       (unsigned int)msg.data.stats_update.draws,
                       (unsigned int)msg.data.stats_update.losses);
            } else {
                printf("\n[STATS UPDATE] UID: %u -> Points: %u | Wins: %u | Draws: %u | Losses: %u\n",
                       (unsigned int)msg.data.stats_update.user_id,
                       (unsigned int)msg.data.stats_update.points,
                       (unsigned int)msg.data.stats_update.wins,
                       (unsigned int)msg.data.stats_update.draws,
                       (unsigned int)msg.data.stats_update.losses);
            }
            fflush(stdout);
            break;
        }

        default: {
            printf("\n[SERVER] %s\n", msg.raw_payload);
            break;
        }
    }
    fflush(stdout);
}

/* ------------------------------------------------------------------------- */
