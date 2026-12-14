#include "game_checks.h"

int g_tests_run = 0;
int g_tests_passed = 0;

int main(void) {
    printf("=========================================\n");
    printf("     RUNNING CARO GAME UNIT TESTS (M1)   \n");
    printf("=========================================\n");

    test_game_init_and_null_safety();
    test_board_boundaries();
    test_move_placement_and_occupied_cells();
    test_4_direction_wins();
    test_overline_win_condition();
    test_four_corners_wins();
    test_full_board_225_draw();
    test_post_game_move_rejection();
    test_rule_independence();

    printf("=========================================\n");
    printf("   RESULTS: %d / %d tests passed\n", g_tests_passed, g_tests_run);
    printf("=========================================\n");

    return (g_tests_passed == g_tests_run) ? 0 : 1;
}
