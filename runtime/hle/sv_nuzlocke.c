// Pokémon Scarlet / Violet 4.0.0: Nuzlocke mode, PROTOTYPE of the death rule. The player picks it for a new adventure, on
// the enrollment screen (sv_prologue.c), and the choice stays with that save (dead_file); in any other the HP is stored as
// the game asked. LARECOMP_NUZLOCKE=1: on whatever the save says, 0: off and never asked. A Pokémon of the player's party whose HP reaches 0 is dead: its HP stays 0 whatever heals it.
//
// The game writes a Pokémon's current HP in one place, f_7000e14810(CoreParam*, hp). The hook (tools/sv_patches.py) is
// its store, 0x7000e149ac: the Pokémon's data is decrypted there and the function holds its lock, so the old HP, the
// EC and the level are read without a race. A Pokémon is known by its EC, which evolving doesn't change and which the
// copies a battle works on share.
//
// The whole party dead is the end of the run, and the rule stops there: outside a battle the game counts on a Pokémon
// that can fight (it brings the player to a Pokémon Center and heals the party, and its boxes don't let the last one
// go). Without one its scripts look for the first, get none, and using a Revive crashed (f_7001c9af84 compares two
// Pokémon's looks, the second null). The game over screen (runtime/ui/menu.mm) is then up, and again whenever that save
// is loaded, until the player starts a new game (rt_request_new_game, runtime/main.c: the save becomes a backup) or gives
// the run up (the adventure goes on without the rule).
//
// The items that revive have no effect during a run (items_off): the game itself refuses them, with its own message,
// so neither the item nor a turn is spent. Only blocking the heal let the game say the Pokémon had recovered. The move
// that revives, Revival Blessing, has 0 PP (for whoever knows it, opponents too).
//
// Nobody dies before the player first has a Poké Ball (started; user 2026-12-23, and the usual rule): the prologue's battle
// against Nemona may be lost, with only one Pokémon and no way to catch another.
//
// One catch per area (rt_sv_nuzlocke_script): the first battle of an area where the game lets a Poké Ball be thrown is the
// area's only one, whatever comes of it. An area is a place name of the map. In later battles there the game's own
// "Poké Balls allowed" of the battle's interface is turned off, as in a battle against a trainer. An area is spent at once,
// but one where the Pokémon was caught is written down with the game's next save: without it the Pokémon is lost as well.
//
// The dead are written down in the save's own folder (dead_file), so that a backup of the save, or another save put in
// its place, brings its own.
//
// LARECOMP_NUZLOCKE_TEST=1: any loss of HP kills (to test with a strong team), except down to the maximum: the game
// works out the stats again when it loads a save (f_7000e13b9c), and HP over a smaller maximum is cut to it.
#include "../hle.h"
#include "../rt.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEAD 4096
#define MAX_AREAS 512
#define DEAD_FILE "nuzlocke.txt"

