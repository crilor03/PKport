# Game asset formats

"Verified" means checked against this disc. All values are little endian.

## `.PTR` relocation table (header and records verified by size)

`u32 count`, then `count` records of `u32 file_index, u32 offset`. File index 0 is `FIX`, 1 is the level.
`FIX.PTR` matches exactly (8,363 records). `WLD1LV1.PTR` has 400 further bytes after its records; Rayman 3 research
suggests a second pointer list there, not verified.

## `.LVL` level image (partly understood)

A memory image fixed up with the `.PTR` table. Bytes 4-7 of a level hold the checksum of the
`FIX` data it was built for (verified against the running game). The header holds a build date string, for example
`Wed Jul 17 09:36:46 2002`. `FIX.LVL` also lists map names. Remaining structures: see Raymap's Rayman 3 loader.

## `.TBF` textures (not decoded)

Starts with `72 FC B9 0A`, then `u32 0x32`, then dimensions-like fields and what looks like a 256-entry RGBA
palette with alpha in the range 0-0x80. The game loads these itself, so the port does not need to parse them.

## `.SCR` screens (inferred from size and Raymap)

Raw 24-bit RGB, no header: 786,432 bytes is 512x512, 196,608 bytes is 256x256. Not yet viewed.

## Save file

See `SAVE_SYSTEM.md`.

## `.PSS` videos

MPEG program streams. See the reverse engineering notes.

## `.HST`, `.HOS`, `.HXD`, `.BNH`, `.NDX`

Ubisoft sound engine data. Not analysed. `TRIBE.TXT` and `TRIBE.DEF` list bank names as plain text.
