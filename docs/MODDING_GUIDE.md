# Modding guide

A mod replaces pictures, sounds, music or whole files of the game while it runs. The disc data is never changed.
Tested with `tests/mods_test.ps1` (in the running game) and `tests/core_test.cpp` (rules below).

## A mod is a folder

```
my-mod/
  mod.json
  textures/29fba4b7xxxxxxxx.png     a picture
  sounds/6834752cb997b873.wav       a sound effect or voice
  music/0123456789abcdef.wav        a piece of music
  files/GAMEBIN/FIX.LVL             a file of the disc, under its path on the disc
```

It lives in `mods/`. In the launcher, page MODS, add it from a `.zip` file or a folder, or drop it on the window.
A new mod is off until it is switched on. Mods are read when the game starts.

## Finding names

Textures and sounds are named by a number made from their original content. Switch on **Settings, General, Copy textures
and sounds** (`dump_assets = 1`), play the part you want to change, and look in `cache/dump/textures` and
`cache/dump/sounds`. Edit a copy, keep the name, put it in your mod.

- **Textures**: PNG of any size, best a multiple of the original's. The game keeps them upside down; the copies are as the game has
  them, so your picture must be upside down too.
- **Sounds** and **music**: WAV, 8 or 16 bits, one or two channels, any usual rate. Music is not
  copied: with the switch on, each piece writes a line `music: <name>` in `logs/game.log` when it starts.
- Lines `mod: ... from '<id>'` in the same log show what was really used.
- **Files**: any file of the disc, also longer than the original.

These copies come from your disc. Do not distribute them unchanged: a mod should hold only your own work.

## mod.json

```json
{
  "id": "blue-ring",
  "name": "Blue ring",
  "version": "1.0",
  "author": "Your name",
  "description": "Paints the ring of the menu.",
  "game": "SLUS-20478 1.00",
  "engine": "0.12",
  "dependencies": [{ "id": "big-pack", "version": "2.0" }],
  "conflicts": ["red-ring"],
  "options": [
    { "id": "tone", "name": "Tone", "default": "light",
      "choices": [ { "id": "light", "name": "Light" },
                   { "id": "dark", "name": "Dark", "folder": "dark" } ] }
  ]
}
```

| Field | Rule |
|---|---|
| `id` | Needed. 1 to 40 small letters, digits, `-`, `_` |
| `version` | Needed. Numbers with dots |
| `name`, `author`, `description` | Free text |
| `game` | If present it must be `SLUS-20478 1.00`, otherwise the mod is left out |
| `engine` | Oldest version of this port that works |
| `dependencies` | Mods that must be on, with an oldest version if given. They must be **below** in the list |
| `conflicts` | Mods it cannot be used with; both are left out while both are on |
| `options` | The player picks a choice in the launcher. The choice's `folder` holds `textures`, `sounds`... that win over the mod's own |

## Order

The mod higher in the list wins when two replace the same thing. The launcher shows how many files that concerns
and who wins. A mod with a problem is left out as a whole, with the reason; PLAY says so before starting.

Order, switches and options are kept in `config/mods.json`.

## Limits

- Level files are the game's own format, only partly understood (`GAME_ASSET_FORMATS.md`). A wrong one can stop the game.
- Videos and models have no simple format of their own here: they can only be replaced as whole files. Untested.
- Mods cannot contain program code.
