# PK: Out of the Shadows - native PC port (in development)

**Playable in a development build, not finished.** The original game code is translated to native x64. Menus, saves,
videos, sound, keyboard, controllers and all 15 maps run in a window, in widescreen and at the refresh rate of the screen. Automatic tests reach
every ending up to the credits; nobody has played it by hand from start to end yet, and there is no launcher.

Start it with `build\dev\pk_game_dev.exe` after following `BUILD_INSTRUCTIONS.md`.

| Action | Key | | Action | Key |
|---|---|---|---|---|
| Move | W A S D | | Cross (jump, confirm) | Space |
| Camera | I J K L | | Square (attack) | F |
| Menus, directional buttons | Arrows | | Circle | E |
| Start | Enter | | Triangle (back) | Q |
| Select | Tab | | L1, R1, L2, R2 | 1, Left Shift, 2, 3 |
| Full screen | F11 or Alt+Enter | | L3, R3 | Z, X |

Settings are in `config\game.ini`, created at the first start:

| Entry | Values |
|---|---|
| `aspect_ratio` | `auto` (follows the window), `4:3`, `16:9`, `16:10`, up to `32:15` |
| `render_scale` | `auto` (matches the window) or 0.5 to 8 times 640x448; more than the window needs smooths edges |
| `frame_rate` | `auto` (the screen's), `60` (as on the console, least delay), `120`, `144`... |
| `vsync` | `1` or `0` |
| `window_width`, `window_height`, `fullscreen` | Window size, or `fullscreen = 1` |
| `videos`, `volume_...`, `stick_dead_zone`, `key_...` | Videos, sound, controls |

You need your own disc dump (SLUS-20478). No game data is included, and none may be committed or distributed.
