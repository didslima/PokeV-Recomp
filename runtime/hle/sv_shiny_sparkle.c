// Pokémon Scarlet / Violet 4.0.0: a sparkle over a wild shiny Pokémon (issue #205; settings sv_shiny_sparkle, env
// LARECOMP_SV_SHINY_SPARKLE=1/0 goes first; F1 > Cheats, off by default).
//
// The game's emote bubbles (the "!" and "?" over a character) are effect objects that follow their actor, made by name
// from a small template (world/obj_template/parts/event/hukidashi_icon/<name>_/) that names a particle file. Ours is a
// bubble of its own, BUBBLE, whose template (made from the player's files, tools/za/sv_shiny_sparkle.py, laid over the
// packs) names the Tera crystals' sparkle: no game emote is changed, and no mod's effect is used (the idea of a bubble
// for it is Pokémon Compass's).
//
// The scripts make a wild Pokémon in C4EE52E49562F8277.F1F898BC7EF999A29(self, data): its actor in register 2, the
// Pokémon built over it in register 4. Both are read there, after any C function called under that method
// (sv_move_arrival.c's hook). In the next frame's script hook (framepace.c rt_sv_lua_call) the Pokémon's own parameters
// say whether it is shiny (its comp:f689968B2():fA284DF88()), and
// the game's bubble function is called for it. Nothing recompiled. With Pokémon Compass on (its own scripts, another
// method there, and its own sparkle) this never triggers. `[sparkle]` log lines.
#include "../rt.h"
#include "../settings.h"
#include "sv_shiny_sparkle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SPAWN_LD 133078u  // the method's linedefined
#define SPAWN_SIZECODE 91u
#define SPAWN_PC_MADE 43  // registers 2 and 4 are set from here
#define DEPTH 8
#define QUEUE 32
#define TRIES 4           // frames an actor is looked at before its component is given up on
#define LOADING 150       // and tried before its bubble is (ours is loaded on the first shiny of the game)
#define BUBBLE 737        // our place in the scripts' list of bubble names (the game's own end below 40)
#define NAME "pokevs"     // our bubble's name (short: its bytes are string.char's arguments)
#define SIZE 0.44         // of the effect's own size (chosen in game)

typedef struct { uint64_t v, tag; } LuaValue;
const uint8_t *rt_lua_find(uint64_t t, const char *name);    // framepace.c
const uint8_t *rt_lua_method(uint64_t t, const char *name);  // (framepace.c: through the metatables)
bool rt_sv_lua_run(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *out);  // sv_prologue.c

// ---- the templates

#define TEMPLATE SV_SPARKLE_DIR "/romfs/world/obj_template/parts/event/hukidashi_icon/" NAME "_/" NAME "_%d.trsot"

bool sv_sparkle_made(void) {
    FILE *f = fopen(SV_SPARKLE_DIR "/.made", "r");
    bool made = f && fgetc(f) == '1';
    if (f) fclose(f);
    for (int i = 0; made && i < 2; i++) {
        char p[256];
        snprintf(p, sizeof p, TEMPLATE, i);
        f = fopen(p, "rb");
        made = f != NULL;
        if (f) fclose(f);
    }
    return made;
}

// Laid over the packs whenever made, with the option on or off (two new files nothing else reads), so that the menu's
// toggle works at once.
const char *sv_sparkle_layer(void) { return sv_sparkle_made() ? SV_SPARKLE_DIR "/romfs" : NULL; }

// ---- the actors

static struct { LuaValue actor, pokemon; int tries; } g_queue[QUEUE];  // (the scripts' thread's alone, all of it)
static int g_queued;
static uint64_t g_last;  // the last actor done with

static uint64_t rd64(uint64_t a) { return *(const uint64_t *)(uintptr_t)a; }

static bool on(void) {
    const char *e = getenv("LARECOMP_SV_SHINY_SPARKLE");
    return e && *e ? e[0] == '1' && !e[1] : g_settings.sv_shiny_sparkle;
}

