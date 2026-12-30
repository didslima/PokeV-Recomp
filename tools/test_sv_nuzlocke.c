// The Nuzlocke mode (runtime/hle/sv_nuzlocke.c) over a made-up party, one mode per run: argv[1] = off | on | test (the death
// rule, the game over, the record), or rules (the Battle Tower, the areas, the level cap: over made-up script tables)
#include <stdint.h>
static uint64_t owner_ptr;
static uint8_t order[128];
static uint64_t item_owner, move_table, save_owner, personal_slot;
#define PARTY_OWNER ((uint64_t)(uintptr_t)&owner_ptr)
#define PARTY_VTABLE 0x1234ull
#define BLOCK_ORDER ((uint64_t)(uintptr_t)order)
#define ITEM_OWNER ((uint64_t)(uintptr_t)&item_owner)
#define SAVE_OWNER ((uint64_t)(uintptr_t)&save_owner)
#define BAG_VTABLE 0x5678ull
#define MOVE_TABLE ((uint64_t)(uintptr_t)&move_table)
static unsigned guest_level_test(unsigned species, unsigned form, unsigned exp);
#define GUEST_LEVEL guest_level_test
#define PERSONAL_TABLE ((uint64_t)(uintptr_t)&personal_slot)
#include "../runtime/hle/sv_nuzlocke.c"
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

const char *g_save_dir = "save";
Settings g_settings;
static uint64_t now = 1;
uint64_t plat_now_ns(void) { return now; }
static int tower_state = TOWER_OFF, rules_hooked;
int sv_tower_state(void) { return tower_state; }
void sv_battle_rules_hook(void) { rules_hooked++; }
static bool room;
bool linkplay_in_room(void) { return room; }
static int area_said = -1, cap_said;
void menu_nuzlocke_area(int what) { area_said = what; }
void menu_nuzlocke_cap(int level) { cap_said = level; }
static void (*meanwhile)(void);  // what another thread does while the limits are worked out
static unsigned guest_level_test(unsigned species, unsigned form, unsigned exp) {  // (level^3, as a third of the species grow)
    (void)form;
    if (meanwhile) meanwhile();
    if (species == 4) exp *= 2;  // (one that grows faster)
    unsigned l = 1;
    while (l < 100 && (l + 1) * (l + 1) * (l + 1) <= exp) l++;
    return l;
}
const uint8_t *rt_lua_find(uint64_t t, const char *name) {  // (framepace.c's)
    for (int i = 0; i < 1 << *(const uint8_t *)(uintptr_t)(t + 0xb); i++) {
        const uint8_t *n = (const uint8_t *)(uintptr_t)(rd64(t + 0x18) + 24ull * (unsigned)i);
        if (n[9] == 0x44 && !strcmp((const char *)(uintptr_t)(*(const uint64_t *)(n + 16) + 0x18), name)) return n;
    }
    return NULL;
}
static uint64_t views[3];
uint64_t rt_sv_view(uint64_t globals, const char *cls, int nth) { (void)globals; assert(!strcmp(cls, "CA5A5606298DDCB29")); return nth < 3 ? views[nth] : 0; }

static uint64_t owner[8], obj[32], mon[8][16], core[8][8], calc[8][2];
static uint16_t data[8][0x148 / 2];
#define U(p) ((uint64_t)(uintptr_t)(p))

static int notices;
void menu_nuzlocke_died(const char *name, int level) { assert(!strcmp(name, "Zoé") && level == 50); notices++; }

// The item file: items 28, 29, 37 and 50 (Rare Candy), each row with its vtable before it
static struct {
    uint32_t root;
    uint16_t root_vt[4];
    int32_t to_root_vt;
    uint32_t vec, n, at[4];
    struct { uint16_t vt[2 + 58]; int32_t to_vt; uint32_t id; uint8_t hp, revive; } row[4];
} file;
#define row file.row
static uint64_t item_mgr[0x1b40 / 8], asset[0x200 / 8];
static void make_items(void) {
    static const uint16_t ids[4] = {28, 29, 37, 50};
    file.root = 12, file.root_vt[0] = 6, file.root_vt[2] = 4, file.to_root_vt = 8, file.vec = 4, file.n = 4;
    for (int i = 0; i < 4; i++) {
        row[i].vt[0] = sizeof row[i].vt, row[i].vt[2] = 4, row[i].vt[2 + 56] = 8, row[i].vt[2 + 57] = 9;
        row[i].to_vt = (int32_t)sizeof row[i].vt, row[i].id = ids[i], row[i].hp = (uint8_t)(200 + i), row[i].revive = 1;
        file.at[i] = (uint32_t)((uint8_t *)&row[i].to_vt - (uint8_t *)&file.at[i]);
    }
    item_owner = U(item_mgr), item_mgr[0x1b38 / 8] = U(asset), asset[0x1f0 / 8] = U(&file);
}
// The move map: Revival Blessing (1 PP) after another move in the same bucket
static struct { uint16_t vt[2 + 8]; int32_t to_vt; uint8_t pp; } move[2];
static uint64_t node[3][4], bucket[0x500], map[0x20];
static void make_moves(int buckets) {
    static const uint16_t ids[2] = {863 + 0x400, 863};
    memset(node, 0, sizeof node), memset(bucket, 0, sizeof bucket);
    for (int i = 0; i < 2; i++) {
        move[i].vt[0] = sizeof move[i].vt, move[i].vt[2 + 7] = 4, move[i].to_vt = (int32_t)sizeof move[i].vt;
        move[i].pp = i ? 1 : 15;
        node[i][1] = ids[i], node[i][2] = ids[i], node[i][3] = U(&move[i].to_vt);
    }
    int b = 863 % buckets, same = (863 + 0x400) % buckets == b;
    node[2][0] = same ? U(node[0]) : U(node[1]), node[0][0] = U(node[1]), bucket[b] = U(node[2]);
    map[0x68 / 8] = U(bucket), map[0x70 / 8] = (uint64_t)buckets, move_table = U(map);
}
static bool blessing_works(void) { assert(move[0].pp == 15); return move[1].pp == 1; }
static bool items_work(void) {
    bool on = row[0].revive;
    for (int i = 0; i < 3; i++) assert(row[i].revive == on && row[i].hp == (on ? 200 + i : 0));
    assert(row[3].revive == 1 && row[3].hp == 203);  // the Rare Candy: never touched
    assert(!move_table || blessing_works() == on);
    return on;
}

