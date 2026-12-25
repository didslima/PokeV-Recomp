// Pokémon Scarlet / Violet 4.0.0: what a story event is waiting for when it stands still, in the log ([event] lines).
//
// The scripts' events wait in loops without a time limit ("while not done: yield"). When what they wait for never comes,
// nothing is wrong to see in a log: the game draws on at 60 fps and the player just can't move (issue #108; a player's
// report of 2026-12-24, stuck at the end of common_0142 in Inlet Grotto). So an event standing at the same place in its
// scripts for WAIT_S seconds writes, once, its name, where each of its two coroutines stands and, for the waits known
// below, what hasn't come. Once more at three times that, and a line when it goes on. A dialogue left open does it too
// (nothing tells the two apart here: "went on" does). Only to be read: nothing of the game's is changed or hurried.
//
// The event manager, C4B092ECAC3E586CC.SC8223E31D3163519: [1] the queue of events, [4] those running beside it, lists of
// { h = { item, next } }. An event: [2] its name, [4] the coroutine that runs it ([1] the thread). [5] is the queue of its scenes,
// but one is taken out of it before it plays: the playing scene is only in a register of the function playing it. LARECOMP_SV_EVENT_WAIT=<s>: the seconds (default 20); 0: off.
#include "../hle.h"
#include "../rt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WAIT_S 20
#define REPORTS_MAX 60           // (a session's, for waits not known: mostly dialogues left open)
#define LUA_PCALLK 0x7000b5ddd0ull  // (as sv_prologue.c)

const uint8_t *rt_lua_find(uint64_t t, const char *name);  // framepace.c: t.name, its value first and the value's tag at +8
typedef struct { uint64_t v, tag; } LuaValue;

static uint64_t rd64(uint64_t a) { return *(const uint64_t *)(uintptr_t)a; }
static uint32_t rd32(uint64_t a) { return *(const uint32_t *)(uintptr_t)a; }
static uint64_t as_table(const uint8_t *v) { return v && (v[8] & 0x0f) == 5 ? rd64((uint64_t)(uintptr_t)v) : 0; }
static uint64_t field(uint64_t t, const char *name) { return t ? as_table(rt_lua_find(t, name)) : 0; }
static const char *as_text(const uint8_t *v) { return v && (v[8] & 0x0f) == 4 ? (const char *)(uintptr_t)(rd64((uint64_t)(uintptr_t)v) + 0x18) : NULL; }
// t[i], in either part of the table (Table: lsizenode 0xb, alimit 0xc, array 0x10, node 0x18; an integer key's tag is 3)
static const uint8_t *at(uint64_t t, uint64_t i) {
    if (!t) return NULL;
    if (i - 1 < rd32(t + 0xc)) return (const uint8_t *)(uintptr_t)(rd64(t + 0x10) + 16 * (i - 1));
    uint64_t node = rd64(t + 0x18), n = 1ull << *(const uint8_t *)(uintptr_t)(t + 0xb);
    for (uint64_t k = 0; k < n; k++)
        if (*(const uint8_t *)(uintptr_t)(node + 24 * k + 9) == 3 && rd64(node + 24 * k + 16) == i) return (const uint8_t *)(uintptr_t)(node + 24 * k);
    return NULL;
}
static uint64_t as_thread(const uint8_t *v) { return v && (v[8] & 0x0f) == 8 ? rd64((uint64_t)(uintptr_t)v) : 0; }

