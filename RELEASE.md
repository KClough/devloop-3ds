Send builds to a 3DS over Wi-Fi, run them and get their logs back. Setup is in the [README](https://github.com/KClough/devloop-3ds#set-up).

- `devloop.3dsx`: the receiver, goes to `/3ds/` on the SD card
- `devloop.py`: the script for your computer
- `devloop_return.h`: for your test builds
- `loopcheck.3dsx`: a small program to check that the loop works

Tested on a New 3DS with Luma3DS, from a Mac: pairing, transfers and the full `play` loop. Not tested: an original 3DS or 2DS, and using it from Windows or Linux beyond the automatic script tests.

`install` was used on the console in an earlier version of the receiver. In this one it has only run in the emulator, for a first install. Installing over an existing version doesn't work in the emulator, so that part is untested here.

Please report problems as [issues](https://github.com/KClough/devloop-3ds/issues).
