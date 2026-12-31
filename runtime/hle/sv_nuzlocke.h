#pragma once
// The Nuzlocke mode (Pokémon Scarlet / Violet; runtime/hle/sv_nuzlocke.c): what the rest of the runtime asks it.
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

bool rt_sv_nuzlocke_active(void);  // a run is on in this save (any thread, no lock)
bool rt_sv_nuzlocke_strict(void);  // ... and its rules apply already (the first Poké Ball; no room with others open)
bool rt_sv_exp_share_enabled(void);  // false in Nuzlocke; otherwise LARECOMP_SV_EXP_SHARE or g_settings.exp_share


// The rules of a run that may be turned off (F1 > Nuzlocke), for that save: all but permanent death and
// no Link Play (locked for the first release: no rule applies in a room, the death one included). Kept in its record.
typedef enum { NUZ_AREAS, NUZ_DUPES, NUZ_CAP, NUZ_SET, NUZ_BAG, NUZ_EXP, NUZ_RULES } NuzlockeRule;
#define NUZLOCKE_RULE_NAMES {"areas", "dupes", "cap", "set", "bag", "expshare"}  // the record's "off <name>"
bool rt_sv_nuzlocke_rule_on(int rule);               // chosen (any thread, no lock)
bool rt_sv_nuzlocke_rule(int rule);                  // ... and it applies now (rt_sv_nuzlocke_strict)
void rt_sv_nuzlocke_set_rule(int rule, bool on);     // only while a run is on

typedef struct {
    bool on, started, over, given_up, tower;
    int party, alive, dead, areas, families;  // party, alive: of the party, without eggs
    int cap;                        // 0: none
    const char *boss;               // whose level it is, NULL: nobody's
    int events;
} NuzlockeStatus;
void rt_sv_nuzlocke_status(NuzlockeStatus *st);
typedef struct { long long when; char kind[8], text[80]; } NuzlockeEvent;  // kind: dead, caught, shiny, over, quit
bool rt_sv_nuzlocke_event(int i, NuzlockeEvent *out);                     // the i-th latest

// the game over screen
bool rt_sv_nuzlocke_screen(void);
int rt_sv_nuzlocke_dead(int i, char *name, size_t n, int *level);
void rt_sv_nuzlocke_give_up(void);

// runtime/ui/menu.mm: lines on the screen
void menu_nuzlocke_died(const char *name, int level);
void menu_nuzlocke_started(void);
void menu_nuzlocke_area(int what);  // a battle where Poké Balls work: 0 may be caught, 1 the area is used up, 2 shiny, 3 family caught before
void menu_nuzlocke_alone(void);     // local play refused
void menu_nuzlocke_cap(int level);  // > 0: a new cap, < 0: a Pokémon has reached it

#ifdef __cplusplus
}
#endif