// The waits known, by the function's line in the script library and its length (a function of another version is another)
enum { W_OTHER, W_LOAD };
static const struct { uint32_t line, size, pc0, pc1; int kind; const char *what; } KNOWN[] = {
    {153018, 25, 0, 24, W_OTHER, "a character's scripted walk (issue #108's action)"},
    {145599, 25, 0, 24, W_OTHER, "the scene's camera move"},
    {34288, 26, 0, 25, W_OTHER, "a condition of the scene's"},
    {9919, 95, 26, 35, W_OTHER, "the map icons' view to close"},
    {9863, 115, 83, 92, W_LOAD, "the event's own objects, before its scene"},
    {9796, 37, 27, 36, W_LOAD, "the next events' objects"},
    {9962, 64, 27, 35, W_LOAD, "the event's own objects"},
    {9962, 64, 52, 60, W_LOAD, "the next events' objects"},
    {52436, 24, 4, 13, W_LOAD, "the map's objects"},
    {52922, 143, 127, 136, W_LOAD, "the map's objects"},
};
// Where a coroutine stands: each Lua function's line and pc, innermost first, into out; *sum: the same as a number.
// (lua_State: ci 0x20. CallInfo: func 0, previous 0x10, savedpc 0x20, callstatus 0x3e, bit 1 a C function. LClosure:
// proto 0x18. Proto: sizecode 0x18, linedefined 0x2c, code 0x40)
// *scene: the coroutine of the scene being played, when T plays one (line 9517's loop at pc 22..135: register 1 is the
// scene, its .coroutine[1] the thread)
static int stands(uint64_t T, char *out, size_t cap, uint64_t *sum, uint64_t *scene) {
    int known = -1, depth = 0;
    size_t n = 0;
    if (cap) out[0] = 0;
    for (uint64_t ci = rd64(T + 0x20); ci && depth < 24; ci = rd64(ci + 0x10), depth++) {
        if (!rd64(ci + 0x10)) break;  // (the coroutine's base)
        if (*(const uint16_t *)(uintptr_t)(ci + 0x3e) & 2) continue;
        uint64_t p = rd64(rd64(rd64(ci)) + 0x18);
        uint32_t line = rd32(p + 0x2c), size = rd32(p + 0x18), pc = (uint32_t)((int64_t)(rd64(ci + 0x20) - rd64(p + 0x40)) / 4 - 1);
        if (scene && line == 9517 && size == 155 && pc >= 22 && pc <= 135)
            *scene = as_thread(at(field(as_table((const uint8_t *)(uintptr_t)(rd64(ci) + 16 * 2)), "coroutine"), 1));
        *sum = (*sum ^ line) * 0x100000001b3ull, *sum = (*sum ^ pc) * 0x100000001b3ull;
        for (int k = 0; known < 0 && k < (int)(sizeof KNOWN / sizeof *KNOWN); k++)
            if (KNOWN[k].line == line && KNOWN[k].size == size && pc >= KNOWN[k].pc0 && pc <= KNOWN[k].pc1) known = k;
        if (n < cap) n += (size_t)snprintf(out + n, cap - n, "%s%u:%u", n ? " < " : "", line, pc);
    }
    return known;
}

// f(args...) with up to 3 results, as sv_prologue.c's lua_run; false: an error in the script
bool rt_lua_ask(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *res, int nres) {  // (sv_cross_version.c too)
    if (!f || (f[8] & 0x0f) != 6) return false;
    if (rd64(L + 0x28) < rd64(L + 0x10) + 16 * (uint64_t)(n + 1)) return false;  // (no room for them: L->stack_last, L->top)
    bool trusted = false;
    Cpu *c = kernel_diag_cpu(&trusted), *mine = trusted ? malloc(sizeof(Cpu)) : NULL;
    if (!mine) return false;
    memcpy(mine, c, sizeof *mine);
    mine->sp = (c->sp - 0x1000) & ~15ull;
    uint64_t *top = (uint64_t *)(uintptr_t)(L + 0x10), was = *top, stack = rd64(L + 0x30);
    memcpy((void *)(uintptr_t)was, f, 9);
    for (int i = 0; i < n; i++) memcpy((void *)(uintptr_t)(was + 16 * (uint64_t)(i + 1)), &args[i], 9);
    *top = was + 16 * (uint64_t)(n + 1);
    mine->x[0] = L, mine->x[1] = (uint64_t)n, mine->x[2] = (uint64_t)nres;
    for (int i = 3; i < 6; i++) mine->x[i] = 0;
    guest_call(mine, LUA_PCALLK);
    bool ok = !(uint32_t)mine->x[0];
    was = was - stack + rd64(L + 0x30);  // (the stack may have been moved)
    memset(res, 0, sizeof *res * (size_t)nres);
    for (int i = 0; ok && i < nres; i++) memcpy(&res[i], (const void *)(uintptr_t)(was + 16 * (uint64_t)i), 9);
    *top = was;
    free(mine);
    return ok;
}
// self:name(), a yes or no: 1, 0, or -1 with no answer. A native object's methods are in its metatable (Udata: 0x18)
static int asks(uint64_t L, uint64_t methods, const uint8_t *self, const char *name) {
    LuaValue me = {rd64((uint64_t)(uintptr_t)self), self[8]}, r;
    const uint8_t *f = methods ? rt_lua_find(methods, name) : NULL;
    if (!rt_lua_ask(L, f, &me, 1, &r, 1) || (r.tag & 0x0f) != 1) return -1;
    return (r.tag & 0xff) == 0x11;
}

