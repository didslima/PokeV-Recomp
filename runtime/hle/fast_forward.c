// Fast forward: held (or switched on), the game's world runs 1.25x to 3x as fast.
// The game steps by the frame time framepace.c hands it (rt_pla_frame_dt_ns), so it gets that time times the speed, in
// the 60 fps mode whatever the player's setting is: at 60 fps a 2x step is 33 ms, the step of the game's own 30 fps mode -
// nothing is asked of its physics that the Switch didn't ask, and nothing needs fewer frames. A step never gets longer
// than FF_STEP_MAX_NS (50 ms, the limit without fast forward too): a PC at 30 fps gets ~1.5x, not longer steps, which could
// go through walls or past events. Measured (2026-12-22, a scripted walk): 2.00x, ending where the normal walk does.
// Sound isn't sped up. The game code library isn't touched (no GAMELIB_ID change).
// Not while others play along (their consoles run at normal speed): with a Link Play room open or joined, or for
// FF_PEER_NS after a datagram from the network (the game's online play is UDP between consoles; its servers are TCP).
#include <SDL3/SDL.h>
#include <stdatomic.h>

#include "../fast_forward.h"
#include "../hle.h"
#include "../input_bind.h"
#include "../platform.h"
#include "../settings.h"

#define FF_PEER_NS 10000000000ull

static _Atomic int percent_now = 100;
static _Atomic uint64_t peer_at;

int ff_percent(void) { return atomic_load_explicit(&percent_now, memory_order_relaxed); }
void ff_note_peer_data(void) { atomic_store_explicit(&peer_at, plat_now_ns(), memory_order_relaxed); }

uint64_t ff_step_ns(uint64_t real_ns, int percent) {
    if (percent <= 100) return real_ns;
    uint64_t ns = real_ns * (uint64_t)percent / 100;
    return ns <= FF_STEP_MAX_NS ? ns : real_ns > FF_STEP_MAX_NS ? real_ns : FF_STEP_MAX_NS;
}

static bool with_others(uint64_t now) {
    extern bool linkplay_in_room(void);  // runtime/services/linkplay.c
    uint64_t at = atomic_load_explicit(&peer_at, memory_order_relaxed);
    return (at && (int64_t)(now - at) < (int64_t)FF_PEER_NS) || linkplay_in_room();
}

// Its key / button. A keyboard holds it (Tab, a finger to spare) unless set to switch; on a controller it is always a
// switch (once on, again off): the hands are busy, and holding both sticks down hurts.
extern bool menu_input_captured(void);  // runtime/ui/menu.mm
static _Atomic bool down_now[2], switched;
void ff_input(int dev, bool down) {
    if (atomic_exchange(&down_now[dev], down) == down) return;
    LOG("[input] fast forward %s %s\n", dev == BIND_DEV_PAD ? "button" : "key", down ? "down" : "up");
    bool toggles = dev == BIND_DEV_PAD || g_settings.ff_key_toggle;
    if (down && toggles && g_settings.ff_speed > 100 && !menu_input_captured()) atomic_fetch_xor(&switched, true);
}
void ff_switch_off(void) { switched = false; }
RT_ON_RESET(ff_reset) { ff_switch_off(); }
static bool ff_wanted(void) {
    if (g_settings.ff_speed <= 100) switched = false;
    if (g_settings.ff_speed <= 100 || menu_input_captured()) return false;
    return switched || (down_now[BIND_DEV_KEY] && !g_settings.ff_key_toggle);
}

// Both sticks pressed at once: nobody presses them in the same instant, so the first one is kept from the game for up to
// FF_CHORD_NS (it would crouch, or turn the camera) - then the other came and neither is the game's until both are up, or it
// didn't and the press goes on to the game. One let go sooner still reaches it, as a press of FF_TAP_NS.
#define FF_CHORD_NS 90000000ull
#define FF_TAP_NS 50000000ull
uint64_t ff_sticks(uint64_t held, uint64_t ls, uint64_t rs, uint64_t now) {
    static enum { NONE, WAIT, TAP, PASS, BOTH } st;  // (the game's polling thread only)
    static uint64_t since, first;
    held &= ls | rs;
    if (g_bind_ff[BIND_DEV_PAD] != BIND_FF_STICKS || g_settings.ff_speed <= 100) {
        if (st == BOTH) ff_input(BIND_DEV_PAD, false);
        st = held ? PASS : NONE;
        return held;
    }
    if (st == TAP && now - since >= FF_TAP_NS) st = NONE;
    if ((st == NONE || st == WAIT) && held == (ls | rs)) {
        st = BOTH;
        ff_input(BIND_DEV_PAD, true);
    }
    switch (st) {
    case NONE:
        if (held) st = WAIT, since = now, first = held;
        return 0;
    case WAIT:
        if (!held) { st = TAP, since = now; return first; }
        if (now - since < FF_CHORD_NS) return 0;
        st = PASS;
        return held;
    case TAP: return first;
    case PASS:
        if (!held) st = NONE;
        return held;
    case BOTH:
        if (!held) st = NONE, ff_input(BIND_DEV_PAD, false);
        return 0;
    }
    return held;
}

void ff_frame(void) {
    extern void menu_notice(const char *text, int seconds);  // runtime/ui/menu.mm
    static bool was_held;
    int f = ff_wanted() ? g_settings.ff_speed : 100;
    bool held = f > 100;
    if (held && with_others(plat_now_ns())) {
        f = 100;
        ff_switch_off();  // (or it would come back by itself once they left)
        if (!was_held) {
            LOG("[pace] fast forward: held, but others are playing along\n");
            menu_notice(UI_TR("Fast forward is off while playing with others.",
                              "O avanço rápido fica desligado ao jogar com outras pessoas."), 3);
        }
    }
    was_held = held;
    if (f != ff_percent()) LOG("[pace] fast forward: %gx\n", f / 100.0);
    atomic_store_explicit(&percent_now, f, memory_order_relaxed);
}
