"""A mod's own code (runtime/sv_plugin.c, tools/sv_patches.py; docs/COMPASS.md), without any game or mod file:
- the sites the generated game code asks at and the ones the runtime accepts are the same lists, of the same kind
- hooks: replaced function, original through the trampoline, a hook set again, registers around an inline hook
- which mod's plugin runs: order, per-game switches, a mod without romfs, unknown plugins; the others' files left out
"""
import os
import platform
import re
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / 'tools'))

C = r'''
#include <assert.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include "gamebuild.h"
#include "gamelib.h"
#include "rt.h"
#include "settings.h"
#include "sv_plugin.h"

Settings g_settings = {.exp_share = true};
static bool g_nuz_strict;
bool rt_sv_nuzlocke_rule(int rule) { (void)rule; return g_nuz_strict; }
bool rt_sv_exp_share_enabled(void);
static uint32_t g_mult = 100, g_exp;  // the XP multiplier (hle/sv_exp_mult.c), and what the "game" writes to the out
uint32_t rt_sv_exp_mult(void) { return g_mult; }
uint32_t rt_sv_exp_scaled(uint32_t v, uint32_t percent) { return (uint32_t)((uint64_t)v * percent / 100); }
void settings_load(void) {}
bool settings_list_has(const char *list, const char *name) {
    size_t n = strlen(name);
    for (const char *p = list; *p;) {
        const char *b = strchr(p, '|');
        size_t k = b ? (size_t)(b - p) : strlen(p);
        if (k == n && !strncmp(p, name, n)) return true;
        if (!b) break;
        p = b + 1;
    }
    return false;
}
const char *gamelib_id(void) { return "testid"; }
void rt_fatal_trace(void) { abort(); }
void rt_fatal_msg(const char *fmt, ...) { abort(); }
static const uint64_t one = 1;
static GameLibModule mod1 = {"subsdk9", NULL, NULL, &one};
static GameLibTables tabs = {GAMELIB_ABI, "x", 1, &mod1};
static bool open_ok = true;
const GameLibTables *gamelib_open_plugin(const char *p, const char *want, char *why, size_t n) {
    (void)p, (void)want;
    if (!open_ok) snprintf(why, n, "bad");
    return open_ok ? &tabs : NULL;
}
bool rt_sv_plugin_entry(Cpu *, uint64_t);
bool rt_sv_plugin_inline(Cpu *, uint64_t);
void rt_sv_plugin_hook(Cpu *);
void rt_sv_plugin_hook_inline(Cpu *);

#define SITE (MAIN_BASE + 0x1781ce8)
#define INL (MAIN_BASE + 0x1141ba0)
#define CB 0x700b008610ull
#define CB2 0x700b009370ull
#define CBI 0x700b008930ull
static struct { uint64_t a; HostFn f; } fns[32];
static int nf;
static void fn(uint64_t a, HostFn f) { fns[nf].a = a, fns[nf++].f = f; }
uint64_t hle_register(const char *name, HostFn f) {
    (void)name;
    for (int i = 0; i < nf; i++) if (fns[i].f == f) return fns[i].a;
    fn(HLE_BASE + 16 * nf, f);
    return fns[nf - 1].a;
}
void rt_dispatch(Cpu *c) {
    for (int i = 0; i < nf; i++) if (fns[i].a == c->pc) { fns[i].f(c); return; }
    abort();
}
void guest_call(Cpu *c, uint64_t a) { uint64_t lr = c->x[30]; c->x[30] = 0; c->pc = a; rt_dispatch(c); c->x[30] = lr; }

static int originals, depth;
static uint64_t tramp;
static void game_fn(Cpu *c) {  // as generated: the hook first, then the function
    if (rt_sv_plugin_entry(c, SITE)) return;
    originals++;
    if (g_exp) { ST32(c->x[1], g_exp); c->x[1] = 0; }  // (x1: not the callee's to keep)
    if (depth-- > 0) { c->pc = SITE; rt_dispatch(c); }  // (a recursive call goes through the hook again)
    c->x[0] += 1;
}
static int calls;
static void cb(Cpu *c) { calls++; c->x[0] *= 10; c->pc = tramp; rt_dispatch(c); c->x[0] += 5; }
static void cb_no_original(Cpu *c) { calls++; c->x[0] = 77; }
static void cb_inline(Cpu *c) {
    calls++;
    assert(c->x[0] == c->sp && LD64(c->x[0] + 8 * 21) == 1021 && LD64(c->x[0] + 8 * 30) == 1030);
    ST64(c->x[0], 0);
    for (int i = 1; i < 31; i++) c->x[i] = 9;
    c->nzcv = 9;
    memset(c->v, 9, sizeof c->v);
}

int main(void) {
    static Cpu cpu;
    Cpu *c = &cpu;
    char name[256];
    // which mod
    assert(sv_plugin_mod("violet", name, sizeof name) && !strcmp(name, "A"));
    strcpy(g_settings.mods_order, "Plain|B|A");
    assert(sv_plugin_mod("violet", name, sizeof name) && !strcmp(name, "B"));
    strcpy(g_settings.mods_violet_off, "B");
    assert(sv_plugin_mod("violet", name, sizeof name) && !strcmp(name, "A"));
    assert(sv_plugin_mod("scarlet", name, sizeof name) && !strcmp(name, "B"));
    strcpy(g_settings.mods_off, "A|B");
    assert(!sv_plugin_mod("violet", name, sizeof name) && sv_plugin_ready("violet"));
    sv_plugin_boot("violet");
    assert(!sv_plugin_nso() && !sv_plugin_module() && sv_plugin_blocks("A") && !sv_plugin_blocks("Plain") && !sv_plugin_blocks("Unknown"));
    g_settings.mods_off[0] = 0;
    // not built yet: not ready, and its files are left out
    assert(!sv_plugin_ready("violet"));
    sv_plugin_boot("violet");
    assert(!sv_plugin_nso() && sv_plugin_blocks("A"));
    char lib[600], id[200];
    assert(sv_plugin_lib("mods/A/exefs/subsdk9", lib, sizeof lib, id, sizeof id) && !strcmp(id, "testid-P3933A374B51F6581"));
    mkdir("cache", 0755), mkdir("cache/plugins", 0755);
    fclose(fopen(lib, "wb"));
    assert(sv_plugin_ready("violet"));
    // a damaged library: removed, so that it is built again
    open_ok = false;
    sv_plugin_boot("violet");
    assert(!sv_plugin_nso() && !sv_plugin_ready("violet"));
    open_ok = true;
    fclose(fopen(lib, "wb"));
    sv_plugin_boot("violet");
    assert(!strcmp(sv_plugin_nso(), "mods/A/exefs/subsdk9") && !sv_plugin_blocks("A") && sv_plugin_blocks("B"));

    // hooks
    fn(SITE, game_fn), fn(CB, cb), fn(CB2, cb_no_original), fn(CBI, cb_inline);
    c->x[0] = 1, c->pc = SITE;
    rt_dispatch(c);
    assert(c->x[0] == 2 && originals == 1);  // (none yet)
    c->x[0] = SITE, c->x[1] = CB, c->x[2] = 1;
    rt_sv_plugin_hook(c);
    tramp = c->x[0];
    assert(tramp >= HLE_BASE);
    c->x[0] = 1, c->pc = SITE;
    rt_dispatch(c);
    assert(calls == 1 && originals == 2 && c->x[0] == 16);  // (1 * 10, + 1 by the original, + 5)
    depth = 1, c->x[0] = 1, c->pc = SITE;
    rt_dispatch(c);
    assert(calls == 3 && originals == 4 && c->x[0] == (10 * 10 + 1 + 5) + 1 + 5);
    c->x[0] = SITE, c->x[1] = CB2, c->x[2] = 1;  // (hooked again: the new one alone)
    rt_sv_plugin_hook(c);
    c->x[0] = 1, c->pc = SITE;
    rt_dispatch(c);
    assert(c->x[0] == 77 && calls == 4 && originals == 4);

    void *m = mmap(NULL, 0x4000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(!rt_sv_plugin_inline(c, INL));
    c->x[0] = INL, c->x[1] = CBI;
    rt_sv_plugin_hook_inline(c);
    Cpu before;
    for (int i = 0; i < 31; i++) c->x[i] = 1000 + i;
    c->sp = (uint64_t)(uintptr_t)m + 0x2000, c->nzcv = 5;
    memset(c->v, 3, sizeof c->v);
    before = *c;
    assert(rt_sv_plugin_inline(c, INL) && calls == 5 && c->x[0] == 0);
    assert(!memcmp(&c->x[1], &before.x[1], 30 * 8) && c->sp == before.sp && c->nzcv == 5 && !memcmp(c->v, before.v, sizeof c->v));

    sv_plugin_boot("violet");  // (a reboot: no hook left)
    assert(!rt_sv_plugin_inline(c, INL) && !rt_sv_plugin_entry(c, SITE));

    // Exp. Share gate at CalcExp (main+0x1781ce8): +0x18 == participated, out at x1 (+0: u32 exp, +4: u16 flags)
    unsigned char exp_in[0x30] = {0}, exp_out[8] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    c->x[0] = (uint64_t)(uintptr_t)exp_in;
    c->x[1] = (uint64_t)(uintptr_t)exp_out;
    exp_in[0x19] = 1;  // exp_share_active hardcoded by the game

    // Non-Nuzlocke, setting ON: both reserve (+0x18 == 0) and participant (+0x18 == 1) run CalcExp
    unsetenv("LARECOMP_SV_EXP_SHARE");
    g_nuz_strict = false;
    g_settings.exp_share = true;
    exp_in[0x18] = 0;
    assert(rt_sv_exp_share_enabled() && !rt_sv_plugin_entry(c, SITE));
    exp_in[0x18] = 1;
    assert(!rt_sv_plugin_entry(c, SITE));

    // Non-Nuzlocke, setting OFF: reserve gets 0 exp and skips CalcExp; participant still runs CalcExp
    g_settings.exp_share = false;
    exp_in[0x18] = 0;
    memset(exp_out, 0xaa, sizeof exp_out);
    assert(!rt_sv_exp_share_enabled() && rt_sv_plugin_entry(c, SITE));
    assert(LD32(c->x[1]) == 0 && LD16(c->x[1] + 4) == 0);
    exp_in[0x18] = 1;
    assert(!rt_sv_plugin_entry(c, SITE));

    // Env override in non-Nuzlocke
    setenv("LARECOMP_SV_EXP_SHARE", "1", 1);
    exp_in[0x18] = 0;
    assert(rt_sv_exp_share_enabled() && !rt_sv_plugin_entry(c, SITE));
    setenv("LARECOMP_SV_EXP_SHARE", "0", 1);
    g_settings.exp_share = true;
    memset(exp_out, 0xaa, sizeof exp_out);
    assert(!rt_sv_exp_share_enabled() && rt_sv_plugin_entry(c, SITE));
    assert(LD32(c->x[1]) == 0 && LD16(c->x[1] + 4) == 0);

    // Nuzlocke active: forced OFF even when setting and env var are both ON
    g_nuz_strict = true;
    g_settings.exp_share = true;
    setenv("LARECOMP_SV_EXP_SHARE", "1", 1);
    exp_in[0x18] = 0;
    memset(exp_out, 0xaa, sizeof exp_out);
    assert(!rt_sv_exp_share_enabled() && rt_sv_plugin_entry(c, SITE));
    assert(LD32(c->x[1]) == 0 && LD16(c->x[1] + 4) == 0);
    exp_in[0x18] = 1;
    assert(!rt_sv_plugin_entry(c, SITE));
    unsetenv("LARECOMP_SV_EXP_SHARE");
    g_nuz_strict = false;

    // XP multiplier: CalcExp run whole from the gate, once, and its result multiplied
    g_settings.exp_share = true;
    g_mult = 150, g_exp = 100, originals = 0, depth = 0;
    memset(exp_out, 0, sizeof exp_out);
    c->x[0] = (uint64_t)(uintptr_t)exp_in, c->x[1] = (uint64_t)(uintptr_t)exp_out;
    assert(rt_sv_plugin_entry(c, SITE) && originals == 1);
    assert(LD32((uint64_t)(uintptr_t)exp_out) == 150);
    g_mult = 100;
    c->x[1] = (uint64_t)(uintptr_t)exp_out;
    assert(!rt_sv_plugin_entry(c, SITE) && originals == 1);  // (1x: the game's own way)

    puts("sv_plugin.c: OK");
    return 0;
}
'''


