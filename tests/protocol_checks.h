#ifndef CARO_TEST_PROTOCOL_H
#define CARO_TEST_PROTOCOL_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "protocol.h"

#include "checks.h"

void test_pack_frame_basic(void);
void test_pack_frame_auto_newline(void);
void test_unpack_frame_complete(void);
void test_unpack_partial_header(void);
void test_unpack_partial_payload(void);
void test_unpack_coalesced_frames(void);
void test_unpack_missing_newline_rejected(void);
void test_unpack_gigantic_frame_rejected(void);
void test_parse_msg_various(void);
void test_helpers(void);
void test_parse_msg_missing_tokens(void);
void test_parse_msg_integer_overflow(void);
void test_parse_msg_negative_numbers(void);
void test_parse_msg_non_numeric(void);
void test_parse_msg_out_of_range_coords(void);
void test_unpack_oversized_payload_header(void);
void test_parse_msg_err_formats(void);
void test_online_list_many_users(void);
void test_leaderboard_protocol(void);
void test_game_log_protocol(void);
void test_stats_update_protocol(void);
void test_cmd_table_roundtrip(void);
#endif
