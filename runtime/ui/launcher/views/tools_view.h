// Native Tools view hosted inside AppShell:
// Mods, Cheats (async CheatWorkflow), Battle Tower (single-source menu_draw_category_content),
// HD Textures (zahd status/progress/disk-checked confirm), and Nuzlocke (run inspector and rules).
#pragma once

#include "../../design/typography.h"
#include "../app/cheat_workflow.h"
#include "../app/launcher_controller.h"
#include "../domain/mods_model.h"
#include "../domain/nuzlocke_reader.h"

#include <functional>
#include <string>
#include <vector>

namespace launcher::views {

struct HdTexturesSnapshot {
    bool have_tool = false;
    bool have_game = false;
    bool running = false;
    bool has_progress = false;
    long done = 0;
    long total = 0;
    double left_bytes = -1.0;
    int status_code = -1;
    std::string status_text;
    bool usable = true;
    bool alpha_old = false;
    bool ready = false;
    bool dir_exists = false;
    int eta_minutes = -1;
    int hd_exit_code = -2;
};

struct ToolsViewCallbacks {
    // Mods
    std::function<std::vector<ModEntry>()> get_mods;
    std::function<bool()> is_mod_install_busy;
    std::function<std::string()> mod_install_status;
    std::function<void(size_t idx, bool global_on, bool violet_on, bool scarlet_on)> update_mod_toggles;
    std::function<void(size_t idx, int delta)> move_mod;
    std::function<void(const std::string &name)> delete_mod;
    std::function<void()> open_mod_file_picker;
    std::function<void()> open_mod_folder_picker;
    std::function<void()> open_mods_folder;
    std::function<std::string()> ptbr_download_url;
    std::function<std::string()> ptbr_site_url;

    // Cheats (async CheatWorkflow + per-game runtime toggles & selectable Higher Shiny Rate odds)
    CheatWorkflow *cheat_workflow = nullptr;
    std::function<bool(GameSlot)> has_save_for_slot;
    std::function<bool(GameSlot slot, const std::string &id)> get_runtime_cheat;
    std::function<void(GameSlot slot, const std::string &id, bool enabled)> set_runtime_cheat;
    std::function<uint32_t(GameSlot slot)> get_shiny_rate;
    std::function<void(GameSlot slot, uint32_t rate)> set_shiny_rate;
    std::function<int()> get_exp_mult;  // XP and EVs in percent, 50..200 (both games)
    std::function<void(int percent)> set_exp_mult;
    std::function<void()> kick_item_icons;           // once a frame while the cheats show: makes them when missing
    std::function<uint64_t(int item)> lookup_item_icon;  // the item's icon as a texture; 0: none (yet)

    // HD Textures
    std::function<HdTexturesSnapshot()> probe_hd_textures;
    std::function<void()> start_hd_textures;
    std::function<void()> pause_hd_textures;
    std::function<void()> delete_hd_textures;

    // Nuzlocke (of nuzlocke.txt, only the rules turned off are written)
    std::function<NuzlockeSummary(GameSlot)> probe_nuzlocke;
    std::function<bool(GameSlot, int rule, bool on)> set_nuzlocke_rule;
    std::function<unsigned()> get_nuzlocke_rules_off;  // for new runs (larecomp.ini)
    std::function<void(int rule, bool on)> set_nuzlocke_new_rule;
    std::function<bool()> get_nuzlocke_watermark;
    std::function<void(bool)> set_nuzlocke_watermark;
};

// Queries available disk space in bytes on the volume containing `data_root` (falls back to cwd if empty).
// Returns -1.0 if space cannot be queried.
double query_hd_free_disk_bytes(const std::string &data_root);

void render_tools_view(LauncherController &ctrl, const ui_design::FontSet &fonts,
                       const ToolsViewCallbacks &cb);

}  // namespace launcher::views
