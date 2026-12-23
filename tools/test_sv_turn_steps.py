#!/usr/bin/env python3
"""Unit tests for rt_sv_lua_steps() in runtime/hle/framepace.c: the scripts' fixed 1/30 s smoothing at 60 fps."""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

TEST_C_HEADER = r'''
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENV(k) getenv(k)
#define LOG(...) ((void)0)

static uint64_t g_frame_dt_ns = 16666667;
static bool g_60 = true;
static bool rt_pla_is_60fps(void) { return g_60; }
'''

TEST_C_MAIN = r'''
typedef struct {
    uint8_t L[0x40], ci[0x30], caller_ci[0x30], caller_closure[0x30], caller_proto[0x60], proto[0x60];
    uint8_t caller_func[16], func[16 * 5];  // (the function, then arguments 1..4: current, target, k, n)
} Call;

static void put64(uint8_t *p, const void *v) { uint64_t a = (uint64_t)(uintptr_t)v; memcpy(p, &a, 8); }
static void make(Call *c, const uint32_t *code, int size, double k, int64_t n, int caller_line, int caller_size) {
    memset(c, 0, sizeof *c);
    memcpy(c->proto + 0x18, &size, 4);
    put64(c->proto + 0x40, code);
    memcpy(c->func + 16 * 3, &k, 8), c->func[16 * 3 + 8] = 0x13;
    memcpy(c->func + 16 * 4, &n, 8), c->func[16 * 4 + 8] = 0x03;
    put64(c->L + 0x20, c->ci), put64(c->ci, c->func), put64(c->ci + 0x10, c->caller_ci);
    put64(c->caller_ci, c->caller_func), put64(c->caller_func, c->caller_closure), c->caller_func[8] = 0x46;
    put64(c->caller_closure + 0x18, c->caller_proto);
    memcpy(c->caller_proto + 0x2c, &caller_line, 4), memcpy(c->caller_proto + 0x18, &caller_size, 4);
}
static void run(Call *c) {
    rt_sv_lua_steps((uint64_t)(uintptr_t)c->L, (uint64_t)(uintptr_t)c->proto, (uint64_t)(uintptr_t)c->func);
}
static double k_of(const Call *c) { double k; memcpy(&k, c->func + 16 * 3, 8); return k; }
static int64_t n_of(const Call *c) { int64_t n; memcpy(&n, c->func + 16 * 4, 8); assert(c->func[16 * 4 + 8] == 0x03); return n; }
static bool same(const Call *c, double k, int64_t n) { return k_of(c) == k && n_of(c) == n; }

int main(void) {
    const char *e = getenv("LARECOMP_SV_LUA_STEPS"), *d = getenv("LARECOMP_SV_LUA_DT");
    bool on = (!e || atoi(e)) && (!d || atoi(d));
    const struct { const uint32_t *code; int size; } h[3] = {
        {g_sv_step_turn, 16}, {g_sv_step_num, 15}, {g_sv_step_vec, 40}};
    Call c;
    if (!on) {
        for (int i = 0; i < 3; i++) make(&c, h[i].code, h[i].size, 0.3, 0, 1, 1), run(&c), assert(same(&c, 0.3, 0));
        printf("PASS: sv turn steps (off)\n");
        return 0;
    }
    for (int i = 0; i < 3; i++) {
        // two frames of 1/60 s, handed 0 and 1 steps: each moves, and together as far as the one 1/30 s step
        double cur = 0, was = 0;
        for (int f = 0; f < 2; f++) {
            make(&c, h[i].code, h[i].size, 0.3, f, 1, 1), run(&c);
            assert(n_of(&c) == 1);
            cur += (1 - cur) * k_of(&c);
            assert(cur > was), was = cur;
        }
        assert(fabs(cur - 0.3) < 1e-6);
        // a k of 1 jumps to the target, every frame
        make(&c, h[i].code, h[i].size, 1.0, 0, 1, 1), run(&c), assert(same(&c, 1.0, 1));
        // no smoothing at all: left alone
        make(&c, h[i].code, h[i].size, 0.0, 0, 1, 1), run(&c), assert(same(&c, 0.0, 0));
    }
    // frame times from 60 to 20 fps (fast forward's 33 and 50 ms steps too): the same approach in the same time
    const double ms[] = {16.666667, 20, 25, 33.333333, 50};
    for (int i = 0; i < 5; i++) {
        g_frame_dt_ns = (uint64_t)(ms[i] * 1e6);
        make(&c, g_sv_step_num, 15, 0.3, 1, 1, 1), run(&c);
        assert(fabs(1 - k_of(&c) - pow(0.7, ms[i] * 30 / 1000)) < 1e-6 && n_of(&c) == 1);
    }
    g_frame_dt_ns = 16666667;
    // 30 fps mode: untouched
    g_60 = false, make(&c, g_sv_step_num, 15, 0.3, 1, 1, 1), run(&c), assert(same(&c, 0.3, 1)), g_60 = true;
    // before the first frame time: untouched
    g_frame_dt_ns = 0, make(&c, g_sv_step_num, 15, 0.3, 1, 1, 1), run(&c), assert(same(&c, 0.3, 1)), g_frame_dt_ns = 16666667;
    // another function, of the same length or not: untouched
    uint32_t other[15];
    memcpy(other, g_sv_step_num, sizeof other), other[7] ^= 1;
    make(&c, other, 15, 0.3, 2, 1, 1), run(&c), assert(same(&c, 0.3, 2));
    make(&c, g_sv_step_num, 14, 0.3, 2, 1, 1), run(&c), assert(same(&c, 0.3, 2));
    // arguments that aren't numbers: untouched
    make(&c, g_sv_step_num, 15, 0.3, 2, 1, 1), c.func[16 * 3 + 8] = 5, run(&c), assert(same(&c, 0.3, 2));
    // the vector helper from the indoor camera's update (its k is already the frame's): untouched
    make(&c, g_sv_step_vec, 40, 0.3, 1, 279349, 243), run(&c), assert(same(&c, 0.3, 1));
    printf("PASS: sv turn steps\n");
    return 0;
}
'''


def main():
    if os.name == "nt":
        return
    cc = os.environ.get("CC") or shutil.which("clang") or shutil.which("gcc")
    assert cc, "No C compiler found"
    text = (ROOT / "runtime" / "hle" / "framepace.c").read_text(encoding="utf-8")
    a = text.find("static const uint32_t g_sv_step_turn[")
    b = text.find("// Scarlet / Violet's sequence players", a)
    assert a != -1 and b != -1

    with tempfile.TemporaryDirectory() as tmp:
        src, exe = Path(tmp) / "test_sv_turn_steps.c", Path(tmp) / "test_sv_turn_steps"
        src.write_text(TEST_C_HEADER + "\n" + text[a:b] + "\n" + TEST_C_MAIN, encoding="utf-8")
        subprocess.run(shlex.split(cc) + ["-std=gnu11", "-O2", "-Wall", "-Wextra", str(src), "-lm", "-o", str(exe)],
                       cwd=ROOT, check=True)
        for env in ({}, {"LARECOMP_SV_LUA_STEPS": "0"}, {"LARECOMP_SV_LUA_DT": "0"}):
            subprocess.run([str(exe)], cwd=ROOT, env={**os.environ, **env}, check=True)


if __name__ == "__main__":
    main()
