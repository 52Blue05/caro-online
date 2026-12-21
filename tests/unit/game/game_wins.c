#include "game_checks.h"

void test_4_direction_wins(void) {
    /* Direction 1: Horizontal Win (Streak = 5) for X */
    {
        game_t g;
        game_init(&g, 10, 10, 11, 1, 2);
        /* Moves:
           X: (3, 4), O: (0, 0)
           X: (3, 5), O: (0, 1)
           X: (3, 6), O: (0, 2)
           X: (3, 7), O: (0, 3)
           X: (3, 8) -> WIN
 */
        game_make_move(&g, CELL_X, 3, 4); game_make_move(&g, CELL_O, 0, 0);
        game_make_move(&g, CELL_X, 3, 5); game_make_move(&g, CELL_O, 0, 1);
        game_make_move(&g, CELL_X, 3, 6); game_make_move(&g, CELL_O, 0, 2);
        game_make_move(&g, CELL_X, 3, 7); game_make_move(&g, CELL_O, 0, 3);
        TEST_ASSERT(g.status == GAME_STATUS_IN_PROGRESS, "Horizontal 4-in-a-row is not yet win");

        bool win = game_make_move(&g, CELL_X, 3, 8);
        TEST_ASSERT(win, "Horizontal 5th piece move succeeds");
        TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Game status is FINISHED after horizontal win");
        TEST_ASSERT(g.result == GAME_RESULT_X_WON, "Result is X_WON for horizontal 5-in-a-row");
    }

    /* Direction 1b: Horizontal Win by filling in the middle */
    {
        game_t g;
        game_init(&g, 11, 10, 11, 1, 2);
        /* Place X at (6, 2), (6, 3), (6, 5), (6, 6) then fill middle (6, 4) */
        game_make_move(&g, CELL_X, 6, 2); game_make_move(&g, CELL_O, 0, 0);
        game_make_move(&g, CELL_X, 6, 3); game_make_move(&g, CELL_O, 0, 1);
        game_make_move(&g, CELL_X, 6, 5); game_make_move(&g, CELL_O, 0, 2);
        game_make_move(&g, CELL_X, 6, 6); game_make_move(&g, CELL_O, 0, 3);
        TEST_ASSERT(g.status == GAME_STATUS_IN_PROGRESS, "Split 4 pieces is not win");

        game_make_move(&g, CELL_X, 6, 4);
        TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Filling middle completes 5-in-a-row win");
        TEST_ASSERT(g.result == GAME_RESULT_X_WON, "Result is X_WON for middle-filled horizontal win");
    }

    /* Direction 2: Vertical Win (Streak = 5) for O */
    {
        game_t g;
        game_init(&g, 12, 10, 11, 1, 2);
        /* Moves:
           X: (0, 0), O: (4, 9)
           X: (1, 1), O: (5, 9)
           X: (0, 2), O: (6, 9)
           X: (1, 3), O: (7, 9)
           X: (0, 4), O: (8, 9) -> WIN
 */
        game_make_move(&g, CELL_X, 0, 0); game_make_move(&g, CELL_O, 4, 9);
        game_make_move(&g, CELL_X, 1, 1); game_make_move(&g, CELL_O, 5, 9);
        game_make_move(&g, CELL_X, 0, 2); game_make_move(&g, CELL_O, 6, 9);
        game_make_move(&g, CELL_X, 1, 3); game_make_move(&g, CELL_O, 7, 9);
        TEST_ASSERT(g.status == GAME_STATUS_IN_PROGRESS, "Vertical 4-in-a-row is not yet win");

        game_make_move(&g, CELL_X, 0, 4);
        bool o_won = game_make_move(&g, CELL_O, 8, 9);
        TEST_ASSERT(o_won, "Vertical 5th piece move succeeds");
        TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Game status is FINISHED after vertical win");
        TEST_ASSERT(g.result == GAME_RESULT_O_WON, "Result is O_WON for vertical 5-in-a-row");
    }

    /* Direction 3: Main Diagonal Win (\) for X */
    {
        game_t g;
        game_init(&g, 13, 10, 11, 1, 2);
        /* Moves:
           X: (1, 1), O: (0, 10)
           X: (2, 2), O: (0, 11)
           X: (3, 3), O: (0, 12)
           X: (4, 4), O: (0, 13)
           X: (5, 5) -> WIN
 */
        game_make_move(&g, CELL_X, 1, 1); game_make_move(&g, CELL_O, 0, 10);
        game_make_move(&g, CELL_X, 2, 2); game_make_move(&g, CELL_O, 0, 11);
        game_make_move(&g, CELL_X, 3, 3); game_make_move(&g, CELL_O, 0, 12);
        game_make_move(&g, CELL_X, 4, 4); game_make_move(&g, CELL_O, 0, 13);
        TEST_ASSERT(g.status == GAME_STATUS_IN_PROGRESS, "Main diagonal 4 pieces is not win");

        game_make_move(&g, CELL_X, 5, 5);
        TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Game status is FINISHED after main diagonal win");
        TEST_ASSERT(g.result == GAME_RESULT_X_WON, "Result is X_WON for main diagonal win");
    }

    /* Direction 4: Anti-Diagonal Win (/) for O */
    {
        game_t g;
        game_init(&g, 14, 10, 11, 1, 2);
        /* Moves:
           X: (0, 0), O: (8, 2)
           X: (1, 1), O: (7, 3)
           X: (0, 2), O: (6, 4)
           X: (1, 3), O: (5, 5)
           X: (0, 4), O: (4, 6) -> WIN
 */
        game_make_move(&g, CELL_X, 0, 0); game_make_move(&g, CELL_O, 8, 2);
        game_make_move(&g, CELL_X, 1, 1); game_make_move(&g, CELL_O, 7, 3);
        game_make_move(&g, CELL_X, 0, 2); game_make_move(&g, CELL_O, 6, 4);
        game_make_move(&g, CELL_X, 1, 3); game_make_move(&g, CELL_O, 5, 5);
        TEST_ASSERT(g.status == GAME_STATUS_IN_PROGRESS, "Anti-diagonal 4 pieces is not win");

        game_make_move(&g, CELL_X, 0, 4);
        bool o_won = game_make_move(&g, CELL_O, 4, 6);
        TEST_ASSERT(o_won, "Anti-diagonal 5th piece move succeeds");
        TEST_ASSERT(g.status == GAME_STATUS_FINISHED, "Game status is FINISHED after anti-diagonal win");
        TEST_ASSERT(g.result == GAME_RESULT_O_WON, "Result is O_WON for anti-diagonal win");
    }
}

