# Changelog

## 2026-12-26

- Verified and extracted the disc; identified SLUS-20478 v1.00 and the CPA engine.
- Added the static recompiler and a native runtime: threads, semaphores, timing, disc reading.
- The original start-up code runs natively up to memory card initialisation.
- Added arithmetic tests.
- Added the native memory card and controller services, with tests that run the game's own libraries against them.
- Start-up now completes save system set-up and stops at the start of sound initialisation.
