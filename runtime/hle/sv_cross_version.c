// Pokémon Scarlet / Violet 4.0.0: a few answers of the game's to its scripts changed, each for one thing the player
// switched on: "is this Scarlet?" answered as the other game's for a few functions that ask it, and the solo marks of
// Snacksworth's table (below). Off by default; with everything off nothing here changes anything.
//
// Both games carry both games' scripts, texts and objects. The scripts tell the games apart by one question, asked in more
// than a hundred places (the story, the ride Pokémon, the menus):
//   CA4C5F9FA83D2AF80.SDF0C255E6E08D740 (main, line 34069)  "is Scarlet": the next one == 0
//   CC6FE82819C6E1D55.S456C704648223659 (main, line 34753)  the next one, as a tail call
//   cDD25B9DB.f4F92E4A5 (VERSION_FN)                        0 Scarlet, 1 Violet
// So the answer is never changed for all: it is for the function that asked, when that is in ASKERS, and only when that
// row's own `answer` says so. Any other caller, another way to the question (a function that asks the second one itself),
// a function of another length (a mod's scripts, another version) or a frame that doesn't look as expected: the game's own.
//
// Hook: every C function the scripts call, just after it returned (rt_sv_move_arrival's, tools/sv_patches.py
// 0x7000027b08: L, the function, its CallInfo, the number of its results). The result is changed where it lies, on the
// Lua stack, before the scripts see it. So the game code stays as it is (nothing for players to compile again).
// c93450143 has a function of the same name (0x70024e50b0, the ROM's version): not this one.
//
// Nothing here writes to the save, the settings or a file. The game itself saves what came of it: the items exchanged, and
// where the moved person stands (below).
#include "../hle.h"
#include "../rt.h"
#include "enhancements.h"
#include <stdlib.h>
#include <string.h>

#define VERSION_FN 0x70024e6f40ull  // cDD25B9DB.f4F92E4A5 (binding table 0x70044c5468)
#define LUA_INT 0x03
#define LUA_TABLE 0x45
#define LUA_STRING 0x44
#define LUA_CLOSURE 0x46

enum { SCARLET, VIOLET };
const uint8_t *rt_lua_find(uint64_t t, const char *name);  // framepace.c: t.name, its value first and the value's tag at +8

static uint64_t rd64(uint64_t a) { return *(const uint64_t *)(uintptr_t)a; }
static uint32_t rd32(uint64_t a) { return *(const uint32_t *)(uintptr_t)a; }
static uint8_t rd8(uint64_t a) { return *(const uint8_t *)(uintptr_t)a; }

static bool on(const char *env) { return rt_enhancement_on(env); }  // (the Enhancements page, or the variable)

// t[i] of a table, NULL: it has none (Table: flags 0xa, lsizenode 0xb, alimit 0xc, array 0x10, node 0x18; a node: value 0,
// its tag 8, key tag 9, key 16, 24 bytes; an integer key's tag is 3). flags bit 7: alimit is only a hint, the array goes
// up to the next power of two.
static const uint8_t *at(const uint8_t *table, uint64_t i) {
    if (!table || table[8] != LUA_TABLE) return NULL;
    uint64_t t = rd64((uint64_t)(uintptr_t)table);
    uint64_t size = rd32(t + 0xc);
    if (rd8(t + 0xa) & 0x80) while (size & (size - 1)) size += size & -size;
    if (i - 1 < size) return (const uint8_t *)(uintptr_t)(rd64(t + 0x10) + 16 * (i - 1));
    for (uint64_t n = rd64(t + 0x18), end = n + (24ull << rd8(t + 0xb)); n < end; n += 24)
        if (rd8(n + 9) == LUA_INT && rd64(n + 16) == i) return (const uint8_t *)(uintptr_t)n;
    return NULL;
}
// a short string (up to 40 characters; the game's names here are), NULL: it isn't one
static const char *text(const uint8_t *v) { return v && v[8] == LUA_STRING ? (const char *)(uintptr_t)(rd64((uint64_t)(uintptr_t)v) + 0x18) : NULL; }
static bool is(const uint8_t *v, const char *s) { const char *t = text(v); return t && !strcmp(t, s); }

