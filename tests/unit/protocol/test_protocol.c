#include "protocol_checks.h"

int g_tests_run = 0;
int g_tests_passed = 0;

int main(void) {
    printf("=========================================\n");
    printf("   RUNNING PROTOCOL UNIT TESTS (T1H2)   \n");
    printf("=========================================\n");

    test_pack_frame_basic();
    test_pack_frame_auto_newline();
    test_unpack_frame_complete();
    test_unpack_partial_header();
    test_unpack_partial_payload();
    test_unpack_coalesced_frames();
    test_unpack_missing_newline_rejected();
    test_unpack_gigantic_frame_rejected();
    test_parse_msg_various();
    test_helpers();
    test_parse_msg_missing_tokens();
    test_parse_msg_integer_overflow();
    test_parse_msg_negative_numbers();
    test_parse_msg_non_numeric();
    test_parse_msg_out_of_range_coords();
    test_unpack_oversized_payload_header();
    test_parse_msg_err_formats();
    test_online_list_many_users();
    test_leaderboard_protocol();
    test_game_log_protocol();
    test_stats_update_protocol();
    test_cmd_table_roundtrip();

    printf("=========================================\n");
    printf("   RESULTS: %d / %d tests passed\n", g_tests_passed, g_tests_run);
    printf("=========================================\n");

    return (g_tests_passed == g_tests_run) ? 0 : 1;
}
