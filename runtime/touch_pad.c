// On-screen controls (touch_pad.h). The buttons sit where a Switch's do. The left stick stays where it is drawn (a base
// that followed the thumb lost the player's reference: easing back from a run dropped to a walk); the right one (the
// camera: swipe and hold) floats: a finger anywhere on the right half, not on a button. Sizes are in thousandths of the screen's height (of its width / 1.6 where that is less: tablets), so a
// control is the same size on the glass whatever the resolution, times the "Size" setting. Each group hangs from the
// top, the middle or the bottom, and only its own spacing grows with the size: nothing is pushed off the screen.
#include "touch_pad.h"

#include <math.h>
#include <pthread.h>
#include <string.h>

enum { TOP, MIDDLE, BOTTOM };
typedef struct {
    int button, kind;
    int ax;      // x from: 0 the left edge, 1 the middle, 2 the right edge
    float x, r;  // (thousandths; leftwards from the right edge when negative)
    int ay;      // TOP: y from the top; BOTTOM: y from the bottom (negative); MIDDLE: a cluster at `mid` of the height,
    float y, mid;  // y from its centre
    const char *label;
} Spot;

static const Spot spots[] = {
    {TP_ZL, TOUCH_PILL, 0, 170, 68, TOP, 100, 0, "ZL"},       {TP_L, TOUCH_PILL, 0, 360, 68, TOP, 100, 0, "L"},
    {TP_ZR, TOUCH_PILL, 2, -170, 68, TOP, 100, 0, "ZR"},      {TP_R, TOUCH_PILL, 2, -360, 68, TOP, 100, 0, "R"},
    {TP_MINUS, TOUCH_ROUND, 1, -120, 44, TOP, 65, 0, "-"},    {TP_PLUS, TOUCH_ROUND, 1, 120, 44, TOP, 65, 0, "+"},
    {TP_MENU, TOUCH_ROUND, 1, 0, 40, TOP, 60, 0, ""},
    {TP_UP, TOUCH_ROUND, 0, 270, 50, MIDDLE, -90, 430, ""},   {TP_DOWN, TOUCH_ROUND, 0, 270, 50, MIDDLE, 90, 430, ""},
    {TP_LEFT, TOUCH_ROUND, 0, 180, 50, MIDDLE, 0, 430, ""},   {TP_RIGHT, TOUCH_ROUND, 0, 360, 50, MIDDLE, 0, 430, ""},
    {TP_X, TOUCH_ROUND, 2, -260, 68, MIDDLE, -120, 480, "X"}, {TP_B, TOUCH_ROUND, 2, -260, 68, MIDDLE, 120, 480, "B"},
    {TP_Y, TOUCH_ROUND, 2, -380, 68, MIDDLE, 0, 480, "Y"},    {TP_A, TOUCH_ROUND, 2, -140, 68, MIDDLE, 0, 480, "A"},
    {TP_LSTICK, TOUCH_ROUND, 0, 500, 50, BOTTOM, -130, 0, "L3"},
    {TP_RSTICK, TOUCH_ROUND, 2, -580, 50, BOTTOM, -130, 0, "R3"},  // (left of the game's minimap)
};
#define NSPOTS ((int)(sizeof spots / sizeof spots[0]))
#define STICK_R 130.0f     // full tilt
#define STICK_DEAD 0.12f   // (of full tilt: a resting finger wobbles)
#define HIT_SLACK 1.2f     // (a finger lands a little off what it aims at)
#define STICK_GRAB 2.5f    // (in stick radii: how far from the left stick a finger may land and still take it)
#define FINGERS 10

enum { F_FREE, F_BUTTON, F_LSTICK, F_RSTICK, F_IGNORED };
static struct { uint64_t id; int role, spot; float ox, oy, x, y; } fingers[FINGERS];
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;  // (fingers and layout: the UI thread writes, the overlay draws)
static int mode = TOUCH_OFF, size = 100;
static bool hidden;  // (TOUCH_AUTO, a controller in use)
static uint64_t held;        // __atomic: the game's threads read it
static int32_t axis[4];      // __atomic
static uint32_t generation;  // __atomic

