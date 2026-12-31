// tools/test_sv_opposite_legendary.py: runtime/hle/sv_opposite_legendary.c (with sv_cross_version.c, through the hook both are
// called from) on Lua structures made here (the offsets are Lua 5.4's, as the game has them)
#include "rt.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

typedef uint64_t u64;
#define P(p) ((u64)(uintptr_t)(p))
#define B(a) ((uint8_t *)(uintptr_t)(a))
#define FLAG "LARECOMP_SV_OPPOSITE_LEGENDARY"
#define STATE 0x700193ffb0ull
#define SET_FLAG 0x70010123a0ull
#define VERSION 0x70024e6f40ull
#define T 0x45
#define S 0x44
#define F 0x46
#define TRUE_ 0x11
#define SCENES "world/scene/parts/event/event_scenario/sub_scenario/sub_018_/sub_018_pre_start_"

void rt_sv_move_arrival(u64 L, u64 f, u64 ci, u64 n);
const char *sv_opposite_layer(void);
void sv_opposite_scene_read(u64 addr, const char *path, u64 off, u64 size);
bool rt_sv_opposite_wants_scripts(void);
void rt_sv_opposite_script(u64 L, u64 globals);
void sv_opposite_reset(void);
void sv_tower_call(u64 L, u64 f, u64 ci, u64 n) { (void)L, (void)f, (void)ci, (void)n; }
void sv_shiny_alert_call(u64 f) { (void)f; }  // (sv_shiny_alert.c)
void sv_shiny_sparkle_call(u64 L, u64 ci) { (void)L; (void)ci; }  // (sv_shiny_sparkle.c)
void rt_log(const char *fmt, ...) { (void)fmt; }
static const char *slot = "scarlet";
static bool kept;    // sv_opposite_save.c's (test_sv_opposite_save.py): the save has the other one already
static bool owns;    // ... or the player has one, wherever it is from
static int noted;
bool sv_opposite_save_has(void) { return kept; }
bool sv_opposite_save_owned(void) { return owns; }
void sv_opposite_save_caught(void) { noted++; }
const char *fs_game_slot(void) { return slot; }

static void w64(u64 a, u64 v) { memcpy(B(a), &v, 8); }
static void w32(u64 a, uint32_t v) { memcpy(B(a), &v, 4); }
static u64 r64(u64 a) { u64 v; memcpy(&v, B(a), 8); return v; }
static u64 mem(size_t n) { return P(calloc(1, n)); }  // (never freed: a test)
static u64 str(const char *s) { u64 t = mem(0x19 + strlen(s)); *B(t + 0xb) = (uint8_t)strlen(s); strcpy((char *)B(t + 0x18), s); return t; }
static u64 table(int array) {
    u64 t = mem(0x38);
    *B(t + 0xb) = 4, w64(t + 0x18, mem(24 * 16)), w32(t + 0xc, (uint32_t)array), w64(t + 0x10, mem(16 * (size_t)array + 16));
    return t;
}
const uint8_t *rt_lua_find(u64 t, const char *name) {
    for (u64 n = r64(t + 0x18), i = 0; i < 1ull << *B(t + 0xb); i++, n += 24)
        if (*B(n + 9) == S && !strcmp((char *)B(r64(n + 16) + 0x18), name)) return B(n);
    return NULL;
}
static void set(u64 t, const char *k, u64 v, int tag) {
    u64 n = P(rt_lua_find(t, k));
    if (!n) for (n = r64(t + 0x18); *B(n + 9); n += 24) {}
    w64(n, v), *B(n + 8) = (uint8_t)tag, *B(n + 9) = S;
    if (!r64(n + 16)) w64(n + 16, str(k));
}
static void item(u64 t, u64 k, u64 v, int tag) { u64 a = r64(t + 0x10) + 16 * (k - 1); w64(a, v), *B(a + 8) = (uint8_t)tag; }
static bool same(u64 s, const char *want) { return !strcmp((char *)B(s + 0x18), want); }

