// Pokémon Scarlet / Violet 4.0.0: "is this Scarlet?" answered as the other game's, for a few functions of the scripts
// that ask it about one thing the player switched on. Off by default; with everything off nothing here changes anything.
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
// Nothing is written to the save, the settings or a file.
#include "../rt.h"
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

static bool on(const char *env) {  // exactly "1"
    const char *e = getenv(env);  // (not ENV(): that keeps the first answer)
    return e && !strcmp(e, "1");
}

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
// This alone opens nothing: whether the person is there, and whether the event starts for them, is asked by another
// function (CA744D1E8C276D578.S32FCD63E7D2F7A0D, main line 258218: "is this object the old man in Scarlet, the old woman
// in Violet").
#define OLD_MAN "event_npc_sub_025_oldman"
#define OLD_WOMAN "event_npc_sub_025_oldwoman"
static int exchange(uint64_t ci, int own) {
    if (!on("LARECOMP_SV_CROSS_VERSION_ARMOR")) return own;
    const uint8_t *self = (const uint8_t *)(uintptr_t)reg(ci, 0), *by = at(self, 18);
    if (!is(at(self, 2), "sub_025") || !by || by[8] != LUA_TABLE) return own;
    const uint8_t *who = rt_lua_find(rd64((uint64_t)(uintptr_t)by), "ownerName");
    return is(who, OLD_MAN) ? SCARLET : is(who, OLD_WOMAN) ? VIOLET : own;
}

// ---- who may be told otherwise. answer(ci, own): the version to say to the function of this CallInfo; own: the game's
static const struct {
    const char *name;
    uint32_t line, size;  // its linedefined and number of instructions: no other function of the scripts has both
    int pc;               // where it asks
    int (*answer)(uint64_t ci, int own);
} ASKERS[] = {
    {"the armor exchange", 140876, 176, 17, exchange},  // C2B2312516D5F0A2E.FD8D5F3745B4B5174 (main_dynamic)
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

// after a C function f of the scripts returned n results (rt_sv_move_arrival's arguments)
void sv_cross_version_call(uint64_t L, uint64_t f, uint64_t ci, uint64_t n) {
    if ((uint32_t)n != 1) return;
    if (f == VERSION_FN) version_asked(L, ci);
}
