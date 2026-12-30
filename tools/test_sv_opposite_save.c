// tools/test_sv_opposite_save.py: runtime/hle/sv_opposite_save.c between a "game" that reads and commits saves made here
#include "rt.h"
#include "hle/sv_opposite_save.h"
#include "test_sv_saves.h"
#include <errno.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

void sv_opposite_save_reset(void);
void sv_opposite_save_read(const char *path, uint64_t addr, uint64_t size);
void sv_opposite_save_written(const char *dir);
void sv_opposite_save_caught(void);
bool sv_opposite_save_has(void), sv_opposite_save_owned(void);

static const char *slot = "scarlet";
const char *fs_game_slot(void) { return slot; }
static char logged[4096];
void rt_log(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt), vsnprintf(logged, sizeof logged, fmt, a), va_end(a);
}
static bool option = true;
bool sv_opposite_on(void) { return option; }  // runtime/hle/sv_opposite_legendary.c
static bool says(const char *what) { return strstr(logged, what) != NULL; }
// runtime/services/fs.c's; stop: the process ends before (1) or after (2) the replacing; fail: it can't be done
static int stop, fail_replace;
int fs_replace_file(const char *from, const char *to) {
    if (stop == 1) _exit(7);
    if (fail_replace) { errno = EACCES; return -1; }
    int r = rename(from, to);
    if (stop == 2) _exit(7);
    return r;
}
void fs_sync_dir_of(const char *path) { (void)path; }

// ---- the game
#define A "a/save_0"
#define LIST A "/opposite_legendary.txt"
static char *in(const char *dir, const char *name) { static char p[4][300]; static int k; k = (k + 1) % 4; snprintf(p[k], sizeof p[k], "%s/%s", dir, name); return p[k]; }
static void starts(void) { sv_opposite_save_reset(); }
static void loads_as(const char *dir, const char *name) {
    static uint8_t d[sizeof file];
    size_t n = get(in(dir, name), d, sizeof d);
    assert(n), sv_opposite_save_read(in(dir, name), (uint64_t)(uintptr_t)d, n);
}
static void loads(const char *dir) { loads_as(dir, "main"); }
static void writes(const char *dir, int number, Has h) { make(number, h), put(in(dir, "main"), file, len + 32); }
static void saves(const char *dir, int number, Has h) { writes(dir, number, h), sv_opposite_save_written(dir); }
static bool after_start(const char *dir) { starts(), loads(dir); return sv_opposite_save_has(); }
static void folder(const char *dir) { char c[600]; snprintf(c, sizeof c, "rm -rf %s && mkdir -p %s", dir, dir); assert(!system(c)); }
static void copy(const char *from, const char *to) { char c[600]; snprintf(c, sizeof c, "rm -rf %s && mkdir -p %s && cp -r %s/. %s", to, to, from, to); assert(!system(c)); }
static bool there(const char *path) { struct stat st; return !stat(path, &st); }
static char text[1 << 17];
static const char *list(void) { text[get(LIST, text, sizeof text - 1)] = 0; return text; }
static int lines(void) { int n = 0; for (const char *p = list(); *p; p++) n += *p == '\n'; return n; }
static void caught_and_saved(const char *dir) {  // an adventure of three saves, the second with the capture
    folder(dir), writes(dir, 1, NOBODY), starts(), loads(dir), assert(!sv_opposite_save_has());
    sv_opposite_save_caught(), saves(dir, 2, slot[0] == 's' ? MIRAIDON : KORAIDON), assert(sv_opposite_save_has());
}
static uint32_t check_of(const char *p, size_t n) { uint32_t h = 0x811c9dc5u; while (n--) h = (h ^ (uint8_t)*p++) * 0x01000193u; return h; }
static void relist(const char *body) { char t[300]; snprintf(t, sizeof t, "%scheck %08x\n", body, check_of(body, strlen(body))); put(LIST, t, strlen(t)); }

static void list_main(void) {  // the save made last, as one caught in Scarlet
    char body[100] = "opposite_legendary 1\n";
    for (int i = 0; i < 16; i++) sprintf(body + strlen(body), "%02x", file[len + i]);
    relist(strcat(body, " scarlet\n"));
}

