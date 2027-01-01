// The start screen's Pokémon page, without its drawing: what zaimport --pokemon answers (JSON, tools/zaimport/
// PokemonEditEngine.cs) and the edits sent back. No ImGui, no SDL: tested alone (tools/test_pokemon_tab.py).
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace pk {

struct Json {
    enum Type { NUL, BOOL, NUM, STR, ARR, OBJ } type = NUL;
    double num = 0;
    std::string str;
    std::vector<Json> items;                // ARR, and OBJ's values
    std::vector<std::string> names;         // OBJ
    const Json &operator[](const char *k) const {
        static const Json none;
        for (size_t i = 0; i < names.size(); i++)
            if (names[i] == k) return items[i];
        return none;
    }
    int i(int def = 0) const { return type == NUM && num >= -2147483648.0 && num <= 2147483647.0 ? (int)num : def; }
    bool b() const { return type == BOOL && num != 0; }
};

struct JsonReader {
    const char *p, *end;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    bool lit(const char *t) {
        size_t n = strlen(t);
        if ((size_t)(end - p) < n || memcmp(p, t, n)) return false;
        p += n;
        return true;
    }
    static void utf8(std::string &o, uint32_t c) {
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) o += (char)(0xC0 | c >> 6), o += (char)(0x80 | (c & 63));
        else if (c < 0x10000) o += (char)(0xE0 | c >> 12), o += (char)(0x80 | (c >> 6 & 63)), o += (char)(0x80 | (c & 63));
        else o += (char)(0xF0 | c >> 18), o += (char)(0x80 | (c >> 12 & 63)), o += (char)(0x80 | (c >> 6 & 63)), o += (char)(0x80 | (c & 63));
    }
    bool hex4(uint32_t &v) {
        if (end - p < 4) return false;
        v = 0;
        for (int k = 0; k < 4; k++) {
            char c = *p++;
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            v = v << 4 | (uint32_t)d;
        }
        return true;
    }
    bool string(std::string &o) {
        if (p >= end || *p != '"') return false;
        for (p++; p < end && *p != '"';) {
            if ((unsigned char)*p < 0x20) return false;
            if (*p != '\\') { o += *p++; continue; }
            if (++p >= end) return false;
            char c = *p++;
            switch (c) {
            case 'n': o += '\n'; break;
            case 't': o += '\t'; break;
            case 'r': o += '\r'; break;
            case 'b': o += '\b'; break;
            case 'f': o += '\f'; break;
            case '"': case '\\': case '/': o += c; break;
            case 'u': {
                uint32_t v, w;
                if (!hex4(v)) return false;
                if (v >= 0xD800 && v < 0xDC00) {
                    if (!lit("\\u") || !hex4(w) || w < 0xDC00 || w > 0xDFFF) return false;
                    v = 0x10000 + ((v - 0xD800) << 10) + (w - 0xDC00);
                }
                utf8(o, v);
                break;
            }
            default: return false;
            }
        }
        if (p >= end) return false;
        p++;
        return true;
    }
    bool value(Json &v, int depth) {
        if (depth > 16) return false;
        ws();
        if (p >= end) return false;
        if (*p == '"') return v.type = Json::STR, string(v.str);
        if (lit("true")) return v.type = Json::BOOL, v.num = 1, true;
        if (lit("false")) return v.type = Json::BOOL, true;
        if (lit("null")) return true;
        if (*p == '[' || *p == '{') {
            bool obj = *p == '{';
            char close = obj ? '}' : ']';
            v.type = obj ? Json::OBJ : Json::ARR;
            p++, ws();
            if (p < end && *p == close) return p++, true;
            for (;;) {
                if (obj) {
                    std::string k;
                    ws();
                    if (!string(k)) return false;
                    ws();
                    if (p >= end || *p++ != ':') return false;
                    v.names.push_back(k);
                }
                v.items.emplace_back();
                if (!value(v.items.back(), depth + 1)) return false;
                ws();
                if (p >= end) return false;
                char c = *p++;
                if (c == close) return true;
                if (c != ',') return false;
            }
        }
        const char *a = p;
        while (p < end && ((*p >= '0' && *p <= '9') || strchr("+-.eE", *p))) p++;
        if (p == a) return false;
        std::string t(a, p);
        char *e;
        v.type = Json::NUM, v.num = strtod(t.c_str(), &e);
        return !*e;
    }
};
static inline bool json_parse(const std::string &s, Json &out) {
    JsonReader r{s.data(), s.data() + s.size()};
    out = Json();
    if (!r.value(out, 0)) return false;
    r.ws();
    return r.p == r.end;
}

