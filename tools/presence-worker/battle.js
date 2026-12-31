// The start screen's "battle of the day": two Pokémon, one vote per machine, the result only for who has voted. A day
// runs from 00:00 to 00:00 Mountain Time (America/Denver, daylight saving included). Stored: today's voters (the client's random 32-hex ID), and each day's
// pair and counts for HISTORY_DAYS days. No IP addresses are stored (the limit below is in memory only).
//
//   POST /battle/state  { id? }                       -> state
//   POST /battle/vote   { id, day, choice: 1|2 }      -> state (a vote for another day, or a second one, isn't counted)
//
// State is text, one line each, tab-separated (the client parses no JSON):
//   pokev-battle 1
//   today  <day> <seconds left> <name A> <name B>
//   mine   <1|2> <votes A> <votes B>                   (only for an ID that voted today)
//   past   <day> <votes A> <votes B> <name A> <name B> (newest first, days with votes)

const DAY_MS = 86_400_000;
const HISTORY_DAYS = 3;
const NEW_VOTES_PER_IP = 20; // a household or a shared address, not a script
const ID_RE = /^[0-9a-f]{32}$/;

// One a day, drawn at random; none comes again until all have. Names are shown as they are (under 48 bytes each).
export const PAIRS = [
  // Game versions
  ["Red", "Blue"],
  ["Gold", "Silver"],
  ["Ruby", "Sapphire"],
  ["Diamond", "Pearl"],
  ["Black", "White"],
  ["X", "Y"],
  ["Sun", "Moon"],
  ["Sword", "Shield"],
  ["Scarlet", "Violet"],
  ["FireRed", "LeafGreen"],
  ["HeartGold", "SoulSilver"],
  ["Let's Go Pikachu", "Let's Go Eevee"],
  // Legendaries
  ["Groudon", "Kyogre"],
  ["Dialga", "Palkia"],
  ["Rayquaza", "Giratina"],
  ["Ho-Oh", "Lugia"],
  ["Reshiram", "Zekrom"],
  ["Xerneas", "Yveltal"],
  ["Solgaleo", "Lunala"],
  ["Zacian", "Zamazenta"],
  ["Koraidon", "Miraidon"],
  ["Mewtwo", "Mew"],
  ["Arceus", "Mewtwo"],
  ["Latios", "Latias"],
  ["Darkrai", "Cresselia"],
  // Starters
  ["Venusaur", "Charizard"],
  ["Charizard", "Blastoise"],
  ["Blastoise", "Venusaur"],
  ["Typhlosion", "Feraligatr"],
  ["Sceptile", "Blaziken"],
  ["Blaziken", "Swampert"],
  ["Infernape", "Empoleon"],
  ["Serperior", "Samurott"],
  ["Greninja", "Delphox"],
  ["Decidueye", "Incineroar"],
  ["Cinderace", "Inteleon"],
  ["Meowscarada", "Skeledirge"],
  ["Skeledirge", "Quaquaval"],
  // Megas
  ["Mega Gengar", "Mega Lucario"],
  ["Mega Charizard X", "Mega Charizard Y"],
  ["Mega Mewtwo X", "Mega Mewtwo Y"],
  ["Mega Rayquaza", "Primal Groudon"],
  ["Mega Gardevoir", "Mega Gallade"],
  ["Mega Blaziken", "Mega Swampert"],
  ["Mega Garchomp", "Mega Salamence"],
  ["Mega Tyranitar", "Mega Metagross"],
  ["Mega Venusaur", "Mega Blastoise"],
  ["Mega Sceptile", "Mega Blaziken"],
  ["Mega Latios", "Mega Latias"],
  ["Mega Scizor", "Mega Heracross"],
  ["Mega Absol", "Mega Houndoom"],
  ["Mega Aggron", "Mega Steelix"],
  ["Mega Altaria", "Mega Ampharos"],
  ["Mega Gyarados", "Mega Aerodactyl"],
  ["Mega Sableye", "Mega Banette"],
  ["Mega Pinsir", "Mega Kangaskhan"],
  ["Primal Groudon", "Primal Kyogre"],
  // Favourites
  ["Pikachu", "Eevee"],
  ["Gengar", "Alakazam"],
  ["Lucario", "Zoroark"],
  ["Gardevoir", "Lopunny"],
  ["Dragonite", "Salamence"],
  ["Garchomp", "Hydreigon"],
  ["Tyranitar", "Metagross"],
  ["Snorlax", "Slaking"],
  ["Gyarados", "Milotic"],
  ["Arcanine", "Ninetales"],
  ["Umbreon", "Espeon"],
  ["Vaporeon", "Jolteon"],
  ["Sylveon", "Glaceon"],
  ["Mimikyu", "Ditto"],
  ["Scizor", "Heracross"],
  ["Tinkaton", "Kingambit"],
  // Branched evolutions
  ["Gardevoir", "Gallade"],
  ["Politoed", "Poliwrath"],
  ["Slowbro", "Slowking"],
  ["Vileplume", "Bellossom"],
  ["Hitmonlee", "Hitmonchan"],
  ["Glalie", "Froslass"],
  ["Scizor", "Kleavor"],
  ["Flapple", "Appletun"],
  ["Lycanroc (Midday)", "Lycanroc (Midnight)"],
  ["Urshifu (Single)", "Urshifu (Rapid)"],
  // Pseudo-legendaries
  ["Dragonite", "Tyranitar"],
  ["Salamence", "Garchomp"],
  ["Metagross", "Hydreigon"],
  ["Goodra", "Kommo-o"],
  ["Dragapult", "Baxcalibur"],
  ["Goodra", "Goodra (Hisui)"],
  // Forms and Paldea
  ["Zoroark", "Zoroark (Hisui)"],
  ["Ninetales", "Ninetales (Alola)"],
  ["Samurott", "Samurott (Hisui)"],
  ["Ceruledge", "Armarouge"],
  ["Iron Valiant", "Roaring Moon"],
  ["Walking Wake", "Iron Leaves"],
  // Alola
  ["Raichu", "Raichu (Alola)"],
  ["Vulpix", "Vulpix (Alola)"],
  ["Sandslash", "Sandslash (Alola)"],
  ["Dugtrio", "Dugtrio (Alola)"],
  ["Persian", "Persian (Alola)"],
  ["Muk", "Muk (Alola)"],
  ["Exeggutor", "Exeggutor (Alola)"],
  ["Marowak", "Marowak (Alola)"],
  // Galar
  ["Ponyta", "Ponyta (Galar)"],
  ["Rapidash", "Rapidash (Galar)"],
  ["Weezing", "Weezing (Galar)"],
  ["Slowking", "Slowking (Galar)"],
  ["Articuno", "Articuno (Galar)"],
  ["Zapdos", "Zapdos (Galar)"],
  ["Moltres", "Moltres (Galar)"],
  ["Corsola", "Corsola (Galar)"],
  // Hisui
  ["Arcanine", "Arcanine (Hisui)"],
  ["Electrode", "Electrode (Hisui)"],
  ["Typhlosion", "Typhlosion (Hisui)"],
  ["Decidueye", "Decidueye (Hisui)"],
  ["Braviary", "Braviary (Hisui)"],
  ["Lilligant", "Lilligant (Hisui)"],
  ["Avalugg", "Avalugg (Hisui)"],
  // Paldea
  ["Wooper", "Wooper (Paldea)"],
  ["Tauros", "Tauros (Paldea)"],
];

