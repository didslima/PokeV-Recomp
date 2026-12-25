// Pokémon Scarlet / Violet 4.0.0: the Boxes' Judge from the start of the game, with numbers (settings sv_iv_judge, F1 > Cheats,
// off by default; issue #184). LARECOMP_SV_IV_JUDGE=1 / 0: on / off whatever the setting says.
//
// The Judge view of the Boxes says how good each individual value (IV) is in words, "No good" to "Best", and only once a
// Pokémon Center has given it, after the story. With the option on it is there at once, and says 0 to 31.
//
// There at once: one flag (JUDGE_FLAG), which the game keeps twice. The scripts' own table has it for the "+" button's label:
// it is made true there, and put back when the option is turned off. The save's flags have it for the button itself: those
// are left alone, or the player's save would say that a Pokémon Center gave the Judge. Instead, where "+" went past the view
// (1 the stats -> 3 the model, f_7001cd5924; 2 is the Judge), the screen is taken back to it, by the calls f_7001cd58b8 makes.
// One is left out: the view the save remembers for the next time (f_7001ccc61c) stays the 3 the game put there itself.
// "+" is a method of six states of the Boxes (PLUS_FNS), all reached through their vtables: that is where hle_override has it.
//
// Numbers: the panel's native, f_700096f134 (x28: the panel, +0x38 its layout, +0x50 the Pokémon), fills all of its texts
// each time another Pokémon is pointed at. For each stat it takes the IV (f_7000d97f14) and picks one of six messages by it.
// Right after that loop it calls a method of its layout through the vtable, whatever the Pokémon: hle_override has that
// call (JUDGE_LR tells it from the method's others), and writes the six texts again as the panel writes its other numbers:
// the number into the message's first slot, then the pane's text from a message that is only that number. So it is the
// game's own font and place, in every language, and the game code stays as it is (nothing for players to compile again).
//
// The two ends stand out: 31 is gold with a triangle up, 0 light blue with one down (mark(); a sign as well as a colour, for
// who can't tell the colours apart).
//
// A stat raised by Hyper Training keeps the game's "Hyper trained!": the number alone would hide that it counts as 31.
// The code is Scarlet's and Violet's alike; it is looked at before anything is hooked (PANEL_HASH).
#include "../hle.h"
#include "../rt.h"
#include "../settings.h"
#include <stdlib.h>
#include <string.h>

#define PANEL_AT 0x700096f134ull      // the panel's native, up to JUDGE_LR
#define PANEL_HASH 0x5697ce1024362eedull  // FNV-1a 64 of it
#define JUDGE_LR 0x7000971a88ull      // where the layout's method returns to, after the six stats
#define LAYOUT_FN 0x7002a29b40ull     // the method (vtable +0x58)
#define IV_FN 0x7000d97f14ull         // (Pokémon, stat) -> its IV
#define TRAINED_FN 0x7000c1eb6cull    // (CoreParam) -> a bit for each stat raised by Hyper Training
#define NUMBER_FN 0x70010b6a88ull     // (word set, slot, number, digits, padding, ...)
#define TEXT_FN 0x700126049cull       // (&layout handle, pane, message file, message)
#define WORD_SET 0x70046d90c0ull      // **: the word set
#define EGG_FN 0x7000bf4cfcull        // (CoreParam) -> an egg by the checks of the view's own native
#define DEFAULT_FN 0x7001095974ull    // (screen) -> the Pokémon pointed at
#define REFRESH_FN 0x70013e85a0ull    // (screen, &Pokémon, 0): the panel, filled again
#define AFTER_FN 0x700109544cull      // (screen, its +0x27c)
#define PLUS_AT 0x7001cd58b8ull       // f_7001cd58b8 and f_7001cd5924, looked at as the panel's native is
#define PLUS_END 0x7001cd59e8ull
#define PLUS_HASH 0x6cc40daa4d7916fcull
#define JUDGE_FLAG "FSYS_BOX_JUDGE"

typedef struct { uint64_t hash; const char *text; uint64_t len, keep; } GuestName;  // (a string the game passes by its FNV hash)
// the panes, by stat as the game numbers them
static const char *const PANES[6] = {"T_hp_param_01", "T_attack_param_01", "T_defense_param_01",
                                     "T_spattack_param_01", "T_spdefense_param_01", "T_speed_param_01"};

