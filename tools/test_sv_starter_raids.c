// tools/test_sv_starter_raids.py: runtime/hle/sv_starter_raids.c on saves made here
#include "hle/sv_save_format.h"
#include "hle/enhancements.h"
#include <assert.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <unistd.h>

void sv_starter_raids_save_read(const char *path, uint8_t *p, uint64_t size);
static bool on, paradox, wake, shiny_cheat, no_files;
int rt_sv_tera_raid_shiny_on(void) { return shiny_cheat; }
uint64_t g_program_id = 0x0100A3D008C5C000ull;  // Scarlet
static char logged[2000];
bool rt_enhancement_on(const char *env) {
    if (!strcmp(env, "LARECOMP_SV_PARADOX_RAIDS")) return paradox;
    if (!strcmp(env, "LARECOMP_SV_WAKE_LEAVES_RAIDS")) return wake;
    assert(!strcmp(env, "LARECOMP_SV_STARTER_RAIDS"));
    return on;
}
void rt_log(const char *fmt, ...) { va_list a; va_start(a, fmt), vsnprintf(logged, sizeof logged, fmt, a), va_end(a); }
int fs_replace_file(const char *from, const char *to) { return no_files ? -1 : rename(from, to); }

enum { ENEMIES, GROUPS, REWARDS, LOTTERY, ID, CRYSTALS, GROUP_OF, FIVE_STARS, OTHER, QUEST_1, QUEST_2, N };
static uint32_t KEY[N] = {0x0520a1b0, 0x095451e4, 0x7d6c2b82, 0xa52b4811, 0x37b99b4d, 0xcaac8800, 0x292b0e45, 0x9535f471, 0x12345678,
    0, 0};  // (FIVE_STARS: a yes or no; the last two: the states of Perrin's two events, set in main)
