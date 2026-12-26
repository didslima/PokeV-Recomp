// Pokémon Scarlet / Violet: which saves have the other game's legendary of Area Zero (sv_opposite_legendary.c) already. The
// save itself has no place for it, and its format isn't touched: a small file of ours next to it says so,
// <save root>/save_0/opposite_legendary.txt.
//
// WHOSE it is. Not "this folder's save": the file in it may be swapped, restored or copied at any time, and most of all go
// back to one from before the capture, whose player would then never meet a legendary they don't have. So the file lists
// saves by what is in them: every save ends in a SHA-256 of all of it (sv_save_format.h), which no two that differ share.
// A line is one save, with the capture in it, by the first half of that hash:
//     opposite_legendary 1
//     <32 hex digits> scarlet            (or violet, or both: a save opened in the other game too)
//     check <FNV-1a 32 of the lines above>
// A save not listed hasn't got it. That is where every doubt ends: no file, a damaged one, one of a later version, a save
// changed or played on elsewhere (an emulator, the console, an older version of this program): the legendary may be met
// once more. That is the better mistake: the other way round there would be one missing that can't be caught any more.
//
// WHEN it is written. The game reads its save whole as it is loaded: found in the list or not, that is what the save being
// played is. A capture is only noted (in memory). When the game has committed a save (fs.c), the file is read back from the
// disk: whole, its hash right, and in the party or a box a Pokémon of the event's that the save last looked at hadn't? Then the
// save's line is added, and with every later save of the same adventure that one's, as each has another hash. The same
// adventure: the same trainer's ID (the player may delete the save in the game and start over, without closing it). All
// this goes on with the option off too: a save must not lose what is known of it because it was played without.
//
// The game's save and this file are two writes. Stopped in between (some milliseconds), the save isn't listed and the
// legendary may be met again. The next save doesn't mend that, only another capture does.
//
// The start screen's save tools change a save in place: edit_before / edit_after carry its line over.
#include "../hle.h"
#include "../rt.h"
#include "sv_save_format.h"
#include <errno.h>
#include <pthread.h>
#include <sys/stat.h>
#include <unistd.h>

#define FILE_NAME "opposite_legendary.txt"
#define HEAD "opposite_legendary "
#define VERSION 1
#define SAVES_MAX 1024  // (the newest: an older copy of the save folder has its own file with it)
#define MET_LEVEL 72    // the event's Pokémon, both
#define PARTY_KEY 0x3aa1a9adu
#define BOXES_KEY 0x0d66012cu
#define TRAINER_KEY 0xe3e89bd1u  // the player's: starts with the trainer's ID, 32 bits, for good from the adventure's start
#define MON 344u        // a Pokémon in either
enum { PARTY = 6, BOXES = 960, KORAIDON = 998, MIRAIDON = 999 };  // (the game's own numbers of the species)
enum { SCARLET = 1, VIOLET = 2 };  // whose event it was caught in

int fs_replace_file(const char *from, const char *to);  // runtime/services/fs.c
void fs_sync_dir_of(const char *path);
const char *fs_game_slot(void);

typedef struct { uint8_t id[16]; uint8_t games; } Known;
typedef struct {
    uint8_t id[16];
    bool whose;        // `trainer` is known
    uint32_t trainer;
    int n;             // the Pokémon in it that this event or the other game's could have given, by EC
    struct { uint32_t ec, species; } mon[2 * (PARTY + BOXES)];  // (two saves': see both)
} Seen;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;  // s: held for moments only (the scripts' thread asks)
static pthread_mutex_t io = PTHREAD_MUTEX_INITIALIZER;    // one at a time with the files; taken before `lock`
static struct {
    bool loaded;       // the game has read a save (none yet in a new adventure)
    char dir[1100];    // ... of this folder
    Seen seen;         // the save on the disk that the one being played was read from, or was last saved as
    bool backup;       // it was read from "backup"
    uint8_t games;     // what it has
    uint8_t pending;   // caught since: in no save yet
    bool unwritten;    // that save has it but the list couldn't be written
} s;
RT_ON_RESET(sv_opposite_save_reset) { memset(&s, 0, sizeof s); }

