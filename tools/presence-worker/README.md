# PokeV-Recomp Presence Worker

Lightweight, zero-personal-data online counter for PokeV-Recomp using a single
Cloudflare Durable Object (fits on Cloudflare's free tier).

- Counts **1 per machine** using a random anonymous 32-hex ID generated locally
  and stored in `<data root>/presence-id.txt`.
- No IP addresses, usernames, hardware IDs, or save data are sent or stored.
- Active sessions expire automatically after 2 minutes without a heartbeat.

## Battle of the day

The start screen's daily poll (`battle.js`, its own Durable Object, stored): one vote per machine ID, the counts only for
who has voted, a new pair at 00:00 Mountain Time drawn from `PAIRS` (none again until all have come) (deploy to change the list), the last 3 days kept. The client's
ID is sent only to vote, and to read the counts of a day it voted on. `python tools/test_battle_poll.py` tests both ends.

## Deploy

```bash
cd tools/presence-worker
npx wrangler login
npx wrangler deploy
```

After deploying, Wrangler prints your Worker URL (e.g.
`https://pokev-presence.<your-subdomain>.workers.dev`).

Put that URL in `ONLINE_PRESENCE_DEFAULT_URL` inside
`runtime/ui/online_presence.cpp` (or test locally with
`LARECOMP_PRESENCE_URL=<url>`).