static void the_capture(void) {
    // nothing caught: no file, whatever is saved
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), saves(A, 2, NOBODY), saves(A, 3, MIRAIDON), assert(!there(LIST));
    assert(!after_start(A));
    // caught and not saved: gone with the game, and not in the file before the save has it
    sv_opposite_save_caught(), assert(!sv_opposite_save_has() && !there(LIST)), assert(!after_start(A));
    // the folder is committed for another file's sake: nothing yet
    sv_opposite_save_caught(), sv_opposite_save_written(A), assert(!there(LIST));
    // saved without the Pokémon (begun before the capture; let go; someone else's): not yet
    saves(A, 4, NOBODY), assert(!there(LIST) && !sv_opposite_save_has() && says("hasn't got the Pok"));
    saves(A, 5, KORAIDON), ec++, saves(A, 6, (Has){999, 71, 3}), ec++, saves(A, 7, (Has){999, 68, 30}), ec++, saves(A, 8, (Has){997, 72, 3}), assert(!there(LIST)), ec++;
    // a save that isn't whole
    writes(A, 9, MIRAIDON), file[500] ^= 1, put(A "/main", file, len + 32), sv_opposite_save_written(A), assert(!there(LIST) && says("isn't whole"));
    put(A "/main", file, 1000), sv_opposite_save_written(A), put(A "/main", file, 3), sv_opposite_save_written(A), assert(!there(LIST));
    // ... looked at half-way, then whole, with the same hash at its end
    writes(A, 9, MIRAIDON), file[500] ^= 1, put(A "/main", file, len + 32), sv_opposite_save_written(A), file[500] ^= 1, put(A "/main", file, len + 32);
    sv_opposite_save_written(A), assert(there(LIST)), unlink(LIST), starts(), loads(A), sv_opposite_save_caught();
    // the Pokémon's data is damaged (its own sum is wrong)
    ec++, spoil = true, saves(A, 10, MIRAIDON), spoil = false, assert(!there(LIST));
    // saved: in the file, now and after a restart
    saves(A, 9, MIRAIDON), assert(there(LIST) && lines() == 3 && sv_opposite_save_has() && !there(LIST ".new"));
    assert(!strncmp(list(), "opposite_legendary 1\n", 21) && strstr(text, " scarlet\n") && after_start(A));
    // every place it can be in, and every order of its parts
    for (int i = 0; i < 24 * 8; i++) {
        ec = 0x10000001u + ((uint32_t)i << 13);
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), saves(A, 2, (Has){999, 72, i * 5}), assert(after_start(A));
    }
    for (int i = 0; i < 2; i++) folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), saves(A, 2, (Has){999, 72, i ? 965 : 5}), assert(after_start(A));
    // a new adventure: caught in the session its first save was made in
    folder(A), starts(), saves(A, 1, NOBODY), sv_opposite_save_caught(), saves(A, 2, MIRAIDON), assert(after_start(A));
    folder(A), starts(), sv_opposite_save_caught(), saves(A, 1, MIRAIDON), assert(after_start(A));
}

static void the_saves_after(void) {
    caught_and_saved(A);
    for (int i = 3; i < 9; i++) saves(A, i, MIRAIDON), assert(lines() == i + 1);
    sv_opposite_save_written(A), assert(lines() == 9);  // (nothing new)
    assert(after_start(A)), saves(A, 9, MIRAIDON), assert(after_start(A));
    // the Pokémon let go, or traded: it was caught all the same
    saves(A, 10, NOBODY), assert(after_start(A));
    // the game reads its save again, or writes it to "backup": the same one. "backup" loaded: the older one, still with it
    loads(A), assert(sv_opposite_save_has()), copy(A, "keep/save_0");
    make(9, MIRAIDON), put(A "/backup", file, len + 32), starts(), loads_as(A, "backup"), assert(sv_opposite_save_has());
    saves(A, 11, MIRAIDON), assert(after_start(A));
    // "backup" from before the capture: not
    make(1, NOBODY), put(A "/backup", file, len + 32), starts(), loads(A), loads_as(A, "backup"), assert(!sv_opposite_save_has());
    saves(A, 12, NOBODY), assert(!after_start(A));
    // caught, not saved, and the same save read again: started over, so the capture is gone
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), loads(A), assert(says("forgotten")), saves(A, 2, MIRAIDON), assert(!there(LIST));
    // the list keeps the newest
    static char full[1 << 17];
    size_t n = (size_t)sprintf(full, "opposite_legendary 1\n");
    for (int i = 0; i < 1022; i++) n += (size_t)sprintf(full + n, "%032x scarlet\n", i);
    n += (size_t)sprintf(full + n, "check %08x\n", check_of(full, n)), put(LIST, full, n);
    writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), saves(A, 2, MIRAIDON);
    for (int i = 3; i < 8; i++) assert(lines() == (i < 5 ? 1022 + i : 1026)), saves(A, i, MIRAIDON), assert(after_start(A));
    assert(lines() == 1026 && !strstr(list(), "00000003 scarlet") && strstr(text, "00000004 scarlet"));
    folder("b/save_0");
    assert(lines() == 1026 && after_start(A));
    // other files of the game's, or another folder's: not looked at
    int was = lines();
    make(4000, NOBODY), sv_opposite_save_read(A "/poke_trade", (uint64_t)(uintptr_t)file, len + 32), assert(sv_opposite_save_has());
    folder("sdcard"), writes("sdcard", 1, NOBODY), loads("sdcard"), assert(sv_opposite_save_has());
    sv_opposite_save_written("sdcard"), assert(lines() == was && !there("sdcard/opposite_legendary.txt"));
}

