// Control remapping: tables runtime/hle/input.c reads on every input event (so a change applies at once), the
// capture used by the "click a binding, then press" UI, and their larecomp.ini lines. See runtime/input_bind.h.
#include <SDL3/SDL.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "../hle.h"
#include "../input_bind.h"
#include "../settings.h"

_Static_assert(PADB_LTRIGGER == SDL_GAMEPAD_BUTTON_COUNT, "trigger pseudo-buttons follow SDL's buttons");

// Defaults: Nintendo layout by position (east = A, south = B, north = X, west = Y), triggers = ZL / ZR;
// keyboard WASD left stick, arrows d-pad, K/J/L/I = A/B/X/Y, Q/E = L/R, 1/3 = ZL/ZR, Enter / Backspace = Plus /
// Minus, F / numpad 0 = stick clicks, numpad 8/5/4/6 right stick.
#define DEF_PAD { \
    SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST, \
    SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, \
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, PADB_LTRIGGER, PADB_RTRIGGER, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_BACK, \
    SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN}
#define DEF_KEY { \
    SDL_SCANCODE_K, SDL_SCANCODE_J, SDL_SCANCODE_L, SDL_SCANCODE_I, SDL_SCANCODE_F, SDL_SCANCODE_KP_0, \
    SDL_SCANCODE_Q, SDL_SCANCODE_E, SDL_SCANCODE_1, SDL_SCANCODE_3, SDL_SCANCODE_RETURN, SDL_SCANCODE_BACKSPACE, \
    SDL_SCANCODE_LEFT, SDL_SCANCODE_UP, SDL_SCANCODE_RIGHT, SDL_SCANCODE_DOWN, \
    SDL_SCANCODE_W, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_D, SDL_SCANCODE_KP_8, SDL_SCANCODE_KP_5, \
    SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_6}
static const int16_t k_def_pad[BIND_PAD_COUNT] = DEF_PAD, k_def_key[BIND_KEY_COUNT] = DEF_KEY;
int16_t g_bind_pad[BIND_PAD_COUNT] = DEF_PAD, g_bind_key[BIND_KEY_COUNT] = DEF_KEY;
static const int16_t k_def_ff[2] = {BIND_FF_STICKS, SDL_SCANCODE_TAB};
int16_t g_bind_ff[2] = {BIND_FF_STICKS, SDL_SCANCODE_TAB};
int bind_host(int dev, int slot) { return slot == BIND_FF ? g_bind_ff[dev] : dev == BIND_DEV_PAD ? g_bind_pad[slot] : g_bind_key[slot]; }
// mouse: left ZR (the game throws the ball), right ZL (aims / locks on)
#define DEF_MOUSE {BIND_ZR, BIND_ZL, -1, -1, -1}
static const int16_t k_def_mouse[MOUSEB_COUNT] = DEF_MOUSE;
int16_t g_bind_mouse[MOUSEB_COUNT] = DEF_MOUSE;
static const char *const k_mouse_ini[MOUSEB_COUNT] = {"left", "right", "middle", "x1", "x2"};
static const char *const k_mouse_names[MOUSEB_COUNT] = {"Left button", "Right button", "Middle button", "Back side button", "Forward side button"};

const char *bind_mouse_name(int mb) { return mb >= 0 && mb < MOUSEB_COUNT ? k_mouse_names[mb] : "?"; }
int bind_mouse_from_sdl(int b) {
    switch (b) {
    case SDL_BUTTON_LEFT: return MOUSEB_LEFT;
    case SDL_BUTTON_RIGHT: return MOUSEB_RIGHT;
    case SDL_BUTTON_MIDDLE: return MOUSEB_MIDDLE;
    case SDL_BUTTON_X1: return MOUSEB_X1;
    case SDL_BUTTON_X2: return MOUSEB_X2;
    default: return -1;
    }
}
void bind_mouse_reset(void) { memcpy(g_bind_mouse, k_def_mouse, sizeof g_bind_mouse); }
int bind_mouse_default(int mb) { return mb >= 0 && mb < MOUSEB_COUNT ? k_def_mouse[mb] : -1; }
bool bind_mouse_is_default(void) { return !memcmp(g_bind_mouse, k_def_mouse, sizeof g_bind_mouse); }

