// Pokémon Scarlet / Violet: a new adventure's questions, normal or Nuzlocke and then, for either, "skip the prologue"
// (user 2026-12-23; for a normal one too since 2026-12-25). The player is asked as soon as the language, the name and the looks are chosen, on the "Enrollment complete!" screen: two minutes of scenes come before the
// game's own first save, so the game is made to save there and then (its scripts, below). That save is changed to what it
// is just before the choice of the starter, at Nemona's house (scenes ended, the place, uniform, bag and menu unlocks:
// sv_prologue_table.h), and booted. What the player chose isn't touched, nor is what the wild world did.
//
// The save's format: sv_save_format.h. No changed block changes size, so the new bytes are put in place. Anything not as
// expected and the save is left alone.
//
// The table was made from Violet's saves and is Scarlet's too: against a Scarlet save of just after the starter, every
// flag, scene and piece of the wardrobe is the same (what isn't: places, and what the game draws by lot each day).
#include "../hle.h"
#include "../rt.h"
#include "../settings.h"
#include "sv_prologue_table.h"
#include "sv_save_format.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void rt_request_skip_prologue(void);                // runtime/main.c
void menu_notice(const char *text, int seconds);    // runtime/ui/menu.mm
int fs_replace_file(const char *from, const char *to);  // runtime/services/fs.c

