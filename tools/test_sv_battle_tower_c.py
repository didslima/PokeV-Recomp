"""runtime/hle/sv_battle_tower.c over a made-up trainer table and made-up Lua frames: teams change only while a tournament
runs, the game's own come back, the tiers, the streaks, the statistics and the player's team of the last loss."""
import os, shutil, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, 'za'))
import sv_battle_tower as bt
import sv_zukan_units as msg

C = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>
#include "TOWER_C"
Settings g_settings;
static bool strict;  // the Nuzlocke mode's rules apply (sv_nuzlocke.c)
bool rt_sv_nuzlocke_rule(int rule) { (void)rule; return strict; }
bool plat_self_read(uint64_t a, void *to, size_t n, size_t *got) {  // (a pipe: reading a bad address is an error, not a fault)
    static int p[2];
    if (!p[1]) assert(!pipe(p));
    ssize_t w = write(p[1], (const void *)(uintptr_t)a, n);
    if (w > 0 && read(p[0], to, (size_t)w) != w) abort();
    return w == (ssize_t)n;
}
static int asked;
static void ask_native(Cpu *c) { asked++, c->x[0] = 7; }
GuestFn dispatch_lookup(uint64_t a) { assert(a == ASK_FN); return ask_native; }
void hle_override(uint64_t a, HostFn fn, const char *n) { (void)a, (void)fn, (void)n; abort(); }  // (no game code here)
static uint32_t ask(uint32_t step) {  // the battle's question at this step -> the step after
    static Cpu c;
    c.x[1] = (uintptr_t)&step, c.x[0] = 1, asked = 0;
    ask_switch(&c);
    assert(c.x[0] == (asked ? 7 : 0));
    return step;
}
const char *fs_game_slot(void) { return "violet"; }
static uint8_t mem[1 << 21], orig[1 << 21];
static uint32_t total;
static uint64_t L[8], ci[8], prev[8], func[4], clos[8], proto[16], stack[8], cfunc[4], udata[16], holder[2], obj[16], party[24];
static uint64_t mon[6][16], core[6][4];
static uint16_t pk9[6][164], calc[6][8];