static const char *const k_ini[BIND_KEY_COUNT] = {
    "a", "b", "x", "y", "lstick", "rstick", "l", "r", "zl", "zr", "plus", "minus", "left", "up", "right", "down",
    "ls_up", "ls_down", "ls_left", "ls_right", "rs_up", "rs_down", "rs_left", "rs_right",
};
static const char *const k_names[BIND_KEY_COUNT] = {
    "A", "B", "X", "Y", "Left stick press", "Right stick press", "L", "R", "ZL", "ZR", "Plus", "Minus",
    "D-pad Left", "D-pad Up", "D-pad Right", "D-pad Down", "Left stick Up", "Left stick Down", "Left stick Left",
    "Left stick Right", "Right stick Up", "Right stick Down", "Right stick Left", "Right stick Right",
};
// controller buttons by position (larecomp.ini)
static const char *const k_pad_ini[PADB_HOST_COUNT] = {
    "south", "east", "west", "north", "back", "guide", "start", "lstick", "rstick", "lshoulder", "rshoulder",
    "dpad_up", "dpad_down", "dpad_left", "dpad_right", "misc1", "rpaddle1", "lpaddle1", "rpaddle2", "lpaddle2",
    "touchpad", "misc2", "misc3", "misc4", "misc5", "misc6", "ltrigger", "rtrigger",
};

int bind_slot_from_name(const char *name) {
    for (int i = 0; i < BIND_KEY_COUNT; i++) if (!strcmp(name, k_ini[i])) return i;
    return !strcmp(name, "ff") ? BIND_FF : -1;
}
int bind_pad_from_name(const char *name) {
    for (int i = 0; i < PADB_HOST_COUNT; i++) if (!strcmp(name, k_pad_ini[i])) return i;
    return -1;
}

const char *bind_input_name(int slot) { return slot == BIND_FF ? "Fast forward" : slot >= 0 && slot < BIND_KEY_COUNT ? k_names[slot] : "?"; }

// fam: 0 Nintendo, 1 Xbox (and pads SDL labels like one), 2 PlayStation
const char *bind_pad_label(int host, int fam) {
    static const char *const nin[PADB_HOST_COUNT] = {
        "B", "A", "Y", "X", "Minus", "Home", "Plus", "Left stick press", "Right stick press", "L", "R",
        "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Capture", "Right paddle 1", "Left paddle 1",
        "Right paddle 2", "Left paddle 2", "Touchpad", "Misc 2", "Misc 3", "Misc 4", "Misc 5", "Misc 6", "ZL", "ZR",
    };
    static const char *const xb[PADB_HOST_COUNT] = {
        "A", "B", "X", "Y", "View", "Xbox", "Menu", "LS (press)", "RS (press)", "LB", "RB",
        "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Share", "Paddle P1", "Paddle P3",
        "Paddle P2", "Paddle P4", "Touchpad", "Misc 2", "Misc 3", "Misc 4", "Misc 5", "Misc 6", "LT", "RT",
    };
    static const char *const ps[PADB_HOST_COUNT] = {
        "Cross", "Circle", "Square", "Triangle", "Create", "PS", "Options", "L3", "R3", "L1", "R1",
        "D-pad Up", "D-pad Down", "D-pad Left", "D-pad Right", "Mute", "Right back button", "Left back button",
        "Right Fn", "Left Fn", "Touchpad", "Misc 2", "Misc 3", "Misc 4", "Misc 5", "Misc 6", "L2", "R2",
    };
    if (host == BIND_FF_STICKS) return fam == 1 ? "LS + RS (press)" : fam == 2 ? "L3 + R3" : "Both sticks press";
    if (host < 0 || host >= PADB_HOST_COUNT) return "(none)";
    return fam == 1 ? xb[host] : fam == 2 ? ps[host] : nin[host];
}

const char *bind_key_label(int sc) {
    if (sc <= 0 || sc >= SDL_SCANCODE_COUNT) return "(none)";
    const char *n = SDL_GetScancodeName((SDL_Scancode)sc);
    return n && *n ? n : "(unnamed key)";
}