GuestName rt_sv_iv_name(const char *s) {
    GuestName n = {0xcbf29ce484222645ull, s, strlen(s), 0};  // (the game's own first value, not FNV's)
    for (const char *p = s; *p; p++) n.hash = (n.hash ^ (uint8_t)*p) * 0x100000001b3ull;
    return n;
}
static bool wanted(void) {
    static int env = -2;
    if (env == -2) { const char *e = getenv("LARECOMP_SV_IV_JUDGE"); env = e && *e ? atoi(e) != 0 : -1; }
    return env < 0 ? g_settings.sv_iv_judge : env;
}

// f(a, ...) of the game's, on a copy of the registers: the panel is in the middle of its own work
static uint32_t ask(const Cpu *c, Cpu *mine, uint64_t f, const uint64_t *args, int n) {
    memcpy(mine, c, sizeof *mine);
    mine->sp = (c->sp - 0x100) & ~15ull;
    for (int i = 0; i < n; i++) mine->x[i] = args[i];
    guest_call(mine, f);
    return (uint32_t)mine->x[0];
}
#define ASK(f, ...) ask(c, mine, f, (const uint64_t[]){__VA_ARGS__}, (int)(sizeof((const uint64_t[]){__VA_ARGS__}) / 8))
#define PTR(p) ((uint64_t)(uintptr_t)(p))

// The best and the worst: the word set's first slot (+0x60: its slots; of a slot's string +0x30 the text, UTF-16, +0x50 its room,
// +0x52 its length), where NUMBER_FN has just written the number, gets a colour around it and a sign after it. The colour is a
// code of the game's messages, which it reads in the slot's text too: 0x10, words that follow, 0xff00, colour (0: the pane's own).
static void mark(uint64_t words, uint32_t iv) {
    if (iv != 31 && iv != 0) return;
    static const uint16_t best[] = {0x10, 2, 0xff00, 5, '3', '1', ' ', 0x25b2, 0x10, 2, 0xff00, 0, 0},
                          worst[] = {0x10, 2, 0xff00, 8, '0', ' ', 0x25bc, 0x10, 2, 0xff00, 0, 0};
    const uint16_t *text = iv ? best : worst;
    uint16_t n = (uint16_t)((iv ? sizeof best : sizeof worst) / 2 - 1);
    uint64_t slots = LD64(words + 0x60), s = slots ? LD64(slots) : 0, to = s ? LD64(s + 0x30) : 0;
    // (only over the number itself, as it is expected there: else it stays as the game wrote it)
    if (!to || LD16(s + 0x50) <= n || LD16(s + 0x52) != (iv ? 2 : 1) || LD16(to) != (iv ? '3' : '0')) return;
    memcpy((void *)(uintptr_t)to, text, (n + 1u) * 2);
    ST16(s + 0x52, n);
}
static void numbers(Cpu *c, uint64_t panel) {
    uint64_t mon = LD64(panel + 0x50), words = LD64(LD64(WORD_SET));
    if (!mon || !words || !LD64(panel + 0x30)) return;
    Cpu *mine = malloc(sizeof *mine);
    if (!mine) return;
    GuestName file = rt_sv_iv_name("box"), number = rt_sv_iv_name("msg_ui_box_status");
    uint32_t trained = ASK(TRAINED_FN, LD64(mon + 0x70));
    for (int i = 0; i < 6; i++) {
        if (trained >> i & 1) continue;
        uint32_t iv = ASK(IV_FN, mon, (uint64_t)i);
        if (iv > 31) continue;  // (not an IV: the game's word stays)
        GuestName pane = rt_sv_iv_name(PANES[i]);
        ASK(NUMBER_FN, words, 0, iv, 3, 0, 1);
        mark(words, iv);
        ASK(TEXT_FN, panel + 0x30, PTR(&pane), PTR(&file), PTR(&number));
    }
    free(mine);
}
static void layout_method(Cpu *c) {
    if (c->x[30] == JUDGE_LR && wanted()) {
        uint64_t panel = LD64(c->sp + 0x18);  // (kept there by the panel's native, and panel + 0x50 below it)
        if (panel && LD64(c->sp + 0x10) == panel + 0x50 && LD64(panel + 0x38) == c->x[0]) numbers(c, panel);
    }
    dispatch_lookup(LAYOUT_FN)(c);
}

