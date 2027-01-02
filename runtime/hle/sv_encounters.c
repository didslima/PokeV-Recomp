// Pokémon Scarlet / Violet 4.0.0: wild Pokémon that are the other game's alone, unlocked in groups (what:
// sv_encounters_list.c; the mechanism, here, knows no species). A group is for one of the two games. The start screen's
// Enhancements page turns it on, or its variable (enhancements.h). With every group off nothing here reads or writes the
// game's memory.
//
// Both games carry both games' wild encounters. The game loads them once, while it starts, into rows on its heap, and a
// row says with one byte per game whether that game may spawn it (+0xb0 Scarlet, +0xb1 Violet). The scripts read that
// byte again for every row of every spawn roll and keep nothing of it, so writing it is enough and the next roll sees it:
// no restart, and the row's own place, levels, weight and conditions stay what decides. Shiny rolls come after the species
// is chosen and never look at the row (sv_shiny_rate.c).
//
// Turning a group on writes this game's byte of each of its rows, 0 -> 1 (the other game's is only read); the 0 comes
// back when the switch goes off or the game is torn down (RT_ON_RESET). Pokémon already out, caught, or in an
// outbreak that already started stay (the game's own save keeps the wild ones around the player: those are back after a
// load, even with every group off, until they despawn). Nothing here is written to the save or to a file: a closed game
// is the original one, so a plain exit has nothing to put back.
//
// Rows are looked for, never assumed: their addresses change every run. A table must be 4.0.0's (its lists, its number of
// rows, and how many are Scarlet's alone and Violet's alone) and a row must be the listed one in every field, the only
// one, and still locked. Anything else (a mod's own table, a new version): one log line, and nothing is touched until the
// next boot. A bad table keeps every group in it off, a bad row only its own group; a group is never half on. There is no
// second best row.
//
// Everything runs on the scripts' thread as the game enters them (framepace.c rt_sv_lua_call), the thread that rolls the
// spawns: never in the middle of a roll. The variables are looked at again twice a second or so, so a debugger can switch
// them in a running game (tests). What was changed is checked again at each of those looks: a table that moved or a row
// that became another one is forgotten, not written to.
//
// Both games' tables are the same, row for row, and so are the places they are found at; which byte is the game's own is
// all that differs. A game whose program id is not one of the two (GAMES) is left alone.
#include "../hle.h"
#include "../platform.h"
#include "enhancements.h"
#include "sv_encounters.h"
#include "sv_hisui_forms.h"
#include "sv_spawn_random.h"
#include <stdlib.h>
#include <string.h>

#define ENC_MANAGER 0x700473ade8ull       // the encounter manager (a function's static: made once, at its first use)
#define ENC_MANAGER_MADE 0x700473adf8ull  // its guard byte: 1 once made
#define ENC_LOADED 0x38                   // manager: the tables are read
#define ENC_LISTS 0x98                    // table: a vector of the biomes' lists, each starting with its own vector of rows
#define ENC_LIST_SIZE 0x38
#define ENC_BIOMES 24
#define ENC_ROW_SIZE 0x130
#define ENC_ROWS_MAX 512
#define ENC_FLAGS 0xb0                    // row: may Scarlet spawn it, may Violet
#define ENC_HELD_MAX 128                  // rows changed at once (one game's alone: 33 in all)

static const struct { uint64_t program; int own; } GAMES[] = {  // the games seen to work, and which byte is theirs
    {0x0100A3D008C5C000ull, ENC_SCARLET},
    {0x01008F6008C5E000ull, ENC_VIOLET},
};
static const struct { const char *name; uint32_t at; int rows, alone[2]; } TABLES[ENC_TABLES] = {
    [ENC_PALDEA] = {"Paldea", 0x198, 449, {23, 23}},  // (manager offset; rows; Scarlet's alone, Violet's alone)
    [ENC_KITAKAMI] = {"Kitakami", 0x1b8, 252, {6, 6}},
    [ENC_BLUEBERRY] = {"Blueberry", 0x1d8, 254, {4, 4}},
};

typedef struct { uint64_t table, lists; } EncPlace;
typedef struct {
    const EncRow *row;
    uint64_t at;     // where it was found
    EncPlace place;  // and in which table
    uint8_t was;     // its byte before us
    int group;
} EncHeld;

static struct {
    EncHeld held[ENC_HELD_MAX];  // the rows changed now
    int n;
    uint32_t on, failed;         // groups, a bit each (at most 32). Failed: not the rows we know, off until the next boot
    uint8_t moves[32];           // how often a group's rows were no longer as we left them
    bool bad_table[ENC_TABLES], bad_game;
} enc;

