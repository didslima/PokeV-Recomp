// runtime/hle/sv_spawn_random.c on made-up rows: off touches nothing; on makes each species one other of the same tables
// (a shuffle, near in strength, living on the same things), companions with it; the unified encounters still see the
// game's rows; off again puts every byte back. Built and run by tools/test_sv_spawn_random.py. No game data.
#include <assert.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rt.h"

#undef LOG
#define LOG(...) (void)snprintf(g_last, sizeof g_last, __VA_ARGS__)
static char g_last[1024];
bool plat_self_read(uint64_t a, void *to, size_t n, size_t *got) {
    memcpy(to, (void *)(uintptr_t)a, n);
    if (got) *got = n;
    return true;
}
#include "hle/sv_spawn_random.c"

#define PER_TABLE 40
#define TOTAL (3 * PER_TABLE)
static uint8_t game[TOTAL][ROW_SIZE], before[TOTAL][ROW_SIZE];
static bool settled = true, moved;

bool sv_enc_settled(void) { return settled; }
bool sv_enc_table_at(int t, uint64_t *table) { *table = (uint64_t)(t + 1) << (moved ? 8 : 4); return true; }
int sv_enc_table_rows(int t, uint64_t *rows, int max, uint64_t *table, int *own) {
    assert(max >= PER_TABLE);
    for (int i = 0; i < PER_TABLE; i++) rows[i] = (uint64_t)(uintptr_t)game[t * PER_TABLE + i];
    sv_enc_table_at(t, table);
    *own = 1;
    return PER_TABLE;
}

static int species(int i) { return 100 + i; }  // one a row, land for the first 80, water for the rest
static void make(void) {
    memset(game, 0, sizeof game);
    FILE *f = fopen(SV_SPAWN_RANDOM_DATA, "w");
    assert(f);
    for (int i = 0; i < TOTAL; i++) {
        uint8_t *r = game[i];
        put16(r + ROW_SPECIES, (uint16_t)species(i));
        put16(r + ROW_LEVEL_MIN, 5), put16(r + ROW_LEVEL_MIN + 2, 10), put16(r + ROW_LEVEL_MIN + 4, 50);
        r[ROW_ON + (i < 80 ? 0 : 1)] = 1;
        r[ROW_VERSION] = 1, r[ROW_VERSION + 1] = i != 0;  // (row 0: the other game's alone, still locked)
        fprintf(f, "s %d 0 %d\n", species(i), 200 + 3 * i);
        if (i >= 1 && i <= 5) {  // companions: the next row's species
            put16(r + 0x84, (uint16_t)species(i + 10));
            fprintf(f, "b %d 0 5 10 50 %d 0\n", species(i), species(i + 10));
        }
    }
    fclose(f);
    memcpy(before, game, sizeof game);
}

static uint32_t frame = 100;
static void run(void) { rt_sv_spawn_random_frame(frame += 32); }

int main(void) {
    make();
    setenv("LARECOMP_SV_SPAWN_SEED", "77", 1);
    run();
    assert(!memcmp(game, before, sizeof game));  // off: nothing
    settled = false, setenv("LARECOMP_SV_SPAWN_RANDOM", "1", 1), run();
    assert(!memcmp(game, before, sizeof game));  // the unified encounters first
    settled = true, run();

    bool used[TOTAL] = {0};
    int changed = 0;
    for (int i = 1; i < TOTAL; i++) {
        int to = u16(game[i] + ROW_SPECIES) - 100;
        assert(to >= 1 && to < TOTAL && !used[to]);  // one of the tables' own, no two the same, never the locked one
        used[to] = true;
        assert((to < 80) == (i < 80));               // land stays land
        assert(abs(to - i) * 3 <= (200 + 3 * i) / 4);  // near in strength
        changed += to != i;
        assert(!memcmp(game[i] + ROW_LEVEL_MIN, before[i] + ROW_LEVEL_MIN, 6));
    }
    assert(changed > TOTAL / 2);
    assert(!memcmp(game[0], before[0], ROW_SIZE));
    for (int i = 1; i <= 5; i++)  // a companion becomes what its species became
        assert(u16(game[i] + 0x84) == u16(game[i + 10] + ROW_SPECIES));
    static uint8_t after[TOTAL][ROW_SIZE];
    memcpy(after, game, sizeof game);
    for (int i = 0; i < TOTAL; i++) {  // what sv_encounters.c reads is the game's row
        uint8_t copy[ROW_SIZE];
        memcpy(copy, game[i], ROW_SIZE);
        rt_sv_spawn_random_original((uint64_t)(uintptr_t)game[i], copy);
        assert(!memcmp(copy, before[i], ROW_SIZE));
    }
    setenv("LARECOMP_SV_SPAWN_RANDOM", "0", 1), run();
    assert(!memcmp(game, before, sizeof game));
    setenv("LARECOMP_SV_SPAWN_RANDOM", "1", 1), run();
    assert(!memcmp(game, after, sizeof game));  // the same seed, the same world
    moved = true, run();                        // tables elsewhere: never written through
    assert(!memcmp(game, after, sizeof game));

    unsetenv("LARECOMP_SV_SPAWN_SEED"), unsetenv("LARECOMP_SV_SPAWN_RANDOM");
    remove(SV_SPAWN_FILE);
    assert(!sv_spawn_on());  // off until chosen
    sv_spawn_save((SvSpawnSettings){true, 123456});
    assert(sv_spawn_on() && sv_spawn_seed() == 123456);
    sv_spawn_save((SvSpawnSettings){true, 0});
    uint32_t made = sv_spawn_seed();  // made once, and kept
    assert(made && made <= SV_SPAWN_SEED_MAX && sv_spawn_seed() == made && sv_spawn_on());
    puts("sv_spawn_random: ok");
    return 0;
}
