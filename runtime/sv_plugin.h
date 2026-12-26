// A mod's own code (mods/<name>/exefs/subsdk9): Pokémon Compass's (runtime/sv_plugin.c, docs/COMPASS.md). Only the builds
// listed there: a plugin hooks fixed addresses of the game, and the game code has to be generated with those sites open
// (tools/sv_patches.py SV_PLUGIN_ENTRY / SV_PLUGIN_INLINE).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SV_PLUGIN_FILE "exefs/subsdk9"  // (inside the mod's folder)

// This plugin file is one PokeV-Recomp runs
bool sv_plugin_known(const char *nso);
// The mod whose plugin runs in `slot` ("violet" / "scarlet"): the first enabled one, in the Mods page's order, with a known
// plugin. false: none. (the data root is the current folder, as everywhere)
bool sv_plugin_mod(const char *slot, char *name, size_t size);
// Its compiled library (cache/plugins/..., runtime/gamebuild.c gamebuild_plugin) and the id that library must have
bool sv_plugin_lib(const char *nso, char *path, size_t path_size, char *id, size_t id_size);
// Nothing left to build before the game starts in `slot`
bool sv_plugin_ready(const char *slot);

// ---- the running game (main.c boot, loader.c, dispatch.c, services/fs.c)
void sv_plugin_boot(const char *slot);    // before loader_load
const char *sv_plugin_nso(void);          // the plugin module's file, NULL: none this time
const void *sv_plugin_module(void);       // its functions (const GameLibModule *), NULL: none
void sv_plugin_loaded(uint64_t base, uint64_t main_size);  // its image is in guest memory
// A mod with a known plugin that isn't the one running: its files must not be served either
bool sv_plugin_blocks(const char *mod);

#ifdef __cplusplus
}
#endif