static uint64_t save_top[0x200 / 8], part[2], *parts[4] = {0}, bag[(0x40 + 16 * 60) / 8];
static int starts;
void menu_nuzlocke_started(void) { starts++; }

static void set_party(int n) { ((uint8_t *)obj)[0x90] = (uint8_t)n; }
static void member(int i, uint32_t ec, bool egg, bool encrypted) {
    uint16_t *w = data[i];
    for (int k = 4; k < 0x148 / 2; k++) w[k] = (uint16_t)(k * 77 + i);
    int at = (8 + 0x50 * order[4 * (ec >> 13 & 31) + 1] + 0x36) / 2;
    w[at] = (uint16_t)((w[at] & ~0x4000) | (egg ? 0x4000 : 0));
    int name = (8 + 0x50 * order[4 * (ec >> 13 & 31) + 1]) / 2;
    w[name] = 'Z', w[name + 1] = 'o', w[name + 2] = 0xe9, w[name + 3] = 0;
    w[0] = (uint16_t)ec, w[1] = ec >> 16, w[2] = 0, w[3] = 0;
    for (int k = 4; k < 0x148 / 2; k++) w[3] += w[k];
    uint32_t x = ec;
    for (int k = 4; encrypted && k < 0x148 / 2; k++) x = x * 0x41c64e6du + 0x6073u, w[k] ^= x >> 16;
    core[i][2] = U(w), ((uint8_t *)core[i])[0x18] = encrypted;
    core[i][1] = U(calc[i]), calc[i][0] = 7 ^ (encrypted ? (uint8_t)((ec * 0x41c64e6du + 0x6073u) >> 16) : 0);
    mon[i][14] = U(core[i]), obj[6 + i] = U(mon[i]);
}
static uint32_t hp(uint32_t ec, uint32_t old, uint32_t to, uint64_t from) { return rt_sv_nuzlocke_hp(ec, 50, 200, old, to, from); }

// ---- made-up script tables
static uint8_t heap[1 << 20];
static size_t used;
static uint64_t take(size_t n) { used = (used + 15) & ~(size_t)15; assert(used + n < sizeof heap); used += n; return U(heap + used - n); }
static uint64_t tab(int array, int lognodes) {
    uint64_t t = take(0x30);
    *(uint8_t *)(uintptr_t)(t + 0xb) = (uint8_t)lognodes, *(uint32_t *)(uintptr_t)(t + 0xc) = (uint32_t)array;
    *(uint64_t *)(uintptr_t)(t + 0x10) = take(16 * (size_t)array + 16), *(uint64_t *)(uintptr_t)(t + 0x18) = take((size_t)24 << lognodes);
    return t;
}
static uint64_t text(const char *s) {
    uint64_t t = take(0x18 + strlen(s) + 1);
    *(uint8_t *)(uintptr_t)(t + 0xb) = (uint8_t)strlen(s), strcpy((char *)(uintptr_t)(t + 0x18), s);
    return t;
}
static void val(uint8_t *at, uint8_t tag, uint64_t v) { memcpy(at, &v, 8), at[8] = tag; }
static void named(uint64_t t, const char *name, uint8_t tag, uint64_t v) {
    uint8_t *n = (uint8_t *)(uintptr_t)rt_lua_find(t, name);
    for (uint64_t k = rd64(t + 0x18); !n; k += 24) {
        assert(k < rd64(t + 0x18) + (24ull << *(uint8_t *)(uintptr_t)(t + 0xb)));
        uint8_t *free_ = (uint8_t *)(uintptr_t)k;
        if (!free_[9]) n = free_, n[9] = 0x44, *(uint64_t *)(uintptr_t)(k + 16) = text(name);
    }
    val(n, tag, v);
}
static uint64_t sub(uint64_t t, const char *name, int array, int lognodes) { uint64_t n = tab(array, lognodes); named(t, name, 0x45, n); return n; }
static void at(uint64_t t, uint32_t i, uint8_t tag, uint64_t v) { val(lua_at(t, i), tag, v); }

static uint64_t G, area_params, counts, flags, field_id, ui, result;
static uint64_t wild_party[32], holder[2];
static uint64_t setup;
static void must_catch(bool on) { at(setup, 124, on ? LUA_TRUE : LUA_FALSE, 0); }
static void make_world(void) {
    G = tab(0, 3);
    uint64_t list = tab(2, 0), slot = tab(4, 0), area = tab(0, 1);
    at(sub(sub(G, "CA082DAF0BF113D67", 0, 1), "SC8223E31D3163519", 4, 0), 4, 0x45, slot), at(slot, 1, 0x45, list), ((uint8_t *)(uintptr_t)rd64(list + 0x18))[9] = 0x03, at(list, 0, 0x45, area);  // (from 0, as the scripts' lists are)
    area_params = sub(sub(area, "paramStringTable", 0, 1), "h", 0, 2);
    uint64_t save = sub(G, "C10578806AC30DCA3", 0, 2);
    counts = sub(sub(save, "S971699EB064C6350", 0, 1), "h", 0, 6), flags = sub(sub(save, "SBA6FF574C1C9AA09", 0, 1), "h", 0, 2);
    field_id = sub(sub(sub(G, "C8F93126DACB9F8DD", 0, 1), "S93A2C11A3020463D", 0, 1), "currentFieldId", 2, 0);
    at(field_id, 2, 0x03, 0);
    for (int i = 0; i < NBOSSES; i++) named(counts, BOSSES[i].flag, 0x03, 0);
    named(flags, LAST_FLAG, LUA_FALSE, 0);
    // three views of the class: an idle one, the battle, another idle one
    for (int i = 0; i < 3; i++) {
        views[i] = tab(20, 0);
        uint64_t u = tab(20, 0), r = tab(12, 0);
        at(views[i], 12, 0x45, u), at(views[i], 14, 0x45, r), at(u, 5, LUA_FALSE, 0), at(u, 13, LUA_TRUE, 0), at(r, 6, LUA_FALSE, 0);
        if (i == 1) ui = u, result = r;
    }
    setup = tab(8, 1);
    uint64_t parties = tab(2, 0), ud = take(64);
    at(views[1], 13, 0x45, setup), at(setup, 5, 0x45, parties), ((uint8_t *)(uintptr_t)rd64(setup + 0x18))[9] = 0x03, *(uint64_t *)(uintptr_t)(rd64(setup + 0x18) + 16) = 124, must_catch(false), at(parties, 1, 0x47, ud);
    *(uint64_t *)(uintptr_t)(ud + 32) = U(holder), holder[1] = U(wild_party);
    wild_party[0] = PARTY_VTABLE, ((uint8_t *)wild_party)[0x90] = 1;
}
static void place(const char *label) { named(area_params, "locationNameMain", label ? 0x44 : 0, label ? text(label) : 0); }
static void frames(int n) { while (n--) rt_sv_nuzlocke_script(G); }
// the game's species map: rows of {species, form, what its eggs hatch}, in few buckets (chains), some rows without the field;
// NO_EGG: the field is there and 0
#define NO_EGG 0xffff
static const uint16_t SPECIES[][3] = {{1, 0, 1}, {2, 0, 1}, {915, 0, 915}, {916, 0, 915}, {133, 0, 133}, {134, 0, 133}, {700, 0, 133},
    {194, 0, 194}, {194, 1, 194}, {195, 0, 194}, {1009, 0, 194}, {25, 0, 172}, {172, 0, 172}, {128, 0, 128}, {128, 1, 128}, {300, 0, 0},
    {976, 0, NO_EGG}, {976, 1, NO_EGG}, {977, 0, NO_EGG}};