static float unit(float w, float h) { return fminf(h, w / 1.6f) / 1000.0f * size / 100.0f; }
static void left_stick_at(float w, float h, float *x, float *y) { *x = 260 * unit(w, h), *y = h - 240 * unit(w, h); }
static void place(const Spot *s, float w, float h, float *x, float *y, float *r) {
    float u = unit(w, h);
    *x = (s->ax == 0 ? 0 : s->ax == 1 ? w / 2 : w) + s->x * u;
    *y = (s->ay == TOP ? 0 : s->ay == BOTTOM ? h : h * s->mid / 1000) + s->y * u;
    *r = s->r * u;
}
static int spot_at(float x, float y, float w, float h) {  // the control under (x, y), nearest by its own radius; -1
    int best = -1;
    float bd = HIT_SLACK * HIT_SLACK;
    for (int i = 0; i < NSPOTS; i++) {
        float cx, cy, r;
        place(&spots[i], w, h, &cx, &cy, &r);
        float d = ((x - cx) * (x - cx) + (y - cy) * (y - cy)) / (r * r);
        if (d <= bd) bd = d, best = i;
    }
    return best;
}

static void publish(float w, float h) {
    uint64_t b = 0;
    int32_t a[4] = {0, 0, 0, 0};
    for (int i = 0; i < FINGERS; i++) {
        int role = fingers[i].role;
        if (role == F_BUTTON && spots[fingers[i].spot].button != TP_MENU) b |= 1ull << spots[fingers[i].spot].button;
        if (role != F_LSTICK && role != F_RSTICK) continue;
        float r = STICK_R * unit(w, h), dx = (fingers[i].x - fingers[i].ox) / r, dy = (fingers[i].y - fingers[i].oy) / r;
        float m = sqrtf(dx * dx + dy * dy);
        if (m <= STICK_DEAD) continue;
        float out = (fminf(m, 1) - STICK_DEAD) / (1 - STICK_DEAD) / m;
        int k = role == F_LSTICK ? 0 : 2;
        a[k] = (int32_t)lroundf(dx * out * 32767);
        a[k + 1] = (int32_t)lroundf(-dy * out * 32767);
    }
    __atomic_store_n(&held, b, __ATOMIC_RELAXED);
    for (int i = 0; i < 4; i++) __atomic_store_n(&axis[i], a[i], __ATOMIC_RELAXED);
    __atomic_add_fetch(&generation, 1, __ATOMIC_RELAXED);
}

static void release_all(void) {
    memset(fingers, 0, sizeof fingers);
    publish(1600, 1000);
}
void touch_release_all(void) {
    pthread_mutex_lock(&lock);
    release_all();
    pthread_mutex_unlock(&lock);
}
void touch_config(int m, int s) {
    s = s < 70 ? 70 : s > 130 ? 130 : s;
    pthread_mutex_lock(&lock);
    if (m != mode || s != size) {
        mode = m, size = s;
        hidden = false;
        release_all();
    }
    pthread_mutex_unlock(&lock);
}
bool touch_visible(void) { return mode == TOUCH_ON || (mode == TOUCH_AUTO && !hidden); }
void touch_controller_used(void) {
    pthread_mutex_lock(&lock);
    if (mode == TOUCH_AUTO && !hidden) hidden = true, release_all();
    pthread_mutex_unlock(&lock);
}

