// Pokémon Scarlet / Violet 4.0.0: Area Zero's second legendary Pokémon (the event sub_018: Koraidon in Scarlet, Miraidon in
// Violet) once more as the other game's, after the player has caught this game's. A PROTOTYPE, off by default
// (the start screen's Enhancements page, or LARECOMP_SV_OPPOSITE_LEGENDARY=1). That the other one was caught: sv_opposite_save.c.
//
// The event is one for both games. Two things tell them apart, and both are changed for this event alone:
//   its scripts ask "is this Scarlet?" twice (sv_cross_version.c ASKERS: the battle, camera, cry, texts)
//   the scene with the Pokémon standing there is sub_018_pre_start_0 (Scarlet) or _1 (Violet): the same file but for the
//     species, written twice. The game picks one by the version, reads it once with the area and makes its objects from it
//     then (changing it later does nothing: tried). So the file is laid over the packs' (services/fs.c, as the Battle
//     Tower's trainers), and the species changed in what the game has just read.
// So which of the two stands there is settled as that file is read, and the game keeps it from then on (walking into a
// station, or out of Area Zero and back, reads nothing: seen). The other one is there once the save is loaded with this
// game's own caught: after it was caught, not before the game is started again. And never both: this game's own comes only
// while it isn't caught.
//
// WHAT THE SAVE HOLDS, and why the event is not simply started over. An event's state (None, Start, InProgress, End) is save
// data (EventSystem_Event_sub_018_CurrentState). The game shows this one again after a lost battle by putting it back to
// InProgress. Were that done for one already caught, a save made then would have this game's own legendary back, with
// this option off or in another copy of the game: a second one of the same. So the state stays End throughout: the scene
// alone is opened again, by the game's own function (S461ACB8B9D0FD808), and the function under it that would write the
// state (REOPEN_LINE; also called after a lost battle) is told that there is nothing to write. FEVT_SUB_018_CAPTURED is only
// looked at (the event itself writes it again when the other one is caught: true over true). For the same reason talking to
// the Pokémon would start nothing (its event is over): the two functions that ask then (TALK) are told otherwise, while the
// other one stands there. With the option off, at any moment, a save has what the game made of it: End and caught, nobody
// there.
//
// A save has no place for "the other one was caught too": a file next to it has (sv_opposite_save.c), written once the game
// has saved the Pokémon. Until then it is remembered here: the game stopped without saving, the Pokémon is gone too, and
// the next start has it there again.
// Nor is it there for a player who has one already, however they came by it (sv_opposite_save_owned: a trade, HOME, or a save that
// was played in the other game, whose own event gave it): the event isn't to give a second.
// Knocked out, or the battle lost, it is back when the player has been out of Area Zero (the game does this for its own by the
// state and the flag, which are both past it here).
#include "../hle.h"
#include "../rt.h"
#include "enhancements.h"
#include "sv_opposite_legendary.h"
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define EVENT "sub_018"
#define CAUGHT "FEVT_SUB_018_CAPTURED"
#define SCENE "world/scene/parts/event/event_scenario/sub_scenario/sub_018_/sub_018_pre_start_"  // + 0 or 1, .trsog
#define SCENE_SIZE 5644u
static const uint64_t SCENE_FNV[2] = {0xcf60d765a1640626ull, 0x1bc700ced7339d96ull};  // (FNV-1a 64 of 4.0.0's two)
static const uint32_t SPECIES_AT[2] = {152, 2094};
static const uint8_t SPECIES_LOW[2] = {0xe6, 0xe7};  // 998 Koraidon, 999 Miraidon (0x3e6, 0x3e7)