int bind_label_family(void) {
    extern int input_pad_family(void);  // runtime/hle/input.c (the game's open pad, or LARECOMP_PAD_TYPE)
    int f = input_pad_family();
    if (f) return f;
    int n = 0, t = 0;  // start screen: input.c hasn't opened a pad yet
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    if (ids && n > 0) t = SDL_GetGamepadTypeForID(ids[0]);
    bool any = ids && n > 0;
    SDL_free(ids);
    return any ? input_family_of_type(t) : 0;
}

// What "Auto" button icons stand for right now (PROMPTS_*, never AUTO), by the same rule runtime/hle/pl.c
// pl_prompt_set uses at boot: a Steam Deck (unless a PlayStation pad is on it) its own; no controller the keyboard's;
// else the controller's family. (The menus' "Auto (...)" names this.)
int bind_prompts_auto(void) {
    extern int settings_on_steam_deck(void);  // runtime/settings.c
    bool pad = SDL_HasGamepad();
    int fam = pad ? bind_label_family() : 0;
    if (settings_on_steam_deck() && fam != 2) return PROMPTS_STEAMDECK;
    if (!pad) return PROMPTS_KEYBOARD;
    return fam == 1 ? PROMPTS_XBOX : fam == 2 ? PROMPTS_PLAYSTATION : PROMPTS_NINTENDO;
}

static void result(int kind, int dev, int slot, int other);

void bind_reset(int dev) {
    if (dev == BIND_DEV_PAD) memcpy(g_bind_pad, k_def_pad, sizeof g_bind_pad);
    else memcpy(g_bind_key, k_def_key, sizeof g_bind_key);
    g_bind_ff[dev] = k_def_ff[dev];
    LOG("[input] %s bindings reset to the defaults\n", dev == BIND_DEV_PAD ? "controller" : "keyboard");
    result(5, dev, -1, -1);
}

bool bind_is_default(int dev) {
    if (g_bind_ff[dev] != k_def_ff[dev]) return false;
    return dev == BIND_DEV_PAD ? !memcmp(g_bind_pad, k_def_pad, sizeof g_bind_pad) : !memcmp(g_bind_key, k_def_key, sizeof g_bind_key);
}

bool bind_is_default_slot(int dev, int slot) {
    if (slot == BIND_FF) return g_bind_ff[dev] == k_def_ff[dev];
    return dev == BIND_DEV_PAD ? g_bind_pad[slot] == k_def_pad[slot] : g_bind_key[slot] == k_def_key[slot];
}

int bind_prompt_host(int slot) { return slot >= 0 && slot < BIND_PAD_COUNT ? g_bind_pad[slot] : -1; }
int bind_pad_default(int slot) { return slot >= 0 && slot < BIND_PAD_COUNT ? k_def_pad[slot] : -1; }

// ------------------------------------------------------------------ capture
static _Atomic int cap_dev = -1, cap_slot = -1;
static _Atomic uint64_t cap_deadline;
static _Atomic int res_kind, res_dev, res_slot, res_other, res_serial;

static void result(int kind, int dev, int slot, int other) {
    res_kind = kind, res_dev = dev, res_slot = slot, res_other = other;
    res_serial++;
}

void bind_capture_begin(int dev, int slot) {
    if (slot != BIND_FF && (slot < 0 || slot >= (dev == BIND_DEV_PAD ? BIND_PAD_COUNT : BIND_KEY_COUNT))) return;
    cap_deadline = SDL_GetTicks() + BIND_CAPTURE_MS;
    cap_slot = slot;
    cap_dev = dev;
}

void bind_capture_cancel(void) {
    if (cap_dev < 0) return;
    result(3, cap_dev, cap_slot, -1);
    cap_dev = -1;
}

bool bind_capture_active(int *dev, int *slot, int *ms_left) {
    int d = cap_dev;
    if (d >= 0 && SDL_GetTicks() >= cap_deadline) { result(4, d, cap_slot, -1); cap_dev = d = -1; }
    if (dev) *dev = d;
    if (slot) *slot = d >= 0 ? cap_slot : -1;
    if (ms_left) *ms_left = d >= 0 ? (int)(cap_deadline - SDL_GetTicks()) : 0;
    return d >= 0;
}

int bind_last_result(int *dev, int *slot, int *other, int *serial) {
    if (dev) *dev = res_dev;
    if (slot) *slot = res_slot;
    if (other) *other = res_other;
    if (serial) *serial = res_serial;
    return res_kind;
}

