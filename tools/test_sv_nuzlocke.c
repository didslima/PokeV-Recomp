// The Nuzlocke death rule (runtime/hle/sv_nuzlocke.c) over a made-up party, one mode per run: argv[1] = off | on | test
#include <stdint.h>
static uint64_t owner_ptr;
static uint8_t order[128];
static uint64_t item_owner, move_table, save_owner;
#define PARTY_OWNER ((uint64_t)(uintptr_t)&owner_ptr)
#define PARTY_VTABLE 0x1234ull
#define BLOCK_ORDER ((uint64_t)(uintptr_t)order)
#define ITEM_OWNER ((uint64_t)(uintptr_t)&item_owner)
#define SAVE_OWNER ((uint64_t)(uintptr_t)&save_owner)
#define BAG_VTABLE 0x5678ull
#define MOVE_TABLE ((uint64_t)(uintptr_t)&move_table)
#include "../runtime/hle/sv_nuzlocke.c"
#include <assert.h>
#include <sys/stat.h>
#include <unistd.h>

const char *g_save_dir = "save";

static uint64_t owner[8], obj[32], mon[6][16], core[6][8];
static uint16_t data[6][0x148 / 2];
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
    mon[i][14] = U(core[i]), obj[6 + i] = U(mon[i]);
}
static uint32_t hp(uint32_t ec, uint32_t old, uint32_t to, uint64_t from) { return rt_sv_nuzlocke_hp(ec, 50, 200, old, to, from); }

int main(int argc, char **argv) {
    assert(argc == 2 && !mkdir("save", 0755) && !mkdir("save/save_0", 0755));
    bool on = strcmp(argv[1], "off"), any = !strcmp(argv[1], "test");
    if (on) setenv("LARECOMP_NUZLOCKE", "1", 1);
    if (any) setenv("LARECOMP_NUZLOCKE_TEST", "1", 1);
    for (int i = 0; i < 32; i++) for (int k = 0; k < 4; k++) order[4 * i + k] = (uint8_t)((i + k) & 3);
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
    rt_sv_nuzlocke_choose(true, false);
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