const MOUNTAIN = new Intl.DateTimeFormat("en-US", {
  timeZone: "America/Denver",
  year: "numeric",
  month: "numeric",
  day: "numeric",
});

// The date it is in Denver, as days since 1970.
export function dayOf(now) {
  const p = Object.fromEntries(MOUNTAIN.formatToParts(now).map((x) => [x.type, Number(x.value)]));
  return Date.UTC(p.year, p.month - 1, p.day) / DAY_MS;
}

// Midnight there is 06:00 UTC (summer) or 07:00 UTC (winter).
function secondsLeft(now) {
  const next = dayOf(now) + 1;
  let end = next * DAY_MS + 6 * 3_600_000;
  if (dayOf(end) < next) end += 3_600_000;
  return Math.ceil((end - now) / 1000);
}

export class BattleRoom {
  constructor(state) {
    this.storage = state.storage;
    this.swept = 0;
    this.ips = new Map(); // ip -> new votes today
  }

  // A pair not drawn since the list last ran out. "used" holds their names, so editing the list keeps what was drawn.
  async draw(day) {
    let used = await this.storage.get("used");
    used ||= [...(await this.storage.list({ prefix: "d:", end: "d:~", limit: 16 })).values()].map((r) => `${r.a}|${r.b}`);
    let left = PAIRS.filter(([a, b]) => !used.includes(`${a}|${b}`));
    if (!left.length) {
      const yesterday = await this.storage.get(`d:${day - 1}`);
      used = [];
      left = PAIRS.filter(([a, b]) => a !== yesterday?.a || b !== yesterday?.b);
    }
    const [a, b] = left[crypto.getRandomValues(new Uint32Array(1))[0] % left.length];
    await this.storage.put("used", [...used, `${a}|${b}`]);
    return { a, b, va: 0, vb: 0 };
  }

