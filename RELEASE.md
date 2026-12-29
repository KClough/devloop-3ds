Send builds to a 3DS over Wi-Fi, run them and get their logs back. Setup is in the [README](https://github.com/KClough/devloop-3ds#set-up).

- `devloop.3dsx`: the receiver, goes to `/3ds/` on the SD card
- `devloop.py`: the script for your computer
- `devloop_return.h`: for your test builds
- `devloop_watchdog.h`: for your test builds, restarts the 3DS after a freeze or a crash
- `loopcheck.3dsx`: a small program to check that the loop works
- `crashtest.3dsx`: crashes on purpose, to check `devloop_watchdog.h`. The 3DS then restarts by itself

Tested on a New 3DS with Luma3DS, from a Mac: pairing, transfers, the full `play` loop, and `install` over an installed title (the same build again). Not tested: an original 3DS or 2DS, and using it from Windows or Linux beyond the automatic script tests.

A first `install` of a title has only been tested in the emulator.

Please report problems as [issues](https://github.com/KClough/devloop-3ds/issues).