static uint8_t game_bit(const char *slot) { return !strcmp(slot, "scarlet") ? SCARLET : !strcmp(slot, "violet") ? VIOLET : 0; }

static bool save_dir(const char *dir) {  // (not the SD card's)
    size_t n = strlen(dir);
    return n >= 6 && n < sizeof s.dir && !strcmp(dir + n - 6, "save_0");
}

// ---- the list
static uint32_t fnv(const char *p, size_t n) {
    uint32_t h = 0x811c9dc5u;
    while (n--) h = (h ^ (uint8_t)*p++) * 0x01000193u;
    return h;
}
static bool line_read(const char *p, Known *k) {
    static const struct { const char *text; uint8_t games; } WHOSE[] = {
        {" scarlet\n", SCARLET}, {" violet\n", VIOLET}, {" scarlet violet\n", SCARLET | VIOLET}};
    for (int i = 0; i < 32; i++) {
        int c = p[i], v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return false;
        k->id[i / 2] = (uint8_t)(i % 2 ? k->id[i / 2] | v : v << 4);
    }
    for (size_t i = 0; i < sizeof WHOSE / sizeof *WHOSE; i++)
        if (!strncmp(p + 32, WHOSE[i].text, strlen(WHOSE[i].text))) return k->games = WHOSE[i].games, true;
    return false;
}

enum { LIST_NONE, LIST_OK, LIST_BAD, LIST_LATER, LIST_CLOSED };  // CLOSED: there, but it can't be read
// list: SAVES_MAX + 1 of them (room for one more)
static int list_read(const char *dir, Known *list, int *n) {
    static char text[SAVES_MAX * 64 + 256];  // (under io)
    char path[1200];
    int version = 0, at = 0;
    *n = 0;
    snprintf(path, sizeof path, "%s/" FILE_NAME, dir);
    errno = 0;
    FILE *f = fopen(path, "rb");
    if (!f) return errno == ENOENT ? LIST_NONE : LIST_CLOSED;
    size_t len = fread(text, 1, sizeof text - 1, f);
    bool failed = ferror(f), whole = fgetc(f) == EOF;
    fclose(f);
    if (failed) return LIST_CLOSED;
    text[len] = 0;
    if (sscanf(text, HEAD "%d%n", &version, &at) != 1 || version < 1 || text[at] != '\n') return LIST_BAD;
    if (version > VERSION) return LIST_LATER;
    if (!whole || strlen(text) != len) return LIST_BAD;
    const char *p = text + at + 1, *end;
    for (; strncmp(p, "check ", 6); p = end + 1) {
        if (!(end = strchr(p, '\n')) || *n == SAVES_MAX || !line_read(p, &list[*n])) return *n = 0, LIST_BAD;
        ++*n;
    }
    char last[32];
    snprintf(last, sizeof last, "check %08x\n", fnv(text, (size_t)(p - text)));
    return strcmp(p, last) ? (*n = 0, LIST_BAD) : LIST_OK;
}

// To a new file first, that one flushed, and over the old one in a single step: whatever happens, one of the two is there
static bool list_write(const char *dir, const Known *list, int n, bool keep_damaged) {
    static char text[SAVES_MAX * 64 + 256];
    char path[1200], fresh[1250], aside[1250];
    size_t len = (size_t)snprintf(text, sizeof text, HEAD "%d\n", VERSION);
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < 16; k++) len += (size_t)snprintf(text + len, sizeof text - len, "%02x", list[i].id[k]);
        len += (size_t)snprintf(text + len, sizeof text - len, "%s%s\n", list[i].games & SCARLET ? " scarlet" : "",
                                list[i].games & VIOLET ? " violet" : "");
    }
    len += (size_t)snprintf(text + len, sizeof text - len, "check %08x\n", fnv(text, len));
    snprintf(path, sizeof path, "%s/" FILE_NAME, dir);
    snprintf(fresh, sizeof fresh, "%s.new", path), snprintf(aside, sizeof aside, "%s.damaged", path);
    errno = 0;
    FILE *f = fopen(fresh, "wb");
    bool ok = f && fwrite(text, 1, len, f) == len && !fflush(f) && !fsync(fileno(f));
    int error = errno;
    if (f && fclose(f)) ok = false, error = errno;
    if (ok && keep_damaged) {
        if (fs_replace_file(path, aside)) ok = false, error = errno;
        else LOG("[opposite] the damaged list is kept as %s\n", aside);
    }
    if (ok && fs_replace_file(fresh, path)) ok = false, error = errno;
    if (ok) { fs_sync_dir_of(path); return true; }
    if (f) unlink(fresh);
    LOG("[opposite] can't write %s (%s)\n", path, error ? strerror(error) : "?");
    return false;
}