static bool peek(uint64_t a, void *to, size_t n) {
    size_t got = 0;
    return a && plat_self_read(a, to, n, &got) && got == n;
}
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint64_t u64(const uint8_t *p) { uint64_t v; memcpy(&v, p, 8); return v; }

static bool enc_wanted(int g) {
    return rt_enhancement_on(g_enc_groups[g].env);
}
static int enc_own(void) {  // which of a row's two bytes is this game's; -1: a game this was never seen to work on
    for (size_t i = 0; i < sizeof GAMES / sizeof *GAMES; i++)
        if (g_program_id == GAMES[i].program) return GAMES[i].own;
    return -1;
}

// The game keeps a place's or a flag's name as its hash (FNV-1a, with a start of its own)
static uint64_t enc_hash(const char *s) {
    uint64_t h = 0xcbf29ce484222645ull;
    while (*s) h = (h ^ (uint8_t)*s++) * 0x100000001b3ull;
    return h;
}

// Is it this row, whatever its version bytes say?
static bool enc_is_row(const uint8_t *r, const EncRow *w) {
    if (u16(r + 0x2c) != w->species || r[0x2e] != w->form) return false;
    if (u16(r + 0x30) != w->level_min || u16(r + 0x32) != w->level_max || u16(r + 0x34) != w->lot) return false;
    for (int i = 0; i < 4; i++)
        if (u16(r + 0x36 + 4 * i) != w->biomes[i].biome || u16(r + 0x38 + 4 * i) != w->biomes[i].weight) return false;
    if (u64(r + 0x60) != enc_hash(w->flag ? w->flag : "")) return false;
    for (int i = 0; i < 9; i++)  // (a byte each: the five things to spawn on, the four times of day)
        if (r[0x50 + i] != (i < 5 ? w->on >> i & 1 : w->when >> (i - 5) & 1)) return false;
    uint8_t a[sizeof w->areas] = {0};
    uint64_t n = u64(r + 0xc8) - u64(r + 0xc0);  // (a vector of area numbers, a byte each)
    if (n > sizeof a || (n && !peek(u64(r + 0xc0), a, n)) || memcmp(a, w->areas, sizeof a)) return false;
    enum { PLACES = sizeof w->places / sizeof *w->places };
    uint64_t p[PLACES];
    n = u64(r + 0x100) - u64(r + 0xf8);  // (a vector of hashes)
    if (n > sizeof p || n % 8 || (n && !peek(u64(r + 0xf8), p, n))) return false;
    for (size_t i = 0; i < PLACES; i++)
        if (i < n / 8 ? !w->places[i] || p[i] != enc_hash(w->places[i]) : w->places[i] != NULL) return false;
    return true;
}

typedef enum { ENC_WAIT, ENC_OK, ENC_BAD } EncFind;

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

// Where a table is now. ENC_WAIT: the game has not read it yet.
static EncFind enc_place(int t, EncPlace *p) {
    uint8_t b[16];
    uint64_t m;
    if (!peek(ENC_MANAGER_MADE, b, 1) || b[0] != 1 || !peek(ENC_MANAGER, &m, 8) || !m) return ENC_WAIT;
    if (!peek(m + ENC_LOADED, b, 1) || b[0] != 1 || !peek(m + TABLES[t].at, &p->table, 8) || !p->table) return ENC_WAIT;
    if (!peek(p->table + ENC_LISTS, b, 16)) return ENC_BAD;
    p->lists = u64(b);
    return u64(b + 8) - p->lists == ENC_BIOMES * ENC_LIST_SIZE ? ENC_OK : ENC_BAD;
}

// The changed row is still there, still this one, and still as we left it
static bool enc_still_ours(const EncHeld *h, int own) {
    EncPlace p;
    uint8_t r[ENC_ROW_SIZE];
    if (own < 0 || enc_place(h->row->table, &p) != ENC_OK || p.table != h->place.table || p.lists != h->place.lists ||
        !peek(h->at, r, sizeof r))
        return false;
    rt_sv_spawn_random_original(h->at, r);  // (sv_spawn_random.c may have another species there)
    return enc_is_row(r, h->row) && r[ENC_FLAGS + own] == 1 && r[ENC_FLAGS + !own] == 1;
}

static void enc_write(uint64_t row, int own, uint8_t v) {
    __atomic_store_n((uint8_t *)(uintptr_t)(row + ENC_FLAGS + (unsigned)own), v, __ATOMIC_RELEASE);
}

