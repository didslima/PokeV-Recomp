// Fast forward: its step, who it stops for, and its key / button (tools/test_fast_forward.py)
#include <SDL3/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../runtime/fast_forward.h"
#include "../runtime/input_bind.h"
#include "../runtime/settings.h"

Settings g_settings;
static bool room, menu;
static uint64_t now_ns = 1;
static int notices;
bool menu_input_captured(void) { return menu; }
#define KEY(on) ff_input(BIND_DEV_KEY, on)
#define PAD(on) ff_input(BIND_DEV_PAD, on)
#define MS 1000000ull
static uint64_t sticks(int held, int ms) { now_ns += ms * MS; return ff_sticks((uint64_t)held, 1, 2, now_ns); }
bool linkplay_in_room(void) { return room; }
uint64_t plat_now_ns(void) { return now_ns; }
void menu_notice(const char *t, int s) { (void)t, (void)s, notices++; }
const char *ui_tr(const char *en, const char *pt) { (void)pt; return en; }
int settings_on_steam_deck(void) { return 0; }
int input_pad_family(void) { return 0; }
int input_family_of_type(int t) { (void)t; return 0; }
void rt_log(const char *f, ...) { (void)f; }

static void press_key(int sc) {
    SDL_Event e = {0};
    e.type = SDL_EVENT_KEY_DOWN, e.key.scancode = (SDL_Scancode)sc;
    assert(bind_capture_event(&e));
}
static void press_pad(int b) {
    SDL_Event e = {0};
    e.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN, e.gbutton.button = (Uint8)b;
    assert(bind_capture_event(&e));
}
static void saved(char *out, size_t n) {
    FILE *f = tmpfile();
    bind_settings_save(f);
    rewind(f);
    out[fread(out, 1, n - 1, f)] = 0;
    fclose(f);
}

