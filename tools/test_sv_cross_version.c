// tools/test_sv_cross_version.py: runtime/hle/sv_cross_version.c on Lua structures made here (the offsets are Lua 5.4's, as
// the game has them)
#include "rt.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint64_t u64;
#define P(p) ((u64)(uintptr_t)(p))
#define B(a) ((uint8_t *)(uintptr_t)(a))
#define VERSION 0x70024e6f40ull
#define ROM_VERSION 0x70024e50b0ull  // (the other class's function of the same name)
#define FLAG "LARECOMP_SV_CROSS_VERSION_ARMOR"
#define MAN "event_npc_sub_025_oldman"
#define WOMAN "event_npc_sub_025_oldwoman"
#define T 0x45
#define S 0x44

void rt_sv_move_arrival(u64 L, u64 f, u64 ci, u64 n);
void sv_tower_call(u64 L, u64 f, u64 ci, u64 n) { (void)L, (void)f, (void)ci, (void)n; }
void sv_shiny_alert_call(u64 f) { (void)f; }  // (sv_shiny_alert.c)
void sv_shiny_sparkle_call(u64 L, u64 ci) { (void)L; (void)ci; }  // (sv_shiny_sparkle.c)
void sv_opposite_call(u64 L, u64 f, u64 ci, u64 n) { (void)L, (void)f, (void)ci, (void)n; }  // (test_sv_opposite_legendary.py)
int sv_opposite_version(int own, bool begins) { (void)begins; return own; }
static int logs;
void rt_log(const char *fmt, ...) { (void)fmt; logs++; }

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
static u64 node(u64 t) { u64 n = r64(t + 0x18); for (int i = 0; i < 16; i++, n += 24) if (!*B(n + 9)) return n; abort(); }
static void set(u64 t, const char *k, u64 v, int tag) { u64 n = node(t); w64(n, v), *B(n + 8) = (uint8_t)tag, *B(n + 9) = S, w64(n + 16, str(k)); }
static void hashed(u64 t, u64 k, u64 v, int tag) { u64 n = node(t); w64(n, v), *B(n + 8) = (uint8_t)tag, *B(n + 9) = 3, w64(n + 16, k); }
static void item(u64 t, u64 k, u64 v, int tag) { u64 a = r64(t + 0x10) + 16 * (k - 1); w64(a, v), *B(a + 8) = (uint8_t)tag; }
const uint8_t *rt_lua_find(u64 t, const char *name) {
    for (u64 n = r64(t + 0x18), i = 0; i < 1ull << *B(t + 0xb); i++, n += 24)
        if (*B(n + 9) == S && !strcmp((char *)B(r64(n + 16) + 0x18), name)) return B(n);
    return NULL;
}

// a stack of calls: what the scripts were in when the C function was called
typedef struct { uint32_t line, size; int pc; } Fn;
static const Fn ASK2 = {34753, 5, 2}, ASK1 = {34069, 9, 2}, EXCHANGE = {140876, 176, 17}, FILTER = {258218, 15, 3};
static u64 L, cci;  // the thread, the C function's CallInfo
static u64 called(u64 below, Fn f, u64 self) {  // a Lua function's CallInfo, its first register holding self (a table; 0: nil)
    u64 ci = mem(0x40), st = mem(16 * 12), cl = mem(0x20), p = mem(0x50), code = mem(4 * f.size);
    w64(ci, st), w64(st, cl), *B(st + 8) = 0x46, w64(cl + 0x18, p), w32(p + 0x2c, f.line), w32(p + 0x18, f.size), w64(p + 0x40, code);
    w64(ci + 0x10, below), w64(ci + 0x20, code + 4 * (u64)(f.pc + 1)), w64(st + 16, self), *B(st + 24) = self ? T : 0;
    return ci;
}
static u64 result;
static void c_call(u64 below, u64 v, int tag) {
    cci = mem(0x40), L = mem(0x60), result = mem(32);
    w64(cci + 0x10, below), *B(cci + 0x3e) = 2, w64(L + 0x10, result + 16), w64(result, v), *B(result + 8) = (uint8_t)tag;
}
static u64 base(void) { u64 ci = mem(0x40), st = mem(32); w64(ci, st), *B(ci + 0x3e) = 2; return ci; }  // (the thread's first)
// the version question as f asks it, answered `own` by the game; what f gets
static u64 asks(Fn f, u64 self, u64 own) {
    c_call(called(called(called(base(), f, self), ASK1, 0), ASK2, 0), own, 3);
    rt_sv_move_arrival(L, VERSION, cci, 1);
    assert(*B(result + 8) == 3 && r64(L + 0x10) == result + 16);
    return r64(result);
}
static u64 event(const char *id, const char *who) {  // the exchange's object
    u64 self = table(43), by = table(0);
    item(self, 2, str(id), S);
    if (who) set(by, "ownerName", str(who), S);
    item(self, 18, by, T);
    return self;
}

