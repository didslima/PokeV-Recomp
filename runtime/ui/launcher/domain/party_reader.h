// Pure C++17 read-only Gen 9 (Pokémon Scarlet / Violet) party reader & sprite model resolver.
// Decrypts SCBlock 0x3AA1A9AD (6 x 0x158 PK9 slots) without modifying any save file.
// Zero ImGui/SDL dependencies: directly unit-testable headless.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace launcher {

struct PartyMon {
    int species = 0;  // National Dex species number (1..1025)
    int form = 0;
    int level = 0;
    bool egg = false;
    bool shiny = false;
    std::string name;
};

struct AdventureInfo {
    bool valid = false;
    std::string trainer_name;
    bool has_playtime = false;
    int play_hours = 0;
    int play_minutes = 0;
    bool has_pokedex = false;
    int dex_seen = 0;
    int dex_caught = 0;
    bool has_badges = false;
    int gym_badges = 0;    // Victory Road (0..8)
    int titan_badges = 0;  // Path of Legends (0..5)
    int star_badges = 0;   // Starfall Street (0..5)
    int total_badges() const { return gym_badges + titan_badges + star_badges; }
};

struct PartySpeciesEntry {
    int species = 0;  // National Dex
    int form = 0;
    int model = 0;
    int mform = 0;
    int region = 0;
};

// Maps Scarlet/Violet internal Gen 9 species IDs (917..1025) to National Dex numbers.
int party_national(int internal_species);

// Fallback National Dex -> game model number table when species_map.txt lacks an entry.
int party_model(int national_species);

// Extracts decrypted SCBlock 0x3AA1A9AD (party) from raw save bytes (mutates `save_bytes` in place for XOR).
bool party_extract_block(std::vector<uint8_t> &save_bytes, std::vector<uint8_t> &out_block);

// Decrypts and unshuffles one 0x158-byte Gen 9 PK9 party slot in place.
void party_decrypt_slot(uint8_t slot_data[0x158]);

// Parses party Pokémon from a raw save buffer (non-destructive copy or in-place).
std::vector<PartyMon> party_parse_buffer(std::vector<uint8_t> save_bytes);

// Reads and parses up to 6 party Pokémon from `<save_0>/main` (read-only). Returns false if file unreadable.
bool party_read_save_file(const std::string &main_path, std::vector<PartyMon> &out_party);

// Single-pass parser for both party Pokémon and adventure summary (playtime, Pokédex seen/caught, badges).
void save_parse_party_and_info(std::vector<uint8_t> save_bytes, std::vector<PartyMon> &out_party,
                               AdventureInfo &out_info);

// Reads `<save_0>/main` once and parses both party and adventure summary. Returns false if file unreadable.
bool save_read_party_and_info(const std::string &main_path, std::vector<PartyMon> &out_party,
                              AdventureInfo &out_info);

// Loads `cache/party_icons/species_map.txt` (or custom path) into `entries`.
bool party_load_species_map(const std::string &map_path, std::vector<PartySpeciesEntry> &entries);

// Resolves (species, form) -> (model, mform, region) using `entries` first, then `party_model()` fallback.
bool party_resolve_icon_model(const std::vector<PartySpeciesEntry> &entries, int species, int form,
                              int *out_model, int *out_form, int *out_region);

// Builds ordered candidate icon filenames (`pm%04d_%02d_%02d_00_%d.png`) for a Pokémon.
std::vector<std::string> party_icon_candidates(const std::vector<PartySpeciesEntry> &entries,
                                               int species, int form, bool shiny);

}  // namespace launcher
