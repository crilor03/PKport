# PK: Out of the Shadows - native PC port (in development)

**Playable in a development build, not finished.** The original game code is translated to native x64. Menus, saves,
videos, sound, keyboard, controllers and all 15 maps run in a window at 60 pictures per second. Automatic tests reach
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

Keys, volumes, window size and rendering scale are in `config\game.ini`, created at the first start.

You need your own disc dump (SLUS-20478). No game data is included, and none may be committed or distributed.