// The player's party, as the save's party block (0x3AA1A9AD) is loaded into it (0x70017fb574): *PARTY_OWNER + 0x28.
// The object: its vtable, the members at +0x30 (PokeParam*, +0x70: CoreParam*), how many at +0x90.
#ifndef PARTY_OWNER
#define PARTY_OWNER 0x7004740570ull
#define PARTY_VTABLE 0x70044a9150ull
#define BLOCK_ORDER 0x7003c62e18ull  // where the data's four blocks are, 4 bytes for each (EC >> 13) & 31
#endif
// The item table (world/data/item/itemdata/itemdata_array.bin, FlatBuffers), where the game keeps the file after loading
// it (0x7002012f54): *ITEM_OWNER is the owner, +0x1b38 the file's asset, +0x1f0 its bytes. Each item the game knows
// points straight at its row there (seen in the running game), so a value changed in place is what it uses.
#ifndef ITEM_OWNER
#define ITEM_OWNER 0x7004734e50ull
#endif
#define ITEM_F_ID 0
#define ITEM_F_HP 56      // HP healed (254: half, 255: all)
#define ITEM_F_REVIVE 57  // works on a fainted Pokémon (also set for Rare Candy and the Exp. Candies: left alone)
// The moves in memory: *MOVE_TABLE is a hash map by move number (buckets +0x68, how many +0x70; node: next, hash, +0x10 the
// number, +0x18 its FlatBuffers row), as f_7000bf60cc looks one up. Every maximum PP comes from the row's (f_7000bf5fe0,
// f_7001c46a7c: base + base * PP Ups / 5), and the game cuts a Pokémon's PP to it whenever its data is loaded
// (f_7000e14018, right after the stats: the HP hook has been through by then).
#ifndef MOVE_TABLE
#define MOVE_TABLE 0x7004742568ull
#endif
#define MOVE_F_PP 7
#define REVIVAL_BLESSING 863
// The bag, found as the game finds it (f_7001a6c1e0 looks for another one so): *SAVE_OWNER has the list of the save's
// parts, pointers from +0x1c0 to +0x1c8, and the bag is the one of its class. At +0x40 it is as in the save (block
// 0x21C9BD44): 16 bytes for each item number, the count at +4.
#ifndef SAVE_OWNER
#define SAVE_OWNER 0x70047350d8ull
#define BAG_VTABLE 0x70044810e0ull
#endif
#define BALL_LAST 16  // (items 1 to 16: Master Ball to Cherish Ball, the Poké Ball 4)
// Who heals outside a battle: the scripts' full heal (f_7000ceb174: Pokémon Centers, after a lost battle), an item
#define HEAL_FULL 0x7000ceb198ull
#define HEAL_ITEM 0x7001c3a310ull

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static int mode = -1;  // 0 off, 1 on, 2 on and any damage kills
static bool over;      // the whole party died: the rule no longer applies
static bool started;   // the player has had a Poké Ball
static bool given_up;  // ... and the player went on without it
static int choice = -1;  // the mode picked for a new adventure (0, 1), until its first save: it has no folder of its own before
static uint32_t dead[MAX_DEAD];
static struct { uint8_t level; char name[40]; } dead_info[MAX_DEAD];
static int ndead;
static struct { char label[64]; bool unsaved; } areas[MAX_AREAS];  // spent
static int nareas;
static struct { uint64_t view; bool counts, blocked, caught; char area[64]; } battle;  // the one being fought
static uint32_t last_party;  // (a hash of the party last seen: log_party)
static _Atomic bool screen;  // the game over screen is up

void menu_nuzlocke_died(const char *name, int level);  // runtime/ui/menu.mm: a line on the screen
void menu_nuzlocke_started(void);
void menu_nuzlocke_area(bool spent);  // a battle where Poké Balls work begins: the area's only one, or none left

extern const char *g_save_dir;  // runtime/services/fs.c

static uint64_t rd64(uint64_t a) { return *(const uint64_t *)(uintptr_t)a; }

static bool is_dead(uint32_t ec) {
    for (int i = 0; i < ndead; i++) if (dead[i] == ec) return true;
    return false;
}

static const char *dead_file(void) {
    static char path[1100];
    snprintf(path, sizeof path, "%s/save_0/" DEAD_FILE, g_save_dir);
    return path;
}

static void note(const char *line) {
    FILE *f = fopen(dead_file(), "a");
    if (f) fprintf(f, "%s\n", line), fclose(f);
    else LOG("[nuzlocke] can't write %s\n", dead_file());
}

static void note_area(const char *label) {
    char line[80];
    snprintf(line, sizeof line, "area %s", label);
    note(line);
}

