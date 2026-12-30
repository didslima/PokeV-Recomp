// Pokémon Scarlet / Violet 4.0.0: the Battle Tower (settings battle_tower, off by default) - the academy's tournament with
// level 100 teams drawn from a pool of sets in four tiers, a streak, and statistics (battle_tower.ini).
//
// The game reads world/data/trainer/trdata/trdata_array.bin once and fights from where it read it: a trainer's team is
// whatever is there when the battle is made (tested in game, 2026-12-22: teams changed after loading were the ones
// fought). With the option on, the game gets TOWER_DIR's copy of the table (tools/za/sv_battle_tower.py, made from the
// player's own files): the game's own values, but every Pokémon of the 39 trainers the tournament can field is stored as
// a block of one size that refers only to itself, and tower.bin has the pool's sets as such blocks: a new team is six
// copies. All 39 get the same one (one of them is the next opponent).
//
// Only while a tournament runs (some of its opponents are the Blueberry club's too), which the script library tells:
//   - C2B267B516D61F270's method at line 139017 (97 instructions; main_dynamic) picks the opponents, three and a last
//     one, with the native random fDAAAA586: a tournament begins -> a new team.
//   - the battle result's class, line 78589 (130 instructions; main), reads the native result's f49DE6DBD: 1 = won;
//     the tournament (line 138907) goes on to the next battle at 1 and ends at anything else. Its fourth win ends it.
// Hook: every C function the scripts call (rt_sv_move_arrival's, tools/sv_patches.py 0x7000027b08).
//
// (The switch question and the bag, next, are the Nuzlocke mode's rules too, in every battle: sv_nuzlocke.c.)
//
// The tournament doesn't ask whether to switch when an opponent's Pokémon faints (Scarlet / Violet have no "Set" battle
// style): ask_switch below, over the native step that asks. Reached only through a table of pointers, so hle_override
// catches every call and the game code stays as it is (nothing for players to compile again).
//
// Nor can items be used from the bag: the game has a command menu without it (Battle, Pokémon, Run: online battles'),
// and no_bag below picks that one.
//
// What the trainers say in battle names their own Pokémon: the text files that has it are read for each line said, so
// sv_tower_talk_read writes the drawn team's name into what was just read.
//
// The player's Pokémon are only read (the team of the last loss). Their levels stay theirs: after a battle the game copies
// the team that fought over the player's own (main, line 33710), so levels raised for one would end up in the save.
#include "../rt.h"
#include "../settings.h"
#include "sv_battle_tower.h"
#include "sv_nuzlocke.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define RANDOM_FN 0x70024e62f0ull
#define RESULT_FN 0x7001760bf0ull
#define PICK_LD 139017u
#define PICK_SIZECODE 97u
#define RESULT_LD 78589u
#define RESULT_SIZECODE 130u
#define ROUNDS 4
#define NULL_FN 0x7001105a70ull  // cBFC8BB55.f07D561DA (is this a null object?): the first C function MENU_LD's calls
#define MENU_LD 108880u          // the battle's command menu (FDE253113EFC442F6, main): sets its buttons up
#define MENU_SIZECODE 308u
#define MENU_NO_BAG 19           // its field: true = the menu without the bag
#define ASK_FN 0x700178b9d4ull   // (table entry 0x7004484eb8) bool ask(this, int *step)
#define ASK_WORDS_AT 0x700178bb10ull
#define VTABLE 44  // what every block starts with: where its fields are
#define RECORD "battle_tower.ini"
#define TERA_DRAGON 17  // (the table's Tera Types: tools/za/sv_battle_tower.py TERA)
#define OGERPON 1017
#define TALK_NAME 16  // a name in talk/, in UTF-16 units (the script's NAME)
#define SHINY_PERCENT 5  // of the opponents' Pokémon, drawn with each team