def nso(build_id):
    return b'NSO0' + bytes(0x3c) + bytes.fromhex(build_id) + bytes(0x100)


def main():
    from sv_patches import SV_PLUGIN_ENTRY, SV_PLUGIN_INLINE, SV_PLUGINS, sv_plugin_patches
    src = (ROOT / 'runtime/sv_plugin.c').read_text(encoding='utf-8')
    for macro, table in (('SITES', SV_PLUGIN_ENTRY), ('INLINE_SITES', SV_PLUGIN_INLINE)):
        line = re.search(rf'#define {macro}\(X\)(.*)', src).group(1)
        assert {0x7000000000 + int(x, 16) for x in re.findall(r'X\((0x[0-9a-f]+)\)', line)} == set(table), macro
    ids = {re.sub(r'0x|, ', '', m) for m in re.findall(r'\{\{((?:0x..(?:, )?){8})\}', src)}
    assert ids == set(SV_PLUGINS) and len(ids) == 2
    assert sv_plugin_patches('00' * 20, 0) is None
    # both kinds of site: the original instruction's place in the C
    from types import SimpleNamespace
    import struct
    for table, name in ((SV_PLUGIN_ENTRY, '_sv_plugin_entry'), (SV_PLUGIN_INLINE, '_sv_plugin_inline')):
        import sv_patches
        for a, w in table.items():
            word, runs = w if isinstance(w, tuple) else (w, None)
            img = bytearray(16)
            struct.pack_into('<I', img, 8, word)
            gen = SimpleNamespace(nso=SimpleNamespace(image=img), base=a - 8, lift=lambda _: SimpleNamespace(kind='op', code='ORIG;'))
            code = getattr(sv_patches, name)(gen, a)
            assert code.count('ORIG;') == 1 and ('if (!ran_) { ORIG; }' in code) == (runs is False), code
    # the plugin's DT_INIT: nothing calls it but the loader, and without it the module never starts
    try:
        from gen import Module
    except ImportError as e:  # (unicorn, lz4: the generator's own)
        print(f'init entries: skipped ({e})')
    else:
        m = object.__new__(Module)
        m.plugin, m.base, m.lo, m.hi = True, 0x700b000000, 0x700b000000, 0x700b000100
        m.nso = SimpleNamespace(syms=[], relocs=[], dyn={12: 0x40, 13: 0x80})
        assert m.boundaries() == [0x700b000040, 0x700b000080]
        print('init entries: OK')
    print('site tables: OK')
    if os.name == 'nt':
        print('sv_plugin.c: skipped (mmap)')
        return
    with tempfile.TemporaryDirectory() as d:
        d = Path(d)
        (d / 't.c').write_text(C)
        flags = ['-mavx2', '-mfma'] if platform.machine() in ('x86_64', 'AMD64') else []
        cc = os.environ.get('CC', 'clang')
        subprocess.run([cc, '-std=gnu11', '-g', '-D_GNU_SOURCE', *flags, '-I', str(ROOT / 'runtime'), str(d / 't.c'), str(ROOT / 'runtime/sv_plugin.c'),
                        '-o', str(d / 't')], check=True)
        for name, build in (('A', '3933a374b51f6581'), ('B', '6e1f84dfc647a464'), ('Unknown', '0011223344556677'),
                            ('_Off', '3933a374b51f6581'), ('Plain', None)):
            (d / 'mods' / name / 'romfs').mkdir(parents=True)
            if build:
                (d / 'mods' / name / 'exefs').mkdir()
                (d / 'mods' / name / 'exefs/subsdk9').write_bytes(nso(build))
        (d / 'mods/0NoRomfs/exefs').mkdir(parents=True)
        (d / 'mods/0NoRomfs/exefs/subsdk9').write_bytes(nso('3933a374b51f6581'))
        subprocess.run([str(d / 't')], cwd=d, check=True)


if __name__ == '__main__':
    main()