static void whose_save(void) {
    // two adventures, one with it: to and fro, the game started again or not
    caught_and_saved(A), folder("b/save_0"), writes("b/save_0", 77, NOBODY);
    for (int again = 0; again < 2; again++)
        for (int i = 0; i < 3; i++) {
            if (again) starts();
            loads("b/save_0"), assert(!sv_opposite_save_has()), saves("b/save_0", 100 + i, NOBODY);
            if (again) starts();
            loads(A), assert(sv_opposite_save_has()), saves(A, 200 + i + 10 * again, MIRAIDON);
        }
    assert(!there("b/save_0/opposite_legendary.txt"));
    // the other's folder committed while this one is played
    loads(A), saves("b/save_0", 103, MIRAIDON), assert(sv_opposite_save_has() && !there("b/save_0/opposite_legendary.txt"));
    // the same save from a folder without the list, the game not started again
    copy(A, "c/save_0"), unlink("c/save_0/opposite_legendary.txt"), loads("c/save_0"), assert(!sv_opposite_save_has());
    // caught, and another save loaded before it was saved: neither has it
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), loads("b/save_0"), assert(says("never saved"));
    saves("b/save_0", 300, MIRAIDON), loads(A), saves(A, 2, MIRAIDON), assert(!there(LIST) && !there("b/save_0/opposite_legendary.txt"));
    // ... one folder with another's save put in it, the list still there: goes by the save, and the first is known when it is back
    caught_and_saved(A), copy(A, "keep/save_0"), writes(A, 77, NOBODY), assert(!after_start(A)), saves(A, 78, NOBODY), assert(!after_start(A));
    make(2, MIRAIDON), put(A "/main", file, len + 32), assert(after_start(A));
    // two saves alike but for one byte (the play time); the capture's own is told from the one before
    writes(A, 1, NOBODY), assert(!after_start(A));
    // the same save, copied: with the list it is known, without it isn't, and the game goes on
    copy(A, "c/save_0"), make(2, MIRAIDON), put("c/save_0/main", file, len + 32), assert(after_start("c/save_0"));
    unlink("c/save_0/opposite_legendary.txt"), assert(!after_start("c/save_0")), saves("c/save_0", 3, MIRAIDON), assert(!after_start("c/save_0"));
    sv_opposite_save_caught(), ec += 77, saves("c/save_0", 4, MIRAIDON), assert(after_start("c/save_0")), ec -= 77;
    // the folder restored from a backup, both files
    copy("keep/save_0", A), assert(after_start(A));
    // played elsewhere meanwhile, or by a version without this: unknown, so not caught
    writes(A, 500, MIRAIDON), assert(!after_start(A));
    // the start screen's tools change the save: the line goes with it
    make(2, MIRAIDON), put(A "/main", file, len + 32);
    SvOppositeEdit g = sv_opposite_edit_before(A);
    writes(A, 600, MIRAIDON), sv_opposite_edit_after(A, g), assert(g.games && g.trainer == trainer && after_start(A));
    // ... it failed, the save is as it was; or it is changed twice
    int was = lines();
    g = sv_opposite_edit_before(A), sv_opposite_edit_after(A, g), assert(lines() == was && after_start(A));
    // ... nothing was known of it: nor is after it, though it has the Pokémon
    writes(A, 601, MIRAIDON), g = sv_opposite_edit_before(A), writes(A, 602, MIRAIDON), sv_opposite_edit_after(A, g), assert(!g.games && !after_start(A));
    // ... both games' go with it
    writes(A, 600, MIRAIDON), assert(after_start(A)), sv_opposite_edit_after(A, (SvOppositeEdit){3, trainer}), slot = "violet", assert(after_start(A)), slot = "scarlet";
    g = sv_opposite_edit_before("nowhere/save_0"), assert(!g.games), sv_opposite_edit_after("nowhere/save_0", (SvOppositeEdit){1, trainer});
    // ... another adventure's save is there after it, or one that can't be told, or isn't whole: it gets nothing
    was = lines(), g = sv_opposite_edit_before(A), assert(g.games == 3);
    trainer++, writes(A, 603, MIRAIDON), trainer--, sv_opposite_edit_after(A, g), assert(lines() == was && !after_start(A));
    no_trainer = true, writes(A, 604, MIRAIDON), no_trainer = false, sv_opposite_edit_after(A, g), assert(lines() == was && says("carried over"));
    writes(A, 605, MIRAIDON), file[700] ^= 1, put(A "/main", file, len + 32), sv_opposite_edit_after(A, g), assert(lines() == was);
    // ... a listed one whose trainer can't be told, or not whole: nothing to carry
    no_trainer = true, writes(A, 606, MIRAIDON), no_trainer = false, list_main(), assert(after_start(A)), g = sv_opposite_edit_before(A), assert(!g.games);
    writes(A, 607, MIRAIDON), list_main(), file[700] ^= 1, put(A "/main", file, len + 32), g = sv_opposite_edit_before(A), assert(!g.games);
}

