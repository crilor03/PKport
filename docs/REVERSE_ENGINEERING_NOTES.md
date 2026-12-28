# Reverse engineering notes

Addresses are for SLUS-20478 v1.00. Names are inferred from strings and call structure.

| Address | Identified as |
|---|---|
| `0x10F508`, `0x10FB78`, `0x10FD48` | sceSifInitRpc, sceSifBindRpc, sceSifCallRpc |
| `0x114CF0`, `0x114CB8`, `0x1147F0` | sceSifRebootIop, sceSifSyncIop, sceSifLoadModule |
| `0x116868` | sceCdSearchFile |
| `0x115000`, `0x115260` | scePadInit, scePadPortOpen |
| `0x117F30` | sceMcInit |
| `0x118290`, `0x1183C8`, `0x118400` | sceMcOpen, sceMcMkdir, sceMcClose |
| `0x118620`, `0x118740` | sceMcRead, sceMcWrite |
| `0x118930`, `0x118A68`, `0x118BF0` | sceMcSync, sceMcGetInfo, sceMcGetDir |
| `0x118F20`, `0x118FE8` | sceMcFormat, sceMcDelete |
| `0x1155B0`, `0x115630`, `0x115748` | scePadRead, scePadGetState, scePadGetReqState |
| `0x115B48`, `0x115CB8`, `0x115C00` | scePadSetMainMode, scePadSetActAlign, scePadSetActDirect |
| `0x2880F0` | Save system set-up, prints `Init SVG ok` |
| `0x286460`-`0x288C30` | Game's save operations |
| `0x30FA90` | Runs the sound engine's constructors from the table at `0x35E880` |
| `0x281D40`, `0x281E90` | Select a video, play it |
| `0x110D60`, `0x110FE8`, `0x111168`, `0x1113A0` | sceOpen, sceClose, sceLseek, sceRead |
| `0x110010`, `0x110428` | sceSifRegisterRpc, sceSifRpcLoop |
| `0x13DD00` | PS2init: module loading |
| `0x17CAD0`, `0x1E4B50` | Level and `FIX.PTR` loading |
| `0x1AFC60` | Pad initialisation and intro videos |
| `0x1E3360` | Builds `.sav` names |
| `0x294BF0`, `0x2A2560`, `0x2A5AB0` | PS2glSwapBuffer, PS2glFinish, glNewList |
| `0x2D1FF0`, `0x2D7050` | VU1 package building and sending |
| `0x2DD060` | Sound initialisation |

## RPC services seen

| Service | Use |
|---|---|
| `0x80000592`-`0x8000059C` | Disc: init, control, read, search, ready |
| `0x80000100`, `0x80000101` | Pads |
| `0x80000400` | Memory card. Function `0xFE` is initialisation: sends 48 bytes, expects 12 (result, two module versions) |

## Card and pad messages

Layouts are in `memcard.cpp` and `pad.cpp`. Pad reports are two alternating 128-byte blocks: frame counter at `0x58`,
length at `0x60`, state at `0x70`, pending request at `0x71`. Rumble goes by DMA to an address the module returns.
The game opens the pad only after sound initialisation (`0x1AFC60`).

## Sound modules

`BOXD.IRX`, `FLOWD.IRX` and `FILEMGRD.IRX` are debug builds that still contain function names. Implemented in `sound.cpp`.

| Service | Direction | Use |
|---|---|---|
| `0x205` | game to module | Files: init 1, open 2, close 3, read 4 (handle, position, destination, size), size 6 |
| `0x207` | game to module | Module memory: init 1, allocate 2, free 3, copy 4 |
| `0x203` | game to module | Sound commands, below |
| `0x204` | module to game | `0x60` command finished, `0x61` give me data, `0x62` voice ended |

