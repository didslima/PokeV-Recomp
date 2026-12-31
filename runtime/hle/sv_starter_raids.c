// Pokémon Scarlet / Violet: event Tera Raids of this recompilation's own, three switches of the start screen's Enhancements
// page (all off by default):
// - LARECOMP_SV_STARTER_RAIDS=1: Paldea's three starters. Nothing else in the game gives them but the one chosen on the
//   first day: they are in none of its wild tables and in none of its raids. Each day three crystals of each of the three
//   (STARTER_EACH) are among Paldea's 69, with the glow of an event: with one of each, a player looked into ten crystals and
//   met none.
// - LARECOMP_SV_PARADOX_RAIDS=1: the other game's two Paradoxes of The Indigo Disk (Gouging Fire and Raging Bolt in Violet,
//   Iron Boulder and Iron Crown in Scarlet), two crystals of each a day (PARADOX_EACH). Only once this game's own two have
//   been met in Perrin's quest (both events "End" in the save: nothing of the story comes early), never shiny, as there.
//   Looked at as the save is read: they are there from the start of the game after. LARECOMP_SV_PARADOX_RAIDS_ANY=1 (tests
//   only): without the quest.
// - LARECOMP_SV_WAKE_LEAVES_RAIDS=1: Walking Wake and Iron Leaves, both in both games, two crystals of each a day. The game
//   only ever gave them in event raids sent by Nintendo (Wake to Scarlet, Leaves to Violet), for those who were there.
//   Never shiny, as then, unless the Tera Raid Shiny Cheat is on (Cheats > Shiny, offline; sv_tera_raid_shiny.c leaves
//   event raids alone, so it is said in our table: such a one never existed, PKHeX and HOME refuse it). Only once the save has the 5-star raids open (those events had 5 stars alone: the end of the
//   game). LARECOMP_SV_WAKE_LEAVES_RAIDS_ANY=1 (tests only): before that too.
// The save keeps one event, so they all share it: what is on is made into one, with its own number.
//
// The game has event raids of its own, and keeps the event it was last sent IN THE SAVE: a table of Pokémon, a table of
// how many crystals each group of them gets, two of rewards, and the event's number. It draws from them at each change of
// day, online or not. So an event of ours only has to be in the save as the game reads it: this changes the bytes the game
// has just read, in its memory (fs.c, the save's Read), never the file. The file changes when the player saves, as with
// anything else in the game. The tables are made here, from nothing: none of it is the game's data.
//
// Somebody else's event (one sent before the save was brought here, or by a server) isn't lost: its blocks go to a file next
// to the save first (KEPT), and come back once this is off. If they can't be kept, nothing is changed. The save as it was
// before the first time is also in <save root>/backups.
//
// Both off, and a save with our event in it: the event goes (the one kept comes back, or none), and its crystals become ordinary
// ones. What was caught stays: it is a Pokémon like any other.
#include "../hle.h"
#include "../rt.h"
#include "enhancements.h"
#include "sv_save_format.h"
#include "sv_tera_raid_shiny.h"
#include <sys/stat.h>
#include <unistd.h>

#define KEPT "raid_event_before.bin"
#define KEPT_HEAD "raid event 1\n"
// Ours: no other's (they are dates and a number too), one per content: each mix of the three. Its raids are
// numbered after it (so 100 apart). To change with the tables below (and the one before goes in ours(): a save with it gets
// the new tables, and what KEPT holds stays the save's own event). Walking Wake and Iron Leaves shiny: SHINY more, so that
// the cheat turned on or off makes the event anew
enum { WITH_STARTERS = 1, WITH_PARADOXES = 2, WITH_WAKE_LEAVES = 4, MIXES = 8, SHINY = 50 };
static const uint32_t EVENT_IDS[MIXES] = {0, 2026122670u, 2026123100u, 2026123200u, 2026123300u, 2026123400u, 2026123500u, 2026123600u};
// (2026122610 and 2026122650: test builds', whose crystals of the first day had ordinary Pokémon in them, see GROUP_OF_KEY)
static bool ours(uint32_t id) {
    for (int i = 1; i < MIXES; i++) if (id == EVENT_IDS[i] || (i & WITH_WAKE_LEAVES && id == EVENT_IDS[i] + SHINY)) return true;
    return id == 2026122610u || id == 2026122650u;
}
int fs_replace_file(const char *from, const char *to);  // runtime/services/fs.c

