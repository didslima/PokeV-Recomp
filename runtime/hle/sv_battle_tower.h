#pragma once
// The Battle Tower (Pokémon Scarlet / Violet; runtime/hle/sv_battle_tower.c): what the F1 menu shows of it.
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define TOWER_DIR "cache/battle_tower"  // /<violet, scarlet>/: made by the start screen (tools/za/sv_battle_tower.py)
#define TOWER_VERSION 6                 // (the script's VERSION, in its .made)
#define TOWER_TIERS 4                   // UU, OU, Ubers, AG (Anything Goes)
enum { TOWER_CLIMB, TOWER_UU, TOWER_OU, TOWER_UBERS, TOWER_AG, TOWER_MODES };  // settings battle_tower_mode

typedef struct { char name[24]; int level; } TowerMon;  // level 0: unknown
typedef struct {
    struct { int wins, losses; } tier[TOWER_TIERS];
    struct { int streak, best; } mode[TOWER_MODES];
    int tournaments;  // won whole
    // the last battle lost ("" : none yet)
    char when[20];
    int lost_tier, lost_streak;  // (the streak it ended)
    TowerMon theirs[6], yours[6];
} TowerStats;

enum { TOWER_OFF, TOWER_NOT_MADE, TOWER_OTHER_MOD, TOWER_WAITING, TOWER_READY, TOWER_RUNNING };
int sv_tower_state(void);  // this run of the game's
void sv_battle_rules_hook(void);  // no "switch Pokémon?" question wherever rt_sv_nuzlocke_strict (called on a thread of the game's)
void sv_tower_stats(TowerStats *out);
void sv_tower_stats_reset(void);

#ifdef __cplusplus
}
#endif
