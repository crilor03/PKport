# RetroAchievements

The game connects to the official set of [PK: Out of the Shadows](https://retroachievements.org/game/20750) and unlocks
its achievements while you play. **Casual mode only**, as the
[rules for ports](https://docs.retroachievements.org/general/recomps-and-decomps.html) ask: no hardcore unlocks, no leaderboards.

## Using it

1. In the launcher open the page with the trophy and log in with your account of the site.
2. Press PLAY. A card in the upper right corner says how many achievements you have; each unlock gets its own card.

The page shows the list with pictures, points, progress and what is unlocked. Without a connection it shows the last list.
`achievements = 0` in the settings (General) keeps the game off the network.

## What is stored and sent

| | |
|---|---|
| Password | Sent once to the site over HTTPS, then wiped. Never stored |
| Name and access key | `config/achievements.token`, encrypted by Windows for your account. LOG OUT deletes it |
| Unlocks without a connection | `config/achievements-waiting.token`, encrypted too. Sent at the next start or refresh, with the time that has passed |
| List, pictures | `cache/achievements/` |
| Sent to the site | Login, identification number of the disc, unlocks, and that the game is running. No game data |

Only `https` addresses of `retroachievements.org` are ever contacted.

## How it works

- `third_party/rcheevos` is the official library, version 12.5.0. It judges the conditions; this project contains no list of
  achievements, no condition and no game number.
- **Disc**: `rc_hash` reads the player's own disc data. The site was asked on 2026-12-27 and knows this disc
  (`873907017178e976e7d7470210d67497`). An unknown disc is reported and nothing is unlocked.
- **Memory**: translated code keeps the console's addresses, so conditions read `g_ram` directly: 0 to 32 MB, then the
  16 KB scratchpad at `0x02000000`, as the library lists them for PlayStation 2. They are judged once per picture of the
  game, 59.94 times per second, also above 60 pictures per second.
- **Casual**: `rc_client_set_hardcore_enabled(client, 0)` follows creation at once, in the only function that makes a client (`make_client`).
- `engine/achievements/ra.cpp`: network, account, list. `session.cpp`: while playing. `engine/app/popups.cpp`: the cards.
  `launcher/achievements.cpp`: the page. The game tells the launcher its state in `logs/achievements.json`.
- Requests travel on their own thread; the game never waits for the network. When it closes, unsent unlocks get four seconds.

## The name of this program

Every request says `PK-OutOfTheShadows-PC/0.14.0 (Windows NT 10.0) rcheevos/12.5`. Until the site knows that name it may
add a warning called "Unknown Emulator" to the list. To have it known, the owner of the project sends the name to
[RAdmin](https://retroachievements.org/user/RAdmin) on the site. This has not been done.

Problems with achievements in this port belong to this project, not to the tickets of the site.

## Tested, and not

`tests/ra_test.ps1` uses a pretend server on this computer (`tests/ra_server.py`, invented achievements): login, wrong password,
lost and returning connection, unsent unlocks, expired key, unknown disc, casual only, and three unlocks in the real game with their cards.

Not tested: a real account, and the real conditions of the site's set. That needs the player's own login.

`PK_RA_HOST` points to the pretend server; only addresses of this computer (`http://127.0.0.1:`) are accepted.
