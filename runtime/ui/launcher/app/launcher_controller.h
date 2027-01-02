// Top-level application coordinator for the PokeV-Recomp launcher.
// Pure C++17 (no ImGui / SDL / Vulkan / Metal dependencies): fully testable headless with mocked hooks.
//
// Responsibilities:
// - Owns LauncherAppState, NotificationCenter, per-slot FileSizeCache[2], JobRunner, BuildWorkflow,
//   and EnhancementRegistry + GameplayProfileConfig persistence.
// - Orchestrates navigation, Scarlet/Violet switching (with post-reboot process restart safety),
//   setup/compile/recompile/cancel workflows, async cache clear & game file deletion, and Play gating.
// - Never blocks the UI thread on recursive disk scans or deletions.
// - Never emits a success toast before the underlying backend operation verifies success.
#pragma once

#include "build_workflow.h"
#include "dlc_workflow.h"
#include "launcher_state.h"
#include "notifications.h"
#include "save_workflow.h"
#include "../domain/gameplay_profile.h"
#include "../infra/file_size_cache.h"
#include "../infra/job_runner.h"
#include "../infra/updater_adapter.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace launcher {

struct LauncherBackendHooks {
    // Probes real installation metadata (readiness, install_dir, version, DLC count, cache presence).
    std::function<GameInstallation(GameSlot)> probe_installation;

    // Probes save metadata & party summary for a game slot (isolated Violet vs Scarlet).
    std::function<SaveSummary(GameSlot)> probe_save;
    std::function<std::vector<PartyMon>(GameSlot)> load_party;

    // Queries real active mod counts and runtime flags (battle_tower, fps60).
    std::function<void(int active_mods_out[kGameSlotCount], int &total_mods_out,
                       bool &battle_tower_out, bool &fps60_out)>
        probe_session_summary;

    // Build & Save hooks forwarded into BuildWorkflow / SaveWorkflow / DlcWorkflow.
    BuildBackendHooks build_hooks;
    SaveBackendHooks save_hooks;
    DlcBackendHooks dlc_hooks;

    // Shared font management hooks (default to font_store_* on "fonts" if left null).
    std::function<FontStatus()> probe_fonts;
    std::function<FontImportResult(const std::vector<std::string> &paths)> import_fonts;
    std::function<int()> remove_fonts;

    // Firmware fonts. The pickers (UI thread) answer through request_import_firmware() / _keys(); the import runs on a
    // worker thread and writes into fonts/. `keys_file`: the prod.keys the player picked, "" to look for it.
    std::function<void()> open_firmware_picker;
    std::function<void()> open_firmware_keys_picker;
    // The one-time offer of the firmware's fonts: due (Chinese start screen or game, and not offered before), and done.
    std::function<bool()> firmware_tip_due;
    std::function<void()> firmware_tip_seen;
    std::function<DlcImportResult(const std::string &package, const std::string &keys_file, const JobContext &ctx)>
        import_firmware;

    // Destructive / filesystem operations (invoked on JobRunner worker threads!).
    std::function<bool(const std::string &game_dir, std::string &out_err)> delete_game_files;
    std::function<bool(const std::string &game_dir, std::string &out_err)> clear_build_cache;

    // Diagnostics & OS utility hooks (invoked on UI thread).
    std::function<DiagnosticsSummary(GameSlot)> probe_diagnostics;
    std::function<void(const std::string &text)> copy_to_clipboard;
    std::function<void(const std::string &url)> open_url;

    // OS / UI callbacks (invoked on UI thread).
    std::function<void(const std::string &dir)> reveal_folder;
    std::function<void(const std::string &file_path)> reveal_file;
    std::function<void()> open_folder_picker;
    std::function<void(GameSlot, bool copy)> open_change_game_folder_picker;
    std::function<bool(GameSlot, const std::string &path, std::string &out_msg)> set_custom_game_folder;

    std::function<void(GameSlot)> open_save_import_picker;
    std::function<void(GameSlot)> open_save_export_picker;
    std::function<void()> open_font_picker;
    std::function<void(GameSlot)> persist_active_game;
    std::function<void(int ui_lang)> persist_ui_language;
    std::function<void(const std::string &path)> handle_mod_drop;
    std::function<void(const std::string &path)> handle_save_drop;
    std::function<bool()> restart_for_slot_switch;
    std::function<void()> on_installations_changed;
    std::function<void()> on_section_changed;
};

class LauncherController {
public:
    LauncherController(LauncherBackendHooks hooks, IUpdaterService *updater = nullptr);
    ~LauncherController();

    LauncherController(const LauncherController &) = delete;
    LauncherController &operator=(const LauncherController &) = delete;