// ---- the scripts' world
typedef struct { u64 v, tag; } Value;
enum { INDEX = 1, STATE_NAME, REOPEN };
static struct { u64 g, events, flags, queue, post_end, in_field, progress, event_id; const char *state; int reopened; bool fails; } w;
bool rt_lua_ask(u64 L, const uint8_t *f, const Value *a, int n, Value *res, int nres) {
    (void)L;
    if (!f) return false;
    assert(f[8] == F);
    switch (r64(P(f))) {
    case INDEX: assert(n == 1 && nres == 1 && a[0].v == w.progress && a[0].tag == 0x47); res[0] = (Value){2, 3}; return true;
    case STATE_NAME: assert(n == 2 && a[0].v == w.progress && a[1].v == 2 && a[1].tag == 3); res[0] = (Value){str(w.state), S}; return true;
    }
    assert(r64(P(f)) == REOPEN && n == 1 && !nres && a[0].v == w.event_id && a[0].tag == S);
    w.reopened++;
    return !w.fails;
}
static void a_save(bool caught, const char *state) {  // loaded: the events' table is a new one
    u64 h = table(0), e = table(0);
    w.state = state, set(e, "progress", w.progress, 0x47), set(h, "sub_018", e, T), set(w.events, "h", h, T);
    set(w.flags, "FEVT_SUB_018_CAPTURED", 0, caught ? TRUE_ : 1);
}
static void world(void) {
    memset(&w, 0, sizeof w);
    u64 mgr = table(0), prog = table(0), flags = table(0), groups = table(0), queue = table(0), q = table(2), methods = table(0);
    w.g = table(0), w.events = table(0), w.flags = table(0), w.progress = mem(0x28), w.event_id = str("sub_018");
    set(methods, "fEB960553", INDEX, F), set(methods, "f67841428", STATE_NAME, F), w64(w.progress + 0x18, methods);
    set(prog, "SF6FB800603736292", w.events, T), set(w.g, "C9AA363B3CCC264AA", prog, T);
    u64 f = table(0); set(f, "h", w.flags, T), set(flags, "SBA6FF574C1C9AA09", f, T), set(w.g, "C10578806AC30DCA3", flags, T);
    w.queue = table(0), item(q, 1, w.queue, T), set(mgr, "SC8223E31D3163519", q, T), set(w.g, "C4B092ECAC3E586CC", mgr, T);
    // the groups: another event's, then ours with two scenes
    u64 list = table(0), n1 = table(0), n2 = table(0), g1 = table(5), g2 = table(5), i1 = table(0), i2 = table(0);
    set(i1, "id", str("sub_017"), S), item(g1, 5, i1, T), set(i2, "id", w.event_id, S), item(g2, 5, i2, T);
    set(list, "h", n1, T), set(n1, "item", g1, T), set(n1, "next", n2, T), set(n2, "item", g2, T);
    u64 scenes = table(0), s1 = table(0), s2 = table(0), k1 = table(0), k2 = table(0), e1 = table(0), e2 = table(0);
    set(e1, "sceneName", str("sub_018_main"), S), set(k1, "eventInfo", e1, T), set(k1, "isLoaded", 0, 1);
    set(e2, "sceneName", str("sub_018_post_end"), S), set(k2, "eventInfo", e2, T), set(k2, "isLoaded", 0, TRUE_), w.post_end = k2;
    set(scenes, "h", s1, T), set(s1, "item", k1, T), set(s1, "next", s2, T), set(s2, "item", k2, T), item(g2, 4, scenes, T);
    set(groups, "S73185C5E274F94E6", list, T), set(groups, "S461ACB8B9D0FD808", REOPEN, F), set(w.g, "C8568A4DA5C1FB1A5", groups, T);
    u64 where = table(0), place = table(0);
    w.in_field = table(2), item(w.in_field, 2, 0, 1), set(place, "isInField", w.in_field, T), set(where, "S93A2C11A3020463D", place, T);
    set(w.g, "C8F93126DACB9F8DD", where, T);
    (void)queue;
}
static void frames(int n) { for (int i = 0; i < n; i++) if (rt_sv_opposite_wants_scripts()) rt_sv_opposite_script(0, w.g); }
#define LONG 200