typedef struct { char id[48]; uint32_t at[6], gem; } Trainer;
static struct {
    char magic[8];
    uint32_t total, size, tier[TOWER_TIERS], trainers, names;
    uint16_t dev, item, gem, rare;
} H;
static uint8_t *sets;       // the sets' blocks, tier by tier
static Trainer *trainers;
static char (*names)[24];   // the species'
static uint8_t *original;   // the trainers' blocks and changeGem as the game's table has them
static uint8_t *table;      // the game's own copy
static uint16_t team[6];    // the opponents' species
static bool running, test_mode, short_teams, stats_read;
static int wins, mode, tier, state = TOWER_OFF;
static TowerStats st;
static uint64_t rng;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static const char *const TIER[TOWER_TIERS] = {"UU", "OU", "Ubers", "AG"};

static uint32_t below(uint32_t n) {  // (xorshift64*)
    rng ^= rng >> 12, rng ^= rng << 25, rng ^= rng >> 27;
    return (uint32_t)(((rng * 2685821657736338717ull) >> 32) * n >> 32);
}

static bool load(void) {
    extern const char *fs_game_slot(void);
    char path[128];
    snprintf(path, sizeof path, TOWER_DIR "/%s/tower.bin", fs_game_slot());
    FILE *f = fopen(path, "rb");
    if (!f) { state = TOWER_NOT_MADE; return false; }
    bool ok = fread(&H, sizeof H, 1, f) == 1 && !memcmp(H.magic, "SVTOWER4", 8) && H.size >= VTABLE && H.size <= 1024 &&
              H.trainers && H.trainers <= 1024 && H.names <= 4096 && H.dev + 2u <= H.size && H.item + 4u <= H.size &&
              H.gem + 4u <= H.size && H.rare && H.rare + 4u <= H.size;
    uint32_t n = 0;
    for (int i = 0; ok && i < TOWER_TIERS; i++) ok = H.tier[i] >= 6 && H.tier[i] <= 4096, n += H.tier[i];
    if (ok) {
        sets = malloc((size_t)H.size * n), trainers = malloc(sizeof *trainers * H.trainers);
        original = malloc(((size_t)H.size * 6 + 1) * H.trainers), names = calloc(H.names + 1, sizeof *names);
        ok = sets && trainers && original && names && fread(sets, H.size, n, f) == n &&
             fread(trainers, sizeof *trainers, H.trainers, f) == H.trainers && fread(names, sizeof *names, H.names, f) == H.names;
        for (uint32_t i = 0; ok && i < H.trainers; i++) {
            const Trainer *t = &trainers[i];
            ok = t->gem < H.total;
            for (int k = 0; k < 6; k++) ok = ok && (uint64_t)t->at[k] + H.size <= H.total;
        }
        for (uint32_t i = 0; ok && i < H.names; i++) names[i][23] = 0;
    }
    if (!ok) LOG("[tower] %s is damaged or of another version: off\n", path), state = TOWER_NOT_MADE;
    fclose(f);
    return ok;
}