    // Initializes state, loads gameplay_profiles.ini, and performs initial slot probe.
    void initialize(const std::string &current_version,
                    const std::string &data_root,
                    const std::string &backend_name,
                    GameSlot initial_slot,
                    int initial_ui_lang,
                    bool booted_once);

    // Polls async caches, active build state, and updater snapshot once per frame (non-blocking).
    void tick();

    // Stops background scanners, requests build cancellation, and joins worker threads cleanly.
    void shutdown();

    // Refreshes cached installation/save/party/mod state for both Violet and Scarlet.
    void refresh_all();
    void refresh_party(GameSlot slot);

    // Navigation
    bool navigate_to(NavSection section);
    void set_games_subtab(GamesSubTab tab);
    void set_tools_subtab(ToolsSubTab tab);
    void set_settings_category(SettingsCategory cat);
    void set_updates_subtab(UpdatesSubTab tab);

    // Game context switching (strictly preserves Violet/Scarlet isolation; blocked while busy).
    bool switch_active_game(GameSlot slot);

    // Gameplay Profiles & Enhancements (independent of game installation state and cheats).
    // Read-only registry accessor; mutations go through register_enhancement() so
    // state_.resolved_profile[0..1] stays synchronized with registered descriptors.
    const EnhancementRegistry &enhancement_registry() const { return enhancement_registry_; }
    bool register_enhancement(EnhancementDescriptor desc);
    bool select_gameplay_profile(GameplayProfileKind kind);
    bool toggle_custom_enhancement(const std::string &id, bool enabled);
    void set_opposite_scene(GameSlot slot, LauncherAppState::ScenePrep prep) { state_.opposite_scene[slot_index(slot)] = prep; }
    void set_hisui_table(GameSlot slot, LauncherAppState::ScenePrep prep) { state_.hisui_table[slot_index(slot)] = prep; }
    void set_spawn_data(GameSlot slot, LauncherAppState::ScenePrep prep) { state_.spawn_data[slot_index(slot)] = prep; }

    // Language
    void set_ui_language(int ui_lang);

    // True while any exclusive background workflow (build/setup, maintenance, or Compass plugin prep) is active.
    // Not the save operations: cheats and the Pokémon tab ask this about the others while their own save job runs.
    bool is_globally_busy() const;

    // What every action that writes, deletes or replaces game files or saves asks first (setup, build, delete, clear
    // cache, import / export / restore, game switch, Play): is_globally_busy() or a save operation (import, export,
    // restore, cheats, Pokémon edits). Asks the workers themselves too, not only the state of the last tick().
    bool is_exclusive_action_blocked() const;

    // Setup / Build / Recompile / Cancel
    void set_setup_source_dir(const std::string &path);
    void set_changing_game_folder(bool changing);
    void request_choose_folder();
    void request_choose_game_folder(GameSlot slot, bool copy = false);
    void copy_game_folder(GameSlot slot, const std::string &parent);
    void cancel_copy() { jobs_.cancel("copy_install"); }
    bool apply_custom_game_folder(GameSlot slot, const std::string &path);
    void reset_custom_game_folder(GameSlot slot);
    void request_quit();
    bool request_setup(GameSlot slot);
    bool request_compile_only(GameSlot slot);
    bool request_recompile(GameSlot slot);
    void request_cancel_build();

    // Add DLC (Home: the same workflow, for the game named here and not the active one).
    bool has_game_files(GameSlot slot) const;  // set up, compiled or not: the DLC has a game to go to
    bool request_add_dlc(GameSlot slot);       // the button: Ryujinx's packages, a file dialog, or the prod.keys' dialog
    bool request_add_dlc_games();             // the Games page's: for every game that is set up, each taking its own
    bool request_import_dlc(GameSlot slot, const std::vector<std::string> &packages);  // (picked)
    bool request_import_dlc_keys(GameSlot slot, const std::string &keys_file);         // (picked, for the same packages)
    void request_cancel_dlc();
    bool request_add_firmware();  // the button: the .zip's dialog, or the prod.keys' dialog
    bool request_import_firmware(const std::string &package);        // (picked)
    bool request_import_firmware_keys(const std::string &keys_file);  // (picked, for the same .zip)
    // The DLC a setup found next to an extracted game, and how adding it went.
    void report_setup_dlc(GameSlot slot, const std::vector<std::string> &packages, const DlcImportResult &res);

