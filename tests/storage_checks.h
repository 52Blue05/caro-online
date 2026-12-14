#ifndef CARO_STORAGE_CHECKS_H
#define CARO_STORAGE_CHECKS_H
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>
#include <time.h>
#include <pthread.h>
#include <sqlite3.h>
#include "storage.h"

#include "checks.h"

void test_storage_init_and_close(void);
void test_storage_register_user(void);
void test_storage_get_user_auth(void);
void test_storage_get_user_stats(void);
void test_storage_create_game(void);
void test_storage_record_move(void);
void test_storage_settle_game_win(void);
void test_storage_settle_game_draw(void);
void test_storage_settle_game_double_settle(void);
void test_storage_settle_game_validation(void);
void test_storage_recover_crashed_games(void);
void test_storage_sql_injection_defense(void);
void test_storage_file_db_persistence(void);
void test_storage_abort_game(void);
void test_storage_get_leaderboard(void);
void test_storage_get_game_log(void);
void test_storage_busy_contention(void);
void test_storage_recover_preserves_finished_and_moves(void);
void test_storage_abort_game_with_moves(void);
void test_storage_error_paths(void);
void test_storage_get_username_by_id(void);
void test_storage_busy_timeout_env(void);
#endif
