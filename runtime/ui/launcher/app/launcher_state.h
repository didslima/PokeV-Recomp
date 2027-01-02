// Centralized launcher navigation & application state snapshots.
// Designed so Presentation views read immutable per-frame snapshots without touching globals or filesystems.
#pragma once

#include "../domain/cheats_model.h"
#include "../domain/diagnostics_model.h"
#include "../domain/game_slot.h"
#include "../domain/gameplay_profile.h"
#include "../domain/mods_model.h"
#include "../domain/nuzlocke_reader.h"
#include "../domain/party_reader.h"
#include "../domain/saves_model.h"
#include "../infra/file_size_cache.h"
#include "../infra/font_store.h"
#include "../infra/updater_adapter.h"
#include "dlc_workflow.h"

#include <string>
#include <vector>

namespace launcher {

// Approved 7-section left sidebar navigation (separating Gameplay Enhancements, Tools/Cheats, and Updates/Diagnostics).
enum class NavSection {
    Home = 0,
    Games,
    Pokemon,
    GameplayEnhancements,
    Tools,
    Settings,
    UpdatesDiagnostics,
    Count,
};

enum class GamesSubTab {
    Installations = 0,
    Saves,
    SharedAssets,
};

enum class ToolsSubTab {
    Mods = 0,
    Cheats,
    BattleTower,
    HdTextures,
    Nuzlocke,
    LinkPlay,
    Randomizer,
};

enum class SettingsCategory {
    General = 0,
    Graphics,
    Performance,
    Controls,
    Audio,
    LinkPlay,
    Advanced,
    Screen,
};

enum class UpdatesSubTab {
    Updates = 0,
    Diagnostics,
    About,
};

enum class BuildStep {
    Idle = 0,
    ReadingFiles,
    CompilingCode,
    PreparingPrompts,
};

struct BuildStateSnapshot {
    bool busy = false;
    bool cancel_requested = false;
    bool failed = false;
    bool cancelled = false;
    bool copy_skipped = false;
    bool import_mode = false;
    GameSlot target_slot = GameSlot::Violet;
    BuildStep step = BuildStep::Idle;
    float progress = 0.0f;       // 0..1 overall progress
    double build_frac = -1.0;    // <0 before compile starts, 0..1 during compile
    SetupFailure failure_code = SetupFailure::None;
    std::string failure_detail;
    std::string status_line;
    std::string hint_line;
};

enum class PendingConfirmKind {
    None = 0,
    DeleteGameFiles,
    ClearBuildCache,
    RestoreBackup,
    NewGame,
    InstallUpdate,
    QuitLauncher,
    FirmwareTip,  // (Chinese, and the console's fonts not imported: offered once)
};

struct PendingConfirmModal {
    PendingConfirmKind kind = PendingConfirmKind::None;
    GameSlot target_slot = GameSlot::Violet;
    std::string target_path;
    std::string target_label;
    bool open_requested = false;
};

// "Add Firmware": how the last import of the console's fonts from a firmware .zip went, until the next one.
struct FirmwareState {
    bool busy = false;
    bool failed = false;
    bool needs_keys = false;  // no prod.keys was found: the button asks for it next, for the same .zip
    std::string message;      // (failed) the reason
    std::string package;      // the .zip it was given
};

struct LauncherAppState {
    NavSection active_section = NavSection::Home;
    GamesSubTab games_tab = GamesSubTab::Installations;
    ToolsSubTab tools_tab = ToolsSubTab::Mods;
    SettingsCategory settings_category = SettingsCategory::Graphics;
    UpdatesSubTab updates_tab = UpdatesSubTab::Updates;

    GameSlot active_game = GameSlot::Violet;
    GameSlot saves_slot = GameSlot::Violet;
    GameSlot pokemon_slot = GameSlot::Violet;
    GameSlot cheats_slot = GameSlot::Violet;
    GameSlot nuzlocke_slot = GameSlot::Violet;

    GameInstallation games[kGameSlotCount];
    FileSizeCache::Value game_sizes[kGameSlotCount];
    SaveSummary saves[kGameSlotCount];
    std::vector<PartyMon> party[kGameSlotCount];
    NuzlockeSummary nuzlocke[kGameSlotCount];
    int active_mods_count[kGameSlotCount] = {0, 0};
    int total_mods_count = 0;

    // Gameplay Profiles & Enhancements (independent of game installation state and cheats)
    GameplayProfileConfig gameplay_profile;
    ResolvedGameplayProfile resolved_profile[kGameSlotCount];
    // The other version's legendary (kOppositeLegendaryId) needs a file made from the player's game files first
    enum class ScenePrep { None, Making, Ready, Failed } opposite_scene[kGameSlotCount] = {};
    ScenePrep hisui_table[kGameSlotCount] = {};  // (kHisuiFormsId: the same, for its encounter table)
    ScenePrep spawn_data[kGameSlotCount] = {};   // (Tools > Randomizer: the same, for its data)

    BuildStateSnapshot build;
    DlcSnapshot dlc;                                         // "Add DLC": the running import, how each game's last one went
    bool ryujinx_has_dlc[kGameSlotCount] = {false, false};  // (looked for only for a game without its DLC)
    FirmwareState firmware;
    FontStatus font_status;
    std::vector<ModEntry> mods;
    DiagnosticsSummary diagnostics;

    // Real runtime / environment / update metadata
    std::string current_version;
    std::string data_root;
    std::string backend_name;
    std::string setup_source_dir;
    bool copying_install = false;
    GameSlot copy_slot = GameSlot::Violet;
    float copy_progress = -1.0f;
    bool changing_game_folder = false;
    bool battle_tower_enabled = false;
    bool fps60_enabled = false;
    int ui_lang = 0;

    // Update status summary (from IUpdaterService snapshot)
    UpdaterSnapshot updater_snapshot;
    bool update_suppressed = false;
    bool update_recovery_blocked = false;
    bool update_available = false;
    bool update_checking = false;
    std::string update_latest_tag;
    std::string update_recovery_error;
    std::string update_notice;

    // Session, maintenance & modal coordination
    bool booted_once = false;
    bool maintenance_busy = false;
    bool save_op_busy = false;
    bool plugin_preparing = false;  // Upstream PR #196: mod plugin code (e.g. Pokémon Compass) compiling before boot
    std::string plugin_mod_name;
    bool exit_for_updater_requested = false;
    bool quit_requested = false;
    bool restart_requested = false;
    bool focus_play_requested = false;
    PendingConfirmModal confirm_modal;
};

}  // namespace launcher
