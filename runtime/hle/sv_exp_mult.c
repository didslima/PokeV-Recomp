// Pokémon Scarlet / Violet 4.0.0: experience and effort values (EVs) from battles, x0.5 to x2 (issue #320; setting
// sv_exp_mult, start screen: Cheats > Training and F1 > Cheats; off by default). LARECOMP_SV_EXP_MULT=<0.5..2> goes
// first. Read at every battle, so it works at once. Only what battles give: candies, vitamins and feathers are as ever.
//
// Experience: what CalcExp (main+0x1781ce8) works out for one party member, Lucky Egg and the rest counted, times the
// multiplier. It asks the runtime at its first instruction already (tools/sv_patches.py, for mods): sv_plugin.c runs it
// through rt_sv_exp_mult_calc. The Nuzlocke level cap is where the experience is stored, so it still holds.
//
// EVs: the yields of the defeated Pokémon, by stat, as f_7001781f54 asks for them (a method of its vtable, YIELD_FN:
// hle_override has it there; YIELD_LRS tells those six calls from any other). The game's own bonuses come after: Macho
// Brace doubles the multiplied yield, a Power item still adds its 8. Yields are 1 to 3: rounding them would leave most
// multipliers doing nothing, so the fraction is a chance of one more (1 EV at x1.25: 1, or 2 one time in four). A stat
// the defeated gives never comes to 0 below x1 (1 EV stays 1).
// No code is generated anew for either (nothing for players to compile again).
#include "../hle.h"
#include "../rt.h"
#include "../settings.h"
#include "sv_exp_mult.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <time.h>

#define YIELD_FN 0x7001486244ull    // (Pokémon's personal data, stat 0..5) -> EVs it gives
#define YIELD_END 0x7001486390ull
#define YIELD_HASH 0x498b1d842ecf8d3cull  // FNV-1a 64 of it

uint32_t rt_sv_exp_mult(void) {  // in percent, 50..200; 100: the game's own
    static int env = -2;
    if (env == -2) {
        const char *e = getenv("LARECOMP_SV_EXP_MULT");
        env = e && *e ? (int)(atof(e) * 100 + 0.5) : -1;
    }
    int m = env < 0 ? g_settings.sv_exp_mult : env;
    return m < 50 ? 50u : m > 200 ? 200u : (uint32_t)m;
}

uint32_t rt_sv_exp_scaled(uint32_t value, uint32_t percent) {  // half rounds up; never nothing out of something
    uint64_t out = ((uint64_t)value * percent + 50) / 100;
    if (value && !out) out = 1;
    return out > UINT32_MAX ? UINT32_MAX : (uint32_t)out;
}

// An EV yield: the fraction as a chance of one more. splitmix64 over a counter: no pattern across the six stats
static uint32_t ev_scaled(uint32_t value, uint32_t percent) {
    static _Atomic uint64_t state;
    uint64_t z = atomic_fetch_add_explicit(&state, 0x9e3779b97f4a7c15ull, memory_order_relaxed) + (uint64_t)time(NULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    const uint64_t v = (uint64_t)value * percent;
    const uint32_t out = (uint32_t)(v / 100 + (z % 100 < v % 100));
    return value && !out ? 1 : out;  // (a stat it doesn't give stays 0)
}

// The six calls of f_7001781f54, one per stat
static bool ev_call(uint64_t lr) {
    return lr == 0x7001781fd4ull || lr == 0x7001781fecull || lr == 0x7001782004ull || lr == 0x700178201cull ||
           lr == 0x7001782034ull || lr == 0x700178204cull;
}
static void yield_method(Cpu *c) {
    const uint64_t lr = c->x[30];
    dispatch_lookup(YIELD_FN)(c);
    if (ev_call(lr)) c->x[0] = ev_scaled((uint32_t)c->x[0], rt_sv_exp_mult());
}

// At boot (npc_detail.c rt_sv_anim_boot, as rt_sv_iv_judge_boot)
void rt_sv_exp_mult_boot(const Module *m) {
    static bool registered;
    if (registered || !m->base || YIELD_END - 0x7000000000ull > m->text_off + m->text_size) return;
    const uint8_t *p = (const uint8_t *)(uintptr_t)(m->base + (YIELD_FN - 0x7000000000ull));
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint64_t i = 0; i < YIELD_END - YIELD_FN; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    if (h != YIELD_HASH) {
        LOG("[expmult] not this build's code (%016llx): EVs as the game gives them\n", (unsigned long long)h);
        return;
    }
    registered = true;
    hle_override(YIELD_FN, yield_method, "sv_exp_mult");
}
