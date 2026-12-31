// Hisuian Pokémon in Paldea (sv_hisui_forms.c): the table made for them, for the start screen and sv_encounters.c too
#pragma once
#include <stdbool.h>

#define SV_HISUI_DIR "cache/hisui_forms"  // tools/za/sv_hisui_forms.py (both games have the same table)

// Is it one of the Pokémon the table is given? (The game's own Paldea table has none of them.)
static inline bool sv_hisui_row(int species, int form) {
    static const short forms[] = {58, 59, 100, 101, 157, 211, 215, 503, 549, 570, 571, 628, 705, 706, 713};  // (form 1)
    if (species >= 899 && species <= 904) return form == 0;
    if (species == 550) return form == 2;  // (the white-striped Basculin)
    for (unsigned i = 0; i < sizeof forms / sizeof *forms; i++)
        if (species == forms[i]) return form == 1;
    return false;
}

#ifdef __cplusplus
extern "C" {
#endif
typedef enum { SV_HISUI_NOT_MADE, SV_HISUI_DAMAGED, SV_HISUI_MADE } SvHisuiTable;
SvHisuiTable sv_hisui_table_made(void);
#ifdef __cplusplus
}
#endif
