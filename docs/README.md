# PK: Out of the Shadows - native PC port

Unofficial. The game's original program is translated ahead of time into a native 64-bit Windows program,
with a Direct3D 11 renderer, its own sound, and a launcher. No emulator is used.

**Version 1.0.0.** Everything is built and passes the automatic tests, but two things have not been tried by a person yet:
playing the story from start to end, and a first unlock on the RetroAchievements site with a real account. See `VALIDATION.md`.

## Start

1. Download `PK-Port-1.0.0.zip` from the releases, unpack it, and start `PK Launcher.exe`.
2. The first time, choose your own disc image (CHD) of the American version, SLUS-20478. It is checked and copied; the image is only read.
   About a minute later the launcher has also made its pictures from it.
3. Press PLAY.

Windows 10 or 11, 64 bit; a graphics card with Direct3D 11; a processor with SSE4.1; about 1.5 GB of free space.

## Controls

| Action | Key | | Action | Key |
|---|---|---|---|---|
| Move | W A S D | | Jump, confirm (Cross) | Space |
| Camera, next target | Mouse, or I J K L | | Fire, action (Square) | F, left mouse button |
| Menus, directional buttons | Arrows | | Lock on a target (R2, held) | 3 |
| Pause, start | Enter | | Look around (R1, held) | Left Shift, right mouse button |
| Next target (L2) | 2 | | Change outfit (Circle) | E, wheel button |
| Full screen | F11 or Alt+Enter | | Back, cancel (Triangle) | Q |
| Free the mouse | Esc | | **Skip a scene, text or film** | Hold Space until the ring is full |

Click once in the game's window to use the mouse. As on the console, the camera follows the hero by itself and can be turned only while
looking around. With **SETTINGS, CAMERA, Free camera** the right stick or the mouse turns it at any time. While you lock on a target
the game has the camera, and the stick, a swipe of the mouse to the left or right, or L2 changes target; then the free camera comes back.
L1, L3, R3 and Select do nothing in this game.
On a controller, hold A (X on PlayStation controllers) to skip. The first two films, when the game starts, end with one press of that
button, Space, Esc or the left mouse button.
The game shows the buttons of what you are using and changes them at once. To end the game, press STOP in the launcher or Alt+F4.
Controllers work as they are; buttons, keys and mouse buttons can be changed in SETTINGS.

## Settings

The launcher changes these. They are kept in `config\game.ini`:

| Entry | Values |
|---|---|
| `aspect_ratio` | `auto` (follows the window), `4:3`, `16:9`, `16:10`, up to `32:15` |
| `render_scale` | `auto` (matches the window) or 0.5 to 8 times 640x448; more than the window needs smooths edges (anti-aliasing) |
| `frame_rate` | `auto` (the screen's), `60` (as on the console, least delay), `120`, `144`... `1000` |
| `vsync` | `1` or `0` |
| `window_width`, `window_height`, `fullscreen` | Window size, or `fullscreen = 1` (borderless) |
| `monitor`, `audio_device`, `controller` | Screen, sound output, controller |
| `texture_filter` | `original`, `sharp` or `pixel` |
| `view_distance` | How far away things are seen and keep moving, in times the console's distance; `0` is no limit |
| `tv_softness` | `1` mixes each line with the next, as the console does for televisions |
| `camera`, `camera_speed`, `camera_invert` | `original` or `free`; speed and direction of the stick |
| `button_prompts` | `auto`, `xbox`, `keyboard` or `console` |
| `videos`, `volume_...`, `stick_dead_zone`, `rumble`, `mouse...`, `key_...`, `pad_...` | Videos, sound, controls |
| `achievements` | `1`: they unlock while playing, on this computer; also on the site after a login in the launcher. ERASE ALL, on the same page of the launcher, locks them all again |
| `save_card`, `dump_assets`, `language` | Save in use, copies for making mods, language of the launcher |

## Known differences from the console

- Skipping scenes is an addition. A skipped scene runs to its end out of sight, so nothing it does is lost.
- The free camera is an addition. Scenes, targets and first person (R1) are left to the game. The levels were built for their own camera, so from
  some angles something unfinished may be seen. The words "PRESS START" on the title are a picture and stay as they are.
- The console mixes each line of the picture with the next one, against the flicker of televisions. Here the picture is clear;
  SETTINGS, GRAPHICS, Television softness brings the console's look back.
- Wider views, higher resolution, more than 60 pictures per second and distant movement are additions. With `4:3`,
  `render_scale = 1`, `frame_rate = 60`, `view_distance = 1` and `tv_softness = 1` the picture is made as on the console.
- Beyond 32:15 the picture gets bars: the engine leaves objects out further to the sides.

Reverb is not a difference, although earlier versions of this page said so: the game never asks the console for it.

More: `MODDING_GUIDE.md`, `SAVE_SYSTEM.md`, `RETROACHIEVEMENTS.md`, `THIRD_PARTY.md`; for developers `BUILD_INSTRUCTIONS.md`.

You need your own disc: no disc image, level, sound or film of the game is included, here or in the package, and of its pictures
only the PK logo, as icon of the programs in the package.
`PKGame.exe` is made by translating the game's own program and is derived from it. PK: Out of the Shadows belongs to its owners
(Disney, Ubisoft). This project is not connected with them, with Sony or with RetroAchievements.
