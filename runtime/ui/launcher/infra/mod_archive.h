// Opening the archive a player installs a mod from, and saying what it is when it isn't one we can install. Used by
// mod_install_thread (runtime/ui/launcher.mm); tested by tools/test_launcher_mod_archive.py.
#pragma once

#include "../../win_zip.h"
#include "utf8_path.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <functional>
#include <string>
#include <system_error>
#include <vector>

namespace launcher {

enum class ModArchiveResult {
    Extracted,
    Failed,     // damaged, not an archive, or no room for it
    NeedsTool,  // a .rar / .7z, and this system's tar is GNU's: it only opens .tar archives
};

// `tar_is_bsdtar`: Windows, macOS, and Linux with bsdtar installed: it opens every kind, so nothing changes there (our
// reader stops at 2 GiB in all, which a texture mod can pass). GNU tar can't open a .zip, what most mods come as: most
// Linux systems have no bsdtar, and every .zip was refused there as "couldn't be opened". Those go through our reader.
// By its contents, not its name: a .zip that is a TAR inside still goes to tar.
inline ModArchiveResult extract_mod_archive(const std::string &archive, const std::string &dest_dir, bool tar_is_bsdtar,
                                            const std::function<bool()> &run_tar, std::string &detail) {
    detail.clear();
    if (!tar_is_bsdtar && zip_has_signature(archive)) {
        const WinZipExtractResult r = zip_extract_user_archive(archive, dest_dir);
        detail = r.error;
        return r.ok ? ModArchiveResult::Extracted : ModArchiveResult::Failed;
    }
    if (run_tar()) return ModArchiveResult::Extracted;
    if (tar_is_bsdtar) return ModArchiveResult::Failed;
    std::string l = archive;
    for (char &c : l) c = (char)std::tolower((unsigned char)c);
    for (const char *ext : {".rar", ".7z"}) {
        const std::string e = ext;
        if (l.size() > e.size() && l.compare(l.size() - e.size(), e.size(), e) == 0) return ModArchiveResult::NeedsTool;
    }
    return ModArchiveResult::Failed;
}

// The game's folders with no romfs/ around them: a mod's files for Trinity (the mod loader that packs them on the
// player's side), e.g. Pokémon Compass's "ROMFS Release Trinity". Mod pages offer it next to the ready-made one, so the
// player is told which to pick rather than that this isn't a mod. In `dir`, or in the one folder it holds.
inline bool is_trinity_loose_files(const std::string &dir, int depth = 0) {
    namespace fs = std::filesystem;
    static const char *const known[] = {"appli", "audio",   "avalon", "chara",  "demo",  "effect", "env", "event",
                                        "light", "message", "pokemon", "script", "system", "ui",    "world"};
    std::vector<fs::path> dirs;
    int hits = 0;
    std::error_code ec;
    for (fs::directory_iterator it(utf8_path(dir), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_symlink(e2) || !it->is_directory(e2)) continue;
        std::string n = utf8_from_path(it->path().filename());
        for (char &c : n) c = (char)std::tolower((unsigned char)c);
        if (std::find(std::begin(known), std::end(known), n) != std::end(known)) hits++;
        dirs.push_back(it->path());
    }
    if (hits >= 2) return true;  // (one alone, say "audio", is a name any folder can have)
    return depth == 0 && dirs.size() == 1 && is_trinity_loose_files(utf8_from_path(dirs[0]), 1);
}

}  // namespace launcher
