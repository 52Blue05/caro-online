#include "game_checks.h"

void test_game_init_and_null_safety(void) {
    game_t g;
    memset(&g, 0xFF, sizeof(g));

    game_init(&g, 42, 10, 11, 1001, 1002);

    TEST_ASSERT(g.game_id == 42, "game_id initialized correctly");
    TEST_ASSERT(g.status == GAME_STATUS_IN_PROGRESS, "status initialized to IN_PROGRESS");
    TEST_ASSERT(g.result == GAME_RESULT_NONE, "result initialized to NONE");
    TEST_ASSERT(g.player_x_fd == 10, "player_x_fd initialized");
    TEST_ASSERT(g.player_o_fd == 11, "player_o_fd initialized");
    TEST_ASSERT(g.player_x_id == 1001, "player_x_id initialized");
    TEST_ASSERT(g.player_o_id == 1002, "player_o_id initialized");
    TEST_ASSERT(g.current_turn == CELL_X, "First turn is CELL_X");
    TEST_ASSERT(g.move_count == 0, "move_count starts at 0");
    TEST_ASSERT(g.expected_seq == 1, "expected_seq starts at 1");
    TEST_ASSERT(g.last_row == -1, "last_row starts at -1");
    TEST_ASSERT(g.last_col == -1, "last_col starts at -1");

    /* Verify all 225 cells are empty */
    bool all_empty = true;
    for (int r = 0; r < CARO_BOARD_SIZE; ++r) {
        for (int c = 0; c < CARO_BOARD_SIZE; ++c) {
            if (g.board[r][c] != CELL_EMPTY || game_get_cell(&g, r, c) != CELL_EMPTY) {
                all_empty = false;
            }
        }
    }
    TEST_ASSERT(all_empty, "All 225 cells initialized to CELL_EMPTY");

    /* NULL Pointer Safety */
    game_init(NULL, 1, 0, 0, 0, 0);
    game_reset_board(NULL);
    TEST_ASSERT(!game_is_valid_move(NULL, 0, 0), "game_is_valid_move(NULL) returns false");
    TEST_ASSERT(game_get_cell(NULL, 0, 0) == CELL_EMPTY, "game_get_cell(NULL) returns CELL_EMPTY");
    TEST_ASSERT(!game_check_win(NULL, 0, 0), "game_check_win(NULL) returns false");
    TEST_ASSERT(!game_is_board_full(NULL), "game_is_board_full(NULL) returns false");
    TEST_ASSERT(!game_make_move(NULL, CELL_X, 0, 0), "game_make_move(NULL) returns false");
}

void test_board_boundaries(void) {
    game_t g;
    game_init(&g, 1, 10, 11, 100, 200);

    /* Valid 0-indexed coordinates [0..14] */
    TEST_ASSERT(game_is_valid_move(&g, 0, 0), "Corner (0, 0) is valid");
    TEST_ASSERT(game_is_valid_move(&g, 0, 14), "Corner (0, 14) is valid");
    TEST_ASSERT(game_is_valid_move(&g, 14, 0), "Corner (14, 0) is valid");
    TEST_ASSERT(game_is_valid_move(&g, 14, 14), "Corner (14, 14) is valid");
    TEST_ASSERT(game_is_valid_move(&g, 7, 7), "Center (7, 7) is valid");

    /* Out of bounds: negative coordinates */
    TEST_ASSERT(!game_is_valid_move(&g, -1, 0), "Reject row = -1");
    TEST_ASSERT(!game_is_valid_move(&g, -10, 0), "Reject row = -10");
    TEST_ASSERT(!game_is_valid_move(&g, 0, -1), "Reject col = -1");
    TEST_ASSERT(!game_is_valid_move(&g, 0, -10), "Reject col = -10");
    TEST_ASSERT(!game_is_valid_move(&g, -1, -1), "Reject both row and col = -1");

    /* Out of bounds: coordinates >= 15 */
    TEST_ASSERT(!game_is_valid_move(&g, 15, 0), "Reject row = 15");
    TEST_ASSERT(!game_is_valid_move(&g, 100, 0), "Reject row = 100");
    TEST_ASSERT(!game_is_valid_move(&g, 0, 15), "Reject col = 15");
    TEST_ASSERT(!game_is_valid_move(&g, 0, 100), "Reject col = 100");
    TEST_ASSERT(!game_is_valid_move(&g, 15, 15), "Reject both row and col = 15");
    TEST_ASSERT(!game_is_valid_move(&g, 999, 999), "Reject large out of bounds");

    /* game_get_cell out-of-bounds behavior */
    TEST_ASSERT(game_get_cell(&g, -1, 0) == CELL_EMPTY, "game_get_cell(-1, 0) returns CELL_EMPTY");
    TEST_ASSERT(game_get_cell(&g, 0, 15) == CELL_EMPTY, "game_get_cell(0, 15) returns CELL_EMPTY");
    TEST_ASSERT(game_get_cell(&g, 15, 15) == CELL_EMPTY, "game_get_cell(15, 15) returns CELL_EMPTY");
    TEST_ASSERT(game_get_cell(&g, -5, -5) == CELL_EMPTY, "game_get_cell(-5, -5) returns CELL_EMPTY");

    /* game_check_win out-of-bounds safety */
    TEST_ASSERT(!game_check_win(&g, -1, 0), "game_check_win(-1, 0) returns false");
    TEST_ASSERT(!game_check_win(&g, 0, 15), "game_check_win(0, 15) returns false");
    TEST_ASSERT(!game_check_win(&g, 15, 15), "game_check_win(15, 15) returns false");
}