// ---- the other game's person: the object's name as the filter hears it, and the move aside
#define NAME 0x7001939740ull
bool rt_sv_cross_version_wants_scripts(void);
void rt_sv_cross_version_script(u64 L, u64 globals);
void sv_cross_version_reset(void);
static u64 heard_in(u64 fn, Fn f, const char *wanted, const char *name, int tag) {  // what the function gets for object:name()
    u64 ci = called(base(), f, 0), r3 = r64(ci) + 16 * 4;
    w64(r3, str(wanted)), *B(r3 + 8) = S;
    c_call(ci, name ? str(name) : 5, tag);
    rt_sv_move_arrival(L, fn, cci, 1);
    assert(*B(result + 8) == tag && r64(L + 0x10) == result + 16 && !strcmp((char *)B(r64(r3) + 0x18), wanted));
    return r64(result);
}
static bool heard(Fn f, const char *wanted, const char *name, const char *want) { return !strcmp((char *)B(heard_in(NAME, f, wanted, name, S) + 0x18), want); }

// the game's functions, called by rt_lua_ask: the lookup, the object's position, the placement
typedef struct { u64 v, tag; } Value;
bool rt_lua_ask(u64 L, const uint8_t *f, const Value *args, int n, Value *res, int nres);
enum { FIND = 1, WHERE, PLACE };
typedef struct { bool there; double x, y, z; u64 object; } Person;
static struct { Person man, woman; int finds, places, move_stack; bool fails, place_fails; int pos_tag, owner_tag; } world;
static u64 stack;
static double num(Value v) { double d; assert(v.tag == 0x13); memcpy(&d, &v.v, 8); return d; }
static Value val(double d) { Value v = {0, 0x13}; memcpy(&v.v, &d, 8); return v; }
bool rt_lua_ask(u64 th, const uint8_t *f, const Value *args, int n, Value *res, int nres) {
    if (!f) return false;
    assert(f[8] == 0x46);
    u64 what = r64(P(f));
    if (what == FIND) {
        assert(n == 1 && nres == 1 && args[0].tag == S);
        const char *name = (char *)B(r64(P(args)) + 0x18);
        Person *p = !strcmp(name, MAN) ? &world.man : &world.woman;
        assert(p == &world.man || !strcmp(name, WOMAN));
        world.finds++, res[0] = (Value){0, 0};
        if (!p->there) return true;
        u64 npc = table(0);
        set(npc, "owner", p->object, world.owner_tag ? world.owner_tag : 0x47), res[0] = (Value){npc, T};
        return true;
    }
    u64 kept = r64(th + 0x10) - 16;  // (the npc, where a collection sees it)
    assert(*B(kept + 8) == T);
    if (world.move_stack) { u64 to = mem(16 * 64); memcpy(B(to), B(stack), 16 * 64); w64(th + 0x10, r64(th + 0x10) - stack + to), w64(th + 0x28, to + 16 * 59), w64(th + 0x30, to), stack = to; }
    if (world.fails) return false;
    if (what == WHERE) {
        Person *p = args[0].v == world.man.object ? &world.man : &world.woman;
        assert(n == 1 && nres == 3 && args[0].tag == 0x47 && args[0].v == p->object);
        res[0] = val(p->x), res[1] = val(p->y), res[2] = val(p->z);
        if (world.pos_tag) res[2].tag = (u64)world.pos_tag;
        return true;
    }
    assert(what == PLACE && n == 5 && args[0].tag == T && args[0].v == r64(kept));
    if (world.place_fails) return false;
    Person *p = r64(P(rt_lua_find(args[0].v, "owner"))) == world.man.object ? &world.man : &world.woman;
    world.places++, p->x = num(args[1]), p->y = num(args[2]), p->z = num(args[3]), assert(num(args[4]) == 0.36);
    return true;
}
static u64 scripts(void) {  // the globals, and a thread
    u64 g = table(0), names = table(0), npcs = table(0), methods = table(0);
    set(names, "SC8A832BA93BDE809", str(MAN), S), set(names, "S6B0EE382CBAD6777", str(WOMAN), S);
    set(npcs, "S85408C520C8BD28D", FIND, 0x46), set(npcs, "S4355CF1BEE6A6A36", PLACE, 0x46), set(methods, "f750133BA", WHERE, 0x46);
    set(g, "C2B2312516D5F0A2E", names, T), set(g, "CDCBFD50A277E546D", npcs, T);
    world.man.object = mem(0x28), w64(world.man.object + 0x18, methods);
    world.woman.object = mem(0x28), w64(world.woman.object + 0x18, methods);
    L = mem(0x60), stack = mem(16 * 64), w64(L + 0x30, stack), w64(L + 0x10, stack + 32), w64(L + 0x28, stack + 16 * 59);
    return g;
}
static void frame(u64 g, u64 th) {
    u64 off = r64(th + 0x10) - r64(th + 0x30);
    rt_sv_cross_version_script(th, g);
    assert(r64(th + 0x10) - r64(th + 0x30) == off);  // (nothing left on the stack)
}
static const double BOTH_X = 3154.663, BOTH_Z = -2821.8, SPOT_X = 3155.6, SPOT_Z = -2824.2;
static void put(Person *p, double x, double z) { p->there = true, p->x = x, p->y = 150.297, p->z = z; }
static bool is_at(const Person *p, double x, double z) { return p->x > x - .01 && p->x < x + .01 && p->z > z - .01 && p->z < z + .01; }