static uint8_t list_find(const char *dir, const uint8_t id[16]) {
    static Known list[SAVES_MAX + 1];
    int n, is = list_read(dir, list, &n);
    if (is == LIST_BAD) LOG("[opposite] %s/" FILE_NAME " is damaged: not used\n", dir);
    if (is == LIST_LATER) LOG("[opposite] %s/" FILE_NAME " is a later version's: not used, and left as it is\n", dir);
    if (is == LIST_CLOSED) LOG("[opposite] %s/" FILE_NAME " can't be read: not used\n", dir);
    for (int i = 0; i < n; i++) if (!memcmp(list[i].id, id, 16)) return list[i].games;
    return 0;
}

static bool list_add(const char *dir, const uint8_t id[16], uint8_t games) {
    static Known list[SAVES_MAX + 1];
    int n, is = list_read(dir, list, &n), at = 0;
    if (is == LIST_LATER || is == LIST_CLOSED) {
        LOG("[opposite] %s/" FILE_NAME " %s: not written over\n", dir, is == LIST_LATER ? "is a later version's" : "can't be read");
        return false;
    }
    while (at < n && memcmp(list[at].id, id, 16)) at++;
    if (at < n && (list[at].games | games) == list[at].games) return true;
    if (at == n) memcpy(list[n].id, id, 16), list[n++].games = 0;
    list[at].games |= games;
    int drop = n > SAVES_MAX ? n - SAVES_MAX : 0;
    return list_write(dir, list + drop, n - drop, is == LIST_BAD);
}

// ---- the save
static bool save_id(const char *path, uint8_t id[16]) {  // as the file says: one cut short has a hash that no save has
    uint8_t h[32];
    FILE *f = fopen(path, "rb");
    bool ok = f && !fseek(f, -32, SEEK_END) && fread(h, 1, 32, f) == 32;
    if (f) fclose(f);
    if (ok) memcpy(id, h, 16);
    return ok;
}

// The block at `key`, in the clear (its bytes changed in place); NULL: not there, or not of that kind
static uint8_t *clear_block(const Save *save, uint32_t key, uint32_t *len) {
    Block b;
    if (!find_block(save, key, &b) || (b.type != 4 && b.type != 5)) return NULL;
    Stream t = stream(b.key);
    for (uint32_t i = 0; i < b.len; i++) b.p[b.head + i] ^= stream_at(&t, b.head + i);
    *len = b.len;
    return b.p + b.head;
}

// A Pokémon as it is stored: from +8 on, XORed with a sequence started from its first word (EC), and its four parts of 80
// bytes in an order the EC tells. The species is in the first part (+8), the level it was met at in the last (+0x125).
// Its species if it is one the event gives, or 0
static uint32_t event_mon(const uint8_t *m) {
    uint32_t ec = rd32(m), x = ec, order = (ec >> 13 & 31) % 24;
    uint8_t part[4] = {0, 1, 2, 3}, place[4] = {0}, d[MON];
    if (!ec) return 0;  // (an empty place)
    memcpy(d, m, 8);
    uint16_t sum = 0;
    for (uint32_t i = 8; i < 328; i += 2) {
        x = x * 0x41c64e6du + 0x6073u;
        uint16_t w = (uint16_t)((m[i] | m[i + 1] << 8) ^ x >> 16);
        d[i] = (uint8_t)w, d[i + 1] = (uint8_t)(w >> 8), sum = (uint16_t)(sum + w);
    }
    if (sum != (d[6] | d[7] << 8)) return 0;
    static const uint8_t STEP[4] = {6, 2, 1, 1};
    for (uint32_t i = 0; i < 4; order %= STEP[i++]) {  // the order-th of the 24, as in a dictionary
        uint32_t k = order / STEP[i];
        place[part[k]] = (uint8_t)i;
        memmove(part + k, part + k + 1, 3 - k);
    }
    const uint8_t *a = d + 8 + 80 * place[0], *last = d + 8 + 80 * place[3];
    uint32_t species = a[0] | (uint32_t)a[1] << 8;
    return (species == MIRAIDON || species == KORAIDON) && (last[0x125 - 8 - 240] & 0x7f) == MET_LEVEL ? species : 0;
}