// Bind `host` to `slot`; an input already on `host` takes the slot's old binding (swap).
static void assign(int dev, int slot, int host) {
    if (slot == BIND_FF) {  // (no swap: input_bind.h; its own button again: none)
        g_bind_ff[dev] = (int16_t)(host == g_bind_ff[dev] ? dev == BIND_DEV_PAD ? -1 : 0 : host);
        LOG("[input] %s fast forward -> %s\n", dev == BIND_DEV_PAD ? "controller" : "keyboard",
            dev == BIND_DEV_KEY ? bind_key_label(g_bind_ff[dev]) : g_bind_ff[dev] < 0 ? "(none)" : k_pad_ini[g_bind_ff[dev]]);
        result(1, dev, slot, -1);
        return;
    }
    int16_t *t = dev == BIND_DEV_PAD ? g_bind_pad : g_bind_key;
    int n = dev == BIND_DEV_PAD ? BIND_PAD_COUNT : BIND_KEY_COUNT, other = -1;
    for (int i = 0; i < n; i++)
        if (i != slot && t[i] == host) { other = i; t[i] = t[slot]; }
    t[slot] = (int16_t)host;
    LOG("[input] %s %s -> %s%s%s%s\n", dev == BIND_DEV_PAD ? "controller" : "keyboard", k_names[slot],
        dev == BIND_DEV_PAD ? k_pad_ini[host] : bind_key_label(host), other >= 0 ? " (swapped with " : "",
        other >= 0 ? k_names[other] : "", other >= 0 ? ")" : "");
    if (other >= 0) LOG("[input]   %s -> %s\n", k_names[other], dev == BIND_DEV_PAD ? k_pad_ini[t[other]] : bind_key_label(t[other]));
    result(other >= 0 ? 2 : 1, dev, slot, other);
}

// (all four together: with A / B changed and X / Y not, or the other way round, a controller is half swapped)
static const int16_t k_face[2][4] = {  // A, B, X, Y
    [FACE_SWITCH] = {SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST},
    [FACE_XBOX] = {SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH},
};
_Static_assert(BIND_A == 0 && BIND_Y == 3, "k_face follows the bindings");
int bind_face_layout(void) {
    for (int l = 0; l < 2; l++) if (!memcmp(g_bind_pad, k_face[l], sizeof k_face[l])) return l;
    return FACE_CUSTOM;
}
void bind_face_layout_set(int layout) {
    if (layout != FACE_SWITCH && layout != FACE_XBOX) return;
    for (int i = BIND_A; i <= BIND_Y; i++)
        if (g_bind_pad[i] != k_face[layout][i]) assign(BIND_DEV_PAD, i, k_face[layout][i]);
}

bool bind_capture_event(const SDL_Event *e) {
    int dev = cap_dev;
    if (dev < 0) return false;
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (e->key.repeat) return true;
        if (e->key.scancode == SDL_SCANCODE_ESCAPE) { bind_capture_cancel(); return true; }
        // F1 (menu), F9 (frame dump), F10 (performance overlay), F11 (fullscreen), F12 (screenshot) stay the overlay's; a controller capture ignores keys
        if (dev != BIND_DEV_KEY || e->key.scancode == SDL_SCANCODE_F1 || e->key.scancode == SDL_SCANCODE_F9 ||
            e->key.scancode == SDL_SCANCODE_F10 || e->key.scancode == SDL_SCANCODE_F11 || e->key.scancode == SDL_SCANCODE_F12 ||
            e->key.scancode >= SDL_SCANCODE_COUNT) return true;
        cap_dev = -1;
        assign(dev, cap_slot, e->key.scancode);
        return true;
    case SDL_EVENT_KEY_UP: case SDL_EVENT_TEXT_INPUT:
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        // Home / Guide opens the menu; a keyboard capture ignores the controller (it times out, or Esc)
        if (dev != BIND_DEV_PAD || e->gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE || e->gbutton.button >= SDL_GAMEPAD_BUTTON_COUNT) return true;
        cap_dev = -1;
        assign(dev, cap_slot, e->gbutton.button);
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        return true;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (dev == BIND_DEV_PAD && e->gaxis.value > 16000 &&
            (e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || e->gaxis.axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)) {
            cap_dev = -1;
            assign(dev, cap_slot, e->gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? PADB_LTRIGGER : PADB_RTRIGGER);
        }
        return true;  // (sticks: no menu movement while waiting)
    default:
        return false;
    }
}