struct Named {
    int id;
    std::string name;
    int type = -1, pp = 0, category = -1;  // (moves only; category: 0 status, 1 physical, 2 special)
    std::string group{};                   // (lists: a heading before the first of each)
    bool bad = false;                      // (lists: marked, a move it can't have)
};
// for searching and sorting: lower case, Latin-1 letters without their accents ("Flabébé": "flabebe")
static inline std::string fold(const std::string &s) {
    static const char *const L = "aaaaaaaceeeeiiiidnooooo*ouuuuypsaaaaaaaceeeeiiiidnooooo/ouuuuypy";  // (U+00C0 to U+00FF)
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i], d = i + 1 < s.size() ? (unsigned char)s[i + 1] : 0;
        if (c == 0xC3 && d >= 0x80 && d <= 0xBF) o += L[d - 0x80], i++;
        else o += c >= 'A' && c <= 'Z' ? (char)(c + 32) : (char)c;
    }
    return o;
}
struct Catalog {
    std::vector<Named> species, moves, items, abilities, natures, types, balls;
    bool ok() const { return !moves.empty() && !items.empty() && natures.size() == 25; }
};
static inline const Named *entry_of(const std::vector<Named> &v, int id) {
    for (auto &n : v)
        if (n.id == id) return &n;
    return NULL;
}
static inline const char *name_of(const std::vector<Named> &v, int id) {
    const Named *n = entry_of(v, id);
    return n ? n->name.c_str() : NULL;
}

// what the page can change
struct Values {
    std::string nickname;
    int level = 1, nature = 0, stat_nature = 0, ability_slot = 0, item = 0, tera = 0, ball = 0, gender = 2;
    int ivs[6] = {}, evs[6] = {}, moves[4] = {};
    bool shiny = false;
};
static inline bool same(const int *a, const int *b, int n) { return !memcmp(a, b, sizeof *a * (size_t)n); }
static inline bool operator==(const Values &a, const Values &b) {
    return a.nickname == b.nickname && a.level == b.level && a.nature == b.nature && a.stat_nature == b.stat_nature &&
           a.ability_slot == b.ability_slot && a.item == b.item && a.tera == b.tera && a.ball == b.ball &&
           a.gender == b.gender && a.shiny == b.shiny &&
           same(a.ivs, b.ivs, 6) && same(a.evs, b.evs, 6) && same(a.moves, b.moves, 4);
}

struct Mon {
    int box = 0, slot = 0, species = 0, form = 0, gender = 0, max_nickname = 12;
    std::string fingerprint, name, trainer;
    bool egg = false, locked = false, legal = false, tera_editable = false, gender_editable = false;
    bool has_base_stats = false;
    bool unknown_origin = false;  // (not legal, only because the original game has no such encounter)
    int met_level = 0;
    std::string met_place;
    int abilities[3] = {}, stats[6] = {}, base_stats[6] = {};
    std::vector<std::string> issues;
    std::vector<int> legal_moves, types;
    Values v;
    bool can_learn(int move) const {
        for (int k : legal_moves)
            if (k == move) return true;
        return false;
    }
};
struct Save {
    int boxes = 0, slots = 0;
    std::vector<std::string> box_names;
    std::vector<Mon> mons;
    const Mon *at(int box, int slot) const {
        for (auto &m : mons)
            if (m.box == box && m.slot == slot) return &m;
        return NULL;
    }
};

// what the page looks for among all the Pokémon
struct Find {
    std::string text;               // (in the species' name or the nickname; folded)
    bool shiny = false, illegal = false;
    bool on() const { return !text.empty() || shiny || illegal; }
};
// A Pokémon being edited is found by what it was as well as by what it is now, so it doesn't vanish while it is changed.
// edited, preview: NULL without edits
static inline bool found(const Find &f, const Mon &m, const Values *edited, const Mon *preview) {
    if (f.shiny && (m.egg || !(m.v.shiny || (edited && edited->shiny)))) return false;
    if (f.illegal && (m.egg || (m.legal && !(preview && !preview->legal)))) return false;
    if (f.text.empty()) return true;
    auto has = [&](const std::string &s) { return fold(s).find(f.text) != std::string::npos; };
    if (m.egg) return has("Egg") || has("Ovo");  // (what is in it stays a surprise)
    return has(m.name) || has(m.v.nickname) || (edited && has(edited->nickname));
}

