// What the unified encounters unlock (sv_encounters.h): the rows, copied from version 4.0.0's tables, and the groups that
// switch them. Data only. Adding a Pokémon is a line here: its fields are what the row is recognised by, so a wrong one
// keeps its group off (and says so in the log) instead of changing another row.
//
// Weights, levels, places and times are the game's and are only compared, never set: what is unlocked is as rare, and
// lives where, as in the game that has it.
//
// The version exclusives (LARECOMP_SV_VERSION_EXCLUSIVES): the tables have 66 rows that are one game's alone, 33 each. The
// 50 here, 25 each, and the 16 of the Paradox Pokémon, below. A row is not a species: Larvitar and Bagon have three each,
// and four species are wild in both games, each game with its own row (Volbeat and Illumise, Plusle and Minun: the rare one
// of a pair is the other game's common one). With every row on, both games have the same table.
//
// The Paradox Pokémon (LARECOMP_SV_PARADOX_PAST, LARECOMP_SV_PARADOX_FUTURE: each on its own): Area Zero's, 8 rows each, the
// Past's Scarlet's alone and the Future's Violet's. A game's own are there whatever the variables say: PAST does nothing in
// Scarlet, FUTURE nothing in Violet. Six rows of the eight wait for the end of the story (STORY_OVER), and still do: the
// scripts check a row's version, then its flag, then its place, each on its own (CheckVersion, CheckFlag, CheckLocation).
// The two others are what a player meets on the way down during the story: Flutter Mane / Iron Jugulis, and a first row of
// Scream Tail / Iron Bundle (underground only, no item held). The second one, of after the story, adds the grass and the
// Booster Energy; the first stays then, so that both count underground, as in the game that has them. Titans, the ride
// Pokémon, raids and the DLC's own Paradox Pokémon are no rows of these tables: events, not touched.
#include "sv_encounters.h"

#define COUNT(a) (int)(sizeof(a) / sizeof *(a))

