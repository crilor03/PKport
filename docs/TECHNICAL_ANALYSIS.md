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

`tools/scripts/recompile.py` translates all reachable code to C++ with no untranslated instruction. It compiles to
x64 in about 25 seconds. `boot_probe` then runs the original start-up code with no CPU interpreter or emulator:
thread and semaphore creation, PS2GL initialisation, module loading, CPA engine initialisation, and save system
set-up including reading the three save icons from disc (`Init SVG ok`). It then initialises the
sound engine and pad, shows the title loop, loads `FIX` and the menu map `MAP1` (70 textures, 90 sound samples) and
keeps running. The checksum the game computes for `FIX` equals the one stored in the level files. **Nothing is drawn or heard, and the game is not playable.**

## Main obstacles

1. **Graphics.** Device registers are currently ignored. PS2GL must be replaced at its API, including the vertex
   processing done by VU1 microprograms. This is the largest risk.
2. **Sound.** The protocol is implemented silently. Mixing, reverb and output remain.
3. **Floating point.** Console rounding and range are approximated. Small differences could affect physics.
4. **High frame rates.** Logic is tied to the 59.94 Hz field rate; faster output needs interpolation.
5. **Video.** Needs a native MPEG-2 decoder with a suitable licence.

## Uncertainty

- Library function names are inferred from strings and structure; no symbols exist.
- Raymap covers the GameCube release and Rayman 3 on PS2, not this exact release.
- RetroAchievements support for this disc's hash is **not checked**: the site refused automated access.
