// For the start screen, whose save editors change a save in place (sv_opposite_save.c says what is known of a save, and that
// it goes by the save's contents). C++: launcher::SaveRecordCarry (runtime/ui/launcher/infra/save_edit.h) calls both.
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct { unsigned games; uint32_t trainer; } SvOppositeEdit;  // what is known of the save, and whose it is; games 0: nothing
// dir: the save folder (.../save_0); the game isn't running on it (save_lock.h)
SvOppositeEdit sv_opposite_edit_before(const char *dir);
void sv_opposite_edit_after(const char *dir, SvOppositeEdit was);

#ifdef __cplusplus
}
#endif