// The rows of a group (-1: every group) are the game's own again
static void enc_restore(int g, const char *when) {
    int own = enc_own(), back = 0, lost = 0, k = 0;
    for (int i = 0; i < enc.n; i++) {
        const EncHeld h = enc.held[i];
        if (g >= 0 && h.group != g) { enc.held[k++] = h; continue; }
        if (enc_still_ours(&h, own)) enc_write(h.at, own, h.was), back++;
        else lost++;
    }
    enc.n = k;
    enc.on &= g < 0 ? 0 : ~(1u << g);
    const char *name = g < 0 ? "every group" : g_enc_groups[g].name;
    if (back) LOG("[encounters] %s: %s: %d row(s) 1 -> 0, the game's own\n", when, name, back);
    if (lost) LOG("[encounters] %s: %s: %d row(s) no longer the ones changed: nothing to put back\n", when, name, lost);
}

// A whole table, read once: its rows' addresses and what they say, our own changes seen as they were before us
typedef struct {
    EncPlace place;
    int n;
    uint64_t at[ENC_ROWS_MAX];
    uint8_t row[ENC_ROWS_MAX][ENC_ROW_SIZE];
} EncTable;

static EncFind enc_read(int t, int own, EncTable *T, const char **why) {
    *why = "its lists are not the ones of version 4.0.0";
    EncFind f = enc_place(t, &T->place);
    if (f != ENC_OK) return f;
    static uint64_t rows[4 * ENC_ROWS_MAX];  // (a row is in the list of every biome it has: at most 4)
    size_t n = 0;
    for (int i = 0; i < ENC_BIOMES; i++) {
        uint8_t v[16];
        if (!peek(T->place.lists + (uint64_t)i * ENC_LIST_SIZE, v, 16)) return ENC_BAD;
        uint64_t size = u64(v + 8) - u64(v);
        if (!size) continue;
        if (size % 8 || size / 8 > sizeof rows / sizeof *rows - n || !peek(u64(v), rows + n, size)) return ENC_BAD;
        n += size / 8;
    }
    qsort(rows, n, sizeof *rows, cmp_u64);
    int alone[2] = {0, 0};
    T->n = 0;
    for (size_t i = 0; i < n; i++) {
        if (i && rows[i] == rows[i - 1]) continue;
        if (T->n == ENC_ROWS_MAX) break;  // (more than any table has: refused below)
        uint8_t *r = T->row[T->n];
        *why = "a row can't be read as one";
        if (!peek(rows[i], r, ENC_ROW_SIZE) || r[ENC_FLAGS] > 1 || r[ENC_FLAGS + 1] > 1) return ENC_BAD;
        rt_sv_spawn_random_original(rows[i], r);
        // (the Hisuian rows, sv_hisui_forms.c: not the game's, none of them in a group, so not counted)
        if (t == ENC_PALDEA && sv_hisui_row(u16(r + 0x2c), r[0x2e])) continue;
        for (int k = 0; k < enc.n; k++)
            if (enc.held[k].at == rows[i]) r[ENC_FLAGS + own] = enc.held[k].was;
        for (int k = 0; k < 2; k++) alone[k] += r[ENC_FLAGS + k] && !r[ENC_FLAGS + !k];
        T->at[T->n++] = rows[i];
    }
    *why = "its rows are not the ones of version 4.0.0 (a mod's table?)";
    return T->n == TABLES[t].rows && alone[0] == TABLES[t].alone[0] && alone[1] == TABLES[t].alone[1] ? ENC_OK : ENC_BAD;
}

// The index of the one row that is `w`, locked for this game; -1: there is none, or more than one
static int enc_find(const EncTable *T, const EncRow *w, int own) {
    int at = -1, species = 0, same = 0;
    for (int i = 0; i < T->n; i++) {
        const uint8_t *r = T->row[i];
        if (u16(r + 0x2c) != w->species) continue;
        species++;
        if (enc_is_row(r, w)) same++, at = r[ENC_FLAGS + own] == 0 && r[ENC_FLAGS + !own] == 1 ? i : -1;
    }
    return species == w->species_rows && same == 1 ? at : -1;
}