static uint32_t LEN[N] = {30000, 88, 27456, 53464, 4, 3224, 400, 0, 777, 32, 32};
static uint8_t five = 2;  // the 5-star raids: 2 open, 1 not
static uint8_t data[N][60000], got[N][60000], file[200000], was[200000];
static size_t len;
static void add(const uint8_t *p, size_t n) { memcpy(file + len, p, n), len += n; }
static void make_save(void) {  // from data
    len = 0;
    for (int i = 0; i < N; i++) {
        uint8_t h[5] = {4, (uint8_t)LEN[i], (uint8_t)(LEN[i] >> 8), (uint8_t)(LEN[i] >> 16), 0};
        Stream t = stream(KEY[i]);
        add((const uint8_t *)&KEY[i], 4);
        if (i == FIVE_STARS) { uint8_t type = five ^ stream_at(&t, 0); add(&type, 1); continue; }  // (its type is all of it)
        size_t at = len;
        add(h, 5), add(data[i], LEN[i]);
        for (uint32_t k = 0; k < 5 + LEN[i]; k++) file[at + k] ^= stream_at(&t, k);
    }
    pad(file, len), save_hash(file, len, file + len), len += 32;
}
static void look(void) {  // -> got; its hash must be right
    static uint8_t copy[200000];
    Save s = {copy, 0};
    Block b;
    memcpy(copy, file, len), assert(save_open(&s, len));
    for (int i = 0; i < N; i++) {
        assert(find_block(&s, KEY[i], &b) && b.len == LEN[i]);
        if (i == FIVE_STARS) assert(b.type == five);
        Stream t = stream(KEY[i]);
        for (uint32_t k = 0; k < b.len; k++) got[i][k] = b.p[b.head + k] ^ stream_at(&t, b.head + k);
    }
}
static uint32_t *crystal(uint8_t *d, int i) { return (uint32_t *)(void *)(d + 16 + 32 * i); }
static void fresh(bool event) {  // a save with 69 crystals and, if so, somebody else's event with 3 of them
    memset(data, 0, sizeof data);
    memset(data[GROUP_OF], 255, LEN[GROUP_OF]);
    for (uint32_t i = 0; i < 777; i++) data[OTHER][i] = (uint8_t)(i * 7);
    for (int i = 0; i < 100; i++) crystal(data[CRYSTALS], i)[0] = i < 40 || (i > 60 && i < 90), crystal(data[CRYSTALS], i)[4] = 1000u + (uint32_t)i;
    crystal(data[CRYSTALS], 0)[0] = 0, crystal(data[CRYSTALS], 2)[6] = 1;  // (0: taken; 2: a black one)
    if (event) {
        for (int k = ENEMIES; k < ID; k++) for (uint32_t i = 0; i < LEN[k]; i++) data[k][i] = (uint8_t)(i * 31 + (uint32_t)k);
        *(uint32_t *)(void *)data[ID] = 2026102301;
        crystal(data[CRYSTALS], 1)[6] = 2, crystal(data[CRYSTALS], 7)[6] = 3, crystal(data[CRYSTALS], 80)[6] = 2;
        data[GROUP_OF][4] = 1, data[GROUP_OF][28] = 2, data[GROUP_OF][320] = 5, memset(data[GROUP_OF] + 5, 0, 3), memset(data[GROUP_OF] + 29, 0, 3), memset(data[GROUP_OF] + 321, 0, 3);
    }
    make_save(), memcpy(was, file, len);
}
static void again(void) { memcpy(data, got, sizeof data), make_save(), memcpy(was, file, len); }  // the game saves what it has
static void reads(bool with) { on = with, *logged = 0, sv_starter_raids_save_read("a/save_0/main", file, len), look(); }
static bool same(void) { return !memcmp(was, file, len); }
static int kinds(int kind) { int n = 0; for (int i = 0; i < 100; i++) n += crystal(got[CRYSTALS], i)[6] == (uint32_t)kind; return n; }
// the nine: three of each group, in the list's order; no other crystal is of a group
static void groups(int want) {
    int n = 0;
    for (int i = 0; i < 100; i++) {
        int32_t g = (int32_t)rd32(got[GROUP_OF] + 4 * i);
        assert(crystal(got[CRYSTALS], i)[6] == 2 ? g == n++ / 3 + 1 : g == -1);
    }
    assert(n == want);
}
static bool there(const char *p) { struct stat st; return !stat(p, &st); }
static void folder(void) { assert(!system("rm -rf a && mkdir -p a/save_0")); }

// what an event of ours has: its number, its species (a group each, the last `locked` of them never shiny), how many a day
typedef struct { uint32_t id; int n, locked, species[7], each[7], shiny; } Want;  // shiny: the last `shiny` are always shiny
static const Want STARTERS_ONLY = {2026122670u, 3, 0, {906, 909, 912}, {3, 3, 3}, 0};
static const Want SCARLET_PARADOXES = {2026123100u, 2, 2, {1020, 1019}, {2, 2}, 0};
static const Want VIOLET_PARADOXES = {2026123100u, 2, 2, {1017, 1018}, {2, 2}, 0};
static const Want BOTH = {2026123200u, 5, 2, {906, 909, 912, 1020, 1019}, {3, 3, 3, 2, 2}, 0};
// the crystals of the first day: each species' own, in the list's order; no other crystal is of a group
static void crystals_of(const Want *w) {
    int n = 0, group = 0, left = w->each[0];
    for (int i = 0; i < 100; i++) {
        int32_t g = (int32_t)rd32(got[GROUP_OF] + 4 * i);
        if (crystal(got[CRYSTALS], i)[6] != 2) { assert(g == -1); continue; }
        if (!left) left = w->each[++group];
        assert(group < w->n && g == group + 1), left--, n++;
    }
    assert(group == w->n - 1 && !left && n == kinds(2));
}
// Perrin's two events, as the save says them
static void quest(const char *first, const char *second) {
    memset(data[QUEST_1], 0, 32), memset(data[QUEST_2], 0, 32);
    strcpy((char *)data[QUEST_1], first), strcpy((char *)data[QUEST_2], second);
    make_save(), memcpy(was, file, len);
}