  // Today's record, made on the day's first request (so a new list of pairs never changes a day under way).
  async today(day) {
    let rec = await this.storage.get(`d:${day}`);
    if (!rec) {
      rec = await this.draw(day);
      await this.storage.put(`d:${day}`, rec);
    }
    if (this.swept !== day) {
      this.swept = day;
      this.ips.clear();
      await this.sweep("v:", `v:${day}:`);
      await this.sweep("d:", `d:${day - HISTORY_DAYS}`);
    }
    return rec;
  }

  async sweep(prefix, end) {
    for (;;) {
      const old = await this.storage.list({ prefix, end, limit: 128 });
      if (!old.size) return;
      await this.storage.delete([...old.keys()]);
    }
  }

  async reply(now, id) {
    const day = dayOf(now);
    const rec = await this.today(day);
    const lines = ["pokev-battle\t1", `today\t${day}\t${secondsLeft(now)}\t${rec.a}\t${rec.b}`];
    const mine = id ? await this.storage.get(`v:${day}:${id}`) : undefined;
    if (mine) lines.push(`mine\t${mine}\t${rec.va}\t${rec.vb}`);
    for (let d = day - 1; d >= day - HISTORY_DAYS; d--) {
      const p = await this.storage.get(`d:${d}`);
      if (p && p.va + p.vb > 0) lines.push(`past\t${d}\t${p.va}\t${p.vb}\t${p.a}\t${p.b}`);
    }
    return new Response(lines.join("\n") + "\n", {
      headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" },
    });
  }

  async fetch(request, now = Date.now()) {
    const url = new URL(request.url);
    const vote = url.pathname === "/battle/vote";
    if (request.method !== "POST" || (!vote && url.pathname !== "/battle/state")) {
      return new Response("not found", { status: 404 });
    }
    let data;
    try {
      data = await request.json();
    } catch {
      return new Response("invalid json", { status: 400 });
    }
    const id = typeof data?.id === "string" && ID_RE.test(data.id) ? data.id : "";
    if (vote) {
      const choice = data?.choice === 1 || data?.choice === 2 ? data.choice : 0;
      if (!id || !choice) return new Response("invalid payload", { status: 400 });
      const day = dayOf(now);
      const rec = await this.today(day);
      if (data.day === day && !(await this.storage.get(`v:${day}:${id}`))) {
        const ip = request.headers.get("cf-connecting-ip") || "";
        const n = this.ips.get(ip) || 0;
        if (n >= NEW_VOTES_PER_IP) return new Response("too many votes", { status: 429 });
        this.ips.set(ip, n + 1);
        if (choice === 1) rec.va++;
        else rec.vb++;
        await this.storage.put({ [`d:${day}`]: rec, [`v:${day}:${id}`]: choice });
      }
    }
    return this.reply(now, id);
  }
}
