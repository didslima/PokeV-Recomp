// Pure C++17 parser for Scarlet/Violet Nuzlocke run records (<save_root>/save_0/nuzlocke.txt), used by Tools > Nuzlocke
// to show a run without touching runtime state. The one thing it writes: which rules are turned off (nuzlocke_set_rule).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace launcher {

enum class NuzlockeState {
    None = 0,     // No nuzlocke.txt present
    Active,       // Run in progress
    GameOver,     // Whole party fainted ("over")
    GivenUp,      // Player ended run ("given up")
};

struct NuzlockeDeadMon {
    std::string ec_hex;
    int level = 0;
    std::string name;
};

struct NuzlockeEvent {
    std::string time_str;
    std::string kind;
    std::string text;
};

struct NuzlockeSummary {
    NuzlockeState state = NuzlockeState::None;
    int format_version = 0;       // 1 (legacy) or 2 (with FNV-1a check line)
    bool checksum_present = false;
    bool checksum_valid = false;
    bool started = false;
    unsigned rules_off = 0;       // bit per NuzlockeRule (runtime/hle/sv_nuzlocke.h)
    std::vector<NuzlockeDeadMon> dead;
    std::vector<std::string> areas;
    std::vector<std::string> families;
    std::vector<NuzlockeEvent> recent_events;
};

// Parses raw text of nuzlocke.txt (read-only).
NuzlockeSummary nuzlocke_parse_text(const std::string &content);

// Reads and parses <path> if present; returns state == None if file does not exist.
NuzlockeSummary nuzlocke_read_file(const std::string &path);

// Turns a rule of the record's run on or off, keeping every other line. Only a whole version 2 record (its check line
// holds) is written: a damaged one is left for the game to read. False: nothing was written.
bool nuzlocke_set_rule(const std::string &path, int rule, bool on);

}  // namespace launcher