static uint64_t rd64(const uint8_t *p) { return rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static void scene_state(const Save *s, const char *scene, char out[16]) {
    char name[96];
    uint64_t h = 0xcbf29ce484222645ull;
    Block b;
    snprintf(name, sizeof name, "EventSystem_Event_%s_CurrentState", scene);
    for (const char *c = name; *c; c++) h = (h ^ (uint8_t)*c) * 0x100000001b3ull;
    out[0] = 0;
    if (!find_block(s, (uint32_t)h, &b) || b.type != 4 || b.len < 16) return;
    Stream t = stream(b.key);
    for (uint32_t i = 0; i < 16; i++) out[i] = (char)(b.p[b.head + i] ^ stream_at(&t, b.head + i));
    out[15] = 0;
}
// Where a prologue can be skipped from: anywhere from the enrollment to the bedroom: neither scene that ends there is over
static bool in_prologue(const Save *s) {
    char a[16], b[16];
    scene_state(s, "common_0020", a), scene_state(s, "common_0025", b);
    return a[0] && b[0] && strcmp(a, "End") && strcmp(b, "End");
}

// Every block of the table must be there, of its kind and long enough, before the first is changed
static bool change(const Save *s, bool really) {
    for (size_t at = 0; at < sizeof PROLOGUE;) {
        const uint8_t *e = PROLOGUE + at;
        Block b;
        bool flag = e[4] == 1 || e[4] == 2;
        at += 6;
        if (!find_block(s, rd32(e), &b) || (flag ? b.type != 1 && b.type != 2 : b.type != e[4])) return false;
        if (flag && really) b.p[0] ^= b.type ^ e[4];
        Stream t = stream(b.key);
        for (int i = 0; i < e[5]; i++) {
            const uint8_t *r = PROLOGUE + at;
            uint32_t off = r[0] | r[1] << 8;
            if (off + r[2] > b.len) return false;
            for (uint32_t k = 0; really && k < r[2]; k++) b.p[b.head + off + k] = r[3 + k] ^ stream_at(&t, b.head + off + k);
            at += 3 + r[2];
        }
    }
    return true;
}

// The new file is written beside the old one and takes its place in one step, so a failure leaves the old one there (it
// was deleted first on Windows, whose rename doesn't replace: a rename that then failed left no save). A replace is tried
// for a second (an antivirus may be reading the file just written). A failure says which file, what of it and why
static bool write_file(const char *path, const uint8_t *p, size_t n) {
    char tmp[1300];
    snprintf(tmp, sizeof tmp, "%s.skip", path);
    const char *step = "open";
    FILE *f = fopen(tmp, "wb");
    bool ok = f != NULL;
    if (ok) step = "write", ok = fwrite(p, 1, n, f) == n && !fflush(f) && !fsync(fileno(f));
    int error = ok ? 0 : errno;
    if (f && fclose(f) && ok) step = "close", ok = false, error = errno;
    if (ok) {
        step = "replace", ok = false;
        for (int i = 0; i < 6 && !ok; i++) {
            if (i) usleep(200000);
            ok = !fs_replace_file(tmp, path);
        }
        if (!ok) error = errno;  // (Windows' own code: fs_replace_file's line)
    }
    if (ok) return true;
    LOG("[prologue] %s: %s failed (%s)\n", path, step, strerror(error));
    unlink(tmp);
    return false;
}

// The save at <save root>/save_0/main, taken to the choice of the starter. A copy of it goes to <save root>/backups first.
bool sv_prologue_skip(const char *save_root) {
    char path[1200], keep[1200];
    Save s;
    snprintf(path, sizeof path, "%s/save_0/main", save_root);
    if (!save_read(path, &s)) { LOG("[prologue] %s can't be read: not skipped\n", path); return false; }
    bool ok = in_prologue(&s) && change(&s, false);
    if (!ok) LOG("[prologue] the save isn't as expected: not skipped\n");
    if (ok) {
        snprintf(keep, sizeof keep, "%s/backups", save_root), mkdir(keep, 0755);
        snprintf(keep, sizeof keep, "%s/backups/main_before_skip.bak", save_root);
        pad(s.p, s.n);
        ok = write_file(keep, s.p, s.n + 32);
        pad(s.p, s.n);
        change(&s, true);
        pad(s.p, s.n);
        save_hash(s.p, s.n, s.p + s.n);
        ok = ok && write_file(path, s.p, s.n + 32);
        LOG("[prologue] %s\n", ok ? "skipped: the save is now at the choice of the starter" : "the save can't be written: not skipped");
    }
    free(s.p);
    return ok;
}

// ---- the question (runtime/ui/menu.mm)
// LARECOMP_NUZLOCKE=0: nothing is asked; 1: the mode is on in every adventure, only the skip is asked.
void rt_sv_nuzlocke_choose(bool nuzlocke, bool saved);  // sv_nuzlocke.c
void rt_sv_nuzlocke_saved(void);
extern const char *g_save_dir;  // runtime/services/fs.c
enum { ASK_NOTHING, ASK_MODE, ASK_SKIP };
static _Atomic int asking;
static _Atomic bool asked;         // (once a run of the game)
static _Atomic bool chosen;        // ... the mode has been
static _Atomic bool no_skip_here;  // ... the enrollment's save never came (its view is still open: not asked again there)
static _Atomic bool new_adventure;  // there was no save when the scripts were first looked at
static _Atomic int phase;    // after "skip" on the enrollment screen:
enum { PHASE_NONE, PHASE_ENROLLED, PHASE_SAVE, PHASE_SAVING, PHASE_SAVED };
static _Atomic uint64_t phase_ns;
bool rt_sv_prologue_busy(void) { return phase >= PHASE_SAVE; }
int rt_sv_prologue_question(void) { return atomic_load_explicit(&asking, memory_order_relaxed); }
bool rt_sv_prologue_screen(void) { return rt_sv_prologue_question() || rt_sv_prologue_busy(); }
void rt_sv_prologue_choose(bool nuzlocke) {
    chosen = true;
    rt_sv_nuzlocke_choose(nuzlocke, phase != PHASE_ENROLLED);  // (asked in the bedroom: the save was just written)
    asking = ASK_SKIP;
}
void rt_sv_prologue_answer(bool skip) {
    asking = ASK_NOTHING;
    LOG("[prologue] the player %s\n", skip ? "skips it" : "plays it");
    if (!skip) phase = PHASE_NONE;
    else if (phase == PHASE_ENROLLED) phase_ns = 0, phase = PHASE_SAVE;  // (no save yet)
    else rt_request_skip_prologue();
}
static int forced(void) {  // -1: the player picks
    const char *e = getenv("LARECOMP_NUZLOCKE");
    return !e || !*e ? -1 : e[0] == '1';
}
static int first_question(void) { return forced() == 1 || chosen ? ASK_SKIP : ASK_MODE; }
void rt_sv_prologue_saved(const char *root, const char *slot) {  // runtime/services/fs.c: the save folder was committed
    char path[1200];
    size_t n = strlen(root);
    if (!slot || (strcmp(slot, "violet") && strcmp(slot, "scarlet")) || n < 6 || strcmp(root + n - 6, "save_0")) return;
    rt_sv_nuzlocke_saved();  // (every save of every session: what was caught since the last one is written down now)
    if (!new_adventure || (asked && phase != PHASE_SAVING) || !forced()) return;
    snprintf(path, sizeof path, "%s/main", root);
    Save s;
    if (!save_read(path, &s)) return;  // (not whole yet, or another file's commit: the next one is looked at)
    bool ok = in_prologue(&s) && change(&s, false);
    free(s.p);
    LOG("[prologue] first save: %s\n", ok ? "in the prologue" : "past the prologue, or not as expected");
    if (phase == PHASE_SAVING) {
        if (ok) phase_ns = plat_now_ns(), phase = PHASE_SAVED;
    } else asked = true, asking = ok ? first_question() : ASK_NOTHING;  // (a hash of 4 MB: only the first save of a run of the game)
}

// ---- the game's scripts (Lua 5.4), from the hook on their thread, once a frame (framepace.c rt_sv_lua_call)
#define LUA_PCALLK 0x7000b5ddd0ull  // (L, args, results, message handler, ctx, k); found from the library's own pcall
const uint8_t *rt_lua_find(uint64_t t, const char *name);  // framepace.c: t.name, its value first
static uint64_t field_table(uint64_t t, const char *name) {
    const uint8_t *v = t ? rt_lua_find(t, name) : NULL;
    return v && (v[8] & 0x0f) == 5 ? rd64(v) : 0;
}
typedef struct { uint64_t v, tag; } LuaValue;
// f(args...); false: an error in the script. On a copy of this thread's registers and further down its stack: the hook is
// in the middle of a function of the game's
static bool lua_call_1(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *out) {  // (out: NULL, no result)
    bool trusted = false;
    Cpu *c = kernel_diag_cpu(&trusted), *mine = trusted ? malloc(sizeof(Cpu)) : NULL;
    if (!mine) return false;
    memcpy(mine, c, sizeof *mine);
    mine->sp = (c->sp - 0x1000) & ~15ull;
    uint64_t *top = (uint64_t *)(uintptr_t)(L + 0x10), was = *top;
    memcpy((void *)(uintptr_t)was, f, 9);
    for (int i = 0; i < n; i++) memcpy((void *)(uintptr_t)(was + 16 * (uint64_t)(i + 1)), &args[i], 9);
    *top = was + 16 * (uint64_t)(n + 1);
    mine->x[0] = L, mine->x[1] = (uint64_t)n;
    for (int i = 2; i < 6; i++) mine->x[i] = 0;  // (no result, no handler, no continuation)
    mine->x[2] = out != NULL;
    guest_call(mine, LUA_PCALLK);
    bool ok = !(uint32_t)mine->x[0];
    if (!ok) *top -= 16;  // (the error's message)
    else if (out) *top -= 16, memcpy(out, (const void *)(uintptr_t)*top, 9);
    free(mine);
    return ok;
}
static bool lua_run(uint64_t L, const uint8_t *f, const LuaValue *args, int n) { return lua_call_1(L, f, args, n, NULL); }
bool rt_sv_lua_run(uint64_t L, const uint8_t *f, const LuaValue *args, int n, LuaValue *out) { return lua_call_1(L, f, args, n, out); }
// The nth open view of this class (from 0), 0: none. The scripts keep every open view in a map, C3B0...S3AB....h, in either part of the table
uint64_t rt_sv_view(uint64_t globals, const char *cls, int nth) {
    uint64_t map = field_table(field_table(field_table(globals, "C3B091777E3EC94A5"), "S3AB27FFAF33EFD2D"), "h");
    uint64_t want = field_table(globals, cls);
    if (!map || !want) return 0;
    const uint8_t *t = (const uint8_t *)(uintptr_t)map;  // (Table: lsizenode 0xb, alimit 0xc, array 0x10, node 0x18)
    uint32_t array = rd32(t + 0xc), nodes = 1u << t[0xb];
    for (uint32_t i = 0; i < array + nodes; i++) {
        const uint8_t *v = i < array ? (const uint8_t *)(uintptr_t)(rd64(t + 0x10) + 16ull * i)
                                     : (const uint8_t *)(uintptr_t)(rd64(t + 0x18) + 24ull * (i - array));
        if ((v[8] & 0x0f) != 5) continue;
        uint64_t view = rd64(v), is = field_table(view, "__class__");
        if (!is) {  // (inherited: metatable 0x28, its __index)
            uint64_t meta = rd64((const uint8_t *)(uintptr_t)view + 0x28);
            is = field_table(field_table(meta, "__index"), "__class__");
        }
        if (is == want && !nth--) return view;
    }
    return 0;
}
// The game's own autosave, C073....SDD2...(3, false). Its job also fills a report of the player's progress (badges, bosses
// met...) from tables a new adventure has only later, and stops the game on the missing ones: that function is given the
// body of one that does nothing. (The function's object, which every instance shares; for good: the game restarts next, and
// the body it had may be collected)
static bool ask_save(uint64_t L, uint64_t globals) {
    uint64_t saver = field_table(globals, "C073521D193106184"), report = field_table(field_table(globals, "C4293881FF6C61B07"), "prototype");
    const uint8_t *save = saver ? rt_lua_find(saver, "SDD225426F9C67B37") : NULL;
    const uint8_t *fill = report ? rt_lua_find(report, "FB7BE1B71653E1205") : NULL, *none = report ? rt_lua_find(report, "FE94F3E13286232CF") : NULL;
    if (!save || !fill || !none || !field_table(saver, "SC8223E31D3163519")) return false;
    if (fill[8] != 0x46 || none[8] != 0x46) return false;  // (Lua closures: their Proto at 0x18)
    *(uint64_t *)(uintptr_t)(rd64(fill) + 0x18) = *(const uint64_t *)(uintptr_t)(rd64(none) + 0x18);
    LuaValue args[2] = {{3, 0x03}, {0, 0x01}};  // (an integer; false)
    return lua_run(L, save, args, 2);
}
bool rt_sv_prologue_wants_scripts(void) {
    static int is = -1;
    if (is < 0) is = forced() != 0;
    return is && (!asked || phase >= PHASE_SAVE);
}
// A save there already: nothing to ask, and the open views needn't be looked through (it may be deleted from the title
// screen, so it is looked for again)
static bool no_save(void) {
    char path[1200];
    struct stat st;
    snprintf(path, sizeof path, "%s/save_0/main", g_save_dir);
    if (!stat(path, &st)) return false;
    return new_adventure = true;
}
void rt_sv_prologue_script(uint64_t L, uint64_t globals) {
    uint64_t now = plat_now_ns();
    static uint32_t n;
    if (phase == PHASE_NONE && !asked && ++n % 8 == 0 && no_save() && !no_skip_here && rt_sv_view(globals, "C6363100831319B39", 0)) {
        LOG("[prologue] enrolled: asking\n");
        asked = true, phase = PHASE_ENROLLED, asking = first_question();
    } else if (phase == PHASE_SAVE) {
        phase_ns = now, phase = PHASE_SAVING;
        LOG("[prologue] save asked of the game: %s\n", ask_save(L, globals) ? "ok" : "refused");
    } else if (phase == PHASE_SAVING && now - phase_ns > 12000000000ull) {
        LOG("[prologue] no save came: asking again at the game's own first one\n");
        phase = PHASE_NONE, asked = false, no_skip_here = true;
        menu_notice(UI_TR("The prologue can't be skipped yet: you will be asked again in the bedroom.",
                          "Ainda não dá para pular o prólogo: a pergunta volta no quarto."), 8);
    } else if (phase == PHASE_SAVED && now - phase_ns > 1000000000ull) {  // (the game writes its second copy after the first)
        phase = PHASE_NONE;
        rt_request_skip_prologue();
    }
}
RT_ON_RESET(sv_prologue_reset) { asking = ASK_NOTHING, asked = chosen = no_skip_here = new_adventure = false, phase = PHASE_NONE; }
