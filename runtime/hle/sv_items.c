// Scarlet / Violet: items put in the bag while playing (F1 > Cheats > Items), the start screen's save cheats without
// closing the game. Given by the scripts' own "add an item" (C14A8D35D72F56FE9.prototype.FB01A9B29CD4CC6CB(item, n)):
// the bag the game shows is a list of theirs, loaded with the save, and the save's item block only its copy - a count
// written there alone didn't show, and the next use of the item wrote the list's own over it. It does the rest too: the
// pocket, the new mark, the most of each. Only ever adds. It reaches the save file when the player saves (no backup of
// its own, unlike the start screen's). Nothing recompiled. `[items]` log lines. tools/test_sv_items.py.
#include "../hle.h"
#include "../rt.h"
#include "sv_items.h"
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

// (as sv_nuzlocke.c find_bag)
#ifndef SAVE_OWNER
#define SAVE_OWNER 0x70047350d8ull
#define BAG_VTABLE 0x70044810e0ull
#endif
#define BAG_ITEMS 0x40
static const struct { uint16_t id; const char *name; } ITEMS[SV_ITEMS] = {  // (ids: SaveCheatEngine.cs)
    {1, "Master Ball"},      {50, "Rare Candy"},        {1124, "Exp. Candy XS"},   {1125, "Exp. Candy S"},
    {1126, "Exp. Candy M"},  {1127, "Exp. Candy L"},    {1128, "Exp. Candy XL"},   {796, "Gold Bottle Cap"},
    {645, "Ability Capsule"}, {1606, "Ability Patch"},
};

// framepace.c (Lua 5.4: a value, then its tag) and sv_prologue.c
const uint8_t *rt_lua_find(uint64_t t, const char *name);
const uint8_t *rt_lua_method(uint64_t t, const char *name);
typedef struct { uint64_t v, tag; } LuaValue;
bool rt_sv_lua_run(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *out);

static atomic_int g_want[SV_ITEMS], g_count[SV_ITEMS];
static atomic_bool g_asked, g_watched, g_ready;

static uint64_t rd64(uint64_t a) { return *(const uint64_t *)(uintptr_t)a; }

static uint64_t find_bag(void) {
    uint64_t owner = rd64(SAVE_OWNER), at = owner ? rd64(owner + 0x1c0) : 0, end = owner ? rd64(owner + 0x1c8) : 0;
    for (; at && at < end && end - at <= 8 * 512; at += 8) {
        uint64_t part = rd64(at);
        if (part && rd64(part) == BAG_VTABLE) return part;
    }
    return 0;
}

// (the count in the save's block, which the scripts keep as their list has it)
static int count_of(uint64_t bag, int item) {
    int32_t n;
    memcpy(&n, (const void *)(uintptr_t)(bag + BAG_ITEMS + 16 * ITEMS[item].id + 4), sizeof n);
    return n;
}

// The scripts' bag (C14A8D35D72F56FE9's one instance) and its "add"; false: not there yet (never made here: made before
// the save is loaded, it would keep an empty list)
static bool find_model(uint64_t globals, LuaValue *self, const uint8_t **add) {
    const uint8_t *cls = rt_lua_find(globals, "C14A8D35D72F56FE9");
    if (!cls || (cls[8] & 0x0f) != 5) return false;
    const uint8_t *one = rt_lua_find(rd64((uint64_t)(uintptr_t)cls), "S82D56EEE48BD95A7");
    if (!one || (one[8] & 0x0f) != 5) return false;
    *self = (LuaValue){0, 0};
    memcpy(self, one, 9);
    *add = rt_lua_method(self->v, "FB01A9B29CD4CC6CB");
    return *add && ((*add)[8] & 0x0f) == 6;  // (a function)
}

void rt_sv_items_give(int item, int qty) {
    if (item < 0 || item >= SV_ITEMS || qty < 1) return;
    atomic_store(&g_want[item], qty > SV_ITEM_MAX ? SV_ITEM_MAX : qty);
    atomic_store(&g_asked, true);
}

bool rt_sv_items_counts(int counts[SV_ITEMS]) {
    atomic_store(&g_watched, true);
    if (!atomic_load(&g_ready)) return false;
    for (int i = 0; i < SV_ITEMS; i++) counts[i] = atomic_load(&g_count[i]);
    return true;
}

bool rt_sv_items_wants_scripts(void) { return !g_game_is_la && (atomic_load(&g_asked) || atomic_load(&g_watched)); }

void rt_sv_items_script(uint64_t L, uint64_t globals) {
    const bool asked = atomic_exchange(&g_asked, false), watched = atomic_exchange(&g_watched, false);
    if (!asked && !watched) return;
    const uint64_t bag = find_bag();
    LuaValue self;
    const uint8_t *add = NULL;
    const bool ready = bag && find_model(globals, &self, &add);
    for (int i = 0; i < SV_ITEMS; i++) {
        const int want = atomic_exchange(&g_want[i], 0);  // (not ready: forgotten, not given to a save loaded later)
        if (!ready) continue;
        const int have = count_of(bag, i);
        if (want > have) {
            const LuaValue args[3] = {self, {ITEMS[i].id, 0x03}, {(uint64_t)(want - have), 0x03}};  // (integers)
            if (rt_sv_lua_run(L, add, args, 3, NULL)) LOG("[items] %s: %d -> %d\n", ITEMS[i].name, have, count_of(bag, i));
            else LOG("[items] %s: the game's own add failed\n", ITEMS[i].name);
        }
        atomic_store(&g_count[i], count_of(bag, i));
    }
    atomic_store(&g_ready, ready);
}

RT_ON_RESET(sv_items_reset) {
    for (int i = 0; i < SV_ITEMS; i++) atomic_store(&g_want[i], 0), atomic_store(&g_count[i], 0);
    atomic_store(&g_asked, false), atomic_store(&g_watched, false), atomic_store(&g_ready, false);
}
