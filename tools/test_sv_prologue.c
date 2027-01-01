// runtime/hle/sv_prologue.c on a save made here: the blocks of its table and a few more, nothing of the game's.
// With a path: that save folder is skipped as it is (to compare with another reader).
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <errno.h>
#define HLE_H
#define RT_H
#define LOG(...) printf(__VA_ARGS__)
#define RT_ON_RESET(f) static void f(void)
#define UI_TR(en, pt) (en)
// (the scripts' side isn't run here: no game)
typedef struct { uint64_t x[32], sp; } Cpu;
static uint64_t now_ns = 1;
static uint64_t plat_now_ns(void) { return now_ns; }
static Cpu *kernel_diag_cpu(bool *trusted) { *trusted = false; return NULL; }
static void guest_call(Cpu *c, uint64_t addr) { (void)c, (void)addr; }
static int fail_replace;  // (how many of the next replaces fail)
int fs_replace_file(const char *from, const char *to) {
    if (fail_replace) { fail_replace--, errno = EACCES; return -1; }
    return rename(from, to);
}
#include "sv_prologue_under_test.c"
const uint8_t *rt_lua_find(uint64_t t, const char *name) { (void)t, (void)name; return NULL; }
const char *g_save_dir = "none";
static int mode_picked = -1, mode_saved, commits;
void rt_sv_nuzlocke_choose(bool nuzlocke, bool saved) { mode_picked = nuzlocke, mode_saved = saved; }
void rt_sv_nuzlocke_saved(void) { commits++; }
void menu_notice(const char *text, int seconds) { (void)text, (void)seconds; }

static int reboots;
void rt_request_skip_prologue(void) { reboots++; }

static uint8_t file[1 << 20];
static size_t len;
static void put(uint32_t key, uint8_t type, const void *data, uint32_t n) {
    uint8_t h[6] = {type};
    uint32_t head = type == 4 ? 5 : type == 5 ? 6 : 1;
    for (int i = 0; i < 4; i++) file[len++] = (uint8_t)(key >> 8 * i), h[1 + i] = (uint8_t)(n >> 8 * i);
    h[5] = 3;
    Stream t = stream(key);
    for (uint32_t i = 0; i < head + n; i++) file[len++] = (i < head ? h[i] : ((const uint8_t *)data)[i - head]) ^ stream_at(&t, i);
}
static uint32_t scene_key(const char *scene) {
    char name[96];
    uint64_t h = 0xcbf29ce484222645ull;
    snprintf(name, sizeof name, "EventSystem_Event_%s_CurrentState", scene);
    for (const char *c = name; *c; c++) h = (h ^ (uint8_t)*c) * 0x100000001b3ull;
    return (uint32_t)h;
}
static void make(const char *root, const char *bedroom, bool whole) {  // whole: every block of the table
    static const uint8_t zero[65536];
    uint8_t st[32] = "End";
    char path[600];
    len = 0;
    put(0x11111111, 4, "kept", 4), put(0x22222222, 2, NULL, 0);
    uint32_t k10 = scene_key("common_0010"), k20 = scene_key("common_0020"), k25 = scene_key("common_0025");
    put(k10, 4, st, 32);
    memset(st, 0, 32), strcpy((char *)st, bedroom), put(k20, 4, st, 32);
    memset(st, 0, 32), strcpy((char *)st, "None"), put(k25, 4, st, 32);
    for (size_t at = 0; at < sizeof PROLOGUE;) {
        const uint8_t *e = PROLOGUE + at;
        uint32_t key = rd32(e), size = e[4] == 11 ? 8 : e[4] == 14 ? 4 : e[4] == 13 ? 2 : e[4] == 12 ? 1 : 0;
        at += 6;
        for (int i = 0; i < e[5]; i++) {
            const uint8_t *r = PROLOGUE + at;
            uint32_t end = (r[0] | r[1] << 8) + r[2];
            if ((e[4] == 4 || e[4] == 5) && end > size) size = end;
            at += 3 + r[2];
        }
        if (key == k10 || key == k20 || key == k25) continue;
        if (!whole && at == sizeof PROLOGUE) break;
        put(key, e[4] == 1 ? 2 : e[4] == 2 ? 1 : e[4], zero, size);
    }
    pad(file, len);
    save_hash(file, len, file + len);
    mkdir(root, 0755);
    snprintf(path, sizeof path, "%s/save_0", root), mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/save_0/main", root);
    assert(write_file(path, file, len + 32));
}