// ---- the tables, as a reader of FlatBuffers follows them
static const uint8_t *T;
static uint32_t Tn;
static uint32_t at32(uint32_t p) { assert(p % 4 == 0 && p + 4 <= Tn); return rd32(T + p); }
static uint32_t to(uint32_t p) { uint32_t v = at32(p); assert(v && p + v < Tn); return p + v; }
static uint32_t field(uint32_t t, uint32_t i, uint32_t size) {  // where it is, 0: left out
    uint32_t v = t - at32(t), n = (uint32_t)T[v] | T[v + 1] << 8, whole = (uint32_t)T[v + 2] | T[v + 3] << 8;
    assert(v < Tn && v % 2 == 0 && n >= 4 && v + n <= Tn && t + whole <= Tn);
    if (4 + 2 * i >= n) return 0;
    uint32_t f = (uint32_t)T[v + 4 + 2 * i] | T[v + 5 + 2 * i] << 8;
    assert(!f || (f + size <= whole && (t + f) % size == 0));
    return f ? t + f : 0;
}
static uint64_t num(uint32_t t, uint32_t i, uint32_t size) { uint64_t v = 0; uint32_t f = field(t, i, size); if (f) memcpy(&v, T + f, size); return v; }
static uint32_t sub(uint32_t t, uint32_t i) { uint32_t f = field(t, i, 4); assert(f); return to(f); }
static uint32_t entries(int block, uint32_t *n) { T = got[block], Tn = LEN[block]; uint32_t v = sub(to(0), 0); *n = at32(v); return v + 4; }

static void is_event(const Want *w) {
    static const int LEVEL[5] = {12, 20, 35, 45, 75};
    uint32_t n, e = entries(ENEMIES, &n), seen[7][5] = {{0}};
    assert((int)n == 5 * w->n);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t r = sub(to(e + 4 * i), 0), group = (uint32_t)num(r, 2, 1), star = (uint32_t)num(r, 3, 4);
        assert(group >= 1 && (int)group <= w->n && star >= 1 && star <= 5 && !seen[group - 1][star - 1]++);
        assert(!num(r, 0, 2) && num(r, 1, 4) == w->id + 1 + i && num(r, 4, 1) && num(r, 5, 8) && num(r, 6, 8) && num(r, 7, 1) == 1);
        uint32_t mon = sub(r, 9), size = sub(r, 10), boss = sub(r, 11), time = sub(r, 12);
        assert((int)num(mon, 0, 2) == w->species[group - 1] && (int)num(mon, 4, 4) == LEVEL[star - 1] && num(r, 8, 1) == num(mon, 4, 4));
        for (uint32_t k = 7; k <= 10; k++) assert(!num(sub(mon, k), 0, 2));
        assert(num(mon, 11, 4) == 1 && num(mon, 14, 4) == 1 && num(mon, 16, 1) >= 1 && num(mon, 13, 4) == (star >= 3));
        assert((int)num(mon, 18, 4) == ((int)group > w->n - w->shiny ? 2 : (int)group > w->n - w->locked));  // (RARE, NO_RARE)
        assert(!num(sub(mon, 15), 0, 4) && !num(sub(mon, 17), 5, 4) && !num(size, 0, 4) && !num(time, 0, 1));
        assert(num(boss, 0, 2) >= 500 && !!num(boss, 1, 1) == (star >= 4) && !!num(boss, 3, 2) == (star >= 4));
        for (uint32_t k = 10; k <= 15; k++) assert(!num(sub(boss, k), 0, 2));
    }
    e = entries(GROUPS, &n), assert(n == 1);
    uint32_t g = to(e), c = sub(g, 1);
    assert(num(g, 0, 4) == w->id);
    for (uint32_t i = 0; i < 10; i++) assert(field(c, i, 1) && (int)num(c, i, 1) == ((int)i < w->n ? w->each[i] : 0));
    entries(REWARDS, &n), assert(!n), entries(LOTTERY, &n), assert(!n);
    assert(rd32(got[ID]) == w->id && !memcmp(got[OTHER], data[OTHER], LEN[OTHER]) && !memcmp(got[CRYSTALS], data[CRYSTALS], 16));
}