| Commands | Object |
|---|---|
| `0x01`-`0x09` | Set-up, memory, volume, reverb (`0x07`, `0x08`), mono |
| `0x14`, `0x15` | Data source: create, destroy |
| `0x20`-`0x26` | Sample: init, create, destroy, connect source, preload, loop |
| `0x30`-`0x37` | Voice: play, stop, pause, resume, parameters, volume, pitch |
| `0x40`-`0x48` | Compressed stream: init, create, destroy, connect, play, stop, pause, resume, volume |
| `0x50`-`0x58` | Raw 48 kHz stream (video sound), same order |

**No reverb.** Every command leaves the game through `0x317B30`, called from 37 places, each with a fixed number; `0x06`, `0x07` and
`0x08` are not among them. The game reserves only 256 bytes per core for reverb, too few for any effect, and the sound library starts with the volume
of the effect at zero.

Voices: 24 per core; the module keeps one on core 0 and six on core 1 for streams. A random player reached 23 at once, the limit, without a sound being refused. A stereo sound takes two.
Pitch is a whole number of 1/4096; streams use `0xEB4 / ratio`. In mono both sides get the mean of the two volumes.

Compressed data is PS2 ADPCM: 16 bytes hold 28 samples; bit 0 of byte 1 ends the sound, bit 1 repeats it.
The sound engine's clock is timer 0: 147.456 MHz / 60000, about 2.5 ticks per millisecond.

## Behaviour seen while running

- `TRIBE.NDX` is opened without a drive name and fails. The game carries on. This is believed to match the console.
- `rom0:ROMVER` is refused; the game then uses the console language setting, reported as English.
- Level files are found by reading the disc's index sectors directly, not by asking for a name. Sound files and videos
  are opened by name.
- `MAP1` is the main menu. It looks for saves in `BASLUS-20478pksave`.
- The game sets its internal window title to "Rayman M", left over from the engine's previous project.

## Graphics

- The video output has both read circuits on, half and half, the second one line lower (`PMODE 0x8067`): each line is mixed with the
  next. The same in all 15 maps.
- At start-up 189 empty packets (all zero) amount to points at the corner, before the first picture.
- Two 640x448 pictures at pages `0x00` and `0x8C`, 16-bit depth at `0x118`, a 16-bit copy of the scene at `0x15E`.
- Character shadow: shadow volumes are counted around grey 120, the top bit is kept, a shifted 16-bit copy moves green
  into alpha, the edge is blurred and the saved scene is multiplied by it.
- VU0 works in parallel: its program waits for the main program to write integer register 6, then processes one block.
  Two programs exist (chains at `0x324980` and `0x324C00`); only `WLD3LV3` was seen using the second at start.
- Branches see the old value of an integer register changed one instruction earlier, except after flag tests. Register
  jumps always see the new value.

## Order of the game and how a level ends

`Wld1Lv1`-`Wld1Lv4`, `Wld2Lv1`-`Wld2Lv3`, `boss6`, `Wld3Lv1`-`Wld3Lv3`, `Wld4Lv1`, `ZonMap`, `credits`, `map1`.
The list is in `FIX`; the scripts call `Proc_ChangeMap` with an index into it.

- Scripts are 8-byte nodes: parameter, then two unused bytes, depth, type. Type 4 is a procedure (`0x63`
  `Proc_ChangeMap`, `0x64` with transition, `0x65` without saving). Procedure names are a text list in the executable.
- Each level has one exit object. When the hero enters its waypoint (position and radius) and stands on the ground, it
  plays the closing scene and starts a second object that shows the results, saves and changes map.
- `WLD3LV3` opens its exit only with 40 items out of 60. Found items are bits in the global object's array.
- `BOSS6` has three parts, each with its own state; the last leads to the closing scene.
- `ZonMap`: beating the last enemy leads to scenes, `OUTRO.PSS`, `credits` and back to `map1`.
- An object in a sector that is not active is switched off and reset by the engine.

