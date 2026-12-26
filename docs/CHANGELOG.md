# Changelog

## 2026-12-26

- Verified and extracted the disc; identified SLUS-20478 v1.00 and the CPA engine.
- Added the static recompiler and a native runtime: threads, semaphores, timing, disc reading.
- The original start-up code runs natively up to memory card initialisation.
- Added arithmetic tests.
- Added the native memory card and controller services, with tests that run the game's own libraries against them.
- Added the silent sound service, timer 0, calls from modules into the game, and read-only file access.
- Videos are skipped until a decoder exists.
- Start-up now reaches the menu map: `FIX` and `MAP1` load and the menu reacts to the pad, without a picture.
- Added `tests/boot_test.ps1`.
- Added the vertex program translator, the Direct3D 11 renderer, sound mixing, the MPEG-2 video player and the game
  window with keyboard and controller. All 15 maps run. The game can be played from the menu.
- Loading waits less: the clock skips ahead while the disc is read in silence.