// The save's blocks of the event, all of a fixed size (the game stops at another), all zeros where there never was one
enum { ENEMIES, GROUPS, REWARDS, LOTTERY, ID, EVENT_BLOCKS };
static const struct { uint32_t key, len; } BLOCKS[EVENT_BLOCKS] = {
    [ENEMIES] = {0x0520a1b0u, 30000}, [GROUPS] = {0x095451e4u, 88}, [REWARDS] = {0x7d6c2b82u, 27456},
    [LOTTERY] = {0xa52b4811u, 53464}, [ID] = {0x37b99b4du, 4}};
#define BLOCKS_MAX 53464u
#define EVENT_BYTES (30000u + 88 + 27456 + 53464 + 4)
// Paldea's crystals: after two seeds of 8 bytes, 32 bytes each: is it there (32 bits), ..., what is in it (+24)
#define CRYSTALS_KEY 0xcaac8800u
enum { CRYSTALS_AT = 16, CRYSTAL = 32, CRYSTAL_KIND = 24, ORDINARY = 0, EVENT = 2, MIGHTIEST = 3 };  // (1: the black ones)

// Which group of the event each of the 100 is of, 32 bits each, -1: none. The game fills it as it draws them; an event
// crystal without its group here glows like one and has an ordinary Pokémon in it
#define GROUP_OF_KEY 0x292b0e45u
#define GROUP_OF_LEN 400u

// ---- the tables, FlatBuffers written forwards: a table, then what it points at
typedef struct { uint8_t *p; uint32_t n, cap; } Out;
static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *p, uint32_t v) { w16(p, v), w16(p + 2, v >> 16); }
static void w64(uint8_t *p, uint64_t v) { w32(p, (uint32_t)v), w32(p + 4, (uint32_t)(v >> 32)); }
static uint32_t room(Out *o, uint32_t n, uint32_t align) {
    uint32_t at = (o->n + align - 1) / align * align;
    if (at + n > o->cap) { o->n = o->cap + 1; return 0; }  // (looked at once, at the end: never with these tables)
    return o->n = at + n, at;
}
// A table of `size` bytes whose field i is at at[i] in it (0: left out, it reads as 0). align: 8 where it has a 64-bit field
static uint32_t table(Out *o, const uint8_t *at, uint32_t fields, uint32_t size, uint32_t align) {
    uint32_t v = room(o, 4 + 2 * fields, 2), t = room(o, size, align);
    w16(o->p + v, 4 + 2 * fields), w16(o->p + v + 2, size);
    for (uint32_t i = 0; i < fields; i++) w16(o->p + v + 4 + 2 * i, at[i]);
    w32(o->p + t, t - v);
    return t;
}
static void point(Out *o, uint32_t field, uint32_t to) { w32(o->p + field, to - field); }
static uint32_t list(Out *o, uint32_t n) {  // the root, a table whose only field is a list: where its first entry is
    static const uint8_t AT[] = {4};
    uint32_t root = room(o, 4, 4), t = table(o, AT, 1, 8, 4);
    point(o, root, t);
    uint32_t v = room(o, 4 + 4 * n, 4);
    point(o, t + 4, v), w32(o->p + v, n);
    return v + 4;
}

// The five difficulties: the player meets those of their own progress, as with any raid. How strong and how much HP is as in
// the game's ordinary raids, and so are the rewards: a hash of one of its own tables of them, of the same difficulty.
// (from the 4th on, with the shield)
static const struct { uint8_t level, best_ivs, hidden; uint16_t hp; uint8_t shield_time; uint64_t fixed, drawn; } STARS[5] = {
    {12, 1, 0, 500, 0, 1453407049952680673ull, 15162778972308788368ull},
    {20, 1, 0, 500, 0, 2509815283604296356ull, 18274910994316513853ull},
    {35, 2, 1, 800, 0, 8835429315307457292ull, 8835429315307457292ull},
    {45, 3, 1, 1200, 40, 6567695200088031575ull, 6567695200088031575ull},
    {75, 4, 1, 2000, 30, 11960183969377646130ull, 11960183969377646130ull}};
static const uint16_t STARTERS[3] = {906, 909, 912};  // Sprigatito, Fuecoco, Quaxly
static const uint16_t WAKE_LEAVES[2] = {980, 987};  // by the game's own numbers (1009, 1010 in the Pokédex)
enum { NSTARS = 5, SPECIES = 7, STARTER_EACH = 3, PARADOX_EACH = 2, CRYSTALS_OURS = 3 * STARTER_EACH + 4 * PARADOX_EACH };
enum { ANY_TERA = 1, IVS_BEST = 1, NO_RARE = 1, RARE = 2 };  // (rareType, 0: the game's odds)

