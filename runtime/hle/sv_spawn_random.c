// Pokémon Scarlet / Violet 4.0.0: a randomizer of the wild Pokémon (issue #250; the start screen's Tools > Randomizer, or
// LARECOMP_SV_SPAWN_RANDOM=1; off by default). Each species of the encounter tables becomes one
// other species of the same tables, everywhere: a shuffle, so all of them can still be caught and none comes from outside
// (no story legendary is in them). The two have near base stat totals (sorted by theirs, then by theirs moved up to 10 %
// by the seed, sv_spawn_settings.h) and live on the same things (land, water, underwater, air). Only a row's species and form
// change, and those of the companions it spawns with it: level, place, time and weight stay the game's. Titans, raids,
// outbreaks, trainers and fixed Pokémon are no rows of these tables.
//
// Written in the game's rows in memory, as sv_encounters.c does (and found by it): nothing recompiled, nothing saved (the
// wild ones the save keeps around the player stay until they despawn), put back when the game is torn down. The species it
// shuffles are those this game spawns, so it waits for the unified encounters to unlock theirs first; they then know
// their rows through rt_sv_spawn_random_original(). The base stats and the companions come from cache/spawn_random/data.txt
// (tools/za/sv_spawn_random.py, made from the player's own files by the start screen). Where a row keeps its companion
// isn't known: it is found as the place that holds the listed companions. `[random]` log lines.
#include "../hle.h"
#include "../platform.h"
#include "sv_encounters.h"
#include "sv_spawn_random.h"
#include "sv_spawn_settings.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ROW_SIZE 0x130
#define ROW_SPECIES 0x2c
#define ROW_FORM 0x2e
#define ROW_LEVEL_MIN 0x30
#define ROW_ON 0x50  // 5 bytes: land, on water, underwater, air, high air
#define ROW_VERSION 0xb0  // may Scarlet spawn it, may Violet (sv_encounters.c)
#define ROWS_MAX 1024  // (the three tables have 955)
#define KEYS_MAX 1400

typedef struct { uint16_t species; uint8_t form, on, fixed; uint16_t bst, to; } Key;  // to: a key's index
typedef struct { uint16_t species, form, min, max, lot, with, with_form; } Band;
typedef struct { uint64_t at; uint8_t table; uint8_t was[ROW_SIZE], now[ROW_SIZE]; } Held;

static struct {
    Held held[ROWS_MAX];
    int n;
    uint64_t tables[ENC_TABLES];  // where each changed table is; 0: none there
    uint32_t seed;
    bool on, failed;
    bool asked, wanted;  // (the setting, read once a game)
} rnd;

static bool peek(uint64_t a, void *to, size_t n) {
    size_t got = 0;
    return a && plat_self_read(a, to, n, &got) && got == n;
}
static uint16_t u16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static void put16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2); }

static Key keys[KEYS_MAX];
static int nkeys;
#define BANDS_MAX 1024
static Band bands[BANDS_MAX];
static int nbands;

static int key_of(int species, int form) {
    for (int i = 0; i < nkeys; i++)
        if (keys[i].species == species && keys[i].form == form) return i;
    return -1;
}

static bool load(void) {
    FILE *f = fopen(SV_SPAWN_RANDOM_DATA, "r");
    if (!f) return false;
    nkeys = nbands = 0;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        unsigned a, b, c, d, e, g, h;
        if (sscanf(line, "s %u %u %u", &a, &b, &c) == 3 && nkeys < KEYS_MAX)
            keys[nkeys++] = (Key){(uint16_t)a, (uint8_t)b, 0, 0, (uint16_t)c, 0};
        else if (sscanf(line, "x %u %u", &a, &b) == 2) {
            int k = key_of(a, b);
            if (k >= 0) keys[k].fixed = 1;
        } else if (sscanf(line, "b %u %u %u %u %u %u %u", &a, &b, &c, &d, &e, &g, &h) == 7 && nbands < BANDS_MAX)
            bands[nbands++] = (Band){(uint16_t)a, (uint16_t)b, (uint16_t)c, (uint16_t)d, (uint16_t)e, (uint16_t)g, (uint16_t)h};
    }
    fclose(f);
    return nkeys > 0;
}

static uint32_t mix(uint32_t x) {
    x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu;
    return x ^ x >> 16;
}

typedef struct { int key; uint32_t score; } Order;
static int by_score(const void *a, const void *b) {
    const Order *x = a, *y = b;
    return x->score != y->score ? (x->score < y->score ? -1 : 1) : x->key - y->key;
}

