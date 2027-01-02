// The game's controller when controllers come, go and change (tools/test_controller_change.py): the whole of
// runtime/hle/input.c on SDL's virtual gamepads, read as the game reads it (fill_state). Issue #181.
#ifndef INPUT_C
#define INPUT_C "../runtime/hle/input.c"
#endif
#include INPUT_C
#undef NDEBUG
#include <assert.h>
#include <stdio.h>

// ---- the rest of the runtime
Settings g_settings;
int g_game_is_la;
pthread_mutex_t g_klock = PTHREAD_MUTEX_INITIALIZER;
_Atomic uint64_t g_lat_poll_first;
uint64_t g_test_stick_until, g_test_buttons, g_test_buttons_until, g_watch_lo, g_watch_hi, g_stick_freeze_until;
int32_t g_test_lx, g_test_ly, g_stick_lx, g_stick_ly;
char g_window_shot_request[256];
static uint64_t frame = 1;
uint64_t renderer_present_count(void) { return frame; }
uint64_t plat_now_ns(void) { return frame * 16666667ull; }
uint32_t plat_thread_id(void) { return 1; }
bool menu_input_captured(void) { return false; }
bool menu_is_open(void) { return false; }
bool mirror_input(void) { return false; }
bool lat_main_read(void) { return false; }
void lat_step_read(void) {}
void perfmon_cycle_mode(void) {}
void input_note_rstick(int32_t ry) { (void)ry; }
uint64_t pets_menu_input(uint64_t b, int32_t st[4]) { (void)st; return b; }
uint64_t tracker_map_input(uint64_t b, int32_t st[4]) { (void)st; return b; }
int game_in_play(void) { return 0; }
int cheats_link_health(int *max) { (void)max; return -1; }
void watch_arm(void) {}
void warp_game_tick(Cpu *c) { (void)c; }
void give_item_tick(Cpu *c, uint64_t f) { (void)c, (void)f; }
void chamber_game_tick(Cpu *c, uint64_t f) { (void)c, (void)f; }
void digs_game_tick(Cpu *c, uint64_t f) { (void)c, (void)f; }
void pot_bush_game_tick(Cpu *c, uint64_t f) { (void)c, (void)f; }
void shell_spots_tick(Cpu *c, uint64_t f) { (void)c, (void)f; }
void qol_tick(void) {}
void run_timer_tick(void) {}
void pets_game_tick(Cpu *c) { (void)c; }
KThread *kernel_current_thread(void) { return NULL; }
bool kernel_thread_label(uint32_t tid, char *out, size_t n) { (void)tid, (void)out, (void)n; return false; }
KEvent *kernel_create_event_pair(uint32_t *w, uint32_t *r) { (void)w, (void)r; return NULL; }
void kernel_signal(KObject *o) { (void)o; }
void guest_call(Cpu *c, uint64_t f) { (void)c, (void)f; }
uint64_t guest_sym(const char *n) { (void)n; return 0; }
bool linkplay_in_room(void) { return false; }
void menu_notice(const char *t, int s) { (void)t, (void)s; }
const char *ui_tr(const char *en, const char *pt) { (void)pt; return en; }
int settings_on_steam_deck(void) { return 0; }

