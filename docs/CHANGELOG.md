# Changelog

## 0.16 - 2026-12-27

Faults reported while playing:

- Edges round the picture above 60 pictures per second. Fog and walls were cut exactly at the edge of the view, and the cut came into
  sight in the pictures in between. It is now made further outside, and sheets of fog keep still between two pictures.
- Flicker of the loading screen above 60 pictures per second. Pictures that came too fast were thrown away, and with them a background
  that the game paints only once. They are drawn now even when there is no time to show them.
- In views wider than 4:3, the green rectangle that presents an enemy, the frame and outline round a target, and other marks lay beside
  what they mark. They are where they belong; only the panels in the corners move to the sides. Texts and the pause menu stay together.

New:

- Free camera (SETTINGS, CAMERA; off by default): right stick or mouse. Forward is away from the camera; walls are respected.
- The buttons shown in the game are those of an Xbox controller, or the player's own keys and mouse buttons, and change at once with what
  is being used. PlayStation controllers keep the original ones.
- The launcher has a STOP button while the game runs. The game finishes a save on its way to the disk before it closes.
## 0.15 - 2026-12-27

Closer to the console:

- Sound: the chip's own curve between samples, its whole-number decoding, its steps of pitch, its number of voices, and mono as the
  original module mixes it. The treble is a little softer than before, as on the console.
- Points and lines are drawn.
- New setting, Television softness: each line mixed with the next, as the console does. Off by default.
- Corrected documentation: the game does not use reverb, so none was missing; rounding of numbers already followed the console.

## 0.14 - 2026-12-27

- Mouse aiming while R1 is held, buttons for the mouse, choice of the controller.
- The launcher makes its pictures by itself after the installation.
- Corrected: the settings called "Look" are for aiming; the original has no free camera.
- Corrected: both programs closed at once in a folder with accented letters.
- Icon, version and licences; `PKGame.exe`, `PK Launcher.exe` and the portable package.

## 0.12, 0.13 - 2026-12-27

- Added the launcher: first page with facts about the game, mods, saves, settings, installation from the disc image, and PLAY
  with its checks. English and Italian; mouse, keyboard and controller.
- Mods replace textures, sounds, music and disc files in the running game, with order, dependencies, conflicts and options.
- Several memory cards with names, progress, backups, restore, import and export. A save is never left half written.
- RetroAchievements in casual mode: login and list in the launcher, unlocks and notifications in the game, unsent unlocks kept.
- New settings: texture filter, screen, sound device, controller buttons, vibration.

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
- Every level can be finished, and the whole game runs from the menu to the credits and back in one go
  (`tests/playthrough_test.ps1`). Saves made on the way load again after a restart.
- The boss level ran at 30 pictures per second and now runs at 60: drawing has its own threads, vertex programs use four
  components at a time and compute flags only where they are read. Results were compared with the previous translation
  bit for bit over more than 13 million runs.
- Added alarms, the exit call and refused file writes to the services; the sound module has more memory.
- Wide view up to 32:15, internal resolution that follows the window or up to 8 times the console's, and as many
  pictures per second as the screen shows, with the game still running at its own speed.
- Fixed a fault of the drawing threads: on a busy computer some starts lost a setting and showed plain blocks instead
  of textures. `tests/repeat_test.ps1` watches for it.
- Points far beyond the right edge no longer come back in from the left as huge triangles, a limit of the console's
  16-bit positions.
- `boot_probe` can run in virtual time, play by itself and follow a script.