In memory: a level file offset `x` is at `level base + x - 4` (`0xDEEA00` in every map), a `FIX` offset at
`0xB247D0 + x - 4`. The hero is the object at `0xCA4A98`, the companion `0xC96E70`, the camera `0xB437D0`. Up to version 0.16 all of
these were 0x410 lower: the C library's `printf` (`0x125a68`) reserves 1 KB with `malloc` (`0x123e00`) the first time, and the native
one did not. `0x360D80` is the command line (`argc`, `argv`, then the words), filled in by the kernel.

Progress, from the players' public notes and seen to change in play: level `0xD032D0` (1 to 7, 8 Zoster, 9 to 12, 13 Zondag), end of a
level `0x7AA02B`, scientists `0xD02E50` (6 bits for each of 10 levels), abilities `0xD02E59`, first meetings `0xD02E5A` and `0xD02E5B` (bit 7:
Zoster beaten), weapon `0xD02DC8`, stars `0xD02D90`, `0xD02E1C` bit 1 end of the Mothership, bit 3 Zondag beaten.

## Scripts, scenes and time

- Names of the script functions are one list in the executable, in the order of the table at `0x335370` (8 bytes each; the number of a
  function is its place in the list). `PAD2_ReadAnalogJoystickMarioMode` is `0x23b870`: the hero's script calls it in every picture
  while the player has control, and not at all in scenes. That is how this port tells a scene (`camera_scene`), together with a camera at
  work or a film of the engine's own figures (`Proc_StartCine`): their list begins at `0x5B0EF0`, next at `+0C`, name at `+20`, first actor at
  `+00`; an actor has the next one at `+180` and plays while the byte at `+128` is set. These films do not use the usual camera code.
- The engine measures its own time step. With four fields for each picture, as on a console that cannot keep up, scenes run through in
  a quarter of the pictures and end in the same state (`kernel_hurry`).
- The large buttons over the picture are common texts of `FIX` (table at file offset `0x1AB0C`; scripts name them as 20000 + number, node type 28):
  20167 `[` square, 20168 `#` cross, 20169 `{` circle, 20170 `]` in blue, the right stick, 20171 `=` R2, 20172 `0xB0` in grey, the left stick, 20173 `&` plus.
  In menus, not in blue, `]` is the stick that selects. Large buttons are 28 wide, "press to go on" 16, in the helper's texts 12 or less.
- The lesson about targets: object 93 of `WLD1LV1`, from 11 units round (2.27, -1.28, -25.99) once the hero stands there.
- Outlines: the character is drawn with alpha 128 into a picture whose alpha was cleared, that is copied to surface `0x15E` and made black,
  then four sprites copy the picture's alpha onto itself, 5/16 and 4/16 of a pixel off to each corner, with twice the strength; last, black
  goes where the alpha has bit 7 and the shape does not. The alpha is written, not blended, and each sprite reads what the one before left.
- Standard data of an object (`actor + 4`): hit points at `+1C`, `+29` bit 7 "too far", `+37` the distance for that (`0x1AB720`: sum of the three
  differences to a camera or hero; only for objects with a bit of `0x4C0000` set). Then its animation, script and movement rest. View: near 0.8, far 2048.
- The same data has the distance from which an object fades (`+2A`) and is not drawn (`+2B`), used when bit 21 of `+20` is set (`0x135D7C`,
  `0x135DB4`; sphere against the view: `0x19D0B0`). Green coins: 25 and 30. Their script (family `checkpoint`, state `KWN_St_checkact`)
  runs while they are in view, turns them to the camera and makes four effects a picture.
- Effects: 500 places of `0x90` bytes from `0x637320`, made by `0x267760`; when full, the oldest gives way (`0x271EF0`). A coin holds about
  fifty. Shadows: ten a picture (`0x138CC0`). What lets light through is drawn from two lists of 20 (`0x1967D0`), by shape, not by object.
- Buttons are bits + `0x1C` in the list of actions (`FIX`, file offset `0x1F7F78`): L2 is `Action_ChangeCible`, L1 `Action_Interface`, both unused; Triangle
  `Action_ActiveGadjet` leaves REX and closes messages. The target is at `0xCF17B4`.