// "+": the state (+0x30: the screen; its +0x158: the panel, +0x60 of it the view). What the button did is the game's; only
// the step from the stats to the model is made to stop at the Judge.
static const uint64_t PLUS_FNS[6] = {0x7000973f50ull, 0x7000976afcull, 0x7000980e48ull, 0x7000982a90ull, 0x70009858acull, 0x7000986c58ull};
static void judge_view(Cpu *c, uint64_t screen, uint64_t panel) {
    uint64_t mon = LD64(panel + 0x50), core = mon ? LD64(mon + 0x70) : 0;
    if (!core || LD16(LD64(core + 0x10) + 4) >> 2 & 1) return;  // (an egg goes to the model with the flag too)
    Cpu *mine = malloc(sizeof *mine);
    if (!mine) return;
    if (!(ASK(EGG_FN, core) & 1)) {
        ST32(panel + 0x60, 2);
        ST32(screen + 0x278, 2);
        ask(c, mine, DEFAULT_FN, &screen, 1);
        uint64_t pointed = mine->x[0];
        ASK(REFRESH_FN, screen, PTR(&pointed), 0);
        ASK(AFTER_FN, screen, LD32(screen + 0x27c));
    }
    free(mine);
}
static void plus(Cpu *c, int i) {
    uint64_t screen = wanted() ? LD64(c->x[0] + 0x30) : 0, panel = screen ? LD64(screen + 0x158) : 0;
    bool stats = panel && LD32(panel + 0x60) == 1;
    dispatch_lookup(PLUS_FNS[i])(c);
    if (stats && LD64(screen + 0x158) == panel && LD32(panel + 0x60) == 3) judge_view(c, screen, panel);
}
#define PLUS(i) static void plus##i(Cpu *c) { plus(c, i); }
PLUS(0) PLUS(1) PLUS(2) PLUS(3) PLUS(4) PLUS(5)

static uint64_t code_hash(const Module *m, uint64_t from, uint64_t to) {
    const uint8_t *p = (const uint8_t *)(uintptr_t)(m->base + (from - 0x7000000000ull));
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint64_t i = 0; i < to - from; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}
// At boot (npc_detail.c rt_sv_anim_boot, after dispatch_init): before the method is first called, or the threads' caches have it
void rt_sv_iv_judge_boot(const Module *m) {
    static bool registered;
    if (registered || !m->base || PLUS_END - 0x7000000000ull > m->text_off + m->text_size) return;
    uint64_t panel = code_hash(m, PANEL_AT, JUDGE_LR), view = code_hash(m, PLUS_AT, PLUS_END);
    if (panel != PANEL_HASH || view != PLUS_HASH) {
        LOG("[judge] not this build's code (%016llx %016llx): the game's own Judge\n", (unsigned long long)panel, (unsigned long long)view);
        return;
    }
    registered = true;
    static const HostFn fns[6] = {plus0, plus1, plus2, plus3, plus4, plus5};
    for (int i = 0; i < 6; i++) hle_override(PLUS_FNS[i], fns[i], "sv_iv_judge_plus");
    hle_override(LAYOUT_FN, layout_method, "sv_iv_judge");
}

// ---- the flag, from the scripts' thread (framepace.c rt_sv_lua_call, every 32nd frame)
const uint8_t *rt_lua_find(uint64_t t, const char *name);  // framepace.c: t.name, its value first
static uint64_t ours;  // the flag that was made true here, 0: none
bool rt_sv_iv_judge_wants_scripts(void) { return wanted() || ours; }
void rt_sv_iv_judge_script(uint64_t globals) {
    static const char *const path[] = {"C10578806AC30DCA3", "SBA6FF574C1C9AA09", "h"};
    uint64_t t = globals;
    for (int i = 0; i < 3; i++) {
        const uint8_t *v = rt_lua_find(t, path[i]);
        if (!v || (v[8] & 0x0f) != 5) return;
        t = LD64(PTR(v));
    }
    uint8_t *flag = (uint8_t *)(uintptr_t)rt_lua_find(t, JUDGE_FLAG);
    if (!flag) return;  // (no save loaded yet)
    if (wanted()) {
        if (flag[8] != 0x01) return;  // (false; true already: the player's own, or done)
        flag[8] = 0x11;
        if (ours != PTR(flag)) LOG("[judge] the Boxes' Judge is there from the start\n");
        ours = PTR(flag);
    } else {
        if (ours == PTR(flag) && flag[8] == 0x11) flag[8] = 0x01;
        ours = 0;
    }
}
RT_ON_RESET(sv_iv_judge_reset) { ours = 0; }
