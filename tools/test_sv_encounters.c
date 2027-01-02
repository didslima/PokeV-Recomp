// runtime/hle/sv_encounters.c on made-up copies of the game's encounter tables, at the addresses the game has them at: off
// touches nothing, on changes one byte of each row of its group and only those, off again puts them back, groups don't
// touch each other, and any table or row that isn't 4.0.0's is left alone. First on groups of the test's own, then on the
// shipped list (sv_encounters_list.c), whole, in both games. Built and run by tools/test_sv_encounters.py. No game data: the other rows are numbers.
#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <unistd.h>
#include "rt.h"

static char g_log[1 << 16];  // every line since the last make()
static int g_logs;
#undef LOG
#define LOG(...) test_log(__VA_ARGS__)
static void test_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    size_t n = strlen(g_log);
    vsnprintf(g_log + n, sizeof g_log - n, fmt, ap);
    va_end(ap);
    g_logs++;
}
uint64_t g_program_id = 0x01008F6008C5E000ull;
static int g_reads;
bool plat_self_read(uint64_t a, void *to, size_t n, size_t *got) {  // (the real one's way: a bad address fails)
    g_reads++;
    struct iovec l = {to, n}, r = {(void *)(uintptr_t)a, n};
    ssize_t k = process_vm_readv(getpid(), &l, 1, &r, 1, 0);
    if (got) *got = k > 0 ? (size_t)k : 0;
    return k == (ssize_t)n;
}
void rt_sv_spawn_random_original(uint64_t a, uint8_t *r) { (void)a, (void)r; }  // (test_sv_spawn_random.py)
#include "hle/enhancements.c"
#include "hle/sv_encounters.c"
#define g_enc_groups shipped
#define g_enc_ngroups shipped_n
#include "hle/sv_encounters_list.c"
#undef g_enc_groups
#undef g_enc_ngroups