static void another_adventure(void) {
    // the save is deleted in the game and another adventure started, the game not closed: it has nothing of the first's
    caught_and_saved(A), loads(A), unlink(A "/main"), trainer++;
    saves(A, 1, NOBODY), assert(says("another adventure") && !sv_opposite_save_has() && lines() == 3);
    saves(A, 2, NOBODY), assert(!after_start(A));
    // ... and its own capture counts
    sv_opposite_save_caught(), saves(A, 3, MIRAIDON), assert(after_start(A));
    // a capture never saved, of the adventure before: not the new one's, though that has such a Pokémon
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), trainer++;
    saves(A, 2, MIRAIDON), saves(A, 3, MIRAIDON), ec++, saves(A, 4, MIRAIDON), assert(!there(LIST));
    // a save whose trainer can't be told: nothing carried over
    caught_and_saved(A), no_trainer = true, saves(A, 3, MIRAIDON), no_trainer = false, assert(!after_start(A));
    // main damaged, the hash at its end one of the list's: not believed, and a new adventure over it has nothing
    caught_and_saved(A), file[700] ^= 1, put(A "/main", file, len + 32);
    assert(!after_start(A) && says("isn't: nothing is known")), trainer++, saves(A, 1, NOBODY), assert(!after_start(A) && lines() == 3);
    // ... read after a whole one: that one isn't being played any more
    caught_and_saved(A), copy(A, "keep/save_0"), file[700] ^= 1, put(A "/main", file, len + 32), loads("keep/save_0"), assert(sv_opposite_save_has());
    loads(A), assert(!sv_opposite_save_has());
    // ... with a whole backup, with it: the backup is played. A backup that isn't whole: nothing is known, until main is read again
    caught_and_saved(A), copy(A, "keep/save_0"), put(A "/backup", file, len + 32), file[700] ^= 1, put(A "/main", file, len + 32);
    starts(), loads(A), loads_as(A, "backup"), assert(sv_opposite_save_has());
    copy("keep/save_0", A), put(A "/backup", file, len + 32), starts(), loads(A), loads_as(A, "backup"), assert(!sv_opposite_save_has()), loads(A), assert(sv_opposite_save_has());
    caught_and_saved(A);
    // another main put in the folder, and loaded: that one's record alone counts
    writes(A, 1, NOBODY), loads(A), assert(!sv_opposite_save_has()), make(2, MIRAIDON), put(A "/main", file, len + 32), loads(A), assert(sv_opposite_save_has());
    // a listed save whose trainer can't be told, then one that can or not: nothing carried over
    for (int i = 0; i < 2; i++) {
        caught_and_saved(A), no_trainer = true, writes(A, 3, MIRAIDON), list_main(), assert(after_start(A));
        no_trainer = i, saves(A, 4, MIRAIDON), no_trainer = false, assert(!after_start(A));
    }
    // another adventure with nothing known of the first: its capture isn't taken for the first's
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), trainer++, saves(A, 2, NOBODY), sv_opposite_save_caught(), saves(A, 3, MIRAIDON), assert(after_start(A));
    // a later save that isn't whole isn't listed
    caught_and_saved(A), writes(A, 3, MIRAIDON), file[700] ^= 1, put(A "/main", file, len + 32), sv_opposite_save_written(A), assert(lines() == 3);
    // one like it was there before the capture (traded; the list lost): only a new one counts
    folder(A), writes(A, 1, MIRAIDON), starts(), loads(A), sv_opposite_save_caught(), saves(A, 2, MIRAIDON), assert(!there(LIST) && says("hasn't got the Pok"));
    saves(A, 3, (Has){999, 72, 800}), assert(!there(LIST));
    ec += 0x55555, saves(A, 4, MIRAIDON), assert(after_start(A));
    folder(A), writes(A, 1, MIRAIDON), starts(), loads(A), saves(A, 2, MIRAIDON), sv_opposite_save_caught(), saves(A, 3, MIRAIDON), assert(!there(LIST));
    // saved after the ball and before the event says "caught": the next save confirms it
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), saves(A, 2, MIRAIDON), assert(!there(LIST)), sv_opposite_save_caught(), saves(A, 3, MIRAIDON), assert(after_start(A));
    // nothing known, saves in between, then the capture
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), saves(A, 2, NOBODY), sv_opposite_save_caught(), saves(A, 3, MIRAIDON), assert(after_start(A));
}

