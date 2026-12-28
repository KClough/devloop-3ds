// loopcheck: the smallest program that fits the loop. It runs for 3 seconds, writes a report and exits back to Dev Loop.
// SPDX-License-Identifier: MIT
#include "../devloop_return.h"

int main(void) {
    gfxInitDefault();
    consoleInit(GFX_TOP, NULL);
    const Result rc = devloop_return();
    bool new3ds = false;
    APT_CheckNew3DS(&new3ds);
    printf("Loop check: back to Dev Loop in 3 s\n");

    const u64 start = svcGetSystemTick();
    int frames = 0;
    while (aptMainLoop() && frames < 180) {
        ++frames;
        gfxFlushBuffers();
        gspWaitForVBlank();
    }

    FILE *f = fopen("sdmc:/3ds/loopcheck.txt", "w");
    if (f) {
        fprintf(f, "return %08lx new3ds %d frames %d ms %.1f\n", rc, new3ds, frames,
                (svcGetSystemTick() - start) / CPU_TICKS_PER_MSEC);
        fclose(f);
    }
    gfxExit();
    return 0;
}
