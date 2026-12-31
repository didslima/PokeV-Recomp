// Pokémon Scarlet / Violet 4.0.0: Hisuian forms, and the Pokémon that first appeared in Hisui, in Paldea's wild (the start
// screen's Enhancements page, or LARECOMP_SV_HISUI_FORMS=1; off by default). The game has their models and data already,
// and none of them in its Paldea encounter table: the table is laid over the packs with 22 rows added
// (tools/za/sv_hisui_forms.py makes it from the player's own files, each row a copy of one of the game's, half as
// frequent). After the mods: one with an encounter table of its own keeps it. Caught ones are saved like any other and
// stay when this is off.
#include "sv_hisui_forms.h"
#include "../hle.h"
#include "enhancements.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define TABLE "world/data/encount/pokedata/pokedata/pokedata_array.bin"
#define TABLE_SIZE 63528
#define TABLE_FNV 0xBE1F73E283D2403Full  // (of what is made from 4.0.0's table)

// Is it there? (all of it: the game would get a damaged one in place of its good one)
SvHisuiTable sv_hisui_table_made(void) {
    FILE *f = fopen(SV_HISUI_DIR "/.made", "r");
    bool made = f && fgetc(f) == '1';
    if (f) fclose(f);
    f = made ? fopen(SV_HISUI_DIR "/romfs/" TABLE, "rb") : NULL;
    if (!f) return SV_HISUI_NOT_MADE;
    uint8_t *d = (uint8_t *)malloc(TABLE_SIZE + 1);
    size_t n = d ? fread(d, 1, TABLE_SIZE + 1, f) : 0;
    fclose(f);
    uint64_t h = 0xcbf29ce484222325ull;
    for (size_t i = 0; i < n; i++) h = (h ^ d[i]) * 0x100000001b3ull;
    free(d);
    return n == TABLE_SIZE && h == TABLE_FNV ? SV_HISUI_MADE : SV_HISUI_DAMAGED;
}

// The folder to lay over the game's files, or NULL: it is off, or nothing made yet (the start screen makes it)
const char *sv_hisui_layer(void) {
    if (!rt_enhancement_on("LARECOMP_SV_HISUI_FORMS")) return NULL;
    SvHisuiTable t = sv_hisui_table_made();
    LOG("[hisui] Hisuian Pokémon in Paldea: %s\n",
        t == SV_HISUI_MADE ? "on" : t == SV_HISUI_DAMAGED ? "off, its file is damaged" : "off, its file isn't made yet");
    return t == SV_HISUI_MADE ? SV_HISUI_DIR "/romfs" : NULL;
}
