#ifndef CARO_STORAGE_INTERNAL_H
#define CARO_STORAGE_INTERNAL_H

#include "storage.h"
#include <sqlite3.h>
#include <pthread.h>
#include <string.h>
#include <stdio.h>

/* Một kết nối cho cả module. Giữ khóa suốt giao dịch, kể cả lúc rollback. */
extern sqlite3 *g_db;
extern pthread_mutex_t g_storage_mutex;
int map_sqlite_err(int rc);

#endif
