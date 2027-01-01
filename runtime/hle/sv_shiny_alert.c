// Pokémon Scarlet / Violet 4.0.0: Shiny Alert (issue #205): when a wild Pokémon is generated shiny, a chime (settings
// sv_shiny_sound; env LARECOMP_SV_SHINY_SOUND=1/0 goes first) and / or a notice in the top right corner (sv_shiny_notice,
// LARECOMP_SV_SHINY_NOTICE=1/0). Both on F1 > Cheats, off by default. Nothing of the game changes (the sparkle over a
// shiny in the field is another option: sv_shiny_sparkle.c).
//
// Which generations are wild spawns, and which came out shiny, is sv_shiny_rate.c's to say (rt_sv_shiny_wild_take), with
// that option on or off. The moment to tell is the return of the C function the spawn script calls to generate
// (c113335A8.f7AC1FE6B), seen by the hook after every such function (sv_move_arrival.c): nothing for players to compile
// again. It is when the Pokémon is made, so it may be behind the player or not drawn yet. Not told: a shiny forced by an
// outbreak's rarePercentage (another PID mode, no draws), raids, Titans, eggs and fixed encounters.
//
// At most one alert in 4 s: in an area full of spawns with shiny odds raised it would ring on and on (tried with the
// odds forced). The chime is our own (synthesized here, no game audio), mixed by the audio
// renderer (runtime/services/audio.c) into the game's output, so it follows the menu's volume.
#include "../rt.h"
#include "../settings.h"
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#define GENERATE_FN 0x70012451d0ull

int rt_sv_shiny_wild_take(void);                        // (sv_shiny_rate.c)

extern void menu_shiny_notice(const char *text, int seconds);  // runtime/ui/menu.mm (top right)

static atomic_int g_ring;  // set here, taken by the audio thread

static int on(const char *env, bool setting) {
    const char *e = getenv(env);
    return e && *e ? e[0] == '1' && !e[1] : setting;
}

static int64_t g_quiet_until;  // seconds (the scripts' thread's alone)

void sv_shiny_alert_call(uint64_t f) {
    if (f != GENERATE_FN || !rt_sv_shiny_wild_take()) return;
    int sound = on("LARECOMP_SV_SHINY_SOUND", g_settings.sv_shiny_sound);
    int notice = on("LARECOMP_SV_SHINY_NOTICE", g_settings.sv_shiny_notice);
    if (!sound && !notice) return;
    LOG("[shiny] a wild shiny Pokemon appeared\n");
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    if (now.tv_sec < g_quiet_until) return;
    g_quiet_until = now.tv_sec + 4;
    if (sound) atomic_store(&g_ring, 1);
    if (notice) menu_shiny_notice(UI_TR("A shiny Pokémon appeared nearby!", "Um Pokémon shiny apareceu por perto!"), 4);
}

// Four rising bell notes (E6 B6 E7 G#7), 70 ms apart, each dying away; added to n interleaved stereo frames. The audio
// thread's alone, but for g_ring.
void sv_shiny_chime_mix(float *stereo, uint32_t n, uint32_t rate) {
    static const float HZ[] = {1318.51f, 1975.53f, 2637.02f, 3322.44f};
    static uint32_t at, end;  // frames into the chime, and its length
    if (atomic_exchange(&g_ring, 0)) at = 0, end = rate;  // (1 s)
    for (uint32_t i = 0; i < n && at < end; i++, at++) {
        float t = (float)at / rate, v = 0;
        for (int k = 0; k < 4; k++) {
            float s = t - 0.07f * k;
            if (s < 0) break;
            float env = expf(-s * 7.0f) * (s < 0.004f ? s / 0.004f : 1.0f);  // (4 ms attack: no click)
            v += env * sinf(6.2831853f * HZ[k] * s);
        }
        v *= 0.04125f;
        if (end - at < rate / 20) v *= (float)(end - at) / (rate / 20);  // (the tail fades out)
        for (int c = 0; c < 2; c++) {
            float o = stereo[i * 2 + c] + v;
            stereo[i * 2 + c] = o < -1 ? -1 : o > 1 ? 1 : o;
        }
    }
}