// ---- battle_tower.ini
static void mons_write(FILE *f, const char *key, const TowerMon *m) {  // name:level|name:level
    fprintf(f, "%s = ", key);
    for (int i = 0; i < 6 && m[i].name[0]; i++) fprintf(f, "%s%s:%d", i ? "|" : "", m[i].name, m[i].level);
    fputc('\n', f);
}
static void mons_read(const char *v, TowerMon *m) {
    for (int i = 0; i < 6 && *v; i++) {
        size_t n = strcspn(v, "|"), name = n;
        while (name && v[name] != ':') name--;  // (the last colon: "Type: Null" has one too)
        if (name && name < sizeof m[i].name) {
            memcpy(m[i].name, v, name), m[i].name[name] = 0;
            m[i].level = atoi(v + name + 1);
        } else i--;
        v += n + (v[n] == '|');
    }
}
static void stats_load(void) {
    if (stats_read) return;
    stats_read = true;
    memset(&st, 0, sizeof st);
    char ln[512];
    FILE *f = fopen(RECORD, "r");
    while (f && fgets(ln, sizeof ln, f)) {
        int i, a, b;
        ln[strcspn(ln, "\r\n")] = 0;
        char *v = strstr(ln, " = ");
        if (!v) continue;
        if (sscanf(ln, "tier%d = %d %d", &i, &a, &b) == 3) {
            if (i >= 0 && i < TOWER_TIERS && a >= 0 && b >= 0) st.tier[i].wins = a, st.tier[i].losses = b;
        } else if (sscanf(ln, "mode%d = %d %d", &i, &a, &b) == 3) {
            if (i >= 0 && i < TOWER_MODES && a >= 0) st.mode[i].streak = a, st.mode[i].best = b < a ? a : b;
        } else if (sscanf(ln, "tournaments = %d", &a) == 1) st.tournaments = a < 0 ? 0 : a;
        else if (sscanf(ln, "lost = %d %d", &a, &b) == 2) st.lost_tier = a < 0 || a >= TOWER_TIERS ? 0 : a, st.lost_streak = b;
        else if (!strncmp(ln, "when = ", 7)) snprintf(st.when, sizeof st.when, "%s", v + 3);
        else if (!strncmp(ln, "theirs = ", 9)) mons_read(v + 3, st.theirs);
        else if (!strncmp(ln, "yours = ", 8)) mons_read(v + 3, st.yours);
    }
    if (f) fclose(f);
}
static void stats_save(void) {
    FILE *f = fopen(RECORD ".new", "w");
    if (!f) { LOG("[tower] cannot write " RECORD "\n"); return; }
    fprintf(f, "# Battle Tower. tier: wins losses (UU, OU, Ubers, AG); mode: streak best (climb, then each tier)\n");
    for (int i = 0; i < TOWER_TIERS; i++) fprintf(f, "tier%d = %d %d\n", i, st.tier[i].wins, st.tier[i].losses);
    for (int i = 0; i < TOWER_MODES; i++) fprintf(f, "mode%d = %d %d\n", i, st.mode[i].streak, st.mode[i].best);
    fprintf(f, "tournaments = %d\n", st.tournaments);
    if (st.when[0]) {
        fprintf(f, "when = %s\nlost = %d %d\n", st.when, st.lost_tier, st.lost_streak);
        mons_write(f, "theirs", st.theirs), mons_write(f, "yours", st.yours);
    }
    bool ok = !ferror(f);
    ok = !fclose(f) && ok;
    if (ok) {
#ifdef _WIN32
        remove(RECORD);
#endif
        ok = !rename(RECORD ".new", RECORD);
    }
    if (!ok) LOG("[tower] cannot write " RECORD "\n");
}

void sv_tower_stats(TowerStats *out) {
    pthread_mutex_lock(&lock);
    stats_load();
    *out = st;
    pthread_mutex_unlock(&lock);
}
void sv_tower_stats_reset(void) {
    pthread_mutex_lock(&lock);
    stats_read = true;
    memset(&st, 0, sizeof st);
    stats_save();
    pthread_mutex_unlock(&lock);
}
int sv_tower_state(void) {
    pthread_mutex_lock(&lock);
    int s = state == TOWER_READY && running ? TOWER_RUNNING : state;
    pthread_mutex_unlock(&lock);
    return s;
}

// ---- what they say. TOWER_DIR's copy of a text file is the game's own text with room in the lines that name a Pokémon;
// talk/<language>/... says how to write them (tools/za/sv_battle_tower.py talk_file). The one they speak of is the last
// of the team: the only one that Terastallizes.
static struct { uint8_t *at, *was, *now; uint32_t size; char path[96]; } kept;  // trmsg.dat: the game's, as read, as last written

