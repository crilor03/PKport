# Development roadmap

| # | Milestone | Done when | State |
|---|---|---|---|
| 1 | Environment and disc extraction | Files extracted, CHD hash unchanged | Done |
| 2 | Technical analysis | Report written, approach demonstrated | Done |
| 3 | Boot natively to engine start | CPA initialisation text appears | Done |
| 4 | Memory card and pad services | Start-up passes memory card setup; both original libraries pass `service_test` | Done |
| 5 | Sound protocol, silent at first | Start-up passes sound setup, opens the pad and reaches level loading | Done, silent |
| 6 | Levels load natively | `FIX`, the menu map and a playable level load through original code | **Next**: `FIX` and `MAP1` (menu) load; a playable level is still to do |
| 7 | Native renderer: 2D | A real menu screen is visible | |
| 8 | Native renderer: 3D | A level is drawn correctly | |
| 9 | Input, audio playback, video | First level playable with sound | |
| 10 | Full playthrough | Every level can be finished | |
| 11 | PC options | Resolution, widescreen, high refresh rate | |
| 12 | Launcher, mods, saves | Every section connected to the engine | |
| 13 | RetroAchievements (Casual only) | Official set unlocks in real play | |
| 14 | Final validation | Section 8 of the brief passes; then `PK Launcher.exe` | |

Complexity: milestones 7 and 8 carry the most risk (VU1 microprograms), followed by 5 (undocumented protocol).

Waiting on the user: the layout sketch at `reference/launcher-layout.png`, needed for milestone 12.