// The Lua function that made the call of CallInfo ci, if it is the one at this line and of this size: its CallInfo, else 0
// (CallInfo: func 0, previous 0x10, savedpc 0x20, callstatus 0x3e, bit 1 a C function. LClosure: proto 0x18. Proto:
// sizecode 0x18, linedefined 0x2c, code 0x40)
static uint64_t caller(uint64_t ci, uint32_t line, uint32_t size) {
    uint64_t by = rd64(ci + 0x10);
    if (!by || !rd64(by) || (*(const uint16_t *)(uintptr_t)(by + 0x3e) & 2) || rd8(rd64(by) + 8) != LUA_CLOSURE) return 0;
    uint64_t p = rd64(rd64(rd64(by)) + 0x18);
    return rd32(p + 0x2c) == line && rd32(p + 0x18) == size ? by : 0;
}
static int pc_of(uint64_t ci) {  // the instruction it stands at
    uint64_t p = rd64(rd64(rd64(ci)) + 0x18);
    return (int)((int64_t)(rd64(ci + 0x20) - rd64(p + 0x40)) / 4 - 1);
}
static uint64_t reg(uint64_t ci, int r) { return rd64(ci) + 16 * (uint64_t)(r + 1); }  // a Lua function's register

// ---- Zapapico's two armor exchanges (LARECOMP_SV_CROSS_VERSION_ARMOR)
// The event sub_025 is both games' exchange, by one function: Scarlet's old man gives an Auspicious Armor (2344) for 10
// Bronzor Fragments (2026), Violet's old woman a Malicious Armor (1861) for 10 Sinistea Chips (2095). It asks which game
// this is once, first, and takes the person, what they say, the material and the armor by the answer; all that follows is
// one for both. So whoever is being talked to is the answer. The event's object, the function's first register: [2] its
// name, [18] who it was started by, whose .ownerName is the person's own name.
#define OLD_MAN "event_npc_sub_025_oldman"
#define OLD_WOMAN "event_npc_sub_025_oldwoman"
static int exchange(uint64_t ci, int own) {
    if (!on("LARECOMP_SV_CROSS_VERSION_ARMOR")) return own;
    const uint8_t *self = (const uint8_t *)(uintptr_t)reg(ci, 0), *by = at(self, 18);
    if (!is(at(self, 2), "sub_025") || !by || by[8] != LUA_TABLE) return own;
    const uint8_t *who = rt_lua_find(rd64((uint64_t)(uintptr_t)by), "ownerName");
    return is(who, OLD_MAN) ? SCARLET : is(who, OLD_WOMAN) ? VIOLET : own;
}

// ---- the other game's person, beside this one's
// The map has both people, at one spot. Whether an object is there, and whether the event starts for it, is asked by
// CA744D1E8C276D578.S32FCD63E7D2F7A0D (main): register 3 = the name of this game's person, then object:name() (NAME_FN)
// == register 3. For the other game's person, and only in that comparison, the object says the name that is looked for.
// It is then placed a few steps aside, by the game's own function for that. Nothing of the map's files is changed.
// The save has a record of every person of the world (block 0x01FD031F, 512 bytes each, both of these people's in both
// games): the game writes there where this one stands now, as it does for any. So the next load may find them aside
// already. With the option off again they are hidden as before, and the record means nothing (seen in both games); but in a
// save taken to the other game they are that game's own person, who then stands on SPOT, option or not. Only a place: the
// exchange is the same there (seen). Nothing here puts it back: that would be writing to the player's save.
#define NAME_FN 0x7001939740ull    // c016374C1.fE9C29DA1
#define PERSON_LINE 258218
#define PERSON_SIZE 15
#define PERSON_PC 8
static const double SPOT[4] = {3155.6, 150.297, -2824.2, 0.36};  // x, y, z, and the way they face (radians)
static const double BOTH[4] = {3154.663, 150.297, -2821.8, 0.36};  // where the map has both
#define LOOK_FRAMES 600  // (the object is asked about before it is loaded)
static int g_look;   // frames left to look for the person let in last (the scripts' thread only, as all below)
static int g_other;  // who that is: SCARLET's or VIOLET's
static bool g_legends_said;  // (one line a game: the table has 24 such marks, read again at every talk)
RT_ON_RESET(sv_cross_version_reset) { g_look = 0, g_legends_said = false; }

static int person(const uint8_t *name) { return is(name, OLD_MAN) ? SCARLET : is(name, OLD_WOMAN) ? VIOLET : -1; }
static void name_told(uint64_t L, uint64_t ci) {
    uint64_t by = caller(ci, PERSON_LINE, PERSON_SIZE);
    if (!by || pc_of(by) != PERSON_PC || !on("LARECOMP_SV_CROSS_VERSION_ARMOR")) return;
    uint64_t res = rd64(L + 0x10) - 16, wanted = reg(by, 3);
    int who = person((const uint8_t *)(uintptr_t)res), own = person((const uint8_t *)(uintptr_t)wanted);
    if (who < 0 || own < 0 || who == own) return;
    *(uint64_t *)(uintptr_t)res = rd64(wanted);  // (a string for a string: the tag stays)
    if (g_look <= 0) LOG("[crossver] the armor exchange: %s too\n", who == SCARLET ? "Scarlet's old man" : "Violet's old woman");
    g_other = who, g_look = LOOK_FRAMES;
}

