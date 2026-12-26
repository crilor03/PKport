# Reverse engineering notes

Addresses are for SLUS-20478 v1.00. Names are inferred from strings and call structure.

| Address | Identified as |
|---|---|
| `0x10F508`, `0x10FB78`, `0x10FD48` | sceSifInitRpc, sceSifBindRpc, sceSifCallRpc |
| `0x114CF0`, `0x114CB8`, `0x1147F0` | sceSifRebootIop, sceSifSyncIop, sceSifLoadModule |
| `0x116868` | sceCdSearchFile |
| `0x115000`, `0x115260` | scePadInit, scePadPortOpen |
| `0x117F30` | sceMcInit (current stopping point) |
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

## Recompiler lessons

- Addresses can be completed in a branch delay slot; pointer tracking must include it.
- A delay slot can itself be a branch target, so it needs its own label.
- Tail jumps (`j`) into the middle of a range mark a new function.
- `0x20000000` and `0x30000000` are uncached RAM views and need a different mask from `0x80000000`.

## Sources

Raymap (`byvar/raymap`, commit `2df1383`) is used as format documentation only. The repository shows no licence for
its own code, so none of it may be copied into this project.