- A state (name at `+00`) has its animation at `+50` and the state that follows by itself at `+64`; `0x1D0590` sets one, from `0x2474C4` for
  `Proc_ChangeAction`. The scenes of figures wait for states to end.
- The figure of an enemy is an object placed from the camera at the start of its scene; its sheet is texture `ab912327ef5064d9`.
- A character is a mesh that bends (new vertices in each picture) and stiff pieces with matrices of their own. `0x2d7050` starts the
  picture's list; right after it `0x1978e0` copies the matrices of all that was drawn to where the list points (`0x199d90`). The list must
  be read after that, not at its start (`hle_list_ready`).

## Camera

- `0x177DF0` / `0x178700`: camera set-up. Angle at `+0x70` (1.2 rad), vertical angle `+0x74` (three quarters of it),
  near and far at `+0x78`, `+0x7C`, planes from `+0xA0`. The side planes use 1.4 times the angle.
- `0x35F914` aspect (4/3), `0x35F918` vertical angle in degrees, `0x35FFFC` a wide switch (1.3 times), never
  seen on. Perspective functions: `0x175DD0` and `0x2D2D70` (left, right, bottom, top, near, far).
- Vertex unit memory: `0`-`3` picture to clip space, `36`-`39` object to picture, `40`-`43` object to view, `44`-`51`
  planes and bounding sphere, `35.w` clipping class. Input: count, positions from `+1`, texture coordinates from `+121`.

- The camera record is at `[0xB437D0 + 0x10]` (hero as target at `+0x2c0`). `0x201e70` works out a place each picture; the scripts of the
  levels force one of their own (flag `0x2000`). `0x209c50` hands it to the movement code `0x158500`: current place `+0x20`, wanted move
  `+0xac`, point looked at `+0xa0`; bits 1, 2, 4, 8 of `record + 0x70` switch limits and inertia off.
- Ray test: `0x2140e0(object)` with start at `0x6093f0`, way at `0x6093e0`; hit at `0x6093d0`, zero for none.
- Stick to world direction: `PAD2_ReadAnalogJoystickMarioMode`, before `0x23dee0`. At `0x23d7d4` the direction is at `sp + 0x150`; the result is
  kept at `0x36bfa0`.
- Script function tables: `0x3354e0` (functions and procedures, pairs), `0x334e40` (conditions).
- All letters and buttons are one 256x256 texture, upside down (content key `9a6087e3238549d2`).
- Vertex unit words `0`-`3` lead to the space polygons are cut in, `8`-`11` from there to the picture.
- The game has no free camera. R1 goes to first person; only then the sticks turn the view, right and left stick alike, at four
  fixed speeds (degrees per picture at 59.94 Hz): 0.1 from 64 steps off the middle, 0.5 from 84, 1.5 from 108, 2.6 from 125.
  R2 moves the camera a little closer. Measured with `PK_STICK`.

## Videos

`.PSS` holds MPEG-2 (640x448, 30 pictures per second, progressive) and stereo ADPCM at 22050 Hz in packets marked
`FF 90 00 <track>`. Function `0x1DA8A0` returns the track for the chosen language: 0 English, 1 French.

## Useful addresses

`0x3324C0` first map to load (`GAME:MAP1`). `0x5B0ECE` language. `0x7AC174` chosen video.

## Recompiler lessons

- Addresses can be completed in a branch delay slot; pointer tracking must include it.
- A delay slot can itself be a branch target, so it needs its own label.
- Addresses can be computed in ways no simple tracker follows; sweeping uncovered gaps finds those functions.
- Tail jumps (`j`) into the middle of a range mark a new function.
- `0x20000000` and `0x30000000` are uncached RAM views and need a different mask from `0x80000000`.

## Sources

Raymap (`byvar/raymap`, commit `2df1383`) is used as format documentation only. The repository shows no licence for
its own code, so none of it may be copied into this project.