typedef struct { uint64_t v, tag; } LuaValue;
bool rt_lua_ask(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *res, int nres);  // sv_event_wait.c
static const uint8_t *in(uint64_t globals, const char *table, const char *name) {
    const uint8_t *t = rt_lua_find(globals, table);
    return t && t[8] == LUA_TABLE ? rt_lua_find(rd64((uint64_t)(uintptr_t)t), name) : NULL;
}
static LuaValue number(double d) { LuaValue v = {0, 0x13}; memcpy(&v.v, &d, 8); return v; }

// {owner = the object} of this person, or nil (CDCBFD50A277E546D.S85408C520C8BD28D: no wait in it), left on top of the
// stack: nothing else holds it, and any call may collect. And where they stand. The caller puts L->top back.
static bool find(uint64_t L, uint64_t globals, int who, LuaValue *npc, double where[3]) {
    const uint8_t *name = in(globals, "C2B2312516D5F0A2E", who == SCARLET ? "SC8A832BA93BDE809" : "S6B0EE382CBAD6777");
    if (person(name) != who) return false;
    LuaValue arg = {rd64((uint64_t)(uintptr_t)name), name[8]}, pos[3];
    if (!rt_lua_ask(L, in(globals, "CDCBFD50A277E546D", "S85408C520C8BD28D"), &arg, 1, npc, 1) || (npc->tag & 0xff) != LUA_TABLE) return false;
    uint64_t top = rd64(L + 0x10);
    if (rd64(L + 0x28) < top + 16) return false;
    memcpy((void *)(uintptr_t)top, npc, 9);
    *(uint64_t *)(uintptr_t)(L + 0x10) = top + 16;
    const uint8_t *owner = rt_lua_find(npc->v, "owner");
    if (!owner || (owner[8] & 0x7f) != 0x47) return false;  // (a full userdata: its methods are in its metatable, 0x18)
    LuaValue me = {rd64((uint64_t)(uintptr_t)owner), owner[8]};
    uint64_t methods = rd64(me.v + 0x18);
    if (!methods || !rt_lua_ask(L, rt_lua_find(methods, "f750133BA"), &me, 1, pos, 3)) return false;
    for (int i = 0; i < 3; i++) {
        if ((pos[i].tag & 0xff) != 0x13) return false;
        memcpy(&where[i], &pos[i].v, 8);
    }
    return true;
}
static bool beside(const double a[3], const double b[3]) {  // (less than a step: the two spots are 2.6 apart)
    double dx = a[0] - b[0], dz = a[2] - b[2];
    return dx * dx + dz * dz < 1;
}

// From rt_sv_lua_call (framepace.c), on the scripts' thread, once a game frame, for as long as the place may still be
// loading: when the two stand in each other, the other game's person goes to the spot this game's isn't on. That is SPOT,
// except in a save the other game has played with this option: there this game's own person was the one put on SPOT, and
// was saved there. This game's person is never moved, nor one who stands elsewhere (moved already, or by an event).
bool rt_sv_cross_version_wants_scripts(void) { return g_look > 0; }
void rt_sv_cross_version_script(uint64_t L, uint64_t globals) {
    if (g_look <= 0) return;
    g_look--;
    uint64_t off = rd64(L + 0x10) - rd64(L + 0x30);
    LuaValue npc, none;
    double own[3], other[3];
    bool both = find(L, globals, !g_other, &npc, own);
    const double *to = !both ? NULL : beside(own, BOTH) ? SPOT : beside(own, SPOT) ? BOTH : NULL;
    if (to && find(L, globals, g_other, &npc, other) && beside(own, other)) {
        LuaValue args[5] = {npc, number(to[0]), number(to[1]), number(to[2]), number(to[3])};
        if (rt_lua_ask(L, in(globals, "CDCBFD50A277E546D", "S4355CF1BEE6A6A36"), args, 5, &none, 0))
            LOG("[crossver] the armor exchange: %s moved aside, from %.2f %.2f %.2f to %.2f %.2f\n", g_other == SCARLET ? "the old man" : "the old woman",
                other[0], other[1], other[2], to[0], to[2]);
    }
    *(uint64_t *)(uintptr_t)(L + 0x10) = rd64(L + 0x30) + off;  // (the stack may have been moved)
}

