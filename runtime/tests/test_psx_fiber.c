/* psx_fiber: switching, resume order, register/FP preservation, deep stacks.
 * Built against whichever backend the platform selects; the host build also
 * compiles it with -DPSX_FIBER_ASM to cover the Android assembly backend. */
#include "psx_fiber.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static psx_fiber_t s_main, s_a, s_b;
static int s_log[64], s_n;
static volatile double s_fp_seen;

static void note(int v) { if (s_n < 64) s_log[s_n++] = v; }

/* Recursion that keeps values live across the switch in callee-saved
 * registers and on the fiber stack. */
static int deep(int depth, psx_fiber_t back)
{
    char pad[512];
    memset(pad, depth & 0xFF, sizeof pad);
    if (depth == 0) {
        psx_fiber_switch(back);
        return pad[7];
    }
    int r = deep(depth - 1, back);
    return r + (pad[depth % sizeof pad] == (char)(depth & 0xFF) ? 1 : 1000);
}

static void fiber_a(void* arg)
{
    const double x = *(double*)arg;
    double acc = x;
    for (int i = 0; i < 3; i++) {
        note(10 + i);
        acc = acc * 1.5 + 0.25;
        psx_fiber_switch(s_b);
    }
    s_fp_seen = acc;
    note(20 + deep(200, s_main));   /* suspend deep inside the recursion */
    note(99);
    psx_fiber_switch(s_main);
    for (;;) psx_fiber_switch(s_main);
}

static void fiber_b(void* arg)
{
    (void)arg;
    for (int i = 0; ; i++) {
        note(30 + i);
        psx_fiber_switch(s_a);
    }
}

int main(void)
{
    s_main = psx_fiber_convert_thread();
    CHECK(s_main != NULL);
    CHECK(psx_fiber_convert_thread() == s_main);
    CHECK(psx_fiber_current() == s_main);

    double seed = 2.0;
    s_a = psx_fiber_create(256 * 1024, fiber_a, &seed);
    s_b = psx_fiber_create(64 * 1024, fiber_b, NULL);
    CHECK(s_a && s_b);

    /* Live values on the main stack and in FP registers across switches. */
    volatile double keep = sqrt(2.0);
    const double before = keep * 3.0;

    psx_fiber_switch(s_a);          /* runs a/b ping-pong, a then parks deep */
    CHECK(psx_fiber_current() == s_main);
    CHECK(fabs(keep * 3.0 - before) < 1e-12);

    const int expect1[] = { 10, 30, 11, 31, 12, 32 };
    CHECK(s_n == 6);
    CHECK(memcmp(s_log, expect1, sizeof expect1) == 0);
    double acc = 2.0;
    for (int i = 0; i < 3; i++) acc = acc * 1.5 + 0.25;
    CHECK(s_fp_seen == acc);

    psx_fiber_switch(s_a);          /* unwinds the recursion, notes 20+r, 99 */
    CHECK(s_n == 8);
    CHECK(s_log[6] == 20 + 200 + 0);   /* pad[7] at depth 0 is 0, +1 per level */
    CHECK(s_log[7] == 99);

    /* Switching to the running fiber is a no-op. */
    psx_fiber_switch(s_main);
    CHECK(psx_fiber_current() == s_main);

    /* Many short round trips. */
    for (int i = 0; i < 100000; i++) psx_fiber_switch(s_a);
    CHECK(psx_fiber_current() == s_main);

    psx_fiber_destroy(s_a);
    psx_fiber_destroy(s_b);
    puts("psx_fiber_test: OK");
    return 0;
}