// What the event has: its species, each a group of its own, and how many crystals a day that one gets
typedef struct {
    uint32_t id;
    int n;
    struct { uint16_t species; uint8_t each, rare; } of[SPECIES];
} Content;

// The other game's two, by the game's own numbers (not the Pokédex's: 1020 to 1023 there). 0: neither game
static const uint16_t *paradoxes(void) {
    static const uint16_t IN_SCARLET[] = {1020, 1019};  // Iron Boulder, Iron Crown
    static const uint16_t IN_VIOLET[] = {1017, 1018};   // Gouging Fire, Raging Bolt
    if (g_program_id == 0x0100A3D008C5C000ull) return IN_SCARLET;
    if (g_program_id == 0x01008F6008C5E000ull) return IN_VIOLET;
    return NULL;
}
static Content content(int with, bool shiny) {
    shiny = shiny && with & WITH_WAKE_LEAVES;
    Content c = {EVENT_IDS[with] + (shiny ? SHINY : 0), 0, {{0, 0, 0}}};
    if (with & WITH_STARTERS)
        for (int i = 0; i < 3; i++) c.of[c.n].species = STARTERS[i], c.of[c.n++].each = STARTER_EACH;
    if (with & WITH_PARADOXES)
        for (int i = 0; i < 2; i++) c.of[c.n].species = paradoxes()[i], c.of[c.n].each = PARADOX_EACH, c.of[c.n++].rare = NO_RARE;
    if (with & WITH_WAKE_LEAVES)
        for (int i = 0; i < 2; i++) c.of[c.n].species = WAKE_LEAVES[i], c.of[c.n].each = PARADOX_EACH, c.of[c.n++].rare = shiny ? RARE : NO_RARE;
    return c;
}