// Area Zero's second legendary (sv_opposite_legendary.c): the battle and all around it, and the words afterwards
int sv_opposite_version(int own, bool begins);
static int legendary(uint64_t ci, int own) { (void)ci; return sv_opposite_version(own, true); }
static int legendary_words(uint64_t ci, int own) { (void)ci; return sv_opposite_version(own, false); }

// ---- who may be told otherwise. answer(ci, own): the version to say to the function of this CallInfo; own: the game's
static const struct {
    const char *name;
    uint32_t line, size;  // its linedefined and number of instructions: no other function of the scripts has both
    int pc;               // where it asks
    int (*answer)(uint64_t ci, int own);
} ASKERS[] = {
    {"the armor exchange", 140876, 176, 17, exchange},  // C2B2312516D5F0A2E.FD8D5F3745B4B5174 (main_dynamic)
    {"the second legendary", 140598, 589, 5, legendary},  // C2B2685516D62036E.FD8D5F3745B4B5174 (main_dynamic)
    {"the second legendary's words", 140718, 21, 2, legendary_words},  // C2B2685516D62036E.F8CA794A024772373 (main_dynamic)
};

static void version_asked(uint64_t L, uint64_t ci) {
    uint64_t res = rd64(L + 0x10) - 16;  // (the one result, below L->top)
    if (rd8(res + 8) != LUA_INT) return;
    uint64_t own = rd64(res);
    if (own != SCARLET && own != VIOLET) return;
    uint64_t by = caller(ci, 34753, 5);
    if (by) by = caller(by, 34069, 9);
    if (!by) return;
    for (size_t i = 0; i < sizeof ASKERS / sizeof *ASKERS; i++) {
        uint64_t asker = caller(by, ASKERS[i].line, ASKERS[i].size);
        if (!asker || pc_of(asker) != ASKERS[i].pc) continue;
        int say = ASKERS[i].answer(asker, (int)own);
        if ((say == SCARLET || say == VIOLET) && (uint64_t)say != own) {
            *(uint64_t *)(uintptr_t)res = (uint64_t)say;
            LOG("[crossver] %s: asked as %s\n", ASKERS[i].name, say == SCARLET ? "Scarlet" : "Violet");
        }
        return;
    }
}

// ---- Snacksworth's legendaries, all of them by solo quests (LARECOMP_SV_SNACK_LEGENDARIES)
// Each of the 25 is a row of one table of the game's, with four marks: MissionA / MissionB, the snack is earned by solo BBQ
// quests in Scarlet / Violet, TeamMissionA / TeamMissionB, by a group quest (Union Circle). Alone, 12 of them are out of
// reach in each game: nine that are the other version's by solo quests, and Rayquaza, Kyurem and Necrozma in both. The
// script reads the table into Lua records each time Snacksworth is talked to, mark by mark, with the row's getter (a C
// function): here both solo marks are answered true. The group marks, the quests a snack costs, the save's state of each
// legendary and the game's files are as they were, so off it is the game's own from the next talk, and whoever was released
// stays released. The one thing that counts differently: a legendary released by a group quest is then also one of the
// solo list's, and the game asks ten solo quests more for each that is already out (its own sum, not changed here).
#define SNACK_LINE 60398  // the reader of the table (main_dynamic)
#define SNACK_SIZE 75
#define SNACK_PC_A 56  // where it asks for MissionA, and for MissionB
#define SNACK_PC_B 60
#define LUA_FALSE 0x01
#define LUA_TRUE 0x11
static void mark_read(uint64_t L, uint64_t ci) {
    uint64_t res = rd64(L + 0x10) - 16;
    if (rd8(res + 8) != LUA_FALSE) return;
    uint64_t by = caller(ci, SNACK_LINE, SNACK_SIZE);
    if (!by) return;
    int pc = pc_of(by);
    if ((pc != SNACK_PC_A && pc != SNACK_PC_B) || !on("LARECOMP_SV_SNACK_LEGENDARIES")) return;
    *(uint8_t *)(uintptr_t)(res + 8) = LUA_TRUE;
    if (!g_legends_said) LOG("[legends] Snacksworth's table: every legendary by solo quests\n");
    g_legends_said = true;
}

// after a C function f of the scripts returned n results (rt_sv_move_arrival's arguments)
void sv_cross_version_call(uint64_t L, uint64_t f, uint64_t ci, uint64_t n) {
    if ((uint32_t)n != 1) return;
    if (f == VERSION_FN) version_asked(L, ci);
    else if (f == NAME_FN) name_told(L, ci);
    else mark_read(L, ci);  // (the row's getter: any table's, told by who asks)
}