// a Pokémon as the game keeps it: blocks in the encryption constant's order, checksum, XORed or not
static void mon_make(int i, uint32_t ec, uint16_t species, uint8_t level, bool crypted) {
    static const uint8_t a[24] = {0, 0, 0, 0, 0, 0, 1, 1, 2, 3, 2, 3, 1, 1, 2, 3, 2, 3, 1, 1, 2, 3, 2, 3};
    uint16_t *w = pk9[i], sum = 0;
    memset(w, 0x5a, sizeof pk9[i]);
    w[0] = (uint16_t)ec, w[1] = ec >> 16, w[2] = 0;
    w[4 + 40 * a[(ec >> 13 & 31) % 24]] = species;
    for (int k = 4; k < 164; k++) sum += w[k];
    w[3] = sum;
    uint32_t x = ec;
    for (int k = 4; crypted && k < 164; k++) x = x * 0x41c64e6d + 0x6073, w[k] ^= x >> 16;
    calc[i][0] = (uint16_t)(level | 0x300) ^ (crypted ? (ec * 0x41c64e6d + 0x6073) >> 16 : 0);
    core[i][1] = (uintptr_t)calc[i], core[i][2] = (uintptr_t)pk9[i], core[i][3] = crypted;
    mon[i][0x70 / 8] = (uintptr_t)core[i], party[0x30 / 8 + i] = (uintptr_t)mon[i];
}
// a C function f, called by the Lua function at line ld with sizecode instructions, returned the integer r
static void call(uint64_t f, uint32_t ld, uint32_t size, int64_t r) {
    ((uint32_t *)proto)[0x2c / 4] = ld, ((uint32_t *)proto)[0x18 / 4] = size;
    clos[3] = (uintptr_t)proto, func[0] = (uintptr_t)clos, prev[0] = (uintptr_t)func;
    ci[0] = (uintptr_t)cfunc, ci[2] = (uintptr_t)prev;
    cfunc[2] = (uintptr_t)udata, ((uint8_t *)cfunc)[24] = 0x47, ((uint16_t *)udata)[5] = 1, udata[7] = (uintptr_t)holder;
    holder[1] = (uintptr_t)obj, obj[0x58 / 8] = (uintptr_t)party;
    stack[0] = (uint64_t)r, ((uint8_t *)stack)[8] = 3, L[2] = (uintptr_t)stack + 16;
    sv_tower_call((uintptr_t)L, f, (uintptr_t)ci, 1);
}
// the battle's command menu asks its first question; its field 19 is value (a Lua type byte) in the array or a node -> after
static uint8_t menu(uint32_t ld, bool array, uint8_t value) {
    static uint64_t tab[8], arr[64], nodes[24];
    memset(tab, 0, sizeof tab), memset(nodes, 0, sizeof nodes), memset(arr, 0, sizeof arr);
    tab[2] = (uintptr_t)arr, tab[3] = (uintptr_t)nodes, ((uint8_t *)tab)[11] = 3, ((uint32_t *)tab)[3] = array ? 24 : 4;
    uint8_t *v = array ? (uint8_t *)&arr[2 * 18 + 1] : (uint8_t *)&nodes[3 * 5 + 1];
    if (!array) v[1] = 3, nodes[3 * 5 + 2] = 19;
    *v = value;
    static uint64_t frame[4];
    call(NULL_FN, ld, MENU_SIZECODE, 0);  // (builds the frames)
    frame[0] = func[0], frame[2] = (uintptr_t)tab, ((uint8_t *)frame)[24] = 0x45, prev[0] = (uintptr_t)frame;
    sv_tower_call((uintptr_t)L, NULL_FN, (uintptr_t)ci, 1);
    return *v;
}
#define PICK() call(RANDOM_FN, PICK_LD, PICK_SIZECODE, 2)
#define RESULT(r) call(RESULT_FN, RESULT_LD, RESULT_SIZECODE, r)
#define SAME() (!memcmp(mem, orig, total))
#define STREAK(m) (sv_tower_stats(&s), s.mode[m].streak)
static TowerStats s;
// a text file is read (off, size as told) -> its line i now
static uint8_t msg[4096], msg0[4096];
static uint32_t msg_n;
static const char *talk(int i, const char *path, uint64_t off, uint64_t size) {  // (path "": not read, only shown)
    static char out[64];
    memcpy(msg, msg0, msg_n);
    sv_tower_talk_read((uintptr_t)msg, path, off, size);
    uint32_t pos;
    uint16_t len, key = (uint16_t)(0x7c89 + 0x2983 * i);
    memcpy(&pos, msg + 0x14 + 8 * i, 4), memcpy(&len, msg + 0x18 + 8 * i, 2);
    for (int j = 0; j < len; j++) {
        uint16_t c;
        memcpy(&c, msg + 0x10 + pos + 2 * j, 2);
        out[j] = (char)(c ^ key), key = (uint16_t)(key << 3 | key >> 13);
    }
    return out;
}
// line 1 of the text the game keeps
static uint8_t txt[4096];
#define HELD "message/dat/English/common/trmsg.dat"
static const char *txt_now(void) {
    uint8_t was[4096];
    memcpy(was, msg0, msg_n), memcpy(msg0, txt, msg_n);
    const char *t = talk(1, "", 0, 0);
    memcpy(msg0, was, msg_n);
    return t;
}
#define TALK "message/dat/English/script/btl_talk.dat"
static void boot(void) { memcpy(mem, orig, total); sv_tower_table_read((uintptr_t)mem, 0, total); }
static void restart(void) { stats_read = false; boot(); }
static void teams(int want) {  // one team, of this tier, the rules allow; everything else of the table is the game's
    static uint8_t rest[1 << 21];
    memcpy(rest, mem, total);
    int hassels = 0;
    assert(tier == want);
    for (uint32_t i = 0; i < H.trainers; i++) {
        for (int k = 0; k < 6; k++) {
            uint8_t *b = mem + trainers[i].at[k];
            int32_t gem, item, other;
            uint16_t dev;
            memcpy(&gem, b + H.gem, 4), memcpy(&item, b + H.item, 4), memcpy(&dev, b + H.dev, 2);
            assert(k < 5 || gem == (hassel(&trainers[i]) ? 17 : 5));
            hassels += k == 5 && gem == 17;
            assert(!!gem == (k == 5) && dev == team[k] && dev / 100 == want + 1);
            for (int j = 0; j < k; j++) {
                uint8_t *o = mem + trainers[i].at[j];
                memcpy(&other, o + H.item, 4);
                assert(memcmp(b + H.dev, o + H.dev, 2) && (!item || item != other));
            }
            memcpy(rest + trainers[i].at[k], orig + trainers[i].at[k], H.size);
        }
        assert(mem[trainers[i].gem] == 1);
        rest[trainers[i].gem] = orig[trainers[i].gem];
    }
    assert(!memcmp(rest, orig, total) && hassels == 2);
}
int main(void) {
    FILE *f = fopen("table", "rb");
    total = (uint32_t)fread(orig, 1, sizeof orig, f), fclose(f);
    f = fopen(TOWER_DIR "/violet/btl_talk.dat", "rb");
    msg_n = (uint32_t)fread(msg0, 1, sizeof msg0, f), fclose(f);
    memcpy(txt, msg0, msg_n), sv_tower_talk_read((uintptr_t)txt, HELD, 0, msg_n);
    assert(!kept.at);
    // the option off: no layer, no table, nothing ever changes
    assert(!sv_tower_layer());
    boot(), PICK(), RESULT(1), RESULT(0);
    assert(!table && SAME() && sv_tower_state() == TOWER_OFF && access(RECORD, F_OK));
    g_settings.battle_tower = true;
    assert(!strcmp(sv_tower_layer(), TOWER_DIR "/violet/romfs") && sv_tower_state() == TOWER_WAITING);
    sv_tower_talk_read((uintptr_t)txt, HELD, 0, msg_n);  // (read once, before the table)
    boot();
    assert(table && SAME() && sv_tower_state() == TOWER_READY && !memcmp(txt, msg0, msg_n));
    RESULT(1), RESULT(0);  // battles elsewhere: nothing
    assert(menu(MENU_LD, true, 1) == 1);  // (the bag is there)
    assert(ask(0) == 0 && asked == 1);  // (they ask whether to switch)
    call(RANDOM_FN, PICK_LD + 1, PICK_SIZECODE, 1), call(RANDOM_FN, PICK_LD, PICK_SIZECODE - 1, 1), call(1, PICK_LD, PICK_SIZECODE, 1);
    assert(SAME() && access(RECORD, F_OK));
    PICK();
    teams(0);
    assert(sv_tower_state() == TOWER_RUNNING);
    char say[64];  // what they say: the last one's name, in every line that has one
    snprintf(say, sizeof say, "Go, Mon: %d!", team[5]);
    assert(!strcmp(talk(1, TALK, 0, msg_n), say) && !strcmp(talk(0, TALK, 0, msg_n), say));
    assert(!strcmp(txt_now(), say));
    assert(!strcmp(talk(2, TALK, 0, msg_n), "Take this!") && !strcmp(talk(3, TALK, 0, msg_n), "Take this!"));
    assert(!strcmp(talk(1, "message/dat/English/script/other.dat", 0, msg_n), "Go, Ab!"));
    assert(!strcmp(talk(1, TALK, 16, msg_n), "Go, Ab!") && !strcmp(talk(1, TALK, 0, msg_n - 4), "Go, Ab!"));
    msg0[0x14 + 8 * 2 + 4] ^= 1;  // a mod's text: nothing is touched
    talk(1, TALK, 0, msg_n);
    assert(!memcmp(msg, msg0, msg_n));
    msg0[0x14 + 8 * 2 + 4] ^= 1;
    for (int a = 0; a < 2; a++) {  // no bag in the tournament
        assert(menu(MENU_LD, a, 1) == 0x11 && menu(MENU_LD, a, 0x11) == 0x11 && menu(MENU_LD, a, 0) == 0);
        assert(menu(MENU_LD + 1, a, 1) == 1);
    }
    assert(ask(0) == 4 && !asked);  // no question in the tournament; the step's other states are the game's
    for (uint32_t i = 1; i <= 5; i++) assert(ask(i) == i && asked == 1);
    static uint8_t first[1 << 21];
    memcpy(first, mem, total);
    PICK(), PICK(), PICK();  // the same tournament's other picks
    assert(!memcmp(first, mem, total));
    call(RESULT_FN, RESULT_LD + 1, RESULT_SIZECODE, 0);  // somebody else reads a result
    assert(running && STREAK(0) == 0);
    for (int i = 1; i <= 3; i++) { RESULT(1); teams(0); assert(STREAK(0) == i); snprintf(say, sizeof say, "Go, Mon: %d!", team[5]); assert(!strcmp(txt_now(), say)); }
    assert(memcmp(first, mem, total));
    RESULT(1);  // the final
    assert(SAME() && !running && STREAK(0) == 4 && s.mode[0].best == 4 && s.tournaments == 1 && s.tier[0].wins == 4);
    assert(ask(0) == 0 && asked == 1 && menu(MENU_LD, true, 1) == 1);
    strict = true;  // a Nuzlocke: no question and no bag in any battle; the teams stay the game's
    assert(ask(0) == 4 && !asked && menu(MENU_LD, true, 1) == 0x11 && menu(MENU_LD, false, 1) == 0x11 && menu(MENU_LD + 1, true, 1) == 1);
    for (uint32_t i = 1; i <= 5; i++) assert(ask(i) == i && asked == 1);  // (a switch that has to be made is still the player's)
    PICK(), assert(ask(0) == 4 && !SAME()), RESULT(0);
    assert(SAME() && !running);
    strict = false;
    sv_tower_stats_reset(), restart();
    PICK();
    for (int i = 0; i < 4; i++) RESULT(1);
    assert(!running && ask(0) == 0 && asked == 1 && menu(MENU_LD, true, 1) == 1);
    assert(!strcmp(talk(1, TALK, 0, msg_n), "Go, Ab!") && !memcmp(msg, msg0, msg_n) && !memcmp(txt, msg0, msg_n));  // (everybody else's are the game's)
    RESULT(0);  // a battle on the road, lost
    assert(SAME() && STREAK(0) == 4 && !s.when[0]);
    txt[msg_n - 1] ^= 1;  // (freed, something else there: never written again)
    static uint8_t other[4096];
    memcpy(other, txt, msg_n);
    PICK();
    assert(!memcmp(other, txt, msg_n) && !kept.at);
    restart();  // the game started again: the record is kept
    assert(SAME() && STREAK(0) == 4 && s.mode[0].best == 4 && s.tournaments == 1 && s.tier[0].wins == 4);
    for (int t = 1; t <= 4; t++) {  // the climb: OU, Ubers, AG, AG
        PICK();
        for (int i = 0; i < 4; i++) { teams(t < 3 ? t : 3); RESULT(1); }
    }
    assert(STREAK(0) == 20 && s.tier[1].wins == 4 && s.tier[2].wins == 4 && s.tier[3].wins == 8 && s.tournaments == 5 && SAME());

    // a loss, with the player's team in every state the game may have it in
    party[0x90 / 8] = 6;
    for (int i = 0; i < 6; i++) mon_make(i, 0x9e3779b9u * (i + 1) + (uint32_t)(i * 5 << 13), 401 + i, i ? 90 + i : 100, i & 1);
    static uint16_t before[6][164];
    memcpy(before, pk9, sizeof pk9);
    PICK(), RESULT(1), RESULT(3);
    assert(SAME() && !running && STREAK(0) == 0 && s.mode[0].best == 21 && s.tier[3].wins == 9 && s.tier[3].losses == 1);
    assert(s.when[0] && s.lost_streak == 21 && s.lost_tier == 3 && !memcmp(before, pk9, sizeof pk9));  // (only read)
    for (int i = 0; i < 6; i++) {
        char n[24];
        snprintf(n, sizeof n, "Mon: %d", 401 + i);
        assert(!strcmp(s.yours[i].name, n) && s.yours[i].level == (i ? 90 + i : 100));
        assert(atoi(s.theirs[i].name + 5) / 100 == 4 && s.theirs[i].level == 100);
    }
    TowerStats was = s;
    restart();
    sv_tower_stats(&s);
    assert(!memcmp(&was, &s, sizeof s));
    for (uint32_t sv = 0; sv < 32; sv++) {  // every order of the blocks, the flag telling the truth or not yet
        for (int c = 0; c < 4; c++) {
            TowerMon m = {0};
            mon_make(0, sv << 13 | 0x12340042, 407, 77, c & 1);
            if (c & 2) core[0][3] ^= 1;
            assert(mon_read((uintptr_t)core[0], &m) && !strcmp(m.name, "Mon: 407") && (c & 2 || m.level == 77));
        }
    }
    pk9[0][20] ^= 1;  // what isn't a Pokémon is left out
    party[0x30 / 8 + 1] = 0, core[2][2] = 0x123456788, party[0x90 / 8] = 4;
    PICK(), teams(0), RESULT(0);
    assert(STREAK(0) == 0 && s.tier[0].losses == 1 && !strcmp(s.yours[0].name, "Mon: 404") && !s.yours[1].name[0]);
    party[0x90 / 8] = 200;
    PICK(), RESULT(0);
    assert(STREAK(0) == 0 && !s.yours[0].name[0]);
    obj[0x58 / 8] = 0;

    // one tier: its own streak
    g_settings.battle_tower_mode = TOWER_OU;
    for (int t = 0; t < 2; t++) { PICK(); for (int i = 0; i < 4; i++) { teams(1); RESULT(1); } }
    assert(STREAK(TOWER_OU) == 8 && s.mode[0].best == 21 && s.mode[0].streak == 0);
    int shiny = 0;  // about 5% of the opponents' Pokémon, all 39 trainers the same
    for (int t = 0; t < 2000; t++) {
        PICK();
        for (int k = 0; k < 6; k++) {
            int32_t a, b;
            memcpy(&a, mem + trainers[0].at[k] + H.rare, 4), memcpy(&b, mem + trainers[H.trainers - 1].at[k] + H.rare, 4);
            assert(a == b && (a == 1 || a == 2));
            shiny += a == 2;
        }
        RESULT(0);
        assert(SAME());
    }
    assert(shiny > 450 && shiny < 750);
    g_settings.battle_tower_mode = TOWER_AG;
    PICK(), teams(3), RESULT(0);
    g_settings.battle_tower_mode = 0;
    PICK();
    teams(0);
    g_settings.battle_tower_mode = TOWER_UBERS;  // (changed during a tournament: from the next)
    RESULT(1), teams(0);
    assert(STREAK(0) == 1);
    restart();  // closed in the middle: loading brings the game's own back
    assert(SAME());
    g_settings.battle_tower = false;  // turned off while playing
    PICK();
    assert(SAME() && !running);
    g_settings.battle_tower = true;
    sv_tower_stats_reset();
    restart();
    assert(STREAK(TOWER_OU) == 0 && !s.when[0] && !s.tournaments);

    mem[trainers[3].at[2]] ^= 1;  // a mod's table
    sv_tower_table_read((uintptr_t)mem, 0, total);
    assert(!table && sv_tower_state() == TOWER_OTHER_MOD);
    PICK();
    memcpy(mem, orig, total), sv_tower_table_read((uintptr_t)mem, 0, total - 1);
    assert(!table);
    sv_tower_table_read((uintptr_t)mem, 16, total);
    assert(!table && (PICK(), SAME()));
    g_settings.battle_tower = false, g_settings.battle_tower_mode = 0;
    setenv("LARECOMP_TOWER_TEST", "1", 1);
    assert(sv_tower_layer());
    boot();
    teams(0);
    for (int i = 1; i <= 9; i++) { RESULT(1); teams(i / 4); }
    RESULT(0);
    teams(0);
    assert(running && STREAK(0) == 0);
    unsetenv("LARECOMP_TOWER_TEST");
    setenv("LARECOMP_TOWER_SHORT", "1", 1);  // (testing: one Pokémon each)
    g_settings.battle_tower = true;
    boot();
    PICK();
    for (uint32_t i = 0; i < H.trainers; i++)
        for (int k = 0; k < 6; k++) {
            uint16_t dev;
            memcpy(&dev, mem + trainers[i].at[k] + H.dev, 2);
            assert(!dev == (k > 0));
        }
    RESULT(0);
    sv_tower_stats(&s);
    assert(SAME() && s.theirs[0].name[0] && !s.theirs[1].name[0]);
    unsetenv("LARECOMP_TOWER_SHORT");
    g_settings.battle_tower = true;
    truncate(TOWER_DIR "/violet/tower.bin", 5000);
    boot();
    assert(!table && SAME() && sv_tower_state() == TOWER_NOT_MADE);
    remove(TOWER_DIR "/violet/tower.bin");
    boot();
    assert(!table && SAME());
    assert(menu(MENU_LD, true, 1) == 1 && ask(0) == 0);
    strict = true;  // the Nuzlocke mode's rules need no Battle Tower
    assert(menu(MENU_LD, true, 1) == 0x11 && ask(0) == 4 && SAME() && !running);
    strict = false;
    f = fopen(TOWER_DIR "/violet/.made", "w"), fprintf(f, "%d", TOWER_VERSION + 1), fclose(f);
    assert(!sv_tower_layer());
    puts("ok");
}
'''
cc = os.environ.get('CC') or shutil.which('clang') or shutil.which('gcc') or shutil.which('cc')
if not cc or os.name == 'nt': sys.exit('test_sv_battle_tower_c.py needs a C compiler and a POSIX system')
with tempfile.TemporaryDirectory() as d:
    mon = lambda i: {'devId': i, 'level': 12, 'item': 0}
    rows = [{'trid': t, 'changeGem': i % 2, 'money': 9, **{f'poke{k}': mon(k + i) for k in range(1, 7)}}
            for i, t in enumerate(bt.ROSTER + ['bystander'])]
    pool = lambda n: [{'devId': n + i, 'item': i % 9, 'gem': 5, 'level': 100, 'rare': 1} for i in range(20)]
    ids = bt.prepare(rows)
    table = bt.encode(rows)
    with open(f'{d}/table', 'wb') as f: f.write(table)
    os.makedirs(f'{d}/cache/battle_tower')
    enc = lambda x: [ord(c) for c in x]
    names = [''] + [f'Mon: {i}' for i in range(1, 500)]
    # (the lines' own Pokémon, Ab, is number 1: Mon: 1 in the runtime's list)
    dat, rec = bt.talk_file(msg.encode([(enc(x) + [0], 0) for x in ('Hi', 'Go, Ab!', 'Attack, Ab, with Cut!', 'Take this!')]),
                            [[], enc('Ab')] + [enc(x) for x in names[2:]], ['', 'Ab'], ['l0', 'l1', 'l2', 'l3'],
                            {'l1': 'Ab', 'l2': 'l3', 'l0': 'l1'})
    # (a name with ": " in it, as "Type: Null")
    bt.write(f'{d}/cache/battle_tower/violet', {'btl_talk.dat': dat, 'talk/English/script/btl_talk.bin': rec, 'talk/English/common/trmsg.bin': rec, 'tower.bin': bt.tower_file(table, [pool(100), pool(200), pool(300), pool(400)], ids,
                                                                          [''] + [f'Mon: {i}' for i in range(1, 500)])})
    with open(f'{d}/rt.h', 'w') as f:
        f.write('#pragma once\n#include <stdbool.h>\n#include <stdint.h>\n#include <stdio.h>\nbool plat_self_read(uint64_t a, void *to, size_t n, size_t *got);\n#define LOG(...) printf(__VA_ARGS__)\n'
                'typedef struct { uint64_t x[31]; } Cpu;\ntypedef void (*GuestFn)(Cpu *);\ntypedef GuestFn HostFn;\n'
                'GuestFn dispatch_lookup(uint64_t);\nvoid hle_override(uint64_t, HostFn, const char *);\n'
                '#define LD32(a) (*(const uint32_t *)(uintptr_t)(a))\n#define ST32(a, v) (*(uint32_t *)(uintptr_t)(a) = (v))\n')
    with open(f'{d}/settings.h', 'w') as f:
        f.write('#pragma once\ntypedef struct { bool battle_tower; int battle_tower_mode; } Settings;\nextern Settings g_settings;\n')
    for h in ('sv_battle_tower.h', 'sv_nuzlocke.h'): shutil.copy(os.path.join(HERE, '..', 'runtime', 'hle', h), d)
    with open(os.path.join(HERE, '..', 'runtime', 'hle', 'sv_battle_tower.c')) as f: src = f.read()
    assert src.count('#include "../rt.h"') == 1
    with open(f'{d}/tower.c', 'w') as f: f.write(src.replace('#include "../rt.h"', '#include "rt.h"').replace('"../settings.h"', '"settings.h"'))
    with open(f'{d}/t.c', 'w') as f: f.write(C.replace('TOWER_C', 'tower.c'))
    subprocess.run([cc, '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-result', '-fsanitize=undefined', '-fno-sanitize-recover=all',
                    '-pthread', '-o', f'{d}/t', f'{d}/t.c'] if '--san' in sys.argv else
                   [cc, '-std=gnu11', '-O1', '-g', '-Wall', '-Wno-unused-result', '-pthread', '-o', f'{d}/t', f'{d}/t.c'], check=True)
    r = subprocess.run([f'{d}/t'], cwd=d, capture_output=True, text=True)
    if r.returncode: sys.exit(r.stdout[-1500:] + r.stderr)
    print(r.stdout.splitlines()[-1])
