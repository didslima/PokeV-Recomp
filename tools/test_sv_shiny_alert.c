// The Shiny Alert (runtime/hle/sv_shiny_alert.c, issue #205) over sv_shiny_rate.c, driven as the generated patches and the
// scripts' C function hook drive them: told once for a wild shiny, with Higher Shiny Rate off or on; never for one that
// isn't shiny, one that isn't wild, another function or the option off; and the chime's samples. Run from the repo root:
//   cc -std=gnu11 -O1 -UNDEBUG -Iruntime tools/test_sv_shiny_alert.c -lpthread -lm -o /tmp/t && /tmp/t
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "settings.h"
Settings g_settings;
#include "hle/sv_shiny_rate.c"
#include "hle/sv_shiny_alert.c"

static int told, shown;  // chimes asked for, lines shown
void menu_shiny_notice(const char *text, int seconds) { (void)text, (void)seconds, shown++; }
const char *ui_tr(const char *en, const char *pt) { (void)pt; return en; }

#define MODE3 0x3ffffffffull

// The patched generator's unseeded loop on a block: the draw that is shiny (1 the first), 0: none of them
static void generate(uint64_t x1, uint8_t rc, uint32_t shiny_at) {
    if (rt_sv_shiny_gen_begin(x1)) rt_sv_shiny_gen_check(x1, MODE3, rc);
    uint32_t i = 0;
    do { if (++i == shiny_at) break; } while (i < rt_sv_shiny_rolls(rc));
}
static void call(uint64_t f) {
    sv_shiny_alert_call(f);
    told += atomic_exchange(&g_ring, 0);
}
static int wild(uint8_t rc, uint32_t shiny_at) {
    int before = told;
    atomic_store(&g_ring, 0);
    g_quiet_until = 0;
    rt_sv_shiny_rolls_tag(0x7000001000ull, 0x37, rc);
    generate(0x7000001000ull, rc, shiny_at);
    call(GENERATE_FN);
    return told - before;
}

int main(void) {
    unsetenv("LARECOMP_SV_SHINY_SOUND");
    unsetenv("LARECOMP_SV_SHINY_NOTICE");
    g_settings.sv_shiny_rate = 64;
    assert(wild(3, 1) == 0);  // (off)
    g_settings.sv_shiny_sound = true;
    assert(wild(1, 0) == 0 && wild(3, 0) == 0);
    assert(wild(1, 1) == 1 && wild(3, 3) == 1);  // (the last draw too)
    g_settings.sv_higher_shiny_rate = true;
    assert(wild(3, 100) == 1 && wild(3, 192) == 1 && wild(3, 0) == 0);

    // a model on display (no setter), even a shiny one: nobody appeared
    generate(0x7000002000ull, 1, 1);
    call(GENERATE_FN);
    assert(told == 4);
    // another function's return tells nothing, and the generation's own still does, once
    rt_sv_shiny_rolls_tag(0x7000001000ull, 0x37, 1);
    generate(0x7000001000ull, 1, 1);
    call(GENERATE_FN + 4);
    assert(told == 4);
    call(GENERATE_FN);
    call(GENERATE_FN);
    assert(told == 5);

    // each on its own, and at most one alert in 30 s
    assert(shown == 0);
    g_settings.sv_shiny_sound = false, g_settings.sv_shiny_notice = true;
    assert(wild(1, 1) == 0 && shown == 1);
    g_settings.sv_shiny_sound = true;
    assert(wild(1, 1) == 1 && shown == 2);
    rt_sv_shiny_rolls_tag(0x7000001000ull, 0x37, 1);
    generate(0x7000001000ull, 1, 1);
    call(GENERATE_FN);
    assert(told == 6 && shown == 2);

    // the chime: silence until one is told, then about a second of sound within the limits, then silence
    static float b[2 * 48000];
    atomic_store(&g_ring, 0);
    sv_shiny_chime_mix(b, 480, 48000);
    for (int i = 0; i < 960; i++) assert(b[i] == 0);
    atomic_store(&g_ring, 1);
    float peak = 0;
    for (int f = 0; f < 120; f++) {
        memset(b, 0, 960 * sizeof *b);
        sv_shiny_chime_mix(b, 480, 48000);
        for (int i = 0; i < 960; i++) if (fabsf(b[i]) > peak) peak = fabsf(b[i]);
        if (f >= 100) for (int i = 0; i < 960; i++) assert(b[i] == 0);
    }
    assert(peak > 0.03f && peak < 0.17f);
    puts("sv shiny alert: passed");
    return 0;
}
