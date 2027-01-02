// Scarlet / Violet: items put in the bag while playing (F1 > Cheats > Items; runtime/hle/sv_items.c).
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// The menu's rows, in its order
enum {
    SV_ITEM_MASTER_BALL,
    SV_ITEM_RARE_CANDY,
    SV_ITEM_EXP_XS,
    SV_ITEM_EXP_S,
    SV_ITEM_EXP_M,
    SV_ITEM_EXP_L,
    SV_ITEM_EXP_XL,
    SV_ITEM_GOLD_CAP,
    SV_ITEM_CAPSULE,
    SV_ITEM_PATCH,
    SV_ITEMS,
};
#define SV_ITEM_MAX 999

// Ask for at least `qty` of an item: done at the scripts' next frame (never takes any away)
void rt_sv_items_give(int item, int qty);
// How many of each the bag has, as of the last frame; false: no bag yet. (asking keeps them coming)
bool rt_sv_items_counts(int counts[SV_ITEMS]);
// From the hook on the scripts' thread, once a frame (framepace.c rt_sv_lua_call)
bool rt_sv_items_wants_scripts(void);
void rt_sv_items_script(uint64_t L, uint64_t globals);

#ifdef __cplusplus
}
#endif
