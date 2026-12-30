// Cross-platform Nintendo Switch game-font store (detect, validate, import, remove).
// Fixes Windows backslash separator & Unicode path bugs present in legacy launcher.mm:1241.
#pragma once

#include <string>
#include <vector>

namespace launcher {

struct FontStatus {
    bool has_standard = false;
    bool has_extended = false;
    bool has_cjk = false;  // all of Chinese (Simplified, its Ext, Traditional) and Korean
};

struct FontImportResult {
    int imported = 0;
    int skipped = 0;
    int failed = 0;
};

// Extracts lowercase filename from a POSIX ('/') or Windows ('\\') path (UTF-8 safe).
std::string font_basename_lower(const std::string &path);

// True if `lowercase_basename` is one of the recognized Switch font filenames.
bool font_is_recognized_name(const std::string &lowercase_basename);

// Probes `<fonts_dir>` for imported Switch text and button-icon fonts.
FontStatus font_store_status(const std::string &fonts_dir = "fonts");

// Copies recognized font files from `source_paths` into `<fonts_dir>` (atomic temp+rename where possible).
FontImportResult font_store_import(const std::vector<std::string> &source_paths,
                                   const std::string &fonts_dir = "fonts");

// Removes all recognized imported Switch font files from `<fonts_dir>` (reverts to substitute font).
int font_store_remove_all(const std::string &fonts_dir = "fonts");

}  // namespace launcher
