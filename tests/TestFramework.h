#pragma once

#include <cstdio>
#include <cstring>

namespace test {

static int g_run = 0;
static int g_failed = 0;
static const char* g_current_test = nullptr;

inline void begin(const char* name)
{
    g_current_test = name;
    fprintf(stderr, "  %s ... ", name);
}

inline void pass()
{
    g_run++;
    fprintf(stderr, "ok\n");
}

inline void fail(const char* file, int line, const char* expr)
{
    g_run++;
    g_failed++;
    fprintf(stderr, "FAIL\n    %s:%d: %s\n", file, line, expr);
}

inline int summary()
{
    fprintf(stderr, "%d/%d passed\n", g_run - g_failed, g_run);
    return g_failed > 0 ? 1 : 0;
}

} // namespace test

#define RUN_TEST(fn) do { test::begin(#fn); fn(); if (test::g_failed == _prev_failed) test::pass(); } while(0); _prev_failed = test::g_failed

#define ASSERT_TRUE(cond) do { if (!(cond)) { test::fail(__FILE__, __LINE__, #cond); return; } } while(0)
#define ASSERT_EQ(a, b)   do { if ((a) != (b)) { test::fail(__FILE__, __LINE__, #a " == " #b); return; } } while(0)
#define ASSERT_NE(a, b)   do { if ((a) == (b)) { test::fail(__FILE__, __LINE__, #a " != " #b); return; } } while(0)
#define ASSERT_GT(a, b)   do { if (!((a) > (b))) { test::fail(__FILE__, __LINE__, #a " > " #b); return; } } while(0)
#define ASSERT_LE(a, b)   do { if (!((a) <= (b))) { test::fail(__FILE__, __LINE__, #a " <= " #b); return; } } while(0)

#define ASSERT_MEM_EQ(a, b, n) do { if (memcmp((a), (b), (n)) != 0) { test::fail(__FILE__, __LINE__, "memcmp " #a " == " #b); return; } } while(0)

#define TEST_MAIN_BEGIN() int main() { int _prev_failed = 0;
#define TEST_MAIN_END()   return test::summary(); }
