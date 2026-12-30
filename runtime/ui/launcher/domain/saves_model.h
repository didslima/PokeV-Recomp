// Pure C++17 domain model for Saves & Backups metadata, formatting, sorting, and collision-safe naming.
#pragma once

#include "game_slot.h"
#include "party_reader.h"

#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace launcher {

struct BackupEntry {
    std::string name;      // e.g. "backup-20261223-210412"
    std::string path;      // relative or absolute directory path
    std::time_t mtime = 0;
    uint64_t bytes = 0;
    std::vector<PartyMon> party = {};
    AdventureInfo adventure = {};
};

struct SaveSummary {
    GameSlot slot = GameSlot::Violet;
    std::string save_root;   // e.g. "save" or "save/scarlet"
    std::string slot0_path;  // e.g. "save/save_0"
    bool exists = false;
    bool has_main = false;
    bool has_nuzlocke = false;
    std::time_t mtime = 0;
    uint64_t bytes = 0;
    AdventureInfo adventure = {};
    std::vector<BackupEntry> backups = {};
};

// Sorts backups newest-first (by mtime desc, then name desc as deterministic tiebreaker).
void saves_sort_backups(std::vector<BackupEntry> &backups);

// Builds a unique timestamped backup directory name under `save_root` ("backup-YYYYMMDD-HHMMSS[-N]").
// `exists_fn` returns true if a candidate path already exists.
std::string saves_next_backup_path(const std::string &save_root, std::time_t now,
                                   const std::function<bool(const std::string &)> &exists_fn);

// Formats a byte count cleanly ("128 B", "14.2 KB", "9.92 GB") using '.' or ',' decimal separator.
std::string format_bytes(uint64_t bytes, bool comma_decimal = false);

// Formats a timestamp ("2026-12-23 21:04" or "23/12/2026 21:04" when day_first is true).
std::string format_timestamp(std::time_t t, bool day_first = false);

}  // namespace launcher
