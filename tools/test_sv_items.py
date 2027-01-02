"""Items given while playing (F1 > Cheats > Items): runtime/hle/sv_items.c, against a bag made here."""
import os
import pathlib
import shutil
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent

C = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
static uint64_t g_owner, g_vtable;
#define SAVE_OWNER ((uint64_t)(uintptr_t)&g_owner)
#define BAG_VTABLE ((uint64_t)(uintptr_t)&g_vtable)
#include "hle/sv_items.c"
int g_game_is_la;
static _Alignas(8) uint8_t bag[BAG_ITEMS + 16 * 3000];
static uint64_t parts[1], owner[0x1d0 / 8];
static uint32_t *rec(int id) { return (uint32_t *)(bag + BAG_ITEMS + 16 * id); }

// The scripts: a class table, its one instance and its add, which here writes the block as the game's does
static uint8_t cls[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0x45}, one[9] = {1, 0, 0, 0, 0, 0, 0, 0, 0x45}, fn[9] = {0, 0, 0, 0, 0, 0, 0, 0, 0x46};
static int loaded, calls;
const uint8_t *rt_lua_find(uint64_t t, const char *name) {
    (void)t;
    if (!strcmp(name, "C14A8D35D72F56FE9")) return cls;
    return loaded && !strcmp(name, "S82D56EEE48BD95A7") ? one : NULL;
}
const uint8_t *rt_lua_method(uint64_t t, const char *name) { assert(t == 1 && !strcmp(name, "FB01A9B29CD4CC6CB")); return fn; }
bool rt_sv_lua_run(uint64_t L, const uint8_t *f, const LuaValue *a, int n, LuaValue *out) {
    assert(L == 7 && f == fn && n == 3 && !out && a[0].v == 1 && a[1].tag == 0x03 && a[2].tag == 0x03 && (int)a[2].v > 0);
    rec((int)a[1].v)[1] += (uint32_t)a[2].v, calls++;
    return true;
}
static void frame(void) { if (rt_sv_items_wants_scripts()) rt_sv_items_script(7, 0); }

int main(void) {
    int n[SV_ITEMS];
    assert(!rt_sv_items_counts(n));
    rt_sv_items_give(SV_ITEM_MASTER_BALL, 5);
    frame();  // no save yet: forgotten
    assert(!rt_sv_items_counts(n) && !calls);

    *(uint64_t *)bag = BAG_VTABLE;
    parts[0] = (uint64_t)(uintptr_t)bag;
    owner[0x1c0 / 8] = (uint64_t)(uintptr_t)parts, owner[0x1c8 / 8] = (uint64_t)(uintptr_t)(parts + 1);
    g_owner = (uint64_t)(uintptr_t)owner;
    rt_sv_items_give(SV_ITEM_MASTER_BALL, 5);
    frame();  // the block, but not the scripts' list yet: nothing is written
    assert(!rt_sv_items_counts(n) && !calls && rec(1)[1] == 0);

    loaded = 1;
    frame();
    assert(rt_sv_items_counts(n) && n[SV_ITEM_MASTER_BALL] == 0 && !calls);
    rec(50)[1] = 500, rec(645)[1] = 3;
    rt_sv_items_give(SV_ITEM_MASTER_BALL, 99);
    rt_sv_items_give(SV_ITEM_RARE_CANDY, 99);   // has more: not asked of the game
    rt_sv_items_give(SV_ITEM_CAPSULE, 5000);    // capped
    rt_sv_items_give(SV_ITEMS, 1);              // no such item
    frame();
    assert(calls == 2 && rec(1)[1] == 99 && rec(50)[1] == 500 && rec(645)[1] == 999);
    assert(rt_sv_items_counts(n) && n[SV_ITEM_MASTER_BALL] == 99 && n[SV_ITEM_RARE_CANDY] == 500 && n[SV_ITEM_CAPSULE] == 999);
    puts("sv items: ok");
    return 0;
}
'''

with tempfile.TemporaryDirectory() as d:
    src, exe = os.path.join(d, 't.c'), os.path.join(d, 't')
    with open(src, 'w') as f:
        f.write(C)
    subprocess.run([os.environ.get('CC') or shutil.which('clang') or 'cc', '-std=gnu11', '-O1', '-UNDEBUG', '-Wall',
                    '-Wno-unused-function', '-Wno-format', '-I', str(ROOT / 'runtime'), src, '-o', exe], check=True)
    subprocess.run([exe], check=True)