static void start(void) {
    const char *e = getenv("LARECOMP_NUZLOCKE"), *t = getenv("LARECOMP_NUZLOCKE_TEST");
    mode = 0;
    if (e && e[0] == '0') return;
    FILE *f = fopen(dead_file(), "r");
    if (!f && !(e && e[0] == '1')) return;  // (only a Nuzlocke's save has the file)
    mode = t && t[0] == '1' ? 2 : 1;
    char line[96];
    while (f && fgets(line, sizeof line, f)) {
        unsigned level = 0;
        if (!strncmp(line, "over", 4)) over = true;
        else if (!strncmp(line, "given up", 8)) given_up = true;
        else if (!strncmp(line, "started", 7)) started = true;
        else if (!strncmp(line, "area ", 5)) {
            line[strcspn(line, "\r\n")] = 0;
            if (nareas < MAX_AREAS) snprintf(areas[nareas++].label, sizeof areas[0].label, "%.63s", line + 5);
        } else if (ndead < MAX_DEAD && sscanf(line, "%x Lv.%u %39[^\n]", &dead[ndead], &level, dead_info[ndead].name) >= 1)
            dead_info[ndead++].level = (uint8_t)level;
    }
    if (f) fclose(f);
    if (ndead || over) started = true;
    LOG("[nuzlocke] prototype on%s%s, %d dead, %d areas spent%s%s\n", mode == 2 ? " (any damage kills)" : "", started ? "" : ", no Poké Ball yet", ndead, nareas, over ? ", run over" : "",
        given_up ? ", given up" : "");
}

// The party's CoreParams; 0: no party (yet)
static int party(uint64_t core[6]) {
    uint64_t owner = rd64(PARTY_OWNER), p = owner ? rd64(owner + 0x28) : 0;
    if (!p || rd64(p) != PARTY_VTABLE) return 0;
    int n = *(const uint8_t *)(uintptr_t)(p + 0x90), k = 0;
    for (int i = 0; i < n && i < 6; i++) {
        uint64_t m = rd64(p + 0x30 + 8 * i), c = m ? rd64(m + 0x70) : 0;
        if (c && rd64(c + 0x10)) core[k++] = c;
    }
    return k;
}
static uint32_t core_ec(uint64_t core) { return *(const uint32_t *)(uintptr_t)rd64(core + 0x10); }

// A copy of a Pokémon's data, decrypted here (the game's own lock isn't taken: a copy whose checksum doesn't hold is
// taken again). Returns where its block B is, in 16-bit words; 0: no good copy
static int read_mon(uint64_t core, uint16_t w[0x148 / 2]) {
    for (int tries = 0; tries < 100; tries++) {
        uint16_t sum = 0;
        bool encrypted = *(const volatile uint8_t *)(uintptr_t)(core + 0x18);
        memcpy(w, (const void *)(uintptr_t)rd64(core + 0x10), 0x148);
        uint32_t ec = w[0] | (uint32_t)w[1] << 16, x = ec;
        for (int i = 4; i < 0x148 / 2; i++) {
            x = x * 0x41c64e6du + 0x6073u;
            if (encrypted) w[i] ^= x >> 16;
            sum += w[i];
        }
        if (sum == w[3]) return (8 + 0x50 * *(const uint8_t *)(uintptr_t)(BLOCK_ORDER + 4 * (ec >> 13 & 31) + 1)) / 2;
    }
    return 0;
}

static bool is_egg(uint64_t core) {
    uint16_t w[0x148 / 2];
    int b = read_mon(core, w);
    return b && w[b + 0x36 / 2] >> 14 & 1;  // (+0x34: the IVs, bit 30)
}

// Its nickname (the species' name without one), UTF-8; "": unreadable
static void mon_name(uint64_t core, char *out, size_t n) {
    uint16_t w[0x148 / 2];
    int b = read_mon(core, w);
    size_t o = 0;
    for (int i = 0; b && i < 12 && w[b + i]; i++) {
        uint32_t c = w[b + i];
        if (c >= 0xd800 && c < 0xe000) continue;  // (none in the game's font)
        if (c < 0x20 || o + 4 > n) break;
        if (c < 0x80) out[o++] = (char)c;
        else if (c < 0x800) out[o++] = (char)(0xc0 | c >> 6), out[o++] = (char)(0x80 | (c & 63));
        else out[o++] = (char)(0xe0 | c >> 12), out[o++] = (char)(0x80 | (c >> 6 & 63)), out[o++] = (char)(0x80 | (c & 63));
    }
    out[o] = 0;
}

static uint64_t in_party(uint32_t ec) {  // -> its CoreParam, 0: not there
    uint64_t c[6];
    for (int i = party(c); i-- > 0;) if (core_ec(c[i]) == ec) return c[i];
    return 0;
}

