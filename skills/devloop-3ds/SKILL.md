---
name: devloop-3ds
description: Run and measure Nintendo 3DS homebrew on a real console over Wi-Fi with Dev Loop (devloop.py). Use when a 3DS build needs testing or timing on hardware, when a log has to come back from the console, or when a CIA should be installed from the computer.
---

# Dev Loop for 3DS homebrew

`devloop.py` sends a build to a 3DS, starts it, waits until it exits and fetches its log. It's in the root of https://github.com/KClough/devloop-3ds. If you can't find it on this computer, ask where it is. `devloop.py --help` lists every command, and the repo's README covers setup. Commands exit with 0 when everything worked and 1 when anything failed; `rm` prints nothing when it worked.

Use an emulator to find out whether something works. Use the console for speed, sound, memory and anything the emulator lacks: Azahar has no homebrew loader, so `run` and `play` fail there, and it stops when a CIA is installed over an existing title.

## Before you use the console

1. **Is it in use?** Only one program runs on a 3DS at a time, and `play` replaces the receiver while it runs. Look for `ps ax | grep '[d]evloop.py'`, and for scripts that call it. Run that as a command of its own, or it finds your own shell. An emulator that has `devloop.3dsx` open doesn't count. A batch of tests has pauses, so watch for about 20 seconds, and look again right before each run. Nothing locks the console, and you can't see other computers, so ask if you have a reason to doubt. If it's in use, wait; never interrupt someone else's run.
2. **Is it there?** `devloop.py ping`. "Connection refused" or a timeout means Dev Loop isn't open, or the 3DS is off, asleep or running something else. Ask the person to open Dev Loop. "Not paired yet" means they need to read you the address and pairing code from its screen. `ping` doesn't say who answered: the address is in `~/.config/devloop-3ds/host`, or in `DEVLOOP_HOST` if that's set. If it's this computer's own address, you're talking to an emulator.
3. **May your tools reach it?** A sandbox can block the local network. That looks like a console that isn't there.

## Make a build that tests itself

Nobody presses buttons during a run, so the test build does everything itself:

- **Return to Dev Loop.** Copy `devloop_return.h` from the repo and call `devloop_return()` once, at the start of `main`. In a game, put it behind a compile switch such as `DEVLOOP` and leave it out of released builds.
- **Restart after a freeze or a crash.** Copy `devloop_watchdog.h` too, call `devloop_watchdog(name, seconds, save_log)` at the start of `main`, from the main thread, and `devloop_alive()` in every frame. `devloop_thread("name")` at the start of another thread puts its name in the crash note. Set the limit well above the longest loading time. Test builds only. In Azahar it only sees freezes, because Azahar never calls crash handlers.
- **Same input every time.** Take it from code, or from a script file sent with `--put`.
- **Exit by itself** after a fixed amount of work. Also stop when `aptMainLoop()` returns false.
- **Keep the log in memory and write it once, at the end.** Writing to the SD card during a run changes the timings.
- **Start the log with the build's date and time, and finish it with a clear last line** such as `the end`, so you can see that it's whole. `__TIME__` is the build machine's clock, which is UTC in Docker.
- **Set the speed yourself** with `osSetSpeedupEnable`, and log it together with `APT_CheckNew3DS`. Dev Loop turns the speedup on for itself, so don't rely on a default.
- **Time with `svcGetSystemTick()`** and divide by `CPU_TICKS_PER_MSEC`. On a New 3DS the tick rate is the same with the speedup on and off.
  - A game: log late frames and the longest frame as well as the average, because an average hides stutter.
  - A single function: warm up, repeat it many times, report median, min and max, let the variants take turns, and use the result so the compiler can't remove the work.
- Keep libctru results in a `Result`, never a `u32`. `R_FAILED` looks at the sign, so with a `u32` it never reports an error.

[`template.c`](template.c), next to this file, does all of this for a single function. Game projects have their own build; a single file such as the template builds with Docker alone. Put `devloop_return.h` in the same folder, then:

```bash
docker run --rm --platform linux/amd64 -e N=mytest -v "$PWD":/src -w /src devkitpro/devkitarm:20260610 sh -ec '
  $DEVKITARM/bin/arm-none-eabi-gcc -O2 -Wall -Wno-format -mword-relocations -ffunction-sections \
    -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -D__3DS__ -I$DEVKITPRO/libctru/include \
    $N.c -specs=3dsx.specs -L$DEVKITPRO/libctru/lib -lctru -lm -o $N.elf
  $DEVKITPRO/tools/bin/3dsxtool $N.elf $N.3dsx'
```

If the loop itself is in doubt, run `loopcheck.3dsx` from the repo's releases first.

## Run it

```bash
devloop.py rm /3ds/game/log.txt     # your own log from the last run; "no such file" is fine
devloop.py play build/game-test.3dsx /3ds/game-test.3dsx \
    --put script.txt=/3ds/game/test.txt --get /3ds/game/log.txt=log.txt --wait 180
```

- **`play` and `put` overwrite the build's path without asking**, and your program overwrites its log. Give both their own names, and check that they're free before the first run: `devloop.py get <card path> <file>` must answer "no such file".
- Remove your old log before each run. `play` fetches whatever is at that path, so after a crash you would get the last run's log, and the same build has the same build time.
- Set `--wait` to the expected time plus a minute. Returning to the receiver takes about 10 seconds on top of the run. Your shell's own time limit must be longer than `--wait`: if `play` is killed, the `--put` files can stay on the card.
- Exit code 0 means the program came back and every `--get` file was there. It doesn't mean the test passed: read the log, and check its first and last lines.
- `play` removes the `--put` files. The build and the log stay on the card.
- `play --put` never replaces a file. If it refuses, find out whose file that is before you remove it.
- The first write of a big file can be very slow on a card with scattered free space.

To compare two versions, run both with the same input in the same session, and repeat a run before you trust a small difference.

## When it doesn't come back

`FROZE` or `CRASHED` in the output of `play` means the build's watchdog restarted the 3DS. That is a failed run: read the log and find the cause; don't just run it again. After `CRASHED`, look up the pc and lr with `arm-none-eabi-addr2line -fe <the same build's .elf> <pc> <lr>`. The log can be missing if the crash happened while a lock was held; then check that what `--get` fetched isn't from an earlier run. If `play` refuses because an earlier run froze or crashed, fetch that run's log first, then remove `/3ds/devloop.froze`. After a restart somebody has to open Dev Loop, so ask.

After `--wait`, `play` stops with "not back". The program froze, crashed or is still running. **You can't fix that from here:** don't keep retrying. Tell the person what you sent and what it was doing, and ask them to look at the screen, restart the 3DS if needed and open Dev Loop again. Find the cause before sending the same build a second time.

## Installing a CIA

`install` replaces a title without asking on the console, so get the person's OK for that title first.

- It only accepts unique IDs in the range set with `allow`. Setting or widening that range is the person's decision. If an install is refused, tell them; don't change the range to get past it.
- Find out which build is on the console, so you don't put an older one over it. `devloop.py get /cias/<name>.cia` fetches the last one that was sent, if nobody installed it another way.
- An installed title is started by hand from the HOME Menu. For automatic tests use a `.3dsx`.

## Look after the console

- Everything under `/3ds/` and `/cias/` belongs to the person. Only change or remove files you put there. `rm` is permanent.
- When you're done, remove your test builds, logs and scripts with `devloop.py rm <card path>`, then check with `ping` that the receiver is up for the next user.
- Don't replace or delete `/3ds/devloop.3dsx`, `/3ds/devloop.key` or `/3ds/devloop.ids` unless asked. If the receiver breaks, nobody can repair it over Wi-Fi.
- Keep the pairing code and the console's address out of logs, commits and posts.

## What to leave to the person

A log can't tell you how the controls feel, whether the sound is right, or whether the 3D is comfortable. Ask, and send them a build when the numbers are good. In your report, keep apart what you measured on the console, what you only saw in the emulator, and what is untested.