static bool talk_write(uint8_t *d, const char *path, uint64_t size) {
    extern const char *fs_game_slot(void);
    struct { char magic[8]; uint32_t total, names, lines, units; } h;
    typedef struct { uint32_t line, pos, len, room, at, pre, suf; } Line;
    char p[256];
    snprintf(p, sizeof p, TOWER_DIR "/%s/talk/%.*s.bin", fs_game_slot(), (int)(strlen(path) - 16), path + 12);
    FILE *f = fopen(p, "rb");
    if (!f) return false;  // (a text without such lines)
    Line *ln = NULL;
    uint16_t *u = NULL, name[TALK_NAME] = {0};
    const uint16_t who = team[short_teams ? 0 : 5];
    bool ok = fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.magic, "SVTALK1", 8) && h.total == size && who < h.names &&
              h.lines <= 1024 && h.units <= 1 << 20 && (ln = malloc(sizeof *ln * (h.lines + 1))) &&
              (u = malloc(2 * (h.units + 1))) && !fseek(f, (long)(sizeof h + sizeof name * who), SEEK_SET) &&
              fread(name, sizeof name, 1, f) == 1 && !fseek(f, (long)(sizeof h + sizeof name * h.names), SEEK_SET) &&
              fread(ln, sizeof *ln, h.lines, f) == h.lines && fread(u, 2, h.units, f) == h.units;
    fclose(f);
    uint32_t nn = 0;
    while (nn < TALK_NAME && name[nn]) nn++;
    ok = ok && nn && nn < TALK_NAME;
    for (uint32_t i = 0; ok && i < h.lines; i++) {  // (all of them as they should be, or nothing is touched)
        const Line *l = &ln[i];
        const uint64_t e = 0x14 + 8ull * l->line;
        uint32_t pos;
        uint16_t len;
        ok = e + 8 <= size && l->pos + 2ull * l->room <= size && (uint64_t)l->at + l->pre + l->suf <= h.units &&
             (uint64_t)l->pre + l->suf + (l->suf ? nn : 0) <= l->room && l->room <= 0xffff;
        if (ok) memcpy(&pos, d + e, 4), memcpy(&len, d + e + 4, 2), ok = pos + 0x10 == l->pos && len == l->len;
    }
    for (uint32_t i = 0; ok && i < h.lines; i++) {
        const Line *l = &ln[i];
        uint16_t key = (uint16_t)(0x7c89 + 0x2983 * l->line), len = 0;  // (each line XORed with a key of its own)
        const uint16_t *part[3] = {u + l->at, name, u + l->at + l->pre};
        const uint32_t count[3] = {l->pre, l->suf ? nn : 0, l->suf};
        for (int k = 0; k < 3; k++)
            for (uint32_t j = 0; j < count[k]; j++, len++) {
                const uint16_t c = part[k][j] ^ key;
                memcpy(d + l->pos + 2 * len, &c, 2);
                key = (uint16_t)(key << 3 | key >> 13);
            }
        memcpy(d + 0x14 + 8ull * l->line + 4, &len, 2);
    }
    LOG("[tower] %s: %s\n", path, ok ? "the lines name the drawn team's last" : "not as expected, left as it is");
    free(ln), free(u);
    return ok;
}

// trmsg.dat with the team's lines, or the game's own again. Only over what is known to be there (the game may have freed it).
static void kept_write(bool ours) {
    if (!kept.at) return;
    uint8_t *b = malloc(kept.size);
    size_t got = 0;
    bool ok = b && plat_self_read((uintptr_t)kept.at, b, kept.size, &got) && !memcmp(b, kept.now, kept.size);
    if (ok) {
        memcpy(kept.now, kept.was, kept.size);
        if (ours) talk_write(kept.now, kept.path, kept.size);
        memcpy(kept.at, kept.now, kept.size);
    } else kept.at = NULL;
    free(b);
}

// ---- the teams
// Hassel, the Dragon master: his last one is always Dragon when it Terastallizes, as his lines say it is. (Not Ogerpon: its
// Tera Type is its mask's, and the game has no other look for it.)
static bool hassel(const Trainer *t) { return !strcmp(t->id, "e4_dragon_02") || !strcmp(t->id, "su2_bukatu_doragon"); }