static bool party_dead(void) {
    uint64_t c[6];
    int n = party(c), k = 0;
    for (int i = 0; i < n; i++) {
        if (is_dead(core_ec(c[i]))) k++;
        else if (!is_egg(c[i])) return false;
    }
    return k > 0;
}

// The mode picked on the enrollment screen. Whatever file is there is of an adventure deleted since
static void choice_write(void) {
    if (choice == 1) {
        FILE *f = fopen(dead_file(), "w");
        if (f) fprintf(f, "nuzlocke\n"), fclose(f);
        else LOG("[nuzlocke] can't write %s\n", dead_file());
    } else if (!choice) remove(dead_file());
    choice = -1;
}

static uint64_t find_bag(void) {
    uint64_t owner = rd64(SAVE_OWNER), at = owner ? rd64(owner + 0x1c0) : 0, end = owner ? rd64(owner + 0x1c8) : 0;
    for (; at && at < end && end - at <= 8 * 512; at += 8) {
        uint64_t part = rd64(at);
        if (part && rd64(part) == BAG_VTABLE) return part;
    }
    return 0;
}

static void start_check(void) {
    if (started) return;
    uint64_t c[6], bag = find_bag();
    if (!bag) {
        if (!party(c)) return;  // (no save's data yet)
        LOG("[nuzlocke] the bag can't be found: the rule applies from now on\n");
        started = true;
        return;
    }
    for (int i = 1; i <= BALL_LAST && !started; i++) started = *(const uint32_t *)(uintptr_t)(bag + 0x40 + 16 * i + 4) != 0;
    if (!started) return;
    note("started");
    LOG("[nuzlocke] the player has a Poké Ball: the rule applies from now on\n");
    menu_nuzlocke_started();
}

// ---- the items that revive
static struct { uint32_t id; uint8_t *revive, *hp, hp_was; } items[] = {{28}, {29}, {37}};  // Revive, Max Revive, Revival Herb
static bool items_are_off, items_unknown;

static uint8_t *row_field(uint64_t row, int field) {
    uint64_t vt = row - *(const int32_t *)(uintptr_t)row;
    if (*(const uint16_t *)(uintptr_t)vt < 6 + 2 * field) return NULL;
    uint16_t at = *(const uint16_t *)(uintptr_t)(vt + 4 + 2 * field);
    return at ? (uint8_t *)(uintptr_t)(row + at) : NULL;
}
static uint32_t rd32(uint64_t a) { return *(const uint32_t *)(uintptr_t)a; }
static bool items_find(void) {  // false: not loaded yet
    uint64_t owner = rd64(ITEM_OWNER), asset = owner ? rd64(owner + 0x1b38) : 0, t = asset ? rd64(asset + 0x1f0) : 0;
    if (!t) return false;
    uint8_t *f = row_field(t + rd32(t), 0);
    if (!f) return false;
    uint64_t rows = (uint64_t)(uintptr_t)f;
    rows += rd32(rows);
    for (uint32_t i = 0, n = rd32(rows); i < n && n < 65536; i++) {
        uint64_t at = rows + 4 + 4 * (uint64_t)i, row = at + rd32(at);
        const uint8_t *id = row_field(row, ITEM_F_ID);
        for (int k = 0; id && k < 3; k++)
            if (rd32((uint64_t)(uintptr_t)id) == items[k].id)
                items[k].revive = row_field(row, ITEM_F_REVIVE), items[k].hp = row_field(row, ITEM_F_HP);
    }
    return true;
}
static void items_off(bool off) {
    if (off == items_are_off || items_unknown) return;
    if (off && !items_find()) return;  // (the next call tries again)
    for (int i = 0; off && i < 3; i++) {  // (all of them or none)
        if (items[i].revive && items[i].hp && *items[i].revive == 1) continue;
        items_unknown = true;
        LOG("[nuzlocke] item %u isn't as expected: revives stay usable\n", items[i].id);
        return;
    }
    for (int i = 0; i < 3; i++) {
        if (off) items[i].hp_was = *items[i].hp;
        *items[i].revive = !off;
        *items[i].hp = off ? 0 : items[i].hp_was;
    }
    items_are_off = off;
    LOG("[nuzlocke] items that revive: %s\n", off ? "no effect" : "as usual");
}

