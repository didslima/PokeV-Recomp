// Unified encounters (Pokémon Scarlet / Violet): wild Pokémon the other game keeps for itself, unlocked in this one.
// sv_encounters.c is the mechanism and knows no species; sv_encounters_list.c is what it unlocks, in groups that are
// switched on their own, and has no logic.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// The two games, by the number of their version byte in a row (sv_encounters.c ENC_FLAGS)
enum { ENC_SCARLET, ENC_VIOLET };
// The game's three encounter tables, one per region (sv_encounters.c TABLES)
enum { ENC_PALDEA, ENC_KITAKAMI, ENC_BLUEBERRY, ENC_TABLES };
// What a row's Pokémon spawns on (EncRow.on, a bit each) and when (EncRow.when)
enum { ENC_LAND = 1, ENC_ON_WATER = 2, ENC_UNDERWATER = 4, ENC_AIR = 8, ENC_HIGH_AIR = 16 };
enum { ENC_MORNING = 1, ENC_NOON = 2, ENC_EVENING = 4, ENC_NIGHT = 8, ENC_ANY_TIME = 15 };
enum { ENC_GRASS = 1, ENC_FOREST, ENC_TOWN, ENC_DESERT, ENC_MOUNTAIN, ENC_SNOW, ENC_SWAMP, ENC_LAKE, ENC_RIVER, ENC_OCEAN,
       ENC_UNDERGROUND, ENC_ROCKY, ENC_CAVE, ENC_BEACH, ENC_FLOWER, ENC_BAMBOO, ENC_WASTELAND, ENC_VOLCANO, ENC_MINE,
       ENC_OLIVE, ENC_RUINS };  // (the game's own numbers)

// One row of a table, as the game ships it: what it is recognised by. None of it is ever written; a row that differs from
// it in any field is not the row. (Its place in the table is not part of it: that is only a number of the file's order.)
typedef struct {
    uint8_t table;          // ENC_PALDEA...
    uint8_t species_rows;   // how many rows its table has of the species, all forms (one more or less: a mod's table)
    uint16_t species;       // the game's own number: the National Dex's up to 916, not after (978 is Great Tusk)
    uint8_t form;
    uint16_t level_min, level_max, lot;
    struct { uint16_t biome, weight; } biomes[4];
    uint8_t on, when;
    uint8_t areas[8];       // area numbers, 0 ends them; none: anywhere
    const char *places[5];  // named places, in the row's order, NULL ends them; none: anywhere (most DLC rows have some)
    const char *flag;       // the save's flag the game wants set before it spawns the row (its own check, after the version's);
                            // NULL: none. A row that lost its flag is not the row: nothing here comes earlier than the story lets it
} EncRow;

// Rows switched together: all of them or none (one that can't be found keeps the whole group off, and only it). What the
// player switches is a variable, and several groups may share one: one group per region and game, so that a mod's table of
// one region doesn't keep the others off.
typedef struct {
    const char *name;       // (the log)
    const char *env;        // the variable that turns it on: exactly "1"
    int game;               // the game it is for, ENC_SCARLET / ENC_VIOLET: its rows are the other one's alone
    const EncRow *rows;
    int n;
} EncGroup;

extern const EncGroup g_enc_groups[];  // at most 32
extern const int g_enc_ngroups;

// For sv_spawn_random.c. A table's rows (their addresses), where the table is and which version byte is this game's; -1:
// the game hasn't read it yet, -2: not a table of 4.0.0 (or not the game).
int sv_enc_table_rows(int t, uint64_t *rows, int max, uint64_t *table, int *own);
bool sv_enc_table_at(int t, uint64_t *table);  // false: not there now
bool sv_enc_settled(void);                     // every group wanted is on, or has failed for good
