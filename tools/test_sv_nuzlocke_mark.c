// runtime/hle/sv_nuzlocke_mark.c over made-up views of the game's scripts (test_sv_nuzlocke_mark.py): when the mark is on the
// screen, that looking changes nothing, and where it goes.
#include "../runtime/hle/sv_nuzlocke_mark.c"
#include <assert.h>
#include <stdio.h>
#include <string.h>

Settings g_settings;
static uint64_t now_ns = 1000000000ull;
uint64_t plat_now_ns(void) { return now_ns; }
static bool run_on;
bool rt_sv_nuzlocke_active(void) { return run_on; }

typedef struct { uint64_t v; uint8_t tag, pad[7]; } Value;
typedef struct { uint8_t head[12]; uint32_t alimit; Value *array; uint8_t rest[32]; } Tab;
_Static_assert(sizeof(Value) == 16 && offsetof(Tab, array) == 0x10, "as Lua 5.4 has them");
static struct { Value fv[20], bv[2][37], uv[2][13]; Tab field, battle[2], ui[2]; Value lv[31], pv[39]; Tab load, party; } g;
static bool title;
uint64_t rt_sv_view(uint64_t globals, const char *cls, int nth) {
    assert(globals == 7);
    if (title) return 0;
    if (!strcmp(cls, FIELD_VIEW)) return nth ? 0 : (uint64_t)(uintptr_t)&g.field;
    if (!strcmp(cls, LOAD_VIEW)) return nth ? 0 : (uint64_t)(uintptr_t)&g.load;
    if (!strcmp(cls, PARTY_VIEW)) return nth ? 0 : (uint64_t)(uintptr_t)&g.party;
    assert(!strcmp(cls, BATTLE_VIEW));
    return nth < 2 ? (uint64_t)(uintptr_t)&g.battle[nth] : 0;
}
static void set(Value *v, bool on) { v->tag = on ? 0x11 : 0x01; }
static void field(bool on) { set(&g.fv[5], on); }
static void battle(bool on) { set(&g.uv[1][4], on); }  // (the second of its class: another, never ready, is always there)
static void looks(int n) {
    for (int i = 0; i < n; i++) {
        unsigned char before[sizeof g];
        memcpy(before, &g, sizeof g);
        rt_sv_nuzlocke_mark_script(7);
        assert(!memcmp(before, &g, sizeof g));  // (only read)
        now_ns += 133333333;
    }
}
static bool near(float a, float b) { return fabsf(a - b) < 0.01f; }

int main(void) {
    g.field = (Tab){.alimit = 20, .array = g.fv};
    for (int i = 0; i < 2; i++) {
        g.battle[i] = (Tab){.alimit = 37, .array = g.bv[i]}, g.ui[i] = (Tab){.alimit = 13, .array = g.uv[i]};
        g.bv[i][11] = (Value){.v = (uint64_t)(uintptr_t)&g.ui[i], .tag = 0x45}, set(&g.uv[i][4], false);
    }
    g.load = (Tab){.alimit = 31, .array = g.lv}, set(&g.lv[15], false);
    g.party = (Tab){.alimit = 39, .array = g.pv}, set(&g.pv[36], false);
    field(false);
    g_settings.nuzlocke_watermark = run_on = true;

    title = true, looks(20);
    assert(!rt_sv_nuzlocke_mark_wanted());
    title = false, field(true), looks(1), field(false), looks(5);  // up for a moment as a save loads
    assert(!rt_sv_nuzlocke_mark_wanted());
    field(true), looks(SETTLE - 1);
    assert(!rt_sv_nuzlocke_mark_wanted());
    looks(1);
    assert(rt_sv_nuzlocke_mark_wanted());
    // the option: at once both ways, whatever the game does
    g_settings.nuzlocke_watermark = false;
    assert(!rt_sv_nuzlocke_mark_wanted());
    looks(3), g_settings.nuzlocke_watermark = true;
    assert(rt_sv_nuzlocke_mark_wanted());
    // no run: a normal save, a run that is over
    run_on = false;
    assert(!rt_sv_nuzlocke_mark_wanted());
    run_on = true;
    assert(rt_sv_nuzlocke_mark_wanted());
    // a menu, the map, a load: gone with the first look
    field(false), looks(1);
    assert(!rt_sv_nuzlocke_mark_wanted());
    // a battle, once its interface is ready
    looks(10);
    assert(!rt_sv_nuzlocke_mark_wanted());
    battle(true), looks(SETTLE);
    assert(rt_sv_nuzlocke_mark_wanted());
    set(&g.pv[36], true), looks(1);  // (its Pokémon screen, and back)
    assert(!rt_sv_nuzlocke_mark_wanted());
    set(&g.pv[36], false), looks(SETTLE);
    assert(rt_sv_nuzlocke_mark_wanted());
    battle(false), looks(1);
    assert(!rt_sv_nuzlocke_mark_wanted());
    g.bv[1][11].tag = 0x00, looks(10);  // (its interface not made yet)
    assert(!rt_sv_nuzlocke_mark_wanted());
    g.bv[1][11].tag = 0x45;
    // into a Tera Raid: the field's display is up over the load
    set(&g.lv[15], true), field(true), looks(10);
    assert(!rt_sv_nuzlocke_mark_wanted());
    battle(true), field(false), looks(SETTLE);  // (and the load's mark stays until the way back)
    assert(rt_sv_nuzlocke_mark_wanted());
    battle(false), set(&g.lv[15], false);
    // the scripts stopped
    field(true), looks(SETTLE);
    assert(rt_sv_nuzlocke_mark_wanted());
    now_ns += STALE_NS;
    assert(!rt_sv_nuzlocke_mark_wanted());
    // a view smaller than expected
    looks(SETTLE), g.field.alimit = 5, looks(1);
    assert(!rt_sv_nuzlocke_mark_wanted());
    g.field.alimit = 20, looks(SETTLE), sv_nuzlocke_mark_reset();  // (back to the start screen)
    assert(!rt_sv_nuzlocke_mark_wanted());

    // where: x, y, side
    static const struct { float pic[4], w, h, x, y, s; } at_[] = {
        {{0, 0, 1920, 1080}, 1920, 1080, 12, 1036, 32},
        {{0, 0, 5120, 1440}, 5120, 1440, 16, 1381, 43},   // 32:9, filled
        {{1280, 0, 2560, 1440}, 5120, 1440, 1296, 1381, 43},  // 32:9, 16:9 kept: beside the bar, not in it
        {{0, 150, 1600, 900}, 1600, 1200, 10, 1013, 27},  // bars above and below
        {{0, 0, 3840, 2160}, 3840, 2160, 24, 2072, 64},
        {{0, 0, 1280, 720}, 1280, 720, 8, 691, 21},
        {{0, 0, 640, 360}, 640, 360, 4, 340, 16},
        {{0, 0, 0, 0}, 1920, 1080, 12, 1036, 32},
    };
    for (size_t i = 0; i < sizeof at_ / sizeof *at_; i++) {
        float x, y, s;
        nuzlocke_mark_place(at_[i].pic, at_[i].w, at_[i].h, &x, &y, &s);
        if (!near(x, at_[i].x) || !near(y, at_[i].y) || !near(s, at_[i].s)) return printf("place %zu: %g %g %g\n", i, x, y, s), 1;
    }
    puts("ok");
    return 0;
}