// What a save tells of itself. save: as save_open left it; its blocks are changed
static void look(const Save *save, Seen *to) {
    uint32_t len = 0;
    memset(to, 0, sizeof *to), memcpy(to->id, save->p + save->n, 16);
    const uint8_t *p = clear_block(save, TRAINER_KEY, &len);
    if (p && len >= 4) to->whose = true, to->trainer = rd32(p);
    static const uint32_t WHERE[] = {PARTY_KEY, BOXES_KEY};
    for (int w = 0; w < 2; w++) {
        uint32_t max = w ? BOXES : PARTY;
        p = clear_block(save, WHERE[w], &len);
        for (uint32_t i = 0; p && i < max && (i + 1) * MON <= len; i++) {
            uint32_t species = event_mon(p + i * MON);
            if (species) to->mon[to->n].species = species, to->mon[to->n++].ec = rd32(p + i * MON);
        }
    }
}
static bool has_new(const Seen *now, const Seen *before, uint32_t species) {
    for (int i = 0, k; i < now->n; i++) {
        if (now->mon[i].species != species) continue;
        for (k = 0; k < before->n && before->mon[k].ec != now->mon[i].ec;) k++;
        if (k == before->n) return true;
    }
    return false;
}

static void see_both(Seen *now, const Seen *other) {
    for (int i = 0, k; i < other->n && now->n < 2 * (PARTY + BOXES); i++) {
        for (k = 0; k < now->n && now->mon[k].ec != other->mon[i].ec;) k++;
        if (k == now->n) now->mon[now->n++] = other->mon[i];
    }
}

// ---- from services/fs.c
// The game has read all of a file of the save folder. "main": the save that is played from now on. Read again though it is
// the one being played (to copy it, say): nothing changes. "backup" is the older one it offers when main is broken: then
// that is the one. Both read and whole, in whatever order, it can't be told which of them is played: known is what both have,
// and the Pokémon of either were there before.
void sv_opposite_save_read(const char *path, uint64_t addr, uint64_t size) {
    static Seen now;  // (under io)
    const char *base = strrchr(path, '/');
    if (!base || size < 1024 || size > 64 << 20 || (strcmp(base, "/main") && strcmp(base, "/backup")) || (size_t)(base - path) >= sizeof s.dir) return;
    char dir[1100];
    snprintf(dir, sizeof dir, "%.*s", (int)(base - path), path);
    if (!save_dir(dir)) return;
    bool backup = !strcmp(base, "/backup");
    const uint8_t *hash = (const uint8_t *)(uintptr_t)addr + size - 32;
    pthread_mutex_lock(&io);
    pthread_mutex_lock(&lock);
    bool here = s.loaded && !strcmp(s.dir, dir), same = here && !memcmp(s.seen.id, hash, 16);
    pthread_mutex_unlock(&lock);
    Save save = {same ? NULL : malloc(size), 0};
    if (save.p) {
        memcpy(save.p, (const void *)(uintptr_t)addr, size);
        if (save_open(&save, size)) {
            look(&save, &now);
            uint8_t games = list_find(dir, now.id);
            pthread_mutex_lock(&lock);
            if (s.pending) LOG("[opposite] another save is loaded: the capture that was never saved is forgotten\n");
            if (here && backup != s.backup) games &= s.games, see_both(&now, &s.seen);
            s.loaded = true, s.games = games, s.pending = 0, s.unwritten = false, s.seen = now, s.backup = backup;
            snprintf(s.dir, sizeof s.dir, "%s", dir);
            pthread_mutex_unlock(&lock);
            if (games) LOG("[opposite] this save has the other game's legendary (caught in%s%s)\n", games & SCARLET ? " Scarlet" : "", games & VIOLET ? " Violet" : "");
        } else {  // (the game won't play it either. A main: nothing is known, of it or of the one before)
            LOG("[opposite] %s isn't whole: not looked at\n", path);
            pthread_mutex_lock(&lock);
            if (!backup) memset(&s, 0, sizeof s);
            pthread_mutex_unlock(&lock);
        }
        free(save.p);
    } else if (!same) {  // (no memory for it)
        pthread_mutex_lock(&lock);
        memset(&s, 0, sizeof s);
        pthread_mutex_unlock(&lock);
    }
    pthread_mutex_unlock(&io);
}

