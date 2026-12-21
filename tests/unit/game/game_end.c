#include "game_checks.h"

void test_full_board_225_draw(void) {
    game_t g;
    game_init(&g, 40, 10, 11, 100, 200);

    /* Construct a non-winning draw tiling on 15x15 board.
     * Formula: ((c + (r / 2)) % 4 < 2) ^ ((r % 2) == 1)
     * This creates 2x2 shifted blocks with max streak of 2 in rows, cols,
     * and diagonals, guaranteeing no 5-in-a-row anywhere on the 15x15 board.
     * Total pieces: exactly 113 for X and 112 for O (113 + 112 = 225).
 */
    typedef struct {
        int r;
        int c;
    } coord_t;

    coord_t x_moves[120];
    coord_t o_moves[120];
    int x_count = 0;
    int o_count = 0;

    for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
        for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
            bool is_x = (((c + (r / 2)) % 4 < 2) ^ ((r % 2) == 1));
            if (is_x) {
                x_moves[x_count].r = r;
                x_moves[x_count].c = c;
                x_count++;
            } else {
                o_moves[o_count].r = r;
                o_moves[o_count].c = c;
                o_count++;
            }
        }
    }

    TEST_ASSERT(x_count == 113, "Draw pattern has exactly 113 X cells");
    TEST_ASSERT(o_count == 112, "Draw pattern has exactly 112 O cells");
    TEST_ASSERT(x_count + o_count == 225, "Draw pattern covers all 225 cells");

    /* Play out all 225 moves through game_make_move() alternately */
    bool all_moves_succeeded = true;
    for (int i = 0; i < o_count; ++i) {
        /* X move */
        if (!game_make_move(&g, CELL_X, x_moves[i].r, x_moves[i].c)) {
            all_moves_succeeded = false;
            break;
        }
        if (g.status != GAME_STATUS_IN_PROGRESS) {
            all_moves_succeeded = false;
            break;
        }

        /* O move */
        if (!game_make_move(&g, CELL_O, o_moves[i].r, o_moves[i].c)) {
            all_moves_succeeded = false;
            break;
        }
        if (g.status != GAME_STATUS_IN_PROGRESS) {
            all_moves_succeeded = false;
            break;
        }
    }
    TEST_ASSERT(all_moves_succeeded, "First 224 moves placed without premature finish");
    TEST_ASSERT(!game_is_board_full(&g), "Board is not full before move 225");

    /* Play 225th move (the final move by X) */
    bool final_move_ok = game_make_move(&g, CELL_X, x_moves[x_count - 1].r, x_moves[x_count - 1].c);
    TEST_ASSERT(final_move_ok, "225th move placed successfully");
    TEST_ASSERT(game_is_board_full(&g), "game_is_board_full() returns true after 225 moves");
    TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Game status is FINISHED after filling board");
    TEST_ASSERT(g.result == GAME_RESULT_DRAW, "Game result is GAME_RESULT_DRAW");
    TEST_ASSERT(g.move_count == 225, "Total move_count is 225");
    TEST_ASSERT(g.expected_seq == 226, "expected_seq is 226");
}

void test_post_game_move_rejection(void) {
    /* 8a: After a game is won */
    {
        game_t g;
        game_init(&g, 50, 10, 11, 1, 2);
        /* Make a quick horizontal win for X */
        for (int c = 0; c < 4; ++c) {
            game_make_move(&g, CELL_X, 0, c);
            game_make_move(&g, CELL_O, 1, c);
        }
        game_make_move(&g, CELL_X, 0, 4); /* X wins */
        TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Game is finished (X won)");

        /* Pick an unoccupied cell */
        TEST_ASSERT(g.board[10][10] == CELL_EMPTY, "Cell (10, 10) is unoccupied");
        TEST_ASSERT(!game_is_valid_move(&g, 10, 10), "game_is_valid_move rejects moves on finished game");
        TEST_ASSERT(!game_make_move(&g, CELL_O, 10, 10), "game_make_move rejects O move after game finished");
        TEST_ASSERT(!game_make_move(&g, CELL_X, 10, 10), "game_make_move rejects X move after game finished");
        TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Game status remains FINISHED");
        TEST_ASSERT(g.result == GAME_RESULT_X_WON, "Game result remains X_WON");
    }

    /* 8b: After game status is set to ABORTED */
    {
        game_t g;
        game_init(&g, 51, 10, 11, 1, 2);
        g.status = GAME_STATUS_ABORTED;
        TEST_ASSERT(!game_is_valid_move(&g, 7, 7), "game_is_valid_move rejects moves on ABORTED game");
        TEST_ASSERT(!game_make_move(&g, CELL_X, 7, 7), "game_make_move rejects move on ABORTED game");
    }

    /* 8c: When game status is WAITING */
    {
        game_t g;
        game_init(&g, 52, 10, 11, 1, 2);
        g.status = GAME_STATUS_WAITING;
        TEST_ASSERT(!game_is_valid_move(&g, 7, 7), "game_is_valid_move rejects moves on WAITING game");
        TEST_ASSERT(!game_make_move(&g, CELL_X, 7, 7), "game_make_move rejects move on WAITING game");
    }
}

void test_rule_independence(void) {
    /* Verify game source files do not contain forbidden networking or database calls */
    const char *files_to_check[] = {
        "src/server/game/game.c",
        "include/game.h"
    };

    const char *forbidden_patterns[] = {
        "sys/socket.h",
        "netinet/in.h",
        "arpa/inet.h",
        "poll.h",
        "sqlite3.h",
        "winsock2.h",
        "ws2tcpip.h",
        "socket(",
        "bind(",
        "listen(",
        "accept(",
        "connect(",
        "send(",
        "recv(",
        "poll(",
        "sqlite3_"
    };

    size_t num_files = sizeof(files_to_check) / sizeof(files_to_check[0]);
    size_t num_patterns = sizeof(forbidden_patterns) / sizeof(forbidden_patterns[0]);

    for (size_t f = 0; f < num_files; ++f) {
        FILE *fp = fopen(files_to_check[f], "r");
        TEST_ASSERT(fp != NULL, "Opened game module file for independence check");
        if (!fp) continue;

        char line[512];
        bool has_forbidden = false;
        char matched_pattern[64] = {0};

        while (fgets(line, sizeof(line), fp)) {
            for (size_t p = 0; p < num_patterns; ++p) {
                if (strstr(line, forbidden_patterns[p]) != NULL) {
                    has_forbidden = true;
                    strncpy(matched_pattern, forbidden_patterns[p], sizeof(matched_pattern) - 1);
                    break;
                }
            }
            if (has_forbidden) break;
        }
        fclose(fp);

        TEST_ASSERT(!has_forbidden, "Game module file contains 0 socket/poll/SQL calls");
    }
}