    // Confirmed destructive / maintenance actions
    void open_confirm_delete_files(GameSlot slot);
    void open_confirm_clear_cache(GameSlot slot);
    void open_confirm_restore_backup(GameSlot slot, const std::string &backup_dir, const std::string &backup_label);
    void open_confirm_new_game(GameSlot slot);  // the save becomes a backup, and the game starts from the beginning
    void confirm_pending_modal();
    void cancel_pending_modal();
    void clear_confirm_open_flag();

    // Saves & Backups (independent slot selection — never mutates active Play game)
    void set_saves_slot(GameSlot slot);
    void request_choose_save_import(GameSlot slot);
    void request_choose_save_export(GameSlot slot);
    bool request_import_save(GameSlot slot, const std::string &source_path);
    bool request_export_save(GameSlot slot, const std::string &out_zip_path);
    void request_open_save_folder(GameSlot slot);

    // Shared Assets (Switch game fonts)
    void request_choose_fonts();
    void request_import_fonts(const std::vector<std::string> &paths);
    void request_remove_fonts();

    // Folder reveal & file drops
    void request_open_game_folder(GameSlot slot);
    void request_open_data_folder();
    void notify_file_refused();  // UI thread: "try again when the current operation finishes"
    void handle_file_drop(const std::string &path, bool is_directory_or_nup);

    // Play, Update & Diagnostics actions
    bool can_play(GameSlot slot) const;
    bool request_play();
    void set_plugin_preparing(bool busy, const std::string &mod_name = "");
    bool request_update_recovery();
    void request_check_updates();
    void open_confirm_install_update();
    void request_cancel_update_download();
    bool request_apply_staged_update();
    std::vector<UpdaterMdBlock> parse_update_markdown(const std::string &md) const;
    void request_copy_diagnostics_report(bool redact_paths = true);
    void request_open_logs_folder();
    void request_open_url(const std::string &url);
    std::string latest_game_log_path() const;
    std::vector<std::string> read_recent_log_lines(size_t max_lines = 120) const;
    void consume_focus_play_request();
    bool consume_exit_for_updater_request();
    bool consume_restart_request();

    // Syncs external legacy state changes (e.g. legacy tab build progress or test overrides).
    void sync_external_build_snapshot(const BuildStateSnapshot &snap);
    void mark_refresh_needed() { refresh_pending_.store(true, std::memory_order_release); }
    void invalidate_size_caches();

    const LauncherAppState &state() const { return state_; }
    LauncherAppState &mutable_state_for_tests() { return state_; }
    NotificationCenter &notifications() { return notifications_; }
    BuildWorkflow &build_workflow() { return *build_workflow_; }
    SaveWorkflow &save_workflow() { return *save_workflow_; }
    DlcWorkflow &dlc_workflow() { return *dlc_workflow_; }
    JobRunner &jobs() { return jobs_; }

private:
    std::string gameplay_profile_path() const;
    bool is_maintenance_busy() const;
    bool is_save_busy() const;
    void resolve_profiles();
    void refresh_updater_snapshot();
    void sync_size_caches();
    void look_for_ryujinx_dlc();
    bool start_dlc_import(std::vector<DlcTarget> targets, const std::string &keys_file);
    bool start_dlc_import(GameSlot slot, const std::vector<std::string> &packages, const std::string &keys_file);
    void notify_dlc_result(GameSlot slot, const DlcImportResult &res);

    LauncherBackendHooks hooks_;
    IUpdaterService *updater_ = nullptr;
    EnhancementRegistry enhancement_registry_;
    NotificationCenter notifications_;
    FileSizeCache size_caches_[kGameSlotCount];
    LauncherAppState state_;

    std::atomic<bool> refresh_pending_{false};
    bool was_build_busy_ = false;
    bool use_external_build_ = false;
    bool initialized_ = false;
    std::chrono::steady_clock::time_point ryujinx_looked_at_{};

    // Destruction order: jobs_ is declared LAST so ~JobRunner() always joins all
    // worker threads before build_workflow_, save_workflow_, dlc_workflow_, size_caches_, notifications_,
    // refresh_pending_, or hooks_ can ever be destroyed.
    std::unique_ptr<BuildWorkflow> build_workflow_;
    std::unique_ptr<SaveWorkflow> save_workflow_;
    std::unique_ptr<DlcWorkflow> dlc_workflow_;
    static constexpr const char *kFirmwareJobKey = "firmware_import";
    bool start_firmware_import(const std::string &package, const std::string &keys_file);
    mutable std::mutex firmware_mu_;
    FirmwareState firmware_;  // (firmware_mu_: the worker writes it, tick() copies it into the state)
    bool dlc_for_games_ = false;  // the open file dialog is request_add_dlc_games()'s
    JobRunner jobs_;
};

}  // namespace launcher