// The title's backup screen (Up + B + X), as the game was seen to read: main as it starts, backup as the screen opens, main again
// if the player goes back, nothing more if they start from the backup. main has the capture, backup is from before it
static void screen(bool marked_backup) {
    caught_and_saved(A);
    if (marked_backup) put(A "/backup", file, len + 32), writes(A, 1, NOBODY);
    else make(1, NOBODY), put(A "/backup", file, len + 32);
    starts(), loads(A), assert(sv_opposite_save_has() == !marked_backup), loads_as(A, "backup"), assert(sv_opposite_save_has() == marked_backup);
}
static void backup_screen(void) {
    for (int v = 0; v < 2; v++) {
        slot = v ? "violet" : "scarlet";
        Has it = v ? KORAIDON : MIRAIDON;
        // looked at, and back, once or more: main's capture is known, stays known with the next save, and after a restart
        for (int times = 1; times < 4; times++) {
            screen(false);
            for (int i = 1; i < times; i++) loads(A), loads_as(A, "backup");
            loads(A), assert(sv_opposite_save_has()), saves(A, 3, it), assert(sv_opposite_save_has() && lines() == 4 && after_start(A));
        }
        // the older backup played: not caught, nor in its next save; caught there: that one has it
        screen(false), saves(A, 3, NOBODY), assert(!sv_opposite_save_has() && lines() == 3 && !after_start(A));
        screen(false), sv_opposite_save_caught(), ec++, saves(A, 3, it), ec--, assert(lines() == 4 && after_start(A));
        // ... another file is saved first (main is still the other save): that isn't the capture's save, nor is it forgotten
        screen(false), sv_opposite_save_caught(), sv_opposite_save_written(A), assert(!sv_opposite_save_has() && lines() == 3);
        ec++, saves(A, 3, it), ec--, assert(lines() == 4 && after_start(A));
        // the backup is the one with the capture, main is older: the same the other way round
        screen(true), saves(A, 3, it), assert(lines() == 4 && after_start(A));
        screen(true), loads(A), assert(!sv_opposite_save_has()), saves(A, 3, NOBODY), assert(lines() == 3 && !after_start(A));
        // ... another file is saved first: the older main isn't one with the capture
        screen(true), sv_opposite_save_written(A), assert(lines() == 3 && sv_opposite_save_has()), saves(A, 3, it), assert(after_start(A));
        writes(A, 1, NOBODY), assert(!after_start(A));
        // ... and main couldn't be read then: the next commit only tells which it is
        for (int saved = 0; saved < 2 && geteuid(); saved++) {
            screen(true), starts(), chmod(A "/main", 0), loads_as(A, "backup"), chmod(A "/main", 0644), assert(sv_opposite_save_has());
            if (saved) saves(A, 3, it); else sv_opposite_save_written(A), sv_opposite_save_written(A);
            assert(lines() == 3 && sv_opposite_save_has()), saves(A, 4, it), assert(lines() == 4 && after_start(A));
        }
        // ... or wasn't there: the first save is a new one
        screen(true), unlink(A "/main"), starts(), loads_as(A, "backup"), saves(A, 3, it), assert(lines() == 4 && after_start(A));
        // caught, not saved, then the screen: gone, whichever is played then
        for (int back = 0; back < 2; back++) {
            folder(A), writes(A, 1, NOBODY), copy(A, "keep/save_0"), put(A "/backup", file, len + 32), starts(), loads(A), sv_opposite_save_caught(), loads_as(A, "backup");
            if (back) loads(A);
            saves(A, 2, it), assert(!there(LIST));
        }
        // a read that failed or was of a part: nothing is known; whole again: it is
        screen(false), loads(A), sv_opposite_save_read(A "/main", 0, 0), assert(!sv_opposite_save_has() && says("nothing is known"));
        sv_opposite_save_written(A), assert(lines() == 3 && !sv_opposite_save_has()), loads(A), assert(sv_opposite_save_has());
        sv_opposite_save_caught(), sv_opposite_save_read(A "/backup", 0, 0), assert(!sv_opposite_save_has()), sv_opposite_save_written(A), assert(lines() == 3);
        saves(A, 5, NOBODY), assert(!after_start(A));
        // the list couldn't be written, and the same save is read again: still to be written; another one: not taken for it
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), mkdir(LIST ".new", 0755), saves(A, 2, it), rmdir(LIST ".new");
        loads(A), assert(sv_opposite_save_has()), sv_opposite_save_written(A), assert(after_start(A));
        folder(A), writes(A, 1, NOBODY), put(A "/backup", file, len + 32), starts(), loads(A), sv_opposite_save_caught(), mkdir(LIST ".new", 0755), saves(A, 2, it), rmdir(LIST ".new");
        loads_as(A, "backup"), assert(!sv_opposite_save_has()), sv_opposite_save_written(A), assert(!there(LIST));
        // ... or the same one in another folder: that one's list says
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), mkdir(LIST ".new", 0755), saves(A, 2, it);
        copy(A, "c/save_0"), loads("c/save_0"), assert(!sv_opposite_save_has());
        // ... and it is the backup's too, with an older main put back
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), mkdir(LIST ".new", 0755), saves(A, 2, it), rmdir(LIST ".new");
        put(A "/backup", file, len + 32), writes(A, 1, NOBODY), loads_as(A, "backup"), assert(sv_opposite_save_has()), sv_opposite_save_written(A), assert(!there(LIST));
    }
    slot = "scarlet";
}

