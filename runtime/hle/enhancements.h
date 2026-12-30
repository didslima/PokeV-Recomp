// Which gameplay enhancements this game runs with. The start screen's Enhancements page chooses them (a profile, kept in
// gameplay_profiles.ini: runtime/ui/launcher/domain/enhancements.cpp); each has the environment variable it had before the
// page, and that one goes first where it is set, for tests and to leave one out: exactly "1" is on, anything else off.
#pragma once
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif
bool rt_enhancement_on(const char *env);
// Before the game's threads run (main.c boot): what the profile says; nothing said since the last clear is off
void rt_enhancements_clear(void);
void rt_enhancement_choose(const char *env);
void rt_enhancements_load(const char *slot);  // the profile's, for "scarlet" or "violet" (enhancements.cpp)
#ifdef __cplusplus
}
#endif
