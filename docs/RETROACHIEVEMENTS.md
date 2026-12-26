# RetroAchievements

Not implemented. Requirements confirmed on the official recomps and decomps page on 2026-12-26:

- Casual mode only: call `rc_client_set_hardcore_enabled(client, 0)` right after creation. No leaderboards.
- Use the existing set. No approval is needed.
- Send one unique User-Agent on every request, plus the rcheevos clause. Unknown clients show a warning until the
  User-Agent is registered by messaging RAdmin on the site.
- Identify the game by its rc_hash value, never by a hardcoded ID.
- Store only the username and token, never the password.
- Never reimplement achievement conditions locally.

The port keeps the original memory layout, so `g_ram` can serve memory reads directly.

Open: whether this disc's hash is on the supported list. The game page refused automated access (HTTP 403).
