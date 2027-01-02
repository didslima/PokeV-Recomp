// PokeV-Recomp online presence counter (Cloudflare Worker + Durable Object, free tier).
// Counts unique machines currently running the launcher or game (1 per machine ID, even if
// multiple instances are open). Stores zero personal data: only { game, state, ts } in memory
// keyed by the client's random anonymous 32-hex ID, pruned after TTL_MS. gameTs: the last heartbeat
// that said "game" (what in_game is counted from).
//
// Endpoints:
//   POST /heartbeat   { id, game: "violet"|"scarlet", state: "launcher"|"game" } -> stats JSON
//   POST /leave       { id }                                                     -> { ok: true }
//   GET  /stats                                                                  -> stats JSON
//
// Stats JSON: { total, violet, scarlet, in_game, in_launcher }

const TTL_MS = 120_000; // 2 minutes (clients ping every 50 s)
const ID_RE = /^[0-9a-f]{32}$/;

function jsonResponse(body, status = 200) {
  return new Response(JSON.stringify(body), {
    status,
    headers: {
      "content-type": "application/json; charset=utf-8",
      "cache-control": "no-store",
      "access-control-allow-origin": "*",
    },
  });
}

import { BattleRoom } from "./battle.js";

export { BattleRoom };

export class PresenceRoom {
  constructor(state) {
    this.state = state;
    /** @type {Map<string, { game: "violet"|"scarlet", ts: number, gameTs: number }>} */
    this.clients = new Map();
  }

  prune(now) {
    for (const [id, entry] of this.clients) {
      if (now - entry.ts > TTL_MS) this.clients.delete(id);
    }
  }

  summary(now) {
    this.prune(now);
    let violet = 0;
    let scarlet = 0;
    let in_game = 0;
    let in_launcher = 0;
    for (const entry of this.clients.values()) {
      if (entry.game === "scarlet") scarlet++;
      else violet++;
      if (now - entry.gameTs <= TTL_MS) in_game++;
      else in_launcher++;
    }
    return { total: violet + scarlet, violet, scarlet, in_game, in_launcher };
  }

  async fetch(request) {
    const url = new URL(request.url);
    const now = Date.now();

    if (request.method === "OPTIONS") {
      return new Response(null, {
        status: 204,
        headers: {
          "access-control-allow-origin": "*",
          "access-control-allow-methods": "GET, POST, OPTIONS",
          "access-control-allow-headers": "content-type",
        },
      });
    }

    if (request.method === "GET" && url.pathname === "/stats") {
      return jsonResponse(this.summary(now));
    }

    if (request.method === "POST" && url.pathname === "/heartbeat") {
      let data;
      try {
        data = await request.json();
      } catch {
        return jsonResponse({ error: "invalid json" }, 400);
      }
      const id = typeof data?.id === "string" ? data.id.toLowerCase() : "";
      const game = data?.game === "scarlet" ? "scarlet" : data?.game === "violet" ? "violet" : "";
      const mode = data?.state === "game" ? "game" : data?.state === "launcher" ? "launcher" : "";
      if (!ID_RE.test(id) || !game || !mode) {
        return jsonResponse({ error: "invalid payload" }, 400);
      }

      // 1 per machine: a "launcher" window beside a running game doesn't downgrade it. Only the game's own
      // heartbeats keep it "game": back at the start screen, it counts as launcher once the last one is TTL_MS old.
      const prev = this.clients.get(id);
      if (mode === "game") {
        this.clients.set(id, { game, ts: now, gameTs: now });
      } else if (prev && now - prev.gameTs <= TTL_MS) {
        prev.ts = now;
      } else {
        this.clients.set(id, { game, ts: now, gameTs: -Infinity });
      }
      return jsonResponse(this.summary(now));
    }

    if (request.method === "POST" && url.pathname === "/leave") {
      let data;
      try {
        data = await request.json();
      } catch {
        return jsonResponse({ error: "invalid json" }, 400);
      }
      const id = typeof data?.id === "string" ? data.id.toLowerCase() : "";
      if (!ID_RE.test(id)) return jsonResponse({ error: "invalid id" }, 400);
      this.clients.delete(id);
      return jsonResponse({ ok: true });
    }

    return jsonResponse({ error: "not found" }, 404);
  }
}

export default {
  async fetch(request, env) {
    if (new URL(request.url).pathname.startsWith("/battle/")) {
      return env.BATTLE.get(env.BATTLE.idFromName("global")).fetch(request);
    }
    const id = env.PRESENCE.idFromName("global");
    const stub = env.PRESENCE.get(id);
    return stub.fetch(request);
  },
};