static void test_person(void) {
    static const Fn AT = {258218, 15, 8};
    // off: each object says its own name, and there is nobody to look for
    unsetenv(FLAG), logs = 0;
    assert(heard(AT, MAN, WOMAN, WOMAN) && heard(AT, WOMAN, MAN, MAN) && heard(AT, MAN, MAN, MAN) && !rt_sv_cross_version_wants_scripts());
    setenv(FLAG, "1", 1);
    // on: this game's own person changes nothing; anybody else, anywhere else, another function: their own name
    assert(heard(AT, MAN, MAN, MAN) && heard(AT, WOMAN, WOMAN, WOMAN));
    assert(heard(AT, MAN, "event_npc_sub_018", "event_npc_sub_018") && heard(AT, "event_npc_sub_018", MAN, MAN) && heard(AT, MAN, WOMAN "2", WOMAN "2"));
    static const Fn OTHERS[] = {{258218, 15, 7}, {258218, 15, 9}, {258218, 14, 8}, {258217, 15, 8}, {140876, 176, 17}, {143111, 81, 1}};
    for (size_t i = 0; i < sizeof OTHERS / sizeof *OTHERS; i++) assert(heard(OTHERS[i], MAN, WOMAN, WOMAN));
    assert(heard_in(NAME, AT, MAN, NULL, 3) == 5 && !strcmp((char *)B(heard_in(NAME + 4, AT, MAN, WOMAN, S) + 0x18), WOMAN));
    assert(!logs && !rt_sv_cross_version_wants_scripts());

    for (int violet = 0; violet < 2; violet++) {
        const char *own = violet ? WOMAN : MAN, *other = violet ? MAN : WOMAN;
        u64 g = scripts(), th = L;
        Person *mine = violet ? &world.woman : &world.man, *theirs = violet ? &world.man : &world.woman;
        world.man.there = world.woman.there = false, world.finds = world.places = 0, logs = 0;
        assert(heard(AT, own, other, own) && rt_sv_cross_version_wants_scripts() && logs == 1);
        assert(heard(AT, own, other, own) && logs == 1);  // (said once)
        for (int i = 0; i < 100; i++) frame(g, th);       // (not loaded yet)
        put(theirs, BOTH_X, BOTH_Z), frame(g, th);        // (nor this game's person: who is where isn't known)
        theirs->there = false, put(mine, BOTH_X, BOTH_Z), frame(g, th);
        assert(!world.places && world.finds >= 100);
        put(theirs, BOTH_X, BOTH_Z), world.move_stack = violet, frame(g, th), world.move_stack = 0;
        assert(world.places == 1 && is_at(theirs, SPOT_X, SPOT_Z) && is_at(mine, BOTH_X, BOTH_Z) && logs == 2);
        double fx = SPOT_X - 3153.89, fz = SPOT_Z + 2823.3;
        assert(fx * fx + fz * fz > 1.5 * 1.5);            // (clear of the fountain)
        for (int i = 0; i < 20; i++) frame(g, th);
        assert(world.places == 1);                        // (there already)
        put(theirs, BOTH_X + .6, BOTH_Z), frame(g, th);
        assert(world.places == 2 && is_at(theirs, SPOT_X, SPOT_Z));  // (put back by the load, and pushed off the other: again)
        put(theirs, 3160, -2830), frame(g, th);
        assert(world.places == 2);                        // (an event's place: left alone)
        put(mine, 3160, -2830), frame(g, th);
        put(theirs, BOTH_X, BOTH_Z), frame(g, th);
        assert(world.places == 2);                        // (this game's person at neither spot: nobody is moved)
        put(mine, BOTH_X, BOTH_Z);

        // a save the other game has played with the option on: this game's person is on SPOT, and stays there
        put(mine, SPOT_X, SPOT_Z), frame(g, th);
        assert(world.places == 2 && is_at(theirs, BOTH_X, BOTH_Z));  // (the other where the map has them: nothing to do)
        put(theirs, SPOT_X, SPOT_Z), frame(g, th);
        assert(world.places == 3 && is_at(theirs, BOTH_X, BOTH_Z) && is_at(mine, SPOT_X, SPOT_Z));  // (saved in each other)
        put(mine, BOTH_X, BOTH_Z);

        world.fails = true, frame(g, th), world.fails = false;
        world.place_fails = true, logs = 0, frame(g, th), world.place_fails = false;
        world.pos_tag = 3, frame(g, th), world.pos_tag = 0;         // (a place that isn't three floats)
        world.owner_tag = 0x45, frame(g, th), world.owner_tag = 0;  // (an owner that is no object of the game's)
        assert(world.places == 3 && !logs);
        w64(th + 0x28, r64(th + 0x10)), frame(g, th);
        w64(th + 0x28, r64(th + 0x30) + 16 * 59);
        assert(world.places == 3);                        // (no room on the stack: not now)
        frame(table(0), th);                              // (the scripts aren't loaded)
        assert(world.places == 3);
        world.man.there = world.woman.there = false;
        for (int i = 0; i < 700; i++) frame(g, th);
        assert(!rt_sv_cross_version_wants_scripts() && world.finds < 1400);  // (not for ever)
        put(theirs, BOTH_X, BOTH_Z), put(mine, BOTH_X, BOTH_Z), frame(g, th);
        assert(world.places == 3);
        assert(heard(AT, own, other, own)), frame(g, th);  // (the place loaded again)
        assert(world.places == 4 && is_at(theirs, SPOT_X, SPOT_Z) && is_at(mine, BOTH_X, BOTH_Z));
        sv_cross_version_reset();
        assert(!rt_sv_cross_version_wants_scripts());
    }
    logs = 0;
}