// The method's frame at or above the C function's caller (its own calls go through other Lua functions first).
void sv_shiny_sparkle_call(uint64_t L, uint64_t ci) {
    (void)L;
    if (!on()) return;
    uint64_t up = rd64(ci + 0x10);
    for (int depth = 0; up && depth < DEPTH; depth++, up = rd64(up + 0x10)) {
        if (*(const uint16_t *)(uintptr_t)(up + 0x3e) & 2) continue;  // (a C function's frame)
        uint64_t func = rd64(up);
        if ((*(const uint8_t *)(uintptr_t)(func + 8) & 0x3f) != 6) continue;  // (a Lua closure)
        uint64_t p = rd64(rd64(func) + 0x18);
        if (*(const uint32_t *)(uintptr_t)(p + 0x2c) != SPAWN_LD || *(const uint32_t *)(uintptr_t)(p + 0x18) != SPAWN_SIZECODE)
            continue;
        int64_t pc = (int64_t)(rd64(up + 0x20) - rd64(p + 0x40)) / 4 - 1;
        const uint8_t *obj = (const uint8_t *)(uintptr_t)(func + 16 * 3);   // (register 2: the actor)
        const uint8_t *made = (const uint8_t *)(uintptr_t)(func + 16 * 5);  // (register 4: the Pokémon)
        if (pc < SPAWN_PC_MADE || (obj[8] & 0x0f) != 7 || (made[8] & 0x0f) != 5) return;  // (an object of the game's; a table)
        LuaValue v = {0, 0}, pokemon = {0, 0};
        memcpy(&v, obj, 9);
        memcpy(&pokemon, made, 9);
        if (v.v == g_last) return;
        for (int i = 0; i < g_queued; i++) if (g_queue[i].actor.v == v.v) return;
        if (g_queued < QUEUE) g_queue[g_queued].actor = v, g_queue[g_queued].pokemon = pokemon, g_queue[g_queued++].tries = 0;
        return;
    }
}

bool rt_sv_shiny_sparkle_wants_scripts(void) { return g_queued > 0; }

// o.name, of a table (through its metatables) or of an object of the game's (its metatable's __index table)
static const uint8_t *member(LuaValue o, const char *name) {
    if ((o.tag & 0x0f) == 5) return rt_lua_method(o.v, name);
    if ((o.tag & 0x0f) != 7) return NULL;
    uint64_t mt = rd64(o.v + 0x18);  // (Udata: metatable)
    const uint8_t *ix = mt ? rt_lua_find(mt, "__index") : NULL;
    return ix && (ix[8] & 0x0f) == 5 ? rt_lua_method(rd64((uint64_t)(uintptr_t)ix), name) : NULL;
}

static LuaValue value(const uint8_t *v) {
    LuaValue out = {0, 0};
    if (v) memcpy(&out, v, 9);
    return out;
}

// o:name(); nil: no such method, or it failed
static LuaValue method(uint64_t L, LuaValue o, const char *name) {
    LuaValue r = {0, 0};
    const uint8_t *m = member(o, name);
    if (!m || !rt_sv_lua_run(L, m, &o, 1, &r)) r.tag = 0;
    return r;
}

// 1: shiny; 0: not; -1: the Pokémon can't be asked yet (or at all)
static int shiny(uint64_t L, LuaValue pokemon) {
    LuaValue comp = value(member(pokemon, "comp"));
    LuaValue pp = method(L, comp, "f689968B2");
    LuaValue rare = method(L, pp, "fA284DF88");
    if ((rare.tag & 0x0f) == 1) return (rare.tag & 0xff) == 0x11;  // (a boolean: true is 0x11)
    static int told;
    if (told++ < 4)
        LOG("[sparkle] asking a Pokemon failed: comp %#x, parameters %#x, answer %#x\n", (unsigned)(comp.tag & 0xff),
            (unsigned)(pp.tag & 0xff), (unsigned)(rare.tag & 0xff));
    return -1;
}

// a .. b, by the scripts' own string.gsub(a, "$", b): the host has no way to make a string but to ask for one.
static LuaValue joined(uint64_t L, const uint8_t *gsub, LuaValue end, LuaValue a, LuaValue b) {
    LuaValue in[3] = {a, end, b}, out = {0, 0};
    if (!rt_sv_lua_run(L, gsub, in, 3, &out)) out.tag = 0;
    return out;
}