#define STATE_FN 0x700193ffb0ull  // an event progress's f67841428(i): the state's name
#define SET_FLAG_FN 0x70010123a0ull  // c37452BA0.f4BEF3427(name, value)
#define REOPEN_LINE 35606  // C9AA363B3CCC264AA.S96EA28F400597FA0(event) (main)
#define REOPEN_SIZE 118
#define EVENT_LINE 140598  // C2B2685516D62036E.FD8D5F3745B4B5174 (main_dynamic), the event itself
#define EVENT_SIZE 589
#define EVENT_FLAG_PC 355
// Who asks whether the event is over when the player talks to the Pokémon: the function that asks the state, and the one that
// asked it, at pc (main)
static const struct { uint32_t line, size, by_line, by_size; int by_pc; } TALK[] = {
    {35497, 33, 239965, 83, 75},  // SE7175DE65882221F "is it active?": the scripts of someone in the field, the first active one
    {35473, 24, 74555, 52, 38},   // SA5B8258582A90EF3 "is it over?": C0D02CEE5FD6D6D49.F239C282ED3F82676, may the script start
};
#define LUA_TABLE 0x45
#define LUA_STRING 0x44
#define LUA_CLOSURE 0x46
#define LUA_TRUE 0x11
#define LOOK_EVERY 8   // frames
#define STEADY 8       // looks in a row that find the area loaded and no event running, before the scene is opened

typedef struct { uint64_t v, tag; } LuaValue;
const uint8_t *rt_lua_find(uint64_t t, const char *name);  // framepace.c
bool rt_lua_ask(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *res, int nres);  // sv_event_wait.c

enum { NO_MODEL, OWN, OTHER };
void sv_opposite_save_caught(void);  // sv_opposite_save.c (its lock is taken under this one's, never the other way round)
bool sv_opposite_save_has(void), sv_opposite_save_owned(void);
// The file is read on the game's loader threads, the rest runs on the scripts' one.
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    bool on;         // the option, and its file is there (settled when the RomFS is indexed: never changes while the game runs)
    bool caught;     // this game's own, in the save being played: its flag and its event's state both say so
    bool done;       // the other one, since this save was loaded (before: sv_opposite_save_has)
    bool event;      // the event as it began last is the other one's: to its end, whatever is read meanwhile
    int model;       // who stands in the scene as it was read last
    uint32_t reads, opened;  // how often it was read; the read the scene was last opened for (0: never)
    uint64_t save;   // the events' table: a new one with every save loaded
    int steady;
} s;
static uint32_t g_look;
RT_ON_RESET(sv_opposite_reset) { memset(&s, 0, sizeof s), g_look = 0; }
// (under the lock) nobody is to stand there any more: it was caught, or the player has one
static bool done(void) { return s.done || sv_opposite_save_has() || sv_opposite_save_owned(); }

static uint64_t rd64(uint64_t a) { return *(const uint64_t *)(uintptr_t)a; }
static uint32_t rd32(uint64_t a) { return *(const uint32_t *)(uintptr_t)a; }

// ---- the scene's file (services/fs.c)
static uint64_t fnv(const uint8_t *d, uint64_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint64_t i = 0; i < n; i++) h = (h ^ d[i]) * 0x100000001b3ull;
    return h;
}

// Is this game's scene file there? (all of it, and the game's own: the game would get a damaged one in place of its good one)
SvOppositeScene sv_opposite_scene_made(const char *slot) {
    int own = !strcmp(slot, "violet");
    uint8_t d[SCENE_SIZE + 1];
    char p[256];
    bool made = false;
    snprintf(p, sizeof p, SV_OPPOSITE_DIR "/%s/.made", slot);
    FILE *f = fopen(p, "r");
    if (f) made = fgetc(f) == '1', fclose(f);
    snprintf(p, sizeof p, SV_OPPOSITE_DIR "/%s/romfs/" SCENE "%d.trsog", slot, own);
    f = made ? fopen(p, "rb") : NULL;
    if (!f) return SV_OPPOSITE_NOT_MADE;
    made = fread(d, 1, sizeof d, f) == SCENE_SIZE && fnv(d, SCENE_SIZE) == SCENE_FNV[own];
    fclose(f);
    return made ? SV_OPPOSITE_MADE : SV_OPPOSITE_DAMAGED;
}