static void draw(void) {
    // Climb: a tournament won is a tier up
    int won = st.mode[TOWER_CLIMB].streak / ROUNDS;
    tier = mode == TOWER_CLIMB ? won < TOWER_TIERS ? won : TOWER_TIERS - 1 : mode - TOWER_UU;
    const uint8_t *pool = sets, *pick[6];
    for (int i = 0; i < tier; i++) pool += (size_t)H.size * H.tier[i];
    // (six that go together exist nearly always at the first try; a pool too alike gives up on the item clause, then
    // on the species one, rather than never ending)
    for (int n = 0, tries = 0; n < 6; tries++) {
        const uint8_t *c = pool + (size_t)H.size * below(H.tier[tier]);
        bool clash = false;
        for (int k = 0; k < n; k++) {
            int32_t a, b;
            memcpy(&a, c + H.item, 4), memcpy(&b, pick[k] + H.item, 4);
            clash |= (tries < 4000 && !memcmp(c + H.dev, pick[k] + H.dev, 2)) || (tries < 2000 && a && a == b);
        }
        if (!clash) pick[n++] = c;
    }
    for (int k = 0; k < 6; k++) {
        memcpy(&team[k], pick[k] + H.dev, 2);
        const int32_t shiny = below(100) < SHINY_PERCENT ? 2 : 0;  // (2: always; a set's own "Shiny:" line stays otherwise)
        for (uint32_t i = 0; i < H.trainers; i++) {
            uint8_t *to = table + trainers[i].at[k];
            memcpy(to, pick[k], H.size);
            if (shiny) memcpy(to + H.rare, &shiny, 4);
            if (short_teams && k) memset(to + H.dev, 0, 2);  // (an empty place)
            if (k == 5 && hassel(&trainers[i]) && team[k] != OGERPON) memcpy(to + H.gem, &(const int32_t){TERA_DRAGON}, 4);
            if (k < 5) memset(to + H.gem, 0, 4);  // (the last is the only one with a Tera Type, as the game's own teams)
            table[trainers[i].gem] = 1;
        }
    }
    kept_write(true);
}

static void originals(bool keep) {  // keep: the table's -> original; else back
    uint8_t *o = original;
    for (uint32_t i = 0; i < H.trainers; i++) {
        for (int k = 0; k < 6; k++, o += H.size) {
            uint8_t *t = table + trainers[i].at[k];
            memcpy(keep ? o : t, keep ? t : o, H.size);
        }
        if (keep) *o++ = table[trainers[i].gem];
        else table[trainers[i].gem] = *o++;
    }
    if (!keep) kept_write(false);
}

// the table in memory is the one tower.bin was made with (not a mod's)
static bool same_table(void) {
    for (uint32_t i = 0; i < H.trainers; i++)
        for (int k = 0; k < 6; k++) if (memcmp(table + trainers[i].at[k], sets, VTABLE)) return false;
    return true;
}

static void begin(void) {
    if (!g_settings.battle_tower && !test_mode) return;  // (turned off since the game started)
    int m = g_settings.battle_tower_mode;
    running = true, wins = 0, mode = m < 0 || m >= TOWER_MODES ? TOWER_CLIMB : m;
    draw();
    LOG("[tower] a tournament begins: %s, streak %d, best %d\n", TIER[tier], st.mode[mode].streak, st.mode[mode].best);
}

static uint64_t rd64(uint64_t a) { return *(const uint64_t *)(uintptr_t)a; }

// ---- the player's team, out of the battle's native result: only read, and with reads that can't fault (a wrong pointer
// is no team shown, not a crash)
static bool peek(uint64_t a, void *to, size_t n) { return a >= 0x10000 && plat_self_read(a, to, n, NULL); }
static uint64_t peek64(uint64_t a) { uint64_t v = 0; return peek(a, &v, 8) ? v : 0; }

// core (a Pokémon's parameters + 0x70): +8 its calculated stats (the level first), +0x10 its PK9 data, both XORed with a
// stream seeded by the encryption constant while core + 0x18 isn't 0. The data's checksum tells whether it was read right.
static bool mon_read(uint64_t core, TowerMon *out) {
    static const uint8_t block_a[32] = {0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 2, 3, 1, 1, 2, 3,
                                        2, 3, 1, 1, 2, 3, 2, 3, 0, 0, 0, 0, 0, 0, 1, 1};
    uint64_t calc = peek64(core + 8), data = peek64(core + 0x10);
    for (int tries = 0; tries < 2; tries++) {
        uint16_t w[164], level = 0;
        uint8_t flag;
        if (!peek(data, w, sizeof w) || !peek(core + 0x18, &flag, 1)) return false;
        uint32_t ec = w[0] | (uint32_t)w[1] << 16, x = ec, sum = 0;
        bool crypted = (flag != 0) ^ tries;  // (being changed as it was read: the other way)
        for (int i = 4; i < 164; i++) {
            x = x * 0x41c64e6d + 0x6073;
            if (crypted) w[i] ^= x >> 16;
            sum += w[i];
        }
        uint16_t species = w[4 + 40 * block_a[ec >> 13 & 31]];
        if ((uint16_t)sum != w[3] || !species || species >= H.names || !names[species][0]) continue;
        if (peek(calc, &level, 2) && crypted) level ^= (ec * 0x41c64e6d + 0x6073) >> 16;
        level &= 0xff;
        memcpy(out->name, names[species], sizeof out->name);
        out->level = level <= 100 ? level : 0;
        return true;
    }
    return false;
}

