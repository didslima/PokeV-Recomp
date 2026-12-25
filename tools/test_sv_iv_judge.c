// runtime/hle/sv_iv_judge.c over a made-up panel and flag table (test_sv_iv_judge.py): which texts it writes, when, and that the
// flag is only changed where it may be.
#include "../runtime/hle/sv_iv_judge.c"
#include <assert.h>
#include <stdio.h>

Settings g_settings;
// the guest's globals the file reads by address (WORD_SET) and what it calls, replaced below
static struct { uint64_t pad[10], mon, more[4]; } panel;  // +0x30: the text handle, +0x38: the layout, +0x50, +0x60: the view
static uint64_t mon[16], word_owner;
static uint16_t slot_text[64];  // the word set: +0x60 its slots, the first one's string (+0x30 text, +0x50 room, +0x52 length)
static uint64_t slot_string[12], slot[3] = {0}, word_set[16], words;
static int room = 64;
static char shown[6][24];  // what each text ends up as: colours as {n}, * for the star, v for the triangle
static uint32_t ivs[6], trained_bits, last_number;
static int texts, methods;
static char wrote[6][40];
static uint32_t wrote_iv[6];

static uint64_t box_screen[0x300 / 8], state[16];
static int refreshed, after, is_egg, pressed;
void guest_call(Cpu *c, uint64_t f) {
    if (f == EGG_FN) { assert(c->x[0] == PTR(mon + 8)); c->x[0] = (uint64_t)is_egg; }
    else if (f == DEFAULT_FN) { assert(c->x[0] == PTR(box_screen)); c->x[0] = 0x9099; }
    else if (f == REFRESH_FN) { assert(c->x[0] == PTR(box_screen) && LD64(c->x[1]) == 0x9099 && !c->x[2] && LD32(PTR(&panel) + 0x60) == 2); refreshed++; }
    else if (f == AFTER_FN) { assert(c->x[0] == PTR(box_screen) && c->x[1] == 44 && refreshed); after++; }
    else if (f == TRAINED_FN) { assert(c->x[0] == 0xc0e); c->x[0] = trained_bits; }
    else if (f == IV_FN) { assert(c->x[0] == PTR(mon) && c->x[1] < 6); c->x[0] = ivs[c->x[1]]; }
    else if (f == NUMBER_FN) { assert(c->x[0] == words && !c->x[1] && c->x[3] == 3 && !c->x[4] && c->x[5] == 1); last_number = (uint32_t)c->x[2];
        char t[8];
        int n = snprintf(t, sizeof t, "%u", last_number);
        for (int i = 0; i <= n; i++) slot_text[i] = (uint16_t)t[i];
        ST16(PTR(slot_string) + 0x50, room), ST16(PTR(slot_string) + 0x52, n);
    }
    else {
        const GuestName *pane = (const void *)(uintptr_t)c->x[1], *file = (const void *)(uintptr_t)c->x[2], *msg = (const void *)(uintptr_t)c->x[3];
        assert(f == TEXT_FN && c->x[0] == PTR(&panel) + 0x30 && !pane->keep);
        assert(!strcmp(file->text, "box") && file->len == 3 && file->hash == 0xe6b50e272d8cd992ull);  // (hashes: the game's code)
        assert(!strcmp(msg->text, "msg_ui_box_status") && msg->len == 17 && msg->hash == 0x006e318271e06fbeull);
        assert(pane->len == strlen(pane->text) && texts < 6);
        char *o = shown[texts];
        int n = LD16(PTR(slot_string) + 0x52);
        for (int i = 0; i < n; i++) {
            if (slot_text[i] == 0x10) { assert(slot_text[i + 1] == 2 && slot_text[i + 2] == 0xff00); o += sprintf(o, "{%d}", slot_text[i + 3]), i += 3; }
            else *o++ = slot_text[i] == 0x2605 ? '*' : slot_text[i] == 0x25bc ? 'v' : (char)slot_text[i];
        }
        *o = 0;
        assert(!slot_text[n]);
        strcpy(wrote[texts], pane->text), wrote_iv[texts++] = last_number;
    }
    for (int i = 0; i < 31; i++) if (i) c->x[i] = 0xdead;  // (a copy of the registers: none of this may be seen)
}
static void method(Cpu *c) { methods++, c->x[0] = 5; }
static void cycle(Cpu *c) {  // (the game's "+" with its own flag not set: 1 -> 3 -> 1)
    pressed++;
    uint32_t v = LD32(PTR(&panel) + 0x60);
    ST32(PTR(&panel) + 0x60, v == 3 ? 1 : 3), ST32(PTR(box_screen) + 0x278, v == 3 ? 1 : 3);
    c->x[0] = 6;
}
static void idle(Cpu *c) { (void)c; }
static GuestFn button = cycle;
GuestFn dispatch_lookup(uint64_t a) {
    if (a == LAYOUT_FN) return method;
    for (int i = 0; i < 6; i++) if (a == PLUS_FNS[i]) return button;
    abort();
}
static int hooked;
void hle_override(uint64_t a, HostFn f, const char *n) { (void)a, (void)f, (void)n; hooked++; }

static struct { uint64_t v; uint8_t tag; } root, mid, map, flag;
static bool loaded = true;
const uint8_t *rt_lua_find(uint64_t t, const char *name) {
    if (t == 1 && !strcmp(name, "C10578806AC30DCA3")) return (void *)&root;
    if (t == 2 && !strcmp(name, "SBA6FF574C1C9AA09")) return (void *)&mid;
    if (t == 3 && !strcmp(name, "h")) return (void *)&map;
    assert(t == 4 && !strcmp(name, "FSYS_BOX_JUDGE"));
    return loaded ? (void *)&flag : NULL;
}