// The folder to lay over the game's files, or NULL: it is off, or nothing made yet (the start screen makes it:
// tools/za/sv_opposite_legendary.py)
const char *sv_opposite_layer(void) {
    extern const char *fs_game_slot(void);
    static char p[256];
    const char *slot = fs_game_slot();
    if (!rt_enhancement_on("LARECOMP_SV_OPPOSITE_LEGENDARY")) return NULL;
    SvOppositeScene scene = sv_opposite_scene_made(slot);
    bool made = scene == SV_OPPOSITE_MADE;
    LOG("[opposite] the other game's legendary in Area Zero: %s\n",
        made ? "on (a prototype)" : scene == SV_OPPOSITE_DAMAGED ? "off, its file is damaged" : "off, its file isn't made yet");
    pthread_mutex_lock(&lock);
    s.on = made;
    pthread_mutex_unlock(&lock);
    snprintf(p, sizeof p, SV_OPPOSITE_DIR "/%s/romfs", slot);
    return made ? p : NULL;
}

// The game has just read [off, off + size) of the file `path` to addr
void sv_opposite_scene_read(uint64_t addr, const char *path, uint64_t off, uint64_t size) {
    const size_t n = sizeof SCENE - 1;
    if (strncmp(path, SCENE, n) || (path[n] != '0' && path[n] != '1') || strcmp(path + n + 1, ".trsog")) return;
    int own = path[n] - '0';
    uint8_t *d = (uint8_t *)(uintptr_t)addr;
    uint64_t h = !off && size == SCENE_SIZE ? fnv(d, size) : 0;
    pthread_mutex_lock(&lock);
    if (s.on) {
        s.reads++, s.model = NO_MODEL;
        if (h != SCENE_FNV[own]) LOG("[opposite] not the scene this is made for (a mod's?): left as it is\n");
        else {
            s.model = s.caught && !done() ? OTHER : OWN;
            if (s.model == OTHER) for (int i = 0; i < 2; i++) d[SPECIES_AT[i]] = SPECIES_LOW[!own];
            LOG("[opposite] the area is loading: %s%s\n", s.model == OTHER ? "the other game's legendary" : "this game's own",
                s.caught && !s.done && !sv_opposite_save_has() && s.model == OWN ? " (the player has one of the other game's)" : "");
        }
    }
    pthread_mutex_unlock(&lock);
}

// ---- the scripts
static const uint8_t *field(const uint8_t *t, const char *name) {
    return t && t[8] == LUA_TABLE ? rt_lua_find(rd64((uint64_t)(uintptr_t)t), name) : NULL;
}
static const uint8_t *at(const uint8_t *t, uint32_t i) {  // t[i], in the array part (Table: alimit 0xc, array 0x10) or among the
    if (!t || t[8] != LUA_TABLE) return NULL;             // nodes (sv_cross_version.c says how)
    uint64_t a = rd64((uint64_t)(uintptr_t)t), size = rd32(a + 0xc);
    if (*(const uint8_t *)(uintptr_t)(a + 0xa) & 0x80) while (size & (size - 1)) size += size & -size;
    if (i - 1 < size) return (const uint8_t *)(uintptr_t)(rd64(a + 0x10) + 16 * (uint64_t)(i - 1));
    for (uint64_t n = rd64(a + 0x18), end = n + (24ull << *(const uint8_t *)(uintptr_t)(a + 0xb)); n < end; n += 24)
        if (*(const uint8_t *)(uintptr_t)(n + 9) == 3 && rd64(n + 16) == i) return (const uint8_t *)(uintptr_t)n;
    return NULL;
}
static bool is(const uint8_t *v, const char *want) {
    return v && v[8] == LUA_STRING && !strcmp((const char *)(uintptr_t)(rd64((uint64_t)(uintptr_t)v) + 0x18), want);
}
static bool is_true(const uint8_t *v) { return v && v[8] == LUA_TRUE; }

// The event's state is `want`: progress:f67841428(progress:fEB960553()), as the scripts ask
static bool state_is(uint64_t L, const uint8_t *progress, const char *want) {
    if (!progress || (progress[8] & 0x7f) != 0x47) return false;
    LuaValue a[2] = {{rd64((uint64_t)(uintptr_t)progress), progress[8]}, {0, 0}}, r;
    uint64_t methods = rd64(a[0].v + 0x18);  // (a full userdata's metatable)
    if (!methods || !rt_lua_ask(L, rt_lua_find(methods, "fEB960553"), a, 1, &a[1], 1)) return false;
    return rt_lua_ask(L, rt_lua_find(methods, "f67841428"), a, 2, &r, 1) && is((const uint8_t *)&r, want);
}

