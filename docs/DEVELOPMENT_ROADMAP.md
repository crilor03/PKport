# Development roadmap

| # | Milestone | Done when | State |
|---|---|---|---|
| 1 | Environment and disc extraction | Files extracted, CHD hash unchanged | Done |
| 2 | Technical analysis | Report written, approach demonstrated | Done |
| 3 | Boot natively to engine start | CPA initialisation text appears | Done |
| 4 | Memory card and pad services | Start-up passes memory card setup; both original libraries pass `service_test` | Done |
| 5 | Sound protocol, silent at first | Start-up passes sound setup, opens the pad and reaches level loading | Done, silent |
| 6 | Levels load natively | `FIX`, the menu map and a playable level load through original code | Done: all 15 maps |
| 7 | Native renderer: 2D | A real menu screen is visible | Done |
| 8 | Native renderer: 3D | A level is drawn correctly | Done |
| 9 | Input, audio playback, video | First level playable with sound | Done; a physical controller and the sound by ear are still to be checked by the user |
| 10 | Full playthrough | Every level can be finished | Done in automatic tests: every ending, the boss, the final video and the credits run in one continuous game. Not yet played by a person from start to end |
| 11 | PC options | Resolution, widescreen, high refresh rate | Done, set in `config/game.ini` |
| 12 | Launcher, mods, saves | Every section connected to the engine | Done in a development build. Still to do by a person: a controller in the launcher, the look and the sound by ear |
| 13 | RetroAchievements (Casual only) | Official set unlocks in real play | Built and tested against a pretend server; the site knows the disc. **Still open: a login with a real account and a first real unlock** |
| 14 | Final validation | Section 8 of the brief passes; then `PK Launcher.exe` | Release candidate in `dist` (0.14, then 0.15 closer to the console, 0.16 with the first faults found by playing, free camera, buttons, STOP; 0.17 with the next ones, skipping, achievements without an account; 0.18 with the site's 35 and their pictures; 0.19 with the right stick in the lessons, all scenes skippable, erasing achievements; 0.20 with whole outlines, distant movement, one target per swipe; 0.21 without 0.20's enlarged signs; 0.22 with things seen farther away and a camera that does not jump; 1.0.0 to be published); see `VALIDATION.md` |

What milestone 10 proves and what it does not: `tests/playthrough.txt` carries the hero to each exit and marks fights as
won. The paths between start and exit were exercised only by a random automatic player, which does not get far. Puzzles,
platforms and complete fights still need a person.
The launcher follows the sketch in `reference/layout_PK.png`. 