#define NSPECIES (int)(sizeof SPECIES / sizeof *SPECIES)
static void make_species(int buckets) {
    static struct { uint16_t vt[2 + 16]; int32_t to_vt; uint16_t hatch[4]; } rows[NSPECIES];
    static uint64_t nodes[NSPECIES + 1][4], heads[64], species_map[0x20], instance;
    memset(nodes, 0, sizeof nodes), memset(heads, 0, sizeof heads);
    uint64_t *last = nodes[NSPECIES];
    for (int b = 0; b < buckets; b++)  // (one list; a bucket points at the node before its first)
        for (int i = 0; i < NSPECIES; i++) {
            uint64_t key = SPECIES[i][0] * 10000ull + SPECIES[i][1];
            if (key % (unsigned)buckets != (unsigned)b) continue;
            rows[i].vt[0] = SPECIES[i][2] ? sizeof rows[i].vt : 6, rows[i].vt[2 + 15] = 4, rows[i].to_vt = sizeof rows[i].vt, rows[i].hatch[0] = SPECIES[i][2] == NO_EGG ? 0 : SPECIES[i][2];
            nodes[i][1] = nodes[i][2] = key, nodes[i][3] = U(&rows[i].to_vt);
            if (!heads[b]) heads[b] = U(last);
            last[0] = U(nodes[i]), last = nodes[i];
        }
    species_map[0x68 / 8] = U(heads), species_map[0x70 / 8] = (uint64_t)buckets, instance = U(species_map), personal_slot = U(&instance);
}
static uint16_t wild_species = 1;
static uint8_t wild_form;
static void wild(bool shiny) {
    member(7, 0x99990001, false, true);
    uint16_t w[0x148 / 2];
    int a = read_block(U(core[7]), w, 0);
    assert(a);
    member(7, 0x99990001, false, false);
    data[7][a + 2] = 100, data[7][a + 3] = 200, data[7][a + 10] = 300, data[7][a + 11] = (uint16_t)(100 ^ 200 ^ 300 ^ (shiny ? 15 : 16));
    data[7][a] = wild_species, data[7][a + 14] = wild_form, data[7][3] = 0;
    for (int k = 4; k < 0x148 / 2; k++) data[7][3] += data[7][k];
    wild_party[6] = U(mon[7]);
}
// a battle from its first frame to its last -> were Poké Balls allowed in it?
static bool fight(bool balls, bool shiny, bool caught) {
    wild(shiny), at(ui, 13, balls ? LUA_TRUE : LUA_FALSE, 0), at(result, 6, LUA_FALSE, 0), frames(2);
    at(ui, 5, LUA_TRUE, 0), frames(3);
    bool allowed = lua_true(lua_at(ui, 13));
    at(result, 6, caught ? LUA_TRUE : LUA_FALSE, 0), at(ui, 5, LUA_FALSE, 0), frames(2);
    assert(!battle.view);
    return allowed;
}
static void battle_opens(void) { at(ui, 5, LUA_TRUE, 0), frames(1); }
static void battle_closes(void) { at(ui, 5, LUA_FALSE, 0), frames(1); }
static void exp_set(int i, uint32_t ec, uint16_t species) {
    uint16_t w[0x148 / 2];
    member(i, ec, false, false);
    int a = read_block(U(core[i]), w, 0);
    data[i][3] += (uint16_t)(species - data[i][a]), data[i][a] = species;
}
static char *record(void) { size_t n; return slurp("save/save_0/nuzlocke.txt", &n); }
static void put_record(const char *path, const char *t) { FILE *f = fopen(path, "wb"); fputs(t, f), fclose(f); }
static void again(void) { sv_nuzlocke_reset(), make_items(), make_moves(0x400); }

static int asked;
static void a_gains(void) { asked++, assert(rt_sv_nuzlocke_exp(0x11112345, 100, 90000) == 15 * 15 * 15); }

