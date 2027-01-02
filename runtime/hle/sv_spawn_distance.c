// Pokémon Scarlet & Violet: wild Pokémon appearing from farther away (F1 > Graphics, settings spawn_distance: 60 or 80 m; 0
// the game's 40). world/data/system/object_generation_range has, for wild Pokémon, where they are created (25-40 m),
// where they are taken away (45 m) and how many there are at once (15). The count goes up with the distance (30, 48): the
// same 15 over a wider circle would leave the field emptier. The game reads the table once at boot, so a change applies
// from the next start. It is a layer over the packs (services/fs.c): the start screen makes both levels' tables from the
// player's own files (tools/za/sv_spawn_distance.py, cache/spawn_distance/<m>/), nothing of the game's is shipped.
// Cost: more Pokémon at once is more draws and more of the game's CPU (+21% draws standing in a canyon at 80 m).
// LARECOMP_SV_SPAWN_DISTANCE=<40|60|80> overrides the setting. Check: tools/test_sv_spawn_distance.py.
#include "../rt.h"
#include "../settings.h"
#include "sv_spawn_distance.h"
#include <stdio.h>
#include <stdlib.h>

#define TABLE "world/data/system/object_generation_range/object_generation_range_array.bin"

// (what the tool makes of 4.0.0's table: size and FNV-1a 64)
static const struct { int metres; const char *path; size_t size; uint64_t fnv; } MADE[] = {
    {60, SV_SPAWN_DIR "/60/romfs/" TABLE, 312, 0x7f23d12da6f80465ull},
    {80, SV_SPAWN_DIR "/80/romfs/" TABLE, 312, 0x272ecc27bcd1789bull},
};

static bool file_made(int i) {
    FILE *f = fopen(MADE[i].path, "rb");
    if (!f) return false;
    uint8_t d[512];
    size_t n = fread(d, 1, sizeof d, f);
    fclose(f);
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t k = 0; k < n; k++) h = (h ^ d[k]) * 0x100000001b3ull;
    return n == MADE[i].size && h == MADE[i].fnv;
}

bool sv_spawn_made(void) { return file_made(0) && file_made(1); }

// The folder to lay over the game's files, or NULL: the game's distance, or no table for it (the start screen makes it)
const char *sv_spawn_layer(void) {
    const char *e = getenv("LARECOMP_SV_SPAWN_DISTANCE");
    int want = e ? atoi(e) : g_settings.spawn_distance;
    static char dir[64];
    for (int i = 0; i < 2; i++) {
        if (MADE[i].metres != want) continue;
        bool ok = file_made(i);
        LOG("[spawn] wild Pokémon appear within %d m: %s\n", want, ok ? "on" : "off, its file isn't made or is damaged");
        snprintf(dir, sizeof dir, SV_SPAWN_DIR "/%d/romfs", want);
        return ok ? dir : NULL;
    }
    return NULL;
}
