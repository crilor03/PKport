# Save system

## Implemented: the memory card service

The game's own save code runs unchanged. Card 1 is the folder `saves/memcard1`; card 2 is reported as absent.
Files keep their card names, so a save is an ordinary folder that can be copied.

- Supports information, open, create, read, write, seek, close, list, folders, change folder and delete.
- Capacity is reported as 8,000 KB.
- Names that Windows cannot store are refused, and paths cannot leave the card folder.
- Formatting is refused while the card holds anything. Deleting is never recursive.
- Creating a file that already exists empties it. This is assumed to match the console. Whether the game asks the
  player first has not been observed yet.

Tested with the game's own card library (`tests/service_test.cpp`). A new game was created
from the menu, the program was closed, and the save was loaded again. It is a folder, `BASLUS-20478pksave`, with a
4,116-byte save and four icon files. Saving during play has not been tried.

## Not implemented

Launcher save management: names, progress, backups, restore, import and export. Protection against a crash in the
middle of a save. Importing real PS2 saves is not supported.
