# Final validation, 2026-12-28, version 0.20

"Automatic" means a test in `tests` that can be repeated. "By hand" means that only a person can settle it.

| Requirement | Result | How it was checked |
|---|---|---|
| **Native game** | | |
| The native program works, without an emulator | Yes | `run_all.ps1`; the program contains translated code, no interpreter |
| Original data is loaded correctly | Yes | All 15 maps, 5 films, pictures compared (`levels`, `video`, `picture`) |
| Core gameplay works | Automatic only | Walking, aiming, attack seen in pictures; a random player for 40 seconds at top speed in each of the 13 levels without a fault (`soak_test.ps1`) |
| Progression works | Automatic only | One continuous game from the menu to the credits. **The hero is carried to each exit and fights are marked as won**; everything after that is the original game |
| **A person plays the story from start to end** | **Open, by hand** | Paths, puzzles and whole fights have not been played |
| Save and load | Yes | `card_and_pad`, `playthrough`, `pc_side` |
| Keyboard | Yes | Key messages to the real window |
| Mouse | Arithmetic and speeds only | `mouse_test`; turning speeds measured in the game. **Open, by hand**: the feel in the window |
| Controller | Layout and service only | **Open, by hand**: a physical controller |
| Sound | Measured, not listened to | Decoding and interpolation checked by numbers (`guest_math_test`); level compared with 0.14. **Open, by hand** |
| Free camera | Automatic only | Turning, forward at six angles, walls, a random player in all 13 levels (`camera_test.ps1`). **Open, by hand**: the feel, and a level played through with it |
| Buttons shown in the game | Yes | In the real window: they change within five pictures (`window_test.ps1`). **Open, by hand**: with a physical controller |
| Changing target | Yes | The right stick and L2 in a level with several enemies (`scene_test.ps1`); swipes of the mouse in the real window become one push each (`window_test.ps1`, `mouse_test`). **Open, by hand**: the feel of a swipe in a fight |
| Outlines | Yes | Pixels of a test shape (`drawing_test`); PK from eight angles, compared with play recorded from the console (`DEMO.PSS`) |
| Render distance | Yes | The engine's own mark on a far coin and a far enemy (`scene_test.ps1`) |
| Sharper signs | Yes | Panel, menu and texts looked at; a test shape (`drawing_test`) |
| Hands and heads stay on their bodies | Yes | Compared with play recorded from the console (`DEMO.PSS` on the disc): the hand stays on the sleeve in every picture of a jump. In between, pictures of the worst moments before and after (`scene_test.ps1`) |
| Enemy's figure and number in wide views | One enemy | The Coolflame of the first level, in four shapes of the picture and with the free camera at three angles. Other enemies use the same scene but were not reached |
| Skipping scenes and films | Yes | In the real window: the entrance of Zondag with its sign and ring; the first two films with one press of the controller, Esc, Space, the left button (`window_test.ps1`). Without a window: ends of levels, the ends of Zoster and Zondag, a short press skips nothing (`scene_test.ps1`). All scenes met in one continuous game and by automatic players were recognised, and holding a target or looking around is not taken for one. |
| Buttons in the lessons and texts | Yes | The lesson about targets as a player meets it, with the pictures for an Xbox controller, a keyboard and the mouse; the left stick for REX with the hint of another place (`scene_test.ps1`). Looked at in all five languages |
| Loading screen, edges, marks round enemies | Yes | `drawing_fast`, `window_test.ps1`, `camera_test.ps1`; each fault was reproduced first |
| Points, lines, the console's mixing of lines | Yes | Pixels of a test picture (`drawing_test`) |
| Speed | Yes | 1920x1080: 59.9 steps per second always; 60, 90, 142 and 144 pictures per second as set (`speed_test.ps1`). With another game running beside it, 144 dropped at times to about 70 to 120; the game's own speed did not change |
| **Launcher** | | |
| Navigation, layout of the sketch, all pages, erasing achievements | Yes | About 250 scripted steps, pictures looked at (`launcher_test.ps1`) |
| STOP closes the game cleanly | Yes | `launcher_test.ps1`. The way out for a game that does not answer was not provoked |
| PLAY checks and starts the game | Yes | Also with a missing program, a program that ends at once, a missing installation |
| Settings reach the game | Yes | Window, sound device, card, mod, limit of pictures, texture filter |
| Mods | Yes | Textures, sounds, music, a level file, in the running game (`mods_test.ps1`) |
| Saves | Yes | `core_test`, launcher |
| File dialogs, dropping files on the window | **Open, by hand** | The tests hand the file over directly |
| **Achievements** | | |
| This computer's list unlocks at the right moment | Yes | The 11 levels and both bosses at their end, in one continuous game (`playthrough`); first meeting, weapon, saved game seen in play. Abilities, outfit and reinforcements: their places in memory come from public notes and were set by the tests, not earned in play |
| The 35 of RetroAchievements, judged here | Yes, by this project's rules | Levels, bosses, scientists in one continuous game; the three with a condition also where they must stay locked: a station used, health lost (`scene_test.ps1`). Whether each agrees with the site's own condition in every case cannot be seen from its page |
| The disc is identified | Yes | The real site knows it |
| Conditions are judged on the game's memory, cards appear, casual only | Yes, with a pretend server | `ra_test.ps1` |
| **The official set is retrieved; a first real unlock** | **Open, by hand** | Needs the login of the player |
| **Project** | | |
| The CHD is untouched | Yes | SHA-256 `DCE24A3C...D051B2`, the same as on the first day |
| The package works on its own | Yes | Unpacked in a new folder with a space and an accent in its name: installation from the disc image, pictures, PLAY up to the game's menu (`package_test.ps1`) |
| No data of the game in the package, except the medallion as icon | Yes | `package.ps1` and `package_test.ps1`. `PKGame.exe` is derived from the game's program and must not be distributed |

## Why this is a release candidate

The brief asks for a final program only when the game is finished and checked. Nothing known is broken or missing, but the open lines
above cannot be settled by a machine. So the program is called 0.20, not 1.0. It becomes 1.0 when the story has been played through and a
real achievement has been unlocked.
