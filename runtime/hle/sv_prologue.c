// Pokémon Scarlet / Violet: a new adventure's questions, normal or Nuzlocke and, for a Nuzlocke, "skip the prologue"
// (user 2026-12-23). The player is asked as soon as the language, the name and the looks are chosen, on the "Enrollment complete!" screen: two minutes of scenes come before the
// game's own first save, so the game is made to save there and then (its scripts, below). That save is changed to what it
// is just before the choice of the starter, at Nemona's house (scenes ended, the place, uniform, bag and menu unlocks:
// sv_prologue_table.h), and booted. What the player chose isn't touched, nor is what the wild world did.
//
// The save (SCBlock format, as PKHeX's SwishCrypto reads it): the whole file XORed with a fixed pad, then blocks of key,
// type and data, each XORed with a stream made from its key, and at the end a SHA-256. No changed block changes size, so
// the new bytes are put in place. Anything not as expected and the save is left alone.
//
// The table was made from Violet's saves and is Scarlet's too: against a Scarlet save of just after the starter, every
// flag, scene and piece of the wardrobe is the same (what isn't: places, and what the game draws by lot each day).
#include "../hle.h"
#include "../rt.h"
#include "../settings.h"
#include "sv_prologue_table.h"
#include <errno.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

void rt_request_skip_prologue(void);                // runtime/main.c
void menu_notice(const char *text, int seconds);    // runtime/ui/menu.mm

static const uint8_t PAD[127] = {
    0xa0, 0x92, 0xd1, 0x06, 0x07, 0xdb, 0x32, 0xa1, 0xae, 0x01, 0xf5, 0xc5, 0x1e, 0x84, 0x4f, 0xe3,
    0x53, 0xca, 0x37, 0xf4, 0xa7, 0xb0, 0x4d, 0xa0, 0x18, 0xb7, 0xc2, 0x97, 0xda, 0x5f, 0x53, 0x2b,
    0x75, 0xfa, 0x48, 0x16, 0xf8, 0xd4, 0x8a, 0x6f, 0x61, 0x05, 0xf4, 0xe2, 0xfd, 0x04, 0xb5, 0xa3,
    0x0f, 0xfc, 0x44, 0x92, 0xcb, 0x32, 0xe6, 0x1b, 0xb9, 0xb1, 0x2e, 0x01, 0xb0, 0x56, 0x53, 0x36,
    0xd2, 0xd1, 0x50, 0x3d, 0xde, 0x5b, 0x2e, 0x0e, 0x52, 0xfd, 0xdf, 0x2f, 0x7b, 0xca, 0x63, 0x50,
    0xa4, 0x67, 0x5d, 0x23, 0x17, 0xc0, 0x52, 0xe1, 0xa6, 0x30, 0x7c, 0x2b, 0xb6, 0x70, 0x36, 0x5b,
    0x2a, 0x27, 0x69, 0x33, 0xf5, 0x63, 0x7b, 0x36, 0x3f, 0x26, 0x9b, 0xa3, 0xed, 0x7a, 0x53, 0x00,
    0xa4, 0x48, 0xb3, 0x50, 0x9e, 0x14, 0xa0, 0x52, 0xde, 0x7e, 0x10, 0x2b, 0x1b, 0x77, 0x6e};
static const uint8_t INTRO[64] = {
    0x9e, 0xc9, 0x9c, 0xd7, 0x0e, 0xd3, 0x3c, 0x44, 0xfb, 0x93, 0x03, 0xdc, 0xeb, 0x39, 0xb4, 0x2a,
    0x19, 0x47, 0xe9, 0x63, 0x4b, 0xa2, 0x33, 0x44, 0x16, 0xbf, 0x82, 0xa2, 0xba, 0x63, 0x55, 0xb6,
    0x3d, 0x9d, 0xf2, 0x4b, 0x5f, 0x7b, 0x6a, 0xb2, 0x62, 0x1d, 0xc2, 0x1b, 0x68, 0xe5, 0xc8, 0xb5,
    0x3a, 0x05, 0x90, 0x00, 0xe8, 0xa8, 0x10, 0x3d, 0xe2, 0xec, 0xf0, 0x0c, 0xb2, 0xed, 0x4f, 0x6d};