static void point(uint64_t lr) {
    static uint64_t stack[256];
    static Cpu c;
    memset(&c, 0, sizeof c);
    c.sp = PTR(stack + 200), c.x[30] = lr, c.x[0] = 0x1a, c.x[21] = 9;
    stack[202] = PTR(&panel) + 0x50, stack[203] = PTR(&panel);
    texts = methods = 0;
    layout_method(&c);
    assert(methods == 1 && c.x[0] == 5 && c.x[21] == 9 && c.x[30] == lr);  // (the game's own method, always, as it was called)
}
static uint32_t press(uint32_t view) {
    static Cpu c;
    memset(&c, 0, sizeof c);
    static uint64_t stack[256];
    c.sp = PTR(stack + 200), c.x[0] = PTR(state);
    ST32(PTR(&panel) + 0x60, view), ST32(PTR(box_screen) + 0x278, view), ST32(PTR(box_screen) + 0x27c, 44);
    refreshed = after = 0;
    plus3(&c);
    uint32_t v = LD32(PTR(&panel) + 0x60);
    assert(v == LD32(PTR(box_screen) + 0x278) && refreshed == after && refreshed == (v == 2 && view != 2));
    assert(button == idle || c.x[0] == 6);
    return v;
}
int main(void) {
    assert(rt_sv_iv_name("T_hp_param_01").hash == 0x0a511e4394889440ull);
    assert(rt_sv_iv_name("T_attack_param_01").hash == 0xeb37ff60ae422a84ull);
    assert(rt_sv_iv_name("T_speed_param_01").hash == 0xbff2704a3202ec6dull);
    words = PTR(word_set), word_set[12] = PTR(slot), slot[0] = PTR(slot_string), slot_string[6] = PTR(slot_text);
    word_owner = PTR(&words);
    test_word_set = PTR(&word_owner);
    *(uint64_t *)((char *)&panel + 0x30) = 1, *(uint64_t *)((char *)&panel + 0x38) = 0x1a, *(uint64_t *)((char *)&panel + 0x50) = PTR(mon);
    mon[14] = 0xc0e;
    const uint32_t v[6] = {31, 0, 15, 30, 7, 26};
    memcpy(ivs, v, sizeof v);
    point(JUDGE_LR);
    assert(!texts);  // (off)
    g_settings.sv_iv_judge = true;
    point(JUDGE_LR + 4);
    assert(!texts);  // (another caller of the same method)
    point(JUDGE_LR);
    assert(texts == 6);
    for (int i = 0; i < 6; i++) assert(!strcmp(wrote[i], PANES[i]) && wrote_iv[i] == v[i]);
    static const char *const looks[6] = {"{5}31 *{0}", "{8}0 v{0}", "15", "30", "7", "26"};
    for (int i = 0; i < 6; i++) assert(!strcmp(shown[i], looks[i]));
    room = 12;  // (31 needs 12 and the end: one too few, the plain number; 0 has just enough)
    point(JUDGE_LR);
    assert(!strcmp(shown[0], "31") && !strcmp(shown[1], looks[1]));
    room = 64;
    trained_bits = 0x22;
    point(JUDGE_LR);
    assert(texts == 4 && !strcmp(wrote[1], "T_defense_param_01") && !strcmp(wrote[3], "T_spdefense_param_01"));  // (Attack, Speed: Hyper trained!)
    // "+": the stats, the Judge, the model, the stats
    static uint64_t shape[2];
    state[6] = PTR(box_screen), box_screen[0x158 / 8] = PTR(&panel);
    mon[14] = PTR(mon + 8), mon[10] = PTR(shape);
    assert(press(1) == 2 && press(2) == 3 && press(3) == 1);
    is_egg = 1;
    assert(press(1) == 3);
    is_egg = 0, shape[0] = 4ull << 32;
    assert(press(1) == 3);  // (an egg, told the other way)
    shape[0] = 0, button = idle;
    assert(press(1) == 1);  // (a frame without the button)
    button = cycle, g_settings.sv_iv_judge = false;
    assert(press(1) == 3 && pressed == 6);  // (off: the game's own)
    g_settings.sv_iv_judge = true, mon[14] = 0xc0e;

    trained_bits = 0, ivs[2] = 77;
    point(JUDGE_LR);
    assert(texts == 5);
    *(uint64_t *)((char *)&panel + 0x50) = 0;
    point(JUDGE_LR);
    assert(!texts);  // (no Pokémon)

    root.v = 2, mid.v = 3, map.v = 4, root.tag = mid.tag = map.tag = 0x45;
    flag.tag = 0x01;
    loaded = false, rt_sv_iv_judge_script(1), loaded = true;
    assert(flag.tag == 0x01);
    rt_sv_iv_judge_script(1);
    assert(flag.tag == 0x11 && rt_sv_iv_judge_wants_scripts());
    g_settings.sv_iv_judge = false;
    assert(rt_sv_iv_judge_wants_scripts());  // (once more: to put it back)
    rt_sv_iv_judge_script(1);
    assert(flag.tag == 0x01 && !rt_sv_iv_judge_wants_scripts());
    g_settings.sv_iv_judge = true, flag.tag = 0x11;  // (the player's own, from a Pokémon Center)
    rt_sv_iv_judge_script(1);
    g_settings.sv_iv_judge = false;
    rt_sv_iv_judge_script(1);
    assert(flag.tag == 0x11);

    static uint8_t code[0x1d00000];  // (another build's code: nothing is hooked)
    Module m = {.base = PTR(code), .text_size = sizeof code};
    rt_sv_iv_judge_boot(&m);
    assert(!hooked);
    puts("sv iv judge: ok");
    return 0;
}
