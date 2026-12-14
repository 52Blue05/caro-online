#ifndef CARO_TEST_CHECKS_H
#define CARO_TEST_CHECKS_H
#include <stdio.h>

extern int g_tests_run;
extern int g_tests_passed;

#define TEST_ASSERT(cond, msg) do { \
    g_tests_run++; \
    if (!(cond)) { \
        printf("[-] FAIL: %s (%s:%d): %s\n", __func__, __FILE__, __LINE__, msg); \
    } else { \
        g_tests_passed++; \
        printf("[+] PASS: %s: %s\n", __func__, msg); \
    } \
} while(0)

#endif
