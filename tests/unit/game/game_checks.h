#ifndef CARO_TEST_GAME_H
#define CARO_TEST_GAME_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "game.h"

#include "checks.h"

void test_game_init_and_null_safety(void);
void test_board_boundaries(void);
void test_move_placement_and_occupied_cells(void);
void test_4_direction_wins(void);
void test_overline_win_condition(void);
void test_four_corners_wins(void);
void test_full_board_225_draw(void);
void test_post_game_move_rejection(void);
void test_rule_independence(void);
#endif
