// devloop_watchdog.h: restarts the 3DS when a test build freezes. Call devloop_watchdog() once at the start of main and
// devloop_alive() in every frame. If the calls stop for longer than the limit, it leaves a note in /3ds/devloop.froze,
// runs your function (save the log there) and restarts the console. devloop.py reports the note as a failure.
// Leave it out of the builds you release. Include it in one source file only.
//
// Choose a limit well above your longest loading time. It can't help when the whole system has locked up, and somebody
// still has to open Dev Loop after the restart.
// SPDX-License-Identifier: MIT
#pragma once
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#define DEVLOOP_FROZE "/3ds/devloop.froze"

static struct {
    volatile u32 beats;
    volatile bool paused; // the HOME Menu is open or the lid is closed
    u32 limit;            // seconds
    char name[64];
    void (*save)(void);
    LightEvent fire;
    aptHookCookie hook;
} devloop_dog;

static inline void devloop_alive(void) { ++devloop_dog.beats; }

static void devloop_dog_apt(APT_HookType type, void *arg) {
    (void)arg;
    if (type == APTHOOK_ONSUSPEND || type == APTHOOK_ONSLEEP) devloop_dog.paused = true;
    if (type == APTHOOK_ONRESTORE || type == APTHOOK_ONWAKEUP) { devloop_alive(); devloop_dog.paused = false; }
}

// Runs apart from the timer: if the card is what hangs, this never ends and the restart comes anyway.
static void devloop_dog_save(void *arg) {
    (void)arg;
    LightEvent_Wait(&devloop_dog.fire);
    char text[128];
    const int n = snprintf(text, sizeof text, "%s: no frame for %lu s\n", devloop_dog.name, (unsigned long)devloop_dog.limit);
    FS_Archive card;
    Handle f;
    if (R_SUCCEEDED(FSUSER_OpenArchive(&card, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, "")))) {
        if (R_SUCCEEDED(FSUSER_OpenFile(&f, card, fsMakePath(PATH_ASCII, DEVLOOP_FROZE), FS_OPEN_WRITE | FS_OPEN_CREATE, 0))) {
            u32 written;
            FSFILE_SetSize(f, n);
            FSFILE_Write(f, &written, 0, text, n, FS_WRITE_FLUSH);
            FSFILE_Close(f);
        }
        FSUSER_CloseArchive(card);
    }
    if (devloop_dog.save) devloop_dog.save();
}

static void devloop_dog_watch(void *saver) {
    u32 last = devloop_dog.beats, still = 0;
    while (still < devloop_dog.limit) {
        svcSleepThread(1000000000LL);
        if (devloop_dog.paused || devloop_dog.beats != last) still = 0;
        else ++still;
        last = devloop_dog.beats;
    }
    LightEvent_Signal(&devloop_dog.fire);
    threadJoin((Thread)saver, 5000000000LL);
    for (;;) {
        PTMSYSM_RebootAsync(3000000000LL);
        svcSleepThread(10000000000LL);
    }
}

// name: which build this is, for the note. save: may be NULL; runs on a thread of its own and has 5 seconds. Don't wait
// for a lock in it that the frozen code may hold, and don't touch the GPU.
static inline Result devloop_watchdog(const char *name, u32 seconds, void (*save)(void)) {
    snprintf(devloop_dog.name, sizeof devloop_dog.name, "%s", name);
    devloop_dog.limit = seconds;
    devloop_dog.save = save;
    LightEvent_Init(&devloop_dog.fire, RESET_ONESHOT);
    const Result rc = ptmSysmInit(); // now, because a frozen program may hold the locks this needs
    if (R_FAILED(rc)) return rc;
    // Above the game's threads, or a busy loop would starve them. They sleep all the time.
    Thread saver = threadCreate(devloop_dog_save, NULL, 8192, 0x18, -2, true);
    if (!saver) return -1;
    if (!threadCreate(devloop_dog_watch, saver, 4096, 0x18, -2, true)) return -1;
    aptHook(&devloop_dog.hook, devloop_dog_apt, NULL);
    return 0;
}