// The area is there and quiet: the event's group has its last scene (what a finished event leaves) loaded, and no event runs:
// the event's name, the scripts' own string; else 0
static uint64_t quiet(uint64_t globals) {
    LuaValue all = {globals, LUA_TABLE};
    const uint8_t *G = (const uint8_t *)&all;
    const uint8_t *mgr = field(field(G, "C4B092ECAC3E586CC"), "SC8223E31D3163519"), *queue = at(mgr, 1);
    if (!queue || queue[8] != LUA_TABLE) return 0;
    const uint8_t *running = field(queue, "h");
    if (running && running[8] == LUA_TABLE) return 0;
    const uint8_t *l = field(field(field(G, "C8568A4DA5C1FB1A5"), "S73185C5E274F94E6"), "h");
    for (int i = 0; l && l[8] == LUA_TABLE && i < 512; i++, l = field(l, "next")) {
        const uint8_t *group = field(l, "item");
        const uint8_t *id = field(at(group, 5), "id");
        if (!is(id, EVENT)) continue;
        const uint8_t *k = field(at(group, 4), "h");
        for (int j = 0; k && k[8] == LUA_TABLE && j < 16; j++, k = field(k, "next")) {
            const uint8_t *scene = field(k, "item");
            if (is(field(field(scene, "eventInfo"), "sceneName"), EVENT "_post_end"))
                return is_true(field(scene, "isLoaded")) ? rd64((uint64_t)(uintptr_t)id) : 0;
        }
        return 0;
    }
    return 0;
}

bool sv_opposite_on(void) {
    pthread_mutex_lock(&lock);
    bool on = s.on;
    pthread_mutex_unlock(&lock);
    return on;
}

// From rt_sv_lua_call (framepace.c), on the scripts' thread, once a game frame
bool rt_sv_opposite_wants_scripts(void) {
    return sv_opposite_on() && ++g_look % LOOK_EVERY == 0;
}
void rt_sv_opposite_script(uint64_t L, uint64_t globals) {
    LuaValue all = {globals, LUA_TABLE};
    const uint8_t *G = (const uint8_t *)&all;
    const uint8_t *events = field(field(G, "C9AA363B3CCC264AA"), "SF6FB800603736292"), *h = field(events, "h");
    const uint8_t *flags = field(field(field(G, "C10578806AC30DCA3"), "SBA6FF574C1C9AA09"), "h");
    // (none: before a save is loaded. Anything not as expected: not caught, so nothing here does anything)
    const uint8_t *progress = field(field(h, EVENT), "progress");
    bool caught = is_true(field(flags, CAUGHT)) && state_is(L, progress, "End");
    uint64_t save = h && h[8] == LUA_TABLE ? rd64((uint64_t)(uintptr_t)h) : 0;
    pthread_mutex_lock(&lock);
    if (save != s.save) {
        LOG("[opposite] a save is loaded: this game's own legendary is %scaught\n", caught ? "" : "not ");
        s.save = save, s.done = s.event = false;
        s.model = NO_MODEL, s.opened = 0, s.steady = 0;  // (its area is still to be read)
    } else if (caught && !s.caught) LOG("[opposite] this game's own legendary is caught\n");
    else caught = s.caught;  // (nobody un-catches it: a look that couldn't ask must not bring this game's own back)
    s.caught = caught;
    // once a read; and again when the event is over, this one not caught, and the player outside (isInField: not Area Zero
    // nor its stations, seen; another room only puts it off)
    const uint8_t *in = field(field(field(G, "C8F93126DACB9F8DD"), "S93A2C11A3020463D"), "isInField");
    bool wanted = caught && !done() && s.model == OTHER && (s.opened != s.reads || (s.event && is_true(at(in, 2))));
    pthread_mutex_unlock(&lock);
    uint64_t name = wanted ? quiet(globals) : 0;
    if (!name) { s.steady = 0; return; }
    if (++s.steady < STEADY) return;
    s.steady = 0;
    pthread_mutex_lock(&lock);
    s.opened = s.reads, s.event = false;  // (before the call: once, whatever comes of it)
    pthread_mutex_unlock(&lock);
    LuaValue arg = {name, LUA_STRING}, none;
    bool ok = rt_lua_ask(L, field(field(G, "C8568A4DA5C1FB1A5"), "S461ACB8B9D0FD808"), &arg, 1, &none, 0);
    LOG("[opposite] the other game's legendary %s\n", ok ? "is there" : "can't be shown: the scripts aren't as expected");
}

