# PK: Out of the Shadows - native PC port

Unofficial, for personal use. The game's original program is translated ahead of time into a native 64-bit Windows program,
with a Direct3D 11 renderer, its own sound, and a launcher. No emulator is used.

**State: release candidate 0.16.** Everything is built and passes the automatic tests, but two things still need a person:
playing the story from start to end, and a first real achievement with a real account. See `VALIDATION.md`.

## Start

1. Start `PK Launcher.exe`.
2. The first time, choose your own disc image (CHD) of the American version, SLUS-20478. It is checked and copied; the image is only read.
   About a minute later the launcher has also made its pictures from it.
3. Press PLAY.

Windows 10 or 11, 64 bit; a graphics card with Direct3D 11; a processor with SSE4.1; about 1.5 GB of free space.

## Controls

| Action | Key | | Action | Key |
|---|---|---|---|---|
| Move | W A S D | | Cross (jump, confirm) | Space |
| Aim, while R1 is held | Mouse, or I J K L | | Square (attack) | F, left mouse button |
| Menus, directional buttons | Arrows | | Circle | E, wheel button |
| Start | Enter | | Triangle (back) | Q |
| Select | Tab | | R1 (aim in first person) | Left Shift, right mouse button |
| Full screen | F11 or Alt+Enter | | L1, L2, R2 | 1, 2, 3 |
| Free the mouse | Esc | | L3, R3 | Z, X |

Click once in the game's window to use the mouse. As on the console, the camera follows the hero by itself and can be turned only while
aiming. With **SETTINGS, CAMERA, Free camera** the right stick or the mouse turns it at any time; hold R2 to bring it behind the hero.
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
| `tv_softness` | `1` mixes each line with the next, as the console does for televisions |
| `camera`, `camera_speed`, `camera_invert` | `original` or `free`; speed and direction of the stick |
| `button_prompts` | `auto`, `xbox`, `keyboard` or `console` |
| `videos`, `volume_...`, `stick_dead_zone`, `rumble`, `mouse...`, `key_...`, `pad_...` | Videos, sound, controls |
| `achievements` | `1` connects while playing, after a login in the launcher |
| `save_card`, `dump_assets`, `language` | Card in use, copies for making mods, language of the launcher |

## Known differences from the console

- The free camera is an addition. Scenes and first person (R1) are left to the game. The levels were built for their own camera, so from
  some angles something unfinished may be seen. The words "PRESS START" on the title are a picture and stay as they are.
- The console mixes each line of the picture with the next one, against the flicker of televisions. Here the picture is clear;
  SETTINGS, GRAPHICS, Television softness brings the console's look back.
- Wider views, higher resolution and more than 60 pictures per second are additions. With `4:3`, `render_scale = 1`,
  `frame_rate = 60` and `tv_softness = 1` the picture is made as on the console.
- Beyond 32:15 the picture gets bars: the engine leaves objects out further to the sides.

Reverb is not a difference, although earlier versions of this page said so: the game never asks the console for it.

More: `MODDING_GUIDE.md`, `SAVE_SYSTEM.md`, `RETROACHIEVEMENTS.md`, `THIRD_PARTY.md`; for developers `BUILD_INSTRUCTIONS.md`.

You need your own disc. No data of the game is included. `PKGame.exe` is derived from the game's program: do not distribute it.
