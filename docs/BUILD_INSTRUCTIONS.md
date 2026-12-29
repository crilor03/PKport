# Build instructions

All tools are portable and live in the folder `tools` of the project, wherever that is. Python 3 is the only system tool used. The source
contains nothing of the game: the steps below take what they need from your own disc image.

| Tool | Version | SHA-256 of the download |
|---|---|---|
| MinGit | 2.56.1.2 | `e9a9cad9be796c049d2bf709aadb728d85615011675b8e0c67548bda66f30d28` |
| CMake | 4.5.2 | `146cb18047db605762c0ac1297fc52236d6d03ac0b866a40bbd680534d96d01d` |
| Ninja | 1.13.2 | `07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65` |
| llvm-mingw | 20261215 ucrt x86_64 | `3a8a99a53ba23f48e8f9c41214e3170a97aeb1b0b7d9dd2eb4e2c514669a2797` |
| MAME (for `chdman`) | 0.289 | `a1aa7912168c9d1b05e611906bc21b8b9be3935822aead36d12a1da363150b7d` |

Run these from the project's folder, with your disc image in it. The first two are needed once; the first can also be done from the launcher.

```powershell
tools\mame\chdman.exe extractcd -i "your disc.chd" -o assets\extracted\disc\game.cue -ob assets\extracted\disc\game.bin
```

```powershell
python -I tools\scripts\extract_disc.py assets\extracted\disc\game.bin assets\extracted\files assets\extracted\manifest.json
```

Translate and build (create `assets\extracted\analysis` first if it is missing):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\scripts\build.ps1 -Translate
```

The vertex programs must be captured once from the running game. Create `temp\vu` and `assets\extracted\programs`, set
`PK_DUMP_PROGRAMS=temp/vu`, run `boot_probe` for the maps `MAP1`, `WLD1LV1` and `WLD3LV3`, copy the files from
`temp\vu` to `assets\extracted\programs` and translate again. The program names any that are missing.

Play:

```powershell
build\dev\pk_launcher_dev.exe
```

Run every test, about eight minutes (the continuous playthrough is the long part):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests\run_all.ps1
```

Extra tests, not part of the run: `tests\soak_test.ps1` (random player in every level) and `tests\speed_test.ps1` (speed in a real window; close other games).

Make `PKGame.exe`, `PK Launcher.exe` and the portable package in `dist`. It refuses without a passed test run newer than the sources, and when a file of the disc is found inside:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\scripts\package.ps1
```

Then `tests\package_test.ps1` tries the package as a new player would, and `tools\scripts\github_zips.ps1` makes the two files for a
release on GitHub from it and from the last commit.

`boot_probe <executable> <disc> <card folder> [seconds] [buttons] [map]` runs without a window. Environment variables:
`PK_SHOTS` (picture numbers to save), `PK_SHOT_DIR`, `PK_WAV` (raw 48 kHz sound), `PK_VIDEOS`, `PK_SPEED`, `PK_TRACE`
(draw list of one picture) and `PK_PROFILE` (from,to in seconds). `PK_SPEED=0` is virtual time: as fast as possible and
repeatable. `bot:<number>` in place of the buttons is an automatic player. `PK_DUMP_RAM` saves the game memory,
`PK_ASPECT`, `PK_SCALE` and `PK_BETWEEN` try the picture options, `PK_WATCH` lists the code that uses an address, `PK_STICK` holds the sticks and prints the camera, `PK_FILTER` picks the texture filter, `PK_MODS` names a folder with mods and config, `PK_DUMP` copies textures and sounds, `PK_POKE` and `PK_GO` change a value or move the hero, `PK_TOUR` follows a script such as `tests/playthrough.txt`.
`PK_END` ends the run after a picture, `PK_CAMERA` and `PK_CAMERA_FROM` use the free camera, `PK_WHERE` and `PK_HUD` print where the hero
is and when scenes run, `PK_NOTES` prints changes of the game's progress in memory, `PK_JUDGE` judges achievements in a folder, `PK_MARKS`
prints where a target and buttons are, `PK_BUTTONS` (1 Xbox, 2 keyboard, 3 with the mouse) shows the player's buttons, `PK_WORDS` changes only the texts, `PK_CHECK` lists places where a picture moved back is not the one before, `PK_HURRY` runs scenes ahead.
`PK_DISTANCE` is the setting `view_distance`, `PK_COUNT` tells every 20 pictures how much of one texture is drawn, `PK_CAMERA_PATH` where the camera is, `PK_PUSH` adds short pushes of the right stick or of buttons to `PK_STICK`,
`PK_TARGET` prints who is aimed at, `PK_POSES` prints movements left out in scenes, `PK_AS_WRITTEN` leaves none out.

The programs' icon is made from `assets\processed\launcher\medal.png` when that is there (`tools\scripts\make_icon.ps1`), into `build\pk.ico`.

rcheevos 12.5.0 (MIT licence) goes in `third_party\rcheevos`: tag `v12.5.0` of
`https://github.com/RetroAchievements/rcheevos`, commit `1433173220a7eaede6a9ed7a18e94117be1821e0`.

SDL 3.4.22 (`SDL3-devel-3.4.22-mingw.zip`, SHA-256 `18ae5d4d6fd5ee3d2f1b1333d317f849a3e0ac4dc1c607e2d8adc20a652ad24f`,
zlib licence) goes in `third_party\sdl3`.
`build\generated` is derived from the game's program: never commit it. So is `PKGame.exe`, which is built from it.