// The Lua function that made the call of CallInfo ci, if it is this one (sv_cross_version.c has the offsets)
static uint64_t caller(uint64_t ci, uint32_t line, uint32_t size) {
    uint64_t by = rd64(ci + 0x10);
    if (!by || !rd64(by) || (*(const uint16_t *)(uintptr_t)(by + 0x3e) & 2) || *(const uint8_t *)(uintptr_t)(rd64(by) + 8) != LUA_CLOSURE) return 0;
    uint64_t p = rd64(rd64(rd64(by)) + 0x18);
    return rd32(p + 0x2c) == line && rd32(p + 0x18) == size ? by : 0;
}

static int pc_of(uint64_t ci) { return (int)((int64_t)(rd64(ci + 0x20) - rd64(rd64(rd64(rd64(ci)) + 0x18) + 0x40)) / 4 - 1); }

// (under the lock) the other one stands there, not caught yet
static bool there(void) { return s.caught && !done() && s.model == OTHER && s.opened == s.reads; }

// The state's name has just been answered: End becomes the event's own name, the string at hand (the asking function's first
// register), which is none of the states they look for:
//   the one that starts an event over: always, with this game's own caught. No matter who called it, or whether the scene
//     was opened here: no call of it may bring the state back to InProgress.
//   the two asked for a talk (TALK): only while the other one stands there
static void state_told(uint64_t L, uint64_t ci) {
    uint64_t by = caller(ci, REOPEN_LINE, REOPEN_SIZE), res = rd64(L + 0x10) - 16;
    if (!by) {
        for (size_t i = 0; !by && there() && i < sizeof TALK / sizeof *TALK; i++) {
            uint64_t asks = caller(ci, TALK[i].line, TALK[i].size), talk = asks ? caller(asks, TALK[i].by_line, TALK[i].by_size) : 0;
            if (talk && pc_of(talk) == TALK[i].by_pc) by = asks;
        }
        if (!by) return;
    }
    const uint8_t *name = (const uint8_t *)(uintptr_t)(rd64(by) + 16);
    if (is(name, EVENT) && is((const uint8_t *)(uintptr_t)res, "End")) *(uint64_t *)(uintptr_t)res = rd64((uint64_t)(uintptr_t)name);
}

// after a C function f of the scripts returned n results (rt_sv_move_arrival's arguments)
void sv_opposite_call(uint64_t L, uint64_t f, uint64_t ci, uint64_t n) {
    if (f != STATE_FN && f != SET_FLAG_FN) return;
    pthread_mutex_lock(&lock);
    if (s.on && s.caught && f == STATE_FN && (uint32_t)n == 1) state_told(L, ci);
    else if (s.event && f == SET_FLAG_FN) {
        uint64_t by = caller(ci, EVENT_LINE, EVENT_SIZE);
        if (by && pc_of(by) == EVENT_FLAG_PC) {
            s.done = true, sv_opposite_save_caught();
            LOG("[opposite] the other game's legendary is caught (written down with the game's next save)\n");
        }
    }
    pthread_mutex_unlock(&lock);
}

// sv_cross_version.c: the event's functions ask which game this is (0 Scarlet, 1 Violet; own: the game's answer). begins: it
// is the event itself, at its start. Begun with this game's own caught already, it can only be the other one's (the game
// never starts an event that is over, and only a talk to the other one gets past that: TALK), so the scene isn't asked
// again: the battle must not be this game's own a second time because the file was read once more in between.
int sv_opposite_version(int own, bool begins) {
    pthread_mutex_lock(&lock);
    if (begins) s.event = s.on && s.caught && s.opened;
    bool other = s.event;
    pthread_mutex_unlock(&lock);
    return other ? !own : own;
}