// a party: its Pokémon's parameters from +0x30, their number at +0x90 (seen in game, 2026-12-22)
static void party_read(uint64_t party, TowerMon out[6]) {
    uint8_t n = 0;
    if (!peek(party + 0x90, &n, 1) || n > 6) return;
    for (int i = 0, k = 0; i < n; i++) {
        uint64_t mon = peek64(party + 0x30 + 8ull * i), core = mon ? peek64(mon + 0x70) : 0;
        if (core && mon_read(core, &out[k])) k++;
    }
}

// the native object of the C function's first argument: a full userdata holding a pointer to {u8 kind, pointer}
static uint64_t held(uint64_t ci) {
    uint64_t arg = rd64(ci) + 16;
    if ((*(const uint8_t *)(uintptr_t)(arg + 8) & 0x7f) != 0x47) return 0;
    uint64_t u = rd64(arg);
    uint16_t nuv = *(const uint16_t *)(uintptr_t)(u + 10);
    uint64_t holder = peek64(u + (nuv ? 40 + 16ull * nuv : 32));
    return holder ? peek64(holder + 8) : 0;
}

static void result(int64_t r, uint64_t ci) {
    if (r == 1) {
        wins++, st.tier[tier].wins++;
        if (++st.mode[mode].streak > st.mode[mode].best) st.mode[mode].best = st.mode[mode].streak;
        if (wins % ROUNDS == 0) st.tournaments++;
    } else {
        time_t t = time(NULL);
        struct tm *tm = localtime(&t);
        if (!tm || !strftime(st.when, sizeof st.when, "%Y-%m-%d %H:%M", tm)) strcpy(st.when, "?");
        st.lost_tier = tier, st.lost_streak = st.mode[mode].streak;
        memset(st.theirs, 0, sizeof st.theirs);
        for (int k = 0; k < 6; k++) {
            if (short_teams && k) break;
            snprintf(st.theirs[k].name, sizeof st.theirs[k].name, "%s", team[k] < H.names ? names[team[k]] : "?");
            st.theirs[k].level = 100;
        }
        memset(st.yours, 0, sizeof st.yours);
        uint64_t res = held(ci);  // (the battle's parties from +0x58, the player's first: 0x7002d362c4)
        if (res) party_read(peek64(res + 0x58), st.yours);
        st.tier[tier].losses++, st.mode[mode].streak = 0;
    }
    LOG("[tower] battle %s (%lld): %s, streak %d, best %d\n", r == 1 ? "won" : "not won", (long long)r, TIER[tier],
        st.mode[mode].streak, st.mode[mode].best);
    stats_save();
    if (test_mode || (r == 1 && wins < ROUNDS)) { draw(); return; }
    running = false;
    originals(false);
    LOG("[tower] the tournament is over: the game's own teams are back\n");
}

