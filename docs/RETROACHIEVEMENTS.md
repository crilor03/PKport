# Achievements

The launcher's page with the trophy lists what there is to unlock and what is unlocked. It needs no account and no connection.
Connecting to RetroAchievements is a choice.

| | Without connecting | After connecting once |
|---|---|---|
| List | 33 achievements of this project's own | The official set of [PK: Out of the Shadows](https://retroachievements.org/game/20750), with its pictures |
| Judged by | This computer | The site's conditions, by the site's own library; without a connection or account, on this computer |
| Kept | `config/achievements.json` | There, and on the site while you are logged in |
| Pictures | Parts of pictures from your own disc | The site's, downloaded once for each |

The site gives its list and pictures only to somebody who is logged in (asked on 2026-12-28), so they cannot be shown before that.
This project's own list is not the site's, uses other names and conditions, and is never sent anywhere.

**Casual mode only**, as the [rules for ports](https://docs.retroachievements.org/general/recomps-and-decomps.html) ask: no hardcore
unlocks, no leaderboards.

## Using it

1. Press PLAY. Each unlock gets a card in the upper right corner, less than half a second after what earned it. Loading a saved game
   gives you what it already contains, with one card for all of it.
2. For the official set: trophy page, CONNECT, log in with your account of the site. LOG OUT forgets the account; the list stays.

`achievements = 0` in the settings (General) switches both off and keeps the game off the network.
## What is stored and sent

| | |
|---|---|
| Password | Sent once to the site over HTTPS, then wiped. Never stored |
| Name and access key | `config/achievements.token`, encrypted by Windows for your account. LOG OUT deletes it |
| Unlocks without a connection | `config/achievements-waiting.token`, encrypted too. Sent at the next start or refresh, with the time that has passed |
| List with its conditions, pictures | `cache/achievements/`. After LOG OUT without what the account had unlocked |
| Unlocks on this computer | `config/achievements.json` |
| Sent to the site | Login, identification number of the disc, unlocks, and that the game is running. No game data |

Only `https` addresses of `retroachievements.org` are ever contacted.

## How it works

- `third_party/rcheevos` is the official library, version 12.5.0. It judges the site's conditions; this project contains
  none of them, nor the site's list or its number for the game.
- **The own list** is in `engine/achievements/here.cpp`: 33 simple questions to the game's memory (level, abilities, scientists,
  bosses). The addresses come from the players' public notes and were checked in play with this port (`PK_NOTES`, `PK_JUDGE`).
  A condition must hold for 20 pictures before it counts, so that half-loaded memory unlocks nothing.
- **Disc**: `rc_hash` reads the player's own disc data. The site was asked on 2026-12-27 and knows this disc
  (`873907017178e976e7d7470210d67497`). An unknown disc is reported and nothing is unlocked.
- **Memory**: translated code keeps the console's addresses. Until 0.16 what the game loads lay 0x410 bytes too low (see
  `hle_libc_printf` in `services.cpp`), so the site's conditions could not have come true; now it is where the public notes have it.
  The disc's number at `0x360dcc` is part of the program's command line, which the console's kernel fills in. Conditions read `g_ram` directly: 0 to 32 MB, then the
  16 KB scratchpad at `0x02000000`, as the library lists them for PlayStation 2. They are judged once per picture of the
  game, 59.94 times per second, also above 60 pictures per second.
- **Casual**: `rc_client_set_hardcore_enabled(client, 0)` follows creation at once, in the only function that makes a client (`make_client`).
- `engine/achievements/ra.cpp`: network, account, list. `session.cpp`: while playing and connected. `here.cpp`: on this computer. `engine/app/popups.cpp`: the cards.
  `launcher/achievements.cpp`: the page. The game tells the launcher its state in `logs/achievements.json`.
- Requests travel on their own thread; the game never waits for the network. When it closes, unsent unlocks get four seconds.

## The name of this program

Every request says `PK-OutOfTheShadows-PC/0.17.0 (Windows NT 10.0) rcheevos/12.5`. Until the site knows that name it may
add a warning called "Unknown Emulator" to the list. To have it known, the owner of the project sends the name to
[RAdmin](https://retroachievements.org/user/RAdmin) on the site. This has not been done.

Problems with achievements in this port belong to this project, not to the tickets of the site.

## Tested, and not

`tests/ra_test.ps1` uses a pretend server on this computer (`tests/ra_server.py`, invented achievements): login, wrong password,
lost and returning connection, unsent unlocks, expired key, unknown disc, casual only, three unlocks in the real game with their cards,
and the same conditions without account and server. `tests/playthrough_test.ps1` checks that each level and both bosses unlock
their own achievement at their end.

Not tested: a real account, and the real conditions of the site's set. That needs the player's own login.

`PK_RA_HOST` points to the pretend server; only addresses of this computer (`http://127.0.0.1:`) are accepted.