// ---- the scene's file
static uint8_t data[5644];
static void fresh(int low) { for (int i = 0; i < 5644; i++) data[i] = (uint8_t)(i * 7 + 3); data[152] = data[2094] = (uint8_t)low, data[153] = data[2095] = 3; }
static int area(int which) {  // the area loads: the species' low byte in what the game has then; everything else as it was
    static uint8_t was[5644];
    char path[200];
    fresh(0xe6 + which), memcpy(was, data, 5644), snprintf(path, sizeof path, SCENES "%d.trsog", which);
    sv_opposite_scene_read(P(data), path, 0, 5644);
    int got = data[152];
    assert(data[2094] == got);
    was[152] = was[2094] = (uint8_t)got;
    assert(!memcmp(was, data, 5644));
    return got;
}

// ---- calls: what the scripts were in
typedef struct { uint32_t line, size; int pc; } Fn;
static const Fn START_OVER = {35606, 118, 70}, ACTIVE = {35497, 33, 17}, TALK = {239965, 83, 75}, OVER = {35473, 24, 17}, MAY_START = {74555, 52, 38}, EVENT_ = {140598, 589, 355};
static u64 called(u64 below, Fn f, const char *first) {
    u64 ci = mem(0x40), st = mem(16 * 12), cl = mem(0x20), p = mem(0x50), code = mem(4 * f.size);
    w64(ci, st), w64(st, cl), *B(st + 8) = F, w64(cl + 0x18, p), w32(p + 0x2c, f.line), w32(p + 0x18, f.size), w64(p + 0x40, code);
    w64(ci + 0x10, below), w64(ci + 0x20, code + 4 * (u64)(f.pc + 1));
    if (first) w64(st + 16, str(first)), *B(st + 24) = S;
    return ci;
}
static u64 base(void) { u64 ci = mem(0x40), st = mem(32); w64(ci, st), *B(ci + 0x3e) = 2; return ci; }
static u64 c_call(u64 below, u64 f, u64 v, int tag, int n) {  // the result as the scripts then see it
    u64 ci = mem(0x40), L = mem(0x60), res = mem(48) + 16;
    w64(ci, res - 16), w64(ci + 0x10, below), *B(ci + 0x3e) = 2, w64(L + 0x10, res + 16), w64(res, v), *B(res + 8) = (uint8_t)tag;
    rt_sv_move_arrival(L, f, ci, (u64)n);
    assert(*B(res + 8) == tag);
    return r64(res);
}
static bool told(u64 below, const char *state) { return !same(c_call(below, STATE, str(state), S, 1), state); }
static bool start_over(const char *event, const char *state) { return told(called(base(), START_OVER, event), state); }
static bool talk(Fn is, Fn by, const char *event, const char *state) { return told(called(called(base(), by, NULL), is, event), state); }
static u64 version(Fn f, u64 own) {
    static const Fn ASK2 = {34753, 5, 2}, ASK1 = {34069, 9, 2};
    return c_call(called(called(called(base(), f, NULL), ASK1, NULL), ASK2, NULL), VERSION, own, 3, 1);
}
static void caught_in(Fn f) { c_call(called(base(), f, NULL), SET_FLAG, 0, 0, 0); }
static const Fn BATTLE = {140598, 589, 5}, WORDS = {140718, 21, 2};
static bool nobody_talks(void) { return !talk(ACTIVE, TALK, "sub_018", "End") && !talk(OVER, MAY_START, "sub_018", "End"); }
static void nothing_is_told(void) {  // (nor anything of an event under way: this begins one)
    assert(nobody_talks());
    for (u64 own = 0; own < 2; own++) assert(version(BATTLE, own) == own && version(WORDS, own) == own);
}

static int cut;  // the file made next is damaged: too short (1), another byte (2), too long (3)
static void scene_file(const char *game, bool there) {
    char p[300], *e;
    snprintf(p, sizeof p, "cache/opposite_legendary/%s/romfs/" SCENES "%d.trsog", game, !strcmp(game, "violet"));
    for (e = p; (e = strchr(e, '/')); e++) *e = 0, mkdir(p, 0755), *e = '/';
    if (!there) { remove(p); return; }
    static uint8_t d[5644];  // (as test_sv_opposite_legendary.py's scene())
    for (int i = 0; i < 5644; i++) d[i] = (uint8_t)(i * 7 + 3);
    d[152] = d[2094] = strcmp(game, "violet") ? 0xe6 : 0xe7, d[153] = d[2095] = 3;
    if (cut) d[5000] ^= cut == 2;
    FILE *f = fopen(p, "wb");
    fwrite(d, 1, cut == 1 ? 5643 : 5644, f);
    if (cut == 3) fputc(0, f);
    fclose(f);
}
static void on(const char *game, bool made) {
    char p[200];
    scene_file(game, true);
    sv_opposite_reset(), world(), slot = game;
    mkdir("cache", 0755), mkdir("cache/opposite_legendary", 0755), snprintf(p, sizeof p, "cache/opposite_legendary/%s", game), mkdir(p, 0755);
    strcat(p, "/.made");
    remove(p);
    if (made) { FILE *f = fopen(p, "w"); fputc('1', f), fclose(f); }
    const char *l = sv_opposite_layer(), *e = getenv(FLAG);
    snprintf(p, sizeof p, "cache/opposite_legendary/%s/romfs", game);
    assert(made && e && !strcmp(e, "1") ? l && !strcmp(l, p) : !l);
}