static void rules(void) {
    const uint32_t A = 0x11112345, B = 0x2222abcd, C = 0x33330001, BOXED = 0x44440001;
    setenv("LARECOMP_NUZLOCKE", "1", 1);
    make_items(), make_moves(0x400), make_world(), place("PLACENAME_a"), wild(false);
    owner_ptr = U(owner), owner[5] = U(obj), obj[0] = PARTY_VTABLE;
    member(0, A, false, true), member(1, B, false, false), member(2, C, false, true), set_party(3);
    parts[0] = parts[3] = part, parts[2] = bag, save_owner = U(save_top);
    save_top[0x1c0 / 8] = U(parts), save_top[0x1c8 / 8] = U(parts + 4), bag[0] = BAG_VTABLE;
    ((uint32_t *)bag)[(0x40 + 16 * 4 + 4) / 4] = 10;

    // one Pokémon in two boxes of the game's memory is one: its EC. The boxes' own are never asked about
    assert(!rt_sv_nuzlocke_active() && !rt_sv_nuzlocke_strict());  // (the save isn't read yet)
    assert(hp(BOXED, 80, 0, 0) == 0 && !ndead && started && rt_sv_nuzlocke_active() && rt_sv_nuzlocke_strict());

    // ---- the Battle Tower: nothing that faints there is dead, on any side of its battles' ends
    tower_state = TOWER_READY, frames(1);
    battle_opens(), tower_state = TOWER_RUNNING, frames(1);
    assert(hp(A, 80, 0, 0) == 0 && hp(B, 80, 0, 0) == 0 && hp(C, 80, 0, 0) == 0 && !ndead && !notices);
    assert(hp(A, 0, 200, HEAL_FULL) == 200 && !over && !rt_sv_nuzlocke_screen() && hp(B, 0, 200, HEAL_FULL) == 200);  // the whole party: no game over
    assert(hp(A, 0, 50, 0) == 50 && blessing_works());  // (its own battles keep every move)
    battle_closes(), battle_opens();                     // the next one of the four
    tower_state = TOWER_READY;                           // its last: the script knows before the HP is written, or after
    assert(hp(A, 80, 0, 0) == 0 && !ndead);
    frames(3), now += TOWER_TAIL_NS * 3, frames(1);
    assert(hp(A, 80, 0, 0) == 0 && !ndead);              // (however long its end takes)
    battle_closes();
    assert(hp(A, 80, 0, 0) == 0 && !ndead);
    frames(1), now += TOWER_TAIL_NS - 1, frames(1);
    assert(tower.on && hp(A, 80, 0, 0) == 0 && !ndead);
    now += 1, frames(1), assert(!tower.on);              // over: nothing is left of it
    assert(hp(A, 0, 200, HEAL_FULL) == 200 && hp(A, 80, 80, 0) == 80 && !blessing_works());
    // left, and a battle on the road at once: that one counts
    battle_opens(), tower_state = TOWER_RUNNING, frames(1), battle_closes();
    tower_state = TOWER_READY, frames(1), assert(tower.on);
    battle_opens(), frames(1), assert(!tower.on);
    assert(hp(C, 80, 0, 0) == 0 && ndead == 1 && notices == 1 && is_dead(C));
    battle_closes();
    // no script seen between the draw and the first HP: the HP hook looks by itself
    tower_state = TOWER_RUNNING;
    assert(hp(A, 80, 0, 0) == 0 && ndead == 1 && tower.on);
    assert(hp(C, 0, 200, HEAL_FULL) == 0);               // the dead stay dead there too
    obj[6] = U(mon[2]), set_party(1);                    // a party of the dead alone, healed there: no game over from it
    assert(hp(C, 0, 200, HEAL_FULL) == 0 && !over && !rt_sv_nuzlocke_screen());
    obj[6] = U(mon[0]), set_party(3);
    again(), tower_state = TOWER_READY;                  // the game closed in the middle of a tournament: no flag left over
    assert(hp(A, 80, 80, 0) == 80 && !tower.on && ndead == 1);

    // ---- one catch per area
    assert(fight(true, false, false) && area_said == 0 && !nareas);  // fled, won or missed: the area is still free
    assert(fight(true, false, false) && !fight(false, false, false) && !fight(false, false, true) && !nareas);  // (a raid's catch isn't an area's)
    assert(fight(true, true, true) && area_said == 2 && !nareas);    // a shiny one uses nothing up
    assert(fight(true, false, true) && nareas == 1 && area_spent("PLACENAME_a"));
    assert(!fight(true, false, false) && area_said == 1);            // used up: no balls
    assert(fight(true, true, true) && area_said == 2 && nareas == 1);  // ... but for a shiny one
    char *r = record();
    assert(!strstr(r, "area ") && !strstr(r, "caught")), free(r);    // not before the game's own save
    again(), assert(hp(A, 80, 80, 0) == 80 && !nareas);              // closed without saving: the Pokémon is gone, the area free
    assert(fight(true, false, true) && !fight(true, false, false));
    rt_sv_nuzlocke_saved(), r = record();
    assert(strstr(r, "\narea PLACENAME_a\n") && strstr(r, " caught Lv.7 Zoé\n")), free(r);
    again(), assert(hp(A, 80, 80, 0) == 80 && nareas == 1 && !fight(true, false, false));
    place("PLACENAME_b"), assert(fight(true, false, true) && nareas == 2);
    place("PLACENAME_a"), assert(!fight(true, false, false));        // back to the first one
    place(NULL), assert(fight(true, false, true) && !fight(true, false, false) && area_spent("unnamed_0"));  // no name: one for each map
    at(field_id, 2, 0x03, 1), assert(fight(true, false, false)), at(field_id, 2, 0x03, 0);
    room = true, assert(!rt_sv_nuzlocke_wants_scripts()), room = false;

    // ---- the Dupes Clause (until here the species table wasn't there: no family is known, and nothing is refused for it)
    assert(!nfamilies);
    for (int buckets = 1; buckets <= 64; buckets = buckets == 1 ? 7 : buckets == 7 ? 64 : 65) {  // (a list, a prime, a power of two)
        make_species(buckets);
        for (int i = 0; i < NSPECIES; i++) {
            wild_species = SPECIES[i][0], wild_form = (uint8_t)SPECIES[i][1], wild(false);
            assert(family_of(U(core[7])) == (SPECIES[i][2] == NO_EGG ? 976 : SPECIES[i][2]));
        }
        wild_species = 25, wild_form = 9, wild(false), assert(family_of(U(core[7])) == 172);  // a form without a row
        wild_species = 999, wild(false), assert(!family_of(U(core[7])));
    }
#define MEET(sp, fm, balls, shiny, caught) (wild_species = (sp), wild_form = (fm), fight(balls, shiny, caught))
    place("PLACENAME_d1");
    assert(MEET(915, 0, true, false, false) && area_said == 0 && !nfamilies);   // missed: neither the family nor the area
    int used_up = nareas;
    assert(MEET(915, 0, true, false, true) && nareas == used_up + 1 && family_caught(915) && nfamilies == 1);
    place("PLACENAME_d2");
    assert(!MEET(915, 0, true, false, false) && area_said == 3 && nareas == used_up + 1);  // the same species
    assert(!MEET(916, 0, true, false, false) && area_said == 3 && nareas == used_up + 1);  // its evolution
    assert(MEET(916, 0, true, true, true) && area_said == 2 && nareas == used_up + 1 && nfamilies == 1);  // a shiny one: still may be
    assert(MEET(134, 0, true, false, true) && area_said == 0 && nareas == used_up + 2);    // the area was free all along: Vaporeon
    assert(!MEET(1, 0, true, false, false) && area_said == 1);                             // now it is used up, for a new family too
    place("PLACENAME_d3");
    assert(!MEET(133, 0, true, false, false) && !MEET(700, 0, true, false, false) && area_said == 3);  // Eevee, Sylveon: other branches
    assert(MEET(2, 0, true, true, true) && nareas == used_up + 2 && family_caught(1));     // a shiny one's family counts from then on
    assert(!MEET(1, 0, true, false, false) && area_said == 3);
    area_said = -1;
    assert(!MEET(1009, 0, false, false, true) && area_said == -1 && nareas == used_up + 2 && family_caught(194));  // caught in a raid (Clodsire): no area, its family
    assert(!MEET(195, 0, true, false, false) && !MEET(194, 0, true, false, false) && !MEET(194, 1, true, false, false));  // regional forms: one family
    assert(!MEET(1009, 0, false, false, true) && nfamilies == 4 && nareas == used_up + 2);  // raids are never refused
    assert(MEET(300, 0, true, false, false) && area_said == 0);                             // (a row without the field: allowed)
    assert(!MEET(977, 0, false, false, true) && family_caught(976) && nfamilies == 5);       // Gholdengo in a raid: no egg hatches it, a family all the same
    assert(!MEET(976, 0, true, false, false) && !MEET(976, 1, true, false, false) && area_said == 3 && nareas == used_up + 2);
    char *f = record();
    assert(!strstr(f, "family ")), free(f);
    again(), hp(A, 80, 80, 0), assert(!nfamilies && MEET(915, 0, true, false, false));      // closed without saving: they are gone
    assert(MEET(915, 0, true, false, true) && !MEET(134, 0, false, false, true));
    rt_sv_nuzlocke_saved(), f = record();
    assert(strstr(f, "\nfamily 915 Zoé\n") && strstr(f, "\nfamily 133 Zoé\n")), free(f);
    // whatever becomes of it: dead, in a Box, released. Only the record is asked
    set_party(1), again(), assert(hp(A, 80, 80, 0) == 80 && nfamilies == 2 && family_caught(915));
    place("PLACENAME_d4"), assert(!MEET(916, 0, true, false, false) && area_said == 3);
    set_party(3), assert(!MEET(916, 0, true, false, false) && area_said == 3);
    member(1, 0x55550001, false, false), assert(hp(0x55550001, 80, 0, 0) == 0 && is_dead(0x55550001));  // a death is written at once, the families stay
    assert(!MEET(1, 0, false, false, true) && nfamilies == 3 && hp(A, 80, 0, 0) == 0);  // caught, then a death before the game's save: not with it
    f = record(), assert(strstr(f, "11112345 Lv.50") && !strstr(f, "family 1 ")), free(f);
    again(), hp(C, 0, 0, 0), assert(nfamilies == 2 && ndead == 3 && !MEET(915, 0, true, false, false));
    NuzlockeStatus fs;
    rt_sv_nuzlocke_status(&fs), assert(fs.families == 2);
    // another copy of the save put back, from before: its own families
    f = record(), remove("save/save_0/nuzlocke.txt"), put_record("save/save_0/nuzlocke.txt", "nuzlocke 2\nstarted\n33330001 Lv.50 Zoé\narea PLACENAME_a\narea PLACENAME_b\narea unnamed_0\nfamily 915 Zoé\nfamily x\nfamily 99999999 y\nfamily 0 z\nfamily 915 twice\n");
    again(), hp(A, 80, 80, 0), assert(nfamilies == 1 && ndead == 1 && nareas == 3 && MEET(134, 0, true, false, false) && !MEET(916, 0, true, false, false));
    free(f), remove("save/save_0/nuzlocke.txt.damaged"), keep_damaged = false;
    member(1, B, false, false), wild_species = 300, wild_form = 0;

    // ---- the story's own catches: after the battle, Poké Balls off during it (as the game has them), or even on
    make_species(7), area_said = -1;
    rt_sv_nuzlocke_saved();
    char *before = record();
    for (int balls = 0; balls < 2; balls++) {
        again(), remove("save/save_0/nuzlocke.txt"), put_record("save/save_0/nuzlocke.txt", "nuzlocke 2\nstarted\n"), again(), hp(A, 80, 80, 0);
        place("PLACENAME_s1"), assert(!nareas && !nfamilies);
        must_catch(true), assert(MEET(133, 0, balls, false, false) == balls && !nareas && !nfamilies);  // lost: nothing
        assert(MEET(133, 0, balls, false, true) == balls && !nareas && family_caught(133));  // a free area stays free
        must_catch(false), assert(MEET(915, 0, true, false, true) && nareas == 1);           // for one ordinary catch
        must_catch(true), area_said = -1;
        assert(MEET(1, 0, balls, false, true) == balls && nareas == 1 && family_caught(1));  // in a used area
        assert(MEET(134, 0, balls, false, true) == balls && nareas == 1 && area_said == -1); // of a family caught before, too
        assert(MEET(25, 0, balls, true, true) == balls && nareas == 1);                      // shiny
        must_catch(false);
        assert(!MEET(128, 0, true, false, false) && area_said == 1);                         // right after: refused as before
        assert(MEET(128, 0, true, true, true) && area_said == 2 && nareas == 1);             // (the Shiny Clause)
        assert(!MEET(194, 0, false, false, true) && nareas == 1 && family_caught(194));      // (a raid)
        place("PLACENAME_s2");
        assert(!MEET(2, 0, true, false, false) && area_said == 3 && nareas == 1);            // its family is caught (the Dupes Clause)
        must_catch(true), battle_opens(), assert(battle.view && !battle.counts && !battle.blocked);
        must_catch(false), battle_closes(), assert(!battle.view && !battle.counts && nareas == 1);  // nothing left of it
        rt_sv_nuzlocke_saved(), f = record();
        assert(strstr(f, "nuzlocke 2\n") && strstr(f, "area PLACENAME_s1\n") && !strstr(f, "PLACENAME_s2") && strstr(f, "family 1 ")), free(f);
        again(), hp(A, 80, 80, 0), place("PLACENAME_s1"), assert(nareas == 1 && !MEET(300, 0, true, false, false) && area_said == 1);  // and after a restart
    }
    put_record("save/save_0/nuzlocke.txt", before), free(before), again(), hp(A, 80, 80, 0);
    wild_species = 300, wild_form = 0;

    // ---- the level cap
    frames(16);
    assert(rules_hooked && cap == 15 && cap_boss == 0);
    exp_set(0, A, 1), exp_set(1, B, 2), frames(16);
    const uint32_t E = 15 * 15 * 15;
    assert(rt_sv_nuzlocke_exp(A, 100, 200) == 200 && rt_sv_nuzlocke_exp(A, 100, E) == E && !cap_said);   // below, exactly at
    assert(rt_sv_nuzlocke_exp(A, 100, E + 1) == E && cap_said == -15);                                      // across it: not a point more
    cap_said = 0;
    assert(rt_sv_nuzlocke_exp(A, E, EXP_MAX) == E && rt_sv_nuzlocke_exp(A, E + 9, E + 500) == E + 9 && !cap_said);  // at it, past it; told once
    assert(rt_sv_nuzlocke_exp(BOXED, 0, 90000) == 90000 && rt_sv_nuzlocke_exp(0, 0, 90000) == 90000);  // being made, a wild one
    assert(rt_sv_nuzlocke_exp(A, 90000, 50) == 50);
    // the party in another order, with a new one first: the others keep their limits while the new one's is worked out, told once still
    exp_set(3, 0x66660001, 3), obj[6] = U(mon[3]), obj[7] = U(mon[0]), obj[8] = U(mon[1]);
    meanwhile = a_gains, frames(16), meanwhile = NULL;
    assert(asked && !cap_said && rt_sv_nuzlocke_exp(A, 100, 90000) == E && rt_sv_nuzlocke_exp(B, 100, 90000) == E && cap_said == -15);
    cap_said = 0, assert(rt_sv_nuzlocke_exp(0x66660001, 100, 90000) == E && cap_said == -15);
    obj[6] = U(mon[0]), obj[7] = U(mon[1]), obj[8] = U(mon[2]), frames(16), cap_said = 0;
    exp_set(0, A, 4), frames(16), assert(rt_sv_nuzlocke_exp(A, 100, 90000) == E / 2 + 1 && !cap_said), exp_set(0, A, 1), frames(16);  // (evolved: another limit)
    room = true, assert(rt_sv_nuzlocke_exp(A, 100, 90000) == 90000), room = false;
    named(counts, "WEVT_GYM_KUSA_CLEAR", 0x03, 1), frames(16), assert(cap == 15);   // the second gym first: still the first one's
    named(counts, "WEVT_GYM_MUSHI_CLEAR", 0x03, 2), frames(16), assert(cap == 16 && cap_said == 16);
    named(counts, "WEVT_NUSHI_IWA_CLEAR", 0x03, 1), frames(32), assert(cap == 20 && rt_sv_nuzlocke_exp(A, 100, 90000) == 8000);
    for (int i = 0; i < NBOSSES; i++) if (i != 5) named(counts, BOSSES[i].flag, 0x03, 1);
    frames(16), assert(cap == 24 && cap_boss == 5);
    named(counts, BOSSES[5].flag, 0x03, 1), frames(32), assert(cap == LAST_LEVEL && rt_sv_nuzlocke_exp(B, 1, 900000) == 67 * 67 * 67);
    named(flags, LAST_FLAG, LUA_TRUE, 0), frames(32), assert(!cap && rt_sv_nuzlocke_exp(A, 100, 900000) == 900000);
    named(flags, LAST_FLAG, LUA_FALSE, 0), named(counts, BOSSES[3].flag, 0, 0), frames(16), assert(!cap);  // one isn't there: no cap
    named(counts, BOSSES[3].flag, 0x03, 0), frames(32), assert(cap == 20);

    // ---- rules turned off (F1 or the start screen): each on its own, kept in the record
    {
        for (int i = 0; i < NUZ_RULES; i++) assert(rt_sv_nuzlocke_rule_on(i) && rt_sv_nuzlocke_rule(i));  // all, unless said
        place("PLACENAME_r"), wild_species = 300, wild_form = 0;
        assert(fight(true, false, true) && !fight(true, false, false));
        rt_sv_nuzlocke_set_rule(NUZ_AREAS, false), area_said = -1;
        assert(!rt_sv_nuzlocke_rule(NUZ_AREAS) && fight(true, false, false) && area_said == -1);  // no area line either
        rt_sv_nuzlocke_set_rule(NUZ_AREAS, true), assert(!fight(true, false, false));
        rt_sv_nuzlocke_set_rule(NUZ_CAP, false);
        assert(rt_sv_nuzlocke_exp(A, 100, 90000) == 90000);
        for (int i = 0; i < NUZ_RULES; i++) rt_sv_nuzlocke_set_rule(i, false);
        char *o = record();
        assert(strstr(o, "\noff areas\n") && strstr(o, "\noff expshare\n")), free(o);
        again(), hp(A, 80, 80, 0);
        for (int i = 0; i < NUZ_RULES; i++) assert(!rt_sv_nuzlocke_rule_on(i) && !rt_sv_nuzlocke_rule(i));
        assert(rt_sv_nuzlocke_active() && rt_sv_nuzlocke_strict() && is_dead(0x55550001) == false && ndead == 1);  // death stays
        for (int i = 0; i < NUZ_RULES; i++) rt_sv_nuzlocke_set_rule(i, true);
        o = record(), assert(!strstr(o, "\noff ")), free(o);
        again(), hp(A, 80, 80, 0), frames(32), assert(cap == 20 && rt_sv_nuzlocke_rule(NUZ_CAP));
        wild_species = 300;
    }

    // ---- the record: whole, half written, edited, of the first version
    NuzlockeStatus st;
    rt_sv_nuzlocke_status(&st);
    assert(st.on && st.started && !st.tower && st.dead == 1 && st.party == 3 && st.alive == 2 && st.areas == 3 && st.cap == 20 && !strcmp(st.boss, "Bombirdier"));
    NuzlockeEvent e;
    event("caught", true, "Lv.7 Zoé"), rt_sv_nuzlocke_status(&st);
    assert(rt_sv_nuzlocke_event(0, &e) && !strcmp(e.kind, "caught") && !rt_sv_nuzlocke_event(st.events, &e));
    rt_sv_nuzlocke_saved(), r = record();
    again(), hp(A, 80, 80, 0);
    rt_sv_nuzlocke_status(&st), assert(st.dead == 1 && st.areas == 3 && st.families == 1 && nevents == 1 && access("save/save_0/nuzlocke.txt.new", F_OK));
    char *cut = strdup(r);
    cut[strlen(cut) / 2] = 0;
    put_record("save/save_0/nuzlocke.txt.new", cut);  // stopped while writing the new one: the old one stands
    again(), hp(A, 80, 80, 0), assert(ndead == 1 && nareas == 3 && !keep_damaged);
    put_record("save/save_0/nuzlocke.txt", cut), put_record("save/save_0/nuzlocke.txt.new", r);  // the new one whole, the old one not
    again(), hp(A, 80, 80, 0), assert(ndead == 1 && nareas == 3 && !keep_damaged);
    remove("save/save_0/nuzlocke.txt"), again(), hp(A, 80, 80, 0), assert(ndead == 1 && nareas == 3);
    remove("save/save_0/nuzlocke.txt.new");
    char *edited = strdup(r);
    memcpy(strstr(edited, "33330001"), "33330002", 8);
    put_record("save/save_0/nuzlocke.txt", edited);  // changed by hand: what it says counts, and it is kept aside
    again(), hp(A, 80, 80, 0), assert(ndead == 1 && is_dead(0x33330002) && keep_damaged);
    assert(!mkdir("save/save_0/nuzlocke.txt.new", 0755)), member(2, C, false, true);  // it can't be written: the old one is left where it is
    size_t was_n;
    remove("save/save_0/nuzlocke.txt.damaged");  // (from the tests before)
    event("caught", false, "x"), state_write(), assert(keep_damaged);
    char *was = slurp("save/save_0/nuzlocke.txt", &was_n);
    assert(was && !strcmp(was, edited) && access("save/save_0/nuzlocke.txt.damaged", F_OK) && !rmdir("save/save_0/nuzlocke.txt.new")), free(was);
    member(2, C, false, true), assert(hp(C, 80, 0, 0) == 0 && ndead == 2);
    size_t n;
    char *kept = slurp("save/save_0/nuzlocke.txt.damaged", &n);
    assert(kept && !strcmp(kept, edited));
    put_record("save/save_0/nuzlocke.txt", "nuzlocke\nstarted\n33330001 Lv.12 Old one\narea PLACENAME_z\n");  // the first version
    again(), hp(A, 80, 80, 0), assert(started && ndead == 1 && is_dead(C) && !strcmp(dead_info[0].name, "Old one") && dead_info[0].level == 12 && !nareas && !keep_damaged);

    // ---- game over: the party alone, together, an empty slot, over again after a restart
    assert(hp(A, 80, 0, 0) == 0 && hp(B, 80, 0, 0) == 0 && ndead == 3 && !over);  // several in one battle
    obj[6 + 1] = 0;
    assert(hp(A, 0, 200, HEAL_FULL) == 200 && over && rt_sv_nuzlocke_screen() && !rt_sv_nuzlocke_active());
    obj[6 + 1] = U(mon[1]);
    again(), assert(!rt_sv_nuzlocke_screen() && hp(A, 0, 80, 0) == 80 && over && rt_sv_nuzlocke_screen());
    assert(rt_sv_nuzlocke_exp(A, 100, 900000) == 900000 && !rt_sv_nuzlocke_wants_scripts());

    // ---- a normal adventure: nothing at all
    wild_species = 916;
    unsetenv("LARECOMP_NUZLOCKE"), remove("save/save_0/nuzlocke.txt");
    again(), assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 80, 0) == 80 && !mode && items_work());
    frames(20), assert(!rt_sv_nuzlocke_active() && !rt_sv_nuzlocke_strict() && !rt_sv_nuzlocke_wants_scripts());
    assert(fight(true, false, true) && fight(true, false, true) && rt_sv_nuzlocke_exp(A, 100, 900000) == 900000);
    assert(access("save/save_0/nuzlocke.txt", F_OK));
}

