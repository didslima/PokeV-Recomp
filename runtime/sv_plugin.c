// A mod's own code: Pokémon Compass's exefs/subsdk9 (docs/COMPASS.md). On a Switch it is an exlaunch module: its start-up
// finds the game's module, maps the game's code writable and writes branches into it (hooks), with trampolines it builds
// in memory. None of that can work here - the game's code is compiled C, not guest memory - so:
//   - the game code is generated with the hooked sites open (tools/sv_patches.py): each asks here first;
//   - the plugin is generated and compiled like a game module, on the player's machine, into a small library of its own
//     (runtime/gamebuild.c gamebuild_plugin; seconds). Turning the mod on or off never touches the game code;
//   - exlaunch's own set-up functions are replaced in the generated plugin (tools/sv_patches.py sv_plugin_patches) with the
//     rt_sv_plugin_* functions below: a "hook" is an entry in a table, a "trampoline" a host function.
#include "sv_plugin.h"
#include "hle/sv_exp_mult.h"
#include "hle/sv_nuzlocke.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "gamebuild.h"
#include "gamelib.h"
#include "rt.h"
#include "settings.h"

// The plugins that run (module ID, NSO header +0x40). 2.1.0.1's exefs (the Trinity download) and 2.1.1.1's Standalone are
// the same files; Scarlet's and Violet's differ in the program's name alone, so either runs in either game.
static const struct { uint8_t id[8]; const char *name; } PLUGINS[] = {
    {{0x6e, 0x1f, 0x84, 0xdf, 0xc6, 0x47, 0xa4, 0x64}, "Pokémon Compass 2.1.x (Scarlet)"},
    {{0x39, 0x33, 0xa3, 0x74, 0xb5, 0x1f, 0x65, 0x81}, "Pokémon Compass 2.1.x (Violet)"},
};

static const char *plugin_id(const char *nso, uint8_t id[8]) {
    FILE *f = fopen(nso, "rb");
    if (!f) return NULL;
    uint8_t h[0x48];
    bool ok = fread(h, 1, sizeof h, f) == sizeof h && !memcmp(h, "NSO0", 4);
    fclose(f);
    if (!ok) return NULL;
    memcpy(id, h + 0x40, 8);
    for (size_t i = 0; i < sizeof PLUGINS / sizeof *PLUGINS; i++)
        if (!memcmp(id, PLUGINS[i].id, 8)) return PLUGINS[i].name;
    return NULL;
}

bool sv_plugin_known(const char *nso) { uint8_t id[8]; return plugin_id(nso, id) != NULL; }

static int order_of(const char *name) {  // (as services/fs.c mod_rank)
    int i = 0;
    for (const char *p = g_settings.mods_order; *p; i++) {
        const char *bar = strchr(p, '|');
        size_t k = bar ? (size_t)(bar - p) : strlen(p);
        if (k == strlen(name) && !strncmp(p, name, k)) return i;
        if (!bar) break;
        p = bar + 1;
    }
    return 1 << 20;
}

bool sv_plugin_mod(const char *slot, char *name, size_t size) {
    DIR *d = opendir("mods");
    if (!d) return false;
    int best = -1;
    for (struct dirent *e; (e = readdir(d));) {
        if (e->d_name[0] == '.' || e->d_name[0] == '_' || !settings_mod_enabled_for(&g_settings, e->d_name, slot)) continue;
        char p[1100];
        struct stat sb;
        snprintf(p, sizeof p, "mods/%s/romfs", e->d_name);
        if (stat(p, &sb) || !S_ISDIR(sb.st_mode)) continue;
        snprintf(p, sizeof p, "mods/%s/" SV_PLUGIN_FILE, e->d_name);
        if (!sv_plugin_known(p)) continue;
        int r = order_of(e->d_name);
        if (best >= 0 && (r > best || (r == best && strcmp(e->d_name, name) > 0))) continue;
        best = r;
        snprintf(name, size, "%s", e->d_name);
    }
    closedir(d);
    return best >= 0;
}

bool sv_plugin_lib(const char *nso, char *path, size_t path_size, char *id, size_t id_size) {
    uint8_t b[8];
    if (!plugin_id(nso, b)) return false;
    char hex[17];
    for (int i = 0; i < 8; i++) snprintf(hex + 2 * i, 3, "%02X", b[i]);
    // (the generator and headers it was built with are in gamelib_id: an update that changes them builds it again)
    if (id) snprintf(id, id_size, "%s-P%s", gamelib_id(), hex);
    const char *ext = strrchr(GAMELIB_NAME, '.');
    snprintf(path, path_size, "cache/plugins/%s-P%s%s", gamelib_id(), hex, ext);
    return true;
}

bool sv_plugin_ready(const char *slot) {
    char mod[256], nso[600], lib[1100];
    struct stat sb;
    if (!sv_plugin_mod(slot, mod, sizeof mod)) return true;
    snprintf(nso, sizeof nso, "mods/%s/" SV_PLUGIN_FILE, mod);
    return sv_plugin_lib(nso, lib, sizeof lib, NULL, 0) && !stat(lib, &sb);
}