static void the_paradoxes(void) {
    static uint8_t theirs[ID + 1][60000];
    // the quest not done, or half: nothing of them, the save as it was; the starters alone are there as ever
    for (int k = 0; k < 3; k++) {
        folder(), fresh(true), quest(k == 1 ? "End" : "None", k == 2 ? "End" : "InProgress"), paradox = true;
        reads(false), assert(same() && !there("a/backups") && strstr(logged, "wait"));
        reads(true), is_event(&STARTERS_ONLY), crystals_of(&STARTERS_ONLY);
    }
    // done: theirs, by the game that runs, and the save's own event kept and back
    folder(), fresh(true), quest("End", "End"), memcpy(theirs, data, sizeof theirs);
    reads(false), is_event(&SCARLET_PARADOXES), crystals_of(&SCARLET_PARADOXES), assert(kinds(2) == 4 && strstr(logged, "Paradoxes"));
    again(), reads(false), assert(same());
    // the starters too: one event with both, never ours kept as the save's; then one of them off; then both
    again(), reads(true), is_event(&BOTH), crystals_of(&BOTH), assert(kinds(2) == 13);
    paradox = false, again(), reads(true), is_event(&STARTERS_ONLY), crystals_of(&STARTERS_ONLY);
    paradox = true, again(), reads(true), is_event(&BOTH);
    paradox = false, again(), reads(false), assert(!memcmp(got, theirs, sizeof theirs) && !kinds(2) && strstr(logged, "back"));
    // Violet, and a game that is neither
    paradox = true, g_program_id = 0x01008F6008C5E000ull;
    folder(), fresh(false), quest("End", "End"), reads(false), is_event(&VIOLET_PARADOXES), crystals_of(&VIOLET_PARADOXES);
    g_program_id = 1, folder(), fresh(false), quest("End", "End"), reads(false), assert(same());
    // the tests' variable: without the quest
    g_program_id = 0x0100A3D008C5C000ull, folder(), fresh(false), setenv("LARECOMP_SV_PARADOX_RAIDS_ANY", "1", 1);
    reads(false), is_event(&SCARLET_PARADOXES), unsetenv("LARECOMP_SV_PARADOX_RAIDS_ANY");
    paradox = false;
}