// ------------------------------------------------------------------ larecomp.ini
bool bind_settings_load(const char *key, const char *val) {
    if (!strncmp(key, "bind_mouse_", 11)) {  // bind_mouse_left = zr / none
        for (int m = 0; m < MOUSEB_COUNT; m++)
            if (!strcmp(key + 11, k_mouse_ini[m])) g_bind_mouse[m] = (int16_t)(strcmp(val, "none") ? bind_slot_from_name(val) : -1);
        for (int m = 0; m < MOUSEB_COUNT; m++)
            if (g_bind_mouse[m] >= BIND_PAD_COUNT) g_bind_mouse[m] = -1;  // (buttons only: not a stick direction)
        return true;
    }
    bool pad = !strncmp(key, "bind_pad_", 9), kb = !strncmp(key, "bind_key_", 9);
    if (!pad && !kb) return false;
    if (!strcmp(key + 9, "ff")) {
        int sc = kb && strcmp(val, "none") ? SDL_GetScancodeFromName(val) : 0;
        if (pad) g_bind_ff[BIND_DEV_PAD] = (int16_t)(!strcmp(val, "sticks") ? BIND_FF_STICKS : bind_pad_from_name(val));  // ("none": -1)
        else if (sc || !strcmp(val, "none")) g_bind_ff[BIND_DEV_KEY] = (int16_t)sc;
        return true;
    }
    for (int i = 0; i < (pad ? BIND_PAD_COUNT : BIND_KEY_COUNT); i++) {
        if (strcmp(key + 9, k_ini[i])) continue;
        if (pad) {
            for (int h = 0; h < PADB_HOST_COUNT; h++)
                if (!strcmp(val, k_pad_ini[h])) g_bind_pad[i] = (int16_t)h;
        } else {
            SDL_Scancode sc = strcmp(val, "none") ? SDL_GetScancodeFromName(val) : SDL_SCANCODE_UNKNOWN;
            if (sc != SDL_SCANCODE_UNKNOWN || !strcmp(val, "none")) g_bind_key[i] = (int16_t)sc;
            // (a file from before fast forward whose player put a game input on its default key: theirs stays alone
            // there. A file with a bind_key_ff line has it after these.)
            if (sc != SDL_SCANCODE_UNKNOWN && sc == (SDL_Scancode)g_bind_ff[BIND_DEV_KEY]) g_bind_ff[BIND_DEV_KEY] = 0;
        }
    }
    return true;
}

void bind_settings_save(FILE *f) {
    for (int i = 0; i < BIND_PAD_COUNT; i++)
        if (g_bind_pad[i] != k_def_pad[i] && g_bind_pad[i] >= 0 && g_bind_pad[i] < PADB_HOST_COUNT)
            fprintf(f, "bind_pad_%s = %s\n", k_ini[i], k_pad_ini[g_bind_pad[i]]);
    for (int i = 0; i < BIND_KEY_COUNT; i++)
        if (g_bind_key[i] != k_def_key[i])
            fprintf(f, "bind_key_%s = %s\n", k_ini[i], g_bind_key[i] ? SDL_GetScancodeName((SDL_Scancode)g_bind_key[i]) : "none");
    int fp = g_bind_ff[BIND_DEV_PAD];
    fprintf(f, "bind_pad_ff = %s\n", fp == BIND_FF_STICKS ? "sticks" : fp >= 0 && fp < PADB_HOST_COUNT ? k_pad_ini[fp] : "none");
    fprintf(f, "bind_key_ff = %s\n", g_bind_ff[BIND_DEV_KEY] ? SDL_GetScancodeName((SDL_Scancode)g_bind_ff[BIND_DEV_KEY]) : "none");
    for (int m = 0; m < MOUSEB_COUNT; m++)
        if (g_bind_mouse[m] != k_def_mouse[m])
            fprintf(f, "bind_mouse_%s = %s\n", k_mouse_ini[m], g_bind_mouse[m] >= 0 ? k_ini[g_bind_mouse[m]] : "none");
}