// One like the event's isn't the capture: received in a trade, or this game's own
static void traded(void) {
    for (int v = 0; v < 2; v++) {
        slot = v ? "violet" : "scarlet";
        Has it = v ? KORAIDON : MIRAIDON, own = v ? MIRAIDON : KORAIDON;
        // caught, let go before it was saved, and one from a trade in its place
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), other_trainer = 77, saves(A, 2, it), assert(!there(LIST) && !sv_opposite_save_has());
        other_trainer = 0, saves(A, 3, it), assert(after_start(A));  // (then the player's own is there after all)
        // ... of this trainer, but from the other game (there it is that game's own)
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), origin = v ? 50 : 51, saves(A, 2, it), origin = 0, assert(!there(LIST));
        saves(A, 3, own), assert(!there(LIST));
        // caught and never saved, the game's save read again, a trade, saved
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), loads(A), other_trainer = 77, saves(A, 2, it), other_trainer = 0, assert(!there(LIST));
        // caught and never saved, that adventure gone and another begun in the same run, with a trade; saved in between or not
        for (int i = 0; i < 4; i++) {
            folder(A), writes(A, 1, NOBODY), starts(), loads(A);
            if (i & 1) saves(A, 2, NOBODY);
            sv_opposite_save_caught(), unlink(A "/main"), trainer++, saves(A, 3, NOBODY), assert(!there(LIST));
            if (i & 2) saves(A, 4, it);  // (even one of its own: nothing was caught in this one)
            else other_trainer = 77, saves(A, 4, it), other_trainer = 0;
            assert(!there(LIST) && !after_start(A));
        }
        // the option off: what is known is carried on, nothing else is looked at
        option = false;
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), saves(A, 2, it), assert(!there(LIST)), option = true;
        caught_and_saved(A), option = false, starts(), loads(A), saves(A, 3, NOBODY), option = true, assert(after_start(A));
        // ... but not to another adventure
        caught_and_saved(A), option = false, trainer++, saves(A, 3, NOBODY), option = true, assert(lines() == 3 && !after_start(A));
    }
    slot = "scarlet";
}

static void both_games(void) {
    for (int v = 0; v < 2; v++) {
        slot = v ? "violet" : "scarlet";
        const char *other = v ? "scarlet" : "violet";
        caught_and_saved(A), assert(strstr(list(), v ? " violet\n" : " scarlet\n"));
        // the other game's Pokémon doesn't count here
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), saves(A, 2, v ? MIRAIDON : KORAIDON), assert(!there(LIST));
        // the same save in the other game: its event is another; what was known stays with the save
        caught_and_saved(A), slot = other, assert(!after_start(A)), saves(A, 3, NOBODY), assert(!after_start(A));
        sv_opposite_save_caught(), saves(A, 4, v ? MIRAIDON : KORAIDON), assert(strstr(list(), " scarlet violet\n") && after_start(A));
        slot = v ? "violet" : "scarlet", assert(after_start(A));
    }
    slot = "scarlet";
}