static const uint8_t OUTRO[64] = {
    0xd6, 0xc0, 0x1c, 0x59, 0x8b, 0xc8, 0xb8, 0xcb, 0x46, 0xe1, 0x53, 0xfc, 0x82, 0x8c, 0x75, 0x75,
    0x13, 0xe0, 0x45, 0xdf, 0x32, 0x69, 0x3c, 0x75, 0xf0, 0x59, 0xf8, 0xd9, 0xa2, 0x5f, 0xb2, 0x17,
    0xe0, 0x80, 0x52, 0xdb, 0xea, 0x89, 0x73, 0x99, 0x75, 0x79, 0xaf, 0xcb, 0x2e, 0x80, 0x07, 0xe6,
    0xf1, 0x26, 0xe0, 0x03, 0x0a, 0xe6, 0x6f, 0xf6, 0x41, 0xbf, 0x7e, 0x59, 0xc2, 0xae, 0x55, 0xfd};

static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }
static void sha_block(uint32_t h[8], const uint8_t *p) {
    static const uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
        0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
        0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
        0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
        0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
        0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
        0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
        0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; i++) w[i] = (uint32_t)p[4 * i] << 24 | (uint32_t)p[4 * i + 1] << 16 | (uint32_t)p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + (ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, h, sizeof v);
    for (int i = 0; i < 64; i++) {
        uint32_t a = v[7] + (ror(v[4], 6) ^ ror(v[4], 11) ^ ror(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
        uint32_t b = (ror(v[0], 2) ^ ror(v[0], 13) ^ ror(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof *v);
        v[4] += a, v[0] = a + b;
    }
    for (int i = 0; i < 8; i++) h[i] += v[i];
}
// The file's hash: of INTRO, its bytes and OUTRO. INTRO and OUTRO are a block each, so the whole is taken in three parts
static void save_hash(const uint8_t *p, size_t n, uint8_t out[32]) {
    uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t end[256] = {0};
    size_t whole = n / 64 * 64, m = n - whole, len;
    sha_block(h, INTRO);
    for (size_t i = 0; i < whole; i += 64) sha_block(h, p + i);
    memcpy(end, p + whole, m), memcpy(end + m, OUTRO, 64), end[m + 64] = 0x80;
    len = (m + 64 + 9 + 63) / 64 * 64;
    uint64_t bits = (64 + n + 64) * 8;
    for (int i = 0; i < 8; i++) end[len - 1 - i] = (uint8_t)(bits >> 8 * i);
    for (size_t i = 0; i < len; i += 64) sha_block(h, end + i);
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}

// The stream a block is XORed with: 32 bits at a time from its key
typedef struct { uint32_t s, at; } Stream;
static uint32_t step(uint32_t s) { return s ^= s << 2, s ^= s >> 15, s ^= s << 13; }
static Stream stream(uint32_t key) {
    Stream t = {key, 0};
    for (int i = __builtin_popcount(key); i-- > 0;) t.s = step(t.s);
    return t;
}
static uint8_t stream_at(Stream *t, uint32_t at) {  // (forward only)
    for (; t->at / 4 < at / 4; t->at = t->at / 4 * 4 + 4) t->s = step(t->s);
    return (uint8_t)(t->s >> 8 * (at % 4));
}

typedef struct { uint8_t *p; size_t n; } Save;  // (its bytes without the fixed pad and the hash)
typedef struct { uint32_t key, head, len; uint8_t type, *p; } Block;  // p: its type's byte; head: bytes before the data
static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint64_t rd64(const uint8_t *p) { return rd32(p) | (uint64_t)rd32(p + 4) << 32; }
static bool next_block(const Save *s, size_t *at, Block *b) {
    static const uint8_t size[18] = {[3] = 1, [8] = 1, [9] = 2, [10] = 4, [11] = 8, [12] = 1, [13] = 2, [14] = 4, [15] = 8, [16] = 4, [17] = 8};
    if (*at + 10 > s->n) return false;
    b->key = rd32(s->p + *at), b->p = s->p + *at + 4;
    uint8_t h[6];
    Stream t = stream(b->key);
    for (int i = 0; i < 6; i++) h[i] = b->p[i] ^ stream_at(&t, (uint32_t)i);
    b->type = h[0], b->head = 1, b->len = 0;
    if (b->type == 4) b->head = 5, b->len = rd32(h + 1);
    else if (b->type == 5) {
        if (h[5] >= 18 || !size[h[5]] || rd32(h + 1) > s->n) return false;
        b->head = 6, b->len = rd32(h + 1) * size[h[5]];
    } else if (b->type < 1 || b->type > 17 || (b->type > 3 && b->type < 8)) return false;
    else if (b->type > 3) b->len = size[b->type];
    if (b->len > s->n || *at + 4 + b->head + b->len > s->n) return false;
    *at += 4 + b->head + b->len;
    return true;
}
static bool find_block(const Save *s, uint32_t key, Block *b) {
    for (size_t at = 0; next_block(s, &at, b);) if (b->key == key) return true;
    return false;
}

static void pad(uint8_t *p, size_t n) { for (size_t i = 0; i < n; i++) p[i] ^= PAD[i % sizeof PAD]; }

static bool save_read(const char *path, Save *s) {
    FILE *f = fopen(path, "rb");
    uint8_t h[32];
    long n = 0;
    s->p = NULL;
    if (f && !fseek(f, 0, SEEK_END) && (n = ftell(f)) > 1024 && n < 64 << 20 && !fseek(f, 0, SEEK_SET) && (s->p = malloc((size_t)n)) &&
        fread(s->p, 1, (size_t)n, f) == (size_t)n) {
        s->n = (size_t)n - 32;
        save_hash(s->p, s->n, h);
        if (!memcmp(h, s->p + s->n, 32)) { fclose(f); pad(s->p, s->n); return true; }
    }
    if (f) fclose(f);
    free(s->p), s->p = NULL;
    return false;
}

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

static bool write_file(const char *path, const uint8_t *p, size_t n) {
    char tmp[1300];
    snprintf(tmp, sizeof tmp, "%s.skip", path);
    FILE *f = fopen(tmp, "wb");
    bool ok = f && fwrite(p, 1, n, f) == n && !fflush(f) && !fsync(fileno(f));
    if (f && fclose(f)) ok = false;
#ifdef _WIN32
    if (ok) unlink(path);  // (rename doesn't replace there; the bedroom's save is in backups/ by now)
#endif
    if (ok && !rename(tmp, path)) return true;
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
    if (!nuzlocke) phase = PHASE_NONE;  // (a normal adventure: nothing else)
    asking = nuzlocke ? ASK_SKIP : ASK_NOTHING;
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
static bool lua_run(uint64_t L, const uint8_t *f, const LuaValue *args, int n) {
    bool trusted = false;
    Cpu *c = kernel_diag_cpu(&trusted), *mine = trusted ? aligned_alloc(16, (sizeof(Cpu) + 15) / 16 * 16) : NULL;
    if (!mine) return false;
    memcpy(mine, c, sizeof *mine);
    mine->sp = (c->sp - 0x1000) & ~15ull;
    uint64_t *top = (uint64_t *)(uintptr_t)(L + 0x10), was = *top;
    memcpy((void *)(uintptr_t)was, f, 9);
    for (int i = 0; i < n; i++) memcpy((void *)(uintptr_t)(was + 16 * (uint64_t)(i + 1)), &args[i], 9);
    *top = was + 16 * (uint64_t)(n + 1);
    mine->x[0] = L, mine->x[1] = (uint64_t)n;
    for (int i = 2; i < 6; i++) mine->x[i] = 0;  // (no result, no handler, no continuation)
    guest_call(mine, LUA_PCALLK);
    bool ok = !(uint32_t)mine->x[0];
    if (!ok) *top -= 16;  // (the error's message)
    free(mine);
    return ok;
}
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