int main(void) {
    // the step: 60 fps x 2 is the game's own 30 fps step; never over 50 ms, never under the frame's own time
    assert(ff_step_ns(16666667, 100) == 16666667);
    assert(ff_step_ns(16666667, 200) == 33333334);
    assert(ff_step_ns(16666667, 300) == FF_STEP_MAX_NS);
    assert(ff_step_ns(33333333, 200) == FF_STEP_MAX_NS);
    assert(ff_step_ns(60000000, 200) == 60000000);
    assert(ff_step_ns(16000000, 125) == 20000000 && ff_step_ns(16000000, 275) == 44000000);
    // held / released / off
    g_settings.ff_speed = 200;
    ff_frame(); assert(ff_percent() == 100);
    KEY(true); ff_frame(); assert(ff_percent() == 200);
    g_settings.ff_speed = 300; ff_frame(); assert(ff_percent() == 300);
    g_settings.ff_speed = 100; ff_frame(); assert(ff_percent() == 100);
    g_settings.ff_speed = 200; ff_frame(); assert(ff_percent() == 200);
    g_settings.ff_speed = 125; ff_frame(); assert(ff_percent() == 125);
    g_settings.ff_speed = 200;
    // others in the game: stops while held, says so once per press, back 10 s after the last datagram
    KEY(false); ff_frame(); assert(ff_percent() == 100);
    room = true; KEY(true); ff_frame(); ff_frame(); assert(ff_percent() == 100 && notices == 1);
    room = false; ff_frame(); assert(ff_percent() == 200);
    ff_note_peer_data(); ff_frame(); assert(ff_percent() == 100);
    now_ns += 9000000000ull; ff_frame(); assert(ff_percent() == 100);
    now_ns += 2000000000ull; ff_frame(); assert(ff_percent() == 200);
    menu = true; ff_frame(); assert(ff_percent() == 100);
    menu = false; KEY(false); ff_frame(); assert(ff_percent() == 100);
    // the keyboard set to switch
    g_settings.ff_key_toggle = true;
    KEY(true); KEY(false); ff_frame(); assert(ff_percent() == 200);
    KEY(true); KEY(false); ff_frame(); assert(ff_percent() == 100);
    g_settings.ff_key_toggle = false;
    // the controller switches: on with a press, stays on, off with the next; not from the menu; others end it for good
    PAD(true); ff_frame(); assert(ff_percent() == 200);
    PAD(false); ff_frame(); assert(ff_percent() == 200);
    menu = true; ff_frame(); assert(ff_percent() == 100); PAD(true); PAD(false);
    menu = false; ff_frame(); assert(ff_percent() == 200);
    PAD(true); PAD(false); ff_frame(); assert(ff_percent() == 100);
    PAD(true); PAD(false); room = true; ff_frame(); room = false; ff_frame(); assert(ff_percent() == 100);
    // both sticks, a little apart: the switch, and the game sees neither, until both are up
    assert(sticks(0, 10) == 0 && sticks(1, 10) == 0 && sticks(1, 40) == 0 && sticks(3, 10) == 0);
    ff_frame(); assert(ff_percent() == 200);
    assert(sticks(2, 500) == 0 && sticks(0, 10) == 0);
    ff_frame(); assert(ff_percent() == 200);
    assert(sticks(3, 10) == 0 && sticks(0, 200) == 0);
    ff_frame(); assert(ff_percent() == 100);
    // one alone: the game's, late by the wait when held, a press of its own when let go sooner
    assert(sticks(1, 10) == 0 && sticks(1, 100) == 1 && sticks(3, 10) == 3 && sticks(0, 10) == 0);
    assert(sticks(2, 10) == 0 && sticks(0, 30) == 2 && sticks(0, 20) == 2 && sticks(0, 40) == 0);
    ff_frame(); assert(ff_percent() == 100);
    // fast forward off, or on another button: at once
    g_settings.ff_speed = 100; assert(sticks(1, 10) == 1 && sticks(3, 10) == 3 && sticks(0, 10) == 0); g_settings.ff_speed = 200;
    // bindings: Tab, both sticks; a shared button stays the game's too; the same one again removes it
    char b[4096];
    assert(g_bind_ff[BIND_DEV_KEY] == SDL_SCANCODE_TAB && g_bind_ff[BIND_DEV_PAD] == BIND_FF_STICKS);
    int a = g_bind_pad[BIND_LSTICK];
    bind_capture_begin(BIND_DEV_PAD, BIND_FF); press_pad(a);
    assert(g_bind_ff[BIND_DEV_PAD] == a && g_bind_pad[BIND_LSTICK] == a && !bind_is_default(BIND_DEV_PAD));
    bind_capture_begin(BIND_DEV_KEY, BIND_FF); press_key(SDL_SCANCODE_V);
    saved(b, sizeof b);
    assert(strstr(b, "bind_pad_ff = lstick\n") && strstr(b, "bind_key_ff = V\n"));
    bind_capture_begin(BIND_DEV_PAD, BIND_FF); press_pad(a);
    bind_capture_begin(BIND_DEV_KEY, BIND_FF); press_key(SDL_SCANCODE_V);
    assert(g_bind_ff[BIND_DEV_PAD] == -1 && g_bind_ff[BIND_DEV_KEY] == 0);
    saved(b, sizeof b);
    assert(strstr(b, "bind_pad_ff = none\n") && strstr(b, "bind_key_ff = none\n"));
    // larecomp.ini
    assert(bind_settings_load("bind_pad_ff", "ltrigger") && g_bind_ff[BIND_DEV_PAD] == PADB_LTRIGGER);
    assert(bind_settings_load("bind_pad_ff", "none") && g_bind_ff[BIND_DEV_PAD] == -1);
    assert(bind_settings_load("bind_pad_ff", "sticks") && g_bind_ff[BIND_DEV_PAD] == BIND_FF_STICKS);
    assert(bind_settings_load("bind_key_ff", "none") && g_bind_ff[BIND_DEV_KEY] == 0);
    bind_reset(BIND_DEV_PAD), bind_reset(BIND_DEV_KEY);
    assert(bind_is_default(BIND_DEV_PAD) && bind_is_default(BIND_DEV_KEY) && g_bind_ff[BIND_DEV_KEY] == SDL_SCANCODE_TAB);
    // an older file with a game input on Tab: fast forward leaves it; one that chose to share keeps both
    // the face buttons' layout: all four at once, from a half swapped set, and an input on one of them keeps a button
    assert(bind_face_layout() == FACE_SWITCH);
    bind_settings_load("bind_pad_x", "west"), bind_settings_load("bind_pad_y", "north");
    assert(bind_face_layout() == FACE_CUSTOM);
    bind_face_layout_set(FACE_SWITCH);
    assert(bind_face_layout() == FACE_SWITCH && bind_is_default(BIND_DEV_PAD));
    bind_settings_load("bind_pad_a", "lshoulder"), bind_settings_load("bind_pad_l", "south"), bind_settings_load("bind_pad_b", "east");
    bind_face_layout_set(FACE_XBOX);
    assert(bind_face_layout() == FACE_XBOX && g_bind_pad[BIND_A] == SDL_GAMEPAD_BUTTON_SOUTH &&
           g_bind_pad[BIND_X] == SDL_GAMEPAD_BUTTON_WEST && g_bind_pad[BIND_L] == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    bind_face_layout_set(FACE_CUSTOM);
    assert(bind_face_layout() == FACE_XBOX);
    bind_reset(BIND_DEV_PAD);
    bind_settings_load("bind_key_a", "Tab");
    assert(g_bind_key[BIND_A] == SDL_SCANCODE_TAB && g_bind_ff[BIND_DEV_KEY] == 0);
    bind_settings_load("bind_key_ff", "Tab");
    assert(g_bind_ff[BIND_DEV_KEY] == SDL_SCANCODE_TAB);
    puts("fast forward: ok");
    return 0;
}