// Whether the player has one already: by what is in the save, not by the list, and nothing of it gets into the list
static void has_one(const char *dir, int number, Has h, bool want) {
    writes(dir, number, h), starts(), loads(dir), assert(sv_opposite_save_owned() == want && !sv_opposite_save_has() && !there(LIST));
    saves(dir, number + 1000, h), assert(sv_opposite_save_owned() == want && !there(LIST)), starts(), assert(!sv_opposite_save_owned());
}
static void owned(void) {
    for (int v = 0; v < 2; v++) for (int from = 0; from < 2; from++) {  // each game, a save of either: rides a Koraidon or a Miraidon
        slot = v ? "violet" : "scarlet", rides = from ? 999 : 998;
        const unsigned its = v ? 998 : 999, other = v ? 999 : 998;
        folder(A);
        has_one(A, 1, NOBODY, false);  // (the one the player rides alone)
        // anywhere in the party, and in every box; the place after them isn't one
        for (int i = 0; i < 6; i++) has_one(A, 2, (Has){its, 72, i}, true);
        for (int i = 0; i < 32; i++) has_one(A, 3, (Has){its, 72, 6 + 30 * i + i % 30}, true);
        has_one(A, 4, (Has){its, 72, 6 + 959}, true), has_one(A, 5, (Has){its, 72, 6 + 960}, false);
        // however it came: another trainer's, of either game, met anywhere
        other_trainer = 77, has_one(A, 6, (Has){its, 72, 3}, true), other_trainer = 0;
        origin = 50, has_one(A, 7, (Has){its, 68, 300}, true), origin = 51, has_one(A, 8, (Has){its, 1, 300}, true), origin = 0;
        no_trainer = true, has_one(A, 9, (Has){its, 72, 3}, true), no_trainer = false;
        // this game's own, others next to it in number, and one that is damaged: not
        has_one(A, 10, (Has){other, 72, 3}, false), has_one(A, 11, (Has){997, 72, 3}, false), has_one(A, 12, (Has){1000, 72, 400}, false);
        has_one(A, 13, (Has){its + 256, 72, 3}, false), spoil = true, has_one(A, 14, (Has){its, 72, 3}, false), spoil = false;
        // the one the player rides, wherever it is
        ride = true, has_one(A, 15, (Has){its, 68, 0}, false), has_one(A, 16, (Has){its, 68, 5}, false), has_one(A, 17, (Has){its, 68, 400}, false), ride = false;
        // ... by that very mark: another number there isn't it
        for (int i = 0; i < 4; i++) form_arg = (uint32_t[]){2, 0x101, 0x10001, 0x1000000}[i], has_one(A, 18, (Has){its, 72, 3}, true);
        form_arg = 0;
        // got and let go, without a restart: as the save says. With the option off it is as it was loaded
        writes(A, 20, NOBODY), starts(), loads(A), saves(A, 21, (Has){its, 72, 3}), assert(sv_opposite_save_owned()), saves(A, 22, NOBODY), assert(!sv_opposite_save_owned());
        option = false, saves(A, 23, (Has){its, 72, 3}), assert(!sv_opposite_save_owned()), starts(), loads(A), option = true, assert(sv_opposite_save_owned() && !there(LIST));
        // the same save in the other game, whose event gives the other one
        slot = v ? "scarlet" : "violet", assert(!sv_opposite_save_owned()), starts(), loads(A), assert(!sv_opposite_save_owned()), slot = v ? "violet" : "scarlet";
        // from one save to another, "backup" played, one that isn't whole or can't be read
        folder("b/save_0"), writes("b/save_0", 30, NOBODY), writes(A, 31, (Has){its, 72, 700}), put("b/save_0/backup", file, len + 32), starts();
        for (int i = 0; i < 2; i++) loads(A), assert(sv_opposite_save_owned()), loads("b/save_0"), assert(!sv_opposite_save_owned());
        loads_as("b/save_0", "backup"), assert(sv_opposite_save_owned()), loads("b/save_0"), assert(!sv_opposite_save_owned());
        loads(A), sv_opposite_save_read(A "/main", 0, 0), assert(!sv_opposite_save_owned());
        // caught in the event: both are so, after a restart too. Let go: it was caught all the same, and the player has none
        caught_and_saved(A), assert(after_start(A) && sv_opposite_save_owned());
        saves(A, 3, NOBODY), assert(after_start(A) && !sv_opposite_save_owned());
        // had one, and another caught (before a restart saw to it): written down as ever
        folder(A), writes(A, 1, (Has){its, 68, 500}), starts(), loads(A), sv_opposite_save_caught(), saves(A, 2, v ? KORAIDON : MIRAIDON), assert(after_start(A) && sv_opposite_save_owned());
        // another adventure begun over it
        trainer++, saves(A, 3, NOBODY), assert(!sv_opposite_save_owned() && !sv_opposite_save_has());
    }
    slot = "scarlet", rides = 999;
}

static void damaged(void) {
    static char good[4096], bad[4096];
    caught_and_saved(A);
    size_t n = get(LIST, good, sizeof good);
    for (size_t cut = 0; cut < n; cut++) put(LIST, good, cut), assert(!after_start(A) && says("damaged"));
    for (size_t i = 0; i < n; i++) for (int bit = 0; bit < 8; bit++) {
        memcpy(bad, good, n), bad[i] ^= (char)(1 << bit), put(LIST, bad, n);
        assert(!after_start(A));  // (one bit off: damaged, or of a later version)
    }
    memcpy(bad, good, n), bad[n] = 'x', put(LIST, bad, n + 1), assert(!after_start(A));
    bad[n] = 0, put(LIST, bad, n + 1), assert(!after_start(A));
    put(LIST, good, n), assert(after_start(A));
    // good sums, bad lines
    const char *const NOT[] = {"opposite_legendary 1\nabc scarlet\n", "opposite_legendary 1\n0123456789abcdef0123456789abcdef\n", "opposite_legendary 0\n",
                               "opposite_legendary 1\n0123456789ABCDEF0123456789abcdef scarlet\n", "opposite_legendary 1\n0123456789abcdef0123456789abcdef shield\n",
                               "opposite_legendary -1\n", "nuzlocke 1\n", "opposite_legendary 1 \n"};
    for (size_t i = 0; i < sizeof NOT / sizeof *NOT; i++) relist(NOT[i]), assert(!after_start(A) && says("damaged"));
    relist("opposite_legendary 1\n"), logged[0] = 0, assert(!after_start(A) && says("party or boxes: Miraidon"));  // (and no word of the list)
    // damaged, and caught again: it is kept aside, and a new one made
    put(LIST, good, n / 2), starts(), loads(A), sv_opposite_save_caught(), ec++, saves(A, 3, MIRAIDON), assert(after_start(A) && lines() == 3);
    assert(get(LIST ".damaged", bad, sizeof bad) == n / 2);
    // ... it can't be kept aside: left alone
    put(LIST, good, n / 2), starts(), loads(A), sv_opposite_save_caught(), unlink(LIST ".damaged"), mkdir(LIST ".damaged", 0755), ec++, saves(A, 13, MIRAIDON);
    assert(get(LIST, bad, sizeof bad) == n / 2 && !there(LIST ".new")), rmdir(LIST ".damaged");
    // a later version's: not used, never written over, and nothing is lost for this session
    const char *later = "opposite_legendary 2\nwhatever\n";
    put(LIST, later, strlen(later)), assert(!after_start(A) && says("later version"));
    sv_opposite_save_caught(), ec++, saves(A, 4, MIRAIDON), assert(sv_opposite_save_has() && !strcmp(list(), later) && !after_start(A));
}

