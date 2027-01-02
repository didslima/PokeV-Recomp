// The spawn randomizer's settings (sv_spawn_random.c; the start screen's Tools > Randomizer): on or off, and the seed, in
// the data folder (not in cache/, which may be cleared). A way to play of its own, so not a gameplay profile's. The seed
// is made the first time it is needed and shown, so that two players can have the same world.
// LARECOMP_SV_SPAWN_RANDOM=1/0 and LARECOMP_SV_SPAWN_SEED=<n> go first.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define SV_SPAWN_FILE "spawn_random.txt"
#define SV_SPAWN_SEED_MAX 999999999u

typedef struct { bool on; uint32_t seed; } SvSpawnSettings;  // seed 0: none made yet

static inline SvSpawnSettings sv_spawn_saved(void) {
    SvSpawnSettings s = {false, 0};
    FILE *f = fopen(SV_SPAWN_FILE, "r");
    if (!f) return s;
    unsigned on = 0;
    unsigned long seed = 0;
    if (fscanf(f, "on %u seed %lu", &on, &seed) == 2) {
        s.on = on == 1;
        s.seed = seed <= SV_SPAWN_SEED_MAX ? (uint32_t)seed : 0;
    }
    fclose(f);
    return s;
}

static inline void sv_spawn_save(SvSpawnSettings s) {
    FILE *f = fopen(SV_SPAWN_FILE, "w");
    if (!f) return;
    fprintf(f, "on %u\nseed %u\n", s.on ? 1u : 0u, s.seed);
    fclose(f);
}

static inline bool sv_spawn_on(void) {
    const char *e = getenv("LARECOMP_SV_SPAWN_RANDOM");
    return e ? !strcmp(e, "1") : sv_spawn_saved().on;
}

static inline uint32_t sv_spawn_seed_new(void) {
    uint32_t x = (uint32_t)time(NULL) ^ (uint32_t)clock() << 16;
    x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu, x ^= x >> 16;
    return x % SV_SPAWN_SEED_MAX + 1;
}

// The seed to play with: never 0
static inline uint32_t sv_spawn_seed(void) {
    const char *e = getenv("LARECOMP_SV_SPAWN_SEED");
    unsigned long v = e ? strtoul(e, NULL, 10) : 0;
    if (v >= 1 && v <= SV_SPAWN_SEED_MAX) return (uint32_t)v;
    SvSpawnSettings s = sv_spawn_saved();
    if (!s.seed) {
        s.seed = sv_spawn_seed_new();
        sv_spawn_save(s);
    }
    return s.seed;
}