void test_overline_win_condition(void) {
    /* 5a: Horizontal overline with 6 consecutive pieces */
    {
        game_t g;
        game_init(&g, 20, 10, 11, 1, 2);
        for (int c = 2; c <= 7; ++c) {
            g.board[4][c] = CELL_X;
        }
        TEST_ASSERT(game_check_win(&g, 4, 2), "Horizontal overline (6 pieces) at head is win");
        TEST_ASSERT(game_check_win(&g, 4, 5), "Horizontal overline (6 pieces) at middle is win");
        TEST_ASSERT(game_check_win(&g, 4, 7), "Horizontal overline (6 pieces) at tail is win");
    }

    /* 5b: Vertical overline with 6 consecutive pieces */
    {
        game_t g;
        game_init(&g, 21, 10, 11, 1, 2);
        for (int r = 3; r <= 8; ++r) {
            g.board[r][5] = CELL_O;
        }
        TEST_ASSERT(game_check_win(&g, 3, 5), "Vertical overline (6 pieces) at head is win");
        TEST_ASSERT(game_check_win(&g, 6, 5), "Vertical overline (6 pieces) at middle is win");
        TEST_ASSERT(game_check_win(&g, 8, 5), "Vertical overline (6 pieces) at tail is win");
    }

    /* 5c: Main diagonal overline with 6 consecutive pieces */
    {
        game_t g;
        game_init(&g, 22, 10, 11, 1, 2);
        for (int i = 0; i < 6; ++i) {
            g.board[3 + i][2 + i] = CELL_X;
        }
        TEST_ASSERT(game_check_win(&g, 3, 2), "Main diagonal overline (6 pieces) at head is win");
        TEST_ASSERT(game_check_win(&g, 5, 4), "Main diagonal overline (6 pieces) at middle is win");
        TEST_ASSERT(game_check_win(&g, 8, 7), "Main diagonal overline (6 pieces) at tail is win");
    }

    /* 5d: Anti-diagonal overline with 6 consecutive pieces */
    {
        game_t g;
        game_init(&g, 23, 10, 11, 1, 2);
        for (int i = 0; i < 6; ++i) {
            g.board[9 - i][2 + i] = CELL_O;
        }
        TEST_ASSERT(game_check_win(&g, 9, 2), "Anti-diagonal overline (6 pieces) at head is win");
        TEST_ASSERT(game_check_win(&g, 7, 4), "Anti-diagonal overline (6 pieces) at middle is win");
        TEST_ASSERT(game_check_win(&g, 4, 7), "Anti-diagonal overline (6 pieces) at tail is win");
    }

    /* 5e: Long overline with 7 consecutive pieces */
    {
        game_t g;
        game_init(&g, 24, 10, 11, 1, 2);
        for (int c = 1; c <= 7; ++c) {
            g.board[8][c] = CELL_X;
        }
        TEST_ASSERT(game_check_win(&g, 8, 4), "Overline with 7 consecutive pieces is win");
    }

    /* 5f: Overline blocked at both ends by opponent (freestyle Gomoku: still a win) */
    {
        game_t g;
        game_init(&g, 25, 10, 11, 1, 2);
        g.board[5][1] = CELL_O; /* Block left */
        for (int c = 2; c <= 7; ++c) {
            g.board[5][c] = CELL_X; /* 6 X pieces */
        }
        g.board[5][8] = CELL_O; /* Block right */
        TEST_ASSERT(game_check_win(&g, 5, 4), "Overline blocked at both ends is recognized as WIN");
    }
}