static void not_written(void) {
    static char good[4096], now[4096];
    // the new file can't be made (as in a folder that can't be written to); then it can: the next commit writes it down, even
    // with no new save
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), mkdir(LIST ".new", 0755);
    sv_opposite_save_caught(), saves(A, 2, MIRAIDON), assert(!there(LIST) && sv_opposite_save_has() && !after_start(A));
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), mkdir(LIST ".new", 0755), sv_opposite_save_caught(), saves(A, 2, MIRAIDON);
    rmdir(LIST ".new"), sv_opposite_save_written(A), assert(after_start(A));
    // it can't be read: neither used nor written over
    folder(A), writes(A, 1, NOBODY), starts(), loads(A), sv_opposite_save_caught(), mkdir(LIST, 0755), saves(A, 2, MIRAIDON);
    assert(there(LIST) && !after_start(A) && says("can't be read"));
    if (geteuid()) {  // (root reads anything)
        caught_and_saved(A);
        size_t n = get(LIST, good, sizeof good);
        chmod(LIST, 0), assert(!after_start(A) && says("can't be read")), sv_opposite_save_caught(), ec++, saves(A, 3, MIRAIDON), ec--;
        assert(says("with the next save again")), chmod(LIST, 0644), assert(get(LIST, now, sizeof now) == n && !memcmp(good, now, n) && !after_start(A));
        make(2, MIRAIDON), put(A "/main", file, len + 32), assert(after_start(A));
    }
    // the disk is full half-way, or the replacing fails: the old list is whole, no half of a new one stays
    for (int how = 0; how < 2; how++) {
        caught_and_saved(A);
        size_t n = get(LIST, good, sizeof good);
        struct rlimit was, small;
        getrlimit(RLIMIT_FSIZE, &was), small = was, small.rlim_cur = 60;
        make(3, MIRAIDON), put(A "/main", file, len + 32);
        if (!how) signal(SIGXFSZ, SIG_IGN), setrlimit(RLIMIT_FSIZE, &small); else fail_replace = 1;
        sv_opposite_save_written(A), setrlimit(RLIMIT_FSIZE, &was), fail_replace = 0;
        assert(get(LIST, now, sizeof now) == n && !memcmp(good, now, n) && !there(LIST ".new") && sv_opposite_save_has());
        saves(A, 4, MIRAIDON), assert(after_start(A));
    }
}

static void stopped(void) {
    static char good[4096], now[4096];
    // 0: caught, not saved. 1: saved, stopped before the list was. 2: ... while it was replaced (before). 3: after
    for (int at = 0; at < 4; at++) {
        folder(A), writes(A, 1, NOBODY), starts(), loads(A), fflush(NULL);
        pid_t p = fork();
        if (!p) {
            sv_opposite_save_caught();
            if (at) writes(A, 2, MIRAIDON);
            if (at > 1) stop = at - 1, sv_opposite_save_written(A);
            _exit(7);
        }
        int st;
        assert(waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 7);
        assert(after_start(A) == (at == 3));
        // met again where it wasn't written down: caught and saved, all is well; the half-way file is no trouble
        if (at < 3) sv_opposite_save_caught(), ec++, saves(A, 5, MIRAIDON), assert(after_start(A) && !there(LIST ".new"));
    }
    // a later save, stopped while the list is replaced: the list is the old one, whole
    caught_and_saved(A);
    size_t n = get(LIST, good, sizeof good);
    pid_t p = fork();
    if (!p) stop = 1, saves(A, 3, MIRAIDON), _exit(1);
    int st;
    assert(waitpid(p, &st, 0) == p && WEXITSTATUS(st) == 7 && get(LIST, now, sizeof now) == n && !memcmp(good, now, n));
    assert(!after_start(A)), make(2, MIRAIDON), put(A "/main", file, len + 32), assert(after_start(A));
}

int main(void) {
    (void)save_read, (void)find_block;
    the_capture(), the_saves_after(), whose_save(), another_adventure(), backup_screen(), traded(), both_games(), owned(), damaged(), not_written(), stopped();
    puts("sv_opposite_save: ok");
}