// ---- Snacksworth's table: the solo marks, told as true to its reader and to nobody else
#define SNACKS "LARECOMP_SV_SNACK_LEGENDARIES"
static const Fn READER = {60398, 75, 56};
void sv_cross_version_reset(void);
static int told(Fn f, int tag, uint32_t n) {  // the getter's boolean, as the script gets it
    c_call(called(base(), f, 0), 0, tag);
    rt_sv_move_arrival(L, 0x7001234560ull, cci, n);
    return *B(result + 8);
}
static void test_snacks(void) {
    static const Fn A = {60398, 75, 56}, Bm = {60398, 75, 60};
    static const Fn OTHERS[] = {{60398, 75, 64}, {60398, 75, 68}, {60398, 75, 55}, {60398, 74, 56}, {60397, 75, 56}, {61040, 76, 56}};
    logs = 0;
    unsetenv(SNACKS), assert(told(A, 0x01, 1) == 0x01 && told(Bm, 0x01, 1) == 0x01);
    setenv(SNACKS, "0", 1), assert(told(A, 0x01, 1) == 0x01 && !logs);
    setenv(SNACKS, "1", 1);
    assert(told(A, 0x01, 1) == 0x11 && told(Bm, 0x01, 1) == 0x11 && logs == 1);
    assert(told(A, 0x11, 1) == 0x11 && logs == 1);  // (true already)
    for (size_t i = 0; i < sizeof OTHERS / sizeof *OTHERS; i++) assert(told(OTHERS[i], 0x01, 1) == 0x01);  // (the group marks too)
    assert(told(READER, 0x01, 0) == 0x01 && told(READER, 0x01, 2) == 0x01);
    assert(told(READER, 3, 1) == 3 && told(READER, 0, 1) == 0);  // (no boolean: not a mark)
    assert(logs == 1);
    setenv(SNACKS, "0", 1), assert(told(A, 0x01, 1) == 0x01);
    sv_cross_version_reset(), setenv(SNACKS, "1", 1), assert(told(A, 0x01, 1) == 0x11 && logs == 2);  // (said again in a new game)
    logs = 0;
}

