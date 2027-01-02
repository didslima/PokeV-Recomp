// How far away wild Pokémon appear (sv_spawn_distance.c), for the start screen and the F1 menu too
#pragma once
#include <stdbool.h>

#define SV_SPAWN_DIR "cache/spawn_distance"  // tools/za/sv_spawn_distance.py (both games have the same table)

#ifdef __cplusplus
extern "C" {
#endif
bool sv_spawn_made(void);  // both levels' tables are there, as made
#ifdef __cplusplus
}
#endif