// The battle's step that asks: 0 shows BTL_STRID_STD_IrekaeConfirm (message 504), 1..3 wait for the answer and the Pokémon
// chosen, 4 is "no" (also the game's own way out of 0 when nothing is about to be sent out). The answer to 0 is false:
// not done yet.
static void ask_switch(Cpu *c) {
    pthread_mutex_lock(&lock);
    bool skip = running;
    pthread_mutex_unlock(&lock);
    skip = skip || rt_sv_nuzlocke_rule(NUZ_SET);
    if (skip && LD32(c->x[1]) == 0) { ST32(c->x[1], 4); c->x[0] = 0; return; }
    dispatch_lookup(ASK_FN)(c);
}
static void ask_hook(void) {
    static bool done;
    static const uint32_t want[4] = {0xf9407e97, 0xb94002e8, 0x34000848, 0x52803f08};  // ldr x23, ldr w8, cbz w8, mov #504
    uint32_t w[4];
    if (done || !peek(ASK_WORDS_AT, w, sizeof w)) return;
    if (memcmp(w, want, sizeof w)) { LOG("[tower] not the known battle code: the switch question stays\n"), done = true; return; }
    done = true;
    hle_override(ASK_FN, ask_switch, "sv_tower_ask_switch");
}
void sv_battle_rules_hook(void) {  // for the Nuzlocke mode, which needs no tournament
    pthread_mutex_lock(&lock);
    ask_hook();
    pthread_mutex_unlock(&lock);
}

// runtime/services/fs.c: the game read (part of) the trainer table to addr
void sv_tower_table_read(uint64_t addr, uint64_t off, uint64_t size) {
    pthread_mutex_lock(&lock);
    free(sets), free(trainers), free(original), free(names);
    sets = NULL, trainers = NULL, original = NULL, names = NULL, table = NULL, running = false, state = TOWER_OFF;
    const char *e = getenv("LARECOMP_TOWER_TEST");  // (every trainer in tower.bin, every battle: no tournament needed)
    test_mode = e && *e == '1';
    e = getenv("LARECOMP_TOWER_SHORT");  // (testing: opponents with one Pokémon; the record is kept as usual)
    short_teams = e && *e == '1';
    if (!off && (g_settings.battle_tower || test_mode) && load()) {
        state = TOWER_OTHER_MOD;
        table = (uint8_t *)(uintptr_t)addr;
        if (size < H.total || !same_table()) {
            LOG("[tower] not the Battle Tower's trainer table (a mod has its own?): off\n");
            table = NULL;
        } else {
            state = TOWER_READY;
            rng = ((uint64_t)time(NULL) << 20) ^ addr ^ 0x9e3779b97f4a7c15ull;
            stats_load();
            originals(true);
            ask_hook();
            LOG("[tower] ready: %u + %u + %u + %u sets, %u trainers%s\n", H.tier[0], H.tier[1], H.tier[2], H.tier[3], H.trainers,
                test_mode ? " (test mode)" : short_teams ? " (teams of one: testing)" : "");
            if (test_mode) begin();
        }
    }
    pthread_mutex_unlock(&lock);
}

// runtime/services/fs.c: the folder to layer over the game's files, or NULL (the option is off, or nothing made yet)
// The game has just read [off, off + size) of a text file (path: message/dat/<language>/...) to addr: the battle lines'
// (script/) for each line said and freed again, so only what was just read is changed; common/trmsg.dat once, when the game
// starts, and kept: remembered here, and written with each team (kept_write).
void sv_tower_talk_read(uint64_t addr, const char *path, uint64_t off, uint64_t size) {
    const size_t n = strlen(path);
    if (off || size > 1 << 22 || n < 17 || strncmp(path, "message/dat/", 12) || strcmp(path + n - 4, ".dat")) return;
    pthread_mutex_lock(&lock);
    if (n > 17 && !strcmp(path + n - 17, "/common/trmsg.dat")) {
        const char *e = getenv("LARECOMP_TOWER_TEST");
        free(kept.was), free(kept.now);
        memset(&kept, 0, sizeof kept);
        if ((g_settings.battle_tower || (e && *e == '1')) && strlen(path) < sizeof kept.path && (kept.was = malloc(size)) &&
            (kept.now = malloc(size))) {
            memcpy(kept.was, (const void *)(uintptr_t)addr, size), memcpy(kept.now, kept.was, size);
            kept.at = (uint8_t *)(uintptr_t)addr, kept.size = (uint32_t)size, strcpy(kept.path, path);
            if (table && running) kept_write(true);
        }
    } else if (table && running) talk_write((uint8_t *)(uintptr_t)addr, path, size);
    pthread_mutex_unlock(&lock);
}

