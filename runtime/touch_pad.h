// On-screen controls for a touch screen: which fingers hold which Switch buttons and sticks, and where each control is
// drawn (runtime/ui/menu.mm draws them, runtime/hle/input.c gives them to the game). No SDL here: tools/test_touch.py
// builds it alone. Fingers and layout: the UI thread; buttons and sticks: read by the game's threads.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// (bit numbers of the game's buttons, the same as runtime/input_bind.h's; input.c asserts it)
enum { TP_A, TP_B, TP_X, TP_Y, TP_LSTICK, TP_RSTICK, TP_L, TP_R, TP_ZL, TP_ZR, TP_PLUS, TP_MINUS,
       TP_LEFT, TP_UP, TP_RIGHT, TP_DOWN, TP_MENU = 16 };  // (TP_MENU: the settings menu's button, not the game's)

enum { TOUCH_AUTO, TOUCH_ON, TOUCH_OFF };  // (the "Touch controls" setting)
enum { TOUCH_FINGER_DOWN, TOUCH_FINGER_MOVE, TOUCH_FINGER_UP };
enum { TOUCH_ROUND, TOUCH_PILL, TOUCH_STICK };

typedef struct {
    int kind, button;       // TOUCH_*; TP_* (a stick: TP_LSTICK / TP_RSTICK)
    float x, y, r;          // centre and radius, pixels
    float kx, ky;           // a stick's knob
    bool down;              // held now
    const char *label;
} TouchControl;

void touch_config(int mode, int size_percent);  // (either may change at any time: what is held is released)
bool touch_visible(void);
// One finger, in pixels of a w x h screen. True: the menu button was tapped.
bool touch_finger(uint64_t id, int phase, float x, float y, float w, float h);
void touch_release_all(void);
void touch_controller_used(void);  // (a real controller in use: TOUCH_AUTO hides the controls until the next touch)
uint64_t touch_held(void);         // the game's buttons held
void touch_sticks(int32_t *lx, int32_t *ly, int32_t *rx, int32_t *ry);  // -32767..32767, y up
uint32_t touch_generation(void);   // changes whenever the drawing would (the overlay's cache)
int touch_layout(float w, float h, TouchControl *out, int max);

#ifdef __cplusplus
}
#endif