// The game has committed the save folder dir
void sv_opposite_save_written(const char *dir) {
    static Seen now, before;  // (under io)
    char path[1200];
    uint8_t id[16], got = 0;
    if (!save_dir(dir)) return;
    pthread_mutex_lock(&io);
    pthread_mutex_lock(&lock);
    bool loaded = s.loaded, mine = !loaded || !strcmp(s.dir, dir), unwritten = s.unwritten;
    uint8_t games = s.games, pending = s.pending, dropped = 0;
    before = s.seen;
    pthread_mutex_unlock(&lock);
    snprintf(path, sizeof path, "%s/main", dir);
    if (!mine || !save_id(path, id) || (loaded && !unwritten && !memcmp(id, before.id, 16))) {
        pthread_mutex_unlock(&io);  // (another file's commit: this one is as it was)
        return;
    }
    if (games || pending) {
        Save save;
        if (!save_read(path, &save)) {
            LOG("[opposite] the save isn't whole: nothing is written down of it\n");
            pthread_mutex_unlock(&io);
            return;
        }
        look(&save, &now), free(save.p);
        if (!now.whose || (before.whose ? now.trainer != before.trainer : games)) {
            LOG("[opposite] the save is of another adventure than the one loaded, or can't be told: nothing known is carried over\n");
            games = 0, dropped = pending;
        } else if (pending && has_new(&now, &before, pending == SCARLET ? MIRAIDON : KORAIDON)) got = pending;
        else if (pending) LOG("[opposite] the save hasn't got the Pokémon: the capture isn't written down yet\n");
    } else {  // (nothing to carry over: not worth the 40 ms. The trainer isn't known then, the Pokémon are the last seen)
        now = before, now.whose = false;
        memcpy(now.id, id, 16);
    }
    games |= got;
    bool ok = !games || list_add(dir, now.id, games);
    if (got && ok) LOG("[opposite] the other game's legendary is in the save: written down\n");
    if (!ok) LOG("[opposite] with the next save again; stopped before it, the legendary may be met once more\n");
    pthread_mutex_lock(&lock);
    s.loaded = true, s.games = games, s.pending &= (uint8_t)~(got | dropped), s.unwritten = !ok, s.seen = now, s.backup = false;
    snprintf(s.dir, sizeof s.dir, "%s", dir);
    pthread_mutex_unlock(&lock);
    pthread_mutex_unlock(&io);
}

// ---- from sv_opposite_legendary.c
void sv_opposite_save_caught(void) {
    pthread_mutex_lock(&lock);
    s.pending = game_bit(fs_game_slot());
    pthread_mutex_unlock(&lock);
}
bool sv_opposite_save_has(void) {  // the save being played, as loaded or since saved: this game's event gave it already
    pthread_mutex_lock(&lock);
    bool has = s.games & game_bit(fs_game_slot());
    pthread_mutex_unlock(&lock);
    return has;
}

// ---- from the start screen: its tools change dir's save in place (the game isn't running on it: save_lock)
unsigned sv_opposite_edit_before(const char *dir) {
    char path[1200];
    uint8_t id[16];
    snprintf(path, sizeof path, "%s/main", dir);
    pthread_mutex_lock(&io);
    unsigned games = save_id(path, id) ? list_find(dir, id) : 0;
    pthread_mutex_unlock(&io);
    return games;
}
void sv_opposite_edit_after(const char *dir, unsigned games) {
    char path[1200];
    uint8_t id[16];
    snprintf(path, sizeof path, "%s/main", dir);
    pthread_mutex_lock(&io);
    if (games && save_id(path, id)) list_add(dir, id, (uint8_t)games);
    pthread_mutex_unlock(&io);
}