static const Want WAKE_ONLY = {2026123300u, 2, 2, {980, 987}, {2, 2}, 0};
static const Want ALL_THREE = {2026123600u, 7, 4, {906, 909, 912, 1017, 1018, 980, 987}, {3, 3, 3, 2, 2, 2, 2}, 0};
static const Want WAKE_SHINY = {2026123350u, 2, 2, {980, 987}, {2, 2}, 2};
static const Want ALL_SHINY = {2026123650u, 7, 4, {906, 909, 912, 1017, 1018, 980, 987}, {3, 3, 3, 2, 2, 2, 2}, 2};
static void the_wake_and_leaves(void) {
    static uint8_t theirs[ID + 1][60000];
    g_program_id = 0x0100A3D008C5C000ull, wake = true;
    // the 5-star raids shut: nothing of them
    five = 1, folder(), fresh(true), reads(false), assert(same() && !there("a/backups") && strstr(logged, "5-star"));
    reads(true), is_event(&STARTERS_ONLY);
    // the tests' variable
    again(), setenv("LARECOMP_SV_WAKE_LEAVES_RAIDS_ANY", "1", 1), reads(false), is_event(&WAKE_ONLY), unsetenv("LARECOMP_SV_WAKE_LEAVES_RAIDS_ANY");
    // open: both in both games, and the save's own event back when off
    five = 2;
    for (int violet = 0; violet < 2; violet++) {
        g_program_id = violet ? 0x01008F6008C5E000ull : 0x0100A3D008C5C000ull;
        folder(), fresh(true), memcpy(theirs, data, sizeof theirs), reads(false), is_event(&WAKE_ONLY), crystals_of(&WAKE_ONLY), assert(kinds(2) == 4);
        again(), reads(false), assert(same());
        wake = false, again(), reads(false), assert(!memcmp(got, theirs, sizeof theirs) && !kinds(2)), wake = true;
    }
    // all three at once (Violet)
    folder(), fresh(false), quest("End", "End"), paradox = true, reads(true), is_event(&ALL_THREE), crystals_of(&ALL_THREE), assert(kinds(2) == 17);
    // the shiny cheat: these two alone; turned on or off with the event there, it is made anew, never ours kept as the save's
    shiny_cheat = true, again(), reads(true), is_event(&ALL_SHINY), assert(kinds(2) == 17);
    paradox = false, folder(), fresh(true), memcpy(theirs, data, sizeof theirs), reads(false), is_event(&WAKE_SHINY);
    shiny_cheat = false, again(), reads(false), is_event(&WAKE_ONLY), shiny_cheat = true, again(), reads(false), is_event(&WAKE_SHINY);
    wake = false, again(), reads(false), assert(!memcmp(got, theirs, sizeof theirs) && !kinds(2));
    // (on without them: the other events are as ever)
    folder(), fresh(false), reads(true), is_event(&STARTERS_ONLY), shiny_cheat = false;
}