static inline bool read_ints(const Json &j, int *out, int n) {
    if (j.type != Json::ARR || (int)j.items.size() != n) return false;
    for (int k = 0; k < n; k++) out[k] = j.items[(size_t)k].i();
    return true;
}
static inline bool read_mon(const Json &j, Mon &m) {
    m.box = j["box"].i(-9), m.slot = j["slot"].i(-1), m.species = j["species"].i(), m.form = j["form"].i(), m.gender = j["gender"].i(2);
    m.fingerprint = j["fingerprint"].str, m.name = j["name"].str, m.trainer = j["trainer"].str;
    m.egg = j["egg"].b(), m.locked = j["locked"].b(), m.legal = j["legal"].b(), m.tera_editable = j["teraEditable"].b();
    m.gender_editable = j["genderEditable"].b();
    m.max_nickname = j["maxNickname"].i(12);
    for (auto &a : j["abilities"].items) {
        int s = a["slot"].i(-1);
        if (s >= 0 && s < 3) m.abilities[s] = a["id"].i();
    }
    for (auto &i : j["issues"].items) m.issues.push_back(i.str);
    for (auto &i : j["legalMoves"].items) m.legal_moves.push_back(i.i());
    for (auto &i : j["types"].items) m.types.push_back(i.i(-1));
    Values &v = m.v;
    v.nickname = j["nickname"].str, v.level = j["level"].i(), v.nature = j["nature"].i(), v.stat_nature = j["statNature"].i();
    v.ability_slot = j["abilitySlot"].i(), v.item = j["heldItem"].i(), v.tera = j["teraType"].i(), v.ball = j["ball"].i();
    v.gender = m.gender;
    v.shiny = j["shiny"].b();
    m.unknown_origin = j["unknownOrigin"].b(), m.met_level = j["metLevel"].i(), m.met_place = j["metPlace"].str;
    m.has_base_stats = read_ints(j["baseStats"], m.base_stats, 6);
    return m.box >= -1 && m.slot >= 0 && m.species > 0 && !m.fingerprint.empty() && read_ints(j["ivs"], v.ivs, 6) &&
           read_ints(j["evs"], v.evs, 6) && read_ints(j["moves"], v.moves, 4) && read_ints(j["stats"], m.stats, 6);
}
static inline bool read_mons(const Json &j, std::vector<Mon> &out) {
    out.clear();
    if (j.type != Json::ARR) return false;
    for (auto &i : j.items) {
        out.emplace_back();
        if (!read_mon(i, out.back())) return false;
    }
    return true;
}
static inline bool read_save(const Json &j, Save &s) {
    s = Save();
    s.boxes = j["boxes"].i(), s.slots = j["slotsPerBox"].i();
    for (auto &n : j["boxNames"].items) s.box_names.push_back(n.str);
    return j["ok"].b() && s.boxes > 0 && s.boxes <= 64 && s.slots == 30 && (int)s.box_names.size() == s.boxes &&
           read_mons(j["pokemon"], s.mons);
}
static inline bool read_catalog(const Json &j, Catalog &c) {
    struct { const char *k; std::vector<Named> *v; } f[] = {{"species", &c.species}, {"moves", &c.moves}, {"items", &c.items},
        {"abilities", &c.abilities}, {"natures", &c.natures}, {"types", &c.types}, {"balls", &c.balls}};
    for (auto &e : f) {
        e.v->clear();
        for (auto &i : j[e.k].items) e.v->push_back({i["id"].i(), i["name"].str, i["type"].i(-1), i["pp"].i(), i["category"].i(-1)});
    }
    std::sort(c.moves.begin(), c.moves.end(), [](const Named &a, const Named &b) { return fold(a.name) < fold(b.name); });
    return j["ok"].b() && c.ok();
}

