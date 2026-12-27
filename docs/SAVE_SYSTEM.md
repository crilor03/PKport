# Save system

## Cards

The game's own save code runs unchanged. A memory card is a folder: `saves/memcard1`, `saves/memcard2`... The setting
`save_card` says which one the game sees as card 1; card 2 of the console is reported as absent. Each card holds up to
eight games. Names given in the launcher are in `saves/cards.json`.

- Files keep their card names, so a save is an ordinary folder that can be copied.
- Capacity is reported as 8,000 KB. Names that Windows cannot store are refused; paths cannot leave the card.
- Formatting is refused while the card holds anything. Deleting is never recursive.
- **Writing is safe:** the game writes to a second file, which takes the place of the old one only when the game
  closes it. A crash in the middle leaves the old save.

## What the launcher does

| Action | How |
|---|---|
| Show | Name, finished levels, items out of 60 and time of each game, read from the save |
| New card, rename, use this card | Never touches another card |
| Backup | A copy in `saves/backups/<card>/<date>`. One is made by itself before each session if something changed; the last 20 automatic ones are kept |
| Restore | Asks first, and keeps a backup of what it replaces |
| Delete | Asks first, and keeps a backup |
| Export | A `.zip` with the save folder |
| Import | From such a `.zip`, always as a new card. The save is read first; a damaged one is refused |

While the game runs, its card cannot be restored or deleted.

## Format of the save (`BASLUS-20478pksave`, 4,116 bytes)

Named values: length, name, a zero, type (`3` whole number, `6` text), count, data.

| Name | Meaning |
|---|---|
| `nbsauvegarde` | How many games, up to 8 |
| `indecepartiecourante` | The one played last |
| `name1`-`name8` | Name of each game |
| `e_nbre_de_maps_sauvees` | Finished levels of each game |
| `tab_hostages_of_levels1`-`8` | Found items, bits 1 to 60 |
| `te_eactuallanguage` | Language of each game |

The launcher only reads this file; it never changes values in it.

## Not supported

Saves copied from a real PlayStation 2 or from an emulator (`.ps2`, `.psu`, `.max`...). The files inside may well be the
same, but this was never tried.

Tested by `tests/service_test.cpp` (the game's own card library), `tests/core_test.cpp` and `tests/pc_side_test.ps1` (a save made by
the running game), and `tests/playthrough_test.ps1` (saving during play).