// What hasn't loaded, as the wait itself looks (C8568A4DA5C1FB1A5.S7037396A9C04F588, line 144156): the scenes of the events'
// objects, then every active object near the player (C89BAED6B1B88D61D's F6B406FEDAC98DC75, line 143174)
static void report_loads(uint64_t L, uint64_t globals) {
    int said = 0;
    uint64_t groups = field(field(field(globals, "C8568A4DA5C1FB1A5"), "S73185C5E274F94E6"), "h");
    uint64_t group_methods = field(field(globals, "C95E5A9CFD0930A64"), "prototype");
    for (int i = 0; groups && i < 256; i++, groups = field(groups, "next")) {
        const uint8_t *item = rt_lua_find(groups, "item");
        if (!as_table(item) || asks(L, group_methods, item, "FC1EF057EF6AC885C") != 0) continue;
        const char *id = as_text(rt_lua_find(as_table(at(as_table(item), 5)), "id"));
        if (said++ < 6) LOG("[event]   not loaded: the scene of %s\n", id ? id : "?");
    }
    uint64_t objects = field(field(globals, "C89BAED6B1B88D61D"), "S264F26F6894F3392"), h = field(as_table(at(objects, 4)), "h");
    const uint8_t *is_nil = rt_lua_find(field(globals, "c016374C1"), "f4555D276");
    int looked = 0;
    for (uint64_t k = 0, n = h ? 1ull << *(const uint8_t *)(uintptr_t)(h + 0xb) : 0; k < n; k++) {
        uint64_t l = field(field(as_table((const uint8_t *)(uintptr_t)(rd64(h + 0x18) + 24 * k)), "list"), "h");
        for (int i = 0; l && i < 512; i++, l = field(l, "next")) {
            uint64_t item = field(l, "item");
            const uint8_t *obj = item ? rt_lua_find(item, "obj") : NULL;
            if (!obj || (obj[8] & 0x3f) != 7) continue;
            LuaValue args[2] = {{rd64((uint64_t)(uintptr_t)obj), obj[8]}, {0, 0}}, r[3];
            if (!rt_lua_ask(L, is_nil, args, 2, r, 1) || (r[0].tag & 0xff) == 0x11) continue;
            uint64_t methods = rd64(args[0].v + 0x18);
            looked++;
            if (asks(L, methods, obj, "fCEC85AEA") != 1 || asks(L, methods, obj, "f9D8BC178") != 0) continue;
            double at_[3] = {0};
            if (rt_lua_ask(L, rt_lua_find(methods, "f7360ED03"), args, 1, r, 3))
                for (int j = 0; j < 3; j++) if (r[j].tag == 0x13) memcpy(&at_[j], &r[j].v, 8);
            const char *name = as_text(rt_lua_find(item, "name"));
            if (said++ < 12) LOG("[event]   not ready: object %s at %.0f %.0f %.0f\n", name ? name : "?", at_[0], at_[1], at_[2]);
        }
    }
    if (!said) LOG("[event]   nothing is missing now (%d objects looked at)\n", looked);
}

static void names(uint64_t list, char *out, size_t cap) {
    size_t n = 0;
    out[0] = 0;
    uint64_t h = field(list, "h");
    for (int i = 0; h && i < 8 && n < cap; i++, h = field(h, "next")) {
        const char *s = as_text(at(field(h, "item"), 2));
        n += (size_t)snprintf(out + n, cap - n, "%s%s", n ? ", " : "", s ? s : "?");
    }
}

// From rt_sv_lua_call (framepace.c), on the scripts' thread, every 32 frames
void rt_sv_event_wait(uint64_t L, uint64_t globals) {
    static int wait_s = -1, reports;
    static uint64_t stood, since, last;  // (where the event stood, since when; the last look)
    static int told;
    if (wait_s < 0) {
        const char *e = getenv("LARECOMP_SV_EVENT_WAIT");
        wait_s = e ? atoi(e) : WAIT_S;
        if (wait_s < 0) wait_s = 0;
    }
    if (!wait_s) return;
    uint64_t now = plat_now_ns(), mgr = field(field(globals, "C4B092ECAC3E586CC"), "SC8223E31D3163519");
    uint64_t event = field(field(as_table(at(mgr, 1)), "h"), "item");
    uint64_t sum = event ? 0xcbf29ce484222325ull ^ event : 0;
    char runner[400], scene[400];
    runner[0] = scene[0] = 0;
    int known = -1;
    if (event) {
        uint64_t T = as_thread(at(as_table(at(event, 4)), 1)), playing = 0;
        if (T) known = stands(T, runner, sizeof runner, &sum, &playing);
        int k = playing ? stands(playing, scene, sizeof scene, &sum, NULL) : -1;
        if (k >= 0) known = k;
    }
    if (last && now - last > 2000000000ull) since += now - last;  // (the game stood still, not the event)
    last = now;
    if (sum != stood) {
        if (told) LOG("[event] went on after %d s\n", (int)((now - since) / 1000000000ull));
        stood = sum, since = now, told = 0;
        return;
    }
    if (!event || told >= 2 || now - since < (uint64_t)wait_s * (told ? 3 : 1) * 1000000000ull || (known < 0 && reports >= REPORTS_MAX)) return;
    told++, reports += known < 0;
    char beside[300];
    names(as_table(at(mgr, 4)), beside, sizeof beside);
    const char *name = as_text(at(event, 2));
    LOG("[event] %s has stood still for %d s, %s: waiting for %s\n", name ? name : "?", (int)((now - since) / 1000000000ull),
        scene[0] ? "in its scene" : "not in its scene (before it, or after)", known >= 0 ? KNOWN[known].what : "something not known here (or the player)");
    LOG("[event]   scene %s | runner %s | beside it: %s\n", scene[0] ? scene : "-", runner[0] ? runner : "-", beside[0] ? beside : "-");
    if (known >= 0 && KNOWN[known].kind == W_LOAD) report_loads(L, globals);
}