// A few of the shipped rows on their own, to try the mechanism with: one row in two lists; two; three of the other game's
static const EncRow STONJOURNER[] = {
    {.species = 874, .species_rows = 1, .level_min = 20, .level_max = 50, .lot = 10,
     .biomes = {{ENC_RUINS, 15}, {ENC_DESERT, 5}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {10}},
};
static const EncRow VALIDATION[] = {
    {.species = 434, .species_rows = 1, .level_min = 20, .level_max = 38, .lot = 60,
     .biomes = {{ENC_GRASS, 30}, {ENC_LAKE, 30}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {7, 11}},
    {.species = 690, .species_rows = 1, .level_min = 34, .level_max = 52, .lot = 60,
     .biomes = {{ENC_OCEAN, 60}}, .on = ENC_UNDERWATER, .when = ENC_ANY_TIME},
};
static const EncRow VALIDATION_SCARLET[] = {
    {.species = 316, .species_rows = 1, .level_min = 12, .level_max = 17, .lot = 60,
     .biomes = {{ENC_TOWN, 60}, {ENC_GRASS, 20}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {8, 15}},
    {.species = 692, .species_rows = 1, .level_min = 23, .level_max = 41, .lot = 60,
     .biomes = {{ENC_OCEAN, 60}}, .on = ENC_UNDERWATER, .when = ENC_ANY_TIME, .places = {"a", "subarea_su01w03"}},
    {.species = 200, .species_rows = 1, .level_min = 10, .level_max = 40, .lot = 60,
     .biomes = {{ENC_LAKE, 60}, {ENC_MOUNTAIN, 15}}, .on = ENC_AIR, .when = ENC_NIGHT},
};
// Those, then: rows of two tables, two of them one species; the same with a row no table has; one of a species
// that another group has too
#define ROW(t, s, of, lv) {.table = t, .species = s, .species_rows = of, .level_min = lv, .level_max = 9, .lot = 100, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {1}}
static const EncRow TWO[] = {ROW(ENC_PALDEA, 2000, 2, 3), ROW(ENC_KITAKAMI, 2002, 1, 2), ROW(ENC_PALDEA, 2000, 2, 4)};
static const EncRow BROKEN[] = {ROW(ENC_PALDEA, 2001, 1, 2), ROW(ENC_BLUEBERRY, 2999, 1, 2)};
static const EncRow TWICE[] = {ROW(ENC_PALDEA, 2001, 1, 2), ROW(ENC_PALDEA, 2001, 1, 2)};
enum { STON_G, VALID_G, TWO_G, BROKEN_G, TWICE_G, ONE_G, SCAR_G, GROUPS };
static EncGroup groups[32] = {
    [STON_G] = {"Stonjourner", "T_STON", ENC_VIOLET, STONJOURNER, 1}, [VALID_G] = {"Stunky and Skrelp", "T_VALID", ENC_VIOLET, VALIDATION, 2},
    [SCAR_G] = {"Gulpin, Clauncher and Misdreavus", "T_VALID", ENC_SCARLET, VALIDATION_SCARLET, 3},
    [TWO_G] = {"two", "T_TWO", ENC_VIOLET, TWO, 3}, [BROKEN_G] = {"broken", "T_BROKEN", ENC_VIOLET, BROKEN, 2}, [TWICE_G] = {"twice", "T_TWICE", ENC_VIOLET, TWICE, 2}, [ONE_G] = {"one of two", "T_ONE", ENC_VIOLET, TWO, 1}};
extern const EncGroup g_enc_groups[32] __attribute__((alias("groups")));
static int ngroups = GROUPS;
extern const int g_enc_ngroups __attribute__((alias("ngroups")));

#define ARENA (2u << 20)
static uint8_t *mem, before[ARENA], page_before[0x1000];  // the "heap", and the page the manager's pointer is in
static uint8_t *const page = (uint8_t *)0x700473a000ull;
static uint64_t rows[ENC_TABLES][ENC_ROWS_MAX], mgr, table[ENC_TABLES], lists[ENC_TABLES];
static uint32_t used, frame;
enum { STON = 345, STUNKY, SKRELP, S2000A, S2000B, S2001,
       GULPIN = 3, CLAUNCHER = 11, MISDREAVUS = 22 };  // Paldea's rows (the last three Violet's alone); Kitakami's 2002 is its row 60

static uint64_t take(uint32_t n) { uint64_t a = (uint64_t)(uintptr_t)mem + used; used += (n + 15) & ~15u; assert(used < ARENA); return a; }
static uint8_t g8(uint64_t a) { return *(uint8_t *)(uintptr_t)a; }
static uint64_t g64(uint64_t a) { return u64((uint8_t *)(uintptr_t)a); }
static void p8(uint64_t a, uint8_t v) { *(uint8_t *)(uintptr_t)a = v; }
static void p16(uint64_t a, uint16_t v) { memcpy((void *)(uintptr_t)a, &v, 2); }
static void p64(uint64_t a, uint64_t v) { memcpy((void *)(uintptr_t)a, &v, 8); }

static uint64_t make_row(const EncRow *w, int s, int v) {  // (a row the game would have made of it)
    uint64_t r = take(ENC_ROW_SIZE), a = take(8);
    p16(r + 0x2c, w->species), p8(r + 0x2e, w->form), p16(r + 0x30, w->level_min), p16(r + 0x32, w->level_max), p16(r + 0x34, w->lot);
    for (int i = 0; i < 4; i++) p16(r + 0x36 + 4 * i, w->biomes[i].biome), p16(r + 0x38 + 4 * i, w->biomes[i].weight);
    p64(r + 0x60, enc_hash(w->flag ? w->flag : ""));
    for (int i = 0; i < 5; i++) p8(r + 0x50 + i, w->on >> i & 1);
    for (int i = 0; i < 4; i++) p8(r + 0x55 + i, w->when >> i & 1);
    int n = 0;
    while (n < 8 && w->areas[n]) p8(a + n, w->areas[n]), n++;
    if (n) p64(r + 0xc0, a), p64(r + 0xc8, a + n), p64(r + 0xd0, a + n);
    uint64_t p = take(8 * 5);
    for (n = 0; n < 5 && w->places[n]; n++) p64(p + 8 * n, enc_hash(w->places[n]));
    if (n) p64(r + 0xf8, p), p64(r + 0x100, p + 8 * n), p64(r + 0x108, p + 8 * n);
    p8(r + 0xb0, (uint8_t)s), p8(r + 0xb1, (uint8_t)v);
    return r;
}

static struct { EncRow w; int s, v, g; } real[ENC_TABLES][ENC_ROWS_MAX];  // (ship(): the shipped rows, of group g, among others)
static bool use_real;

// the three tables: the first rows both games', then Scarlet's alone, then Violet's; `extra` more of both in Paldea
static void make(int extra) {
    static const int first[ENC_TABLES] = {STON, 60, 60};
    memset(mem, 0, ARENA), memset(page, 0, 0x1000), used = 0;
    mgr = take(0x400);
    for (int t = 0; t < ENC_TABLES; t++) {
        int n = TABLES[t].rows + (t == ENC_PALDEA ? extra : 0);
        table[t] = take(0x100), lists[t] = take(ENC_BIOMES * ENC_LIST_SIZE);
        for (int i = 0; i < n; i++) {
            EncRow other = ROW(t, (uint16_t)(1000 + i), 1, 2);
            const EncRow *w = &other;
            if (t == ENC_PALDEA)
                w = i == STON ? &STONJOURNER[0] : i == STUNKY ? &VALIDATION[0] : i == SKRELP ? &VALIDATION[1] : i == S2000A ? &TWO[0]
                    : i == S2000B ? &TWO[2] : i == S2001 ? &BROKEN[0]
                    : i == GULPIN ? &VALIDATION_SCARLET[0] : i == CLAUNCHER ? &VALIDATION_SCARLET[1] : i == MISDREAVUS ? &VALIDATION_SCARLET[2] : w;
            else if (t == ENC_KITAKAMI && i == 60) w = &TWO[1];
            int s = i >= first[t] && i < first[t] + TABLES[t].alone[0], v = i < TABLES[t].alone[1];
            if (use_real) w = &real[t][i].w, v = !real[t][i].s, s = !real[t][i].v;
            rows[t][i] = make_row(w, !v, !s);
        }
        for (int b = 0; b < ENC_BIOMES; b++) {  // each row in one list; Stonjourner's in its two
            uint64_t l = take(8 * 64), k = 0;
            for (int i = 0; i < n; i++)
                if (t == ENC_PALDEA && i == STON ? b == 4 || b == 21 : i % ENC_BIOMES == b) p64(l + 8 * k++, rows[t][i]);
            p64(lists[t] + ENC_LIST_SIZE * b, l), p64(lists[t] + ENC_LIST_SIZE * b + 8, l + 8 * k);
        }
        p64(table[t] + ENC_LISTS, lists[t]), p64(table[t] + ENC_LISTS + 8, lists[t] + ENC_BIOMES * ENC_LIST_SIZE);
        p64(mgr + TABLES[t].at, table[t]);
    }
    p8(mgr + ENC_LOADED, 1), p64(ENC_MANAGER, mgr), p8(ENC_MANAGER_MADE, 1);
    enc_reset();  // (a new boot)
    g_logs = g_reads = 0, g_log[0] = 0;
}
static void keep(void) { memcpy(before, mem, ARENA), memcpy(page_before, page, 0x1000); }
static bool same(void) { return !memcmp(before, mem, ARENA) && !memcmp(page_before, page, 0x1000); }
static void want(int g, const char *v) { v ? setenv(groups[g].env, v, 1) : unsetenv(groups[g].env); }
static void none(void) { for (int g = 0; g < GROUPS; g++) want(g, NULL); }
static void look(void) { rt_sv_encounters_frame(frame += 32); }
static uint64_t row(int i) { return i < 0 ? rows[ENC_KITAKAMI][60] : rows[ENC_PALDEA][i]; }
#define KITA -1
// exactly these rows' own byte (`own`: this game's) went 0 -> 1, and nothing else differs
static int own = ENC_VIOLET;
static bool only(int n, const int *w) {
    int d = 0;
    for (uint32_t i = 0; i < ARENA; i++) d += before[i] != mem[i];
    for (int i = 0; i < n; i++)
        if (g8(row(w[i]) + 0xb0) != 1 || g8(row(w[i]) + 0xb1) != 1 || before[row(w[i]) - (uint64_t)(uintptr_t)mem + 0xb0 + own]) return false;
    return d == n && !memcmp(page_before, page, 0x1000);
}
#define ONLY(...) only((int)(sizeof((int[]){__VA_ARGS__}) / sizeof(int)), (int[]){__VA_ARGS__})
static int asked = STON_G;
static void refused(const char *what) {  // Stonjourner's (Scarlet's group) on, and nothing may change, now or later
    keep(), none(), want(asked, "1");
    look(), look(), look();
    if (!same() || g_logs != 1 || !strstr(g_log, "nothing changed")) printf("refused(%s): logs %d: %s\n", what, g_logs, g_log), abort();
}

// The same engine in Scarlet: its byte is +0xb0, and its group is Violet's rows
static void scarlet(void) {
    own = ENC_SCARLET;
    make(0), keep(), none(), look();
    assert(same() && !g_logs && !g_reads);
    want(STON_G, "1"), look(), look(), look();  // (his row is Scarlet's already)
    assert(same() && !g_logs);
    want(SCAR_G, "1"), look();  // (a group for the other game keeps nothing from its own; the two share a variable)
    assert(ONLY(GULPIN, CLAUNCHER, MISDREAVUS) && g_logs == 1 && strstr(g_log, "3 row(s) 0 -> 1 (Scarlet's byte)"));
    int logs = g_logs;
    look(), look();
    assert(ONLY(GULPIN, CLAUNCHER, MISDREAVUS) && g_logs == logs);
    for (int i = 0; i < 40; i++) {
        want(SCAR_G, i % 2 ? NULL : "0"), look();
        assert(same());
        want(SCAR_G, "1"), look();
        assert(ONLY(GULPIN, CLAUNCHER, MISDREAVUS));
    }
    enc_reset();
    assert(same() && !enc.n);
    make(0), keep(), look();
    assert(ONLY(GULPIN, CLAUNCHER, MISDREAVUS));
    p8(mgr + ENC_LOADED, 0), want(SCAR_G, "0"), look();  // gone for a while: put back once it is there again
    assert(enc.n == 3);
    p8(mgr + ENC_LOADED, 1), look();
    assert(!enc.n && same());

    // one row differs in anything: none of the three is changed
    asked = SCAR_G;
    static const int three[] = {GULPIN, CLAUNCHER, MISDREAVUS};
    static const struct { int at, flip; } differs[] = {{0x2c, 1}, {0x2e, 1}, {0x30, 1}, {0x32, 1}, {0x34, 1}, {0x36, 1}, {0x38, 1},
        {0x3a, 1}, {0x3c, 1}, {0x50, 1}, {0x51, 1}, {0x52, 1}, {0x53, 1}, {0x54, 1}, {0x55, 1}, {0x56, 1}, {0x57, 1}, {0x58, 1}, {0xb0, 1}, {0xb1, 1}};
    for (int k = 0; k < 3; k++)
        for (size_t i = 0; i < sizeof differs / sizeof *differs; i++) {
            uint64_t a = (make(0), rows[ENC_PALDEA][three[k]]) + (unsigned)differs[i].at;
            p8(a, g8(a) ^ (uint8_t)differs[i].flip), keep(), none(), want(SCAR_G, "1"), look(), look(), look();
            assert(same() && g_logs == 1 && strstr(g_log, "nothing changed"));
        }
    make(0), p8(g64(rows[ENC_PALDEA][GULPIN] + 0xc0) + 1, 16), keep(), look();
    assert(same() && strstr(g_log, "species 316"));
    // the named places: another one, in another order, one more, one fewer, none, not a vector of them
#define CP (rows[ENC_PALDEA][CLAUNCHER] + 0xf8)
    for (int k = 0; k < 8; k++) {
        make(0);
        uint64_t p = g64(CP), x = g64(p);
        if (k == 0) p64(p, x ^ 1);
        if (k == 1) p64(p, g64(p + 8)), p64(p + 8, x);
        if (k == 2) p64(CP + 8, p + 24);
        if (k == 3) p64(CP + 8, p + 8);
        if (k == 4) p64(CP + 8, p);
        if (k == 5) p64(CP + 8, p + 12);
        if (k == 6) p64(CP + 8, p - 8);
        if (k == 7) p64(CP, 0x10), p64(CP + 8, 0x20);
        keep(), look(), look();
        assert(same() && g_logs == 1 && strstr(g_log, "species 692"));
    }
    make(0), p64(rows[ENC_PALDEA][GULPIN] + 0xf8, g64(CP)), p64(rows[ENC_PALDEA][GULPIN] + 0x100, g64(CP) + 8), keep(), look();
    assert(same() && strstr(g_log, "species 316"));  // (a place where the row has none)
    make(1), keep(), look();
    assert(same() && strstr(g_log, "Paldea's table: off"));
    make(0), look();  // a row became another one while on: not written to again, the others go back
    p16(rows[ENC_PALDEA][CLAUNCHER] + 0x2c, 900), keep(), want(SCAR_G, "0"), look();
    assert(g8(rows[ENC_PALDEA][CLAUNCHER] + 0xb0) == 1 && !g8(rows[ENC_PALDEA][GULPIN] + 0xb0) && !g8(rows[ENC_PALDEA][MISDREAVUS] + 0xb0) && !enc.n);
    // nobody's row, in a table whose counts still add up (another row took its place): not the listed one
    make(0), p8(rows[ENC_PALDEA][GULPIN] + 0xb1, 0), p8(rows[ENC_PALDEA][200] + 0xb0, 0), keep(), want(SCAR_G, "1"), look();
    assert(same() && strstr(g_log, "species 316"));
    // the other game's byte of a changed row is no longer what it was: somebody else's row now, not written to
    make(0), look(), p8(rows[ENC_PALDEA][GULPIN] + 0xb1, 0), want(SCAR_G, "0"), look();
    assert(g8(rows[ENC_PALDEA][GULPIN] + 0xb0) == 1 && !g8(rows[ENC_PALDEA][CLAUNCHER] + 0xb0) && strstr(g_log, "1 row(s) no longer"));
    want(SCAR_G, "1"), make(0);  // something else keeps putting a byte back
    for (int i = 0; i < 100; i++) look(), p8(rows[ENC_PALDEA][GULPIN] + 0xb0, 0);
    assert(g_logs < 40 && strstr(g_log, "keep changing") && !g8(rows[ENC_PALDEA][CLAUNCHER] + 0xb0));  // (4 lines each time)
    asked = STON_G, own = ENC_VIOLET;
}

static int listed[ENC_TABLES];  // (ship(): each table's listed rows, both games', come first)
enum { PAST_G = 6, FUTURE_G, SHIPPED, EXCLUSIVES = (1 << PAST_G) - 1, PAST = 1 << PAST_G, FUTURE = 1 << FUTURE_G };  // a bit per group
// exactly the rows of these groups that are the other game's have their byte on, `n` of them, and nothing else differs
static bool is_on(int which, int n) {
    int d = 0, k = 0;
    for (uint32_t b = 0; b < ARENA; b++) d += before[b] != mem[b];
    for (int t = 0; t < ENC_TABLES; t++)
        for (int i = 0; i < listed[t]; i++) {
            uint64_t r = rows[t][i];
            if (shipped[real[t][i].g].game != own || !(which >> real[t][i].g & 1)) continue;
            if (g8(r + 0xb0) != 1 || g8(r + 0xb1) != 1 || before[r - (uint64_t)(uintptr_t)mem + 0xb0 + own]) return false;
            k++;
        }
    return d == k && k == n && !memcmp(page_before, page, 0x1000);
}
static int in_table(int t) {  // the groups with rows in it
    int m = 0;
    for (int g = 0; g < SHIPPED; g++) m |= (int)(shipped[g].rows[0].table == t) << g;
    return m;
}
static int count(int which) {
    int n = 0;
    for (int g = 0; g < SHIPPED; g++) n += which >> g & 1 && shipped[g].game == own ? shipped[g].n : 0;
    return n;
}
static void three(int which) {  // the three variables: these on
    want(0, which & EXCLUSIVES ? "1" : NULL), want(PAST_G, which & PAST ? "1" : "0"), want(FUTURE_G, which & FUTURE ? "1" : NULL);
}

// The shipped list, whole, in one of the games: the version exclusives (25 rows, a group per region, one variable) and the
// Paradox Pokémon (8 rows for the game that doesn't have them, a variable for the Past's and one for the Future's)
static void ship(int game) {
    own = game;
    const int other = game == ENC_VIOLET ? PAST : FUTURE, native = game == ENC_VIOLET ? FUTURE : PAST;
    int total[2][ENC_TABLES] = {{0}}, n[ENC_TABLES] = {0}, story[2] = {0};
    memset(real, 0, sizeof real);
    for (int g = 0; g < shipped_n; g++) {
        const EncGroup *G = &shipped[g];
        const bool paradox = g >= PAST_G;
        assert(!strcmp(G->env, g == PAST_G ? "LARECOMP_SV_PARADOX_PAST" : g == FUTURE_G ? "LARECOMP_SV_PARADOX_FUTURE" : "LARECOMP_SV_VERSION_EXCLUSIVES"));
        assert(G->n > 0 && (!paradox || (G->n == 8 && G->game == (g == PAST_G ? ENC_VIOLET : ENC_SCARLET))));
        for (int i = 0; i < G->n; i++) {
            const EncRow *w = &G->rows[i];
            assert(w->table == G->rows[0].table && w->when && w->on && w->level_min <= w->level_max && w->biomes[0].weight);
            assert(paradox == (w->species >= 978 && w->species <= 993));
            assert(!paradox || (w->species >= 986) == (g == FUTURE_G));
            assert(paradox || !w->flag);
            if (paradox) {  // Area Zero's, and six of the eight only after the story
                assert(w->table == ENC_PALDEA && w->places[0] && !w->areas[0] && w->level_min == 52 && w->level_max == 60);
                for (int k = 0; k < 5 && w->places[k]; k++) assert(!strncmp(w->places[k], "a_w23_", 6));
                assert(!w->flag || !strcmp(w->flag, "FSYS_SCENARIO_GAME_CLEAR"));
                story[G->game] += w->flag != NULL;
            }
            for (int h = 0; h <= g; h++)  // no row twice, in any group
                for (int k = 0; k < (h < g ? shipped[h].n : i); k++) assert(memcmp(&shipped[h].rows[k], w, sizeof *w));
            total[G->game][w->table]++;
            real[w->table][n[w->table]].w = *w, real[w->table][n[w->table]].g = g;
            real[w->table][n[w->table]].s = G->game == ENC_VIOLET, real[w->table][n[w->table]++].v = G->game == ENC_SCARLET;
        }
    }
    assert(story[0] == 6 && story[1] == 6 && count(EXCLUSIVES) == 25 && count(other) == 8 && !count(native));
    for (int t = 0; t < ENC_TABLES; t++) {  // every row that is one game's alone is in the list
        assert(total[0][t] == TABLES[t].alone[0] && total[1][t] == TABLES[t].alone[1]);
        listed[t] = n[t];
        for (int i = 0; i < listed[t]; i++) {  // the species' other rows, both games'
            int have = 0;
            for (int k = 0; k < n[t]; k++) have += real[t][k].w.species == real[t][i].w.species;
            for (; have < real[t][i].w.species_rows; have++) {
                real[t][n[t]].w = (EncRow)ROW(t, real[t][i].w.species, 1, (uint16_t)(1 + have));
                real[t][n[t]].s = real[t][n[t]].v = 1, n[t]++;
            }
            assert(have == real[t][i].w.species_rows);
        }
        for (; n[t] < TABLES[t].rows; n[t]++) real[t][n[t]].w = (EncRow)ROW(t, (uint16_t)(1000 + n[t]), 1, 2), real[t][n[t]].s = real[t][n[t]].v = 1;
    }
    memset(groups, 0, sizeof groups), memcpy(groups, shipped, sizeof shipped), ngroups = shipped_n, use_real = true;
    // the version exclusives on their own: what they were before the Paradox Pokémon had groups
    make(0), keep(), three(0), look();
    assert(same() && !g_logs && !g_reads);
    three(EXCLUSIVES), look();
    assert(is_on(EXCLUSIVES, 25) && g_logs == 3);
    look(), look();
    assert(is_on(EXCLUSIVES, 25) && g_logs == 3);
    for (int i = 0; i < 20; i++) three(0), look(), assert(same()), three(EXCLUSIVES), look(), assert(is_on(EXCLUSIVES, 25));
    enc_reset();
    assert(same());

    // a game's own Paradox Pokémon need no variable: nothing is read, written or said
    make(0), keep(), three(native), look(), look(), three(0), look();
    assert(same() && !g_logs && !g_reads);
    make(0), keep(), three(PAST | FUTURE), look();
    assert(is_on(other, 8) && g_logs == 1 && strstr(g_log, "8 row(s) 0 -> 1"));
    three(other), look();  // (its own off: still there, and so is the other one's)
    assert(is_on(other, 8) && g_logs == 1);
    three(native), look();
    assert(same());
    three(0), look();
    assert(same());
    enc_reset();
    // any of the eight states after any other, 40 looks at a time, then the start screen: always just what is asked for
    unsigned seed = 5;
    for (int i = 0; i < 400; i++) {
        if (i % 40 == 0) enc_reset(), assert(same() && !enc.n), make(0), keep();
        int x = (int)((seed = seed * 1103515245u + 12345u) >> 16 & 7), w = (x & 1 ? EXCLUSIVES : 0) | (x & 2 ? PAST : 0) | (x & 4 ? FUTURE : 0);
        three(w), look();
        assert(is_on(w, (x & 1 ? 25 : 0) + (w & other ? 8 : 0)));
    }
    enc_reset();
    assert(same());

    const int all = EXCLUSIVES | PAST | FUTURE;
    three(all);
    for (int t = 0; t < ENC_TABLES; t++)  // any one listed row that differs in any field: its group is off, the others on
        for (int i = 0; i < listed[t]; i++) {
            const int g = real[t][i].g, rest = all & ~(1 << g);
            if (shipped[g].game != own) continue;
            static const uint8_t at[] = {0x2c, 0x2e, 0x30, 0x32, 0x34, 0x36, 0x38, 0x3a, 0x3c, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x58, 0x60, 0x67, 0xb0, 0xb1};
            for (size_t k = 0; k < sizeof at; k++) {
                make(0), p8(rows[t][i] + at[k], g8(rows[t][i] + at[k]) ^ 1), keep(), look(), look();
                const int left = at[k] < 0xb0 ? rest : all & ~in_table(t);  // (a version byte: the table's counts are wrong too)
                assert(is_on(left, count(left)) && strstr(g_log, "nothing changed"));
            }
            // no flag to wait for any more, or one where there was none
            make(0), p64(rows[t][i] + 0x60, enc_hash(real[t][i].w.flag ? "" : "FSYS_SCENARIO_GAME_CLEAR")), keep(), look();
            assert(is_on(rest, count(rest)));
            if (real[t][i].w.places[0]) make(0), p64(g64(rows[t][i] + 0xf8), 5), keep(), look(), assert(is_on(rest, count(rest)));
            if (real[t][i].w.areas[0]) make(0), p8(g64(rows[t][i] + 0xc0), 99), keep(), look(), assert(is_on(rest, count(rest)));
        }
    for (int t = 0; t < ENC_TABLES; t++) {  // a region's table that is a mod's: what is in the two others is on
        const int left = all & ~in_table(t);
        make(0), p8(rows[t][TABLES[t].rows - 1] + 0xb0, 0), keep(), look(), look();
        assert(is_on(left, count(left)) && strstr(g_log, "'s table: off"));
    }
    want(0, NULL), want(PAST_G, NULL), want(FUTURE_G, NULL), enc_reset();
}

int main(void) {
    assert(shipped_n == SHIPPED);
    mem = mmap((void *)0x7711000000ull, ARENA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    assert(mem != MAP_FAILED);
    assert(mmap(page, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0) == page);

    static const char *offs[] = {NULL, "0", "", "2", "true", "1 ", "01"};
    for (size_t i = 0; i < sizeof offs / sizeof *offs; i++) {
        make(0), keep(), none();
        for (int g = 0; g < GROUPS; g++) want(g, offs[i]);
        look(), look();
        assert(same() && !g_logs && !g_reads);  // (off: not even a read)
    }

    // Stonjourner's variable: his row and no other, as before there were groups
    make(0), keep(), none(), want(STON_G, "1");
    look();
    assert(ONLY(STON) && g_logs == 1);
    look(), look();
    assert(ONLY(STON) && g_logs == 1);
    int r = g_reads;
    rt_sv_encounters_frame(frame + 1);
    assert(g_reads == r);  // (looked at once in 32 frames)
    for (int i = 0; i < 40; i++) {  // off, on, off...
        want(STON_G, i % 2 ? NULL : "0"), look();
        assert(same() && strstr(g_log, "1 -> 0"));
        want(STON_G, "1"), look();
        assert(ONLY(STON));
    }
    enc_reset();  // back to the start screen while on
    assert(same() && !enc.n && !enc.on);
    look();
    assert(ONLY(STON));  // (the next boot finds it again)
    make(0), keep(), look();  // (a next boot with the rows somewhere else: the old addresses are gone)
    assert(ONLY(STON));

    // Hisuian rows added to Paldea (sv_hisui_forms.c): not counted, the groups find theirs as ever
    make(22);
    for (int i = 0; i < 22; i++) {
        uint64_t added = rows[ENC_PALDEA][TABLES[ENC_PALDEA].rows + i];
        p16(added + 0x2c, i < 6 ? (uint16_t)(899 + i) : i == 6 ? 550 : 58), p8(added + 0x2e, i < 6 ? 0 : i == 6 ? 2 : 1);
    }
    keep(), none(), want(STON_G, "1"), look();
    assert(ONLY(STON) && g_logs == 1);
    make(1), keep(), look();  // (a row too many that isn't one of them: a mod's table)
    assert(same() && strstr(g_log, "nothing changed"));

    // groups: each its own variable, in any order, a table checked while another group has rows of it changed
    make(0), keep(), none(), want(VALID_G, "1"), look();
    assert(ONLY(STUNKY, SKRELP));
    want(STON_G, "1"), look();
    assert(ONLY(STUNKY, SKRELP, STON));
    want(TWO_G, "1"), look();
    assert(ONLY(STUNKY, SKRELP, STON, S2000A, S2000B, KITA));
    want(VALID_G, "0"), look();
    assert(ONLY(STON, S2000A, S2000B, KITA));
    want(STON_G, NULL), look();
    assert(ONLY(S2000A, S2000B, KITA));
    want(VALID_G, "1"), want(TWO_G, NULL), look();  // (one off and one on in the same look)
    assert(ONLY(STUNKY, SKRELP));
    want(STON_G, "1"), want(TWO_G, "1"), look();
    assert(ONLY(STUNKY, SKRELP, STON, S2000A, S2000B, KITA));
    enc_reset();
    assert(same());

    // a group with a row that isn't there is all off, and only it
    make(0), keep(), none(), want(BROKEN_G, "1"), look(), look();
    assert(same() && g_logs == 1 && strstr(g_log, "broken: off, nothing changed: species 2999"));
    want(STON_G, "1"), look();
    assert(ONLY(STON));
    make(0), keep(), none(), want(TWICE_G, "1"), look();
    assert(same() && strstr(g_log, "twice: off"));
    // a bad Kitakami keeps off what needs it, not Paldea's
    make(0), p8(rows[ENC_KITAKAMI][100] + 0xb0, 0), keep(), none(), want(TWO_G, "1"), want(STON_G, "1"), look(), look();
    assert(ONLY(STON) && strstr(g_log, "Kitakami's table: off"));
    // one of a group's rows differs: neither is changed
    make(0), p16(rows[ENC_PALDEA][SKRELP] + 0x34, 61), keep(), none(), want(VALID_G, "1"), look();
    assert(same() && strstr(g_log, "species 690"));

    make(0), keep(), none(), want(ONE_G, "1"), look();
    assert(ONLY(S2000A));
    // two rows of a species that has two, but alike
    make(0), p16(rows[ENC_PALDEA][S2000B] + 0x30, 3), keep(), none(), want(ONE_G, "1"), look();
    assert(same() && strstr(g_log, "species 2000"));

    // not read yet: waits without a word, then works
    none(), want(STON_G, "1");
    make(0), p8(mgr + ENC_LOADED, 0), keep(), look(), look();
    assert(same() && !g_logs);
    p8(mgr + ENC_LOADED, 1), look();
    assert(g8(row(STON) + 0xb1) == 1);
    make(0), p8(ENC_MANAGER_MADE, 0), keep(), look();
    assert(same() && !g_logs);
    make(0), p64(ENC_MANAGER, 0), keep(), look();
    assert(same() && !g_logs);
    make(0), p64(mgr + TABLES[ENC_PALDEA].at, 0), keep(), look();
    assert(same() && !g_logs);
    make(0), p64(ENC_MANAGER, 0x10), keep(), look();  // (a pointer to nothing)
    assert(same() && !g_logs);
    // gone for a while when it was on: kept in mind, not touched, and still put back once it is there again
    make(0), keep(), look();
    assert(ONLY(STON));
    p8(mgr + ENC_LOADED, 0), look(), look(), want(STON_G, "0"), look();
    assert(enc.n == 1 && g_logs == 1 && g8(row(STON) + 0xb1) == 1);
    p8(mgr + ENC_LOADED, 1), look();
    assert(!enc.n && same());
    want(STON_G, "1"), look(), p8(mgr + ENC_LOADED, 0), look(), p8(mgr + ENC_LOADED, 1), look();
    assert(ONLY(STON) && g_logs == 3);

    // tables that aren't 4.0.0's
#define PAL rows[ENC_PALDEA]
#define LST lists[ENC_PALDEA]
    make(1), refused("a row more");
    make(0), p64(LST + 8, g64(LST + 8) - 8), refused("a row fewer");
    make(0), p16(PAL[STON] + 0x2c, 875), refused("no Stonjourner");
    make(0), p16(PAL[200] + 0x2c, 874), refused("two Stonjourner");
    make(0), memcpy((void *)(uintptr_t)PAL[200], (void *)(uintptr_t)PAL[STON], 0xb0), p64(PAL[200] + 0xc0, g64(PAL[STON] + 0xc0)),
        p64(PAL[200] + 0xc8, g64(PAL[STON] + 0xc8)), refused("two alike");
    static const struct { int at, v; const char *what; } wrong[] = {{0x2e, 1, "form"}, {0x30, 21, "level"}, {0x32, 51, "top level"},
        {0x34, 11, "weight"}, {0x36, 20, "biome"}, {0x38, 6, "biome weight"}, {0x3e, 1, "a third biome"}, {0x40, 1, "its weight"},
        {0x50, 0, "not on land"}, {0x52, 1, "underwater too"}, {0x58, 0, "not at night"}, {0x60, 1, "a flag to wait for"}, {0xb1, 1, "already on (a mod's)"}, {0xb0, 0, "nobody's"}};
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) make(0), p8(PAL[STON] + wrong[i].at, (uint8_t)wrong[i].v), refused(wrong[i].what);
    make(0), p8(g64(PAL[STON] + 0xc0), 11), refused("area");
    make(0), p64(PAL[STON] + 0xc8, g64(PAL[STON] + 0xc0)), refused("no area");
    make(0), p64(PAL[STON] + 0xc8, g64(PAL[STON] + 0xc0) + 2), p8(g64(PAL[STON] + 0xc0) + 1, 9), refused("an area more");
    make(0), p64(PAL[STON] + 0xc8, g64(PAL[STON] + 0xc0) - 1), refused("areas backwards");
    make(0), p64(PAL[STON] + 0xc0, 0x10), p64(PAL[STON] + 0xc8, 0x11), refused("areas nowhere");
    make(0), p8(PAL[S2000A] + 0xb1, 1), refused("counts");
    make(0), p8(PAL[7] + 0xb0, 7), refused("not a flag");
    make(0), p64(g64(LST), 0x10), refused("a bad row pointer");
    make(0), p64(LST + 8, g64(LST) + 12), refused("a bad list");
    make(0), p64(LST + 8, g64(LST) - 8), refused("a list backwards");
    make(0), p64(LST + 8, ~0ull), refused("an endless list");
    make(0), p64(table[ENC_PALDEA] + ENC_LISTS + 8, LST + 23 * ENC_LIST_SIZE), refused("23 lists");
    make(0), p64(mgr + TABLES[ENC_PALDEA].at, 0x10), refused("a table nowhere");
    g_program_id = 0x01006BB00C6F0000ull;
    make(0), refused("another game");
    assert(strstr(g_log, "Scarlet and Violet only"));
    make(0), keep(), none(), want(STON_G, "1"), want(SCAR_G, "1"), look(), look();
    assert(same() && g_logs == 1);
    g_program_id = 0x0100A3D008C5C000ull;
    scarlet();
    g_program_id = 0x01008F6008C5E000ull;

    // the row became another one while on: not written to again
    none(), want(STON_G, "1");
    make(0), look();
    p16(PAL[STON] + 0x2c, 900), keep(), want(STON_G, "0"), look();
    assert(same() && strstr(g_log, "nothing to put back"));
    // one of two did: the other goes back
    make(0), none(), want(VALID_G, "1"), look();
    p16(PAL[STUNKY] + 0x30, 1), keep(), look();
    assert(g8(PAL[STUNKY] + 0xb1) == 1 && g8(PAL[SKRELP] + 0xb1) == 0 && !enc.n);
    // the table was read again elsewhere while on: found again, the old one left alone
    make(0), none(), want(STON_G, "1"), look();
    uint64_t t2 = take(0x100);
    memcpy((void *)(uintptr_t)t2, (void *)(uintptr_t)table[ENC_PALDEA], 0x100);
    p8(PAL[STON] + 0xb1, 0), p64(mgr + TABLES[ENC_PALDEA].at, t2), look();
    assert(enc.n == 1 && enc.held[0].place.table == t2 && g8(PAL[STON] + 0xb1) == 1);
    // the memory itself is gone while on (nothing to read, nothing written, no crash)
    make(0), look();
    assert(enc.n == 1 && !mprotect(mem, ARENA, PROT_NONE));
    want(STON_G, NULL), look();
    assert(enc.n == 1 && !mprotect(mem, ARENA, PROT_READ | PROT_WRITE) && g8(PAL[STON] + 0xb1) == 1);
    look();
    assert(!enc.n && g8(PAL[STON] + 0xb1) == 0);  // (back: put back)
    make(0), want(STON_G, "1"), look();
    assert(enc.n == 1 && !mprotect(mem, ARENA, PROT_NONE));
    enc_reset();
    assert(!enc.n && !mprotect(mem, ARENA, PROT_READ | PROT_WRITE));
    // new, zeroed memory is there already when the start screen's reset comes (AMD on Linux: the renderer gives the game's
    // pool back before the reset hooks, exec.c pool_reset): nothing is written into it, and nothing is kept for the next boot
    make(0), look();
    assert(enc.n == 1);
    memset(mem, 0, ARENA), keep(), enc_reset();
    assert(same() && !enc.n && !enc.on && strstr(g_log, "nothing to put back"));
    make(0), keep(), look();
    assert(ONLY(STON));
    // something else keeps putting the byte back: given up after 8 times, not a fight or a log line twice a second
    make(0);
    for (int i = 0; i < 100; i++) look(), p8(PAL[STON] + 0xb1, 0);
    assert(g_logs < 30 && strstr(g_log, "keep changing") && g8(PAL[STON] + 0xb1) == 0);
    none();
    ship(ENC_VIOLET);
    g_program_id = 0x0100A3D008C5C000ull;
    ship(ENC_SCARLET);
    puts("sv_encounters: ok");
}
