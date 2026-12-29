# Changelog

## 1.0.0 - 2026-12-29

- The first version made to be published. The game is the same as 0.22.
- The programs of the package have an icon drawn for this project; those built at home still wear the medallion of the player's own disc.

## 0.22 - 2026-12-29

- Render distance: coins and other things are now also *seen* farther away, not only kept moving. The game leaves out a coin 30 units from the
  camera; one kept moving at that edge swells and shrinks, and so went in and out of view. The nearest far ones get glow, trail and shadow,
  as long as there is room: the engine has 500 places for effects and ten for shadows, and shots need them too.
- Free camera: after a target or first person (R1) is let go, the view goes on from where it is and moves behind the hero, without a jump. The
  camera also goes to a target more softly.
- Launcher: NEW SAVE instead of NEW CARD, and `save slot` with its name at the bottom; the other texts about cards speak of saves too.

## 0.21 - 2026-12-28

- The larger, sharper panels, numbers, letters and menus of 0.20 are gone, with their setting. The game's signs look as before.
- Launcher: the letters of PLAY and STOP are drawn as outlines and stay sharp at any size.

## 0.20 - 2026-12-28

- The black outline of the characters goes all the way round, as on the console. The game makes it by copying the character's shape onto
  the picture four times, a third of a pixel off to each side, and each copy starts from the one before. The port drew the four at once,
  so only one counted and one side stayed without a line; copies also lay half a pixel off. At higher resolutions the line keeps the
  thickness of the console's.
- SETTINGS, GRAPHICS, Render distance: coins and other things keep moving when they are far away. The console stops them 20 to 50 units
  from the camera. New games use four times that; there is also `no limit`. Enemies keep the console's distance, so that fights stay as
  they were made. The scenery never had a limit.
- SETTINGS, GRAPHICS, Sharper signs and text: panels, numbers, letters and menus are drawn four times as large with clean edges. On by
  default.
- With keyboard and mouse, a swipe to the left or right while a target is held picks the next one, once for each swipe. Before, a long
  swipe changed twice, which with two enemies led back to the first.
- L2 is `next target`. The game's own list of buttons says so, but none of its scripts used it.
- Settings for keyboard and controller show what each button does. L1, L3, R3 and Select are gone from the pages: nothing in the game asks
  for them. Triangle is `back, cancel`: it also leaves REX and closes messages.
- The first enemy of the game stood up for a quarter of a second in the middle of his entrance and aimed again. The scene asks for the
  movement although he aims already; it is left out there.
- The menu showed the right stick for `select`, a fault of 0.19; it is the left one.
- Free camera: its description says that the game may break.

## 0.19 - 2026-12-28

- The lesson about targets, in the first level, showed the left stick for changing target. The game draws two sticks there, told apart
  only by colour: the blue one is the right stick, the grey one is the left stick at rest. The port had them the wrong way round. It now
  shows the player's own button and the right stick (or the mouse, or I J K L) alone. The left stick is shown where it is meant: driving REX.
- The helper's texts name "R2 button", "right analog stick" and "Start button" in words, in all five languages. With a keyboard, a mouse or
  an Xbox controller, the player's own button stands there instead. With a PlayStation controller the words are as they were.
- The great scenes made of the game's own figures, such as Zondag's and Zoster's, could not be skipped: they bring their own camera, by
  which the port recognised scenes. They can be now, and so can the helper's lessons while a large button is shown.
- The sign "Hold to skip", with its ring, appears by itself at the start of every scene and film, not only after a button was pressed.
- The first two films, when the game starts, end with one press: A or X on the controller, Space, Esc or the left mouse button.
- Launcher: ACHIEVEMENTS in words beside its trophy, a floppy disk beside SAVES.
- Launcher, SETTINGS, GENERAL: ERASE ALL locks every achievement again, after a question.

## 0.18 - 2026-12-28

- The launcher shows the 35 achievements of RetroAchievements without an account: names, points and pictures come from the site's page
  about the game, saved by the player in `reference\achievements`. Pictures are grey while an achievement is locked and in colour
  once it is unlocked; the launcher fetches both from the site once and keeps them.
- They are judged on this computer by rules of this project, since the page does not contain the site's own. Those unlocks stay here.
  Without the page, the list of 33 from 0.17 is shown as before.

## 0.17 - 2026-12-28

Faults reported while playing:

- PK's hands and head came off the body for a moment, for two reasons. Everything stiff that moves (hands, heads, weapons, platforms) was
  drawn one step late: the game refreshes its place right after starting the drawing, and the console reads it a moment later, but the
  port read it at once. Bodies, which bend, were on time. This was so since the first version and is now as on the console. And above 60
  pictures per second the stiff pieces travelled by themselves between two pictures, up to 116 pixels off; they now go with their body.
  The beret that lifts off the head in a fall is the original animation: the console's own recording on the disc (`DEMO.PSS`) shows it.
- With the free camera, the green figure of an enemy could stand far outside its scene. The game measures its place from the camera
  at the very start of the scene, when the free camera was still letting go. Scenes now get the camera at once. Short scenes in which
  an enemy arrives are shown too: before, the free camera kept them out of sight.
- In views wider than 4:3, the figure and its number ("ID 1329") are in the middle of the green sheet.
- While a target is held (R2), the camera and the right stick belong to the game, so the target can be changed; then the free camera
  comes back. With the mouse, a flick to the side changes target.
- The hint for changing target shows the right stick.
- Official achievements could not have unlocked: everything the game loads lay 0x410 bytes lower in memory than on the console, because
  a buffer of the C library was missing, and the disc's number was not where the site's conditions look for it. Both are as on the
  console now.

New:

- Holding the button skips a scene, its texts or a film: A on an Xbox controller, X on a PlayStation one, Space (or the key chosen for
  jumping) on the keyboard. A ring fills for 0.9 seconds; a short press does nothing. A skipped scene runs to its end out of sight,
  12 times as fast, so that everything it sets in motion happens.
- Achievements without an account: the launcher has a list of 33 that are judged and kept on this computer, for as long as nobody
  connects. After connecting once, the site's list and pictures are shown and stay, also without a connection or account.
- Settings name actions of the game (jump, fire, lock on a target) instead of buttons of the PlayStation, for mouse, keyboard and
  controller. "Buttons shown in the game" is in DISPLAY.
- The programs' icon is the PK medallion, made from the player's own disc.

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