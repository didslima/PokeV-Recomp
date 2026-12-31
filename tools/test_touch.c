// The on-screen controls' logic (runtime/touch_pad.c): tools/test_touch.py builds and runs this.
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "touch_pad.h"

static int failed;
#define CHECK(c) do { if (!(c)) failed++, printf("FAIL line %d: %s\n", __LINE__, #c); } while (0)
#define W 2992.0f
#define H 1344.0f

static TouchControl find(int button, int kind, float w, float h) {
    TouchControl c[32];
    int n = touch_layout(w, h, c, 32);
    for (int i = 0; i < n; i++)
        if (c[i].button == button && (c[i].kind == TOUCH_STICK) == (kind == TOUCH_STICK)) return c[i];
    printf("FAIL: no control %d\n", button);
    failed++;
    return c[0];
}
static bool down(uint64_t id, float x, float y) { return touch_finger(id, TOUCH_FINGER_DOWN, x, y, W, H); }
static bool move(uint64_t id, float x, float y) { return touch_finger(id, TOUCH_FINGER_MOVE, x, y, W, H); }
static bool up(uint64_t id, float x, float y) { return touch_finger(id, TOUCH_FINGER_UP, x, y, W, H); }
#define BIT(b) (1ull << (b))

int main(void) {
    int32_t lx, ly, rx, ry;
    touch_config(TOUCH_AUTO, 100);
    CHECK(touch_visible());
    TouchControl a = find(TP_A, TOUCH_ROUND, W, H), b = find(TP_B, TOUCH_ROUND, W, H), zl = find(TP_ZL, TOUCH_PILL, W, H);

    down(1, a.x, a.y);
    CHECK(touch_held() == BIT(TP_A));
    down(2, zl.x, zl.y);  // two fingers, two buttons
    CHECK(touch_held() == (BIT(TP_A) | BIT(TP_ZL)));
    move(1, b.x, b.y);  // the thumb rolls from A to B
    CHECK(touch_held() == (BIT(TP_B) | BIT(TP_ZL)));
    move(1, b.x, b.y + 400);  // off every button: keeps B
    CHECK(touch_held() == (BIT(TP_B) | BIT(TP_ZL)));
    up(1, b.x, b.y);
    up(2, zl.x, zl.y);
    CHECK(touch_held() == 0);

    // left stick: fixed where it is drawn, y up, full tilt at its radius and anywhere past it
    TouchControl s0 = find(TP_LSTICK, TOUCH_STICK, W, H);
    const float sx = s0.x, sy = s0.y, sr = s0.r;
    down(3, sx, sy);
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(!lx && !ly && !rx && !ry);
    move(3, sx + 5, sy);  // a wobble
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(!lx && !ly);
    move(3, sx, sy - sr);
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(!lx && ly > 32600 && !rx && !ry);
    move(3, sx, sy - 3 * sr);
    TouchControl s1 = find(TP_LSTICK, TOUCH_STICK, W, H);
    CHECK(s1.x == sx && s1.y == sy && fabsf(s1.ky - (sy - sr)) < 1);  // the base stays, the knob stops at the ring
    move(3, sx, sy - 1.1f * sr);  // easing back: still a run
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(ly > 32600);
    up(3, sx, sy);
    down(3, sx, sy + sr);  // landing off centre tilts at once
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(ly < -32600);
    down(10, sx + 4 * sr, sy - 3 * sr);  // far from the stick: nothing
    move(10, sx + 4 * sr, sy - 5 * sr);
    up(10, sx, sy);
    // the camera at the same time, and a button, all held together
    down(4, 2000, 700);
    move(4, 2000 + 87, 700);
    down(5, a.x, a.y);
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(ly < -32600 && rx > 10000 && rx < 22000 && !ry && touch_held() == BIT(TP_A));
    down(6, 650, 800);  // a second finger on the left: the stick stays the first's
    move(6, 900, 800);
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(!lx);
    touch_release_all();
    touch_sticks(&lx, &ly, &rx, &ry);
    CHECK(!lx && !ly && !rx && !ry && !touch_held());
    move(3, 100, 100);  // a finger from before the release: nothing
    up(3, 100, 100);
    CHECK(!touch_held());

    // the menu button: on release, and only if the finger is still on it
    TouchControl m = find(TP_MENU, TOUCH_ROUND, W, H);
    CHECK(!down(7, m.x, m.y));
    CHECK(!touch_held());
    CHECK(up(7, m.x, m.y));
    down(7, m.x, m.y);
    move(7, m.x + 300, m.y);
    CHECK(!up(7, m.x + 300, m.y));

    // a controller in use hides them; the next touch only brings them back
    touch_controller_used();
    CHECK(!touch_visible());
    down(8, a.x, a.y);
    CHECK(touch_visible() && !touch_held());
    up(8, a.x, a.y);
    down(8, a.x, a.y);
    CHECK(touch_held() == BIT(TP_A));
    touch_config(TOUCH_ON, 100);
    CHECK(!touch_held());
    touch_controller_used();
    CHECK(touch_visible());
    touch_config(TOUCH_OFF, 100);
    CHECK(!touch_visible());
    down(9, a.x, a.y);
    CHECK(!touch_held());

    // every control on the screen and none covering another's centre, at phone and tablet shapes and at each size
    static const float screens[][2] = {{2992, 1344}, {2400, 1080}, {1920, 1080}, {2560, 1600}, {2048, 1536}};
    for (unsigned s = 0; s < sizeof screens / sizeof screens[0]; s++)
        for (int size = 70; size <= 130; size += 10) {
            float w = screens[s][0], h = screens[s][1];
            touch_config(TOUCH_ON, size);
            TouchControl c[32];
            int n = touch_layout(w, h, c, 32);
            CHECK(n == 18);  // 17 buttons, the menu's among them, and the resting left stick
            for (int i = 0; i < n; i++) {
                if (c[i].kind == TOUCH_STICK) continue;
                CHECK(c[i].x - c[i].r >= 0 && c[i].x + c[i].r <= w && c[i].y - c[i].r >= 0 && c[i].y + c[i].r <= h);
                for (int j = i + 1; j < n; j++) {
                    if (c[j].kind == TOUCH_STICK) continue;
                    float d = hypotf(c[i].x - c[j].x, c[i].y - c[j].y);
                    if (d < c[i].r + c[j].r) printf("overlap %d/%d at %gx%g size %d\n", c[i].button, c[j].button, w, h, size), failed++;
                }
            }
        }
    printf(failed ? "%d failed\n" : "touch controls: ok\n", failed);
    return failed != 0;
}