// Scarlet's alone, for Violet
static const EncRow PALDEA_IN_VIOLET[] = {
    {.species = 128, .species_rows = 3, .form = 2, .level_min = 25, .level_max = 50, .lot = 10,  // Tauros, Blaze Breed
     .biomes = {{ENC_GRASS, 3}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {11, 15, 16}},
    {.species = 246, .species_rows = 3, .level_min = 16, .level_max = 28, .lot = 50,  // Larvitar
     .biomes = {{ENC_CAVE, 290}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"a_d1108"}},
    {.species = 246, .species_rows = 3, .level_min = 16, .level_max = 38, .lot = 50,  // Larvitar
     .biomes = {{ENC_CAVE, 10}, {ENC_MINE, 3}}, .on = ENC_LAND, .when = ENC_ANY_TIME},
    {.species = 246, .species_rows = 3, .level_min = 16, .level_max = 28, .lot = 50,  // Larvitar
     .biomes = {{ENC_MOUNTAIN, 50}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {7}},
    {.species = 247, .species_rows = 1, .level_min = 42, .level_max = 58, .lot = 30,  // Pupitar
     .biomes = {{ENC_CAVE, 10}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {6}},
    {.species = 425, .species_rows = 1, .level_min = 14, .level_max = 32, .lot = 60,  // Drifloon
     .biomes = {{ENC_MOUNTAIN, 30}, {ENC_TOWN, 40}}, .on = ENC_AIR, .when = ENC_EVENING | ENC_NIGHT},
    {.species = 426, .species_rows = 1, .level_min = 28, .level_max = 47, .lot = 40,  // Drifblim
     .biomes = {{ENC_MOUNTAIN, 30}, {ENC_TOWN, 20}}, .on = ENC_AIR, .when = ENC_EVENING | ENC_NIGHT},
    {.species = 434, .species_rows = 1, .level_min = 20, .level_max = 38, .lot = 60,  // Stunky
     .biomes = {{ENC_GRASS, 30}, {ENC_LAKE, 30}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {7, 11}},
    {.species = 435, .species_rows = 1, .level_min = 40, .level_max = 53, .lot = 40,  // Skuntank
     .biomes = {{ENC_FOREST, 20}, {ENC_LAKE, 30}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {18}},
    {.species = 633, .species_rows = 1, .level_min = 36, .level_max = 54, .lot = 50,  // Deino
     .biomes = {{ENC_CAVE, 30}}, .on = ENC_LAND, .when = ENC_ANY_TIME},
    {.species = 634, .species_rows = 1, .level_min = 50, .level_max = 64, .lot = 30,  // Zweilous
     .biomes = {{ENC_CAVE, 10}, {ENC_UNDERGROUND, 20}}, .on = ENC_LAND, .when = ENC_ANY_TIME},
    {.species = 690, .species_rows = 1, .level_min = 34, .level_max = 52, .lot = 60,  // Skrelp
     .biomes = {{ENC_OCEAN, 60}}, .on = ENC_UNDERWATER, .when = ENC_ANY_TIME},
    {.species = 691, .species_rows = 1, .level_min = 48, .level_max = 65, .lot = 40,  // Dragalge
     .biomes = {{ENC_OCEAN, 20}}, .on = ENC_UNDERWATER, .when = ENC_ANY_TIME},
    {.species = 765, .species_rows = 1, .level_min = 25, .level_max = 50, .lot = 10,  // Oranguru
     .biomes = {{ENC_FOREST, 15}, {ENC_BAMBOO, 15}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {13, 18, 22}},
    {.species = 874, .species_rows = 1, .level_min = 20, .level_max = 50, .lot = 10,  // Stonjourner
     .biomes = {{ENC_RUINS, 15}, {ENC_DESERT, 5}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {10}},
};
static const EncRow KITAKAMI_IN_VIOLET[] = {
    {.table = ENC_KITAKAMI, .species = 207, .species_rows = 2, .level_min = 8, .level_max = 60, .lot = 0,  // Gligar
     .biomes = {{ENC_ROCKY, 250}, {ENC_DESERT, 400}, {ENC_GRASS, 200}}, .on = ENC_LAND | ENC_AIR, .when = ENC_ANY_TIME,
     .places = {"a_su0110", "subarea_su01w1102"}},
    {.table = ENC_KITAKAMI, .species = 207, .species_rows = 2, .level_min = 27, .level_max = 34, .lot = 0,  // Gligar
     .biomes = {{ENC_ROCKY, 250}, {ENC_DESERT, 400}}, .on = ENC_LAND | ENC_AIR, .when = ENC_ANY_TIME,
     .places = {"a_su0109"}},
    {.table = ENC_KITAKAMI, .species = 313, .species_rows = 2, .level_min = 7, .level_max = 60, .lot = 0,  // Volbeat
     .biomes = {{ENC_GRASS, 50}, {ENC_SWAMP, 60}, {ENC_LAKE, 60}, {ENC_RIVER, 60}},
     .on = ENC_LAND | ENC_AIR | ENC_HIGH_AIR, .when = ENC_EVENING | ENC_NIGHT,
     .places = {"a_su0101", "a_su0102", "subarea_su01w03", "a_su0108", "subarea_su01w1102"}},
    {.table = ENC_KITAKAMI, .species = 314, .species_rows = 2, .level_min = 7, .level_max = 60, .lot = 0,  // Illumise
     .biomes = {{ENC_GRASS, 300}, {ENC_SWAMP, 400}, {ENC_LAKE, 400}, {ENC_RIVER, 400}},
     .on = ENC_LAND | ENC_AIR | ENC_HIGH_AIR, .when = ENC_EVENING | ENC_NIGHT,
     .places = {"a_su0101", "a_su0102", "subarea_su01w03", "a_su0108", "subarea_su01w1102"}},
    {.table = ENC_KITAKAMI, .species = 845, .species_rows = 2, .level_min = 7, .level_max = 60, .lot = 0,  // Cramorant
     .biomes = {{ENC_ROCKY, 50}, {ENC_GRASS, 50}, {ENC_RIVER, 300}, {ENC_LAKE, 300}},
     .on = ENC_LAND | ENC_ON_WATER | ENC_AIR | ENC_HIGH_AIR, .when = ENC_ANY_TIME,
     .places = {"subarea_su01w1101"}},
    {.table = ENC_KITAKAMI, .species = 845, .species_rows = 2, .level_min = 27, .level_max = 34, .lot = 0,  // Cramorant
     .biomes = {{ENC_ROCKY, 50}, {ENC_GRASS, 50}, {ENC_RIVER, 300}, {ENC_LAKE, 300}},
     .on = ENC_LAND | ENC_ON_WATER | ENC_AIR | ENC_HIGH_AIR, .when = ENC_ANY_TIME,
     .places = {"a_su0109"}},
};
static const EncRow BLUEBERRY_IN_VIOLET[] = {
    {.table = ENC_BLUEBERRY, .species = 37, .species_rows = 1, .form = 1, .level_min = 7, .level_max = 80, .lot = 0,  // Alolan Vulpix
     .biomes = {{ENC_SNOW, 500}, {ENC_CAVE, 300}}, .on = ENC_LAND, .when = ENC_ANY_TIME,
     .places = {"subarea_su0204_01", "a_su02d0601", "a_su02d0604"}},
    {.table = ENC_BLUEBERRY, .species = 311, .species_rows = 2, .level_min = 7, .level_max = 80, .lot = 0,  // Plusle
     .biomes = {{ENC_WASTELAND, 40}, {ENC_CAVE, 40}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"a_su02d01"}},
    {.table = ENC_BLUEBERRY, .species = 312, .species_rows = 2, .level_min = 7, .level_max = 80, .lot = 0,  // Minun
     .biomes = {{ENC_WASTELAND, 250}, {ENC_CAVE, 250}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"a_su02d01"}},
    {.table = ENC_BLUEBERRY, .species = 408, .species_rows = 1, .level_min = 7, .level_max = 80, .lot = 0,  // Cranidos
     .biomes = {{ENC_GRASS, 400}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"subarea_su0203_02"}},
};

// Violet's alone, for Scarlet
static const EncRow PALDEA_IN_SCARLET[] = {
    {.species = 128, .species_rows = 3, .form = 3, .level_min = 25, .level_max = 50, .lot = 10,  // Tauros, Aqua Breed
     .biomes = {{ENC_GRASS, 3}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {11, 15, 16}},
    {.species = 200, .species_rows = 1, .level_min = 10, .level_max = 40, .lot = 60,  // Misdreavus
     .biomes = {{ENC_LAKE, 60}, {ENC_MOUNTAIN, 15}}, .on = ENC_AIR, .when = ENC_NIGHT},
    {.species = 316, .species_rows = 1, .level_min = 12, .level_max = 17, .lot = 60,  // Gulpin
     .biomes = {{ENC_TOWN, 60}, {ENC_GRASS, 20}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {8, 15}},
    {.species = 317, .species_rows = 1, .level_min = 45, .level_max = 55, .lot = 40,  // Swalot
     .biomes = {{ENC_LAKE, 30}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {18}},
    {.species = 371, .species_rows = 3, .level_min = 16, .level_max = 28, .lot = 50,  // Bagon
     .biomes = {{ENC_CAVE, 290}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"a_d1108"}},
    {.species = 371, .species_rows = 3, .level_min = 16, .level_max = 38, .lot = 50,  // Bagon
     .biomes = {{ENC_CAVE, 10}, {ENC_MINE, 3}}, .on = ENC_LAND, .when = ENC_ANY_TIME},
    {.species = 371, .species_rows = 3, .level_min = 16, .level_max = 28, .lot = 50,  // Bagon
     .biomes = {{ENC_MOUNTAIN, 50}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {7}},
    {.species = 372, .species_rows = 1, .level_min = 42, .level_max = 58, .lot = 30,  // Shelgon
     .biomes = {{ENC_CAVE, 10}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {6}},
    {.species = 429, .species_rows = 1, .level_min = 40, .level_max = 60, .lot = 10,  // Mismagius
     .biomes = {{ENC_LAKE, 3}}, .on = ENC_AIR, .when = ENC_NIGHT},
    {.species = 692, .species_rows = 1, .level_min = 23, .level_max = 41, .lot = 60,  // Clauncher
     .biomes = {{ENC_OCEAN, 60}}, .on = ENC_UNDERWATER, .when = ENC_ANY_TIME},
    {.species = 693, .species_rows = 1, .level_min = 37, .level_max = 56, .lot = 40,  // Clawitzer
     .biomes = {{ENC_OCEAN, 20}}, .on = ENC_UNDERWATER, .when = ENC_ANY_TIME},
    {.species = 766, .species_rows = 1, .level_min = 25, .level_max = 50, .lot = 10,  // Passimian
     .biomes = {{ENC_FOREST, 15}, {ENC_BAMBOO, 15}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {13, 18, 22}},
    {.species = 875, .species_rows = 1, .level_min = 20, .level_max = 50, .lot = 10,  // Eiscue
     .biomes = {{ENC_OCEAN, 50}, {ENC_BEACH, 40}},
     .on = ENC_LAND | ENC_ON_WATER, .when = ENC_ANY_TIME, .areas = {20, 21, 27}},
    {.species = 885, .species_rows = 1, .level_min = 20, .level_max = 40, .lot = 50,  // Dreepy
     .biomes = {{ENC_LAKE, 15}, {ENC_RIVER, 5}, {ENC_SWAMP, 20}}, .on = ENC_AIR, .when = ENC_ANY_TIME},
    {.species = 886, .species_rows = 1, .level_min = 50, .level_max = 60, .lot = 30,  // Drakloak
     .biomes = {{ENC_LAKE, 25}, {ENC_RIVER, 5}, {ENC_UNDERGROUND, 20}}, .on = ENC_AIR, .when = ENC_ANY_TIME},
};
static const EncRow KITAKAMI_IN_SCARLET[] = {
    {.table = ENC_KITAKAMI, .species = 190, .species_rows = 3, .level_min = 7, .level_max = 60, .lot = 0,  // Aipom
     .biomes = {{ENC_GRASS, 300}, {ENC_BAMBOO, 100}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {3, 7}},
    {.table = ENC_KITAKAMI, .species = 190, .species_rows = 3, .level_min = 27, .level_max = 34, .lot = 0,  // Aipom
     .biomes = {{ENC_GRASS, 250}, {ENC_BAMBOO, 100}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"a_su0109"}},
    {.table = ENC_KITAKAMI, .species = 190, .species_rows = 3, .level_min = 7, .level_max = 60, .lot = 0,  // Aipom
     .biomes = {{ENC_GRASS, 300}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"subarea_su01forest"}},
    {.table = ENC_KITAKAMI, .species = 313, .species_rows = 2, .level_min = 7, .level_max = 60, .lot = 0,  // Volbeat
     .biomes = {{ENC_GRASS, 300}, {ENC_SWAMP, 400}, {ENC_LAKE, 400}, {ENC_RIVER, 400}},
     .on = ENC_LAND | ENC_AIR | ENC_HIGH_AIR, .when = ENC_EVENING | ENC_NIGHT,
     .places = {"a_su0101", "a_su0102", "subarea_su01w03", "a_su0108", "subarea_su01w1102"}},
    {.table = ENC_KITAKAMI, .species = 314, .species_rows = 2, .level_min = 7, .level_max = 60, .lot = 0,  // Illumise
     .biomes = {{ENC_GRASS, 50}, {ENC_SWAMP, 60}, {ENC_LAKE, 60}, {ENC_RIVER, 60}},
     .on = ENC_LAND | ENC_AIR | ENC_HIGH_AIR, .when = ENC_EVENING | ENC_NIGHT,
     .places = {"a_su0101", "a_su0102", "subarea_su01w03", "a_su0108", "subarea_su01w1102"}},
    {.table = ENC_KITAKAMI, .species = 877, .species_rows = 1, .level_min = 7, .level_max = 60, .lot = 0,  // Morpeko
     .biomes = {{ENC_GRASS, 300}, {ENC_FOREST, 300}, {ENC_DESERT, 200}, {ENC_ROCKY, 100}},
     .on = ENC_LAND, .when = ENC_ANY_TIME, .areas = {4, 7, 10}},
};
static const EncRow BLUEBERRY_IN_SCARLET[] = {
    {.table = ENC_BLUEBERRY, .species = 27, .species_rows = 1, .form = 1, .level_min = 7, .level_max = 80, .lot = 0,  // Alolan Sandshrew
     .biomes = {{ENC_SNOW, 500}, {ENC_CAVE, 300}}, .on = ENC_LAND, .when = ENC_ANY_TIME,
     .places = {"subarea_su0204_01", "a_su02d0601", "a_su02d0604"}},
    {.table = ENC_BLUEBERRY, .species = 311, .species_rows = 2, .level_min = 7, .level_max = 80, .lot = 0,  // Plusle
     .biomes = {{ENC_WASTELAND, 250}, {ENC_CAVE, 250}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"a_su02d01"}},
    {.table = ENC_BLUEBERRY, .species = 312, .species_rows = 2, .level_min = 7, .level_max = 80, .lot = 0,  // Minun
     .biomes = {{ENC_WASTELAND, 40}, {ENC_CAVE, 40}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"a_su02d01"}},
    {.table = ENC_BLUEBERRY, .species = 410, .species_rows = 1, .level_min = 7, .level_max = 80, .lot = 0,  // Shieldon
     .biomes = {{ENC_GRASS, 400}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .places = {"subarea_su0203_02"}},
};

// Area Zero's, for the game that has the other half
#define STORY_OVER "FSYS_SCENARIO_GAME_CLEAR"
static const EncRow PARADOX_PAST[] = {
    {.species = 978, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Great Tusk
     .biomes = {{ENC_UNDERGROUND, 10}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 979, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Brute Bonnet
     .biomes = {{ENC_GRASS, 20}, {ENC_UNDERGROUND, 10}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_2", "a_w23_field_3"}},
    {.species = 981, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Sandy Shocks
     .biomes = {{ENC_ROCKY, 15}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 982, .species_rows = 2, .level_min = 52, .level_max = 60, .lot = 50,  // Scream Tail
     .biomes = {{ENC_UNDERGROUND, 20}, {ENC_GRASS, 20}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 982, .species_rows = 2, .level_min = 52, .level_max = 60, .lot = 50,  // Scream Tail
     .biomes = {{ENC_UNDERGROUND, 20}}, .on = ENC_LAND, .when = ENC_ANY_TIME,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 983, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Flutter Mane
     .biomes = {{ENC_CAVE, 15}, {ENC_UNDERGROUND, 3}}, .on = ENC_AIR, .when = ENC_ANY_TIME,
     .places = {"a_w23_d01", "a_w23_d02", "a_w23_d03", "a_w23_d04", "a_w23_field_3"}},
    {.species = 984, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Slither Wing
     .biomes = {{ENC_GRASS, 15}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_3"}},
    {.species = 985, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Roaring Moon
     .biomes = {{ENC_CAVE, 5}, {ENC_UNDERGROUND, 1}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_3", "a_w23_d03"}},
};
static const EncRow PARADOX_FUTURE[] = {
    {.species = 986, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Treads
     .biomes = {{ENC_UNDERGROUND, 10}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 988, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Moth
     .biomes = {{ENC_GRASS, 15}}, .on = ENC_AIR, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_3"}},
    {.species = 989, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Hands
     .biomes = {{ENC_GRASS, 20}, {ENC_UNDERGROUND, 10}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 990, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Jugulis
     .biomes = {{ENC_CAVE, 15}, {ENC_UNDERGROUND, 3}}, .on = ENC_AIR, .when = ENC_ANY_TIME,
     .places = {"a_w23_d01", "a_w23_d02", "a_w23_d03", "a_w23_d04", "a_w23_field_3"}},
    {.species = 991, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Thorns
     .biomes = {{ENC_ROCKY, 15}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 992, .species_rows = 2, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Bundle
     .biomes = {{ENC_UNDERGROUND, 20}, {ENC_GRASS, 20}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 992, .species_rows = 2, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Bundle
     .biomes = {{ENC_UNDERGROUND, 20}}, .on = ENC_LAND, .when = ENC_ANY_TIME,
     .places = {"a_w23_field_1", "a_w23_field_2", "a_w23_field_3"}},
    {.species = 993, .species_rows = 1, .level_min = 52, .level_max = 60, .lot = 50,  // Iron Valiant
     .biomes = {{ENC_CAVE, 5}, {ENC_UNDERGROUND, 1}}, .on = ENC_LAND, .when = ENC_ANY_TIME, .flag = STORY_OVER,
     .places = {"a_w23_field_3", "a_w23_d03"}},
};

#define GROUP(what, game, a) {"version exclusives, " what, "LARECOMP_SV_VERSION_EXCLUSIVES", game, a, COUNT(a)}
const EncGroup g_enc_groups[] = {
    GROUP("Paldea", ENC_VIOLET, PALDEA_IN_VIOLET),
    GROUP("Kitakami", ENC_VIOLET, KITAKAMI_IN_VIOLET),
    GROUP("Blueberry", ENC_VIOLET, BLUEBERRY_IN_VIOLET),
    GROUP("Paldea", ENC_SCARLET, PALDEA_IN_SCARLET),
    GROUP("Kitakami", ENC_SCARLET, KITAKAMI_IN_SCARLET),
    GROUP("Blueberry", ENC_SCARLET, BLUEBERRY_IN_SCARLET),
    {"Past Paradox", "LARECOMP_SV_PARADOX_PAST", ENC_VIOLET, PARADOX_PAST, COUNT(PARADOX_PAST)},
    {"Future Paradox", "LARECOMP_SV_PARADOX_FUTURE", ENC_SCARLET, PARADOX_FUTURE, COUNT(PARADOX_FUTURE)},
};
const int g_enc_ngroups = COUNT(g_enc_groups);
