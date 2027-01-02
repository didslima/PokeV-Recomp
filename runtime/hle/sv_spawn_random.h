// The randomizer of the wild Pokémon (sv_spawn_random.c).
#pragma once
#include <stdint.h>

// What it reads: made from the player's own files by the start screen (tools/za/sv_spawn_random.py)
#define SV_SPAWN_RANDOM_DIR "cache/spawn_random"
#define SV_SPAWN_RANDOM_DATA SV_SPAWN_RANDOM_DIR "/data.txt"

// A copy of a row read at `at` back to the game's own species, if the randomizer changed it
void rt_sv_spawn_random_original(uint64_t at, uint8_t *row);
