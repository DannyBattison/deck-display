/* A tiny test harness: no dependencies, readable output, non-zero exit code on failure. */
#ifndef DD_TEST_HARNESS_H
#define DD_TEST_HARNESS_H

#include <stdio.h>
#include <string.h>

#ifdef _MSC_VER
#pragma warning(disable : 4127)   /* "conditional expression is constant" from do { } while (0) in the macros below */
#endif

static int g_checks = 0, g_failed_checks = 0, g_tests = 0, g_failed_tests = 0;

#define CHECK(cond) do { g_checks++; if (!(cond)) { g_failed_checks++; printf("    FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_EQ_INT(a, b) do { long long _a = (long long)(a), _b = (long long)(b); g_checks++; \
    if (_a != _b) { g_failed_checks++; printf("    FAIL %s:%d  %s == %s  (got %lld, wanted %lld)\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)
#define CHECK_EQ_STR(a, b) do { const char* _a = (a); const char* _b = (b); g_checks++; \
    if (strcmp(_a, _b) != 0) { g_failed_checks++; printf("    FAIL %s:%d  %s == %s  (got \"%s\", wanted \"%s\")\n", __FILE__, __LINE__, #a, #b, _a, _b); } } while (0)

#define RUN_TEST(fn) do { int _before = g_failed_checks; g_tests++; fn(); \
    if (g_failed_checks != _before) { g_failed_tests++; printf("  FAIL  %s\n", #fn); } else printf("  ok    %s\n", #fn); } while (0)

#define TEST_SUMMARY() do { printf("\n%d tests, %d checks, %d failed\n", g_tests, g_checks, g_failed_checks); \
    return g_failed_checks ? 1 : 0; } while (0)

#endif