int main(int argc, char **argv) {
    assert(argc == 2 && !mkdir("save", 0755) && !mkdir("save/save_0", 0755));
    bool on = strcmp(argv[1], "off"), any = !strcmp(argv[1], "test");
    if (on) setenv("LARECOMP_NUZLOCKE", "1", 1);
    if (any) setenv("LARECOMP_NUZLOCKE_TEST", "1", 1);
    for (int i = 0; i < 32; i++) for (int k = 0; k < 4; k++) order[4 * i + k] = (uint8_t)((i + k) & 3);
    if (!strcmp(argv[1], "rules")) { unsetenv("LARECOMP_NUZLOCKE"), rules(), puts("ok"); return 0; }
    const uint32_t A = 0x11112345, C = 0x2222abcd, EGG = 0x3333e777, WILD = 0x99990001;

    assert(hp(A, 80, 0, 0) == 0 && ndead == 0);  // no party yet: nobody dies
    make_items(), make_moves(0x400);             // (the table loads later than the first call)
    assert(hp(A, 80, 80, 0) == 80 && items_work() == !on);
    owner_ptr = U(owner), owner[5] = U(obj), obj[0] = PARTY_VTABLE;
    member(0, A, false, true), member(1, C, false, false), member(2, EGG, true, true);
    set_party(3);
    assert(is_egg(U(core[2])) && !is_egg(U(core[0])) && !is_egg(U(core[1])));
    member(3, EGG, true, false);
    assert(is_egg(U(core[3])));

    parts[0] = parts[3] = part, parts[2] = bag, save_owner = U(save_top);  // (its parts aren't there yet)
    set_party(0);
    assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 200, 0) == 200);
    set_party(3);
    save_top[0x1c0 / 8] = U(parts), save_top[0x1c8 / 8] = U(parts + 4), bag[0] = BAG_VTABLE;
    ((uint32_t *)bag)[(0x40 + 16 * 17 + 4) / 4] = 5;  // Potions, no Poké Ball: the prologue
    assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 200, HEAL_FULL) == 200 && !ndead && !over && !starts);
    ((uint32_t *)bag)[(0x40 + 16 * 4 + 4) / 4] = 10;
    assert(hp(A, 200, 200, 0) == 200 && hp(A, 100, 200, 0) == 200 && starts == on);  // the living heal
    assert(hp(A, 220, 200, 0) == 200);              // a smaller maximum after the stats are worked out again
    assert(hp(0, 90, 0, 0) == 0 && hp(0, 0, 90, 0) == 90);
    assert(hp(WILD, 90, 0, 0) == 0 && hp(WILD, 0, 90, 0) == 90 && ndead == 0);  // not the player's
    assert(hp(C, 0, 0, 0) == 0 && ndead == 0);      // HP 0 before it was filled in isn't a death
    assert(hp(C, 200, 150, 0) == (any ? 0 : 150));  // damage
    assert(hp(C, 80, 0, 0) == 0);                   // faints
    assert(hp(C, 0, 200, 0) == (on ? 0 : 200));     // and stays so, whatever heals it
    assert(hp(C, 0, 200, HEAL_FULL) == (on ? 0 : 200) && hp(C, 0, 100, HEAL_ITEM) == (on ? 0 : 100));
    assert(!over && ndead == on);

    assert(notices == on && !rt_sv_nuzlocke_screen());

    sv_nuzlocke_reset(), make_items(), make_moves(0x4cf);  // the next session, the Poké Balls all thrown
    ((uint32_t *)bag)[(0x40 + 16 * 4 + 4) / 4] = 0;
    assert(hp(C, 0, 200, HEAL_FULL) == (on ? 0 : 200));

    assert(hp(A, 80, 0, 0) == 0);                   // the last one (an egg can't fight)
    assert(hp(A, 0, 48, 0) == (on ? 0 : 48) && !over);  // the battle's own copies: not a heal
    assert(hp(A, 0, 200, HEAL_FULL) == 200 && over == on);  // the Pokémon Center: the run is over
    assert(hp(C, 0, 100, HEAL_ITEM) == 100);
    assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 200, 0) == 200);
    assert(rt_sv_nuzlocke_screen() == on && items_work() == !on);
    sv_nuzlocke_reset(), make_items(), make_moves(0x400);              // the same save, loaded again: still over
    assert(!rt_sv_nuzlocke_screen());
    assert(hp(C, 0, 200, HEAL_FULL) == 200 && over == on && rt_sv_nuzlocke_screen() == on && items_work() == !on);
    if (on) {
        char name[40];
        int level = 0;
        assert(rt_sv_nuzlocke_dead(1, name, sizeof name, &level) == 2 && !strcmp(name, "Zoé") && level == 50);
        rt_sv_nuzlocke_give_up();
        assert(!rt_sv_nuzlocke_screen() && items_work());
        sv_nuzlocke_reset(), make_items(), make_moves(0x400);
        assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 90, 0) == 90 && !rt_sv_nuzlocke_screen() && items_work());
    }
    FILE *f = fopen("save/save_0/nuzlocke.txt", "r");
    assert(!f == !on);  // off: no file is made
    if (on) {           // a new game: the save's folder moved away with its dead
        fclose(f);
        assert(!rename("save/save_0", "save/backup") && !mkdir("save/save_0", 0755));
        sv_nuzlocke_reset(), make_items(), make_moves(0x400);
        assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 80, 0) == 80);  // (no Poké Ball again)
        assert(starts == 1 && hp(A, 80, 80, 0) == 80 && !ndead && !over && !given_up && !rt_sv_nuzlocke_screen() && !items_work());
    }
    // picked for a new adventure: kept with its save, from its first one on
    unsetenv("LARECOMP_NUZLOCKE");
    FILE *old = fopen("save/save_0/nuzlocke.txt", "w");  // (one deleted since)
    fputs("started\n11112345 Lv.50 Old\nover\n", old), fclose(old);
    sv_nuzlocke_reset(), make_items(), make_moves(0x400);
    assert(hp(A, 80, 80, 0) == 80 && mode && over);
    rt_sv_nuzlocke_choose(false, false), rt_sv_nuzlocke_saved();
    assert(!mode && !over && !ndead && items_work() && access("save/save_0/nuzlocke.txt", F_OK));
    assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 80, 0) == 80 && items_work());
    g_settings.nuzlocke_rules_off = 1 << NUZ_BAG | 1 << 20;  // (chosen on the start screen for new runs)
    rt_sv_nuzlocke_choose(true, false);
    assert(!rt_sv_nuzlocke_rule_on(NUZ_BAG) && rt_sv_nuzlocke_rule_on(NUZ_SET));
    g_settings.nuzlocke_rules_off = 0;
    assert(hp(A, 80, 80, 0) == 80 && !items_work() && access("save/save_0/nuzlocke.txt", F_OK));
    rt_sv_nuzlocke_saved(), rt_sv_nuzlocke_saved();
    sv_nuzlocke_reset(), make_items(), make_moves(0x400), starts = 0;
    rt_sv_nuzlocke_frame(), assert(mode && !starts);
    ((uint32_t *)bag)[(0x40 + 16 * 4 + 4) / 4] = 10;
    rt_sv_nuzlocke_frame(), rt_sv_nuzlocke_frame(), assert(starts == 1);
    assert(hp(A, 80, 0, 0) == 0 && hp(A, 0, 80, 0) == 0 && ndead == 1);
    setenv("LARECOMP_NUZLOCKE", "0", 1), sv_nuzlocke_reset(), make_items(), make_moves(0x400);
    assert(hp(A, 0, 80, 0) == 80 && items_work());
    puts("ok");
    return 0;
}