static void enc_turn_on(int g) {
    const EncGroup *G = &g_enc_groups[g];
    if (enc.bad_game) return;
    int own = enc_own();
    if (own < 0) {
        enc.bad_game = true;
        LOG("[encounters] off, nothing changed: this is for Pokémon Scarlet and Violet only\n");
        return;
    }
    if (G->game != own) {  // (its rows are this game's already: nothing to do, nothing to say)
        enc.failed |= 1u << g;
        return;
    }
    static EncTable T;
    EncHeld add[ENC_HELD_MAX];
    int n = 0;
    for (int t = 0; t < ENC_TABLES; t++) {  // every row found first, then every row written
        bool read = false;
        for (int i = 0; i < G->n; i++) {
            const EncRow *w = &G->rows[i];
            if (w->table != t) continue;
            if (enc.bad_table[t]) return;
            const char *why;
            EncFind f = read ? ENC_OK : enc_read(t, own, &T, &why);
            if (f == ENC_WAIT) return;
            if (f == ENC_BAD) {
                enc.bad_table[t] = true;
                LOG("[encounters] %s's table: off, nothing changed: %s\n", TABLES[t].name, why);
                return;
            }
            read = true;
            int at = enc_find(&T, w, own);
            bool room = enc.n + n < ENC_HELD_MAX;
            for (int k = 0; k < n; k++) room &= add[k].at != (at < 0 ? 0 : T.at[at]);  // (listed twice)
            if (at < 0 || !room) {
                enc.failed |= 1u << g;
                LOG("[encounters] %s: off, nothing changed: species %d's row is not the one of version 4.0.0 (a mod's table?)\n",
                    G->name, w->species);
                return;
            }
            add[n++] = (EncHeld){w, T.at[at], T.place, T.row[at][ENC_FLAGS + own], g};
        }
    }
    for (int i = 0; i < n; i++) enc_write(add[i].at, own, 1), enc.held[enc.n++] = add[i];
    enc.on |= 1u << g;
    LOG("[encounters] on: %s: %d row(s) 0 -> 1 (%s's byte), nothing else\n", G->name, n, own == ENC_SCARLET ? "Scarlet" : "Violet");
}

int sv_enc_table_rows(int t, uint64_t *rows, int max, uint64_t *table, int *own) {
    static EncTable T;
    const char *why;
    if ((*own = enc_own()) < 0) return -2;
    EncFind f = enc_read(t, *own, &T, &why);
    if (f != ENC_OK) return f == ENC_WAIT ? -1 : -2;
    int n = T.n < max ? T.n : max;
    memcpy(rows, T.at, (size_t)n * sizeof *rows);
    *table = T.place.table;
    return n;
}
bool sv_enc_table_at(int t, uint64_t *table) {
    EncPlace p;
    if (enc_place(t, &p) != ENC_OK) return false;
    *table = p.table;
    return true;
}
bool sv_enc_settled(void) {
    for (int g = 0; g < g_enc_ngroups; g++) {
        int t = g_enc_groups[g].rows[0].table;
        if (!enc.bad_game && !enc.bad_table[t] && !((enc.on | enc.failed) >> g & 1) && enc_wanted(g)) return false;
    }
    return true;
}

// Once a game frame, on the scripts' thread (framepace.c)
void rt_sv_encounters_frame(uint32_t frame) {
    static uint32_t looked;  // (a distance, not a remainder: the scripts may run in even frames only)
    if (frame - looked < 32) return;
    looked = frame;
    for (int i = 0; i < enc.n; i++) {  // a table that isn't there now: nothing is written or forgotten until it is again
        EncPlace p;
        if (enc_place(enc.held[i].row->table, &p) == ENC_WAIT) return;
    }
    for (int g = 0; g < g_enc_ngroups; g++)
        if (enc.on >> g & 1 && !enc_wanted(g)) enc_restore(g, "off");
    if (enc.n) {  // what is on: is it still what we changed?
        uint32_t moved = 0;
        int own = enc_own();
        for (int i = 0; i < enc.n; i++)
            if (!enc_still_ours(&enc.held[i], own)) moved |= 1u << enc.held[i].group;
        for (int g = 0; g < g_enc_ngroups; g++) {
            if (!(moved >> g & 1)) continue;
            LOG("[encounters] %s: the encounter table changed: looking for its rows again\n", g_enc_groups[g].name);
            enc_restore(g, "changed");  // (a row that moved is never written through again; one that didn't goes back)
            if (++enc.moves[g] < 8) continue;
            enc.failed |= 1u << g;      // (something else keeps writing to them: it wins)
            LOG("[encounters] %s: off until the next start: its rows keep changing\n", g_enc_groups[g].name);
        }
    }
    for (int g = 0; g < g_enc_ngroups; g++)
        if (!((enc.on | enc.failed) >> g & 1) && enc_wanted(g)) enc_turn_on(g);
}

// Back to the start screen, a new game: the game's threads have stopped and its memory is still there
RT_ON_RESET(enc_reset) {
    enc_restore(-1, "the game ends");
    memset(&enc, 0, sizeof enc);
}