// zaimport --gift: what each wonder card (.wc9) or Pokémon file (.pk9, .pk*) adds
struct GiftItem { std::string name; int quantity = 0, added = 0; };
struct Gift {
    std::string file, name, from;  // (from: the format a Pokémon file was converted from, "pk8")
    std::vector<std::string> issues;  // why PKHeX says it isn't legal
    bool item_removed = false;
    bool pokemon = false, shiny = false, caught_before = false, caught_after = false, legal = true;
    int level = 0, box = -1, slot = -1;
    std::vector<GiftItem> items;
};
static inline bool read_gifts(const Json &j, std::vector<Gift> &out) {
    out.clear();
    for (auto &i : j["gifts"].items) {
        Gift g;
        g.file = i["file"].str, g.name = i["name"].str, g.pokemon = i["kind"].str == "pokemon", g.shiny = i["shiny"].b();
        g.caught_before = i["dexCaughtBefore"].b(), g.caught_after = i["dexCaughtAfter"].b(), g.legal = i["legal"].b();
        g.level = i["level"].i(), g.box = i["box"].i(-1), g.slot = i["slot"].i(-1);  // (box -1: the party)
        g.from = i["from"].str, g.item_removed = i["itemRemoved"].b();
        for (auto &t : i["issues"].items) g.issues.push_back(t.str);
        for (auto &t : i["items"].items) g.items.push_back({t["name"].str, t["quantity"].i(), t["added"].i()});
        if (g.pokemon ? g.name.empty() || g.box < -1 || g.slot < 0 : g.items.empty()) return false;
        out.push_back(g);
    }
    return j["ok"].b() && !out.empty();
}

static inline std::string quoted(const std::string &s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\', o += c;
        else if ((unsigned char)c < 0x20) {
            char b[8];
            snprintf(b, sizeof b, "\\u%04x", c);
            o += b;
        } else o += c;
    }
    return o + "\"";
}
// one edit: the slot, the fingerprint it was listed with, and only the values that changed
static inline std::string edit_json(const Mon &m, const Values &v) {
    std::string set;
    auto key = [&](const char *k) { set += (set.empty() ? "\"" : ", \"") + std::string(k) + "\": "; };
    auto num = [&](const char *k, int now, int was) { if (now != was) key(k), set += std::to_string(now); };
    auto list = [&](const char *k, const int *now, const int *was, int n) {
        if (same(now, was, n)) return;
        key(k);
        for (int i = 0; i < n; i++) set += (i ? ", " : "[") + std::to_string(now[i]);
        set += "]";
    };
    const Values &o = m.v;
    if (v.nickname != o.nickname) key("nickname"), set += quoted(v.nickname);
    num("level", v.level, o.level);
    num("nature", v.nature, o.nature);
    // (the helper moves an equal stat nature along with the nature: with a new nature, always say which one is meant)
    if (v.nature != o.nature || v.stat_nature != o.stat_nature) key("statNature"), set += std::to_string(v.stat_nature);
    num("abilitySlot", v.ability_slot, o.ability_slot);
    list("ivs", v.ivs, o.ivs, 6);
    list("evs", v.evs, o.evs, 6);
    list("moves", v.moves, o.moves, 4);
    num("heldItem", v.item, o.item);
    num("teraType", v.tera, o.tera);
    if (v.shiny != o.shiny) key("shiny"), set += v.shiny ? "true" : "false";
    num("ball", v.ball, o.ball);
    num("gender", v.gender, o.gender);
    return "{\"box\": " + std::to_string(m.box) + ", \"slot\": " + std::to_string(m.slot) + ", \"fingerprint\": " +
           quoted(m.fingerprint) + ", \"set\": {" + set + "}}";
}

