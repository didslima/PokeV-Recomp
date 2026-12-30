// The other game's legendary in Area Zero (sv_opposite_legendary.c): the scene file it needs, for the start screen too
#pragma once

#define SV_OPPOSITE_DIR "cache/opposite_legendary"  // /<scarlet, violet>/: tools/za/sv_opposite_legendary.py

#ifdef __cplusplus
extern "C" {
#endif
typedef enum { SV_OPPOSITE_NOT_MADE, SV_OPPOSITE_DAMAGED, SV_OPPOSITE_MADE } SvOppositeScene;
SvOppositeScene sv_opposite_scene_made(const char *slot);
#ifdef __cplusplus
}
#endif