void test_four_corners_wins(void) {
    /* Corner 1: Top-Left (0, 0) */
    {
        /* Horizontal at row 0 */
        game_t g;
        game_init(&g, 30, 10, 11, 1, 2);
        for (int c = 0; c < 5; ++c) g.board[0][c] = CELL_X;
        TEST_ASSERT(game_check_win(&g, 0, 0), "Corner (0,0) horizontal win verified");

        /* Vertical at col 0 */
        game_reset_board(&g);
        for (int r = 0; r < 5; ++r) g.board[r][0] = CELL_X;
        TEST_ASSERT(game_check_win(&g, 0, 0), "Corner (0,0) vertical win verified");

        /* Main diagonal from (0,0) */
        game_reset_board(&g);
        for (int i = 0; i < 5; ++i) g.board[i][i] = CELL_X;
        TEST_ASSERT(game_check_win(&g, 0, 0), "Corner (0,0) main diagonal win verified");
    }

    /* Corner 2: Top-Right (0, 14) */
    {
        /* Horizontal ending at (0, 14) */
        game_t g;
        game_init(&g, 31, 10, 11, 1, 2);
        for (int c = 10; c <= 14; ++c) g.board[0][c] = CELL_O;
        TEST_ASSERT(game_check_win(&g, 0, 14), "Corner (0,14) horizontal win verified");

        /* Vertical starting at (0, 14) */
        game_reset_board(&g);
        for (int r = 0; r < 5; ++r) g.board[r][14] = CELL_O;
        TEST_ASSERT(game_check_win(&g, 0, 14), "Corner (0,14) vertical win verified");

        /* Anti-diagonal starting at (0, 14) */
        game_reset_board(&g);
        for (int i = 0; i < 5; ++i) g.board[i][14 - i] = CELL_O;
        TEST_ASSERT(game_check_win(&g, 0, 14), "Corner (0,14) anti-diagonal win verified");
    }

    /* Corner 3: Bottom-Left (14, 0) */
    {
        /* Horizontal starting at (14, 0) */
        game_t g;
        game_init(&g, 32, 10, 11, 1, 2);
        for (int c = 0; c < 5; ++c) g.board[14][c] = CELL_X;
        TEST_ASSERT(game_check_win(&g, 14, 0), "Corner (14,0) horizontal win verified");

        /* Vertical ending at (14, 0) */
        game_reset_board(&g);
        for (int r = 10; r <= 14; ++r) g.board[r][0] = CELL_X;
        TEST_ASSERT(game_check_win(&g, 14, 0), "Corner (14,0) vertical win verified");

        /* Anti-diagonal ending at (14, 0) */
        game_reset_board(&g);
        for (int i = 0; i < 5; ++i) g.board[14 - i][i] = CELL_X;
        TEST_ASSERT(game_check_win(&g, 14, 0), "Corner (14,0) anti-diagonal win verified");
    }

    /* Corner 4: Bottom-Right (14, 14) */
    {
        /* Horizontal ending at (14, 14) */
        game_t g;
        game_init(&g, 33, 10, 11, 1, 2);
        for (int c = 10; c <= 14; ++c) g.board[14][c] = CELL_O;
        TEST_ASSERT(game_check_win(&g, 14, 14), "Corner (14,14) horizontal win verified");

        /* Vertical ending at (14, 14) */
        game_reset_board(&g);
        for (int r = 10; r <= 14; ++r) g.board[r][14] = CELL_O;
        TEST_ASSERT(game_check_win(&g, 14, 14), "Corner (14,14) vertical win verified");

        /* Main diagonal ending at (14, 14) */
        game_reset_board(&g);
        for (int i = 0; i < 5; ++i) g.board[14 - i][14 - i] = CELL_O;
        TEST_ASSERT(game_check_win(&g, 14, 14), "Corner (14,14) main diagonal win verified");
    }
}
