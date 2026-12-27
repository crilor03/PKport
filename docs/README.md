# PK: Out of the Shadows - native PC port

Unofficial, for personal use. The game's original program is translated ahead of time into a native 64-bit Windows program,
with a Direct3D 11 renderer, its own sound, and a launcher. No emulator is used.

**State: release candidate 0.14.** Everything is built and passes the automatic tests, but two things still need a person:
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

Click once in the game's window to use the mouse. As on the console, the camera follows the hero by itself; it can be turned only while aiming.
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
| `videos`, `volume_...`, `stick_dead_zone`, `rumble`, `mouse...`, `key_...`, `pad_...` | Videos, sound, controls |
| `achievements` | `1` connects while playing, after a login in the launcher |
| `save_card`, `dump_assets`, `language` | Card in use, copies for making mods, language of the launcher |

## Known differences from the console

- The reverb of the sound engine has no effect. Points and lines are not drawn (seen only once, at start-up).
- The original has no separate settings for shadows, effects or voices, so there are none here.
- Beyond 32:15 the picture gets bars: the engine leaves objects out further to the sides.

More: `MODDING_GUIDE.md`, `SAVE_SYSTEM.md`, `RETROACHIEVEMENTS.md`, `THIRD_PARTY.md`; for developers `BUILD_INSTRUCTIONS.md`.

You need your own disc. No data of the game is included. `PKGame.exe` is derived from the game's program: do not distribute it.