static void make_enemies(Out *o, const Content *c) {
    static const uint8_t ENTRY[] = {4};
    // which game (0: both), number, group, difficulty, rate, rewards, drawn rewards, how caught, level caught, Pokémon, size, boss, time
    static const uint8_t RAID[] = {0, 4, 44, 24, 45, 8, 16, 46, 47, 28, 32, 36, 40};
    // species, form, sex, item, level, ball, moves' kind, 4 moves, Tera type, nature, ability, IVs' kind, IVs, how many best,
    // EVs, shiny, size's kind, size
    static const uint8_t MON[] = {44, 0, 0, 0, 4, 0, 0, 8, 12, 16, 20, 24, 0, 28, 32, 36, 46, 40, 0, 0, 0};
    static const uint8_t WITH_RARE[] = {44, 0, 0, 0, 4, 0, 0, 8, 12, 16, 20, 24, 0, 28, 32, 36, 46, 40, 48, 0, 0};  // (and shiny)
    // HP, shield: at which HP, time, for how long, damage to break it, (penalty: 2), damage through it: any, Tera, Terastallized; 6 extra actions
    static const uint8_t BOSS[] = {4, 6, 7, 8, 10, 0, 0, 11, 12, 13, 16, 20, 24, 28, 32, 36, 0, 0, 0};
    static const uint8_t NONE[7] = {0};
    const int total = c->n * NSTARS;
    uint32_t entries = list(o, (uint32_t)total), raids[SPECIES * NSTARS], mons[SPECIES * NSTARS], bosses[NSTARS];
    for (int i = 0; i < total; i++) {
        int star = i % NSTARS;
        uint8_t rare = c->of[i / NSTARS].rare;
        uint32_t e = table(o, ENTRY, 1, 8, 4), r = raids[i] = table(o, RAID, sizeof RAID, 48, 8);
        uint8_t *p = o->p + r;
        point(o, entries + 4 * (uint32_t)i, e), point(o, e + 4, r);
        w32(p + 4, c->id + 1 + (uint32_t)i), w64(p + 8, STARS[star].fixed), w64(p + 16, STARS[star].drawn);
        w32(p + 24, (uint32_t)star + 1);
        p[44] = (uint8_t)(i / NSTARS + 1), p[45] = 20, p[46] = 1, p[47] = STARS[star].level;  // (1: as often as it is met)
        uint32_t m = mons[i] = table(o, rare ? WITH_RARE : MON, sizeof MON, rare ? 52 : 48, 4);
        point(o, r + 28, m), p = o->p + m;
        w32(p + 4, STARS[star].level), w32(p + 24, ANY_TERA), w32(p + 28, STARS[star].hidden), w32(p + 32, IVS_BEST);
        w16(p + 44, c->of[i / NSTARS].species), p[46] = STARS[star].best_ivs;
        if (rare) w32(p + 48, rare);
    }
    for (int k = 0; k < NSTARS; k++) {
        uint8_t *p = o->p + (bosses[k] = table(o, BOSS, sizeof BOSS, 40, 4));
        w16(p + 4, STARS[k].hp);
        if (STARS[k].shield_time) p[6] = 50, p[7] = STARS[k].shield_time, w16(p + 8, 9999), p[10] = 20, p[11] = 20, p[12] = 80, p[13] = 40;
    }
    // what is the same for all: no move chosen, no EVs, any size, no extra action, the usual time (there all the same: the
    // game follows these without looking whether they are there)
    uint32_t move = table(o, NONE, 2, 4, 4), six = table(o, NONE, 6, 4, 4), action = table(o, NONE, 4, 4, 4), time = table(o, NONE, 7, 4, 4);
    for (int i = 0; i < total; i++) {
        for (uint32_t k = 0; k < 4; k++) point(o, mons[i] + 8 + 4 * k, move);
        point(o, mons[i] + 36, six), point(o, mons[i] + 40, six);
        point(o, raids[i] + 32, six), point(o, raids[i] + 36, bosses[i % NSTARS]), point(o, raids[i] + 40, time);
    }
    for (int k = 0; k < NSTARS; k++)
        for (uint32_t a = 0; a < 6; a++) point(o, bosses[k] + 16 + 4 * a, action);
}
static void make_groups(Out *o, const Content *what) {  // how many crystals a day each of the 10 groups gets
    static const uint8_t ENTRY[] = {4, 8}, COUNTS[] = {4, 5, 6, 7, 8, 9, 10, 11, 12, 13};
    uint32_t entries = list(o, 1), e = table(o, ENTRY, 2, 12, 4), c = table(o, COUNTS, 10, 16, 4);
    point(o, entries, e), w32(o->p + e + 4, what->id), point(o, e + 8, c);
    for (int i = 0; i < what->n; i++) o->p[c + 4 + (uint32_t)i] = what->of[i].each;
}
static bool make(int which, uint8_t *p, const Content *c) {  // p: zeros, BLOCKS[which].len of them
    Out o = {p, 0, BLOCKS[which].len};
    if (which == ENEMIES) make_enemies(&o, c);
    else if (which == GROUPS) make_groups(&o, c);
    else if (which == ID) w32(p, c->id);
    else list(&o, 0);  // (no rewards of its own)
    return o.n <= o.cap;
}

// ---- the save, open (sv_save_format.h save_open)
static bool event_blocks(const Save *s, Block b[EVENT_BLOCKS]) {
    for (int i = 0; i < EVENT_BLOCKS; i++)
        if (!find_block(s, BLOCKS[i].key, &b[i]) || (b[i].type != 4 && b[i].type != 5) || b[i].len != BLOCKS[i].len) return false;
    return true;
}
static void block_xor(const Block *b, uint8_t *to, const uint8_t *from) {  // out of the save, or into it
    Stream t = stream(b->key);
    for (uint32_t i = 0; i < b->len; i++) to[i] = from[i] ^ stream_at(&t, b->head + i);
}
// Has this story event of the game's run to its end? The save keeps its state as a text, in a block named by the hash of
// the state's name (FNV-1a 64, its low half)
static bool story_done(const Save *s, const char *event) {
    char name[96];
    uint64_t h = 0xcbf29ce484222645ull;
    snprintf(name, sizeof name, "EventSystem_Event_%s_CurrentState", event);
    for (const char *p = name; *p; p++) h = (h ^ (uint8_t)*p) * 0x100000001b3ull;
    Block b;
    uint8_t state[64];
    if (!find_block(s, (uint32_t)h, &b) || b.len < 4 || b.len > sizeof state) return false;
    block_xor(&b, state, b.p + b.head);
    return !memcmp(state, "End", 4);
}

// Has the save the 5-star raids open? A yes or no of its own (a block that is its type alone: 2 yes, 1 no)
#define FIVE_STARS_KEY 0x9535f471u
static bool five_stars(const Save *s) {
    Block b;
    return find_block(s, FIVE_STARS_KEY, &b) && b.type == 2;
}

