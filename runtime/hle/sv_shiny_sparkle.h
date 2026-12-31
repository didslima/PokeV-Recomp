// The sparkle over a wild shiny Pokémon (sv_shiny_sparkle.c): its files, for the start screen and fs.c too
#pragma once
#include <stdbool.h>
#define SV_SPARKLE_DIR "cache/shiny_sparkle"  // tools/za/sv_shiny_sparkle.py (both games have the same templates)
#ifdef __cplusplus
extern "C" {
#endif
bool sv_sparkle_made(void);          // both templates are there, whole
const char *sv_sparkle_layer(void);  // the folder to lay over the game's files, or NULL: nothing made
#ifdef __cplusplus
}
#endif