static bool finger(uint64_t id, int phase, float x, float y, float w, float h) {
    if (mode == TOUCH_OFF || w <= 0 || h <= 0) return false;
    int f = -1;
    for (int i = 0; i < FINGERS; i++)
        if (fingers[i].role != F_FREE && fingers[i].id == id) { f = i; break; }
    if (phase == TOUCH_FINGER_DOWN) {
        if (f < 0)
            for (int i = 0; i < FINGERS; i++)
                if (fingers[i].role == F_FREE) { f = i; break; }
        if (f < 0) return false;
        fingers[f].id = id, fingers[f].ox = fingers[f].x = x, fingers[f].oy = fingers[f].y = y;
        if (!touch_visible()) {  // (the first touch after a controller only brings them back: nothing was aimed at)
            hidden = false;
            fingers[f].role = F_IGNORED;
        } else {
            int s = spot_at(x, y, w, h);
            if (s >= 0) fingers[f].role = F_BUTTON, fingers[f].spot = s;
            else {
                int role = x < w / 2 ? F_LSTICK : F_RSTICK;
                for (int i = 0; i < FINGERS; i++)
                    if (i != f && fingers[i].role == role) role = F_IGNORED;  // (that stick has its finger)
                if (role == F_LSTICK) {
                    float cx, cy;
                    left_stick_at(w, h, &cx, &cy);
                    if (hypotf(x - cx, y - cy) > STICK_GRAB * STICK_R * unit(w, h)) role = F_IGNORED;
                    else fingers[f].ox = cx, fingers[f].oy = cy;  // (deflected at once, as far as it landed off centre)
                }
                fingers[f].role = role;
            }
        }
    } else {
        if (f < 0) return false;  // (it went down while the menu had the screen)
        fingers[f].x = x, fingers[f].y = y;
        if (fingers[f].role == F_BUTTON && phase == TOUCH_FINGER_MOVE && spots[fingers[f].spot].button != TP_MENU) {
            // (a thumb rolls from one button to the next; off all of them it keeps the one it has)
            int s = spot_at(x, y, w, h);
            if (s >= 0 && spots[s].button != TP_MENU) fingers[f].spot = s;
        } else if (fingers[f].role == F_RSTICK) {
            float dx = x - fingers[f].ox, dy = y - fingers[f].oy, m = sqrtf(dx * dx + dy * dy), r = STICK_R * unit(w, h);
            if (m > r) fingers[f].ox += dx * (m - r) / m, fingers[f].oy += dy * (m - r) / m;  // (the camera's base follows: turning back is immediate)
        }
    }
    bool menu = false;
    if (phase == TOUCH_FINGER_UP) {
        // (the menu on release, still on its button: a finger that brushes it while playing moves off first)
        if (fingers[f].role == F_BUTTON && spots[fingers[f].spot].button == TP_MENU)
            menu = spot_at(x, y, w, h) == fingers[f].spot;
        fingers[f].role = F_FREE;
    }
    publish(w, h);
    return menu;
}
bool touch_finger(uint64_t id, int phase, float x, float y, float w, float h) {
    pthread_mutex_lock(&lock);
    bool menu = finger(id, phase, x, y, w, h);
    pthread_mutex_unlock(&lock);
    return menu;
}

uint64_t touch_held(void) { return __atomic_load_n(&held, __ATOMIC_RELAXED); }
void touch_sticks(int32_t *lx, int32_t *ly, int32_t *rx, int32_t *ry) {
    *lx = __atomic_load_n(&axis[0], __ATOMIC_RELAXED);
    *ly = __atomic_load_n(&axis[1], __ATOMIC_RELAXED);
    *rx = __atomic_load_n(&axis[2], __ATOMIC_RELAXED);
    *ry = __atomic_load_n(&axis[3], __ATOMIC_RELAXED);
}
uint32_t touch_generation(void) { return __atomic_load_n(&generation, __ATOMIC_RELAXED); }

static int layout(float w, float h, TouchControl *out, int max) {
    if (!touch_visible()) return 0;
    int n = 0;
    float u = unit(w, h);
    uint64_t b = touch_held();
    for (int k = 0; k < 2 && n < max; k++) {  // the sticks: the left one in its place, the right one where the finger is
        int role = k ? F_RSTICK : F_LSTICK, f = -1;
        for (int i = 0; i < FINGERS; i++)
            if (fingers[i].role == role) f = i;
        if (f < 0 && k) continue;  // (the camera's: the whole right half, nothing drawn until it is touched)
        float rx, ry;
        left_stick_at(w, h, &rx, &ry);
        TouchControl c = {TOUCH_STICK, k ? TP_RSTICK : TP_LSTICK, rx, ry, STICK_R * u, rx, ry, f >= 0, ""};
        if (f >= 0) {
            c.x = fingers[f].ox, c.y = fingers[f].oy, c.kx = fingers[f].x, c.ky = fingers[f].y;
            float m = hypotf(c.kx - c.x, c.ky - c.y);
            if (m > c.r) c.kx = c.x + (c.kx - c.x) * c.r / m, c.ky = c.y + (c.ky - c.y) * c.r / m;  // (the knob stays in the ring)
        }
        out[n++] = c;
    }
    for (int i = 0; i < NSPOTS && n < max; i++) {
        TouchControl c = {spots[i].kind, spots[i].button, 0, 0, 0, 0, 0, false, spots[i].label};
        place(&spots[i], w, h, &c.x, &c.y, &c.r);
        c.down = spots[i].button != TP_MENU && (b >> spots[i].button & 1);
        out[n++] = c;
    }
    return n;
}
int touch_layout(float w, float h, TouchControl *out, int max) {
    pthread_mutex_lock(&lock);
    int n = layout(w, h, out, max);
    pthread_mutex_unlock(&lock);
    return n;
}