// ------------------------------------------------------------------ the running game
const GameLibTables *gamelib_open_plugin(const char *path, const char *want, char *why, size_t why_size);  // gamelib.c

static char g_mod[256], g_nso[600];
static const GameLibModule *g_module;
static uint64_t g_base;

// The hooks. A site is written while its module starts, and again by the game's thread when Compass's experience setting
// changes: one pointer-sized store each.
#define MAX_SITES 32
static struct { uint64_t site; uint64_t cb; } g_hooks[MAX_SITES];
static int g_nhooks;
static __thread uint64_t t_skip;  // a trampoline is entering this site's function: past its hook, once

void sv_plugin_boot(const char *slot) {
    memset(g_hooks, 0, sizeof g_hooks);
    __atomic_store_n(&g_nhooks, 0, __ATOMIC_RELEASE);
    g_mod[0] = g_nso[0] = 0, g_module = NULL, g_base = 0;
    settings_load();
    char mod[256], nso[600], lib[1100], id[GAMELIB_FULL_ID_SIZE + 32], why[512] = "not built yet";
    if (!sv_plugin_mod(slot, mod, sizeof mod)) return;
    snprintf(nso, sizeof nso, "mods/%s/" SV_PLUGIN_FILE, mod);
    struct stat sb;
    const GameLibTables *t = NULL;
    if (sv_plugin_lib(nso, lib, sizeof lib, id, sizeof id) && !stat(lib, &sb) &&
        !(t = gamelib_open_plugin(lib, id, why, sizeof why)))
        remove(lib);  // (damaged: the start screen builds it again)
    if (!t || t->nmods != 1) {
        LOG("[plugin] mod %s: its code can't run (%s): the mod is left out\n", mod, why);
        return;
    }
    snprintf(g_mod, sizeof g_mod, "%s", mod);
    snprintf(g_nso, sizeof g_nso, "%s", nso);
    g_module = &t->mods[0];
    uint8_t b[8];
    LOG("[plugin] mod %s: %s (%llu functions)\n", mod, plugin_id(nso, b), (unsigned long long)*g_module->count);
}

const char *sv_plugin_nso(void) { return g_nso[0] ? g_nso : NULL; }
const void *sv_plugin_module(void) { return g_module; }

bool sv_plugin_blocks(const char *mod) {
    char nso[600];
    if (!strcmp(mod, g_mod)) return false;
    snprintf(nso, sizeof nso, "mods/%s/" SV_PLUGIN_FILE, mod);
    return sv_plugin_known(nso);
}

// What exlaunch's FindModules (0x6990) would find by walking svcQueryMemory, which stands empty in the generated code: the
// number of modules (+0x28004) and the game's own (ModuleInfo[1] of the array at +0x2c0a0): start, and data start + size,
// which are only used for the size of the writable view nothing here needs.
void sv_plugin_loaded(uint64_t base, uint64_t main_size) {
    g_base = base;
    ST32(base + 0x28004, 2);
    ST64(base + 0x2c0e0, MAIN_BASE);
    ST64(base + 0x2c100, MAIN_BASE);
    ST64(base + 0x2c108, main_size);
}

static uint64_t hook_at(uint64_t site) {
    int n = __atomic_load_n(&g_nhooks, __ATOMIC_ACQUIRE);
    for (int i = 0; i < n; i++)
        if (g_hooks[i].site == site) return __atomic_load_n(&g_hooks[i].cb, __ATOMIC_ACQUIRE);
    return 0;
}

static bool hook_set(uint64_t site, uint64_t cb) {
    int n = g_nhooks;
    for (int i = 0; i < n; i++)
        if (g_hooks[i].site == site) { __atomic_store_n(&g_hooks[i].cb, cb, __ATOMIC_RELEASE); return true; }
    if (n == MAX_SITES) return false;
    g_hooks[n].site = site, g_hooks[n].cb = cb;
    __atomic_store_n(&g_nhooks, n + 1, __ATOMIC_RELEASE);
    return true;
}

// ---- called by the generated game code (tools/sv_patches.py). Off: one load and a branch.
// Scarlet/Violet 4.0.0 CalcExp (main+0x1781ce8): Game Freak hardcodes exp_share_active (+0x19) = 1. When Exp. Share is
// off (forced off in Nuzlocke unless that rule is off, or g_settings.exp_share / LARECOMP_SV_EXP_SHARE=0), any party member that didn't enter
// battle (+0x18 == 0) gets 0 exp by returning early with out zeroed — the same path CalcExp takes for +0x18 == +0x19 == 0.
#define CALC_EXP_SITE (MAIN_BASE + 0x1781ce8ull)
bool rt_sv_exp_share_enabled(void) {
    if (rt_sv_nuzlocke_rule(NUZ_EXP)) return false;
    const char *e = getenv("LARECOMP_SV_EXP_SHARE");
    if (e && *e) return e[0] == '1';
    return g_settings.exp_share;
}