// ---- the move that revives
static uint8_t *blessing_pp, blessing_was;  // (its PP in the table; NULL: not changed)
static bool blessing_unknown;
static void blessing_off(bool off) {
    if (off == !!blessing_pp || blessing_unknown) return;
    if (!off) {
        *blessing_pp = blessing_was, blessing_pp = NULL;
        LOG("[nuzlocke] Revival Blessing: as usual\n");
        return;
    }
    uint64_t map = rd64(MOVE_TABLE), n = map ? rd64(map + 0x70) : 0;
    if (!n) return;  // (not loaded yet: the next call tries again)
    uint64_t at = rd64(rd64(map + 0x68) + 8 * (REVIVAL_BLESSING % n));  // (a power of two buckets: the same as its mask)
    for (at = at ? rd64(at) : 0; at; at = rd64(at)) {
        if (rd64(at + 8) % n != REVIVAL_BLESSING % n) break;
        if (*(const uint16_t *)(uintptr_t)(at + 0x10) != REVIVAL_BLESSING) continue;
        uint8_t *pp = row_field(rd64(at + 0x18), MOVE_F_PP);
        if (!pp || *pp != 1) break;
        blessing_pp = pp, blessing_was = *pp, *pp = 0;
        LOG("[nuzlocke] Revival Blessing: 0 PP\n");
        return;
    }
    blessing_unknown = true;
    LOG("[nuzlocke] Revival Blessing isn't as expected: it keeps its PP\n");
}

// ---- the game over screen (runtime/ui/menu.mm, render thread)
bool rt_sv_nuzlocke_screen(void) { return atomic_load_explicit(&screen, memory_order_relaxed); }
// The i-th dead one, for the list; returns how many there are
int rt_sv_nuzlocke_dead(int i, char *name, size_t n, int *level) {
    pthread_mutex_lock(&lock);
    int k = ndead;
    if (i >= 0 && i < k) snprintf(name, n, "%s", dead_info[i].name[0] ? dead_info[i].name : "?"), *level = dead_info[i].level;
    pthread_mutex_unlock(&lock);
    return k;
}
void rt_sv_nuzlocke_give_up(void) {  // the adventure goes on without the rule
    pthread_mutex_lock(&lock);
    if (!given_up) given_up = true, note("given up");
    items_off(false), blessing_off(false);
    screen = false;
    pthread_mutex_unlock(&lock);
}

void rt_sv_nuzlocke_choose(bool nuzlocke, bool saved) {  // saved: the adventure has been saved already
    const char *t = getenv("LARECOMP_NUZLOCKE_TEST");
    pthread_mutex_lock(&lock);
    items_off(false), blessing_off(false);
    started = over = given_up = false, ndead = nareas = 0;
    memset(areas, 0, sizeof areas), memset(&battle, 0, sizeof battle);
    mode = !nuzlocke ? 0 : t && t[0] == '1' ? 2 : 1, choice = nuzlocke;
    LOG("[nuzlocke] new adventure: %s\n", nuzlocke ? "Nuzlocke" : "normal");
    if (saved) choice_write();
    pthread_mutex_unlock(&lock);
}
void rt_sv_nuzlocke_saved(void) {  // the save folder was committed
    pthread_mutex_lock(&lock);
    if (choice >= 0) choice_write();
    for (int i = 0; mode > 0 && i < nareas; i++)
        if (areas[i].unsaved) areas[i].unsaved = false, note_area(areas[i].label);
    pthread_mutex_unlock(&lock);
}
// Now and then, on the scripts' thread (framepace.c rt_sv_lua_call): the first Poké Ball is told as the player gets it, not
// at the next Pokémon's HP
void rt_sv_nuzlocke_frame(void) {
    pthread_mutex_lock(&lock);
    if (mode < 0) start();
    if (mode && !started && !given_up && find_bag()) start_check();
    pthread_mutex_unlock(&lock);
}

