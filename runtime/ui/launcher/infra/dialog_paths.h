// What the player picked in one of SDL's file dialogs: every SDL_DialogFileCallback reads its list through this. Pure,
// tested by tools/test_launcher_pickers.py.
#pragma once

#include <string>
#include <vector>

namespace launcher {

// Nothing picked is an empty result, whichever way SDL says so: NULL (an error), a list without names (closed: the Linux
// portal, Windows, macOS), or one empty name (closed: zenity, SDL's dialog on a Linux without a portal; it hands over
// the program's output, cancelled or not). An empty name is never a file: taken as one, closing the DLC's dialog
// started an import of nothing, which then asked for prod.keys.
inline std::vector<std::string> dialog_paths(const char *const *files) {
    std::vector<std::string> out;
    for (; files && *files; files++) {
        if (**files) out.emplace_back(*files);
    }
    return out;
}

}  // namespace launcher