int main(void) {
    test_snacks();
    unsetenv(SNACKS);
    test_person();
    unsetenv(FLAG);
    u64 man = event("sub_025", MAN), woman = event("sub_025", WOMAN);
    // off, however it is said: the game's own answer, in both games
    static const char *const OFF[] = {NULL, "", "0", "2", "true", "1 ", "01"};
    for (size_t i = 0; i < sizeof OFF / sizeof *OFF; i++) {
        if (OFF[i]) setenv(FLAG, OFF[i], 1); else unsetenv(FLAG);
        for (u64 own = 0; own < 2; own++) assert(asks(EXCHANGE, man, own) == own && asks(EXCHANGE, woman, own) == own);
    }
    // (the other groups' switches are not this one's)
    unsetenv(FLAG), setenv("LARECOMP_SV_VERSION_EXCLUSIVES", "1", 1), setenv("LARECOMP_SV_PARADOX_PAST", "1", 1), setenv("LARECOMP_SV_PARADOX_FUTURE", "1", 1);
    assert(asks(EXCHANGE, woman, 0) == 0 && asks(EXCHANGE, man, 1) == 1 && !logs);

    // on: the person decides, in both games, as often as asked
    setenv(FLAG, "1", 1);
    for (int k = 0; k < 3; k++)
        for (u64 own = 0; own < 2; own++) assert(asks(EXCHANGE, man, own) == 0 && asks(EXCHANGE, woman, own) == 1);
    assert(logs == 6);  // (only the answers changed)
    logs = 0;

    // on, and anybody else: the game's own
    static const Fn OTHERS[] = {
        {140876, 175, 17}, {140876, 177, 17}, {140875, 176, 17}, {140877, 176, 17},  // the exchange of another version, or a mod's
        {140876, 176, 16}, {140876, 176, 18}, {140876, 176, 0},                      // not where it asks
        {140598, 589, 5}, {140718, 21, 2}, {144946, 17, 3}, {30329, 240, 10}, {1, 1, 0},  // sub_018's functions, others that ask
    };
    for (size_t i = 0; i < sizeof OTHERS / sizeof *OTHERS; i++)
        for (u64 own = 0; own < 2; own++) assert(asks(OTHERS[i], man, own) == own && asks(OTHERS[i], woman, own) == own);
    // another way to the question
    for (u64 own = 0; own < 2; own++) {
        u64 self = own ? man : woman, ex = called(base(), EXCHANGE, self);
        const u64 WAYS[] = {
            ex,                                                             // asked directly
            called(ex, ASK2, 0), called(ex, ASK1, 0),                       // half the way
            called(called(ex, ASK2, 0), ASK1, 0),                           // the wrong way round
            called(called(called(ex, FILTER, 0), ASK1, 0), ASK2, 0),        // for a function the exchange called
            called(called(ex, (Fn){34069, 8, 2}, 0), ASK2, 0), called(called(ex, ASK1, 0), (Fn){34753, 6, 2}, 0),
            called(called(0, ASK1, 0), ASK2, 0),                            // nobody asked
            called(called(base(), ASK1, 0), ASK2, 0), base(), 0,
        };
        for (size_t i = 0; i < sizeof WAYS / sizeof *WAYS; i++) {
            c_call(WAYS[i], own, 3);
            rt_sv_move_arrival(L, VERSION, cci, 1);
            assert(r64(result) == own);
        }
        // a C function in between
        u64 c = called(ex, ASK1, 0);
        *B(c + 0x3e) = 2;
        c_call(called(c, ASK2, 0), own, 3), rt_sv_move_arrival(L, VERSION, cci, 1);
        assert(r64(result) == own);
        // a frame without a function, or with one that is no Lua closure (0x16: a light C function)
        c = called(ex, ASK1, 0);
        *B(r64(c) + 8) = 0x16;
        c_call(called(c, ASK2, 0), own, 3), rt_sv_move_arrival(L, VERSION, cci, 1);
        assert(r64(result) == own);
        w64(c, 0);
        c_call(called(c, ASK2, 0), own, 3), rt_sv_move_arrival(L, VERSION, cci, 1);
        assert(r64(result) == own);
        // another C function, another number of results
        u64 way = called(called(ex, ASK1, 0), ASK2, 0);
        c_call(way, own, 3), rt_sv_move_arrival(L, ROM_VERSION, cci, 1), assert(r64(result) == own);
        c_call(way, own, 3), rt_sv_move_arrival(L, VERSION, cci, 0), assert(r64(result) == own);
        c_call(way, own, 3), rt_sv_move_arrival(L, VERSION, cci, 2), assert(r64(result) == own);
        // an answer that isn't 0 or 1
        c_call(way, own, 0x13), rt_sv_move_arrival(L, VERSION, cci, 1), assert(r64(result) == own && *B(result + 8) == 0x13);
        c_call(way, 51, 3), rt_sv_move_arrival(L, VERSION, cci, 1), assert(r64(result) == 51);
        c_call(way, ~0ull, 3), rt_sv_move_arrival(L, VERSION, cci, 1), assert(r64(result) == ~0ull);
        c_call(way, own, 3), rt_sv_move_arrival(L, VERSION, cci, 1), assert(r64(result) == !own);  // (and the control)
    }
    assert(logs == 2);
    logs = 0;

    // on, the exchange, and an object that doesn't say who: the game's own
    u64 none = table(43), nobody = event("sub_025", NULL), number = event("sub_025", NULL), flat = event("sub_025", MAN), shorter = table(1);
    set(r64(r64(number + 0x10) + 16 * 17), "ownerName", 7, 3);
    item(flat, 18, 5, 3);
    const u64 ODD[] = {0, none, nobody, number, flat, shorter, event("sub_025", ""), event("sub_025", "Player"), event("sub_025", MAN "2"),
                       event("sub_018", MAN), event("sub_018", WOMAN), event("", WOMAN)};
    for (size_t i = 0; i < sizeof ODD / sizeof *ODD; i++)
        for (u64 own = 0; own < 2; own++) assert(asks(EXCHANGE, ODD[i], own) == own);
    assert(!logs);

    // the object's fields in the table's other part, and an array whose size is only a hint
    u64 h = table(1), by = table(0);
    set(by, "ownerName", str(WOMAN), S), hashed(h, 2, str("sub_025"), S), hashed(h, 18, by, T);
    assert(asks(EXCHANGE, h, 0) == 1 && asks(EXCHANGE, h, 1) == 1);
    u64 keys = table(1);  // (keys 2 and 18 that are floats' bits, not integers)
    hashed(keys, 2, str("sub_025"), S), hashed(keys, 18, by, T);
    for (u64 n = r64(keys + 0x18), i = 0; i < 2; i++, n += 24) *B(n + 9) = 0x13;
    assert(asks(EXCHANGE, keys, 0) == 0);
    u64 hint = event("sub_025", WOMAN);
    w32(hint + 0xc, 17), *B(hint + 0xa) = 0x80;
    assert(asks(EXCHANGE, hint, 0) == 1);
    *B(hint + 0xa) = 0;  // (17 is its size: no [18])
    assert(asks(EXCHANGE, hint, 0) == 0);

    // off again while the game runs
    setenv(FLAG, "0", 1);
    assert(asks(EXCHANGE, woman, 0) == 0 && asks(EXCHANGE, man, 1) == 1);
    puts("sv_cross_version: ok");
    return 0;
}