const char *sv_tower_layer(void) {
    extern const char *fs_game_slot(void);
    static char p[128];
    const char *e = getenv("LARECOMP_TOWER_TEST");
    if (!g_settings.battle_tower && !(e && *e == '1')) return NULL;
    snprintf(p, sizeof p, TOWER_DIR "/%s/.made", fs_game_slot());
    int v = 0;
    FILE *f = fopen(p, "r");
    if (f && fscanf(f, "%d", &v) != 1) v = 0;
    if (f) fclose(f);
    state = v == TOWER_VERSION ? TOWER_WAITING : TOWER_NOT_MADE;
    if (v != TOWER_VERSION) {
        LOG("[tower] not made yet (" TOWER_DIR "/%s.log): the game's own tournament\n", fs_game_slot());
        return NULL;
    }
    snprintf(p, sizeof p, TOWER_DIR "/%s/romfs", fs_game_slot());
    return p;
}

// the Lua function that called the C function of CallInfo ci is the one at this line, of this size
static bool called_from(uint64_t ci, uint32_t ld, uint32_t sizecode) {
    uint64_t prev = rd64(ci + 0x10);
    if (!prev || (*(const uint16_t *)(uintptr_t)(prev + 0x3e) & 2)) return false;
    uint64_t p = rd64(rd64(rd64(prev)) + 0x18);
    return *(const uint32_t *)(uintptr_t)(p + 0x2c) == ld && *(const uint32_t *)(uintptr_t)(p + 0x18) == sizecode;
}

// The command menu's object (the calling Lua function's first register) has worked out whether this battle has the bag
// (an online one, line 108719 pc 159) and is about to make its buttons: say it hasn't. What a button does follows the
// same field. A Lua 5.4 table: a true or false already there is changed in place (no key made, nothing to collect).
static void no_bag(uint64_t ci) {
    uint64_t self = rd64(rd64(ci + 0x10)) + 16;
    if ((*(const uint8_t *)(uintptr_t)(self + 8) & 0x7f) != 0x45) return;
    uint64_t t = rd64(self), at = 0;
    if (LD32(t + 12) >= MENU_NO_BAG) at = rd64(t + 16) + 16 * (MENU_NO_BAG - 1);  // (the array part)
    for (uint64_t n = rd64(t + 24), end = n + (24ull << *(const uint8_t *)(uintptr_t)(t + 11)); !at && n < end; n += 24)
        if (*(const uint8_t *)(uintptr_t)(n + 9) == 3 && rd64(n + 16) == MENU_NO_BAG) at = n;
    if (!at) return;
    uint8_t *type = (uint8_t *)(uintptr_t)(at + 8);
    if (*type == 1) *type = 0x11;  // (false -> true)
}

// after a C function f of the scripts returned n results (rt_sv_move_arrival's arguments)
void sv_tower_call(uint64_t L, uint64_t f, uint64_t ci, uint64_t n) {
    if (f != RANDOM_FN && f != RESULT_FN && f != NULL_FN) return;
    bool strict = f == NULL_FN && rt_sv_nuzlocke_rule(NUZ_BAG);
    if (!table && !strict) return;
    if (f == NULL_FN && !called_from(ci, MENU_LD, MENU_SIZECODE)) return;  // (called all the time: no lock)
    pthread_mutex_lock(&lock);
    if (f == NULL_FN) { if ((table && running) || strict) no_bag(ci); }
    else if (table && f == RANDOM_FN) {
        if (!running && called_from(ci, PICK_LD, PICK_SIZECODE)) begin();  // (its four picks: the first)
    } else if (table && running && (uint32_t)n == 1 && called_from(ci, RESULT_LD, RESULT_SIZECODE)) {
        uint64_t res = rd64(L + 0x10) - 16;
        if (*(const uint8_t *)(uintptr_t)(res + 8) == 3) result((int64_t)rd64(res), ci);  // (an integer)
    }
    pthread_mutex_unlock(&lock);
}
