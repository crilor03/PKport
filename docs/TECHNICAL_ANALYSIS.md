# Technical analysis

Status: 2026-12-26. Everything marked *verified* was measured on the user's disc.

## Disc (verified)

| Item | Value |
|---|---|
| Source | `disneyspkoutoftheshadows.chd`, 419,346,444 bytes, CHD v5 |
| CHD SHA-256 | `DCE24A3C4B50E8E6C36FE28A574CA48BD964F80170A763EB55A9EB9671D051B2` |
| Integrity | `chdman verify`: raw and overall SHA-1 pass |
| Media | CD, one MODE2/2352 track, 284,473 sectors |
| Volume | `DONALDPK`, created 2002-07-24 |
| Release | `SLUS_204.78` version 1.00, NTSC (North America) |
| Contents | 163 files, 582,011,016 bytes |

## Executable (verified)

- MIPS R5900 ELF, stripped. Loads at `0x100000`, entry `0x100008`, 2.37 MB image, BSS to `0x7EAB80`.
- 551,794 instructions translated, no invalid decodes reached, 182 instruction kinds.
- The sound engine's C++ constructors lie after the data, around `0x35DB80`.
- 540 functions were found only by sweeping uncovered gaps. Some are probably never used.

## Engine identification

The game uses Ubisoft's **CPA / OpenSpace** engine (the Rayman 2/3 family). Evidence: source names in the
executable (`CpaError.c`, `cpammg.c`, `AI_Proto.c`, `Brain.c`, `Dynam.c`), the `FIX.LVL` / `<map>.LVL` / `.PTR` /
`.TBF` layout, and the start-up text `Engine 10/09/01`.

| System | Implementation in the original |
|---|---|
| Graphics | "Open GL for PS2 2.2", an OpenGL-style library by Ubisoft on top of VU1 and the GS |
| Sound | Ubisoft sound engine plus custom I/O-processor modules (`BOXD`, `FLOWD`, `FILEMGRD`) |
| Pad, memory card, disc | Standard Sony libraries over RPC |
| Video | MPEG-2 `.PSS` using libipu/libmpeg |
| Behaviour | CPA AI scripts stored in the level files |

## Asset inventory (verified counts)

| Type | Files | Bytes | Meaning |
|---|---|---|---|
| `.LVL` | 16 | 109.5 MB | Level memory images: geometry, objects, scripts, animation |
| `.PTR` | 16 | 6.0 MB | Relocation tables for the level images |
| `.TBF` | 15 | 25.7 MB | Texture containers |
| `.HST` / `.HOS` | 2 | 167.6 MB | Sound data (format not analysed) |
| `.HXD`, `.BNH` | 76 | 2.7 MB | Sound event and bank descriptions |
| `.PSS` | 5 | 260.2 MB | Videos |
| `.SCR` | 14 | 6.3 MB | Full-screen images |
| `.IRX`, `.IMG` | 10 | 0.7 MB | I/O-processor modules, not needed natively |

Levels: `WLD1LV1-4`, `WLD2LV1-3`, `WLD3LV1-3`, `WLD4LV1`, `BOSS6`, `ZONMAP`, `MAP1`, `CREDITS`, plus shared `FIX`.

## Approaches compared

| Approach | Assessment |
|---|---|
| Static recompilation with native libraries | **Chosen.** Keeps original gameplay, physics and AI exactly. Demonstrated by the boot probe. |
| Clean reimplementation of CPA | Possible, since Raymap documents much of the data. Very large, and fidelity would have to be recreated by hand. |
| Matching decompilation | Highest quality, but 8,670 functions without symbols. Can be done gradually on top of the chosen approach. |
| Existing recompiler `ps2n` | Rejected: embeds PCSX2, which the project forbids. |
| Existing recompiler `ps2-native-recomp` | Rejected: models console hardware and interprets some processors. |

## Feasibility result

Proven. All reachable code and the three vertex programs translate with no unknown instruction. The program starts,
shows the videos and menus, creates and loads saves, and runs every one of the 15 maps with picture, sound and input.

## Main obstacles left

1. **Completeness.** Only the first minutes of play were tried. Rare code paths may still stop the program.
2. **Floating point.** Rounding toward zero, no denormals, no infinities, as on the console. The last bit of some products can still differ.
3. **High picture rates and widescreen.** Logic is tied to 60 steps per second and to a 4:3 camera.
4. ~~Reverb~~: the game does not use it (`REVERSE_ENGINEERING_NOTES.md`).

## Uncertainty

- The density of the snow storm in the first level could not be compared with the original: the demo video on the disc
  does not show that level. Everything the demo shows looks the same.
- Library function names are inferred from strings and structure; no symbols exist.
- Raymap covers the GameCube release and Rayman 3 on PS2, not this exact release.
- RetroAchievements support for this disc's hash is **not checked**: the site refused automated access.