// Each key of the table its replacement: within those that live on the same things, the n-th by strength becomes the n-th
// by strength moved by the seed
static void shuffle(uint32_t seed) {
    static Order a[KEYS_MAX], b[KEYS_MAX];
    for (int i = 0; i < nkeys; i++) keys[i].to = (uint16_t)i;
    for (int on = 1; on < 16; on++) {
        int n = 0;
        for (int i = 0; i < nkeys; i++) {
            if (keys[i].on != on || keys[i].fixed) continue;
            uint32_t moved = 900 + mix(seed ^ mix((uint32_t)keys[i].species << 8 | keys[i].form)) % 201;  // (per mille)
            a[n] = (Order){i, keys[i].bst * 1000u};
            b[n++] = (Order){i, keys[i].bst * moved};
        }
        qsort(a, n, sizeof *a, by_score);
        qsort(b, n, sizeof *b, by_score);
        for (int i = 0; i < n; i++) keys[a[i].key].to = (uint16_t)b[i].key;
    }
}

static bool band_row(const uint8_t *r, const Band *b) {
    return u16(r + ROW_SPECIES) == b->species && r[ROW_FORM] == b->form && u16(r + ROW_LEVEL_MIN) == b->min &&
           u16(r + ROW_LEVEL_MIN + 2) == b->max && u16(r + ROW_LEVEL_MIN + 4) == b->lot;
}

// Where a row keeps a companion's species (form: false) or form: the place that says a listed one in the most rows, and
// nothing but that or 0 in the others (a row with no companion may look like one that has one); -1: none
static int band_at(uint8_t (*rows)[ROW_SIZE], int n, bool form) {
    int best = -1, most = 0;
    for (int at = ROW_LEVEL_MIN + 6; at < ROW_SIZE - 1; at += form ? 1 : 2) {
        int seen = 0, wrong = 0;
        for (int i = 0; i < n && !wrong; i++) {
            uint16_t here = form ? rows[i][at] : u16(rows[i] + at);
            bool listed = false, said = false;
            for (int k = 0; k < nbands; k++) {
                const Band *b = &bands[k];
                if (!band_row(rows[i], b) || (form && !b->with_form)) continue;
                listed = true;
                said |= here == (form ? b->with_form : b->with);
            }
            if (said) seen++;
            else if (listed && here) wrong = 1;
        }
        if (!wrong && seen > most) most = seen, best = at;
    }
    return most >= 3 ? best : -1;  // (fewer could be chance)
}

// The game's own row again, in a copy of it (sv_encounters.c knows its rows by species)
void rt_sv_spawn_random_original(uint64_t at, uint8_t *row) {
    for (int i = 0; i < rnd.n; i++) {
        const Held *h = &rnd.held[i];
        if (h->at != at) continue;
        for (int o = 0; o < ROW_SIZE; o++)
            if (h->now[o] != h->was[o] && row[o] == h->now[o]) row[o] = h->was[o];
        return;
    }
}

// The rows of the tables still where they were are the game's own again; the rest are forgotten, never written through
static void undo(void) {
    uint64_t now[ENC_TABLES] = {0};
    for (int t = 0; t < ENC_TABLES; t++)
        if (!sv_enc_table_at(t, &now[t])) now[t] = 0;
    for (int i = 0; i < rnd.n; i++) {
        const Held *h = &rnd.held[i];
        uint8_t r[ROW_SIZE];
        if (!now[h->table] || now[h->table] != rnd.tables[h->table] || !peek(h->at, r, ROW_SIZE) ||
            u16(r + ROW_SPECIES) != u16(h->now + ROW_SPECIES))
            continue;
        for (int o = 0; o < ROW_SIZE; o++)
            if (h->now[o] != h->was[o]) __atomic_store_n((uint8_t *)(uintptr_t)(h->at + o), h->was[o], __ATOMIC_RELEASE);
    }
    rnd.n = 0;
    rnd.on = false;
}