// ---- virtual controllers
static SDL_JoystickID attach(const char *name) {
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD, d.naxes = 6, d.nbuttons = 15, d.axis_mask = 0x3f, d.button_mask = 0x7fff, d.name = name;
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&d);
    assert(id);
    SDL_Joystick *j = SDL_OpenJoystick(id);  // (a real controller's triggers rest at 0, a virtual one's axes half way)
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);
    SDL_SetJoystickVirtualAxis(j, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    return id;
}
static void axis(SDL_JoystickID id, int a, int v) { assert(SDL_SetJoystickVirtualAxis(SDL_GetJoystickFromID(id), a, (Sint16)v)); }
static void button(SDL_JoystickID id, int b, bool on) { assert(SDL_SetJoystickVirtualButton(SDL_GetJoystickFromID(id), b, on)); }
static void game_events(void) { SDL_Event e; while (SDL_PollEvent(&e)) input_handle_event(&e); }
static bool fast(void) { ff_frame(); return ff_percent() == 200; }
static void start_screen_events(void) {  // (launcher_pad_event: opens what comes, lets REMOVED pass)
    SDL_Event e;
    while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_GAMEPAD_ADDED) SDL_OpenGamepad(e.gdevice.which);
}
static struct { int64_t n; uint64_t b; int32_t lx, ly, rx, ry; uint32_t at, pad; } st;
static void read_pad(void) {
    static Cpu c;
    static uint32_t id;
    frame++;
    c.x[0] = (uint64_t)(uintptr_t)&st, c.x[1] = (uint64_t)(uintptr_t)&id;
    fill_state(&c);
}
#define HELD(b_) (st.b >> (b_) & 1)
static void check_works(SDL_JoystickID id, const char *what) {  // sticks and a held button reach the game, and let go again
    printf("-- %s\n", what);
    axis(id, SDL_GAMEPAD_AXIS_LEFTX, 32767), axis(id, SDL_GAMEPAD_AXIS_RIGHTX, -32767), button(id, SDL_GAMEPAD_BUTTON_EAST, true);
    game_events();
    for (int i = 0; i < 5; i++) { read_pad(); assert(st.lx > 32000 && st.rx < -32000 && HELD(BTN_A)); }
    assert(input_active_pad() == id);
    axis(id, SDL_GAMEPAD_AXIS_LEFTX, 0), axis(id, SDL_GAMEPAD_AXIS_RIGHTX, 0), button(id, SDL_GAMEPAD_BUTTON_EAST, false);
    game_events();
    read_pad(), read_pad();
    assert(!st.lx && !st.rx && !HELD(BTN_A));
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    g_settings.stick_deadzone = 15;
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) { printf("SDL_Init: %s\n", SDL_GetError()); return 1; }
    SDL_JoystickID a = attach("A");
    start_screen_events();
    SDL_Event wake = {.type = SDL_EVENT_USER};
    input_handle_event(&wake);
    if (input_active_pad() != a) { puts("a real controller is connected: test skipped"); return 0; }
    check_works(a, "connected before the game");

    input_pads_reset();  // Quit to Start Screen; the controller sleeps and comes back there
    SDL_DetachVirtualJoystick(a);
    a = attach("A again");
    start_screen_events();
    assert(!input_active_pad());
    check_works(a, "came back while the start screen was up");

    axis(a, SDL_GAMEPAD_AXIS_LEFTX, 32767);
    game_events(), read_pad();
    assert(st.lx > 32000);
    SDL_DetachVirtualJoystick(a);
    game_events(), read_pad();
    assert(!st.lx && !input_active_pad());  // (nothing stays held)
    a = attach("A in game");
    check_works(a, "came back in game");

    SDL_JoystickID b = attach("B");
    game_events();
    assert(input_active_pad() == a);  // (coming is not enough)
    axis(b, SDL_GAMEPAD_AXIS_LEFTX, 6000);
    game_events(), read_pad();
    assert(input_active_pad() == a && !st.lx);  // (nor is a drifting stick)
    axis(b, SDL_GAMEPAD_AXIS_LEFTX, 0);
    check_works(b, "a second controller, used");
    check_works(a, "the first one again");

    puts("-- a held controller keeps the game; the other's presses don't get through as taps");
    button(a, SDL_GAMEPAD_BUTTON_SOUTH, true);
    game_events();
    button(b, SDL_GAMEPAD_BUTTON_EAST, true);
    game_events(), read_pad();
    assert(input_active_pad() == a && HELD(BTN_B) && !HELD(BTN_A));
    button(b, SDL_GAMEPAD_BUTTON_EAST, false);
    game_events(), read_pad();
    assert(HELD(BTN_B) && !HELD(BTN_A));
    button(a, SDL_GAMEPAD_BUTTON_SOUTH, false);
    game_events(), read_pad(), read_pad();
    assert(!HELD(BTN_B));

    SDL_DetachVirtualJoystick(a);
    game_events();
    assert(input_active_pad() == b);
    check_works(b, "the other one takes over when the game's goes");

    puts("-- a press between two reads still reaches the game");
    button(b, SDL_GAMEPAD_BUTTON_EAST, true), game_events();
    button(b, SDL_GAMEPAD_BUTTON_EAST, false), game_events();
    read_pad();
    assert(HELD(BTN_A));

    puts("-- 8BitDo Ultimate 2C (issue #223): in DInput mode R4 can be bound to fast forward; in Xbox mode it isn't sent");
    SDL_VirtualJoystickDesc d;
    SDL_INIT_INTERFACE(&d);
    d.type = SDL_JOYSTICK_TYPE_GAMEPAD, d.naxes = 6, d.axis_mask = 0x3f, d.vendor_id = 0x2dc8, d.product_id = 0x301c;
    d.button_mask = 0x7fff | 1u << SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1 | 1u << SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, d.nbuttons = 17;
    d.name = "8BitDo";
    SDL_JoystickID u = SDL_AttachVirtualJoystick(&d);
    assert(u && SDL_OpenJoystick(u));
    game_events();
    SDL_Gamepad *g = SDL_GetGamepadFromID(u);
    assert(g && SDL_GamepadHasButton(g, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1) && SDL_GamepadHasButton(g, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1));
    int r4 = 15;  // (R4 is the raw button SDL gave the right paddle: this one or the next)
    button(u, r4, true), SDL_UpdateJoysticks();
    if (!SDL_GetGamepadButton(g, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1)) button(u, r4, false), r4 = 16;
    else button(u, r4, false);
    game_events();
    bind_capture_begin(BIND_DEV_PAD, BIND_FF);
    button(u, r4, true);
    SDL_Event e;
    while (SDL_PollEvent(&e)) if (!bind_capture_event(&e)) input_handle_event(&e);
    assert(g_bind_ff[BIND_DEV_PAD] == SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1);
    button(u, r4, false), game_events();
    g_settings.ff_speed = 200;
    assert(!fast());
    button(u, r4, true), game_events();
    assert(input_active_pad() == u && fast());
    button(u, r4, false), game_events();
    assert(fast());  // (a controller switches it: the next press ends it)
    button(u, r4, true), game_events();
    button(u, r4, false), game_events();
    assert(!fast());
    assert(!input_pad_hides_extra(0x2dc8, 0x301c) && !input_pad_hides_extra(0x2dc8, 0x6012));
    assert(input_pad_hides_extra(0x2dc8, 0x310a) && input_pad_hides_extra(0x2dc8, 0x310b) && !input_pad_hides_extra(0x045e, 0x310a));
    puts("controllers that come, go and change: the game reads the one in use");
    return 0;
}
