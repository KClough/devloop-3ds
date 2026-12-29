# Dev Loop

Test your 3DS homebrew on the real console without touching it. Dev Loop sends a build over Wi-Fi, starts it, waits for it to finish and brings back its log.

It has two parts: a receiver that runs on the 3DS, and `devloop.py` on your computer. The script needs Python 3.8 or newer and nothing else.

```console
$ ./devloop.py play build/game-test.3dsx /3ds/game-test.3dsx \
      --put script.txt=/3ds/game/test.txt --get /3ds/game/log.txt=log.txt
sent /3ds/game-test.3dsx: 3284144 bytes, 903 KB/s
sent /3ds/game/test.txt: 241 bytes, 1 KB/s
started /3ds/game-test.3dsx
back after 97 s
fetched log.txt
```

It suits anything that can test itself: play a scripted input, measure frame times, write a log, exit. A script or a coding agent can then change the code and go again.

If you only want to send a `.3dsx` and start it, devkitPro's `3dslink` already does that. Dev Loop adds the way back: files in both directions, knowing when the program has ended, and being ready for the next build.

## Set up

You need a 3DS with [Luma3DS](https://github.com/LumaTeam/Luma3DS) and the Homebrew Launcher, on the same network as your computer.

1. Download `devloop.3dsx` and `devloop.py` from the [releases](https://github.com/KClough/devloop-3ds/releases).
2. Copy `devloop.3dsx` to `/3ds/` on the SD card. It has to be exactly `/3ds/devloop.3dsx`, because that's what test builds return to.
3. Start Dev Loop from the Homebrew Launcher. On the first start it makes a pairing code and shows it with the console's address.
4. On your computer: `./devloop.py pair <address> <code>`

On Windows, type `python devloop.py` instead of `./devloop.py`. To check the whole loop, get `loopcheck.3dsx` from the same release and run:

```bash
./devloop.py play loopcheck.3dsx /3ds/loopcheck.3dsx --get /3ds/loopcheck.txt=loopcheck.txt
```

## Prepare a test build

Include [`devloop_return.h`](devloop_return.h) and call `devloop_return()` once at the start of `main`. When the program exits, the 3DS goes back to Dev Loop instead of the Homebrew Launcher.

```c
#ifdef DEVLOOP
#include "devloop_return.h"
#endif

int main(void) {
#ifdef DEVLOOP
    devloop_return();
#endif
```

The build also has to:

- **exit by itself.** If it freezes or crashes, `play` gives up after `--wait` seconds and you restart Dev Loop by hand. The watchdog below can do the restart.
- **keep its log in memory** and write it at the end. Writing to the SD card while you measure changes the result.
- **write a fresh log each time**, or you may fetch the one from an earlier run.

Leave the call out of the builds you release. [`examples/loopcheck.c`](examples/loopcheck.c) is a complete example.

### Restart after a freeze or a crash

[`devloop_watchdog.h`](devloop_watchdog.h) restarts the 3DS when a test build stops drawing frames or crashes, so you don't have to hold the power button. Call `devloop_watchdog("mygame", 60, save_log)` once at the start of `main`, from the main thread, and `devloop_alive()` in every frame. `save_log` is your own function that writes the log, or `NULL`.

- Set the limit, here 60 seconds, well above your longest loading time.
- Open Dev Loop again after the restart. `play` then fetches the log, says `FROZE` or `CRASHED` and exits with 1. If it had already given up, the next `play` refuses until you have dealt with the note in `/3ds/devloop.froze`.
- A crash note looks like `mygame: data abort in thread main, pc 00101234, lr …, sp …, address 00000010, status …`. `arm-none-eabi-addr2line -fe mygame.elf 00101234` turns the pc into a source line; use the `.elf` of the same build.
- Crashes are caught in all threads of the program. For a name instead of a number in the note, call `devloop_thread("sound")` at the start of a thread.
- `save_log` has 5 seconds. If the crash was inside `malloc` or another lock that `save_log` needs, you get the note but no log.
- While the watchdog runs, Luma3DS's own crash screen doesn't appear and it writes no crash dump. You don't have to change any Luma3DS setting. Crashes before the `devloop_watchdog` call still go to Luma3DS.
- It can't help when the whole system has locked up or the 3DS's kernel has crashed. Then you still need the power button.

[`examples/crashtest.c`](examples/crashtest.c) crashes on purpose, in the ways listed at its top. On a New 3DS, a bad memory read (a data abort) was tested in the main thread and in a second thread: both left the right note and log, and after the second one the console was measured to restart by itself within 5 seconds. The other kinds of crash have only been acted out in Azahar, which never calls crash handlers.

## Commands

| | |
|---|---|
| `ping` | Is the receiver there? |
| `put <file> <card path>` | Send a file |
| `get <card path> <file>` | Fetch a file |
| `rm <card path>` | Delete a file from the card, for good |
| `run <card path>` | Start a `.3dsx` |
| `play <build> <card path> [--put file=card] [--get card=file] [--wait seconds]` | The whole loop. The `--put` files are removed afterwards, so a test script can't run in your normal game. It exits with 1 if anything failed or a `--get` file is missing. |
| `allow <first> <last>` | Which titles `install` may add or replace |
| `install <build.cia>` | Copy a CIA to `/cias/` and install it, without FBI |

### Installing CIAs

`install` replaces the installed version of a title without asking on the console. So it only accepts applications whose unique ID is in a range you set, and none until you do. The unique ID is the `UniqueId` in your `.rsf` file:

```bash
./devloop.py allow F7E00 F7EFF
```

Choose a range that only your own programs use: anything installed inside it can be replaced. You start an installed title from the HOME Menu yourself. `run` and `play` are for `.3dsx` files.

## For coding agents

[`skills/devloop-3ds`](skills/devloop-3ds/SKILL.md) is a skill for Claude Code. It covers how to make a build that tests itself, get results you can trust, and look after someone else's console. To install it for all your projects:

```bash
mkdir -p ~/.claude/skills && cp -R skills/devloop-3ds ~/.claude/skills/
```

It's plain Markdown, so other agents can read it too.

## Security

Use it on a network you trust, and close it when you're done.

- Every request needs the pairing code, but nothing is encrypted. Someone who can listen in on your network could read the code.
- The receiver only touches `/3ds/` and `/cias/`. Whoever has the code can still start any program in `/3ds/`, and homebrew can do anything to the console.
- To get a new code, delete `/3ds/devloop.key`, start Dev Loop and pair again. Y shows the current one.

## Build

GitHub Actions builds every push. A push to `main` that changes a released file also publishes a release, with the last number of the version one higher. For a bigger step, push the tag yourself *before* you push `main`, for example `v0.2.0`. To build it yourself with devkitPro's `3ds-dev`, run `make`. Without devkitPro:

```bash
docker run --rm -v "$PWD":/src -w /src devkitpro/devkitarm:20260610 make
```

`python3 -m unittest discover tests` tests `devloop.py` against a simulated receiver. An emulator can test pairing and file transfers, but not `run` or `play`: Azahar has no homebrew loader.

The network protocol is in [PROTOCOL.md](PROTOCOL.md), if you'd rather write your own client.

## License

[MIT](LICENSE)