// ---- one catch per area: read from the game's scripts, on their thread
const uint8_t *rt_lua_find(uint64_t t, const char *name);  // framepace.c: t.name, its value first and the value's tag at +8
uint64_t rt_sv_view(uint64_t globals, const char *cls);    // sv_prologue.c: the open view of this class, 0: none
#define LUA_FALSE 0x01
#define LUA_TRUE 0x11
static uint8_t *lua_at(uint64_t t, uint32_t i) {  // t[i] (Table: flags 0xa, lsizenode 0xb, alimit 0xc, array 0x10, node 0x18)
    if (!t) return NULL;
    const uint8_t *p = (const uint8_t *)(uintptr_t)t;
    uint32_t array = rd32(t + 0xc);
    if (p[0xa] & 0x80) {  // (alimit is only a hint then: the array goes on to the next power of two)
        uint32_t n = 1;
        while (n < array) n *= 2;
        array = n;
    }
    if (i && i <= array) return (uint8_t *)(uintptr_t)(rd64(t + 0x10) + 16ull * (i - 1));
    for (uint32_t k = 0; k < 1u << p[0xb]; k++) {
        uint8_t *n = (uint8_t *)(uintptr_t)(rd64(t + 0x18) + 24ull * k);
        if (n[9] == 0x03 && rd64((uint64_t)(uintptr_t)n + 16) == i) return n;
    }
    return NULL;
}
static uint64_t lua_table(const uint8_t *v) { return v && (v[8] & 0x0f) == 5 ? rd64((uint64_t)(uintptr_t)v) : 0; }
static uint64_t lua_field(uint64_t t, const char *name) { return t ? lua_table(rt_lua_find(t, name)) : 0; }
static bool lua_true(const uint8_t *v) { return v && v[8] == LUA_TRUE; }

// The place name the player is in, as the game gets it for the map (F0D7...('locationNameMain')): the first area of the
// list that has one. "": none
static void area_now(uint64_t globals, char out[64]) {
    uint64_t list = lua_table(lua_at(lua_table(lua_at(lua_field(lua_field(globals, "CA082DAF0BF113D67"), "SC8223E31D3163519"), 4)), 1));
    out[0] = 0;
    for (uint32_t i = 0; list && i < 64; i++) {
        uint64_t area = lua_table(lua_at(list, i)), h = lua_field(lua_field(area, "paramStringTable"), "h");
        if (!area) return;
        const uint8_t *v = h ? rt_lua_find(h, "locationNameMain") : NULL;
        if (!v || v[8] != 0x44) continue;  // (a short string: length 0xb, bytes 0x18)
        uint64_t str = rd64((uint64_t)(uintptr_t)v);
        uint8_t n = *(const uint8_t *)(uintptr_t)(str + 0xb);
        if (!n || n >= 64) continue;
        memcpy(out, (const void *)(uintptr_t)(str + 0x18), n), out[n] = 0;
        return;
    }
}
static bool area_spent(const char *label) {
    for (int i = 0; i < nareas; i++) if (!strcmp(areas[i].label, label)) return true;
    return false;
}
static void battle_over(void) {
    if (battle.counts && !area_spent(battle.area) && nareas < MAX_AREAS) {
        snprintf(areas[nareas].label, sizeof areas[0].label, "%s", battle.area);
        areas[nareas++].unsaved = battle.caught;
        if (!battle.caught) note_area(battle.area);
        LOG("[nuzlocke] area %s spent: %s\n", battle.area, battle.caught ? "caught" : "not caught");
    }
    memset(&battle, 0, sizeof battle);
}
bool rt_sv_nuzlocke_wants_scripts(void) { return mode > 0 && started && !over && !given_up; }
void rt_sv_nuzlocke_script(uint64_t globals) {
    pthread_mutex_lock(&lock);
    // The battle: [12] its interface, made some time into it ([5]: ready, [13]: Poké Balls allowed), [14] its result ([6]: caught)
    uint64_t view = rt_sv_view(globals, "CA5A5606298DDCB29"), ui = view ? lua_table(lua_at(view, 12)) : 0;
    if (battle.view && battle.view != view) battle_over();
    if (ui && lua_true(lua_at(ui, 5))) {
        uint8_t *balls = lua_at(ui, 13);
        if (!battle.view) {
            battle.view = view;
            area_now(globals, battle.area);
            bool allowed = lua_true(balls);
            battle.blocked = allowed && battle.area[0] && area_spent(battle.area);
            battle.counts = allowed && battle.area[0] && !battle.blocked;
            LOG("[nuzlocke] battle in %s: %s\n", battle.area[0] ? battle.area : "no named area",
                !allowed ? "no Poké Balls in it" : battle.blocked ? "area spent, Poké Balls off" : battle.counts ? "the area's first" : "doesn't count");
            if (battle.blocked || battle.counts) menu_nuzlocke_area(battle.blocked);
        }
        if (battle.blocked && lua_true(balls)) balls[8] = LUA_FALSE;
    }
    if (battle.view && !battle.caught) battle.caught = lua_true(lua_at(lua_table(lua_at(view, 14)), 6));
    pthread_mutex_unlock(&lock);
}