// The event in the save goes and `event` (all five blocks, one after another) comes; its first n crystals are there at
// once, as the game draws them: the first of the list, of the groups in_group says. NULL: only looks whether the save can
// be changed
static bool change(const Save *s, const uint8_t *event, const uint8_t *in_group, int n) {
    Block b[EVENT_BLOCKS], c, g;
    if (!event_blocks(s, b) || !find_block(s, CRYSTALS_KEY, &c) || (c.type != 4 && c.type != 5) || c.len < CRYSTALS_AT + CRYSTAL || c.len > BLOCKS_MAX) return false;
    if (!find_block(s, GROUP_OF_KEY, &g) || (g.type != 4 && g.type != 5) || g.len != GROUP_OF_LEN || (c.len - CRYSTALS_AT) / CRYSTAL > GROUP_OF_LEN / 4) return false;
    if (!event) return true;
    uint8_t group_of[GROUP_OF_LEN], *group = group_of;
    uint8_t *crystals = malloc(c.len);
    if (!crystals) return false;
    for (int i = 0; i < EVENT_BLOCKS; event += b[i++].len) block_xor(&b[i], b[i].p + b[i].head, event);
    block_xor(&c, crystals, c.p + c.head), memset(group_of, 255, sizeof group_of);  // (all of them were of the event that goes)
    int put = 0;
    for (uint32_t at = CRYSTALS_AT; at + CRYSTAL <= c.len; at += CRYSTAL, group += 4) {
        uint32_t kind = rd32(crystals + at + CRYSTAL_KIND);
        if (kind == EVENT || kind == MIGHTIEST) kind = ORDINARY;  // (of the event that goes)
        if (put < n && rd32(crystals + at) == 1 && kind == ORDINARY) kind = EVENT, w32(group, in_group[put++]);
        w32(crystals + at + CRYSTAL_KIND, kind);
    }
    block_xor(&c, c.p + c.head, crystals), block_xor(&g, g.p + g.head, group_of);
    free(crystals);
    return true;
}

// ---- the files
static bool write_new(const char *path, const void *head, size_t nhead, const uint8_t *p, size_t n) {
    char fresh[1300];
    snprintf(fresh, sizeof fresh, "%s.new", path);
    FILE *f = fopen(fresh, "wb");
    bool ok = f && fwrite(head, 1, nhead, f) == nhead && fwrite(p, 1, n, f) == n && !fflush(f) && !fsync(fileno(f));
    if (f && fclose(f)) ok = false;
    if (ok && !fs_replace_file(fresh, path)) return true;
    if (f) unlink(fresh);
    return false;
}
static uint32_t check(const uint8_t *p, size_t n) {
    uint32_t h = 0x811c9dc5u;
    while (n--) h = (h ^ *p++) * 0x01000193u;
    return h;
}
// KEPT: its head, the event's blocks (EVENT_BYTES), their FNV-1a 32
static bool kept_read(const char *path, uint8_t *event) {  // event: 4 more than EVENT_BYTES
    char head[sizeof KEPT_HEAD - 1];
    FILE *f = fopen(path, "rb");
    bool ok = f && fread(head, 1, sizeof head, f) == sizeof head && !memcmp(head, KEPT_HEAD, sizeof head) &&
              fread(event, 1, EVENT_BYTES + 4, f) == EVENT_BYTES + 4 && fgetc(f) == EOF;
    if (f) fclose(f);
    return ok && rd32(event + EVENT_BYTES) == check(event, EVENT_BYTES);
}

