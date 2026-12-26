// The DLC files of a game folder (aoc/<title id>.bin, each the DLC's RomFS image) and the packages Ryujinx knows of.
// Read-only and free of UI: both start screens and the DLC workflow ask here.
#pragma once

#include "game_slot.h"

#include <string>
#include <vector>

namespace launcher {

// How many DLC images <game_dir>/aoc holds. An aoc/ without any (a failed import leaves its log there) is no DLC.
int count_dlc_images(const std::string &game_dir);

// The .nsp / .xci paths a Ryujinx dlc.json names, in order, without repeats (whether they exist isn't looked at).
std::vector<std::string> parse_ryujinx_dlc_paths(const std::string &json);

// The DLC packages Ryujinx has for this game that are still there: games/<title id>/dlc.json in each of its data folders.
std::vector<std::string> find_ryujinx_dlc_packages(const std::vector<std::string> &ryujinx_dirs, GameSlot slot);

}  // namespace launcher