static void is_off(void) {  // whatever the save holds
    a_save(true, "End"), frames(LONG);
    assert(area(0) == 0xe6 && area(1) == 0xe7);
    frames(LONG), caught_in(EVENT_);
    assert(!w.reopened && !start_over("sub_018", "End"));
    nothing_is_told();
}

int main(void) {
    // off: not asked for, not exactly "1", or its file not made
    unsetenv(FLAG), on("scarlet", true), is_off();
    static const char *const NOT[] = {"", "0", "2", "10", "true", " 1"};
    for (int i = 0; i < 6; i++) setenv(FLAG, NOT[i], 1), on("scarlet", true), is_off();
    setenv(FLAG, "1", 1), on("scarlet", false), is_off();
    on("scarlet", true), scene_file("scarlet", false), sv_opposite_reset(), assert(!sv_opposite_layer()), is_off();  // (made, then lost)
    for (cut = 1; cut < 4; cut++) scene_file("scarlet", true), sv_opposite_reset(), assert(!sv_opposite_layer()), is_off();  // (damaged)
    cut = 0;

    for (int game = 0; game < 2; game++) {
        const char *name = game ? "violet" : "scarlet";
        const int OWN = 0xe6 + game, OTHER = 0xe7 - game;
        // caught, somewhere else: Area Zero hasn't been loaded yet
        on(name, true), a_save(true, "End"), frames(LONG), assert(!w.reopened), nothing_is_told();
        // before a save is loaded, and with this game's own not caught: the game's own scene, nobody told anything
        on(name, true);
        assert(area(game) == OWN);
        static const char *const OPEN[] = {"None", "Start", "InProgress", "End"};
        for (int i = 0; i < 4; i++) {
            a_save(false, OPEN[i]), frames(LONG);
            assert(area(game) == OWN), frames(LONG);
            assert(!w.reopened && !start_over("sub_018", "End")), nothing_is_told();
        }
        // caught by the flag but the event isn't over: it is this game's own that would come
        for (int i = 0; i < 3; i++) {
            a_save(true, OPEN[i]), frames(LONG);
            assert(area(game) == OWN), frames(LONG);
            assert(!w.reopened && !start_over("sub_018", "End")), nothing_is_told();
        }
        // caught during this visit: not before the area loads again
        a_save(false, "InProgress"), frames(LONG);
        assert(area(game) == OWN);
        caught_in(EVENT_);  // (the event's word for this game's own: nothing to do with the other one)
        w.state = "End", set(w.flags, "FEVT_SUB_018_CAPTURED", 0, TRUE_), frames(LONG);
        assert(!w.reopened), nothing_is_told();
        assert(start_over("sub_018", "End"));  // (but from now on the state can't be brought back)
        // the area loads: the other one, opened once, when it is loaded and quiet
        assert(area(game) == OTHER), nothing_is_told();
        set(w.queue, "h", table(0), T), frames(LONG), assert(!w.reopened);
        set(w.queue, "h", 0, 0), set(w.post_end, "isLoaded", 0, 1), frames(LONG), assert(!w.reopened);
        set(w.post_end, "isLoaded", 0, TRUE_), frames(8 * 4), assert(!w.reopened);
        set(w.queue, "h", table(0), T), frames(8), set(w.queue, "h", 0, 0), frames(8 * 7), assert(!w.reopened);  // (counted anew)
        frames(8 * 2), assert(w.reopened == 1), frames(LONG), assert(w.reopened == 1);
        // who hears what, now
        assert(talk(ACTIVE, TALK, "sub_018", "End") && talk(OVER, MAY_START, "sub_018", "End") && start_over("sub_018", "End"));
        assert(!talk(ACTIVE, MAY_START, "sub_018", "End") && !talk(OVER, TALK, "sub_018", "End") && !talk(OVER, MAY_START, "sub_017", "End"));
        for (int i = 0; i < 3; i++) assert(!talk(OVER, MAY_START, "sub_018", OPEN[i]) && !talk(ACTIVE, TALK, "sub_018", OPEN[i]) && !start_over("sub_018", OPEN[i]));
        assert(!talk(ACTIVE, TALK, "sub_017", "End") && !start_over("sub_017", "End"));
        Fn f = ACTIVE, g = TALK, h = START_OVER;
        f.size++, assert(!talk(f, TALK, "sub_018", "End")), f = ACTIVE, f.line++, assert(!talk(f, TALK, "sub_018", "End"));
        g.size++, assert(!talk(ACTIVE, g, "sub_018", "End")), g = TALK, g.line++, assert(!talk(ACTIVE, g, "sub_018", "End"));
        g = TALK, g.pc++, assert(!talk(ACTIVE, g, "sub_018", "End"));
        g = MAY_START, g.pc++, assert(!talk(OVER, g, "sub_018", "End")), g = MAY_START, g.size++, assert(!talk(OVER, g, "sub_018", "End"));
        f = OVER, f.size++, assert(!talk(f, MAY_START, "sub_018", "End"));
        h.size++, assert(!told(called(base(), h, "sub_018"), "End")), h = START_OVER, h.line++, assert(!told(called(base(), h, "sub_018"), "End"));
        assert(!told(base(), "End") && !told(called(base(), ACTIVE, "sub_018"), "End"));
        for (u64 own = 0; own < 2; own++) {
            assert(version(BATTLE, own) == !own && version(WORDS, own) == !own);
            f = BATTLE, f.pc++, assert(version(f, own) == own), f = WORDS, f.pc--, assert(version(f, own) == own);
            f = BATTLE, f.size--, assert(version(f, own) == own), f = WORDS, f.line--, assert(version(f, own) == own);
            assert(version((Fn){140876, 176, 17}, own) == own && version((Fn){1000, 20, 5}, own) == own);
        }
        // the file read again: there again once opened, and in between not
        assert(area(game) == OTHER && nobody_talks()), frames(LONG), assert(w.reopened == 2 && talk(ACTIVE, TALK, "sub_018", "End"));
        // the event has begun: the file read once more, by whatever, changes nothing for it; for those who ask the state it does
        assert(version(BATTLE, (u64)game) == !(u64)game);
        set(w.queue, "h", table(0), T), area(game), frames(LONG);
        assert(version(WORDS, (u64)game) == !(u64)game && version(BATTLE, (u64)game) == !(u64)game && !talk(ACTIVE, TALK, "sub_018", "End"));
        assert(w.reopened == 2), set(w.queue, "h", 0, 0), frames(LONG), assert(w.reopened == 3 && talk(ACTIVE, TALK, "sub_018", "End"));
        // lost or knocked out: again once the player is outside and no event runs any more, and not a second time
        assert(version(BATTLE, (u64)game) == !(u64)game), frames(LONG), assert(w.reopened == 3);
        set(w.queue, "h", table(0), T), item(w.in_field, 2, 0, TRUE_), frames(LONG), assert(w.reopened == 3 && version(WORDS, (u64)game) == !(u64)game);
        set(w.queue, "h", 0, 0), frames(LONG), assert(w.reopened == 4), frames(LONG), assert(w.reopened == 4 && version(WORDS, (u64)game) == (u64)game);
        item(w.in_field, 2, 0, 1), frames(LONG), assert(w.reopened == 4 && talk(ACTIVE, TALK, "sub_018", "End"));
        assert(version(BATTLE, (u64)game) == !(u64)game);
        // caught: only the event's own word for it counts
        f = EVENT_, f.pc--, caught_in(f), f = EVENT_, f.line++, caught_in(f), f = EVENT_, f.size++, caught_in(f);
        assert(talk(ACTIVE, TALK, "sub_018", "End"));
        set(w.queue, "h", table(0), T), area(game), caught_in(EVENT_), set(w.queue, "h", 0, 0), frames(LONG);  // (read again just then, too)
        assert(w.reopened == 4 && !talk(ACTIVE, TALK, "sub_018", "End") && version(WORDS, (u64)game) == !(u64)game);  // (the words that follow are still its)
        assert(start_over("sub_018", "End"));
        assert(area(game) == OWN), frames(LONG), assert(w.reopened == 4);
        item(w.in_field, 2, 0, TRUE_), frames(LONG), assert(w.reopened == 4), item(w.in_field, 2, 0, 1);  // (outside, once caught: nobody)
        // another save, this game's own not caught in it; then one where it is: the capture wasn't remembered
        a_save(false, "InProgress"), frames(16), assert(area(game) == OWN), frames(LONG);
        assert(w.reopened == 4 && !start_over("sub_018", "End")), nothing_is_told();
        a_save(true, "End"), frames(16), assert(area(game) == OTHER), frames(LONG), assert(w.reopened == 5);
        // its words alone begin nothing; then the event as it is played, caught, with nothing read in between
        assert(version(WORDS, (u64)game) == (u64)game && version(BATTLE, (u64)game) == !(u64)game && version(WORDS, (u64)game) == !(u64)game);
        assert(talk(ACTIVE, TALK, "sub_018", "End")), caught_in(EVENT_), assert(nobody_talks());
        // looks that can't tell (the flag, the state not to be had): this game's own stays caught, its event isn't to come back
        set(w.flags, "FEVT_SUB_018_CAPTURED", 0, 1), frames(16), assert(version(BATTLE, (u64)game) == !(u64)game && start_over("sub_018", "End"));
        set(w.flags, "FEVT_SUB_018_CAPTURED", 0, TRUE_), frames(16), assert(version(BATTLE, (u64)game) == !(u64)game);
        // another save: that event isn't its
        a_save(false, "InProgress"), frames(16), assert(version(WORDS, (u64)game) == (u64)game), a_save(true, "End"), frames(16);
        // a save loaded over it: nothing is told before its area is there
        a_save(true, "End"), frames(LONG), assert(w.reopened == 5), nothing_is_told();
        // the scripts' own function fails: once a load, no more
        w.fails = true, assert(area(game) == OTHER);
        int was = w.reopened;
        frames(LONG), assert(w.reopened == was + 1), w.fails = false;

        // a scene that isn't the game's: as it is, and nobody comes
        char path[200];
        snprintf(path, sizeof path, SCENES "%d.trsog", game);
        for (int i = 0; i < 4; i++) {
            static uint8_t copy[5644];
            fresh(OWN);
            if (i == 0) data[4000] ^= 1;
            if (i == 3) fresh(OTHER);
            memcpy(copy, data, 5644), was = w.reopened;
            sv_opposite_scene_read(P(data), path, i == 1 ? 16 : 0, i == 2 ? 5643 : 5644);
            assert(!memcmp(copy, data, 5644)), frames(LONG), assert(w.reopened == was && nobody_talks());
        }
        // other files: not looked at
        assert(area(game) == OTHER), frames(LONG);
        static const char *const FILES[] = {SCENES "2.trsog", SCENES "0.trsot", SCENES "00.trsog", SCENES, "world/scene/x", "a"};
        for (int i = 0; i < 6; i++) fresh(OWN), sv_opposite_scene_read(P(data), FILES[i], 0, 5644), assert(data[152] == OWN && talk(ACTIVE, TALK, "sub_018", "End"));
        // back to the start screen: all forgotten
        sv_opposite_reset(), nothing_is_told(), assert(!start_over("sub_018", "End") && area(game) == OWN);
    }
    // the save has the other one from an earlier session: nobody comes, however often it is loaded; and this game's own stays gone
    for (int game = 0; game < 2; game++) {
        const char *name = game ? "violet" : "scarlet";
        kept = true, noted = 0, on(name, true), a_save(true, "End"), frames(16);
        assert(area(game) == 0xe6 + game), frames(LONG), item(w.in_field, 2, 0, TRUE_), frames(LONG);
        assert(!w.reopened && start_over("sub_018", "End")), nothing_is_told();
        // written down in the session it was caught in: as before
        kept = false, on(name, true), a_save(true, "End"), frames(16), area(game), frames(LONG);
        assert(w.reopened == 1 && !noted && version(BATTLE, (u64)game) == !(u64)game);
        caught_in(EVENT_), assert(noted == 1), kept = true, frames(LONG);
        assert(version(WORDS, (u64)game) == !(u64)game && nobody_talks()), item(w.in_field, 2, 0, TRUE_), frames(LONG), assert(w.reopened == 1);
        // this game's own, caught: not noted
        kept = false, noted = 0, on(name, true), a_save(false, "InProgress"), frames(16), area(game), version(BATTLE, (u64)game), caught_in(EVENT_), assert(!noted);
        // the option off: nothing, with or without it
        unsetenv(FLAG), kept = game, on(name, true), a_save(true, "End"), frames(LONG);
        assert(area(game) == 0xe6 + game && !w.reopened && !start_over("sub_018", "End")), caught_in(EVENT_), assert(!noted), setenv(FLAG, "1", 1);
    }
    kept = false;
    // the player has one of the other game's already, not from this event: nobody comes either, and nothing is noted
    for (int game = 0; game < 2; game++) {
        const char *name = game ? "violet" : "scarlet";
        owns = true, noted = 0, on(name, true), a_save(true, "End"), frames(16);
        assert(area(game) == 0xe6 + game), frames(LONG), item(w.in_field, 2, 0, TRUE_), frames(LONG);
        assert(!w.reopened && start_over("sub_018", "End") && !noted), nothing_is_told();
        // ... let go, the save loaded again: the other one is there
        owns = false, a_save(true, "End"), frames(16), assert(area(game) == 0xe7 - game), frames(LONG), assert(w.reopened == 1);
        // ... got and saved while the other one stands there (a trade): not to be talked to any more, and gone with the next read
        owns = true, frames(LONG), assert(nobody_talks() && area(game) == 0xe6 + game), frames(LONG), assert(w.reopened == 1);
        // ... this game's own not caught yet: that is this game's own event, as ever
        on(name, true), a_save(false, "InProgress"), frames(16), assert(area(game) == 0xe6 + game), frames(LONG), assert(!w.reopened);
        assert(version(BATTLE, (u64)game) == (u64)game), caught_in(EVENT_), assert(!noted), owns = false;
        // caught in the event: noted, though the save made then has the Pokémon before the event says so
        on(name, true), a_save(true, "End"), frames(16), area(game), frames(LONG), assert(version(BATTLE, (u64)game) == !(u64)game);
        owns = true, frames(LONG), assert(version(WORDS, (u64)game) == !(u64)game), caught_in(EVENT_), assert(noted == 1), owns = false;
    }
    // the scripts aren't as expected: nothing missing here is taken for "caught"
    on("scarlet", true), a_save(true, "End"), set(w.g, "C10578806AC30DCA3", 0, 0), frames(LONG), assert(area(0) == 0xe6 && !w.reopened);
    on("scarlet", true), a_save(true, "End"), set(w.g, "C9AA363B3CCC264AA", 0, 0), frames(LONG), assert(area(0) == 0xe6 && !w.reopened);
    on("scarlet", true), a_save(true, "End"), w64(w.progress + 0x18, 0), frames(LONG), assert(area(0) == 0xe6 && !w.reopened);
    on("scarlet", true), a_save(true, "End"), frames(16), area(0), set(w.g, "C8568A4DA5C1FB1A5", 0, 0), frames(LONG), assert(!w.reopened);
    on("scarlet", true), a_save(true, "End"), frames(16), area(0), set(w.g, "C4B092ECAC3E586CC", 0, 0), frames(LONG), assert(!w.reopened);
    // where the player is can't be told, or not for long enough: the other one isn't brought back
    on("scarlet", true), a_save(true, "End"), frames(16), area(0), frames(LONG), assert(w.reopened == 1 && version(BATTLE, 0) == 1);
    item(w.in_field, 2, 0, TRUE_), frames(8 * 5), item(w.in_field, 2, 0, 1), frames(LONG), assert(w.reopened == 1);
    set(w.g, "C8F93126DACB9F8DD", 0, 0), frames(LONG), assert(w.reopened == 1);
    puts("test_sv_opposite_legendary: ok");
}
