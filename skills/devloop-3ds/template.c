// A self-running test: does its work, keeps the log in memory, writes it once at the end and exits back to Dev Loop.
// Replace work() and the names. SPDX-License-Identifier: MIT
#include "devloop_return.h" // from the root of the devloop-3ds repo
#include <stdarg.h>
#include <stdlib.h>

#define LOG_FILE "sdmc:/3ds/mytest-log.txt"
#define RUNS 200

static char text[16384];
static size_t used;
static void note(const char *format, ...) {
    va_list a;
    va_start(a, format);
    const int n = vsnprintf(text + used, sizeof text - used, format, a);
    va_end(a);
    if (n > 0) used = used + n < sizeof text ? used + n : sizeof text - 1;
}

static volatile u32 sink; // the compiler can't drop work whose result ends up here
static void work(void) {
    u32 x = 1;
    for (int i = 0; i < 100000; ++i) x = x * 1664525 + 1013904223;
    sink = x;
}

static int by_size(const void *a, const void *b) {
    const float x = *(const float *)a, y = *(const float *)b;
    return (x > y) - (x < y);
}

static void measure(const char *name, bool speedup) {
    static float ms[RUNS];
    osSetSpeedupEnable(speedup);
    for (int i = 0; i < 5; ++i) work(); // warm up
    for (int i = 0; i < RUNS && aptMainLoop(); ++i) {
        const u64 t = svcGetSystemTick();
        work();
        ms[i] = (svcGetSystemTick() - t) / CPU_TICKS_PER_MSEC;
    }
    qsort(ms, RUNS, sizeof *ms, by_size);
    note("%s: median %.4f ms, min %.4f, max %.4f\n", name, ms[RUNS / 2], ms[0], ms[RUNS - 1]);
}

int main(void) {
    gfxInitDefault();
    const Result back = devloop_return();
    bool new3ds = false;
    APT_CheckNew3DS(&new3ds);
    note("mytest, built %s %s, return %08lx, new3ds %d\n", __DATE__, __TIME__, back, new3ds);

    for (int round = 0; round < 2; ++round) { // take turns, so a drift shows
        measure("speedup on ", true);
        measure("speedup off", false);
    }

    note("the end\n");
    FILE *f = fopen(LOG_FILE, "w");
    if (f) { fwrite(text, 1, used, f); fclose(f); }
    gfxExit();
    return 0;
}