static void randomize(uint32_t seed) {
    static uint64_t at[ROWS_MAX];
    static uint8_t rows[ROWS_MAX][ROW_SIZE], of[ROWS_MAX];
    uint64_t where[ENC_TABLES] = {0};
    int own = 0, n = 0;
    for (int t = 0; t < ENC_TABLES; t++) {  // (all three read first: one shuffle for the game)
        int got = sv_enc_table_rows(t, at + n, ROWS_MAX - n, &where[t], &own);
        if (got == -1) return;  // (not read by the game yet)
        if (got < 0) {
            rnd.failed = true;
            LOG("[random] off, nothing changed: not version 4.0.0's encounter tables (a mod's?)\n");
            return;
        }
        memset(of + n, t, (size_t)got);
        n += got;
    }
    if (!load()) {
        rnd.failed = true;
        LOG("[random] off, nothing changed: no " SV_SPAWN_RANDOM_DATA " (the start screen makes it)\n");
        return;
    }
    for (int i = 0; i < n; i++)
        if (!peek(at[i], rows[i], ROW_SIZE)) return;
    int species_at = band_at(rows, n, false), form_at = band_at(rows, n, true);
    for (int i = 0; i < n; i++) {  // (only what this game spawns)
        if (!rows[i][ROW_VERSION + own]) continue;
        int k = key_of(u16(rows[i] + ROW_SPECIES), rows[i][ROW_FORM]);
        if (k < 0) continue;
        for (int j = 0; j < 5; j++)
            if (rows[i][ROW_ON + j]) keys[k].on |= 1 << (j > 3 ? 3 : j);
    }
    shuffle(seed);
    if (species_at < 0)  // (to find it by hand: one row that has a companion)
        for (int i = 0; i < n; i++) {
            int b = 0;
            while (b < nbands && !band_row(rows[i], &bands[b])) b++;
            if (b == nbands || bands[b].with == bands[b].species) continue;
            char hex[2 * ROW_SIZE + 1];
            for (int o = 0; o < ROW_SIZE; o++) snprintf(hex + 2 * o, 3, "%02x", rows[i][o]);
            LOG("[random] companions not found; species %u's row, with %u.%u: %s\n", bands[b].species, bands[b].with,
                bands[b].with_form, hex);
            break;
        }
    int changed = 0, companions = 0;
    for (int i = 0; i < n; i++) {
        if (!rows[i][ROW_VERSION + own]) continue;
        Held *h = &rnd.held[rnd.n];
        h->at = at[i];
        h->table = of[i];
        memcpy(h->was, rows[i], ROW_SIZE);
        memcpy(h->now, rows[i], ROW_SIZE);
        int k = key_of(u16(h->was + ROW_SPECIES), h->was[ROW_FORM]);
        if (k >= 0 && keys[k].to != k) {
            put16(h->now + ROW_SPECIES, keys[keys[k].to].species);
            h->now[ROW_FORM] = keys[keys[k].to].form;
            changed++;
        }
        for (int b = 0; species_at >= 0 && b < nbands; b++) {
            if (!band_row(h->was, &bands[b]) || u16(h->was + species_at) != bands[b].with) continue;
            int w = key_of(bands[b].with, bands[b].with_form);
            if (w >= 0 && keys[w].on && keys[w].to != w && (form_at >= 0 || !keys[keys[w].to].form)) {
                put16(h->now + species_at, keys[keys[w].to].species);
                if (form_at >= 0) h->now[form_at] = keys[keys[w].to].form;
                companions++;
            }
            break;
        }
        if (!memcmp(h->now, h->was, ROW_SIZE)) continue;
        // (only the bytes that differ: the game may be using the row's other fields)
        for (int o = 0; o < ROW_SIZE; o++)
            if (h->now[o] != h->was[o]) __atomic_store_n((uint8_t *)(uintptr_t)(h->at + o), h->now[o], __ATOMIC_RELEASE);
        rnd.n++;
    }
    memcpy(rnd.tables, where, sizeof where);
    rnd.seed = seed;
    rnd.on = true;
    // (what became what, for a player asking where one went: eight a line)
    char line[256];
    int len = 0, in = 0;
    for (int k = 0; k < nkeys; k++) {
        if (!keys[k].on) continue;
        const Key *to = &keys[keys[k].to];
        len += snprintf(line + len, sizeof line - (size_t)len, " %u.%u>%u.%u", keys[k].species, keys[k].form, to->species, to->form);
        if (++in == 8) LOG("[random] species%s\n", line), len = in = 0;
    }
    if (in) LOG("[random] species%s\n", line);
    LOG("[random] seed %u: %d row(s) with another Pokémon, %d companion(s) too (kept at +0x%x, form +0x%x)\n", seed, changed,
        companions, species_at, form_at);
}

// Once a game frame, on the scripts' thread (framepace.c), after the unified encounters
void rt_sv_spawn_random_frame(uint32_t frame) {
    static uint32_t looked;
    if (frame - looked < 32) return;
    looked = frame;
    if (!rnd.asked || getenv("LARECOMP_SV_SPAWN_RANDOM")) rnd.asked = true, rnd.wanted = sv_spawn_on();
    bool wanted = rnd.wanted;
    if (rnd.on) {  // (switched off, or a table read again, which is the game's own: undone, and looked at anew)
        bool same = wanted;
        for (int t = 0; same && t < ENC_TABLES; t++) {
            uint64_t table;
            if (!sv_enc_table_at(t, &table)) return;
            same = table == rnd.tables[t];
        }
        if (same) return;
        LOG("[random] %s\n", wanted ? "the encounter tables changed: looking for their rows again" : "off");
        undo();
        return;
    }
    if (!wanted || rnd.failed || !sv_enc_settled()) return;
    randomize(sv_spawn_seed());
}

RT_ON_RESET(spawn_random_reset) {
    undo();
    memset(&rnd, 0, sizeof rnd);
}
