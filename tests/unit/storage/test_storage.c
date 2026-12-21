#include "storage_checks.h"

int g_tests_run = 0;
int g_tests_passed = 0;

int main(void) {
    printf("=========================================\n");
    printf("     RUNNING STORAGE UNIT TESTS (M2)     \n");
    printf("=========================================\n");

    test_storage_init_and_close();
    test_storage_register_user();
    test_storage_get_user_auth();
    test_storage_get_user_stats();
    test_storage_create_game();
    test_storage_record_move();
    test_storage_settle_game_win();
    test_storage_settle_game_draw();
    test_storage_settle_game_double_settle();
    test_storage_settle_game_validation();
    test_storage_recover_crashed_games();
    test_storage_sql_injection_defense();
    test_storage_file_db_persistence();
    test_storage_abort_game();
    test_storage_get_leaderboard();
    test_storage_get_game_log();
    test_storage_busy_contention();
    test_storage_recover_preserves_finished_and_moves();
    test_storage_abort_game_with_moves();
    test_storage_error_paths();
    test_storage_get_username_by_id();
    test_storage_busy_timeout_env();

    printf("=========================================\n");
    printf("   RESULTS: %d / %d tests passed\n", g_tests_passed, g_tests_run);
    printf("=========================================\n");

    return (g_tests_passed == g_tests_run) ? 0 : 1;
}
