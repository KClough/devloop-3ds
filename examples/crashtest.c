// crashtest: crashes on purpose, to check devloop_watchdog.h. The 3DS restarts by itself afterwards.
// The first word in /3ds/crashmode.txt says how; without the file it's "main":
//   main       the main thread reads address 0x10
//   thread     a second thread does
//   both       both do, at the same moment
//   stack      the main thread, with a broken stack pointer
//   undefined  the main thread runs an undefined instruction
//   jump       the main thread jumps to address 0x20
//   lock       the main thread crashes inside malloc's lock, which the save function then waits for
//   save       the main thread crashes, then the save function does too
//   late       the main thread freezes, and the second thread crashes while the log is being saved
//   when       nothing crashes; it only logs when the console was started
//
// To see whether the 3DS restarted by itself, run "when" afterwards: "started" there minus "now" in the crash's log is the
// time from the crash to the restart. A few seconds means nobody did it by hand.
//
// Azahar never calls crash handlers, so there the program plays the kernel's part itself, from what libctru and Luma3DS
// say about it. Only the console shows whether the kernel does the same.
// SPDX-License-Identifier: MIT
#include "../devloop_return.h"
#include "../devloop_watchdog.h"
#include <malloc.h>
#include <reent.h>

void __malloc_lock(struct _reent *);

static char mode[16] = "main", text[512];
static u32 *main_tls;
static s64 emulator;
static volatile bool worker_go, worker_ready, saving;

// Each crashes at its first instruction, so its address is the pc that the note should show
static __attribute__((naked, noinline, target("arm"))) void crash_read(u32 address) { __asm__("ldr r0, [r0]\nbx lr"); }
static __attribute__((naked, noinline, target("arm"))) void crash_undefined(u32 address) { __asm__("udf #0\nbx lr"); }
static __attribute__((naked, noinline, target("arm"))) void crash_stack(u32 address) {
    __asm__("mov sp, #0x40\nldr r0, [r0]\nbx lr");
}

// What the kernel does for a crash: the thread's own handler, or else the main thread's
static __attribute__((naked, target("arm"), noreturn)) void enter(void *info, void *regs, u32 handler, u32 stack) {
    __asm__("mov sp, r3\nbx r2");
}
static void act_out(ERRF_ExceptionType type, u32 pc, u32 far, u32 sp) {
    const u32 *tls = getThreadLocalStorage();
    if (!tls[0x40 / 4]) tls = main_tls;
    ERRF_ExceptionData *d = (ERRF_ExceptionData *)tls[0x48 / 4];
    memset(d, 0, sizeof *d);
    d->excep.type = type;
    d->excep.far = far;
    d->regs.pc = pc;
    d->regs.lr = (u32)__builtin_return_address(0);
    d->regs.sp = sp;
    enter(&d->excep, &d->regs, tls[0x40 / 4], tls[0x44 / 4]);
}

static __attribute__((noinline)) void crash(void) {
    const u32 sp = (u32)__builtin_frame_address(0);
    if (!strcmp(mode, "undefined")) {
        if (emulator) act_out(ERRF_EXCEPTION_UNDEFINED, (u32)crash_undefined, 0, sp);
        crash_undefined(0);
    } else if (!strcmp(mode, "jump")) {
        if (emulator) act_out(ERRF_EXCEPTION_PREFETCH_ABORT, 0x20, 0x20, sp);
        ((void (*)(void))0x20)();
    } else if (!strcmp(mode, "stack")) {
        if (emulator) act_out(ERRF_EXCEPTION_DATA_ABORT, (u32)crash_stack + 4, 0x10, 0x40);
        crash_stack(0x10);
    } else {
        if (emulator) act_out(ERRF_EXCEPTION_DATA_ABORT, (u32)crash_read, 0x10, sp);
        crash_read(0x10);
    }
}

static void worker(void *arg) {
    devloop_thread("worker");
    worker_ready = true;
    if (!strcmp(mode, "late")) while (!saving) svcSleepThread(1000000);
    while (!worker_go) {}
    crash();
}

static void save_log(void) {
    saving = true;
    if (!strcmp(mode, "save")) crash();
    if (!strcmp(mode, "late")) svcSleepThread(1000000000LL); // the worker crashes now
    FILE *f = fopen("sdmc:/3ds/crashtest.txt", "w");
    if (!f) return;
    const u64 now = osGetTime(), up = svcGetSystemTick() / CPU_TICKS_PER_MSEC; // the ticks count from the console's start
    fprintf(f, "%snow %.1f s, console started %.1f s\n", text, now / 1000.0, (now - up) / 1000.0);
    fprintf(f, "crashes %lu\nthe end\n", (unsigned long)devloop_dog_raw.count);
    fclose(f);
}

int main(void) {
    gfxInitDefault();
    consoleInit(GFX_TOP, NULL);
    const Result back = devloop_return();
    FILE *f = fopen("sdmc:/3ds/crashmode.txt", "r");
    if (f) {
        if (fscanf(f, "%15s", mode) != 1) strcpy(mode, "main");
        fclose(f);
    }
    main_tls = getThreadLocalStorage();
    if (R_FAILED(svcGetSystemInfo(&emulator, 0x20000, 0))) emulator = 0;
    bool new3ds = false;
    APT_CheckNew3DS(&new3ds);

    const bool only_when = !strcmp(mode, "when");
    const Result rc = only_when ? 0 : devloop_watchdog("crashtest", 4, save_log);
    snprintf(text, sizeof text,
             "crashtest %s %s\nmode %s, emulator %d, new3ds %d, return %08lx, watchdog %08lx\n"
             "pc should be: read %08lx, undefined %08lx, stack %08lx, jump 00000020\n",
             __DATE__, __TIME__, mode, (int)emulator, new3ds, back, rc, (u32)crash_read, (u32)crash_undefined,
             (u32)crash_stack + 4);
    if (only_when) {
        save_log();
        gfxExit();
        return 0;
    }
    printf("%s\nThe 3DS should restart by itself.\n", text);

    const bool second = !strcmp(mode, "thread") || !strcmp(mode, "both") || !strcmp(mode, "late");
    if (second && !threadCreate(worker, NULL, 4096, 0x31, new3ds ? 2 : -2, true)) printf("no second thread\n");
    while (second && !worker_ready) svcSleepThread(1000000);

    for (int frames = 0; aptMainLoop() && frames < 1800; ++frames) {
        devloop_alive();
        gfxFlushBuffers();
        gspWaitForVBlank();
        if (frames != 60) continue;
        worker_go = second;
        if (!strcmp(mode, "late")) for (;;) svcSleepThread(1000000000LL);
        if (!strcmp(mode, "thread")) continue;
        if (!strcmp(mode, "lock")) __malloc_lock(_REENT);
        crash();
    }
    // Only gets here if nothing caught the crash
    strcat(text, "STILL RUNNING: the watchdog did not catch it\n");
    save_log();
    gfxExit();
    return 0;
}
