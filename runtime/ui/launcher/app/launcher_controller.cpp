#include "launcher_controller.h"

extern "C" {
#include "log_private.h"
}
#include "../infra/install_location.h"

#include <algorithm>
#include <utility>

namespace launcher {

LauncherController::LauncherController(LauncherBackendHooks hooks, IUpdaterService *updater)
    : hooks_(std::move(hooks)),
      updater_(updater) {
    BuildBackendHooks bh = hooks_.build_hooks;
    auto user_on_finished = bh.on_finished;
    bh.on_finished = [this, user_on_finished](const BuildStateSnapshot &snap) {
        if (user_on_finished) user_on_finished(snap);
        if (!snap.failed && !snap.cancelled) {
            notifications_.push(ToastKind::Success,
                                std::string(slot_display_name(snap.target_slot)) + " ready",
                                "Game files verified and native code compiled.");
        } else if (snap.cancelled) {
            notifications_.push(ToastKind::Info, "Build cancelled",
                                "Completed objects were kept so you can resume anytime.");
        } else if (snap.failed) {
            notifications_.push(ToastKind::Error, "Game setup failed",
                                snap.failure_detail.empty() ? "Check the error details in Games." : snap.failure_detail);
        }
        refresh_pending_.store(true, std::memory_order_release);
    };
    build_workflow_ = std::make_unique<BuildWorkflow>(jobs_, std::move(bh));

    SaveBackendHooks sh = hooks_.save_hooks;
    auto user_save_finished = sh.on_finished;
    sh.on_finished = [this, user_save_finished](const SaveOpResult &res) {
        if (user_save_finished) user_save_finished(res);
        if (res.ok) {
            const char *title = res.kind == SaveOpKind::Import  ? "Save imported"
                              : res.kind == SaveOpKind::Restore ? "Backup restored"
                              : res.kind == SaveOpKind::NewGame ? "Ready for a new game"
                                                                : "Save exported";
            notifications_.push(ToastKind::Success, title, res.message);
        } else {
            const char *title = res.kind == SaveOpKind::Import  ? "Save import failed"
                              : res.kind == SaveOpKind::Restore ? "Backup restore failed"
                              : res.kind == SaveOpKind::NewGame ? "Could not start over"
                                                                : "Save export failed";
            notifications_.push(ToastKind::Error, title, res.message);
        }
        refresh_pending_.store(true, std::memory_order_release);
    };
    save_workflow_ = std::make_unique<SaveWorkflow>(jobs_, std::move(sh));

    DlcBackendHooks dh = hooks_.dlc_hooks;
    auto user_dlc_finished = dh.on_finished;
    dh.on_finished = [this, user_dlc_finished](GameSlot slot, const DlcImportResult &res) {
        if (user_dlc_finished) user_dlc_finished(slot, res);
        notify_dlc_result(slot, res);
        size_caches_[slot_index(slot)].invalidate();
        refresh_pending_.store(true, std::memory_order_release);
    };
    dlc_workflow_ = std::make_unique<DlcWorkflow>(jobs_, std::move(dh));

    state_.games[0].slot = GameSlot::Violet;
    state_.games[1].slot = GameSlot::Scarlet;
    state_.saves[0].slot = GameSlot::Violet;
    state_.saves[1].slot = GameSlot::Scarlet;
}

LauncherController::~LauncherController() {
    shutdown();
}

std::string LauncherController::gameplay_profile_path() const {
    if (state_.data_root.empty()) return "gameplay_profiles.ini";
    const char back = state_.data_root.back();
    if (back == '/' || back == '\\') return state_.data_root + "gameplay_profiles.ini";
    return state_.data_root + "/gameplay_profiles.ini";
}

void LauncherController::resolve_profiles() {
    state_.resolved_profile[0] =
        resolve_gameplay_profile(state_.gameplay_profile, enhancement_registry_, GameSlot::Violet);
    state_.resolved_profile[1] =
        resolve_gameplay_profile(state_.gameplay_profile, enhancement_registry_, GameSlot::Scarlet);
}

void LauncherController::initialize(const std::string &current_version,
                                    const std::string &data_root,
                                    const std::string &backend_name,
                                    GameSlot initial_slot,
                                    int initial_ui_lang,
                                    bool booted_once) {
    state_.current_version = current_version;
    state_.data_root = data_root;
    state_.backend_name = backend_name;
    state_.active_game = initial_slot;
    state_.saves_slot = initial_slot;
    state_.pokemon_slot = initial_slot;
    state_.cheats_slot = initial_slot;
    state_.nuzlocke_slot = initial_slot;
    state_.ui_lang = initial_ui_lang;
    state_.booted_once = booted_once;
    state_.focus_play_requested = true;

    GameplayProfileConfig loaded;
    const ProfileLoadStatus load_st = load_gameplay_profile_file_status(gameplay_profile_path(), loaded);
    state_.gameplay_profile = std::move(loaded);
    resolve_profiles();
    if (load_st == ProfileLoadStatus::CorruptFallback) {
        notifications_.push(ToastKind::Warning,
                            "Gameplay profile reset to Vanilla",
                            "Corrupted gameplay_profiles.ini could not be read; saves were untouched.");
    }

    initialized_ = true;
    refresh_all();
    refresh_updater_snapshot();
}

void LauncherController::shutdown() {
    // Always stop scanners and join all JobRunner threads, even if initialize() was never called.
    size_caches_[0].stop();
    size_caches_[1].stop();
    if (build_workflow_) build_workflow_->request_cancel();
    jobs_.shutdown();
    state_.maintenance_busy = false;
    state_.save_op_busy = false;
    initialized_ = false;
}

bool LauncherController::is_maintenance_busy() const {
    return state_.copying_install || jobs_.is_running("delete_game_files") || jobs_.is_running("clear_build_cache") ||
           jobs_.is_running("mod_delete") || jobs_.is_running("hd_delete") ||
           (dlc_workflow_ && dlc_workflow_->is_busy()) || jobs_.is_running(DlcWorkflow::kJobKey) || jobs_.is_running(kFirmwareJobKey);
}

bool LauncherController::is_save_busy() const {
    return (save_workflow_ && save_workflow_->is_busy()) || jobs_.is_running(SaveWorkflow::kJobKey) ||
           jobs_.is_running("cheat_apply") || jobs_.is_running("pokemon_op");
}

void LauncherController::invalidate_size_caches() {
    size_caches_[0].invalidate();
    size_caches_[1].invalidate();
}

void LauncherController::refresh_all() {
    for (int i = 0; i < kGameSlotCount; i++) {
        const GameSlot s = (i == 0) ? GameSlot::Violet : GameSlot::Scarlet;
        if (hooks_.probe_installation) {
            state_.games[i] = hooks_.probe_installation(s);
            state_.games[i].slot = s;
        }
        if (hooks_.probe_save) {
            state_.saves[i] = hooks_.probe_save(s);
            state_.saves[i].slot = s;
        }
        if (hooks_.load_party) {
            state_.party[i] = hooks_.load_party(s);
        }
        if (!state_.games[i].install_dir.empty() &&
            state_.games[i].readiness != GameReadiness::NotInstalled) {
            size_caches_[i].reset(state_.games[i].install_dir);
        } else {
            size_caches_[i].invalidate();
            state_.game_sizes[i] = FileSizeCache::Value{};
        }
    }
    if (hooks_.probe_session_summary) {
        hooks_.probe_session_summary(state_.active_mods_count, state_.total_mods_count,
                                     state_.battle_tower_enabled, state_.fps60_enabled);
    }
    if (hooks_.probe_fonts) {
        state_.font_status = hooks_.probe_fonts();
    } else {
        state_.font_status = font_store_status("fonts");
    }
    if (hooks_.probe_diagnostics) {
        state_.diagnostics = hooks_.probe_diagnostics(state_.active_game);
    }
    resolve_profiles();
    look_for_ryujinx_dlc();
}

// Offered only to a game without its DLC. Again every few seconds (tick): a player who adds the DLC in Ryujinx with this
// window open sees it found.
void LauncherController::look_for_ryujinx_dlc() {
    ryujinx_looked_at_ = std::chrono::steady_clock::now();
    if (!hooks_.dlc_hooks.find_ryujinx_packages) return;
    for (int i = 0; i < kGameSlotCount; i++) {
        const GameSlot s = (i == 0) ? GameSlot::Violet : GameSlot::Scarlet;
        state_.ryujinx_has_dlc[i] = has_game_files(s) && state_.games[i].dlc_count == 0 &&
                                    !hooks_.dlc_hooks.find_ryujinx_packages(s).empty();
    }
}

void LauncherController::refresh_party(GameSlot slot) {
    const int idx = slot_index(slot);
    if (hooks_.probe_save) {
        state_.saves[idx] = hooks_.probe_save(slot);
        state_.saves[idx].slot = slot;
    }
    if (hooks_.load_party) {
        state_.party[idx] = hooks_.load_party(slot);
    }
}

void LauncherController::refresh_updater_snapshot() {
    if (!updater_) return;
    state_.update_suppressed = updater_->is_suppressed_by_launcher();
    state_.update_recovery_blocked = updater_->is_recovery_blocked();
    UpdaterSnapshot us = updater_->snapshot();
    state_.updater_snapshot = us;
    state_.update_available = (us.state == UPD_CHK_AVAILABLE);
    state_.update_checking = (us.state == UPD_CHK_CHECKING);
    state_.update_latest_tag = us.latest_tag;
    state_.update_recovery_error = us.install_error;
    state_.update_notice = us.update_notice;
    state_.diagnostics.recovery_blocked = state_.update_recovery_blocked;
}

void LauncherController::sync_size_caches() {
    const bool busy = state_.build.busy || state_.maintenance_busy;
    for (int i = 0; i < kGameSlotCount; i++) {
        size_caches_[i].set_suspended(busy);
        if (!state_.games[i].install_dir.empty() &&
            state_.games[i].readiness != GameReadiness::NotInstalled) {
            state_.game_sizes[i] = size_caches_[i].get();
        } else {
            state_.game_sizes[i] = FileSizeCache::Value{};
        }
    }
}

void LauncherController::tick() {
    if (!initialized_) return;

    if (state_.copying_install) {
        auto snap = jobs_.snapshot("copy_install");
        state_.copy_progress = snap.progress;
        if (snap.status != JobStatus::Running) {
            state_.copying_install = state_.maintenance_busy = false;
            if (snap.status == JobStatus::Succeeded) apply_custom_game_folder(state_.copy_slot, snap.message);
            else notifications_.push(ToastKind::Warning, "Original installation kept", snap.message);
        }
    }
    state_.maintenance_busy = is_maintenance_busy();
    state_.save_op_busy = is_save_busy();
    if (dlc_workflow_) state_.dlc = dlc_workflow_->snapshot();
    {
        std::lock_guard<std::mutex> lk(firmware_mu_);
        state_.firmware = firmware_;
    }
    if (state_.confirm_modal.kind == PendingConfirmKind::None && hooks_.firmware_tip_due && hooks_.firmware_tip_due() &&
        !state_.font_status.has_cjk && !state_.firmware.busy && !is_exclusive_action_blocked()) {
        state_.confirm_modal = PendingConfirmModal{};
        state_.confirm_modal.kind = PendingConfirmKind::FirmwareTip;
        state_.confirm_modal.open_requested = true;
    }

    if (!use_external_build_ && build_workflow_) {
        state_.build = build_workflow_->snapshot();
    }

    if (was_build_busy_ && !state_.build.busy) {
        size_caches_[0].invalidate();
        size_caches_[1].invalidate();
        refresh_pending_.store(true, std::memory_order_release);
        if (!state_.build.failed && !state_.build.cancelled) {
            state_.changing_game_folder = false;
            state_.focus_play_requested = true;
        }
    }
    was_build_busy_ = state_.build.busy;

    if (refresh_pending_.exchange(false, std::memory_order_acq_rel)) {
        refresh_all();
        if (hooks_.on_installations_changed) hooks_.on_installations_changed();
    } else if (std::chrono::steady_clock::now() - ryujinx_looked_at_ > std::chrono::seconds(5)) {
        look_for_ryujinx_dlc();
    }

    sync_size_caches();
    refresh_updater_snapshot();
}

void LauncherController::sync_external_build_snapshot(const BuildStateSnapshot &snap) {
    use_external_build_ = true;
    state_.build = snap;
}

bool LauncherController::is_globally_busy() const {
    return state_.build.busy || state_.maintenance_busy || state_.plugin_preparing;
}

bool LauncherController::is_exclusive_action_blocked() const {
    return is_globally_busy() || is_maintenance_busy() || state_.save_op_busy || is_save_busy();
}

bool LauncherController::navigate_to(NavSection section) {
    if (section == NavSection::Count) return false;
    // Keep user away from save/settings-mutating tabs while active game setup/compile/plugin prep runs.
    if (is_globally_busy() &&
        (section == NavSection::Pokemon || section == NavSection::Settings)) {
        return false;
    }
    if (state_.active_section == section) return true;
    state_.active_section = section;
    if (section == NavSection::Home) {
        state_.focus_play_requested = true;
    }
    if (hooks_.on_section_changed) hooks_.on_section_changed();
    return true;
}

void LauncherController::set_games_subtab(GamesSubTab tab) {
    state_.games_tab = tab;
}

void LauncherController::set_tools_subtab(ToolsSubTab tab) {
    state_.tools_tab = tab;
}

void LauncherController::set_settings_category(SettingsCategory cat) {
    state_.settings_category = cat;
}

void LauncherController::set_updates_subtab(UpdatesSubTab tab) {
    state_.updates_tab = tab;
}

bool LauncherController::switch_active_game(GameSlot slot) {
    if (is_exclusive_action_blocked()) {
        return false;
    }
    if (state_.active_game == slot) return true;

    state_.active_game = slot;
    state_.saves_slot = slot;  // (as the Pokémon editor and the cheats do: each page's own switcher picks the other game)
    state_.changing_game_folder = false;
    state_.setup_source_dir.clear();
    if (build_workflow_) build_workflow_->clear_error();

    if (hooks_.persist_active_game) {
        hooks_.persist_active_game(slot);
    }

    // Post-reboot safety guard: runtime's RomFS & gamelib loader are one-shot per process.
    // Defer the process restart until after render_host.end_frame() so Vulkan/Metal/updater
    // tear down cleanly before spawning the new process (no frozen Windows zombie window).
    if (state_.booted_once) {
        state_.restart_requested = true;
        return true;
    }

    refresh_all();
    return true;
}

bool LauncherController::register_enhancement(EnhancementDescriptor desc) {
    if (!enhancement_registry_.register_enhancement(std::move(desc))) {
        return false;
    }
    resolve_profiles();
    return true;
}

bool LauncherController::select_gameplay_profile(GameplayProfileKind kind) {
    GameplayProfileConfig next = state_.gameplay_profile;
    launcher::select_gameplay_profile(next, kind);

    std::string err;
    if (!save_gameplay_profile_file(gameplay_profile_path(), next, &err)) {
        notifications_.push(ToastKind::Error, "Could not save gameplay profile", err);
        return false;
    }

    state_.gameplay_profile = std::move(next);
    resolve_profiles();
    const char *detail = "Saved independently of game files and cheats.";
    if (kind == GameplayProfileKind::Vanilla) {
        detail = "Original gameplay restored (saves untouched).";
    } else if (enhancement_registry_.empty()) {
        detail = "Preference saved (0 enhancements registered in this build; saves untouched).";
    }
    notifications_.push(ToastKind::Success,
                        std::string("Gameplay profile: ") + gameplay_profile_name(kind),
                        detail);
    return true;
}

bool LauncherController::toggle_custom_enhancement(const std::string &id, bool enabled) {
    GameplayProfileConfig next = state_.gameplay_profile;
    if (!set_custom_enhancement_enabled(next, enhancement_registry_, state_.active_game, id, enabled)) {
        return false;
    }

    std::string err;
    if (!save_gameplay_profile_file(gameplay_profile_path(), next, &err)) {
        notifications_.push(ToastKind::Error, "Could not save enhancement setting", err);
        return false;
    }

    state_.gameplay_profile = std::move(next);
    resolve_profiles();
    return true;
}

void LauncherController::set_ui_language(int ui_lang) {
    if (state_.ui_lang == ui_lang) return;
    state_.ui_lang = ui_lang;
    if (hooks_.persist_ui_language) {
        hooks_.persist_ui_language(ui_lang);
    }
}

void LauncherController::set_setup_source_dir(const std::string &path) {
    state_.setup_source_dir = path;
    if (build_workflow_) build_workflow_->clear_error();
}

void LauncherController::set_changing_game_folder(bool changing) {
    state_.changing_game_folder = changing;
    if (changing) {
        state_.setup_source_dir.clear();
        if (build_workflow_) build_workflow_->clear_error();
    }
}

void LauncherController::request_choose_folder() {
    if (hooks_.open_folder_picker) hooks_.open_folder_picker();
}

void LauncherController::request_choose_game_folder(GameSlot slot, bool copy) {
    if (is_exclusive_action_blocked()) return;
    if (hooks_.open_change_game_folder_picker) {
        hooks_.open_change_game_folder_picker(slot, copy);
    } else if (hooks_.open_folder_picker) {
        hooks_.open_folder_picker();
    }
}

void LauncherController::copy_game_folder(GameSlot slot, const std::string &parent) {
    if (is_exclusive_action_blocked() || !has_game_files(slot) || parent.empty()) return;
    const auto from = state_.games[slot_index(slot)].install_dir;
    const auto to = utf8_from_path(utf8_path(parent) / slot_key(slot));
    const auto other = state_.games[1 - slot_index(slot)].install_dir;
    if (jobs_.start("copy_install", [from, to, other](const JobContext &ctx) {
            if (!other.empty() && location::overlap(utf8_path(other), utf8_path(to)))
                return JobResult{false, false, "Choose another folder. The destination must be new and outside the installation."};
            return location::copy_install(from, to, ctx);
        })) {
        state_.copy_slot = slot;
        state_.copy_progress = -1.0f;
        state_.copying_install = state_.maintenance_busy = true;
    } else notifications_.push(ToastKind::Error, "Could not start copy", to);
}

bool LauncherController::apply_custom_game_folder(GameSlot slot, const std::string &path) {
    if (is_exclusive_action_blocked() || path.empty()) return false;
    if (!hooks_.set_custom_game_folder) return false;
    std::string msg;
    const bool ok = hooks_.set_custom_game_folder(slot, path, msg);
    if (ok) {
        size_caches_[slot_index(slot)].invalidate();
        notifications_.push(ToastKind::Success,
                            std::string(slot_display_name(slot)) + " folder updated",
                            msg.empty() ? path : msg);
        refresh_all();
        if (hooks_.on_installations_changed) hooks_.on_installations_changed();
    } else {
        notifications_.push(ToastKind::Error, "Could not use selected folder",
                            msg.empty() ? "Folder does not contain valid game files." : msg);
    }
    return ok;
}

void LauncherController::reset_custom_game_folder(GameSlot slot) {
    if (is_exclusive_action_blocked() || !hooks_.set_custom_game_folder) return;
    std::string msg;
    if (!hooks_.set_custom_game_folder(slot, "", msg)) {
        notifications_.push(ToastKind::Error, "Could not reset folder", msg);
        return;
    }
    size_caches_[slot_index(slot)].invalidate();
    refresh_all();
    if (hooks_.on_installations_changed) hooks_.on_installations_changed();
}

void LauncherController::request_quit() {
    if (is_exclusive_action_blocked()) {
        state_.confirm_modal.kind = PendingConfirmKind::QuitLauncher;
        state_.confirm_modal.target_slot = state_.active_game;
        state_.confirm_modal.open_requested = true;
        return;
    }
    state_.quit_requested = true;
}

bool LauncherController::request_setup(GameSlot slot) {
    if (is_exclusive_action_blocked() || state_.setup_source_dir.empty() || !build_workflow_) {
        return false;
    }
    const std::string &dir = state_.games[slot_index(slot)].install_dir;
    if (state_.games[slot_index(slot)].unavailable) return false;
    use_external_build_ = false;
    if (!build_workflow_->start_setup(slot, state_.setup_source_dir, dir)) return false;
    if (dlc_workflow_) dlc_workflow_->clear_result(slot);
    return true;
}

bool LauncherController::request_compile_only(GameSlot slot) {
    if (is_exclusive_action_blocked() || !build_workflow_) {
        return false;
    }
    const std::string &dir = state_.games[slot_index(slot)].install_dir;
    use_external_build_ = false;
    return build_workflow_->start_compile_only(slot, dir);
}

bool LauncherController::request_recompile(GameSlot slot) {
    if (is_exclusive_action_blocked() || !build_workflow_) {
        return false;
    }
    const std::string &dir = state_.games[slot_index(slot)].install_dir;
    use_external_build_ = false;
    return build_workflow_->start_recompile(slot, dir);
}

void LauncherController::request_cancel_build() {
    if (build_workflow_) build_workflow_->request_cancel();
}

bool LauncherController::has_game_files(GameSlot slot) const {
    const GameInstallation &g = state_.games[slot_index(slot)];
    return !g.install_dir.empty() &&
           (g.readiness == GameReadiness::Ready || g.readiness == GameReadiness::NeedsRebuild ||
            g.readiness == GameReadiness::ResumableBuild);
}

bool LauncherController::request_add_dlc(GameSlot slot) {
    if (!dlc_workflow_ || !has_game_files(slot)) return false;
    if (is_exclusive_action_blocked()) {
        notifications_.push(ToastKind::Warning, "Operation already running",
                            "Wait for the current save or build operation to finish first.");
        return false;
    }
    dlc_for_games_ = false;
    const DlcBackendHooks &h = hooks_.dlc_hooks;
    const DlcSlotState last = dlc_workflow_->snapshot().slots[slot_index(slot)];
    if (last.needs_keys && !last.packages.empty()) {
        if (!h.open_keys_picker) return false;
        h.open_keys_picker(slot);
        return true;
    }
    // (Ryujinx's failed, or there is a DLC already and this is another one: picked by hand)
    if (!last.failed && state_.games[slot_index(slot)].dlc_count == 0 && h.find_ryujinx_packages) {
        const std::vector<std::string> found = h.find_ryujinx_packages(slot);
        if (!found.empty()) return start_dlc_import(slot, found, "");
    }
    if (!h.open_package_picker) return false;
    h.open_package_picker(slot);
    return true;
}

bool LauncherController::request_add_dlc_games() {
    std::vector<GameSlot> games;
    for (GameSlot s : {GameSlot::Violet, GameSlot::Scarlet})
        if (has_game_files(s)) games.push_back(s);
    if (!dlc_workflow_ || games.empty()) return false;
    if (is_exclusive_action_blocked()) {
        notifications_.push(ToastKind::Warning, "Operation already running",
                            "Wait for the current save or build operation to finish first.");
        return false;
    }
    dlc_for_games_ = true;
    const DlcBackendHooks &h = hooks_.dlc_hooks;
    const DlcSnapshot last = dlc_workflow_->snapshot();
    for (GameSlot s : games) {
        const DlcSlotState &l = last.slots[slot_index(s)];
        if (!l.needs_keys || l.packages.empty()) continue;
        if (!h.open_keys_picker) return false;
        h.open_keys_picker(s);
        return true;
    }
    std::vector<DlcTarget> found;  // (Ryujinx's, as in request_add_dlc)
    for (GameSlot s : games) {
        const int i = slot_index(s);
        if (last.slots[i].failed || state_.games[i].dlc_count != 0 || !h.find_ryujinx_packages) continue;
        std::vector<std::string> packages = h.find_ryujinx_packages(s);
        if (!packages.empty()) found.push_back({s, state_.games[i].install_dir, std::move(packages)});
    }
    if (!found.empty()) return start_dlc_import(std::move(found), "");
    if (!h.open_package_picker) return false;
    h.open_package_picker(games[0]);
    return true;
}

bool LauncherController::request_import_dlc(GameSlot slot, const std::vector<std::string> &packages) {
    if (packages.empty()) return false;
    if (!dlc_for_games_) return start_dlc_import(slot, packages, "");
    std::vector<DlcTarget> targets;
    for (GameSlot s : {GameSlot::Violet, GameSlot::Scarlet})
        if (has_game_files(s)) targets.push_back({s, state_.games[slot_index(s)].install_dir, packages});
    return start_dlc_import(std::move(targets), "");
}

bool LauncherController::request_import_dlc_keys(GameSlot slot, const std::string &keys_file) {
    if (keys_file.empty() || !dlc_workflow_) return false;
    const DlcSnapshot last = dlc_workflow_->snapshot();
    std::vector<DlcTarget> targets;
    for (GameSlot s : {GameSlot::Violet, GameSlot::Scarlet}) {
        const DlcSlotState &l = last.slots[slot_index(s)];
        if (l.packages.empty() || (dlc_for_games_ ? !l.needs_keys : s != slot)) continue;
        targets.push_back({s, state_.games[slot_index(s)].install_dir, l.packages});
    }
    return !targets.empty() && start_dlc_import(std::move(targets), keys_file);
}

bool LauncherController::start_dlc_import(GameSlot slot, const std::vector<std::string> &packages,
                                          const std::string &keys_file) {
    return start_dlc_import({DlcTarget{slot, state_.games[slot_index(slot)].install_dir, packages}}, keys_file);
}

bool LauncherController::start_dlc_import(std::vector<DlcTarget> targets, const std::string &keys_file) {
    if (!dlc_workflow_) return false;
    // (asked again: the game may have been deleted, or something else started, while the file dialog was open)
    targets.erase(std::remove_if(targets.begin(), targets.end(), [this](const DlcTarget &t) { return !has_game_files(t.slot); }),
                  targets.end());
    if (targets.empty()) {
        notifications_.push(ToastKind::Error, "Could not add the DLC", "Set up the game first.");
        return false;
    }
    if (is_exclusive_action_blocked() || !dlc_workflow_->start_import(targets, keys_file)) {
        notify_file_refused();
        return false;
    }
    state_.maintenance_busy = true;
    state_.dlc = dlc_workflow_->snapshot();
    return true;
}

void LauncherController::request_cancel_dlc() {
    if (!dlc_workflow_) return;
    dlc_workflow_->request_cancel();
    state_.dlc = dlc_workflow_->snapshot();
}

void LauncherController::report_setup_dlc(GameSlot slot, const std::vector<std::string> &packages,
                                          const DlcImportResult &res) {
    if (!dlc_workflow_) return;
    dlc_workflow_->record_result(slot, packages, res);
    notify_dlc_result(slot, res);
}

void LauncherController::notify_dlc_result(GameSlot slot, const DlcImportResult &res) {
    if (res.ok) {
        notifications_.push(ToastKind::Success, std::string("DLC added to ") + slot_display_name(slot),
                            "The game uses it from its next start.");
    } else if (res.cancelled) {
        notifications_.push(ToastKind::Info, "Adding the DLC was cancelled", "The game's files were not changed.");
    } else {
        notifications_.push(ToastKind::Error, "Could not add the DLC",
                            res.message.empty() ? "The DLC couldn't be added." : res.message);
    }
}

void LauncherController::open_confirm_delete_files(GameSlot slot) {
    if (is_exclusive_action_blocked()) {
        return;
    }
    state_.confirm_modal = PendingConfirmModal{};
    state_.confirm_modal.kind = PendingConfirmKind::DeleteGameFiles;
    state_.confirm_modal.target_slot = slot;
    state_.confirm_modal.open_requested = true;
}

void LauncherController::open_confirm_clear_cache(GameSlot slot) {
    if (is_exclusive_action_blocked()) {
        return;
    }
    state_.confirm_modal = PendingConfirmModal{};
    state_.confirm_modal.kind = PendingConfirmKind::ClearBuildCache;
    state_.confirm_modal.target_slot = slot;
    state_.confirm_modal.open_requested = true;
}

void LauncherController::open_confirm_restore_backup(GameSlot slot, const std::string &backup_dir,
                                                     const std::string &backup_label) {
    if (backup_dir.empty() || is_exclusive_action_blocked()) {
        return;
    }
    state_.confirm_modal = PendingConfirmModal{};
    state_.confirm_modal.kind = PendingConfirmKind::RestoreBackup;
    state_.confirm_modal.target_slot = slot;
    state_.confirm_modal.target_path = backup_dir;
    state_.confirm_modal.target_label = backup_label;
    state_.confirm_modal.open_requested = true;
}

void LauncherController::open_confirm_new_game(GameSlot slot) {
    if (is_exclusive_action_blocked()) return;
    state_.confirm_modal = PendingConfirmModal{};
    state_.confirm_modal.kind = PendingConfirmKind::NewGame;
    state_.confirm_modal.target_slot = slot;
    state_.confirm_modal.open_requested = true;
}

void LauncherController::clear_confirm_open_flag() {
    state_.confirm_modal.open_requested = false;
}

void LauncherController::cancel_pending_modal() {
    if (state_.confirm_modal.kind == PendingConfirmKind::FirmwareTip && hooks_.firmware_tip_seen) hooks_.firmware_tip_seen();
    state_.confirm_modal = PendingConfirmModal{};
}

void LauncherController::confirm_pending_modal() {
    const PendingConfirmKind kind = state_.confirm_modal.kind;
    const GameSlot slot = state_.confirm_modal.target_slot;
    const std::string target_path = state_.confirm_modal.target_path;
    state_.confirm_modal = PendingConfirmModal{};

    if (kind == PendingConfirmKind::FirmwareTip) {
        if (hooks_.firmware_tip_seen) hooks_.firmware_tip_seen();
        navigate_to(NavSection::Games);  // (where the button is, and how the import goes)
        set_games_subtab(GamesSubTab::Installations);
        request_add_firmware();
        return;
    }
    if (kind == PendingConfirmKind::InstallUpdate) {
        if (updater_) updater_->start_install();
        return;
    }
    if (kind == PendingConfirmKind::QuitLauncher) {
        state_.quit_requested = true;
        return;
    }

    if (kind == PendingConfirmKind::RestoreBackup || kind == PendingConfirmKind::NewGame) {
        if (is_exclusive_action_blocked()) {
            notifications_.push(ToastKind::Warning, "Operation already running",
                                "Wait for the current save or build operation to finish first.");
            return;
        }
        const bool restore = kind == PendingConfirmKind::RestoreBackup;
        if (!save_workflow_ || (restore && target_path.empty())) return;
        if (restore ? save_workflow_->start_restore(slot, target_path) : save_workflow_->start_new_game(slot)) {
            state_.save_op_busy = true;
        } else {
            notifications_.push(ToastKind::Warning, "Save operation already running",
                                "Wait for the current save operation to finish first.");
        }
        return;
    }

    if (is_exclusive_action_blocked()) {
        notifications_.push(ToastKind::Warning, "Maintenance already running",
                            "Wait for the current file or save operation to finish first.");
        return;
    }

    const int idx = slot_index(slot);
    const std::string dir = state_.games[idx].install_dir;

    if (kind == PendingConfirmKind::DeleteGameFiles) {
        if (!hooks_.delete_game_files || dir.empty()) return;
        if (dlc_workflow_) dlc_workflow_->clear_result(slot);
        size_caches_[0].set_suspended(true);
        size_caches_[1].set_suspended(true);
        auto fn = hooks_.delete_game_files;
        const bool started = jobs_.start("delete_game_files", [this, fn, slot, dir, idx](const JobContext &) -> JobResult {
            std::string err;
            if (fn(dir, err)) {
                size_caches_[idx].invalidate();
                notifications_.push(ToastKind::Success,
                                    std::string("Deleted ") + slot_display_name(slot) + " game files",
                                    "Your saves, mods, and settings were preserved.");
                refresh_pending_.store(true, std::memory_order_release);
                return {true, false, ""};
            }
            notifications_.push(ToastKind::Error, "Could not delete game files",
                                err.empty() ? "Refused to remove game directory." : err);
            refresh_pending_.store(true, std::memory_order_release);
            return {false, false, err};
        });
        if (started) {
            state_.maintenance_busy = true;
        } else {
            notifications_.push(ToastKind::Warning, "Operation already in progress",
                                "Could not start file deletion right now.");
        }
    } else if (kind == PendingConfirmKind::ClearBuildCache) {
        if (!hooks_.clear_build_cache || dir.empty()) return;
        size_caches_[0].set_suspended(true);
        size_caches_[1].set_suspended(true);
        auto fn = hooks_.clear_build_cache;
        const bool started = jobs_.start("clear_build_cache", [this, fn, slot, dir, idx](const JobContext &) -> JobResult {
            std::string err;
            if (fn(dir, err)) {
                size_caches_[idx].invalidate();
                notifications_.push(ToastKind::Success, "Build cache cleared",
                                    std::string("Next ") + slot_short_name(slot) + " build will compile fresh objects.");
                refresh_pending_.store(true, std::memory_order_release);
                return {true, false, ""};
            }
            notifications_.push(ToastKind::Error, "Could not clear build cache", err);
            refresh_pending_.store(true, std::memory_order_release);
            return {false, false, err};
        });
        if (started) {
            state_.maintenance_busy = true;
        } else {
            notifications_.push(ToastKind::Warning, "Operation already in progress",
                                "Could not clear the build cache right now.");
        }
    }
}

void LauncherController::set_saves_slot(GameSlot slot) {
    // Independent slot selection for Saves & Backups: never changes active Play game.
    state_.saves_slot = slot;
}

void LauncherController::request_choose_save_import(GameSlot slot) {
    if (is_exclusive_action_blocked()) return;
    if (hooks_.open_save_import_picker) hooks_.open_save_import_picker(slot);
}

void LauncherController::request_choose_save_export(GameSlot slot) {
    if (is_exclusive_action_blocked()) return;
    if (hooks_.open_save_export_picker) hooks_.open_save_export_picker(slot);
}

bool LauncherController::request_import_save(GameSlot slot, const std::string &source_path) {
    if (!save_workflow_ || source_path.empty()) return false;
    if (!is_exclusive_action_blocked() && save_workflow_->start_import(slot, source_path)) {
        state_.save_op_busy = true;
        return true;
    }
    notify_file_refused();
    return false;
}

bool LauncherController::request_export_save(GameSlot slot, const std::string &out_zip_path) {
    if (!save_workflow_ || out_zip_path.empty()) return false;
    if (!is_exclusive_action_blocked() && save_workflow_->start_export(slot, out_zip_path)) {
        state_.save_op_busy = true;
        return true;
    }
    notify_file_refused();
    return false;
}

void LauncherController::request_open_save_folder(GameSlot slot) {
    const std::string &sr = state_.saves[slot_index(slot)].save_root;
    if (!sr.empty() && hooks_.reveal_folder) {
        hooks_.reveal_folder(sr);
    }
}

void LauncherController::request_choose_fonts() {
    if (hooks_.open_font_picker) hooks_.open_font_picker();
}

void LauncherController::request_import_fonts(const std::vector<std::string> &paths) {
    if (paths.empty()) return;
    FontImportResult res = hooks_.import_fonts ? hooks_.import_fonts(paths) : font_store_import(paths, "fonts");
    state_.font_status = hooks_.probe_fonts ? hooks_.probe_fonts() : font_store_status("fonts");
    if (res.imported > 0) {
        notifications_.push(ToastKind::Success, "Game fonts imported",
                            "Imported fonts will be used on the next game start.");
    } else if (res.failed > 0) {
        notifications_.push(ToastKind::Error, "Could not import fonts",
                            "Check file permissions and try again.");
    } else {
        notifications_.push(ToastKind::Warning, "No Nintendo fonts recognized",
                            "Select nintendo_udsg-r_std_003.bfttf or nintendo_ext_003.bfttf (.ttf also supported).");
    }
}

void LauncherController::request_remove_fonts() {
    const int removed = hooks_.remove_fonts ? hooks_.remove_fonts() : font_store_remove_all("fonts");
    state_.font_status = hooks_.probe_fonts ? hooks_.probe_fonts() : font_store_status("fonts");
    if (removed > 0) {
        notifications_.push(ToastKind::Info, "Substitute font restored",
                            "Imported Nintendo fonts were removed from fonts/.");
    }
}

bool LauncherController::request_add_firmware() {
    if (is_exclusive_action_blocked()) return false;
    bool needs_keys;
    {
        std::lock_guard<std::mutex> lk(firmware_mu_);
        needs_keys = firmware_.needs_keys;
    }
    const auto &open = needs_keys ? hooks_.open_firmware_keys_picker : hooks_.open_firmware_picker;
    if (!open) return false;
    open();
    return true;
}

bool LauncherController::request_import_firmware(const std::string &package) {
    return start_firmware_import(package, "");
}

bool LauncherController::request_import_firmware_keys(const std::string &keys_file) {
    std::string package;
    {
        std::lock_guard<std::mutex> lk(firmware_mu_);
        package = firmware_.package;
    }
    return !keys_file.empty() && start_firmware_import(package, keys_file);
}

bool LauncherController::start_firmware_import(const std::string &package, const std::string &keys_file) {
    if (package.empty() || !hooks_.import_firmware || is_exclusive_action_blocked()) return false;
    {
        std::lock_guard<std::mutex> lk(firmware_mu_);
        if (firmware_.busy) return false;
        firmware_ = FirmwareState{};
        firmware_.busy = true;
        firmware_.package = package;
        state_.firmware = firmware_;
    }
    auto task = [this, package, keys_file](const JobContext &ctx) -> JobResult {
        DlcImportResult res;
        try {
            res = hooks_.import_firmware(package, keys_file, ctx);
        } catch (const std::exception &ex) {
            log_err("[launcher] firmware import failed: %s\n", ex.what());
            res = DlcImportResult{};
            res.message = "The firmware fonts couldn't be imported.";
        }
        {
            std::lock_guard<std::mutex> lk(firmware_mu_);
            firmware_.busy = false;
            firmware_.failed = !res.ok && !ctx.is_cancelled();
            firmware_.needs_keys = !res.ok && res.needs_keys;
            firmware_.message = firmware_.failed ? res.message : "";
        }
        if (res.ok) {
            notifications_.push(ToastKind::Success, "Game fonts imported",
                                "Imported fonts will be used on the next game start.");
        } else if (!ctx.is_cancelled()) {
            notifications_.push(ToastKind::Error, "Could not import fonts", res.message);
        }
        refresh_pending_.store(true, std::memory_order_release);
        return {res.ok, ctx.is_cancelled(), res.message};
    };
    if (!jobs_.start(kFirmwareJobKey, std::move(task))) {
        std::lock_guard<std::mutex> lk(firmware_mu_);
        firmware_.busy = false;
        return false;
    }
    state_.maintenance_busy = true;
    return true;
}

void LauncherController::request_open_game_folder(GameSlot slot) {
    const std::string &dir = state_.games[slot_index(slot)].install_dir;
    if (!dir.empty() && hooks_.reveal_folder) {
        hooks_.reveal_folder(dir);
    }
}

void LauncherController::request_open_data_folder() {
    if (!state_.data_root.empty() && hooks_.reveal_folder) {
        hooks_.reveal_folder(state_.data_root);
    }
}

// (a file dropped or picked while something else runs isn't kept for later: the player is told to give it again)
void LauncherController::notify_file_refused() {
    notifications_.push(ToastKind::Warning, "Operation already running",
                        "The file was not used. Try again when the current operation finishes.");
}

void LauncherController::handle_file_drop(const std::string &path, bool is_directory_or_nup) {
    if (path.empty()) return;
    if (is_globally_busy()) {
        notify_file_refused();
        return;
    }
    if (state_.active_section == NavSection::Tools && state_.tools_tab == ToolsSubTab::Mods) {
        if (hooks_.handle_mod_drop) hooks_.handle_mod_drop(path);
        return;
    }
    if (state_.active_section == NavSection::Games && state_.games_tab == GamesSubTab::Saves) {
        if (hooks_.save_hooks.resolve_save_root) {
            request_import_save(state_.saves_slot, path);
        } else if (hooks_.handle_save_drop) {
            hooks_.handle_save_drop(path);
        }
        return;
    }
    if ((state_.active_section == NavSection::Home ||
         (state_.active_section == NavSection::Games && state_.games_tab == GamesSubTab::Installations)) &&
        !state_.build.busy) {
        std::string src = path;
        if (!is_directory_or_nup) {
            const size_t slash = path.find_last_of("/\\");
            if (slash != std::string::npos) src = path.substr(0, slash);
        }
        set_setup_source_dir(src);
    }
}

bool LauncherController::can_play(GameSlot slot) const {
    if (is_exclusive_action_blocked()) {
        return false;
    }
    if (state_.restart_requested || state_.exit_for_updater_requested) return false;
    if (state_.update_recovery_blocked) return false;
    return state_.games[slot_index(slot)].readiness == GameReadiness::Ready;
}

bool LauncherController::request_play() {
    return can_play(state_.active_game);
}

void LauncherController::set_plugin_preparing(bool busy, const std::string &mod_name) {
    state_.plugin_preparing = busy;
    state_.plugin_mod_name = busy ? mod_name : std::string{};
}

bool LauncherController::request_update_recovery() {
    if (!updater_) return false;
    if (updater_->launch_windows_recovery_and_exit_ready()) {
        // Defer clean teardown + updater_shutdown() + exit(0) until after render_host.end_frame().
        state_.exit_for_updater_requested = true;
        return true;
    }
    notifications_.push(ToastKind::Error, "Update recovery failed",
                        "Restore .PokeV-Recomp.update.bak manually or reinstall.");
    return false;
}

void LauncherController::request_check_updates() {
    if (!updater_) return;
    updater_->start_check(true);
}

void LauncherController::open_confirm_install_update() {
    if (!updater_ || state_.update_suppressed) return;
    state_.confirm_modal = PendingConfirmModal{};
    state_.confirm_modal.kind = PendingConfirmKind::InstallUpdate;
    state_.confirm_modal.open_requested = true;
}

void LauncherController::request_cancel_update_download() {
    if (!updater_) return;
    updater_->cancel_install();
}

bool LauncherController::request_apply_staged_update() {
    if (!updater_) return false;
    if (dlc_workflow_ && dlc_workflow_->is_busy()) {  // (it restarts the launcher, which would cut the import short)
        notifications_.push(ToastKind::Warning, "Operation already running",
                            "Wait for the current file or save operation to finish first.");
        return false;
    }
    if (updater_->launch_external_apply_and_exit_ready()) {
        // Defer clean GPU/controller teardown + updater_shutdown() + exit(0) until after end_frame().
        state_.exit_for_updater_requested = true;
        return true;
    }
    notifications_.push(ToastKind::Error, "Could not launch updater",
                        "Please update manually from the GitHub Releases page.");
    return false;
}

std::vector<UpdaterMdBlock> LauncherController::parse_update_markdown(const std::string &md) const {
    if (!updater_) return {};
    return updater_->parse_markdown(md);
}

void LauncherController::request_copy_diagnostics_report(bool redact_paths) {
    if (hooks_.probe_diagnostics) {
        state_.diagnostics = hooks_.probe_diagnostics(state_.active_game);
        state_.diagnostics.recovery_blocked = state_.update_recovery_blocked;
    }
    std::string report = diagnostics_format_report(state_.diagnostics, redact_paths);
    if (hooks_.copy_to_clipboard) {
        hooks_.copy_to_clipboard(report);
        notifications_.push(ToastKind::Success, "Diagnostics copied",
                            redact_paths ? "System summary copied (personal folder paths redacted)."
                                         : "System summary copied to clipboard.");
    }
}

void LauncherController::request_open_logs_folder() {
    if (hooks_.reveal_file) {
        const std::string log_path = latest_game_log_path();
        if (!log_path.empty()) {
            hooks_.reveal_file(log_path);
            return;
        }
    }
    if (!hooks_.reveal_folder) return;
    if (state_.data_root.empty()) {
        hooks_.reveal_folder("logs");
        return;
    }
    const bool slash = (state_.data_root.back() == '/' || state_.data_root.back() == '\\');
    hooks_.reveal_folder(slash ? (state_.data_root + "logs") : (state_.data_root + "/logs"));
}

void LauncherController::request_open_url(const std::string &url) {
    if (!url.empty() && hooks_.open_url) hooks_.open_url(url);
}

std::string LauncherController::latest_game_log_path() const {
    return diagnostics_find_latest_game_log(state_.data_root);
}

std::vector<std::string> LauncherController::read_recent_log_lines(size_t max_lines) const {
    const std::string path = latest_game_log_path();
    return path.empty() ? std::vector<std::string>{} : diagnostics_read_log_tail(path, max_lines);
}

void LauncherController::consume_focus_play_request() {
    state_.focus_play_requested = false;
}

bool LauncherController::consume_exit_for_updater_request() {
    const bool req = state_.exit_for_updater_requested;
    state_.exit_for_updater_requested = false;
    return req;
}

bool LauncherController::consume_restart_request() {
    const bool req = state_.restart_requested;
    state_.restart_requested = false;
    return req;
}

}  // namespace launcher
