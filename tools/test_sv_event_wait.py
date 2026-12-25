#!/usr/bin/env python3
"""runtime/hle/sv_event_wait.c on fake Lua structures, with the host's gcc: an event standing still is reported once at the
limit and once more at three times it, with the wait it is in and what isn't loaded; one that moves is not, "went on" is
said only after a report, a gap in the game's own running doesn't count, and 0 turns it off."""
import os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'runtime', 'hle', 'sv_event_wait.c')

RT_H = r'''#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct { uint64_t x[31], sp; } Cpu;
void rt_log(const char *fmt, ...);
#define LOG(...) rt_log(__VA_ARGS__)
uint64_t plat_now_ns(void);
Cpu *kernel_diag_cpu(bool *trusted);
void guest_call(Cpu *c, uint64_t f);
'''

HARNESS = r'''
#include "rt.h"
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
void rt_sv_event_wait(uint64_t L, uint64_t globals);
typedef struct { uint64_t v, tag; } LuaValue;
bool rt_lua_ask(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *res, int nres);
const uint8_t *rt_lua_find(uint64_t t, const char *name);
typedef uint64_t u64;
#define P(p) ((u64)(uintptr_t)(p))
#define B(a) ((uint8_t *)(uintptr_t)(a))
static char out[65536];
void rt_log(const char *fmt, ...) { va_list a; va_start(a, fmt); size_t n = strlen(out); vsnprintf(out + n, sizeof out - n, fmt, a); va_end(a); }
static u64 now;
uint64_t plat_now_ns(void) { return now; }
static uint8_t host[0x4000];
Cpu *kernel_diag_cpu(bool *t) { static Cpu c; c.sp = P(host + 0x3000); *t = true; return &c; }
static void w64(u64 a, u64 v) { memcpy(B(a), &v, 8); }
static void w32(u64 a, uint32_t v) { memcpy(B(a), &v, 4); }
static u64 r64(u64 a) { u64 v; memcpy(&v, B(a), 8); return v; }
static u64 mem(size_t n) { return P(calloc(1, n)); }
static u64 str(const char *s) { u64 t = mem(0x19 + strlen(s)); *B(t + 0xb) = (uint8_t)strlen(s); strcpy((char *)B(t + 0x18), s); return t; }
static u64 table(void) { u64 t = mem(0x38); *B(t + 0xb) = 4; w64(t + 0x18, mem(24 * 16)); return t; }
static u64 slot(u64 t) { u64 n = r64(t + 0x18); for (int i = 0; i < 16; i++, n += 24) if (!*B(n + 9)) return n; abort(); }
static void set(u64 t, const char *k, u64 v, int tag) { u64 n = slot(t); w64(n, v), *B(n + 8) = (uint8_t)tag, *B(n + 9) = 0x44, w64(n + 16, str(k)); }
static void seti(u64 t, u64 k, u64 v, int tag) { u64 n = slot(t); w64(n, v), *B(n + 8) = (uint8_t)tag, *B(n + 9) = 3, w64(n + 16, k); }
#define T 0x45
#define S 0x44
#define F 0x46
#define TH 0x48
const uint8_t *rt_lua_find(uint64_t t, const char *name) {
    for (u64 n = r64(t + 0x18), i = 0; i < 1ull << *B(t + 0xb); i++, n += 24)
        if (*B(n + 9) == 0x44 && !strcmp((char *)B(r64(n + 16) + 0x18), name)) return B(n);
    return NULL;
}
// a coroutine with one Lua function at line:pc, below a C one (yield); returns the thread, *pc_at its savedpc
static u64 co(uint32_t line, uint32_t size, uint32_t pc, u64 *ci_out, u64 reg1) {
    u64 th = mem(0x60), base = mem(0x40), lua = mem(0x40), c = mem(0x40), st = mem(16 * 8), cl = mem(0x20), p = mem(0x50), code = mem(4 * 200);
    w64(th + 0x20, c), w64(c + 0x10, lua), w64(lua + 0x10, base), *B(c + 0x3e) = 2;
    w64(lua, st), w64(st, cl), w64(cl + 0x18, p), w32(p + 0x2c, line), w32(p + 0x18, size), w64(p + 0x40, code);
    w64(st + 32, reg1), *B(st + 40) = T;
    w64(lua + 0x20, code + 4 * (pc + 1));
    *ci_out = lua;
    return th;
}
static void moves(u64 ci, int d) { w64(ci + 0x20, r64(ci + 0x20) + (u64)(int64_t)(4 * d)); }
// lua_pcallk: the "functions" are numbers. 1: the group's scene loaded? no; 2: nil? no; 3: active? yes; 4: ready? no; 5: position
void guest_call(Cpu *c, uint64_t f) {
    assert(f == 0x7000b5ddd0ull);
    u64 L = c->x[0], fn = r64(L + 0x10) - 16 * (c->x[1] + 1);
    int id = (int)r64(fn);
    if (id == 5) for (int i = 0; i < 3; i++) { double d = 10 * (i + 1); memcpy(B(fn + 16 * (u64)i), &d, 8); *B(fn + 16 * (u64)i + 8) = 0x13; }
    else *B(fn + 8) = id == 3 ? 0x11 : 0x01;
    c->x[0] = 0;
}
static u64 L, G;
static void run(double s) { for (double t = 0; t < s; t += 0.5) now += 500000000ull, rt_sv_event_wait(L, G); }
static int count(const char *s) { int n = 0; for (const char *p = out; (p = strstr(p, s)); p++) n++; return n; }
static u64 list(u64 item) { u64 l = table(), h = table(); set(h, "item", item, T), set(l, "h", h, T); return l; }
#define CHECK(c) do { if (!(c)) { printf("line %d: %s\n%s", __LINE__, #c, out); return 1; } } while (0)
int main(int argc, char **argv) {
    (void)argv;
    now = 1000000000000ull;
    L = mem(0x60); u64 stack = mem(16 * 64); w64(L + 0x30, stack), w64(L + 0x10, stack + 16); w64(L + 0x28, stack + 16 * 59);
    G = table();
    u64 cls = table(), mgr = table(), ev = table(), run_co = table(), scene = table(), scene_co = table(), ci_r, ci_s;
    set(G, "C4B092ECAC3E586CC", cls, T), set(cls, "SC8223E31D3163519", mgr, T);
    u64 queue = list(ev); seti(mgr, 1, queue, T), seti(mgr, 4, table(), T);
    seti(ev, 2, str("common_0142"), S), seti(ev, 4, run_co, T);
    set(scene, "coroutine", scene_co, T);
    seti(scene_co, 1, co(153018, 25, 20, &ci_s, 0), TH);
    seti(run_co, 1, co(9517, 155, 130, &ci_r, scene), TH);
    if (argc > 1) { run(300); CHECK(!*out); return 0; }  // (LARECOMP_SV_EVENT_WAIT=0)
    // moving: nothing, however long
    for (int i = 0; i < 100; i++) run(5), moves(ci_s, i & 1 ? 1 : -1);
    CHECK(!*out);
    // the scene stands still in a walk: at 20 s and 60 s, never again; then it goes on
    run(19); CHECK(!*out);
    now += 100000000000ull; run(1); CHECK(!*out);                   // the game itself stood still for 100 s
    run(3); CHECK(count("common_0142 has stood still") == 1 && strstr(out, "in its scene: waiting for a character's scripted walk"));
    CHECK(strstr(out, "scene 153018:20 | runner 9517:130 |"));
    run(200); CHECK(count("has stood still") == 2);
    moves(ci_s, 1); run(1); CHECK(count("went on") == 1);
    // after the scene, the wait for the next events' objects: what isn't there, by name
    out[0] = 0;
    u64 maps = table(), group = table(), info = table(), proto = table(), pcls = table();
    set(G, "C8568A4DA5C1FB1A5", maps, T), set(maps, "S73185C5E274F94E6", list(group), T);
    set(info, "id", str("common_0150"), S), seti(group, 5, info, T);
    set(G, "C95E5A9CFD0930A64", pcls, T), set(pcls, "prototype", proto, T), set(proto, "FC1EF057EF6AC885C", 1, F);
    u64 ocls = table(), om = table(), od = table(), oh = table(), kind = table(), item = table(), obj = mem(0x28), mt = table(), nilc = table();
    set(G, "C89BAED6B1B88D61D", ocls, T), set(ocls, "S264F26F6894F3392", om, T), seti(om, 4, od, T), set(od, "h", oh, T), set(oh, "k", kind, T);
    set(kind, "list", list(item), T), set(item, "obj", obj, 0x47), set(item, "name", str("oldman"), S), w64(obj + 0x18, mt);
    set(G, "c016374C1", nilc, T), set(nilc, "f4555D276", 2, F);
    set(mt, "fCEC85AEA", 3, F), set(mt, "f9D8BC178", 4, F), set(mt, "f7360ED03", 5, F);
    w64(r64(run_co + 0x18), co(9796, 37, 34, &ci_r, 0));
    u64 top = r64(L + 0x10);
    run(22);
    CHECK(strstr(out, "not in its scene (before it, or after): waiting for the next events' objects") && strstr(out, "scene - | runner 9796:34"));
    CHECK(strstr(out, "not loaded: the scene of common_0150") && strstr(out, "not ready: object oldman at 10 20 30"));
    CHECK(r64(L + 0x10) == top);                                    // the scripts' stack is left as it was
    // a question that has no room on the stack isn't asked (a function and one argument: 32 bytes up to L->stack_last)
    const uint8_t *yes = rt_lua_find(mt, "fCEC85AEA");
    LuaValue me = {obj, 0x47}, r;
    u64 last = r64(L + 0x28);
    w64(L + 0x28, top + 16), w64(top, 77); CHECK(!rt_lua_ask(L, yes, &me, 1, &r, 1) && r64(L + 0x10) == top && r64(top) == 77);
    w64(L + 0x28, top + 32); CHECK(rt_lua_ask(L, yes, &me, 1, &r, 1) && r64(L + 0x10) == top);
    w64(L + 0x28, last);
    // the event ends: it went on, and an empty queue is never reported
    w64(r64(queue + 0x18), 0), *B(r64(queue + 0x18) + 8) = 0;
    out[0] = 0; run(300); CHECK(count("went on") == 1 && !strstr(out, "stood"));
    return 0;
}
'''


def main():
    with tempfile.TemporaryDirectory() as tmp:
        os.makedirs(os.path.join(tmp, 'hle'))
        shutil.copy(SRC, os.path.join(tmp, 'hle', 'sv_event_wait.c'))
        open(os.path.join(tmp, 'rt.h'), 'w').write(RT_H)
        open(os.path.join(tmp, 'hle.h'), 'w').write('#pragma once\n')
        open(os.path.join(tmp, 'harness.c'), 'w').write(HARNESS)
        exe = os.path.join(tmp, 't')
        subprocess.check_call(['gcc', '-O1', '-g', '-Wall', '-Wextra', '-Werror', *os.environ.get('TEST_CFLAGS', '').split(), '-o', exe,
                               os.path.join(tmp, 'hle', 'sv_event_wait.c'), os.path.join(tmp, 'harness.c')])
        env = {k: v for k, v in os.environ.items() if k != 'LARECOMP_SV_EVENT_WAIT'}
        env['ASAN_OPTIONS'] = 'detect_leaks=0'
        subprocess.check_call([exe], env=env)
        subprocess.check_call([exe, 'off'], env=dict(env, LARECOMP_SV_EVENT_WAIT='0'))
    print('all ok')


if __name__ == '__main__':
    sys.exit(main())