// The game has read size bytes, all of the file at path, to p (fs.c)
void sv_starter_raids_save_read(const char *path, uint8_t *p, uint64_t size) {
    const char *base = strrchr(path, '/');
    size_t dir = base ? (size_t)(base - path) : 0;
    if (!base || (strcmp(base, "/main") && strcmp(base, "/backup")) || dir < 7 || dir > 1000 || strncmp(base - 7, "/save_0", 7)) return;
    if (size < 1024 || size > 64 << 20) return;
    bool starters = rt_enhancement_on("LARECOMP_SV_STARTER_RAIDS");
    bool paradox = rt_enhancement_on("LARECOMP_SV_PARADOX_RAIDS") && paradoxes();
    bool wake = rt_enhancement_on("LARECOMP_SV_WAKE_LEAVES_RAIDS") && paradoxes();  // (paradoxes(): either game)
    char kept[1100], backup[1100];
    Save s = {malloc(size), 0};
    uint8_t *event = calloc(1, EVENT_BYTES + 4), *at = event;
    Block b[EVENT_BLOCKS];
    if (!s.p || !event) goto done;
    memcpy(s.p, p, size);
    if (!save_open(&s, size) || !event_blocks(&s, b) || !change(&s, NULL, NULL, 0)) {
        if (starters || paradox || wake) LOG("[raids] the save isn't as expected: left as it is\n");
        goto done;
    }
    uint8_t id[4];
    block_xor(&b[ID], id, b[ID].p + b[ID].head);
    if (paradox) {
        const char *any = getenv("LARECOMP_SV_PARADOX_RAIDS_ANY");
        if (!(any && !strcmp(any, "1")) && !(story_done(&s, "s2_side02_0010") && story_done(&s, "s2_side02_0020"))) {
            LOG("[raids] the other game's Paradoxes wait: this one's two of Perrin's quest aren't met yet\n");
            paradox = false;
        }
    }
    if (wake) {
        const char *any = getenv("LARECOMP_SV_WAKE_LEAVES_RAIDS_ANY");
        if (!(any && !strcmp(any, "1")) && !five_stars(&s)) {
            LOG("[raids] Walking Wake and Iron Leaves wait: the 5-star raids aren't open in this save yet\n");
            wake = false;
        }
    }
    Content c = content((starters ? WITH_STARTERS : 0) | (paradox ? WITH_PARADOXES : 0) | (wake ? WITH_WAKE_LEAVES : 0),
                        rt_sv_tera_raid_shiny_on());
    bool on = c.n;
    bool other = ours(rd32(id)) && rd32(id) != c.id;  // (ours, with something else in it: nothing of it to keep)
    if (on ? rd32(id) == c.id : !ours(rd32(id))) goto done;  // (already there, or never was)
    snprintf(kept, sizeof kept, "%.*s/" KEPT, (int)dir, path);
    if (on) {
        bool any = false;
        for (int i = 0; i < EVENT_BLOCKS; at += b[i++].len) block_xor(&b[i], at, b[i].p + b[i].head);
        for (uint32_t i = 0; i < EVENT_BYTES && !any; i++) any = event[i];
        w32(event + EVENT_BYTES, check(event, EVENT_BYTES));
        if (any && !other && !write_new(kept, KEPT_HEAD, sizeof KEPT_HEAD - 1, event, EVENT_BYTES + 4)) {
            LOG("[raids] the save's own raid event can't be kept in %s: the save is left as it is\n", kept);
            goto done;
        }
        if (!any) unlink(kept);  // (of another save that was in this folder)
        struct stat st;
        snprintf(backup, sizeof backup, "%.*s/backups", (int)(dir - 7), path), mkdir(backup, 0755);
        snprintf(backup, sizeof backup, "%.*s/backups/main_before_starter_raids.bak", (int)(dir - 7), path);
        if (stat(backup, &st) && !write_new(backup, "", 0, p, size)) {
            LOG("[raids] no backup in %s: the save is left as it is\n", backup);
            goto done;
        }
        memset(at = event, 0, EVENT_BYTES);
        for (int i = 0; i < EVENT_BLOCKS; at += BLOCKS[i++].len) if (!make(i, at, &c)) goto done;
        LOG("[raids] in Paldea's Tera Raids:%s%s%s%s\n", starters ? " its starters" : "", paradox ? " the other game's Paradoxes" : "",
            wake ? (rt_sv_tera_raid_shiny_on() ? " Walking Wake and Iron Leaves (shiny)" : " Walking Wake and Iron Leaves") : "",
            other ? " (instead of what was there of ours)" : any ? " (the save's own event is kept)" : "");
    } else {
        bool back = kept_read(kept, event);
        if (!back) memset(event, 0, EVENT_BYTES);
        LOG("[raids] off: our raids leave the save%s\n", back ? ", the event it had is back" : "");
    }
    uint8_t in_group[CRYSTALS_OURS];  // (the crystals of the first day: each species' own, one group after another)
    int crystals = 0;
    for (int i = 0; i < c.n; i++)
        for (int k = 0; k < c.of[i].each; k++) in_group[crystals++] = (uint8_t)(i + 1);
    if (change(&s, event, in_group, crystals)) {
        pad(s.p, s.n), save_hash(s.p, s.n, s.p + s.n);
        memcpy(p, s.p, size);
    }
done:
    free(s.p), free(event);
}