void test_move_placement_and_occupied_cells(void) {
    game_t g;
    game_init(&g, 2, 10, 11, 101, 102);

    /* O cannot move when current_turn is X */
    TEST_ASSERT(!game_make_move(&g, CELL_O, 5, 5), "CELL_O cannot move on CELL_X turn");
    TEST_ASSERT(g.board[5][5] == CELL_EMPTY, "Cell (5, 5) remains empty after invalid turn move");
    TEST_ASSERT(g.current_turn == CELL_X, "Turn remains CELL_X");
    TEST_ASSERT(g.expected_seq == 1, "expected_seq remains 1");

    /* Valid move by X */
    bool ok = game_make_move(&g, CELL_X, 5, 5);
    TEST_ASSERT(ok, "CELL_X valid move succeeds");
    TEST_ASSERT(game_get_cell(&g, 5, 5) == CELL_X, "Cell (5, 5) contains CELL_X");
    TEST_ASSERT(g.last_row == 5, "last_row updated to 5");
    TEST_ASSERT(g.last_col == 5, "last_col updated to 5");
    TEST_ASSERT(g.move_count == 1, "move_count incremented to 1");
    TEST_ASSERT(g.expected_seq == 2, "expected_seq incremented to 2");
    TEST_ASSERT(g.current_turn == CELL_O, "current_turn switched to CELL_O");

    /* Occupied cell rejection */
    TEST_ASSERT(!game_is_valid_move(&g, 5, 5), "Occupied cell (5, 5) is invalid for new move");
    TEST_ASSERT(!game_make_move(&g, CELL_O, 5, 5), "CELL_O cannot play on occupied cell (5, 5)");
    TEST_ASSERT(g.current_turn == CELL_O, "Turn remains CELL_O after rejected occupied move");
    TEST_ASSERT(g.move_count == 1, "move_count untouched after rejected move");
    TEST_ASSERT(g.expected_seq == 2, "expected_seq untouched after rejected move");

    /* Valid move by O */
    ok = game_make_move(&g, CELL_O, 5, 6);
    TEST_ASSERT(ok, "CELL_O valid move succeeds");
    TEST_ASSERT(game_get_cell(&g, 5, 6) == CELL_O, "Cell (5, 6) contains CELL_O");
    TEST_ASSERT(g.current_turn == CELL_X, "current_turn switched back to CELL_X");
    TEST_ASSERT(g.move_count == 2, "move_count incremented to 2");
    TEST_ASSERT(g.expected_seq == 3, "expected_seq incremented to 3");

    /* X cannot play on O's cell */
    TEST_ASSERT(!game_is_valid_move(&g, 5, 6), "Occupied cell (5, 6) is invalid for X");
    TEST_ASSERT(!game_make_move(&g, CELL_X, 5, 6), "CELL_X cannot play on occupied cell (5, 6)");
}