// The XP multiplier (hle/sv_exp_mult.c): CalcExp run whole from here, mods' hooks and all, and its result multiplied
static __thread bool t_scaling_exp;
static bool calc_exp_scaled(Cpu *c, uint32_t percent) {
    const uint64_t out = c->x[1];  // (not the callee's to keep)
    t_scaling_exp = true;
    c->pc = CALC_EXP_SITE;
    rt_dispatch(c);
    t_scaling_exp = false;
    const uint32_t exp = LD32(out), scaled = rt_sv_exp_scaled(exp, percent);
    ST32(out, scaled);
    if (exp) LOG("[expmult] experience %u -> %u\n", exp, scaled);
    return true;
}

// A function's first instruction. true: the plugin's function ran in its place (and maybe the original through its
// trampoline): return to the caller.
bool rt_sv_plugin_entry(Cpu *c, uint64_t site) {
    if (site == CALC_EXP_SITE && !rt_sv_exp_share_enabled() && !LD8(c->x[0] + 0x18ull)) {
        ST32(c->x[1], 0u);
        ST16(c->x[1] + 4ull, 0u);
        return true;
    }
    if (site == CALC_EXP_SITE && !t_scaling_exp && rt_sv_exp_mult() != 100) return calc_exp_scaled(c, rt_sv_exp_mult());
    if (__builtin_expect(!__atomic_load_n(&g_nhooks, __ATOMIC_RELAXED), 1)) return false;
    if (t_skip == site) { t_skip = 0; return false; }
    uint64_t cb = hook_at(site);
    if (!cb) return false;
    c->pc = cb;
    rt_dispatch(c);
    return true;
}

// An instruction inside a function: the callback gets the registers in memory (exlaunch's InlineCtx: x0..x28, x29, x30)
// and may change them; exl_inline_hook_impl (0xa02c) puts x0..x29 back. SIMD registers and flags are the callback's to
// ruin on a Switch; here the caller's stay. true: a callback ran.
bool rt_sv_plugin_inline(Cpu *c, uint64_t site) {
    if (__builtin_expect(!__atomic_load_n(&g_nhooks, __ATOMIC_RELAXED), 1)) return false;
    uint64_t cb = hook_at(site);
    if (!cb) return false;
    uint64_t sp = c->sp, lr = c->x[30], ctx = sp - 0x100;
    typeof(c->nzcv) nzcv = c->nzcv;
    unsigned char v[sizeof c->v];
    memcpy(v, c->v, sizeof v);
    for (int i = 0; i < 31; i++) ST64(ctx + 8 * i, c->x[i]);
    c->sp = ctx, c->x[0] = ctx;
    guest_call(c, cb);
    for (int i = 0; i < 30; i++) c->x[i] = LD64(ctx + 8 * i);
    c->sp = sp, c->x[30] = lr, c->nzcv = nzcv;
    memcpy(c->v, v, sizeof v);
    return true;
}

// ---- called by the generated plugin (tools/sv_patches.py sv_plugin_patches)
// The sites the game code asks at: hooking any other address would silently do nothing
#define SITES(X) X(0x3b420) X(0x4c550) X(0x114e98c) X(0x1781ce8) X(0x183b3e4)
#define INLINE_SITES(X) X(0x108370c) X(0x1141ba0)
#define X(off) \
    static void tramp_##off(Cpu *c) { \
        t_skip = MAIN_BASE + off; \
        c->pc = MAIN_BASE + off; \
        rt_dispatch(c); \
    }
SITES(X)
#undef X

// exl::hook::nx64::Hook(target, callback, trampoline) -> the trampoline
void rt_sv_plugin_hook(Cpu *c) {
    uint64_t site = c->x[0], cb = c->x[1], t = 0;
#define X(off) if (site == MAIN_BASE + off) t = hle_register("<plugin trampoline " #off ">", tramp_##off);
    SITES(X)
#undef X
    if (!t || !hook_set(site, cb)) FATAL("[plugin] hook at main+%llx: the game code has no such site\n", site - MAIN_BASE);
    LOG("[plugin] hook main+%llx -> plugin+%llx\n", site - MAIN_BASE, cb - g_base);
    c->x[0] = (c->x[2] & 0xff) ? t : 0;
}

// exl::hook::nx64::HookInline(target, callback)
void rt_sv_plugin_hook_inline(Cpu *c) {
    uint64_t site = c->x[0], cb = c->x[1];
    bool known = false;
#define X(off) known |= site == MAIN_BASE + off;
    INLINE_SITES(X)
#undef X
    if (!known || !hook_set(site, cb)) FATAL("[plugin] inline hook at main+%llx: the game code has no such site\n", site - MAIN_BASE);
    LOG("[plugin] inline hook main+%llx -> plugin+%llx\n", site - MAIN_BASE, cb - g_base);
}

// exl::util::RwPages(this, address, size): a writable view of read-only memory. Guest memory is writable: itself.
void rt_sv_plugin_rw_pages(Cpu *c) {
    ST64(c->x[0], c->x[1]);
    ST64(c->x[0] + 8, c->x[1]);
    ST64(c->x[0] + 16, c->x[2]);
}