int main(int argc, char **argv) {
    if (argc > 1) return sv_prologue_skip(argv[1]) ? 0 : 3;
    // a scene still going on: asked, then skipped
    setenv("LARECOMP_NUZLOCKE", "1", 1);
    make("a", "InProgress", true);
    // an adventure begun in another session: nothing to ask, but the Nuzlocke mode is told of every save (its catches are written then)
    rt_sv_prologue_saved("a/save_0", "violet"), assert(!rt_sv_prologue_screen() && commits == 1);
    rt_sv_prologue_saved("a/save_0", "scarlet"), assert(!rt_sv_prologue_screen() && !asked && commits == 2);
    commits = 0, assert(no_save() && new_adventure);
    rt_sv_prologue_saved("a", "violet"), assert(!rt_sv_prologue_screen() && !commits);
    rt_sv_prologue_saved("a/save_0", "arceus"), assert(!rt_sv_prologue_screen() && !commits);
    rt_sv_prologue_saved("a/save_0", "violet"), assert(rt_sv_prologue_screen());
    rt_sv_prologue_answer(false), assert(!rt_sv_prologue_screen() && !reboots);
    rt_sv_prologue_saved("a/save_0", "violet"), assert(!rt_sv_prologue_screen());  // (once)
    sv_prologue_reset(), no_save();
    rt_sv_prologue_saved("a/save_0", "scarlet"), rt_sv_prologue_answer(true), assert(reboots == 1 && mode_picked < 0);
    size_t n = len;
    static uint8_t was[sizeof file];
    memcpy(was, file, len + 32);
    assert(sv_prologue_skip("a"));
    Save s;
    assert(save_read("a/save_0/main", &s) && s.n == n);  // (its hash holds)
    char st[16];
    scene_state(&s, "common_0020", st), assert(!strcmp(st, "End"));
    scene_state(&s, "common_0080", st), assert(!strcmp(st, "Start"));
    Block b;
    assert(find_block(&s, 0x11111111, &b) && b.len == 4);
    Stream t = stream(b.key);
    for (uint32_t i = 0; i < 4; i++) assert((b.p[5 + i] ^ stream_at(&t, 5 + i)) == "kept"[i]);
    assert(find_block(&s, 0x22222222, &b) && b.type == 2);
    for (size_t at = 0; at < sizeof PROLOGUE;) {  // every change of the table is there
        const uint8_t *e = PROLOGUE + at;
        assert(find_block(&s, rd32(e), &b) && b.type == e[4]);
        at += 6, t = stream(b.key);
        for (int i = 0; i < e[5]; i++) {
            const uint8_t *r = PROLOGUE + at;
            for (uint32_t k = 0, o = b.head + (r[0] | r[1] << 8); k < r[2]; k++) assert((b.p[o + k] ^ stream_at(&t, o + k)) == r[3 + k]);
            at += 3 + r[2];
        }
    }
    free(s.p);
    assert(save_read("a/backups/main_before_skip.bak", &s)), pad(s.p, s.n), assert(!memcmp(s.p, was, n + 32)), free(s.p);
    assert(!sv_prologue_skip("a"));  // already past the bedroom
    // on the enrollment screen: the game is made to save first, then it restarts
    make("f", "None", true), sv_prologue_reset(), reboots = 0;
    no_save(), asked = true, asking = ASK_SKIP, phase = PHASE_ENROLLED, rt_sv_prologue_answer(true);
    assert(rt_sv_prologue_busy() && rt_sv_prologue_screen() && !reboots);
    phase = PHASE_SAVING, phase_ns = now_ns;
    rt_sv_prologue_script(0, 0), assert(phase == PHASE_SAVING && !reboots);
    rt_sv_prologue_saved("f/save_0", "violet"), assert(phase == PHASE_SAVED);
    rt_sv_prologue_script(0, 0), assert(!reboots);
    now_ns += 2000000000ull, rt_sv_prologue_script(0, 0), assert(reboots == 1 && !rt_sv_prologue_screen());
    assert(sv_prologue_skip("f"));
    // no save comes: the question is left for the first one
    sv_prologue_reset(), asked = true, phase = PHASE_SAVING, phase_ns = now_ns, now_ns += 13000000000ull;
    rt_sv_prologue_script(0, 0), assert(!asked && !rt_sv_prologue_screen() && reboots == 1);
    // past the prologue, a block missing, a damaged file, none: the save stays as it is
    make("b", "End", true), assert(!sv_prologue_skip("b"));
    make("c", "Start", false), assert(!sv_prologue_skip("c"));
    sv_prologue_reset(), no_save(), rt_sv_prologue_saved("c/save_0", "violet"), assert(!rt_sv_prologue_screen());
    make("d", "Start", true), file[100] ^= 1, assert(write_file("d/save_0/main", file, len + 32)), assert(!sv_prologue_skip("d"));
    assert(!sv_prologue_skip("none"));
    // a replace that fails: the save is the one it was, nothing is left beside it; one that fails for a moment: done
    make("g", "Start", true), fail_replace = 100, assert(!sv_prologue_skip("g"));
    assert(save_read("g/save_0/main", &s) && in_prologue(&s)), free(s.p);
    assert(access("g/save_0/main.skip", F_OK) && access("g/backups/main_before_skip.bak.skip", F_OK));
    fail_replace = 2, assert(sv_prologue_skip("g") && !fail_replace);
    // off: nothing is asked
    setenv("LARECOMP_NUZLOCKE", "0", 1), sv_prologue_reset(), no_save();
    make("e", "Start", true), rt_sv_prologue_saved("e/save_0", "violet"), assert(!rt_sv_prologue_screen());
    assert(!forced());
    // the player picks: the mode first, then the skip, in either mode
    unsetenv("LARECOMP_NUZLOCKE"), sv_prologue_reset(), no_save(), reboots = 0;
    assert(first_question() == ASK_MODE);
    asked = true, phase = PHASE_ENROLLED, asking = first_question(), rt_sv_prologue_choose(false);
    assert(!mode_picked && !mode_saved && rt_sv_prologue_question() == ASK_SKIP);
    rt_sv_prologue_answer(false), assert(!rt_sv_prologue_screen() && phase == PHASE_NONE && !reboots);
    phase = PHASE_ENROLLED, asking = ASK_MODE, rt_sv_prologue_choose(false), rt_sv_prologue_answer(true);
    assert(rt_sv_prologue_busy() && !reboots), phase = PHASE_NONE;  // (the save is asked of the game, as a Nuzlocke's)
    commits = 0, rt_sv_prologue_saved("e/save_0", "violet"), assert(commits == 1 && !rt_sv_prologue_screen());
    phase = PHASE_ENROLLED, asking = ASK_MODE, rt_sv_prologue_choose(true);
    assert(mode_picked == 1 && !mode_saved && rt_sv_prologue_question() == ASK_SKIP);
    rt_sv_prologue_answer(false), assert(!rt_sv_prologue_screen() && !reboots);
    sv_prologue_reset(), no_save(), rt_sv_prologue_saved("e/save_0", "scarlet"), assert(rt_sv_prologue_question() == ASK_MODE);
    rt_sv_prologue_choose(false), assert(!mode_picked && mode_saved), rt_sv_prologue_answer(true), assert(reboots == 1);  // (the bedroom's save)
    sv_prologue_reset(), no_save(), rt_sv_prologue_saved("e/save_0", "scarlet"), assert(rt_sv_prologue_question() == ASK_MODE);
    rt_sv_prologue_choose(true), assert(mode_picked == 1 && mode_saved && rt_sv_prologue_question() == ASK_SKIP);
    asked = false, asking = ASK_NOTHING, assert(first_question() == ASK_SKIP);  // (the mode isn't asked twice)
    g_save_dir = "e", sv_prologue_reset(), assert(!no_save() && !new_adventure);
    puts("ok");
    return 0;
}