// ---- natures. Stats here go HP, Atk, Def, SpA, SpD, Spe; a nature's number is raised * 5 + lowered, in the game's order
// (Atk, Def, Spe, SpA, SpD), the same one twice being no change
static const char *const STAT_NAMES[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};
static inline int nature_up(int n) { static const int S[5] = {1, 2, 5, 3, 4}; return n < 0 || n > 24 || n / 5 == n % 5 ? 0 : S[n / 5]; }
static inline int nature_down(int n) { static const int S[5] = {1, 2, 5, 3, 4}; return n < 0 || n > 24 || n / 5 == n % 5 ? 0 : S[n % 5]; }
static inline std::string nature_label(const Named &n, const char *const *stats = STAT_NAMES) {  // "Modest (+SpA/-Atk)"
    if (!nature_up(n.id)) return n.name;
    return n.name + " (+" + stats[nature_up(n.id)] + "/-" + stats[nature_down(n.id)] + ")";
}
// The natures to choose for the stats: by what they raise, then by what they lower (Atk, Def, SpA, SpD, Spe), the neutral
// ones last.
static inline std::vector<Named> nature_choices(std::vector<Named> v) {
    auto key = [](const Named &n) { return nature_up(n.id) ? nature_up(n.id) * 10 + nature_down(n.id) : 100; };
    std::stable_sort(v.begin(), v.end(), [&](const Named &a, const Named &b) { return key(a) < key(b); });
    return v;
}
// The nature by birth that goes with a nature chosen for the stats: the Pokémon's `own`, as a mint leaves it. There is no
// mint for a neutral nature other than Serious: the Pokémon has to be of that nature itself (PKHeX: not legal otherwise).
static inline int nature_by_birth(int chosen, int own) {
    return nature_up(chosen) || chosen == 12 ? own : chosen;
}
static inline std::vector<Named> by_name(std::vector<Named> v) {
    std::stable_sort(v.begin(), v.end(), [](const Named &a, const Named &b) { return fold(a.name) < fold(b.name); });
    return v;
}
// A click on a stat (1-5): the nature that raises it (or lowers it), the other half kept. On the half that is already
// there: no change at all (Serious, the one neutral mint). The other half taken: they swap. From a neutral one: against
// Atk, or SpA for Atk itself.
static inline int nature_click(int n, int stat, bool raise) {
    static const int N[6] = {-1, 0, 1, 3, 4, 2};
    int up = nature_up(n), down = nature_down(n);
    int &mine = raise ? up : down, &other = raise ? down : up;
    if (stat < 1 || stat > 5) return n;
    if (mine == stat) return 12;
    if (other == stat) other = mine;
    else if (!other) other = stat == 1 ? 3 : 1;
    mine = stat;
    return N[up] * 5 + N[down];
}
// the most a stat's EVs can be with the others as they are
static inline int ev_cap(const int *evs, int k) {
    int left = 510;
    for (int i = 0; i < 6; i++)
        if (i != k) left -= evs[i];
    return left < 0 ? 0 : left > 252 ? 252 : left;
}
// Smogon-style EV slider helpers: 0..63 units (each unit = 4 EVs, max 127 effective units = 508 EVs).
// Never silently round or discard existing non-multiple-of-4 EVs until the user moves that stat's slider.
static constexpr int EV_SLIDER_MAX = 63;        // 63 * 4 = 252 EVs per stat
static constexpr int EV_SLIDER_BUDGET = 127;    // 127 * 4 = 508 effective distributable EVs
static constexpr int EV_LEGAL_MAX_TOTAL = 510;  // Pokémon SV hard total cap

static inline int ev_to_slider(int ev) {
    if (ev <= 0) return 0;
    if (ev >= 252) return EV_SLIDER_MAX;
    return ev / 4;
}
static inline int slider_to_ev(int step) {
    if (step <= 0) return 0;
    if (step >= EV_SLIDER_MAX) return 252;
    return step * 4;
}
static inline int ev_total(const int *evs) {
    int sum = 0;
    for (int i = 0; i < 6; i++) sum += evs[i];
    return sum;
}
static inline bool ev_is_valid(const int *evs) {
    int sum = 0;
    for (int i = 0; i < 6; i++) {
        if (evs[i] < 0 || evs[i] > 252) return false;
        sum += evs[i];
    }
    return sum <= EV_LEGAL_MAX_TOTAL;
}
static inline bool ev_has_non_multiple_of_4(const int *evs) {
    for (int i = 0; i < 6; i++)
        if ((evs[i] % 4) != 0) return true;
    return false;
}
// Highest slider unit (0..63) stat k can move to without exceeding the legal 510 EV total.
// For pure multiple-of-4 distributions this naturally caps total slider allocation at 127 units (508 EVs).
static inline int ev_slider_max_step(const int *evs, int k) {
    return ev_to_slider(ev_cap(evs, k));
}
// Applies a user-requested slider step for stat k. Returns true only when evs[k] actually changes;
// if the clamped step matches ev_to_slider(evs[k]), an existing non-multiple-of-4 EV is preserved untouched.
static inline bool ev_apply_slider_step(int *evs, int k, int desired_step) {
    if (k < 0 || k >= 6) return false;
    const int max_step = ev_slider_max_step(evs, k);
    const int clamped = desired_step < 0 ? 0 : desired_step > max_step ? max_step : desired_step;
    if (clamped == ev_to_slider(evs[k])) return false;
    evs[k] = slider_to_ev(clamped);
    return true;
}
// Remaining effective EV budget available in 4-EV increments (0..508).
static inline int ev_remaining_effective(const int *evs) {
    const int left = EV_LEGAL_MAX_TOTAL - ev_total(evs);
    return left < 4 ? 0 : (left / 4) * 4;
}

}  // namespace pk