// Our bubble in the scripts' list of them. The list holds the templates loaded, not their names: ours is loaded as the
// scripts load theirs, c451059A3.f5776B6C6(prefix .. name .. "_/" .. name .. ".trsot"). Once; again if the scripts
// were started anew (the list is then without it).
static bool load_bubble(uint64_t L, LuaValue globals) {
    LuaValue module = value(rt_lua_find(globals.v, "C2327240ACCAC0F06"));
    LuaValue list = value(member(module, "S25C125B12E82CF35"));
    const uint8_t *rawget = rt_lua_find(globals.v, "rawget"), *rawset = rt_lua_find(globals.v, "rawset");
    if ((list.tag & 0x0f) != 5 || !rawget || !rawset) return false;
    LuaValue at[2] = {list, {BUBBLE, 0x03}}, have = {0, 0};
    if (rt_sv_lua_run(L, rawget, at, 2, &have) && (have.tag & 0x0f) == 7) return true;
    LuaValue string = value(rt_lua_find(globals.v, "string"));
    const uint8_t *chars = member(string, "char"), *gsub = member(string, "gsub");
    const uint8_t *load = member(value(rt_lua_find(globals.v, "c451059A3")), "f5776B6C6");
    if (!chars || !gsub || !load) return false;
    static const char *const PIECE[3] = {"$", NAME, "_/"};
    LuaValue piece[3];
    for (int k = 0; k < 3; k++) {
        LuaValue c[8] = {{0, 0}};
        int n = (int)strlen(PIECE[k]);
        for (int i = 0; i < n; i++) c[i] = (LuaValue){(uint64_t)PIECE[k][i], 0x03};
        if (!rt_sv_lua_run(L, chars, c, n, &piece[k]) || (piece[k].tag & 0x0f) != 4) return false;
    }
    // (each result is on the scripts' stack no longer than until the next call reads it as an argument)
    LuaValue path = value(member(module, "S0F359F54E8031C0A"));
    path = joined(L, gsub, piece[0], path, piece[1]);
    path = joined(L, gsub, piece[0], path, piece[2]);
    path = joined(L, gsub, piece[0], path, piece[1]);
    path = joined(L, gsub, piece[0], path, value(member(module, "SE3C804F28690E25A")));
    LuaValue bubble = {0, 0};
    if ((path.tag & 0x0f) != 4 || !rt_sv_lua_run(L, load, &path, 1, &bubble) || (bubble.tag & 0x0f) != 7) return false;
    LuaValue set[3] = {list, {BUBBLE, 0x03}, bubble};
    bool ok = rt_sv_lua_run(L, rawset, set, 3, NULL);
    LOG("[sparkle] our bubble: %s\n", ok ? "loaded" : "not put in the list");
    return ok;
}

void rt_sv_shiny_sparkle_script(uint64_t L, uint64_t globals) {
    LuaValue g = {globals, 0x45};
    const uint8_t *bubble = member(value(rt_lua_find(globals, "CDCBFD50A277E546D")), "S559E290D2DFFD971");
    static int made = -1;
    if (made < 0) {
        made = sv_sparkle_made();
        if (!made) LOG("[sparkle] its files aren't made (" SV_SPARKLE_DIR ".log; the start screen makes them)\n");
    }
    int left = 0;
    for (int i = 0; i < g_queued && made && bubble; i++) {
        LuaValue actor = g_queue[i].actor;
        int is = shiny(L, g_queue[i].pokemon);
        if (is < 0 && ++g_queue[i].tries < TRIES) {
            g_queue[left++] = g_queue[i];
            continue;
        }
        g_last = actor.v;
        static int asked, rare;
        if (is >= 0 && !g_queue[i].tries && (rare += is, ++asked % 16 == 0))
            LOG("[sparkle] %d wild Pokemon asked, %d shiny\n", asked, rare);
        if (is != 1 || !load_bubble(L, g)) continue;
        // (bubble, actor, follow, size, x, y, z, loop)
        LuaValue a[8] = {{BUBBLE, 0x03}, actor, {0, 0x11}, {0, 0x13}, {0, 0x13}, {0, 0x13}, {0, 0x13}, {0, 0x11}}, r = {0, 0};
        double size = SIZE;
        memcpy(&a[3].v, &size, 8);
        bool ok = rt_sv_lua_run(L, bubble, a, 8, &r) && (r.tag & 0x0f) == 7;
        if (!ok && ++g_queue[i].tries < LOADING) {  // (still loading)
            g_queue[left++] = g_queue[i];
            continue;
        }
        static int told;
        if (told++ < 16)
            LOG("[sparkle] over a wild shiny Pokemon: %s (%d tries)\n", ok ? "ok" : "the game made none", g_queue[i].tries + 1);
    }
    g_queued = left;
}
