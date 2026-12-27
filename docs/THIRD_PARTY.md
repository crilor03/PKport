# Other people's work

| Part | Version | Licence | Used for | In the package |
|---|---|---|---|---|
| SDL | 3.4.22 | zlib | Window, input, sound output | `SDL3.dll` |
| rcheevos | 12.5.0 | MIT | RetroAchievements | inside both programs |
| chdman, from MAME | 0.289 | GPL-2.0-or-later (MAME as a whole; most files BSD-3-Clause) | Reading the player's CHD. A separate program, unchanged | `tools\mame\chdman.exe` |
| mingw-w64, LLVM libc++ | llvm-mingw 20261215 | MIT-like; Apache-2.0 with LLVM exception | Runtime libraries | inside both programs |

The texts are in `licenses`. The source of chdman is at <https://github.com/mamedev/mame>, tag `mame0289`.

Only used while developing: CMake, Ninja, Git, Python. Raymap was read as documentation of file formats; none of its code is here.

PK: Out of the Shadows belongs to its owners (Disney, Ubisoft). This project is not connected with them, with Sony or with
RetroAchievements.