RT_ON_RESET(sv_nuzlocke_reset) {  // (back at the start screen: the next game reads the file again; its memory is new)
    pthread_mutex_lock(&lock);
    mode = choice = -1, started = over = given_up = items_are_off = items_unknown = blessing_unknown = screen = false, ndead = nareas = 0, last_party = 0;
    blessing_pp = NULL;
    memset(dead_info, 0, sizeof dead_info), memset(areas, 0, sizeof areas), memset(&battle, 0, sizeof battle);
    pthread_mutex_unlock(&lock);
}

static void log_party(void) {  // (the prototype's log: the party, whenever it changes)
    uint64_t c[6];
    int n = party(c), o = 0;
    uint32_t h = (uint32_t)n;
    for (int i = 0; i < n; i++) h = h * 31 + core_ec(c[i]);
    if (h == last_party) return;
    last_party = h;
    if (n && over && !given_up) screen = true;  // (a save whose run is over, loaded)
    char line[200] = "";
    for (int i = 0; i < n; i++)
        o += snprintf(line + o, sizeof line - o, " %08x%s%s", core_ec(c[i]), is_egg(c[i]) ? " egg" : "", is_dead(core_ec(c[i])) ? " dead" : "");
    LOG("[nuzlocke] party of %d:%s\n", n, line);
}

// The HP to store. ec, level, max: the Pokémon's; old: its HP now; hp: what the game stores; caller: who asked.
uint32_t rt_sv_nuzlocke_hp(uint32_t ec, uint32_t level, uint32_t max, uint32_t old, uint32_t hp, uint64_t caller) {
    pthread_mutex_lock(&lock);
    if (mode < 0) start();
    uint32_t out = hp;
    if (mode) log_party(), items_off(!given_up), blessing_off(!given_up), start_check();
    if (mode && ec && started && !over && !given_up) {  // (EC 0: a Pokémon being made, not one yet)
        const char *what = NULL;
        if (is_dead(ec)) {
            if (hp && (caller == HEAL_FULL || caller == HEAL_ITEM) && party_dead()) {
                over = true, screen = true, what = "THE WHOLE PARTY IS DEAD: game over";
                note("over");
            } else {
                out = 0;
                if (hp) what = "heal blocked";
            }
        } else if (old && (!hp || (mode == 2 && hp < old && hp != max)) && in_party(ec)) {
            char name[40], line[96];
            mon_name(in_party(ec), name, sizeof name);
            out = 0, what = "DIED";
            if (ndead < MAX_DEAD) {
                dead_info[ndead].level = (uint8_t)level;
                memcpy(dead_info[ndead].name, name, sizeof name);
                dead[ndead++] = ec;
            }
            snprintf(line, sizeof line, "%08x Lv.%u %s", ec, level, name);
            note(line);
            menu_nuzlocke_died(name, (int)level);
        }
        if (what) LOG("[nuzlocke] ec %08x Lv.%u HP %u -> %u of %u, stored %u, from %#llx: %s\n", ec, level, old, hp, max, out,
                      (unsigned long long)caller, what);
    }
    pthread_mutex_unlock(&lock);
    return out;
}
