// Pure C++17 diagnostics summary & log tail model (for Updates & Diagnostics view and bug-report copy).
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace launcher {

struct DiagnosticsSummary {
    std::string app_version;
    std::string os_name;
    std::string cpu_info;
    std::string gpu_name;
    std::string graphics_backend;   // "Vulkan 1.3" or "Metal"
    std::string active_game;        // "Pokémon Violet 4.0.0" or "Pokémon Scarlet 4.0.0"
    std::string gamelib_id;
    std::string data_root;          // omitted from clipboard report if redact_paths == true
    int active_mods_count = 0;
    bool has_dlc = false;
    bool recovery_blocked = false;
};

// Formats a clean Markdown/plain-text system summary suitable for pasting into a GitHub issue.
// When `redact_paths` is true, personal filesystem paths (like data_root) are omitted.
std::string diagnostics_format_report(const DiagnosticsSummary &s, bool redact_paths = true);

// Extracts the last `max_lines` lines from raw log text, preserving line order.
std::vector<std::string> diagnostics_tail_lines(const std::string &log_text, size_t max_lines = 120);

// Reads up to the last `max_bytes` of `log_path` and returns up to `max_lines` trailing lines.
std::vector<std::string> diagnostics_read_log_tail(const std::string &log_path,
                                                   size_t max_lines = 120,
                                                   size_t max_bytes = 65536);

// Finds the most relevant log file for bug reports and the Diagnostics viewer:
// 1. <data_root>/logs/play.log when it already contains a game session ("[session] game started" or "(DT_INIT ").
// 2. Otherwise the newest non-empty play-*.log in <data_root>/logs/sessions/ (ignoring launcher-only start-*.log).
// 3. Otherwise falls back to <data_root>/logs/play.log, logs/latest.log, lasrecomp.log, or logs/play.log.
// Returns an empty string when no non-empty log file exists.
std::string diagnostics_find_latest_game_log(const std::string &data_root);

}  // namespace launcher
