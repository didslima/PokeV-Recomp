// Pokémon Scarlet / Violet 4.0.0: when the Nuzlocke mode's mark is on the screen (settings nuzlocke_watermark, F1 > Nuzlocke, on by
// default). Only to be seen: it reads what the game's scripts have open and writes nothing, neither there nor in the run's record,
// and sv_nuzlocke.c, where the rules are, doesn't know of it.
//
// The game keeps drawing the world behind its menus, so the picture itself doesn't tell. Its scripts do: the view of the field's
// own display (FIELD_VIEW: the map in the corner, the objective) has at [6] whether that display is up - it goes as the
// menu, the bag, the map, a page of the Pokédex, a talk or a load begins, and is back with the player's control. On the way into a
// Tera Raid it is up for 3 s over a white screen: LOAD_VIEW's [16] is set from there on. In a battle it is down; there the battle's view ([12]: its interface, [5]: ready) tells, as sv_nuzlocke.c battle_update has it,
// but for its Pokémon screen, while which PARTY_VIEW has [37] set.
#include "../hle.h"
#include "../rt.h"
#include "../settings.h"
#include "sv_nuzlocke.h"
#include "sv_nuzlocke_mark.h"
#include <stdatomic.h>

uint64_t rt_sv_view(uint64_t globals, const char *cls, int nth);  // sv_prologue.c: the nth open view of this class, 0: none
#define FIELD_VIEW "CCA659CC7D4A35CB6"
#define BATTLE_VIEW "CA5A5606298DDCB29"
#define LOAD_VIEW "C4EE52E49562F8277"
#define PARTY_VIEW "C549BBD3C1B895826"
#define SETTLE 3                  // looks in a row before it shows (0.4 s at 60 fps): the display is up for a moment as a save loads
#define STALE_NS 2000000000ull    // not looked for this long: the scripts have stopped (a long load), nobody plays

static _Atomic uint64_t seen_ns;  // the last look that found the game played, 0: it isn't
static int row;                   // (the scripts' thread's)

// t[i] when it is in the table's array part, where the views keep these (Table: alimit 0xc, array 0x10; values of 16 bytes)
static const uint8_t *at(uint64_t t, uint32_t i) {
    if (!t || i > *(const uint32_t *)(uintptr_t)(t + 0xc)) return NULL;
    return (const uint8_t *)(uintptr_t)(*(const uint64_t *)(uintptr_t)(t + 0x10) + 16ull * (i - 1));
}
static bool is_true(const uint8_t *v) { return v && v[8] == 0x11; }
static bool playing(uint64_t globals) {
    uint64_t view = rt_sv_view(globals, FIELD_VIEW, 0);
    if (!view) return false;  // (the title screen: no battle either)
    if (is_true(at(view, 6))) return !is_true(at(rt_sv_view(globals, LOAD_VIEW, 0), 16));
    for (int i = 0; (view = rt_sv_view(globals, BATTLE_VIEW, i)); i++) {
        const uint8_t *ui = at(view, 12);
        if (ui && (ui[8] & 0x0f) == 5 && is_true(at(*(const uint64_t *)ui, 5)))
            return !is_true(at(rt_sv_view(globals, PARTY_VIEW, 0), 37));
    }
    return false;
}
void rt_sv_nuzlocke_mark_script(uint64_t globals) {  // (with the option off too: turned on, it is there at once)
    row = playing(globals) ? row + (row < SETTLE) : 0;
    atomic_store_explicit(&seen_ns, row == SETTLE ? plat_now_ns() : 0, memory_order_relaxed);
}
bool rt_sv_nuzlocke_mark_wanted(void) {
    if (!g_settings.nuzlocke_watermark || !rt_sv_nuzlocke_active()) return false;
    uint64_t seen = atomic_load_explicit(&seen_ns, memory_order_relaxed), now = plat_now_ns();
    return seen && (now < seen || now - seen < STALE_NS);
}
RT_ON_RESET(sv_nuzlocke_mark_reset) { atomic_store(&seen_ns, 0), row = 0; }