int main(void) {
    KEY[QUEST_1] = 0x689942de, KEY[QUEST_2] = 0x0c0c17cb;  // EventSystem_Event_s2_side02_0010 / _0020_CurrentState
    // off, never on: nothing is touched, with an event or without
    for (int e = 0; e < 2; e++) folder(), fresh(e), reads(false), assert(same() && !there("a/backups") && !there("a/save_0/raid_event_before.bin"));

    // a save that never had an event: the first nine crystals that are there and ordinary, at once; the rest as it was
    folder(), fresh(false), reads(true), is_event(&STARTERS_ONLY);
    assert(kinds(2) == 9 && crystal(got[CRYSTALS], 1)[6] == 2 && crystal(got[CRYSTALS], 2)[6] == 1 && crystal(got[CRYSTALS], 3)[6] == 2 && crystal(got[CRYSTALS], 10)[6] == 2 && !crystal(got[CRYSTALS], 11)[6]);
    for (int i = 0; i < 100; i++) assert(!memcmp(crystal(got[CRYSTALS], i), crystal(data[CRYSTALS], i), 24));
    groups(9);
    assert(there("a/backups/main_before_starter_raids.bak") && !there("a/save_0/raid_event_before.bin"));
    // saved, and read again: it stays as the game has it (a crystal taken isn't back)
    again(), crystal(data[CRYSTALS], 1)[0] = 0, crystal(data[CRYSTALS], 1)[6] = 0, make_save(), memcpy(was, file, len);
    reads(true), assert(same()), reads(true), assert(same());
    // off: as if there had never been one
    reads(false), assert(!same() && !kinds(2)), groups(0);
    for (int k = ENEMIES; k <= ID; k++) for (uint32_t i = 0; i < LEN[k]; i++) assert(!got[k][i]);
    again(), reads(false), assert(same());

    // somebody else's event: kept, and back, byte for byte
    static uint8_t theirs[ID + 1][60000];
    folder(), fresh(true), memcpy(theirs, data, sizeof theirs), reads(true), is_event(&STARTERS_ONLY), assert(kinds(2) == 9 && !kinds(3) && strstr(logged, "kept")), groups(9);
    again(), reads(false), assert(!memcmp(got, theirs, sizeof theirs) && !kinds(2) && strstr(logged, "back")), groups(0);
    // an older version's event of ours: the new one takes its place at once, and the save's own is still the one kept
    folder(), fresh(true), reads(true), again(), *(uint32_t *)(void *)data[ID] = 2026122610, data[ENEMIES][100] ^= 1;
    for (int i = 0, n = 0; i < 100; i++) if (crystal(data[CRYSTALS], i)[6] == 2 && n++ >= 3) crystal(data[CRYSTALS], i)[6] = 0;
    memset(data[GROUP_OF], 255, LEN[GROUP_OF]);  // (as those builds left it)
    make_save(), reads(true), is_event(&STARTERS_ONLY), assert(kinds(2) == 9 && strstr(logged, "instead")), groups(9);
    again(), *(uint32_t *)(void *)data[ID] = 2026122650, memset(data[GROUP_OF], 255, LEN[GROUP_OF]), make_save(), reads(true), is_event(&STARTERS_ONLY), groups(9);
    again(), reads(false), assert(!memcmp(got, theirs, sizeof theirs) && !kinds(2));
    // (turned off with it still there: the same)
    folder(), fresh(true), reads(true), again(), *(uint32_t *)(void *)data[ID] = 2026122610, make_save(), reads(false), assert(!memcmp(got, theirs, sizeof theirs) && !kinds(2));
    folder(), fresh(true), reads(true), again(), reads(false);
    // the backup is the file before the first time, and stays that one
    struct stat a, b;
    assert(!stat("a/backups/main_before_starter_raids.bak", &a) && (size_t)a.st_size == len);
    again(), reads(true), assert(!stat("a/backups/main_before_starter_raids.bak", &b) && a.st_ino == b.st_ino);
    // the file it is kept in damaged or gone: no event, never a broken one
    again(), assert(!truncate("a/save_0/raid_event_before.bin", 5000)), reads(false), assert(!rd32(got[ID]) && !rd32(got[ENEMIES]));
    // it can't be kept: the save is left alone
    folder(), fresh(true), no_files = true, reads(true), assert(same() && strstr(logged, "can't be kept")), no_files = false;
    folder(), fresh(false), no_files = true, reads(true), assert(same() && strstr(logged, "no backup")), no_files = false;

    // not this program's business: another file, another folder, cut short, damaged, blocks of another size
    folder(), fresh(true), on = true;
    for (const char *const *p = (const char *const[]){"a/save_0/poke_trade", "a/save_1/main", "a/save_0/main.bak", "main", NULL}; *p; p++)
        sv_starter_raids_save_read(*p, file, len), assert(same());
    sv_starter_raids_save_read("a/save_0/main", file, len - 40), assert(same());
    file[5000] ^= 1, memcpy(was, file, len), sv_starter_raids_save_read("a/save_0/main", file, len), assert(same());
    for (int k = ENEMIES; k <= GROUP_OF; k++) LEN[k] += k == CRYSTALS ? 60000 - 3224 : 4, fresh(true), LEN[k] += 0, sv_starter_raids_save_read("a/save_0/main", file, len), assert(same()), LEN[k] -= k == CRYSTALS ? 60000 - 3224 : 4;
    // no crystal yet (early in the story): the event is there, for the day they are
    folder(), fresh(false), memset(data[CRYSTALS], 0, LEN[CRYSTALS]), make_save(), reads(true), is_event(&STARTERS_ONLY), assert(!kinds(2));
    // "backup" is read like "main"
    folder(), fresh(false), on = true, sv_starter_raids_save_read("a/save_0/backup", file, len), look(), is_event(&STARTERS_ONLY);
    the_paradoxes();
    the_wake_and_leaves();
    puts("event raids: the event, the save's own kept and back - passed");
}
