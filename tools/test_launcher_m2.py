#!/usr/bin/env python3
"""Headless C++17 unit, isolation, concurrency & sanitizer test suite for Milestone 2 / 2.5 launcher architecture:
- All 9 Gameplay Profile & Scarlet/Violet isolation scenarios (Vanilla / Complete Edition / Custom,
  Scarlet-only / Violet-only / Both / None compatibility, H1 cross-slot CE->Custom preservation,
  H2 incompatible toggle rejection, H3 is_non_vanilla vs is_modified, H4 BOM/version/duplicate/zero-leak recovery)
- Save-file immutability canary check (save/save_0/main & save/scarlet/save_0/main byte-for-byte & mtime untouched)
- C7 EnhancementDescriptor value-lifetime ASan regression test (survives vector reallocation)
- C5/C6 Deferred Windows update recovery & post-reboot slot switch restart gating
- H5 BuildWorkflow::update_step() post-finish guard
- H7 Async delete/cache-clear maintenance_busy gating & FileSizeCache suspension
- H8 FileSizeCache stop -> reset restart lifecycle
- H12 JobRunner concurrent start/shutdown stress test & uninitialized LauncherController destruction
- C1 & C2 Direct reproducer tests compiled against REAL runtime/nvn/vulkan/imgui_glue.cpp (context-scoped
  ownership & between-frame deferred retirement)

Runs under standard -O2 -Wall -Wextra -Werror, ASan+UBSan, and ThreadSanitizer (Linux/macOS; standard on Windows).
"""
import io
import os
import re
import shlex
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

HARNESS_CPP = r'''
#include "launcher/app/cheat_workflow.h"
#include "launcher/app/launcher_controller.h"
#include "launcher/app/plugin_prep.h"
#include "launcher/infra/install_location.h"
#include "launcher/app/pokemon_workflow.h"
#include "launcher/domain/gameplay_profile.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace launcher;

namespace launcher {
std::string sanitize_zaimport_error(const std::string &line) {
    if (line.rfind("error: ", 0) == 0) return line.substr(7);
    return line.empty() ? std::string("unknown error") : line;
}
}  // namespace launcher

class MockUpdater final : public IUpdaterService {
public:
    bool suppressed = false;
    bool recovery_blocked = false;
    bool recovery_ok = true;
    bool apply_ok = true;
    int shutdown_calls = 0;
    int check_calls = 0;
    int install_calls = 0;
    int cancel_calls = 0;
    UpdaterSnapshot snap{};

    void configure(const char *, const char *, bool, bool) override {}
    bool is_suppressed_by_launcher() const override { return suppressed; }
    void start_check(bool) override { check_calls++; }
    void start_install() override { install_calls++; }
    void cancel_install() override { cancel_calls++; }
    bool launch_external_apply_and_exit_ready() override { return apply_ok; }
    bool is_recovery_blocked() const override { return recovery_blocked; }
    bool launch_windows_recovery_and_exit_ready() override { return recovery_ok; }
    void shutdown() override { shutdown_calls++; }
    UpdaterSnapshot snapshot() const override { return snap; }
    std::vector<UpdaterMdBlock> parse_markdown(const std::string &) const override { return {}; }
};

static std::string read_bytes(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    assert(f.is_open());
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

static void write_bytes(const fs::path &p, const std::string &data) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    assert(f.is_open());
    f.write(data.data(), static_cast<std::streamsize>(data.size()));
    assert(f.good());
}

static void test_gameplay_profiles_all_scenarios(const fs::path &tmp) {
    // 1. Default registry starts empty; H3 separates is_non_vanilla from is_modified
    EnhancementRegistry empty_reg;
    assert(empty_reg.empty());
    assert(empty_reg.size() == 0);

    GameplayProfileConfig cfg;
    assert(cfg.active_profile == GameplayProfileKind::Vanilla);
    auto r0 = resolve_gameplay_profile(cfg, empty_reg, GameSlot::Violet);
    assert(!r0.is_non_vanilla);
    assert(!r0.is_modified);
    assert(r0.registered_count == 0);
    assert(r0.effective_count == 0);

    select_gameplay_profile(cfg, GameplayProfileKind::CompleteEdition);
    auto r0_ce = resolve_gameplay_profile(cfg, empty_reg, GameSlot::Violet);
    assert(r0_ce.is_non_vanilla);
    assert(!r0_ce.is_modified);  // H3: 0 enhancements registered -> gameplay not modified
    assert(r0_ce.effective_count == 0);
    select_gameplay_profile(cfg, GameplayProfileKind::Vanilla);

    // 2. Register synthetic enhancements covering Both, Violet-only, Scarlet-only, and None
    EnhancementRegistry reg;
    assert(!reg.register_enhancement({"", "Bad", "empty id"}));
    assert(!reg.register_enhancement({"bad id!", "Bad", "invalid chars"}));
    assert(reg.register_enhancement({
        "both-unified", "Unified Encounters", "Applies to both Violet and Scarlet.",
        EnhancementCategory::Encounters, GameCompatibility::Both, true, true}));
    assert(reg.register_enhancement({
        "violet-only-ce", "Violet Complete Hook", "Only applies to Violet.",
        EnhancementCategory::World, GameCompatibility::Violet, true, true}));
    assert(reg.register_enhancement({
        "scarlet-only-ce", "Scarlet Complete Hook", "Only applies to Scarlet.",
        EnhancementCategory::World, GameCompatibility::Scarlet, true, true}));
    assert(reg.register_enhancement({
        "scarlet-only-opt", "Scarlet Optional Hook", "Optional Scarlet enhancement.",
        EnhancementCategory::QualityOfLife, GameCompatibility::Scarlet, false, true}));
    assert(reg.register_enhancement({
        "violet-only-opt", "Violet Optional Hook", "Optional Violet enhancement.",
        EnhancementCategory::QualityOfLife, GameCompatibility::Violet, false, true}));
    assert(reg.register_enhancement({
        "none-compat", "Unsupported Hook", "Compatible with neither slot.",
        EnhancementCategory::Battle, GameCompatibility::None, false, true}));
    assert(!reg.register_enhancement({"both-unified", "Dup", "Dup"}));
    assert(reg.size() == 6);

    // 3. Complete Edition compatibility resolution on both slots
    select_gameplay_profile(cfg, GameplayProfileKind::CompleteEdition);
    auto rv_ce = resolve_gameplay_profile(cfg, reg, GameSlot::Violet);
    assert(rv_ce.is_non_vanilla && rv_ce.is_modified);
    assert(rv_ce.effective_count == 2);              // both-unified + violet-only-ce
    assert(rv_ce.incompatible_selected_count == 1);  // scarlet-only-ce

    auto rs_ce = resolve_gameplay_profile(cfg, reg, GameSlot::Scarlet);
    assert(rs_ce.is_non_vanilla && rs_ce.is_modified);
    assert(rs_ce.effective_count == 2);              // both-unified + scarlet-only-ce
    assert(rs_ce.incompatible_selected_count == 1);  // violet-only-ce

    // 4. H2: Incompatible & GameCompatibility::None enabling is strictly rejected before mutating cfg
    GameplayProfileConfig h2_cfg = cfg;
    assert(!set_custom_enhancement_enabled(h2_cfg, reg, GameSlot::Scarlet, "violet-only-opt", true));
    assert(h2_cfg.active_profile == GameplayProfileKind::CompleteEdition);  // Unmutated!
    assert(!set_custom_enhancement_enabled(h2_cfg, reg, GameSlot::Violet, "scarlet-only-opt", true));
    assert(!set_custom_enhancement_enabled(h2_cfg, reg, GameSlot::Violet, "none-compat", true));
    assert(!set_custom_enhancement_enabled(h2_cfg, reg, GameSlot::Scarlet, "none-compat", true));
    assert(h2_cfg.active_profile == GameplayProfileKind::CompleteEdition);

    // 5. H1: CompleteEdition -> Custom on Scarlet MUST preserve violet-only-ce (cross-slot preset item)
    assert(set_custom_enhancement_enabled(cfg, reg, GameSlot::Scarlet, "scarlet-only-opt", true));
    assert(cfg.active_profile == GameplayProfileKind::Custom);
    auto rs_custom = resolve_gameplay_profile(cfg, reg, GameSlot::Scarlet);
    assert(rs_custom.effective_count == 3);          // both-unified + scarlet-only-ce + scarlet-only-opt
    assert(rs_custom.incompatible_selected_count == 1);  // violet-only-ce preserved!
    auto rv_custom = resolve_gameplay_profile(cfg, reg, GameSlot::Violet);
    assert(rv_custom.effective_count == 2);          // both-unified + violet-only-ce preserved!
    assert(rv_custom.incompatible_selected_count == 2);  // scarlet-only-ce + scarlet-only-opt

    // 6. Custom -> Vanilla -> Custom lossless preservation
    select_gameplay_profile(cfg, GameplayProfileKind::Vanilla);
    assert(!resolve_gameplay_profile(cfg, reg, GameSlot::Scarlet).is_modified);
    assert(resolve_gameplay_profile(cfg, reg, GameSlot::Violet).effective_count == 0);
    select_gameplay_profile(cfg, GameplayProfileKind::Custom);
    assert(resolve_gameplay_profile(cfg, reg, GameSlot::Scarlet).effective_count == 3);
    assert(resolve_gameplay_profile(cfg, reg, GameSlot::Violet).effective_count == 2);

    // 7. Custom -> Complete Edition -> Custom lossless preservation
    select_gameplay_profile(cfg, GameplayProfileKind::CompleteEdition);
    assert(resolve_gameplay_profile(cfg, reg, GameSlot::Scarlet).effective_count == 2);
    select_gameplay_profile(cfg, GameplayProfileKind::Custom);
    assert(resolve_gameplay_profile(cfg, reg, GameSlot::Scarlet).effective_count == 3);
    assert(resolve_gameplay_profile(cfg, reg, GameSlot::Violet).effective_count == 2);

    // 8. C8 & H4: Atomic persistence, non-ASCII UTF-8 directory, BOM, CRLF, bad version, duplicate key, zero partial-state leak
    fs::path utf8_dir = tmp / fs::u8path("pok\xc3\xa9_profiles");
    fs::create_directories(utf8_dir);
    fs::path ini_path = utf8_dir / "gameplay_profiles.ini";
    std::string err;
    assert(save_gameplay_profile_file(ini_path.u8string(), cfg, &err));
    assert(fs::exists(ini_path));
    assert(!fs::exists(fs::u8path(ini_path.u8string() + ".tmp")));

    GameplayProfileConfig loaded;
    assert(load_gameplay_profile_file_status(ini_path.u8string(), loaded) == ProfileLoadStatus::Ok);
    assert(loaded.active_profile == GameplayProfileKind::Custom);
    assert(loaded.custom_enabled_ids.size() == 4);

    // UTF-8 BOM + CRLF must parse cleanly
    GameplayProfileConfig bom_cfg;
    assert(parse_gameplay_profile_ini(
        "\xEF\xBB\xBFversion = 1\r\nprofile = complete_edition\r\ncustom_enabled = both-unified\r\n", bom_cfg));
    assert(bom_cfg.active_profile == GameplayProfileKind::CompleteEdition);
    assert(bom_cfg.custom_enabled_ids.size() == 1);

    // Unsupported version rejected with complete reset (zero partial-state leak)
    GameplayProfileConfig bad_ver;
    bad_ver.active_profile = GameplayProfileKind::Custom;
    bad_ver.custom_enabled_ids = {"stale-id"};
    assert(!parse_gameplay_profile_ini("version = 99\nprofile = custom\ncustom_enabled = both-unified\n", bad_ver));
    assert(bad_ver.active_profile == GameplayProfileKind::Vanilla);
    assert(bad_ver.custom_enabled_ids.empty());

    // Invalid profile MUST NOT leak custom_enabled_ids
    GameplayProfileConfig bad_prof;
    assert(!parse_gameplay_profile_ini("version = 1\nprofile = CORRUPT\ncustom_enabled = both-unified\n", bad_prof));
    assert(bad_prof.active_profile == GameplayProfileKind::Vanilla);
    assert(bad_prof.custom_enabled_ids.empty());

    // Duplicate corrupt profile invalidates earlier valid profile
    GameplayProfileConfig dup_prof;
    assert(!parse_gameplay_profile_ini("version = 1\nprofile = complete_edition\nprofile = CORRUPT\n", dup_prof));
    assert(dup_prof.active_profile == GameplayProfileKind::Vanilla);
    assert(dup_prof.custom_enabled_ids.empty());

    // 0-byte & truncated files report CorruptFallback and reset cleanly
    fs::path empty_ini = tmp / "empty.ini";
    write_bytes(empty_ini, "");
    GameplayProfileConfig empty_out;
    assert(load_gameplay_profile_file_status(empty_ini.u8string(), empty_out) == ProfileLoadStatus::CorruptFallback);
    assert(empty_out.active_profile == GameplayProfileKind::Vanilla);

    fs::path trunc_ini = tmp / "trunc.ini";
    write_bytes(trunc_ini, "version = 1\nprofile = cus");
    GameplayProfileConfig trunc_out;
    assert(load_gameplay_profile_file_status(trunc_ini.u8string(), trunc_out) == ProfileLoadStatus::CorruptFallback);
    assert(trunc_out.active_profile == GameplayProfileKind::Vanilla);

    // Missing file reports NotFound (no false corruption warning on first run)
    GameplayProfileConfig missing_out;
    assert(load_gameplay_profile_file_status((tmp / "no_such_profiles.ini").u8string(), missing_out) ==
           ProfileLoadStatus::NotFound);
}

static void test_controller_save_isolation_c7_and_workflows(const fs::path &tmp) {
    fs::path data_root = tmp / "data_root";
    fs::path violet_dir = data_root / "extracted";
    fs::path scarlet_dir = data_root / "games" / "scarlet";
    fs::path violet_save = data_root / "save" / "save_0" / "main";
    fs::path scarlet_save = data_root / "save" / "scarlet" / "save_0" / "main";
    fs::create_directories(violet_dir);
    fs::create_directories(scarlet_dir);

    const std::string violet_canary = "VIOLET_SAVE_CANARY_BYTES_0123456789";
    const std::string scarlet_canary = "SCARLET_SAVE_CANARY_BYTES_9876543210";
    write_bytes(violet_save, violet_canary);
    write_bytes(scarlet_save, scarlet_canary);
    const auto violet_mtime_before = fs::last_write_time(violet_save);
    const auto scarlet_mtime_before = fs::last_write_time(scarlet_save);

    write_bytes(violet_dir / "romfs.bin", std::string(4096, 'V'));

    // H12: Destroying an uninitialized LauncherController must be safe
    {
        LauncherBackendHooks empty_hooks;
        LauncherController uninit_ctrl(std::move(empty_hooks), nullptr);
    }

    MockUpdater updater;
    updater.snap.state = UPD_CHK_UP_TO_DATE;

    std::atomic<int> persisted_slot{0};
    std::atomic<int> persisted_lang{0};
    std::atomic<int> remove_lib_calls{0};
    std::atomic<int> import_calls{0};
    std::atomic<int> compile_calls{0};
    std::atomic<int> delete_calls{0};
    std::atomic<int> cache_clear_calls{0};
    std::string last_mod_drop;
    std::string last_save_drop;
    std::atomic<bool> block_compile{false};
    std::atomic<bool> block_delete{false};
    std::atomic<bool> release_delete{false};
    std::atomic<bool> fail_delete{false};
    std::atomic<bool> violet_ready{true};

    auto make_hooks = [&]() {
        LauncherBackendHooks hooks;
        hooks.probe_installation = [&](GameSlot s) {
            GameInstallation gi;
            gi.slot = s;
            gi.install_dir = (s == GameSlot::Violet) ? violet_dir.u8string() : scarlet_dir.u8string();
            if (s == GameSlot::Violet) {
                gi.readiness = violet_ready.load() ? GameReadiness::Ready : GameReadiness::NotInstalled;
                gi.version = violet_ready.load() ? "4.0.0" : "";
                gi.has_dlc = violet_ready.load();
                gi.dlc_count = violet_ready.load() ? 2 : 0;
                gi.build_cache_present = true;
            } else {
                gi.readiness = GameReadiness::NotInstalled;
            }
            return gi;
        };
        hooks.probe_save = [&](GameSlot s) {
            SaveSummary ss;
            ss.slot = s;
            ss.save_root = slot_default_save_root(s);
            ss.exists = true;
            ss.mtime = 1735000000;
            return ss;
        };
        hooks.load_party = [&](GameSlot s) {
            std::vector<PartyMon> p;
            if (s == GameSlot::Violet) {
                PartyMon m;
                m.species = 1008;
                m.level = 82;
                m.name = "Miraidon";
                p.push_back(m);
            }
            return p;
        };
        hooks.probe_session_summary = [](int active_mods[2], int &total, bool &bt, bool &fps60) {
            active_mods[0] = 3;
            active_mods[1] = 1;
            total = 4;
            bt = false;
            fps60 = true;
        };
        hooks.persist_active_game = [&](GameSlot s) { persisted_slot.store(slot_to_active_game_setting(s)); };
        hooks.persist_ui_language = [&](int l) { persisted_lang.store(l); };
        hooks.handle_mod_drop = [&](const std::string &p) { last_mod_drop = p; };
        hooks.handle_save_drop = [&](const std::string &p) { last_save_drop = p; };
        hooks.build_hooks.remove_gamelib = [&](const std::string &, std::string &) {
            remove_lib_calls.fetch_add(1);
            return true;
        };
        hooks.build_hooks.import_files = [&](const std::string &, const std::string &, const JobContext &,
                                             SetupFailure &, std::string &) {
            import_calls.fetch_add(1);
            return true;
        };
        hooks.build_hooks.compile_code = [&](const std::string &, const JobContext &ctx,
                                             SetupFailure &, std::string &) {
            compile_calls.fetch_add(1);
            if (block_compile.load()) {
                for (int i = 0; i < 200 && !ctx.is_cancelled(); i++) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                return !ctx.is_cancelled();
            }
            return true;
        };
        hooks.delete_game_files = [&](const std::string &, std::string &err) {
            delete_calls.fetch_add(1);
            if (block_delete.load()) {
                for (int i = 0; i < 400 && !release_delete.load(); i++) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
            }
            if (fail_delete.load()) {
                err = "Permission denied";
                return false;
            }
            violet_ready.store(false);
            return true;
        };
        hooks.clear_build_cache = [&](const std::string &, std::string &) {
            cache_clear_calls.fetch_add(1);
            return true;
        };
        return hooks;
    };

    // Seed corrupt gameplay_profiles.ini first to verify H4 startup warning toast
    write_bytes(data_root / "gameplay_profiles.ini", "version = 1\nprofile = BROKEN\ncustom_enabled = a\n");

    {
        LauncherController ctrl(make_hooks(), &updater);
        assert(ctrl.register_enhancement({
            "both-seed", "Unified Encounters", "Both versions.",
            EnhancementCategory::Encounters, GameCompatibility::Both, true, true}));
        ctrl.initialize("v0.25.0", data_root.u8string(), "Vulkan", GameSlot::Violet, 0, false);

        // H4: Corrupt INI triggered fallback to Vanilla + Warning toast
        assert(ctrl.state().gameplay_profile.active_profile == GameplayProfileKind::Vanilla);
        assert(ctrl.state().gameplay_profile.custom_enabled_ids.empty());
        {
            auto ts = ctrl.notifications().snapshot();
            assert(!ts.empty() && ts.back().kind == ToastKind::Warning);
        }

        // C7 REPRODUCER (previously crashed under ASan with heap-use-after-free):
        // Hold a copy of resolved_profile[0] and register 64 more enhancements after initialize(),
        // forcing multiple std::vector reallocations inside EnhancementRegistry.
        auto snap_before = ctrl.state().resolved_profile[0];
        for (int i = 0; i < 64; i++) {
            std::string id = "extra-enh-" + std::to_string(i);
            assert(ctrl.register_enhancement({
                id, "Extra " + std::to_string(i), "Desc",
                EnhancementCategory::QualityOfLife,
                (i % 2 == 0) ? GameCompatibility::Violet : GameCompatibility::Scarlet,
                false, true}));
        }
        // Both previous snapshot AND live state_.resolved_profile must be completely valid (value semantics).
        assert(snap_before.items.size() == 1);
        assert(snap_before.items[0].descriptor.id == "both-seed");
        assert(ctrl.state().resolved_profile[0].items.size() == 65);
        assert(ctrl.state().resolved_profile[0].items[0].descriptor.id == "both-seed");

        // Switch to Custom, enable Violet-only & Both enhancements, switch games while Custom is active
        assert(ctrl.toggle_custom_enhancement("both-seed", true));
        assert(ctrl.toggle_custom_enhancement("extra-enh-0", true));   // Violet-only
        assert(!ctrl.toggle_custom_enhancement("extra-enh-1", true));  // Scarlet-only rejected on Violet (H2)
        assert(ctrl.switch_active_game(GameSlot::Scarlet));
        assert(ctrl.state().saves_slot == GameSlot::Scarlet);  // (the Saves page follows the sidebar)
        assert(ctrl.toggle_custom_enhancement("extra-enh-1", true));   // Allowed on Scarlet
        assert(ctrl.state().resolved_profile[0].effective_count == 2); // both-seed + extra-enh-0
        assert(ctrl.state().resolved_profile[1].effective_count == 2); // both-seed + extra-enh-1
        assert(ctrl.switch_active_game(GameSlot::Violet));

        // Update recovery blocker + C5 deferred exit (MUST NOT call updater->shutdown() prematurely!)
        updater.recovery_blocked = true;
        ctrl.tick();
        assert(!ctrl.can_play(GameSlot::Violet));
        assert(ctrl.request_update_recovery());
        assert(updater.shutdown_calls == 0);  // C5: launcher.mm owns teardown after end_frame()
        assert(ctrl.state().exit_for_updater_requested);
        assert(!ctrl.can_play(GameSlot::Violet));
        assert(ctrl.consume_exit_for_updater_request());
        assert(!ctrl.consume_exit_for_updater_request());
        updater.recovery_blocked = false;
        ctrl.tick();
        assert(ctrl.can_play(GameSlot::Violet));

        // H5: Recompile + BuildWorkflow::update_step() post-finish guard
        assert(ctrl.request_recompile(GameSlot::Violet));
        for (int i = 0; i < 200; i++) {
            ctrl.tick();
            if (!ctrl.state().build.busy) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        assert(!ctrl.state().build.busy);
        assert(ctrl.state().build.step == BuildStep::Idle);
        ctrl.build_workflow().update_step(BuildStep::CompilingCode, 0.5f, 0.5, "stale clobber");
        assert(ctrl.build_workflow().snapshot().step == BuildStep::Idle);
        assert(ctrl.build_workflow().snapshot().status_line != "stale clobber");

        // Cancel build + busy navigation guard
        block_compile.store(true);
        assert(ctrl.request_recompile(GameSlot::Violet));
        ctrl.tick();
        assert(ctrl.state().build.busy);
        assert(!ctrl.switch_active_game(GameSlot::Scarlet));
        assert(!ctrl.navigate_to(NavSection::Pokemon));
        assert(!ctrl.navigate_to(NavSection::Settings));
        assert(ctrl.navigate_to(NavSection::Games));
        ctrl.request_cancel_build();
        for (int i = 0; i < 200; i++) {
            ctrl.tick();
            if (!ctrl.state().build.busy) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        assert(!ctrl.state().build.busy && ctrl.state().build.cancelled);
        block_compile.store(false);

        // H7: Async delete sets maintenance_busy immediately & gates Play / Switch / Build / Modals
        ctrl.notifications().clear();
        block_delete.store(true);
        release_delete.store(false);
        fail_delete.store(true);
        ctrl.open_confirm_delete_files(GameSlot::Violet);
        ctrl.confirm_pending_modal();
        assert(ctrl.state().maintenance_busy);
        assert(!ctrl.can_play(GameSlot::Violet));
        assert(!ctrl.switch_active_game(GameSlot::Scarlet));
        assert(!ctrl.request_recompile(GameSlot::Violet));
        release_delete.store(true);
        for (int i = 0; i < 200; i++) {
            ctrl.tick();
            if (!ctrl.state().maintenance_busy) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        assert(!ctrl.state().maintenance_busy);
        assert(violet_ready.load());  // Untouched on failure
        auto toasts = ctrl.notifications().snapshot();
        assert(!toasts.empty() && toasts.back().kind == ToastKind::Error);
        block_delete.store(false);

        // File drop routing
        ctrl.set_tools_subtab(ToolsSubTab::Mods);
        assert(ctrl.navigate_to(NavSection::Tools));
        ctrl.handle_file_drop("/tmp/my_mod.zip", false);
        assert(last_mod_drop == "/tmp/my_mod.zip");

        ctrl.set_games_subtab(GamesSubTab::Saves);
        assert(ctrl.navigate_to(NavSection::Games));
        ctrl.handle_file_drop("/tmp/my_save.zip", false);
        assert(last_save_drop == "/tmp/my_save.zip");

        assert(ctrl.navigate_to(NavSection::Home));
        ctrl.handle_file_drop("/tmp/dumps/game.nsp", false);
        assert(ctrl.state().setup_source_dir == "/tmp/dumps");

        // C6: Post-reboot Scarlet/Violet switch sets deferred restart_requested & blocks Play
        ctrl.mutable_state_for_tests().booted_once = true;
        assert(ctrl.switch_active_game(GameSlot::Scarlet));
        assert(ctrl.state().restart_requested);
        assert(!ctrl.can_play(GameSlot::Violet));
        assert(!ctrl.can_play(GameSlot::Scarlet));
        assert(ctrl.consume_restart_request());
        assert(!ctrl.consume_restart_request());

        ctrl.shutdown();
    }

    // 9. Restarting launcher on same data_root restores saved Custom profile & IDs cleanly
    {
        LauncherController restarted(make_hooks(), &updater);
        assert(restarted.register_enhancement({
            "both-seed", "Unified Encounters", "Both versions.",
            EnhancementCategory::Encounters, GameCompatibility::Both, true, true}));
        assert(restarted.register_enhancement({
            "extra-enh-0", "Extra 0", "Desc",
            EnhancementCategory::QualityOfLife, GameCompatibility::Violet, false, true}));
        assert(restarted.register_enhancement({
            "extra-enh-1", "Extra 1", "Desc",
            EnhancementCategory::QualityOfLife, GameCompatibility::Scarlet, false, true}));
        restarted.initialize("v0.25.0", data_root.u8string(), "Vulkan", GameSlot::Violet, 0, false);

        assert(restarted.state().gameplay_profile.active_profile == GameplayProfileKind::Custom);
        assert(restarted.state().resolved_profile[0].effective_count == 2);
        assert(restarted.state().resolved_profile[1].effective_count == 2);
        restarted.shutdown();
    }

    // Save-file immutability canary verification (Violet & Scarlet completely untouched)
    assert(read_bytes(violet_save) == violet_canary);
    assert(read_bytes(scarlet_save) == scarlet_canary);
    assert(fs::last_write_time(violet_save) == violet_mtime_before);
    assert(fs::last_write_time(scarlet_save) == scarlet_mtime_before);
}

static void test_h8_file_size_cache_restart_and_h12_job_runner(const fs::path &tmp) {
    // H8: FileSizeCache stop() -> reset() resumes cleanly (simulating in-place Title Screen reboot)
    fs::path dir = tmp / "reboot_size_dir";
    write_bytes(dir / "payload.bin", std::string(2048, 'X'));
    FileSizeCache cache;
    cache.reset(dir.u8string());
    FileSizeCache::Value v{};
    for (int i = 0; i < 200; i++) {
        v = cache.get();
        if (v.state == FileSizeCache::State::Ready) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(v.state == FileSizeCache::State::Ready && v.bytes == 2048);

    cache.stop();
    write_bytes(dir / "payload2.bin", std::string(1024, 'Y'));
    cache.reset(dir.u8string());
    v = {};
    for (int i = 0; i < 200; i++) {
        v = cache.get();
        if (v.state == FileSizeCache::State::Ready) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(v.state == FileSizeCache::State::Ready && v.bytes == 3072);
    cache.stop();

    // H12: Concurrent JobRunner::start() racing with shutdown() never deadlocks or leaks threads
    for (int round = 0; round < 20; round++) {
        JobRunner runner;
        std::atomic<bool> go{false};
        std::thread spawner([&] {
            while (!go.load(std::memory_order_acquire)) {}
            for (int i = 0; i < 8; i++) {
                runner.start("slot_" + std::to_string(i % 2), [](const JobContext &ctx) -> JobResult {
                    for (int k = 0; k < 5 && !ctx.is_cancelled(); k++) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(1));
                    }
                    return {true, ctx.is_cancelled(), ""};
                });
            }
        });
        std::thread stopper([&] {
            go.store(true, std::memory_order_release);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            runner.shutdown();
        });
        spawner.join();
        stopper.join();
        assert(!runner.any_running());
    }
}

static void test_stage3a_save_workflow_and_isolation(const fs::path &tmp) {
    fs::path v_root = tmp / "s3a_saves" / "save";
    fs::path s_root = tmp / "s3a_saves" / "save" / "scarlet";
    fs::path import_src = tmp / "s3a_import_src" / "jksv_nested";
    write_bytes(v_root / "save_0" / "main", "VIOLET_ORIG_V1");
    write_bytes(s_root / "save_0" / "main", "SCARLET_UNTOUCHED_V1");
    write_bytes(import_src / "main", "VIOLET_IMPORTED_V2");

    std::atomic<bool> lock_busy{false};
    JobRunner jobs;
    SaveBackendHooks sh;
    sh.resolve_save_root = [&](GameSlot sl) {
        return (sl == GameSlot::Scarlet) ? s_root.u8string() : v_root.u8string();
    };
    sh.acquire_edit_lock = [&](const std::string &, void **out_h, bool &out_busy) {
        if (lock_busy.load()) {
            out_busy = true;
            *out_h = nullptr;
            return false;
        }
        out_busy = false;
        *out_h = reinterpret_cast<void *>(0x1);
        return true;
    };
    sh.release_edit_lock = [](void *) {};

    SaveWorkflow wf(jobs, std::move(sh));

    // 1. Busy game lock MUST reject import without modifying save_0 or creating backups
    lock_busy.store(true);
    assert(wf.start_import(GameSlot::Violet, import_src.parent_path().u8string()));
    jobs.wait(SaveWorkflow::kJobKey);
    assert(!wf.last_result().ok && wf.last_result().lock_busy);
    assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIG_V1");
    assert(scan_save_summary(GameSlot::Violet, v_root.u8string()).backups.empty());
    lock_busy.store(false);

    // 2. Import into Violet: creates backup of V1, installs V2, leaves Scarlet byte-identical
    assert(wf.start_import(GameSlot::Violet, import_src.parent_path().u8string()));
    jobs.wait(SaveWorkflow::kJobKey);
    assert(wf.last_result().ok);
    assert(!wf.last_result().backup_path.empty());
    assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_IMPORTED_V2");
    assert(read_bytes(fs::u8path(wf.last_result().backup_path) / "main") == "VIOLET_ORIG_V1");
    assert(read_bytes(s_root / "save_0" / "main") == "SCARLET_UNTOUCHED_V1");

    // 3. Scan backups & restore V1 -> moves V2 into a collision-safe second backup, restores V1
    SaveSummary sum = scan_save_summary(GameSlot::Violet, v_root.u8string());
    assert(sum.exists && sum.has_main && sum.backups.size() == 1);
    assert(wf.start_restore(GameSlot::Violet, sum.backups[0].path));
    jobs.wait(SaveWorkflow::kJobKey);
    assert(wf.last_result().ok);
    assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIG_V1");
    assert(read_bytes(s_root / "save_0" / "main") == "SCARLET_UNTOUCHED_V1");
    SaveSummary sum2 = scan_save_summary(GameSlot::Violet, v_root.u8string());
    assert(sum2.backups.size() == 2);

    // 4. Genuine ZIP export (in-process PKZIP 2.0): PK\x03\x04 magic, nested files, symlink excluded, atomic cleanup
    write_bytes(v_root / "save_0" / "sub" / "extra.bin", "EXTRA_SAVE_BYTES_123456");
#ifndef _WIN32
    {
        std::error_code sym_ec;
        fs::create_symlink(tmp / "nonexistent_secret", v_root / "save_0" / "bad_link", sym_ec);
    }
#endif
    const fs::path export_zip = tmp / "s3a_exported.zip";
    assert(wf.start_export(GameSlot::Violet, export_zip.u8string()));
    jobs.wait(SaveWorkflow::kJobKey);
    assert(wf.last_result().ok);
    assert(wf.last_result().output_path == export_zip.u8string());
    const std::string zip_bytes = read_bytes(export_zip);
    assert(zip_bytes.size() > 64);
    assert(zip_bytes[0] == 'P' && zip_bytes[1] == 'K' && zip_bytes[2] == 0x03 && zip_bytes[3] == 0x04);
    // Staging .tmp.zip must be cleaned up
    assert(!fs::exists(tmp / ".s3a_exported.tmp.zip"));

    // 5. Failed export leaves no corrupt final archive and no leftover staging file
    {
        SaveBackendHooks fail_hooks;
        fail_hooks.resolve_save_root = [&](GameSlot) { return v_root.u8string(); };
        fail_hooks.create_zip = [](const std::string &, const std::string &out_zip, const std::string &) {
            // Verify staging path ends in .zip (never .tmp) even for custom hooks!
            assert(out_zip.size() >= 4 && out_zip.substr(out_zip.size() - 4) == ".zip");
            write_bytes(fs::u8path(out_zip), "PARTIAL_CORRUPT");
            return false;
        };
        SaveWorkflow fail_wf(jobs, std::move(fail_hooks));
        const fs::path bad_zip = tmp / "s3a_failed_export.zip";
        assert(fail_wf.start_export(GameSlot::Violet, bad_zip.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!fail_wf.last_result().ok);
        assert(!fs::exists(bad_zip));
        assert(!fs::exists(tmp / ".s3a_failed_export.tmp.zip"));
    }

    // 6. Failed archive import cleans up .import.log and temporary .import directory
    {
        SaveBackendHooks bad_imp;
        bad_imp.resolve_save_root = [&](GameSlot) { return v_root.u8string(); };
        bad_imp.extract_zip = [](const std::string &, const std::string &, const std::string &log_path) {
            write_bytes(fs::u8path(log_path), "simulated tar error\n");
            return false;
        };
        SaveWorkflow imp_wf(jobs, std::move(bad_imp));
        const fs::path dummy_arc = tmp / "bad_archive.zip";
        write_bytes(dummy_arc, "not-a-zip");
        assert(imp_wf.start_import(GameSlot::Violet, dummy_arc.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!imp_wf.last_result().ok);
        assert(!fs::exists(v_root / ".import"));
        assert(!fs::exists(v_root / ".import.log"));
    }

    // 7. Restore rejects out-of-root backup path while holding lock (no corruption of save_0)
    {
        fs::path outside_bak = tmp / "outside_backup";
        write_bytes(outside_bak / "main", "MALICIOUS_SAVE");
        assert(wf.start_restore(GameSlot::Violet, outside_bak.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!wf.last_result().ok);
        assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIG_V1");
    }

    // 8. New game: save_0 becomes a backup with its bytes, nothing is deleted, Scarlet isn't touched. With the game open
    //    on the save, or without a save, nothing changes. Restore brings it back.
    {
        const size_t backups = scan_save_summary(GameSlot::Violet, v_root.u8string()).backups.size();
        lock_busy.store(true);
        assert(wf.start_new_game(GameSlot::Violet));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!wf.last_result().ok && wf.last_result().lock_busy);
        assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIG_V1");
        lock_busy.store(false);

        assert(wf.start_new_game(GameSlot::Violet));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(wf.last_result().ok && wf.last_result().kind == SaveOpKind::NewGame);
        const std::string kept = wf.last_result().backup_path;
        assert(!fs::exists(v_root / "save_0"));
        assert(read_bytes(fs::u8path(kept) / "main") == "VIOLET_ORIG_V1");
        assert(read_bytes(fs::u8path(kept) / "sub" / "extra.bin") == "EXTRA_SAVE_BYTES_123456");
        const SaveSummary none = scan_save_summary(GameSlot::Violet, v_root.u8string());
        assert(!none.has_main && none.backups.size() == backups + 1);
        assert(read_bytes(s_root / "save_0" / "main") == "SCARLET_UNTOUCHED_V1");

        assert(wf.start_new_game(GameSlot::Violet));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!wf.last_result().ok && !wf.last_result().lock_busy);
        assert(scan_save_summary(GameSlot::Violet, v_root.u8string()).backups.size() == backups + 1);

        assert(wf.start_restore(GameSlot::Violet, kept));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(wf.last_result().ok);
        assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIG_V1");
    }

    jobs.shutdown();
}

static void test_stage3e_updates_and_diagnostics(const fs::path &tmp) {
    fs::path root = tmp / "stage3e";
    fs::create_directories(root / "logs");
    write_bytes(root / "logs" / "play.log", "line1\nline2\nline3\nline4\n");

    std::string copied_clip;
    std::string opened_url;
    MockUpdater upd;
    upd.snap.state = UPD_CHK_AVAILABLE;
    upd.snap.latest_tag = "v0.26.0";
    upd.snap.install_kind = UPD_INSTALL_LINUX_APPIMAGE;
    upd.snap.linux_asset_url = "https://example.invalid/PokeV-Recomp.AppImage";
    upd.snap.sha256sums_url = "https://example.invalid/SHA256SUMS.txt";

    LauncherBackendHooks hooks;
    std::string diag_version = "v0.25.0";
    hooks.probe_diagnostics = [root, &diag_version](GameSlot s) {
        DiagnosticsSummary d;
        d.app_version = diag_version;
        d.os_name = "Ubuntu 24.04";
        d.cpu_info = "Test CPU";
        d.gpu_name = "Test GPU";
        d.graphics_backend = "Vulkan";
        d.active_game = slot_display_name(s);
        d.gamelib_id = "2b2d471f795e5475";
        d.data_root = root.u8string();
        return d;
    };
    hooks.copy_to_clipboard = [&](const std::string &txt) {
        copied_clip = txt;
        return true;
    };
    hooks.open_url = [&](const std::string &url) {
        opened_url = url;
        return true;
    };

    LauncherController ctrl(std::move(hooks), &upd);
    ctrl.initialize("v0.25.0", root.u8string(), "Vulkan", GameSlot::Violet, 0, false);
    ctrl.tick();

    // 1. Update check, confirmed install modal, cancel download, and deferred apply exit
    ctrl.request_check_updates();
    assert(upd.check_calls == 1);
    ctrl.open_confirm_install_update();
    assert(ctrl.state().confirm_modal.kind == PendingConfirmKind::InstallUpdate);
    ctrl.confirm_pending_modal();
    assert(upd.install_calls == 1);
    ctrl.request_cancel_update_download();
    assert(upd.cancel_calls == 1);
    assert(ctrl.request_apply_staged_update());
    assert(ctrl.consume_exit_for_updater_request());
    assert(!ctrl.consume_exit_for_updater_request());

    // 2. Redacted diagnostics copy omits personal data_root path; unredacted includes it
    ctrl.request_copy_diagnostics_report(true);
    assert(copied_clip.find("v0.25.0") != std::string::npos);
    assert(copied_clip.find("2b2d471f795e5475") != std::string::npos);
    assert(copied_clip.find(root.u8string()) == std::string::npos);

    ctrl.request_copy_diagnostics_report(false);
    assert(copied_clip.find(root.u8string()) != std::string::npos);

    // The report and the page are of the game that is active now, not of the one at the start; asked for again on a refresh
    assert(copied_clip.find(slot_display_name(GameSlot::Violet)) != std::string::npos);
    assert(ctrl.switch_active_game(GameSlot::Scarlet));
    ctrl.request_copy_diagnostics_report(true);
    assert(copied_clip.find(slot_display_name(GameSlot::Scarlet)) != std::string::npos);
    diag_version = "v9.9.8";
    ctrl.request_copy_diagnostics_report(true);  // (what is true when it is copied, not at the last refresh)
    assert(copied_clip.find("v9.9.8") != std::string::npos);
    diag_version = "v9.9.9";
    ctrl.mark_refresh_needed();
    ctrl.tick();
    assert(ctrl.state().diagnostics.app_version == "v9.9.9" && ctrl.state().diagnostics.active_game == slot_display_name(GameSlot::Scarlet));
    diag_version = "v0.25.0";

    // 3. Log tail reader (with log_private path/IP/code redaction) and URL launcher
    auto lines = ctrl.read_recent_log_lines(3);
    assert(lines.size() == 3);
    assert(lines[0] == "line2" && lines[1] == "line3" && lines[2] == "line4");
    write_bytes(root / "logs" / "play.log",
                "[launcher] file /home/alice/secret/save\n"
                "[linkplay] peer 203.0.113.7 invite PKV-ABCD-EFGH-IJKL-MNOP\n");
    auto priv_lines = ctrl.read_recent_log_lines(10);
    assert(priv_lines.size() == 2);
    assert(priv_lines[0].find("alice") == std::string::npos);
    assert(priv_lines[0].find("/home/<user>/secret/save") != std::string::npos);
    assert(priv_lines[1].find("203.0.113.7") == std::string::npos);
    assert(priv_lines[1].find("<public address>") != std::string::npos);
    assert(priv_lines[1].find("PKV-ABCD-EFGH-IJKL-MNOP") == std::string::npos);
    assert(priv_lines[1].find("<code #") != std::string::npos);
    ctrl.request_open_url("https://github.com/didslima/PokeV-Recomp");
    assert(opened_url == "https://github.com/didslima/PokeV-Recomp");

    // 3b. Latest game log resolution: prefer archived play-*.log over launcher-only play.log and start-*.log
    {
        fs::path lroot = fs::temp_directory_path() / "pokev_launcher_log_pick_test";
        fs::remove_all(lroot);
        fs::create_directories(lroot / "logs" / "sessions");
        std::string revealed_file, revealed_dir;
        LauncherBackendHooks lhooks;
        lhooks.reveal_file = [&](const std::string &p) { revealed_file = p; };
        lhooks.reveal_folder = [&](const std::string &d) { revealed_dir = d; };
        LauncherController lctrl(std::move(lhooks), &upd);
        lctrl.initialize("v0.29.0", lroot.u8string(), "Vulkan", GameSlot::Scarlet, 0, false);

        // No logs yet -> falls back to reveal_folder(<root>/logs)
        lctrl.request_open_logs_folder();
        assert(revealed_file.empty());
        assert(revealed_dir == (lroot.u8string() + "/logs"));

        // Launcher-only play.log + archived play-*.log + newer start-*.log -> picks newest play-*.log
        write_bytes(lroot / "logs" / "play.log", "[session] started 2026-12-26 19:28:19\n[vk] swapchain\n");
        write_bytes(lroot / "logs" / "sessions" / "play-2026-12-26_18-41-11.log",
                    "[session] game started\nolder_game_line\n");
        write_bytes(lroot / "logs" / "sessions" / "play-2026-12-26_19-28-16.log",
                    "[session] game started\nnewest_game_line\n");
        write_bytes(lroot / "logs" / "sessions" / "start-2026-12-26_19-30-00.log",
                    "[session] started 2026-12-26 19:30:00\nlauncher_only\n");
        auto now = fs::file_time_type::clock::now();
        fs::last_write_time(lroot / "logs" / "sessions" / "play-2026-12-26_18-41-11.log", now - std::chrono::seconds(30));
        fs::last_write_time(lroot / "logs" / "sessions" / "play-2026-12-26_19-28-16.log", now - std::chrono::seconds(10));
        fs::last_write_time(lroot / "logs" / "sessions" / "start-2026-12-26_19-30-00.log", now);

        const std::string want_archived = lroot.u8string() + "/logs/sessions/play-2026-12-26_19-28-16.log";
        assert(lctrl.latest_game_log_path() == want_archived);
        auto glines = lctrl.read_recent_log_lines(10);
        assert(glines.size() == 2 && glines[1] == "newest_game_line");
        revealed_file.clear();
        revealed_dir.clear();
        lctrl.request_open_logs_folder();
        assert(revealed_file == want_archived && revealed_dir.empty());

        // Live play.log with game marker (e.g. after Quit to Start Screen) -> prefers live play.log
        write_bytes(lroot / "logs" / "play.log", "[session] started\n[session] game started\nlive_game_line\n");
        const std::string want_live = lroot.u8string() + "/logs/play.log";
        assert(lctrl.latest_game_log_path() == want_live);
        auto llines = lctrl.read_recent_log_lines(10);
        assert(llines.size() == 3 && llines[2] == "live_game_line");
        revealed_file.clear();
        lctrl.request_open_logs_folder();
        assert(revealed_file == want_live);

        fs::remove_all(lroot);
    }

    // 4. Compass plugin preparation gating: blocks Play and game-slot switch until finished
    {
        LauncherBackendHooks phooks;
        phooks.probe_installation = [](GameSlot s) {
            GameInstallation g;
            g.slot = s;
            g.readiness = GameReadiness::Ready;
            return g;
        };
        LauncherController pctrl(std::move(phooks), &upd);
        pctrl.initialize("v0.26.0", root.u8string(), "Vulkan", GameSlot::Violet, 0, false);
        pctrl.tick();
        assert(pctrl.can_play(GameSlot::Violet));
        pctrl.set_plugin_preparing(true, "Pokemon Compass");
        assert(pctrl.state().plugin_preparing);
        assert(pctrl.state().plugin_mod_name == "Pokemon Compass");
        assert(!pctrl.can_play(GameSlot::Violet));
        assert(!pctrl.switch_active_game(GameSlot::Scarlet));
        assert(pctrl.state().active_game == GameSlot::Violet);
        pctrl.set_plugin_preparing(false);
        assert(!pctrl.state().plugin_preparing);
        assert(pctrl.can_play(GameSlot::Violet));
        assert(pctrl.switch_active_game(GameSlot::Scarlet));
        assert(pctrl.state().active_game == GameSlot::Scarlet);
        pctrl.shutdown();
    }

    ctrl.shutdown();
}

class MockPokemonClient final : public IZaImportClient {
public:
    std::string last_apply_json;
    int list_calls = 0;
    int catalog_calls = 0;
    int check_calls = 0;
    int apply_calls = 0;

    bool available() const override { return true; }
    ZaImportCallResult query_cheat(const std::string &, const std::string &, const std::string &, const std::string &) override {
        return {0, "", ""};
    }
    ZaImportCallResult mutate_cheats(const std::string &, const std::string &, const std::vector<std::pair<std::string, int>> &,
                                     const std::string &, const std::string &) override {
        return {0, "", ""};
    }
    ZaImportCallResult run_pokemon(const std::vector<std::string> &args, const std::string &) override {
        auto has_arg = [&](const char *flag) {
            for (const auto &a : args) if (a == flag) return true;
            return false;
        };
        if (has_arg("--catalog")) {
            catalog_calls++;
            std::string nats;
            for (int i = 0; i < 25; i++) {
                if (i) nats += ",";
                nats += "{\"id\":" + std::to_string(i) + ",\"name\":\"Nat" + std::to_string(i) + "\"}";
            }
            std::string body =
                "{\"ok\":true,\"species\":[{\"id\":906,\"name\":\"Sprigatito\"}],"
                "\"moves\":[{\"id\":33,\"name\":\"Tackle\",\"type\":0,\"pp\":35,\"category\":1}],"
                "\"items\":[{\"id\":1,\"name\":\"Master Ball\"}],"
                "\"abilities\":[{\"id\":65,\"name\":\"Overgrow\"}],"
                "\"natures\":[" + nats + "],"
                "\"types\":[{\"id\":11,\"name\":\"Grass\"}],"
                "\"balls\":[{\"id\":4,\"name\":\"Poke Ball\"}]}";
            return {0, "", body};
        }
        const std::string mon_v1 =
            "{\"box\":-1,\"slot\":0,\"species\":906,\"form\":0,\"gender\":0,\"maxNickname\":12,"
            "\"fingerprint\":\"fp-v1\",\"name\":\"Sprigatito\",\"trainer\":\"Ash\","
            "\"egg\":false,\"locked\":false,\"legal\":true,\"teraEditable\":true,"
            "\"abilities\":[{\"slot\":0,\"id\":65},{\"slot\":1,\"id\":65},{\"slot\":2,\"id\":65}],"
            "\"issues\":[],\"legalMoves\":[33],\"types\":[11],"
            "\"nickname\":\"Sprigatito\",\"level\":12,\"nature\":0,\"statNature\":0,"
            "\"abilitySlot\":0,\"heldItem\":0,\"teraType\":11,\"ball\":4,\"shiny\":false,"
            "\"ivs\":[10,10,10,10,10,10],\"evs\":[0,0,0,0,0,0],\"moves\":[33,0,0,0],"
            "\"stats\":[35,22,20,18,18,24]}";
        const std::string mon_v2 =
            "{\"box\":-1,\"slot\":0,\"species\":906,\"form\":0,\"gender\":0,\"maxNickname\":12,"
            "\"fingerprint\":\"fp-v2\",\"name\":\"Sprigatito\",\"trainer\":\"Ash\","
            "\"egg\":false,\"locked\":false,\"legal\":true,\"teraEditable\":true,"
            "\"abilities\":[{\"slot\":0,\"id\":65},{\"slot\":1,\"id\":65},{\"slot\":2,\"id\":65}],"
            "\"issues\":[],\"legalMoves\":[33],\"types\":[11],"
            "\"nickname\":\"Sprigatito\",\"level\":50,\"nature\":0,\"statNature\":0,"
            "\"abilitySlot\":0,\"heldItem\":0,\"teraType\":11,\"ball\":4,\"shiny\":true,"
            "\"ivs\":[31,31,31,31,31,31],\"evs\":[0,0,0,0,0,0],\"moves\":[33,0,0,0],"
            "\"stats\":[120,85,78,70,70,92]}";
        if (has_arg("--list")) {
            list_calls++;
            return {0, "", "{\"ok\":true,\"boxes\":1,\"slotsPerBox\":30,\"boxNames\":[\"Box 1\"],\"pokemon\":[" + mon_v1 + "]}"};
        }
        if (has_arg("--check")) {
            check_calls++;
            return {0, "", "{\"ok\":true,\"pokemon\":[" + mon_v2 + "]}"};
        }
        if (has_arg("--apply")) {
            apply_calls++;
            return {0, "", "{\"ok\":true,\"pokemon\":[" + mon_v2 + "]}"};
        }
        return {1, "", "{\"ok\":false,\"error\":\"unknown\"}"};
    }
};

static void test_stage3c_pokemon_workflow_isolation_and_guards(const fs::path &tmp) {
    fs::path root = tmp / "stage3c";
    fs::path v_root = root / "save";
    fs::path s_root = root / "save" / "scarlet";
    write_bytes(v_root / "save_0" / "main", "VIOLET_SAVE_V1");
    write_bytes(s_root / "save_0" / "main", "SCARLET_SAVE_V1");

    JobRunner jobs;
    NotificationCenter toasts;
    MockPokemonClient client;
    std::atomic<uint64_t> fake_clock{1000};
    std::atomic<bool> lock_busy_flag{false};
    std::atomic<bool> backup_ok_flag{true};
    std::atomic<int> save_key_ver{1};
    int mutated_calls = 0;

    PokemonWorkflowDeps deps;
    deps.resolve_save_root = [&](GameSlot s) {
        return (s == GameSlot::Scarlet ? s_root : v_root).u8string();
    };
    deps.save_key = [&](GameSlot s) {
        return std::string(slot_key(s)) + "|v" + std::to_string(save_key_ver.load());
    };
    deps.ui_lang_code = []() { return std::string("en"); };
    deps.now_ms = [&]() { return fake_clock.load(); };
    deps.with_save_edit_lock = [&](const std::string &, bool &out_busy, const std::function<void()> &body) {
        if (lock_busy_flag.load()) {
            out_busy = true;
            return false;
        }
        out_busy = false;
        body();
        return true;
    };
    deps.create_backup = [&](GameSlot, std::string &out_dir) {
        if (!backup_ok_flag.load()) return false;
        out_dir = "backup-test-1";
        return true;
    };
    deps.on_save_mutated = [&](GameSlot) { mutated_calls++; };

    PokemonWorkflow wf(jobs, client, toasts, std::move(deps));

    // 1. Initial list + catalog load
    wf.poll();
    jobs.wait(PokemonWorkflow::kJobKey);
    wf.poll();
    assert(wf.state().loaded);
    assert(wf.state().cat.ok());
    assert(wf.state().save.mons.size() == 1);
    assert(client.list_calls == 1 && client.catalog_calls == 1);

    // 2. Stage an edit -> wait 350ms -> debounced legality check populates preview
    pk::Values edited = wf.state().save.mons[0].v;
    edited.level = 50;
    edited.shiny = true;
    wf.set_edit({-1, 0}, edited);
    assert(wf.state().edits.size() == 1);
    assert(!wf.apply_edits());  // blocked while legality check pending
    fake_clock.store(1500);
    wf.poll();
    jobs.wait(PokemonWorkflow::kJobKey);
    wf.poll();
    assert(client.check_calls == 1);
    assert(wf.state().preview.count({-1, 0}) == 1);

    // 3. SaveEditGuard busy -> refuses to apply, preserves edits & never touches Scarlet
    lock_busy_flag.store(true);
    assert(wf.apply_edits());
    jobs.wait(PokemonWorkflow::kJobKey);
    wf.poll();
    assert(wf.state().status_error);
    assert(client.apply_calls == 0);
    assert(wf.state().edits.size() == 1);
    lock_busy_flag.store(false);

    // 4. Backup failure -> refuses to apply
    backup_ok_flag.store(false);
    assert(wf.apply_edits());
    jobs.wait(PokemonWorkflow::kJobKey);
    wf.poll();
    assert(wf.state().status_error);
    assert(client.apply_calls == 0);
    backup_ok_flag.store(true);

    // 5. Verified apply succeeds, clears edits, updates in-memory mon, notifies mutation, Scarlet untouched
    assert(wf.apply_edits());
    jobs.wait(PokemonWorkflow::kJobKey);
    wf.poll();
    assert(!wf.state().status_error);
    assert(client.apply_calls == 1);
    assert(wf.state().edits.empty());
    assert(wf.state().save.mons[0].v.level == 50);
    assert(mutated_calls == 1);
    assert(read_bytes(s_root / "save_0" / "main") == "SCARLET_SAVE_V1");

    // 6. Switching to Scarlet resets state cleanly and loads Scarlet independently
    assert(wf.select_slot(GameSlot::Scarlet));
    assert(!wf.state().loaded);
    wf.poll();
    jobs.wait(PokemonWorkflow::kJobKey);
    wf.poll();
    assert(wf.state().loaded && wf.state().slot == GameSlot::Scarlet);
    assert(client.list_calls == 2 && client.catalog_calls == 1);  // catalog reused!

    // 7. The editor follows the sidebar's game when it changes, and its own switcher still picks the other one. Unsaved
    //    edits wait for their game, unless its save changed meanwhile.
    auto load = [&] { wf.poll(); jobs.wait(PokemonWorkflow::kJobKey); wf.poll(); };
    assert(wf.follow_active_game(GameSlot::Violet));  // (the first time)
    load();
    assert(wf.state().slot == GameSlot::Violet && wf.state().edits.empty());
    pk::Values mine = wf.state().save.mons[0].v;
    mine.level = 77;
    wf.set_edit({-1, 0}, mine);
    assert(!wf.follow_active_game(GameSlot::Violet) && wf.state().edits.size() == 1);
    assert(wf.follow_active_game(GameSlot::Scarlet));
    load();
    assert(wf.state().slot == GameSlot::Scarlet && wf.state().loaded && wf.state().edits.empty());
    assert(wf.select_slot(GameSlot::Violet));  // (the page's switcher)
    load();
    assert(!wf.follow_active_game(GameSlot::Scarlet) && wf.state().slot == GameSlot::Violet);
    assert(wf.state().edits.size() == 1 && wf.state().edits.begin()->second.level == 77 && !wf.state().status_error);
    assert(wf.select_slot(GameSlot::Scarlet));
    load();
    save_key_ver.store(2);
    assert(wf.follow_active_game(GameSlot::Violet));
    load();
    assert(wf.state().loaded && wf.state().edits.empty() && wf.state().status_error);  // (dropped, and said)

    jobs.shutdown();
}

class MockM4Client final : public IZaImportClient {
public:
    bool is_available = true;
    bool launch_fail_list = false;
    bool fail_list = false;
    bool non_json_nonzero_list = false;
    bool non_obj_json_list = false;
    bool malformed_list = false;
    bool stderr_prefix_list = false;
    bool stderr_suffix_list = false;
    std::atomic<int> query_calls{0};
    std::atomic<int> apply_calls{0};
    std::atomic<int> remove_calls{0};
    std::atomic<int> slow_query_ms{0};
    std::vector<std::pair<std::string, int>> last_apply_items;
    std::mutex mu;

    bool available() const override { return is_available; }

    ZaImportCallResult query_cheat(const std::string &, const std::string &,
                                   const std::string &, const std::string &) override {
        query_calls++;
        int ms = slow_query_ms.load();
        if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
        return {0, "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0", ""};
    }

    ZaImportCallResult mutate_cheats(const std::string &, const std::string &,
                                     const std::vector<std::pair<std::string, int>> &apply_items,
                                     const std::string &remove_id, const std::string &) override {
        {
            std::lock_guard<std::mutex> lk(mu);
            last_apply_items = apply_items;
        }
        if (!remove_id.empty()) {
            remove_calls++;
            return {0, "removed: " + remove_id, ""};
        }
        apply_calls++;
        return {0, "applied: ok", ""};
    }

    ZaImportCallResult run_pokemon(const std::vector<std::string> &args, const std::string &) override {
        auto has = [&](const char *f) {
            for (const auto &a : args) if (a == f) return true;
            return false;
        };
        if (has("--catalog")) {
            std::string nats;
            for (int i = 0; i < 25; i++) {
                if (i) nats += ",";
                nats += "{\"id\":" + std::to_string(i) + ",\"name\":\"Nat" + std::to_string(i) + "\"}";
            }
            return {0, "",
                    "{\"ok\":true,\"species\":[{\"id\":906,\"name\":\"Sprigatito\"}],"
                    "\"moves\":[{\"id\":33,\"name\":\"Tackle\",\"type\":0,\"category\":1,\"pp\":35}],"
                    "\"items\":[{\"id\":0,\"name\":\"None\"}],\"abilities\":[{\"id\":65,\"name\":\"Overgrow\"}],"
                    "\"natures\":[" + nats + "],\"types\":[{\"id\":11,\"name\":\"Grass\"}],"
                    "\"balls\":[{\"id\":4,\"name\":\"Poke Ball\"}]}"};
        }
        if (has("--list")) {
            if (launch_fail_list) return {-1, "error: failed to start the save editor helper", ""};
            if (non_json_nonzero_list) return {1, "error: unknown option: --pokemon", "error: unknown option: --pokemon\n"};
            if (non_obj_json_list) return {0, "null", "null\n"};
            if (fail_list) return {1, "error: corrupt save", "{\"ok\":false,\"error\":\"corrupt save\"}"};
            if (malformed_list) return {0, "", "{broken json"};
            std::string json =
                "{\"ok\":true,\"boxes\":1,\"slotsPerBox\":30,\"boxNames\":[\"Box 1\"],\"pokemon\":[{"
                "\"box\":-1,\"slot\":0,\"species\":906,\"form\":0,\"gender\":0,\"maxNickname\":12,"
                "\"fingerprint\":\"fp-1\",\"name\":\"Sprigatito\",\"trainer\":\"Ash\","
                "\"egg\":false,\"locked\":false,\"legal\":true,\"teraEditable\":true,"
                "\"abilities\":[{\"slot\":0,\"id\":65},{\"slot\":1,\"id\":65},{\"slot\":2,\"id\":65}],"
                "\"issues\":[],\"legalMoves\":[33],\"types\":[11],"
                "\"nickname\":\"Sprigatito\",\"level\":10,\"nature\":0,\"statNature\":0,"
                "\"abilitySlot\":0,\"heldItem\":0,\"teraType\":11,\"ball\":4,\"shiny\":false,"
                "\"ivs\":[10,10,10,10,10,10],\"evs\":[0,0,0,0,0,0],\"moves\":[33,0,0,0],"
                "\"stats\":[30,20,18,16,16,22]}]}";
            if (stderr_prefix_list && stderr_suffix_list) {
                return {0, "", "Warning: dotnet diagnostic line\n" + json + "\nWarning: trailing shutdown line\n"};
            }
            if (stderr_prefix_list) {
                return {0, "", "Warning: dotnet diagnostic line\n" + json};
            }
            return {0, "", json};
        }
        if (has("--check")) {
            return {0, "",
                    "{\"ok\":true,\"pokemon\":[{"
                    "\"box\":-1,\"slot\":0,\"species\":906,\"form\":0,\"gender\":0,\"maxNickname\":12,"
                    "\"fingerprint\":\"fp-1\",\"name\":\"Sprigatito\",\"trainer\":\"Ash\","
                    "\"egg\":false,\"locked\":false,\"legal\":true,\"teraEditable\":true,"
                    "\"abilities\":[{\"slot\":0,\"id\":65},{\"slot\":1,\"id\":65},{\"slot\":2,\"id\":65}],"
                    "\"issues\":[],\"legalMoves\":[33],\"types\":[11],"
                    "\"nickname\":\"Sprigatito\",\"level\":42,\"nature\":0,\"statNature\":0,"
                    "\"abilitySlot\":0,\"heldItem\":0,\"teraType\":11,\"ball\":4,\"shiny\":false,"
                    "\"ivs\":[10,10,10,10,10,10],\"evs\":[0,0,0,0,0,0],\"moves\":[33,0,0,0],"
                    "\"stats\":[100,70,60,55,55,75]}]}"};
        }
        if (has("--apply")) {
            apply_calls++;
            return {0, "", "{\"ok\":true,\"pokemon\":[]}"};
        }
        return {1, "", "{\"ok\":false,\"error\":\"unknown\"}"};
    }
};

static void test_m4_save_cheat_pokemon_hardening(const fs::path &tmp) {
    // ---- A. SaveWorkflow M4-H4 hardening (self-import, out-of-root/corrupt restore, locked atomic export)
    {
        fs::path root = tmp / "m4_saves";
        fs::path v_root = root / "save";
        fs::path s_root = root / "save" / "scarlet";
        write_bytes(v_root / "save_0" / "main", "VIOLET_ORIGINAL_BYTES");
        write_bytes(s_root / "save_0" / "main", "SCARLET_ORIGINAL_BYTES");
        write_bytes(v_root / "backup_corrupt" / "not_main", "JUNK");
        write_bytes(root / "outside_backup" / "main", "OUTSIDE_PAYLOAD");

        JobRunner jobs;
        std::atomic<bool> lock_busy{false};
        std::atomic<bool> fail_zip{false};

        SaveBackendHooks hooks;
        hooks.resolve_save_root = [&](GameSlot s) {
            return (s == GameSlot::Scarlet ? s_root : v_root).u8string();
        };
        hooks.acquire_edit_lock = [&](const std::string &, void **out_handle, bool &out_busy) {
            if (lock_busy.load()) {
                out_busy = true;
                return false;
            }
            out_busy = false;
            if (out_handle) *out_handle = reinterpret_cast<void *>(0x1);
            return true;
        };
        hooks.release_edit_lock = [](void *) {};
        hooks.create_zip = [&](const std::string &, const std::string &dst, const std::string &) {
            if (fail_zip.load()) return false;
            write_bytes(fs::u8path(dst), "NEW_ZIP_PAYLOAD");
            return true;
        };

        SaveWorkflow swf(jobs, std::move(hooks));

        // 1. Self-import rejected cleanly, original save untouched
        assert(swf.start_import(GameSlot::Violet, (v_root / "save_0").u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!swf.last_result().ok);
        assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIGINAL_BYTES");

        // 2. Corrupt backup (no regular main file) rejected, original save untouched
        assert(swf.start_restore(GameSlot::Violet, (v_root / "backup_corrupt").u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!swf.last_result().ok);
        assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIGINAL_BYTES");

        // 3. Out-of-root backup path rejected, original save untouched
        assert(swf.start_restore(GameSlot::Violet, (root / "outside_backup").u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!swf.last_result().ok);
        assert(read_bytes(v_root / "save_0" / "main") == "VIOLET_ORIGINAL_BYTES");

        // 4. Export acquires lock and preserves existing .zip on lock-busy or zip-failure
        fs::path out_zip = root / "exported.zip";
        write_bytes(out_zip, "EXISTING_ZIP_DATA");
        lock_busy.store(true);
        assert(swf.start_export(GameSlot::Violet, out_zip.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!swf.last_result().ok && swf.last_result().lock_busy);
        assert(read_bytes(out_zip) == "EXISTING_ZIP_DATA");
        lock_busy.store(false);

        fail_zip.store(true);
        assert(swf.start_export(GameSlot::Violet, out_zip.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!swf.last_result().ok);
        assert(read_bytes(out_zip) == "EXISTING_ZIP_DATA");
        fail_zip.store(false);

        // 5. Successful atomic export replaces destination cleanly
        assert(swf.start_export(GameSlot::Violet, out_zip.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(swf.last_result().ok);
        assert(read_bytes(out_zip) == "NEW_ZIP_PAYLOAD");
        assert(read_bytes(s_root / "save_0" / "main") == "SCARLET_ORIGINAL_BYTES");

        jobs.shutdown();
    }

    // ---- B. CheatWorkflow M4-H5 hardening (per-slot isolation, single-flight non-flicker, qty clamping, remove_id)
    {
        fs::path root = tmp / "m4_cheats";
        fs::path v_root = root / "save";
        fs::path s_root = root / "save" / "scarlet";
        fs::path v_save = v_root / "save_0" / "main";
        fs::path s_save = s_root / "save_0" / "main";
        write_bytes(v_save, "VIOLET_CHEAT_SAVE");
        write_bytes(s_save, "SCARLET_CHEAT_SAVE");

        JobRunner jobs;
        NotificationCenter toasts;
        MockM4Client client;
        CheatWorkflowDeps deps;
        deps.is_game_in_play = []() { return false; };
        deps.is_build_busy = []() { return false; };
        deps.resolve_save_root = [&](GameSlot s) {
            return (s == GameSlot::Scarlet ? s_root : v_root).u8string();
        };
        deps.file_exists = [](const std::string &p) {
            std::error_code ec;
            return fs::is_regular_file(fs::u8path(p), ec);
        };
        deps.save_fingerprint = [](const std::string &slot_name, const std::string &) {
            return slot_name + "|k1";
        };
        deps.with_save_edit_lock = [&](const std::string &, bool &out_busy, const std::function<void()> &body) {
            out_busy = false;
            body();
            return true;
        };
        deps.create_backup = [&](GameSlot, std::string &out_dir) {
            out_dir = "bak";
            return true;
        };

        CheatWorkflow cwf(jobs, client, toasts, std::move(deps));

        // 1. Single-flight query: repeated per-frame calls while slow query runs do NOT re-enter
        client.slow_query_ms.store(40);
        assert(cwf.refresh_shiny_charm(GameSlot::Violet, true));
        assert(!cwf.refresh_shiny_charm(GameSlot::Violet, false));
        assert(!cwf.refresh_shiny_charm(GameSlot::Violet, false));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(client.query_calls.load() == 1);
        client.slow_query_ms.store(0);

        // 2. Apply to Violet clamps excessive qty (99999 -> 999) and isolates applied_ids/last_message from Scarlet
        assert(cwf.apply_cheats(GameSlot::Violet, {{"master_ball", 99999}}, ""));
        jobs.wait(CheatWorkflow::kApplyJobKey);
        auto snap = cwf.snapshot();
        assert(!snap.last_failed[0] && !snap.last_message[0].empty());
        assert(snap.applied_ids[0].size() == 1 && snap.applied_ids[0][0] == "master_ball");
        assert(snap.applied_ids[1].empty() && snap.last_message[1].empty());  // Scarlet completely untouched!
        {
            std::lock_guard<std::mutex> lk(client.mu);
            assert(client.last_apply_items.size() == 1);
            assert(client.last_apply_items[0].first == "master_ball" && client.last_apply_items[0].second == 999);
        }

        // 3. Remove Shiny Charm invokes --remove cleanly
        assert(cwf.apply_cheats(GameSlot::Violet, {}, "shiny_charm"));
        jobs.wait(CheatWorkflow::kApplyJobKey);
        assert(client.remove_calls.load() == 1);

        // 4. Missing zaimport fails cleanly without mutating save
        client.is_available = false;
        assert(!cwf.apply_cheats(GameSlot::Scarlet, {{"rare_candy", 5}}, ""));
        client.is_available = true;
        assert(read_bytes(v_save) == "VIOLET_CHEAT_SAVE");
        assert(read_bytes(s_save) == "SCARLET_CHEAT_SAVE");

        jobs.shutdown();
    }

    // ---- C. PokemonWorkflow M4-H8 hardening (malformed JSON, stderr-prefix recovery, external key change guard, undo)
    {
        fs::path root = tmp / "m4_poke";
        fs::path v_root = root / "save";
        write_bytes(v_root / "save_0" / "main", "POKE_SAVE_V1");

        JobRunner jobs;
        NotificationCenter toasts;
        MockM4Client client;
        std::atomic<uint64_t> fake_clock{2000};
        std::atomic<int> key_ver{1};
        std::string cur_lang = "en";

        PokemonWorkflowDeps deps;
        deps.resolve_save_root = [&](GameSlot) { return v_root.u8string(); };
        deps.save_key = [&](GameSlot s) {
            int kv = key_ver.load();
            return kv == 0 ? std::string{} : std::string(slot_key(s)) + "|k" + std::to_string(kv);
        };
        deps.ui_lang_code = [&]() { return cur_lang; };
        deps.now_ms = [&]() { return fake_clock.load(); };
        deps.with_save_edit_lock = [&](const std::string &, bool &out_busy, const std::function<void()> &body) {
            out_busy = false;
            body();
            return true;
        };
        deps.create_backup = [&](GameSlot, std::string &out_dir) {
            out_dir = "bak";
            return true;
        };

        PokemonWorkflow wf(jobs, client, toasts, std::move(deps));

        // 0a. Missing save distinguishes NoSave cleanly
        key_ver.store(0);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::NoSave);
        assert(!wf.state().error.empty());

        // 0b. Existing save + missing zaimport helper reports HelperMissing (NOT NoSave)
        key_ver.store(10);
        client.is_available = false;
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::HelperMissing);
        assert(wf.state().error.find("zaimport") != std::string::npos);

        // 0b2. A1 regression: failure (tried_key=k10) -> NoSave (key_ver=0) -> restore same k10 must reload!
        key_ver.store(0);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::NoSave);
        client.is_available = true;
        key_ver.store(10);
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::None);

        // 0b3. A2 regression: retry_load() retries the same save key after a failure without slot switch
        key_ver.store(14);
        client.is_available = false;
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::HelperMissing);
        client.is_available = true;
        wf.retry_load();
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::None);

        // 0c. Existing save + process launch failure (-1) reports HelperLaunchFailed
        key_ver.store(11);
        client.launch_fail_list = true;
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::HelperLaunchFailed);
        client.launch_fail_list = false;

        // 0d. Existing save + non-zero exit / ok:false reports HelperFailed with tool error
        key_ver.store(12);
        client.fail_list = true;
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::HelperFailed);
        assert(wf.state().error == "corrupt save");
        client.fail_list = false;

        // 0e. A3 regression: non-zero exit without JSON reports HelperFailed with sanitized detail
        key_ver.store(15);
        client.non_json_nonzero_list = true;
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::HelperFailed);
        assert(wf.state().error.find("unknown option: --pokemon") != std::string::npos);
        client.non_json_nonzero_list = false;

        // 0f. A3 regression: non-object JSON with exit 0 reports InvalidResponse (not HelperFailed exit 0)
        key_ver.store(16);
        client.non_obj_json_list = true;
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::InvalidResponse);
        client.non_obj_json_list = false;

        // 1. Malformed JSON from --list fails cleanly with InvalidResponse
        key_ver.store(1);
        client.malformed_list = true;
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(!wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::InvalidResponse);
        assert(!wf.state().error.empty());
        client.malformed_list = false;

        // 2. Stderr-prefixed AND stderr-suffixed JSON recovers cleanly on reload and clears error_kind
        client.stderr_prefix_list = true;
        client.stderr_suffix_list = true;
        key_ver.store(2);
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(wf.state().loaded && wf.state().error_kind == PokemonLoadErrorKind::None);
        assert(wf.state().save.mons.size() == 1);
        client.stderr_prefix_list = false;
        client.stderr_suffix_list = false;

        // 3. Stage edit -> check -> undo_slot & undo_all
        pk::Values ed = wf.state().save.mons[0].v;
        ed.level = 42;
        wf.set_edit({-1, 0}, ed);
        assert(wf.state().edits.size() == 1);
        wf.undo_slot({-1, 0});
        assert(wf.state().edits.empty());

        wf.set_edit({-1, 0}, ed);
        fake_clock.store(2500);
        wf.poll();
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(wf.state().checked_rev == wf.state().rev);

        // 4. External save change (key_ver bumped before Apply) blocks Apply safely & triggers clean reload!
        key_ver.store(3);
        int before_apply = client.apply_calls.load();
        assert(wf.apply_edits());
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(client.apply_calls.load() == before_apply);
        assert(wf.state().status_error);
        assert(wf.state().edits.empty());
        jobs.wait(PokemonWorkflow::kJobKey);
        wf.poll();
        assert(wf.state().loaded);

        jobs.shutdown();
    }
}

static void test_plugin_prep_coordinator_and_busy_gating(const fs::path &tmp) {
    // 1. Already prepared -> Ready immediately, 0 builds.
    {
        int build_calls = 0;
        int fail_calls = 0;
        PluginPrepHooks hooks;
        hooks.is_ready = [](const std::string &) { return true; };
        hooks.find_pending_mod = [](const std::string &) { return std::string("PokemonCompass"); };
        hooks.build_plugin = [&](const std::string &, std::string &) { build_calls++; return true; };
        hooks.on_failed = [&](const std::string &, const std::string &) { fail_calls++; };
        PluginPrepCoordinator coord(std::move(hooks));
        PluginPrepResult r = coord.prepare("violet");
        assert(r.status == PluginPrepStatus::Ready);
        assert(!coord.is_preparing());
        assert(build_calls == 0);
        assert(fail_calls == 0);
    }

    // 2. Needs prep -> Preparing -> CV-synchronized completion -> Ready (proves zero TOCTOU race even
    //    when worker finishes BEFORE UI calls prepare() again!).
    {
        std::mutex mu;
        std::condition_variable cv;
        bool worker_started = false;
        bool allow_finish = false;
        bool worker_finished = false;
        std::atomic<bool> violet_built{false};
        std::atomic<bool> scarlet_built{false};
        int build_calls = 0;
        int fail_calls = 0;

        PluginPrepHooks hooks;
        hooks.is_ready = [&](const std::string &slot) {
            return slot == "scarlet" ? scarlet_built.load() : violet_built.load();
        };
        hooks.find_pending_mod = [&](const std::string &slot) -> std::string {
            if (slot == "scarlet") return scarlet_built.load() ? "" : "CompassScarlet";
            return violet_built.load() ? "" : "CompassViolet";
        };
        hooks.build_plugin = [&](const std::string &mod, std::string &) {
            {
                std::lock_guard<std::mutex> lk(mu);
                build_calls++;
                worker_started = true;
            }
            cv.notify_all();
            {
                std::unique_lock<std::mutex> lk(mu);
                cv.wait(lk, [&] { return allow_finish; });
            }
            if (mod == "CompassScarlet") scarlet_built.store(true);
            else violet_built.store(true);
            {
                std::lock_guard<std::mutex> lk(mu);
                worker_finished = true;
            }
            cv.notify_all();
            return true;
        };
        hooks.on_failed = [&](const std::string &, const std::string &) { fail_calls++; };

        PluginPrepCoordinator coord(std::move(hooks));

        // Start Violet build
        PluginPrepResult r1 = coord.prepare("violet");
        assert(r1.status == PluginPrepStatus::Preparing);
        assert(r1.mod_name == "CompassViolet");
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] { return worker_started; });
        }
        std::string cur_mod;
        assert(coord.is_preparing(&cur_mod) && cur_mod == "CompassViolet");

        // Second prepare() while worker still blocked -> still Preparing
        PluginPrepResult r2 = coord.prepare("violet");
        assert(r2.status == PluginPrepStatus::Preparing);
        assert(r2.mod_name == "CompassViolet");

        // Let worker complete BEFORE UI calls prepare() (classic TOCTOU window!)
        {
            std::lock_guard<std::mutex> lk(mu);
            allow_finish = true;
        }
        cv.notify_all();
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] { return worker_finished; });
        }
        auto poll_until_done = [](PluginPrepCoordinator &c, const std::string &slot) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            PluginPrepResult r{};
            do {
                r = c.prepare(slot);
                if (r.status != PluginPrepStatus::Preparing) return r;
                std::this_thread::yield();
            } while (std::chrono::steady_clock::now() < deadline);
            return r;
        };

        // UI calls prepare() after worker finished -> MUST return Ready, NEVER Failed!
        PluginPrepResult r3 = poll_until_done(coord, "violet");
        assert(r3.status == PluginPrepStatus::Ready);
        assert(!coord.is_preparing());
        assert(fail_calls == 0);
        assert(build_calls == 1);

        // 7. Violet/Scarlet switch: Violet is Ready, Scarlet still needs prep!
        assert(coord.prepare("violet").status == PluginPrepStatus::Ready);
        {
            std::lock_guard<std::mutex> lk(mu);
            worker_started = false;
            worker_finished = false;
        }
        PluginPrepResult rs1 = coord.prepare("scarlet");
        assert(rs1.status == PluginPrepStatus::Preparing);
        assert(rs1.mod_name == "CompassScarlet");
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] { return worker_finished; });
        }
        PluginPrepResult rs2 = poll_until_done(coord, "scarlet");
        assert(rs2.status == PluginPrepStatus::Ready);
        assert(build_calls == 2);
        assert(fail_calls == 0);
    }

    // 4. Async build failure -> on_failed invoked once with non-empty reason; retry after failure succeeds.
    {
        auto poll_until_done = [](PluginPrepCoordinator &c, const std::string &slot) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
            PluginPrepResult r{};
            do {
                r = c.prepare(slot);
                if (r.status != PluginPrepStatus::Preparing) return r;
                std::this_thread::yield();
            } while (std::chrono::steady_clock::now() < deadline);
            return r;
        };
        std::mutex mu;
        std::condition_variable cv;
        bool worker_done = false;
        bool should_succeed = false;
        bool ready = false;
        int fail_calls = 0;
        std::string failed_mod, failed_why;

        PluginPrepHooks hooks;
        hooks.is_ready = [&](const std::string &) { return ready; };
        hooks.find_pending_mod = [&](const std::string &) { return ready ? "" : "CompassMod"; };
        hooks.build_plugin = [&](const std::string &, std::string &why) {
            bool ok = should_succeed;
            if (!ok) why = "clang missing";
            else ready = true;
            {
                std::lock_guard<std::mutex> lk(mu);
                worker_done = true;
            }
            cv.notify_all();
            return ok;
        };
        hooks.on_failed = [&](const std::string &m, const std::string &w) {
            fail_calls++;
            failed_mod = m;
            failed_why = w;
        };

        PluginPrepCoordinator coord(std::move(hooks));
        assert(coord.prepare("violet").status == PluginPrepStatus::Preparing);
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] { return worker_done; });
        }
        PluginPrepResult rf = poll_until_done(coord, "violet");
        assert(rf.status == PluginPrepStatus::Failed);
        assert(rf.mod_name == "CompassMod");
        assert(rf.error_detail == "clang missing");
        assert(fail_calls == 1 && failed_mod == "CompassMod" && failed_why == "clang missing");
        assert(!coord.is_preparing());

        // 6. Retry after failure now succeeds cleanly.
        {
            std::lock_guard<std::mutex> lk(mu);
            worker_done = false;
            should_succeed = true;
        }
        assert(coord.prepare("violet").status == PluginPrepStatus::Preparing);
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] { return worker_done; });
        }
        assert(poll_until_done(coord, "violet").status == PluginPrepStatus::Ready);
        assert(fail_calls == 1);
    }

    // 5. Synchronous thread-launch failure -> routes immediately through on_failed & returns Failed.
    {
        int fail_calls = 0;
        std::string failed_mod, failed_why;
        PluginPrepHooks hooks;
        hooks.is_ready = [](const std::string &) { return false; };
        hooks.find_pending_mod = [](const std::string &) { return std::string("CompassMod"); };
        hooks.build_plugin = [](const std::string &, std::string &) { return true; };
        hooks.on_failed = [&](const std::string &m, const std::string &w) {
            fail_calls++;
            failed_mod = m;
            failed_why = w;
        };
        hooks.spawn_thread = [](std::thread &, std::function<void()>) { return false; };

        PluginPrepCoordinator coord(std::move(hooks));
        PluginPrepResult r = coord.prepare("violet");
        assert(r.status == PluginPrepStatus::Failed);
        assert(r.mod_name == "CompassMod");
        assert(!r.error_detail.empty());
        assert(fail_calls == 1 && failed_mod == "CompassMod" && !failed_why.empty());
        assert(!coord.is_preparing());
    }

    // 8. shutdown() while worker is in-flight joins cleanly (zero UAF/race under ASan/TSan).
    {
        std::mutex mu;
        std::condition_variable cv;
        bool started = false;
        bool release = false;
        std::atomic<bool> finished{false};

        PluginPrepHooks hooks;
        hooks.is_ready = [](const std::string &) { return false; };
        hooks.find_pending_mod = [](const std::string &) { return std::string("SlowMod"); };
        hooks.build_plugin = [&](const std::string &, std::string &) {
            {
                std::lock_guard<std::mutex> lk(mu);
                started = true;
            }
            cv.notify_all();
            {
                std::unique_lock<std::mutex> lk(mu);
                cv.wait(lk, [&] { return release; });
            }
            finished.store(true);
            return true;
        };

        PluginPrepCoordinator coord(std::move(hooks));
        assert(coord.prepare("violet").status == PluginPrepStatus::Preparing);
        {
            std::unique_lock<std::mutex> lk(mu);
            cv.wait(lk, [&] { return started; });
        }
        std::thread releaser([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            {
                std::lock_guard<std::mutex> lk(mu);
                release = true;
            }
            cv.notify_all();
        });
        coord.shutdown();
        assert(finished.load());
        assert(!coord.is_preparing());
        releaser.join();
    }

    // 8b. shutdown() asks a running build to give up instead of waiting for all of it, that isn't a failed build (the mod
    //     stays on), and the next build isn't born cancelled.
    {
        std::atomic<bool> cancel{false}, entered{false};
        int fail_calls = 0;
        std::atomic<int> cancelled_builds{0}, whole_builds{0};
        std::atomic<bool> endless{true};
        PluginPrepHooks hooks;
        hooks.is_ready = [&](const std::string &) { return whole_builds.load() > 0; };
        hooks.find_pending_mod = [](const std::string &) { return std::string("SlowMod"); };
        hooks.set_cancel = [&](bool on) { cancel = on; };
        hooks.build_plugin = [&](const std::string &, std::string &why) {
            entered = true;
            while (endless && !cancel) std::this_thread::sleep_for(std::chrono::milliseconds(1));  // (hangs here without the request)
            if (cancel) { why = "cancelled"; cancelled_builds++; return false; }
            whole_builds++;
            return true;
        };
        hooks.on_failed = [&](const std::string &, const std::string &) { fail_calls++; };
        PluginPrepCoordinator coord(std::move(hooks));
        assert(coord.prepare("violet").status == PluginPrepStatus::Preparing);
        while (!entered) std::this_thread::yield();
        coord.shutdown();
        assert(cancelled_builds == 1 && fail_calls == 0 && !coord.is_preparing());
        coord.shutdown();  // (again: nothing left to do)
        endless = false;
        assert(coord.prepare("violet").status == PluginPrepStatus::Preparing);
        while (coord.is_preparing()) std::this_thread::yield();
        assert(coord.prepare("violet").status == PluginPrepStatus::Ready);
        assert(whole_builds == 1 && fail_calls == 0);
    }

    // 8c. A build that throws is a failed build with a reason, not the end of the program.
    {
        std::string why;
        PluginPrepHooks hooks;
        hooks.is_ready = [](const std::string &) { return false; };
        hooks.find_pending_mod = [](const std::string &) { return std::string("ThrowingMod"); };
        hooks.build_plugin = [](const std::string &, std::string &) -> bool { throw std::runtime_error("no memory"); };
        hooks.on_failed = [&](const std::string &, const std::string &w) { why = w; };
        PluginPrepCoordinator coord(std::move(hooks));
        assert(coord.prepare("violet").status == PluginPrepStatus::Preparing);
        while (coord.is_preparing()) std::this_thread::yield();
        assert(coord.prepare("violet").status == PluginPrepStatus::Failed && why == "no memory");
    }

    // 9. LauncherController::is_globally_busy() blocks conflicting actions during plugin_preparing.
    {
        fs::path root = tmp / "busy_gating";
        fs::create_directories(root);
        MockUpdater upd;
        int mod_drops = 0, save_import_runs = 0;

        LauncherBackendHooks ch;
        ch.probe_installation = [&](GameSlot s) {
            GameInstallation info;
            info.slot = s;
            info.readiness = GameReadiness::Ready;
            info.install_dir = (root / (s == GameSlot::Scarlet ? "games/scarlet" : "extracted")).string();
            return info;
        };
        ch.probe_save = [](GameSlot) { return SaveSummary{}; };
        ch.load_party = [](GameSlot) { return std::vector<PartyMon>{}; };
        ch.handle_mod_drop = [&](const std::string &) { mod_drops++; };
        ch.save_hooks.resolve_save_root = [&](GameSlot) { return (root / "save").string(); };
        ch.save_hooks.on_finished = [&](const SaveOpResult &) { save_import_runs++; };

        LauncherController ctrl(std::move(ch), &upd);
        ctrl.initialize("v0.26.0", root.string(), "Vulkan", GameSlot::Violet, 1, false);

        assert(!ctrl.is_globally_busy());
        ctrl.set_plugin_preparing(true, "CompassMod");
        assert(ctrl.is_globally_busy());

        assert(!ctrl.switch_active_game(GameSlot::Scarlet));
        assert(!ctrl.navigate_to(NavSection::Pokemon));
        assert(!ctrl.navigate_to(NavSection::Settings));
        assert(ctrl.navigate_to(NavSection::Tools));  // Non-mutating view navigation stays allowed
        assert(!ctrl.request_setup(GameSlot::Violet));
        assert(!ctrl.request_compile_only(GameSlot::Violet));
        assert(!ctrl.request_recompile(GameSlot::Violet));
        assert(!ctrl.request_import_save(GameSlot::Violet, (root / "in").string()));
        assert(!ctrl.request_export_save(GameSlot::Violet, (root / "out.zip").string()));
        ctrl.open_confirm_delete_files(GameSlot::Violet);
        assert(ctrl.state().confirm_modal.kind == PendingConfirmKind::None);
        ctrl.open_confirm_clear_cache(GameSlot::Violet);
        assert(ctrl.state().confirm_modal.kind == PendingConfirmKind::None);
        ctrl.set_tools_subtab(ToolsSubTab::Mods);
        ctrl.handle_file_drop((root / "mod.zip").string(), false);
        assert(mod_drops == 0);

        // Once plugin_preparing clears, gating releases immediately.
        ctrl.set_plugin_preparing(false, {});
        assert(!ctrl.is_globally_busy());
        assert(ctrl.switch_active_game(GameSlot::Scarlet));
        assert(ctrl.navigate_to(NavSection::Pokemon));
        ctrl.shutdown();
        assert(save_import_runs == 0);
    }
}

static void test_worker_sync_and_poll_window(const fs::path &tmp) {
    // 1. Back-to-back PokemonWorkflow::poll() -> immediate apply_edits() loop (zero jobs.wait() in caller!).
    //    Before the fix, poll() cleared st_.busy before JobRunner finished deregistering kJobKey,
    //    causing an immediate apply_edits() in the same frame to fail silently under TSan.
    {
        JobRunner jobs;
        NotificationCenter toasts;
        MockM4Client client;
        std::atomic<int> save_ver{1};
        std::atomic<int> mutated_events{0};
        std::atomic<uint64_t> fake_clock{5000};
        fs::path sr = tmp / "pk_poll_window";
        fs::create_directories(sr / "save_0");

        PokemonWorkflowDeps deps;
        deps.resolve_save_root = [&](GameSlot) { return sr.string(); };
        deps.save_key = [&](GameSlot) { return "violet|100|" + std::to_string(save_ver.load()); };
        deps.ui_lang_code = []() { return std::string("en"); };
        deps.now_ms = [&]() -> uint64_t { return fake_clock.load(); };
        deps.create_backup = [](GameSlot, std::string &out) {
            out = "save/backup-poll";
            return true;
        };
        deps.on_save_mutated = [&](GameSlot) {
            save_ver.fetch_add(1);
            mutated_events.fetch_add(1);
        };

        PokemonWorkflow wf(jobs, client, toasts, std::move(deps));
        wf.select_slot(GameSlot::Violet);
        wf.poll();  // kicks List
        for (int spin = 0; spin < 5000 && wf.state().busy; spin++) {
            wf.poll();
            if (wf.state().busy) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        assert(!wf.state().busy && wf.state().loaded);

        // Repeat 15 back-to-back edit -> Check -> poll -> immediate Apply cycles without jobs.wait()!
        for (int iter = 0; iter < 15; iter++) {
            pk::Values ed = wf.state().save.at(-1, 0)->v;
            ed.level = 50 + iter;
            wf.set_edit({-1, 0}, ed);
            fake_clock.fetch_add(1000);
            wf.poll();  // kicks Check
            assert(wf.state().busy);
            for (int spin = 0; spin < 5000 && wf.state().busy; spin++) {
                wf.poll();
                if (wf.state().busy) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            assert(!wf.state().busy);
            assert(wf.state().checked_rev == wf.state().rev);
            // Immediately invoke apply_edits() on the very next instruction after poll() observed !busy!
            assert(wf.apply_edits());
            for (int spin = 0; spin < 5000 && wf.state().busy; spin++) {
                wf.poll();
                if (wf.state().busy) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
            assert(!wf.state().busy);
            assert(!wf.state().status_error);
        }
        assert(mutated_events.load() == 15);
        jobs.shutdown();
    }

    // 2. Read-only cancellation hook in CheatWorkflow (exit_code == -2 does not poison state).
    {
        class CancelAwareClient final : public IZaImportClient {
        public:
            std::atomic<int> cancel_hooks_seen{0};
            bool available() const override { return true; }
            ZaImportCallResult query_cheat(const std::string &, const std::string &,
                                           const std::string &, const std::string &) override {
                return {0, "state: owned=1 pokedex_known=1 pokedex_complete=1 can_remove=1 caught=400/400", ""};
            }
            ZaImportCallResult query_cheat_cancellable(const std::string &, const std::string &,
                                                       const std::string &, const std::string &,
                                                       const std::function<bool()> &is_cancelled) override {
                if (is_cancelled) cancel_hooks_seen.fetch_add(1);
                return {-2, "error: cancelled", ""};
            }
            ZaImportCallResult mutate_cheats(const std::string &, const std::string &,
                                             const std::vector<std::pair<std::string, int>> &,
                                             const std::string &, const std::string &) override {
                return {0, "ok: applied", ""};
            }
            ZaImportCallResult run_pokemon(const std::vector<std::string> &, const std::string &) override {
                return {0, "", "{}"};
            }
        };

        JobRunner jobs;
        NotificationCenter toasts;
        CancelAwareClient client;
        CheatWorkflowDeps deps;
        deps.resolve_save_root = [&](GameSlot) { return (tmp / "cheat_cancel").string(); };
        deps.file_exists = [](const std::string &) { return true; };
        deps.save_fingerprint = [](const std::string &s, const std::string &) { return s + "|1"; };

        CheatWorkflow wf(jobs, client, toasts, std::move(deps));
        assert(wf.refresh_shiny_charm(GameSlot::Violet, true));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        auto snap = wf.snapshot();
        assert(client.cancel_hooks_seen.load() == 1);
        assert(!snap.query_running);
        assert(!snap.shiny_charm.valid);
        assert(snap.shiny_charm.err.empty());  // Cancelled query must not leave an error banner
        jobs.shutdown();
    }

    // 3. FileSizeCache skips unreadable/transient child directory without aborting the whole scan.
    {
        fs::path dir = tmp / "fsc_resilient";
        fs::path readable = dir / "readable.bin";
        fs::path locked = dir / "locked_child";
        fs::create_directories(locked);
        write_bytes(readable, std::string(4096, 'Z'));
#ifndef _WIN32
        std::error_code ec;
        fs::permissions(locked, fs::perms::none, fs::perm_options::replace, ec);
        uint64_t bytes = 0;
        bool ok = FileSizeCache::scan_directory_bytes(dir.string(), nullptr, bytes);
        fs::permissions(locked, fs::perms::owner_all, fs::perm_options::replace, ec);
        assert(ok);
        assert(bytes == 4096);
#else
        uint64_t bytes = 0;
        assert(FileSizeCache::scan_directory_bytes(dir.string(), nullptr, bytes));
        assert(bytes == 4096);
#endif
    }
}

// ---- Save .zip round trip and foreign archives (the regression: exports became real ZIPs, imports still went to tar,
// and GNU tar can't read a ZIP). `arc` holds the archives build_import_archives() makes with Python's zipfile/tarfile.
static std::vector<std::string> tree_listing(const fs::path &root) {
    std::vector<std::string> out;
    if (!fs::exists(root)) return out;
    for (const auto &e : fs::recursive_directory_iterator(root)) {
        std::string rel = e.path().lexically_relative(root).generic_u8string();
        out.push_back(e.is_directory() ? rel + "/" : rel + "=" + read_bytes(e.path()));
    }
    std::sort(out.begin(), out.end());
    return out;
}

static void test_save_zip_import(const fs::path &tmp, const fs::path &arc) {
    const fs::path root = tmp / "zip_import", v_root = root / "save", s0 = v_root / "save_0";
    JobRunner jobs;
    int tool_calls = 0;
    auto run_import = [&](SaveWorkflow &wf, const fs::path &file) {
        assert(wf.start_import(GameSlot::Violet, file.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(!wf.is_busy());
        for (const char *left : {".import", ".import.log", ".staging_save_0"}) assert(!fs::exists(v_root / left));
        return wf.last_result();
    };
    auto hooks_with = [&](bool with_tool) {
        SaveBackendHooks h;
        h.resolve_save_root = [&](GameSlot) { return v_root.u8string(); };
        // No archive tool at all (bsdtar absent, GNU tar no help): a ZIP must not ask for one.
        if (with_tool) h.extract_zip = [&](const std::string &, const std::string &, const std::string &) { tool_calls++; return false; };
        return h;
    };

    // 1. Export -> change the save -> import that export: every byte is back, with nested folders, an empty file, non-ASCII
    // names and a file larger than the copy buffers.
    write_bytes(s0 / "main", "ROUND_TRIP_MAIN");
    write_bytes(s0 / "empty.bin", "");
    write_bytes(s0 / "a" / "b" / "deep.bin", std::string(200000, '\x5a') + "tail");
    write_bytes(s0 / fs::u8path("cópia ção") / fs::u8path("存档.bin"), "UNICODE_BYTES");
    const std::vector<std::string> original = tree_listing(s0);
    for (bool with_tool : {false, true}) {
        SaveWorkflow wf(jobs, hooks_with(with_tool));
        const fs::path zip = root / fs::u8path(with_tool ? "exportação 1.zip" : "exportação 2.zip");
        assert(wf.start_export(GameSlot::Violet, zip.u8string()));
        jobs.wait(SaveWorkflow::kJobKey);
        assert(wf.last_result().ok);
        fs::remove_all(s0);
        write_bytes(s0 / "main", "NEWER_SAVE");
        const SaveOpResult r = run_import(wf, zip);
        assert(r.ok);
        assert(tree_listing(s0) == original);
        assert(read_bytes(fs::u8path(r.backup_path) / "main") == "NEWER_SAVE");
    }
    assert(tool_calls == 0);

    // 2. ZIPs from elsewhere: Deflate, streamed (sizes after the data), a zip of the whole "save" folder, names in
    // Windows' OEM code page.
    for (const char *name : {"deflate.zip", "streamed.zip", "save_folder.zip", "oem_name.zip"}) {
        SaveWorkflow wf(jobs, hooks_with(false));
        assert(run_import(wf, arc / name).ok);
        assert(read_bytes(s0 / "main") == std::string("FOREIGN_") + name);
    }

    // 3. Damaged and hostile ZIPs: refused, no tool asked to try them again, the save and everything around it as it was.
    write_bytes(s0 / "main", "KEEP_ME");
    const std::vector<std::string> before = tree_listing(root);
    for (const char *name : {"truncated.zip", "bad_crc.zip", "bad_deflate.zip", "header_only.zip", "dotdot.zip", "backslash.zip",
                             "absolute.zip", "drive.zip", "symlink.zip", "late_dotdot.zip", "encrypted.zip"}) {
        SaveWorkflow wf(jobs, hooks_with(true));
        const SaveOpResult r = run_import(wf, arc / name);
        assert(!r.ok);
        assert(r.message == "That .zip is damaged or isn't safe to open. Nothing was changed.");
        assert(tree_listing(root) == before);
    }
    assert(tool_calls == 0);
    {   // a sound ZIP without a save in it
        SaveWorkflow wf(jobs, hooks_with(false));
        const SaveOpResult r = run_import(wf, arc / "no_save.zip");
        assert(!r.ok && r.message.find("No save found") == 0);
        assert(tree_listing(root) == before);
    }

    // 4. Anything that isn't a ZIP still goes to the tool, whatever its name: Linux exports up to v0.26.0 are TARs
    // named .zip.
    {
        SaveWorkflow wf(jobs, hooks_with(true));
        const SaveOpResult r = run_import(wf, arc / "legacy_tar.zip");
        assert(!r.ok && tool_calls == 1);  // (this tool fails)
        assert(tree_listing(root) == before);
        SaveWorkflow none(jobs, hooks_with(false));
        assert(!run_import(none, arc / "legacy_tar.zip").ok);
        assert(tree_listing(root) == before);
    }
#ifndef _WIN32
    {
        SaveBackendHooks h = hooks_with(false);
        h.extract_zip = [](const std::string &file, const std::string &dest, const std::string &) {
            return std::system(("tar -x -f '" + file + "' -C '" + dest + "'").c_str()) == 0;
        };
        SaveWorkflow wf(jobs, std::move(h));
        assert(run_import(wf, arc / "legacy_tar.zip").ok);
        assert(read_bytes(s0 / "main") == "FOREIGN_legacy_tar.zip");
    }
#endif
    jobs.shutdown();
}

// ---- Destructive actions while a save operation runs (the regression: is_globally_busy() replaced checks that covered
// the save operations, and "Delete game files" ran in the middle of an export).
static void test_save_ops_block_destructive_actions(const fs::path &tmp) {
    enum class End { Success, Failure, Exception, Cancel };
    struct Gate {  // holds the worker inside the operation until open()
        std::mutex m;
        std::condition_variable cv;
        bool inside = false, opened = false;
        void pass() {
            std::unique_lock<std::mutex> lk(m);
            inside = true;
            cv.notify_all();
            cv.wait(lk, [&] { return opened; });
        }
        void wait_inside() {
            std::unique_lock<std::mutex> lk(m);
            cv.wait(lk, [&] { return inside; });
        }
        void open() {
            { std::lock_guard<std::mutex> lk(m); opened = true; }
            cv.notify_all();
        }
    };
    int n = 0;
    auto scenario = [&](SaveOpKind op, const char *plain_job, End end) {
        const fs::path root = tmp / ("save_gate_" + std::to_string(n++));
        write_bytes(root / "save" / "save_0" / "main", "CURRENT");
        write_bytes(root / "save" / "backup-20260101-000000" / "main", "BACKUP");
        write_bytes(root / "in" / "main", "IMPORTED");
        Gate gate;
        std::atomic<int> deletes{0}, clears{0}, imports{0};
        std::atomic<bool> hold{true};
        int pickers = 0, mod_drops = 0;
        MockUpdater upd;
        LauncherBackendHooks h;
        h.probe_installation = [&](GameSlot s) {
            GameInstallation g;
            g.slot = s;
            g.readiness = GameReadiness::Ready;
            g.install_dir = (root / "game").u8string();
            return g;
        };
        h.delete_game_files = [&](const std::string &, std::string &) { deletes++; return true; };
        h.clear_build_cache = [&](const std::string &, std::string &) { clears++; return true; };
        h.build_hooks.import_files = [&](const std::string &, const std::string &, const JobContext &, SetupFailure &, std::string &) {
            imports++;
            return true;
        };
        h.build_hooks.compile_code = [&](const std::string &, const JobContext &, SetupFailure &, std::string &) { imports++; return true; };
        h.open_save_import_picker = [&](GameSlot) { pickers++; };
        h.open_save_export_picker = [&](GameSlot) { pickers++; };
        h.handle_mod_drop = [&](const std::string &) { mod_drops++; };
        h.save_hooks.resolve_save_root = [&](GameSlot) { return (root / "save").u8string(); };
        h.save_hooks.acquire_edit_lock = [&](const std::string &, void **handle, bool &busy) {  // (runs in the worker, in all three)
            if (hold.exchange(false)) gate.pass();
            *handle = nullptr;
            busy = (end == End::Failure);
            if (end == End::Exception) throw std::runtime_error("injected failure");
            return !busy;
        };
        LauncherController c(std::move(h), &upd);
        c.initialize("v0.26.0", root.u8string(), "Vulkan", GameSlot::Violet, 0, false);
        c.set_setup_source_dir((root / "in").u8string());
        c.tick();

        const fs::path out = root / "out.zip";
        const std::string backup = (root / "save" / "backup-20260101-000000").u8string();
        // The confirmation is already on screen when the operation starts: Confirm must refuse too.
        c.open_confirm_delete_files(GameSlot::Violet);
        assert(c.state().confirm_modal.kind == PendingConfirmKind::DeleteGameFiles);
        const PendingConfirmModal delete_modal = c.state().confirm_modal;
        const char *key = plain_job ? plain_job : SaveWorkflow::kJobKey;
        if (plain_job) assert(c.jobs().start(plain_job, [&](const JobContext &) -> JobResult { gate.pass(); return {true, false, ""}; }));
        else if (op == SaveOpKind::Export) assert(c.request_export_save(GameSlot::Violet, out.u8string()));
        else if (op == SaveOpKind::Import) assert(c.request_import_save(GameSlot::Violet, (root / "in").u8string()));
        else {
            PendingConfirmModal m;
            m.kind = PendingConfirmKind::RestoreBackup;
            m.target_slot = GameSlot::Violet;
            m.target_path = backup;
            c.mutable_state_for_tests().confirm_modal = m;
            c.confirm_pending_modal();
        }
        gate.wait_inside();

        // round 0: before the next tick(). 1: after it. 2: with the UI's copy of the state wrong - the action asks the
        // workers themselves.
        for (int round = 0; round < 3; round++) {
            if (round == 1) c.tick();
            if (round == 2) c.mutable_state_for_tests().save_op_busy = false;
            assert(c.is_exclusive_action_blocked());
            for (PendingConfirmKind k : {PendingConfirmKind::DeleteGameFiles, PendingConfirmKind::ClearBuildCache,
                                         PendingConfirmKind::RestoreBackup}) {
                PendingConfirmModal m = delete_modal;
                m.kind = k;
                m.target_path = backup;
                c.mutable_state_for_tests().confirm_modal = m;
                c.confirm_pending_modal();
                assert(!c.jobs().is_running("delete_game_files") && !c.jobs().is_running("clear_build_cache"));
            }
            c.open_confirm_delete_files(GameSlot::Violet);
            c.open_confirm_delete_files(GameSlot::Scarlet);
            c.open_confirm_clear_cache(GameSlot::Violet);
            c.open_confirm_restore_backup(GameSlot::Violet, backup, "b");
            assert(c.state().confirm_modal.kind == PendingConfirmKind::None);
            assert(!c.request_setup(GameSlot::Violet));
            assert(!c.request_compile_only(GameSlot::Violet));
            assert(!c.request_recompile(GameSlot::Violet));
            assert(!c.switch_active_game(GameSlot::Scarlet));
            assert(!c.request_play());
            assert(!c.request_import_save(GameSlot::Violet, (root / "in").u8string()));
            assert(!c.request_export_save(GameSlot::Violet, (root / "second.zip").u8string()));
            c.request_choose_save_import(GameSlot::Violet);
            c.request_choose_save_export(GameSlot::Violet);
            assert(pickers == 0);
            // What touches neither the game files nor the save goes on.
            assert(!c.is_globally_busy());
            assert(c.navigate_to(NavSection::Settings) && c.navigate_to(NavSection::Pokemon) && c.navigate_to(NavSection::Tools));
            c.set_tools_subtab(ToolsSubTab::Mods);
            c.handle_file_drop("/x/mod.zip", false);
            assert(mod_drops == round + 1);
            c.set_saves_slot(GameSlot::Scarlet);
            assert(c.select_gameplay_profile(GameplayProfileKind::Vanilla));
        }
        assert(deletes == 0 && clears == 0 && imports == 0);
        assert(!fs::exists(root / "second.zip"));

        if (end == End::Cancel) c.jobs().cancel(key);
        gate.open();
        c.jobs().wait(key);
        c.tick();
        if (!plain_job) {
            const bool want_ok = (end == End::Success || end == End::Cancel);  // (never cut short halfway: it ends, whole)
            assert(c.save_workflow().last_result().kind == op);
            assert(c.save_workflow().last_result().ok == want_ok);
            assert(!c.save_workflow().is_busy());
            const std::string now = read_bytes(root / "save" / "save_0" / "main");
            assert(now == (!want_ok || op == SaveOpKind::Export ? "CURRENT" : op == SaveOpKind::Import ? "IMPORTED" : "BACKUP"));
            assert(fs::exists(out) == (want_ok && op == SaveOpKind::Export));
        }
        // Released: the same delete now runs, and saves work again.
        assert(!c.state().save_op_busy && !c.is_exclusive_action_blocked());
        c.open_confirm_delete_files(GameSlot::Violet);
        c.confirm_pending_modal();
        assert(!c.request_export_save(GameSlot::Violet, out.u8string()) || deletes == 1);  // (and the other way round)
        c.jobs().wait("delete_game_files");
        assert(deletes == 1);
        c.shutdown();
    };
    for (SaveOpKind op : {SaveOpKind::Export, SaveOpKind::Import, SaveOpKind::Restore})
        for (End end : {End::Success, End::Failure, End::Exception, End::Cancel}) scenario(op, nullptr, end);
    scenario(SaveOpKind::None, "cheat_apply", End::Success);
    scenario(SaveOpKind::None, "pokemon_op", End::Success);
}

// An export holds every folder of the save however deep, or says it failed: never a ZIP with some of them left out.
static void test_export_leaves_nothing_out(const fs::path &tmp) {
    const fs::path root = tmp / "deep_export";
    fs::path d = root / "save_0";
    fs::create_directories(d);
    write_bytes(d / "main", "MAIN");
    for (int i = 0; i < 12; i++) d /= "d" + std::to_string(i);
    fs::create_directories(d);
    write_bytes(d / "deepest.bin", "DEEP");
    const fs::path zip = tmp / "deep.zip";
    assert(save_write_zip_archive(root.u8string(), zip.u8string()));
    const std::string all = read_bytes(zip);
    assert(all.find("d11/deepest.bin") != std::string::npos);
    for (int i = 12; i < 40; i++) d /= "d" + std::to_string(i);
    fs::create_directories(d);
    write_bytes(d / "too_deep.bin", "DEEP");
    fs::remove(zip);
    assert(!save_write_zip_archive(root.u8string(), zip.u8string()));
}

static void test_install_location(const fs::path &tmp) {
    const auto src = tmp / "original", drive = tmp / "SSD externo", dest = drive / "violet";
    for (const auto &p : {src / "exefs", src / ".gamebuild", src / "aoc", drive})
        fs::create_directories(p);
    std::ofstream(src / "exefs/main") << "header";
    std::ofstream(src / "romfs.bin", std::ios::binary) << std::string(1100000, 'x');
    std::ofstream(src / "aoc/data") << "dlc";
    std::ofstream(src / ".gamebuild/chunk") << "object";
    std::ofstream(src / "lasgame.so") << "library";
    std::ofstream(src / "unrelated") << "private";
    assert(location::empty_target(drive) && !location::empty_target(src));
    assert(!location::valid_path(std::string(512, 'x')));
    assert(location::overlap(src, src / "nested") && !location::overlap(src, drive));
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    JobContext ctx(1, "copy", cancel, [&](float, const std::string &) { cancel->store(true); });
    assert(!location::copy_install(src.u8string(), (src / "nested").u8string(), ctx).ok);
    assert(location::copy_install(src.u8string(), (drive / "cancel").u8string(), ctx).cancelled);
    assert(!fs::exists(drive / "cancel") && fs::exists(src / "romfs.bin"));
    cancel->store(false);
    assert(!location::copy_install(src.u8string(), (drive / "cancel").u8string(), ctx).ok);

    MockUpdater upd;
    LauncherBackendHooks hooks;
    std::string selected;
    hooks.probe_installation = [&](GameSlot slot) {
        GameInstallation game;
        if (slot == GameSlot::Violet) {
            game.install_dir = selected.empty() ? src.u8string() : selected;
            game.readiness = GameReadiness::Ready;
        }
        return game;
    };
    hooks.set_custom_game_folder = [&](GameSlot slot, const std::string &path, std::string &) {
        assert(slot == GameSlot::Violet);
        selected = path;
        return true;
    };
    LauncherController c(std::move(hooks), &upd);
    c.initialize("v0", tmp.u8string(), "Vulkan", GameSlot::Violet, 0, false);
    c.copy_game_folder(GameSlot::Violet, drive.u8string());
    assert(c.is_exclusive_action_blocked());
    c.jobs().wait("copy_install");
    assert(selected.empty());
    c.tick();
    assert(selected == dest.u8string() && !c.is_exclusive_action_blocked());
    for (auto name : {"exefs/main", "romfs.bin", "aoc/data", ".gamebuild/chunk", "lasgame.so"})
        assert(fs::file_size(src / name) == fs::file_size(dest / name));
    assert(!fs::exists(dest / "unrelated"));
    assert(!location::copy_install(src.u8string(), dest.u8string(), ctx).ok);
    assert(fs::exists(drive / "cancel.partial"));
    assert(!location::can_import(src.u8string(), dest.u8string()));
    assert(!location::can_import(src.u8string(), (drive / "missing").u8string()));
    c.reset_custom_game_folder(GameSlot::Violet);
    assert(selected.empty() && fs::exists(dest / "romfs.bin"));
    c.shutdown();
}

// A file dropped or picked while something runs is said to be refused (it used to vanish without a word).
static void test_refused_files_are_said(const fs::path &tmp) {
    const fs::path root = tmp / "refused";
    fs::create_directories(root / "save" / "save_0");
    MockUpdater upd;
    LauncherBackendHooks hooks;
    int drops = 0;
    hooks.handle_mod_drop = [&](const std::string &) { drops++; };
    hooks.save_hooks.resolve_save_root = [&](GameSlot) { return (root / "save").u8string(); };
    LauncherController c(std::move(hooks), &upd);
    c.initialize("v0", root.u8string(), "Vulkan", GameSlot::Violet, 0, false);
    const auto refused = [&] {
        const auto t = c.notifications().snapshot();
        const bool r = !t.empty() && t.back().kind == ToastKind::Warning && t.back().detail.find("The file was not used") == 0;
        c.notifications().clear();
        return r;
    };
    c.notifications().clear();
    c.navigate_to(NavSection::Tools);
    c.set_tools_subtab(ToolsSubTab::Mods);
    c.set_plugin_preparing(true, "Compass");
    c.handle_file_drop("/x/mod.zip", false);
    assert(drops == 0 && refused());
    assert(!c.request_import_save(GameSlot::Violet, "/x/save.zip") && refused());
    assert(!c.request_export_save(GameSlot::Violet, (root / "o.zip").u8string()) && refused());
    c.set_plugin_preparing(false);
    c.handle_file_drop("/x/mod.zip", false);
    assert(drops == 1 && !refused());
    assert(!c.request_import_save(GameSlot::Violet, "") && !refused());  // (a dialog that was cancelled)
    c.shutdown();
}

int main(int argc, char **argv) {
    assert(argc >= 3);
    fs::path tmp = fs::u8path(argv[1]);
    fs::create_directories(tmp);

    test_gameplay_profiles_all_scenarios(tmp);
    test_controller_save_isolation_c7_and_workflows(tmp);
    test_h8_file_size_cache_restart_and_h12_job_runner(tmp);
    test_stage3a_save_workflow_and_isolation(tmp);
    test_stage3e_updates_and_diagnostics(tmp);
    test_stage3c_pokemon_workflow_isolation_and_guards(tmp);
    test_m4_save_cheat_pokemon_hardening(tmp);
    test_plugin_prep_coordinator_and_busy_gating(tmp);
    test_worker_sync_and_poll_window(tmp);
    test_save_zip_import(tmp, fs::u8path(argv[2]));
    test_save_ops_block_destructive_actions(tmp);
    test_export_leaves_nothing_out(tmp);
    test_refused_files_are_said(tmp);
    test_install_location(tmp);

    std::printf("ok: milestone 2.5 + 3A + 3C + 3E + M4 hardening + plugin_prep & worker-sync tests passed\n");
    return 0;
}
'''

# Direct empirical reproducer test compiled against the REAL runtime/nvn/vulkan/imgui_glue.cpp
# using lightweight mock headers for Vulkan + ImGui, proving C1 (cross-context shutdown isolation)
# and C2 (between-frame deferred retirement without mid-frame vkDeviceWaitIdle or GPU UAF).
VK_MOCK_IMGUI_H = r'''
#pragma once
#include <cstdint>
struct ImGuiContext { int id; };
struct ImGuiIO { void *BackendRendererUserData = nullptr; };
namespace ImGui {
    ImGuiContext *GetCurrentContext();
    void SetCurrentContext(ImGuiContext *ctx);
    ImGuiIO &GetIO();
}
'''

VK_MOCK_IMGUI_VK_H = r'''
#pragma once
#include <cstdint>
#include "imgui.h"
typedef void *VkInstance;
typedef void *VkPhysicalDevice;
typedef void *VkDevice;
typedef void *VkQueue;
typedef void *VkPipelineCache;
typedef void *VkRenderPass;
typedef void *VkCommandBuffer;
typedef void *VkSampler;
typedef void *VkBuffer;
typedef uint64_t VkImage;
typedef uint64_t VkImageView;
typedef uint64_t VkDescriptorSet;
typedef uint64_t VmaAllocator;
typedef uint64_t VmaAllocation;
#define VK_NULL_HANDLE 0
enum VkResult { VK_SUCCESS = 0, VK_ERROR_OUT_OF_DEVICE_MEMORY = -2 };
enum VkFormat { VK_FORMAT_UNDEFINED = 0, VK_FORMAT_R8G8B8A8_UNORM = 37 };
enum VkImageLayout { VK_IMAGE_LAYOUT_UNDEFINED = 0, VK_IMAGE_LAYOUT_GENERAL = 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL = 2 };
enum VkImageType { VK_IMAGE_TYPE_2D = 1 };
enum VkImageViewType { VK_IMAGE_VIEW_TYPE_2D = 1 };
enum VkImageTiling { VK_IMAGE_TILING_OPTIMAL = 0 };
enum VkSampleCountFlagBits { VK_SAMPLE_COUNT_1_BIT = 1 };
enum VkImageUsageFlagBits { VK_IMAGE_USAGE_TRANSFER_DST_BIT = 2, VK_IMAGE_USAGE_SAMPLED_BIT = 4 };
enum VkImageAspectFlagBits { VK_IMAGE_ASPECT_COLOR_BIT = 1 };
enum VkStructureType {
    VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO = 14,
    VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO = 15,
    VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR = 1000044002
};
enum VmaMemoryUsage { VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE = 8 };
struct VkExtent3D { uint32_t width, height, depth; };
struct VkImageCreateInfo {
    VkStructureType sType;
    VkImageType imageType;
    VkFormat format;
    VkExtent3D extent;
    uint32_t mipLevels, arrayLayers;
    VkSampleCountFlagBits samples;
    VkImageTiling tiling;
    uint32_t usage;
};
struct VmaAllocationCreateInfo { VmaMemoryUsage usage; };
struct VkImageSubresourceLayers { uint32_t aspectMask, mipLevel, baseArrayLayer, layerCount; };
struct VkBufferImageCopy { uint64_t bufferOffset; VkImageSubresourceLayers imageSubresource; VkExtent3D imageExtent; };
struct VkImageSubresourceRange { uint32_t aspectMask, baseMipLevel, levelCount, baseArrayLayer, layerCount; };
struct VkImageViewCreateInfo {
    VkStructureType sType;
    VkImage image;
    VkImageViewType viewType;
    VkFormat format;
    VkImageSubresourceRange subresourceRange;
};
struct VkPipelineRenderingCreateInfoKHR {
    VkStructureType sType;
    uint32_t colorAttachmentCount;
    const VkFormat *pColorAttachmentFormats;
};
struct ImGui_ImplVulkan_InitInfo {
    uint32_t ApiVersion;
    VkInstance Instance;
    VkPhysicalDevice PhysicalDevice;
    VkDevice Device;
    uint32_t QueueFamily;
    VkQueue Queue;
    uint32_t DescriptorPoolSize;
    uint32_t MinImageCount;
    uint32_t ImageCount;
    VkSampleCountFlagBits MSAASamples;
    VkPipelineCache PipelineCache;
    bool UseDynamicRendering;
    VkRenderPass RenderPass;
    VkPipelineRenderingCreateInfoKHR PipelineRenderingCreateInfo;
};
bool ImGui_ImplVulkan_Init(ImGui_ImplVulkan_InitInfo *info);
void ImGui_ImplVulkan_Shutdown();
bool ImGui_ImplVulkan_CreateFontsTexture();
VkDescriptorSet ImGui_ImplVulkan_AddTexture(VkSampler sampler, VkImageView view, VkImageLayout layout);
void ImGui_ImplVulkan_RemoveTexture(VkDescriptorSet desc);
'''

VK_MOCK_VK_H = r'''
#pragma once
#include "imgui_impl_vulkan.h"
#include <cstdio>
#define LOG(...) do {} while (0)
#ifdef __cplusplus
extern "C" {
#endif
struct VkSpan { VkBuffer buf; uint64_t off; };
struct VkDeviceState {
    VkInstance inst;
    VkPhysicalDevice phys;
    VkDevice dev;
    uint32_t qfam;
    VkQueue queue;
    uint32_t sc_count;
    VkPipelineCache pcache;
    VkFormat sc_format;
    VmaAllocator vma;
    int vids;
};
struct VkCapsState { uint32_t api; int render_pass; };
extern VkDeviceState g_vk;
extern VkCapsState g_vkc;
VkRenderPass vkc_render_pass_for(int, const VkFormat *, VkFormat, VkFormat, VkSampleCountFlagBits, VkImageLayout);
VkResult vmaCreateImage(VmaAllocator, const VkImageCreateInfo *, const VmaAllocationCreateInfo *, VkImage *, VmaAllocation *, void *);
void vmaDestroyImage(VmaAllocator, VkImage, VmaAllocation);
VkResult vkCreateImageView(VkDevice, const VkImageViewCreateInfo *, const void *, VkImageView *);
void vkDestroyImageView(VkDevice, VkImageView, const void *);
VkResult vkDeviceWaitIdle(VkDevice);
VkCommandBuffer vk_upload_cmd(void);
void vk_image_init_layout(VkCommandBuffer, VkImage, uint32_t);
VkSpan vk_transient_copy(const void *, uint64_t, uint64_t);
VkSampler vk_default_sampler(bool);
#ifdef __cplusplus
}
#endif
'''

VK_MOCK_RECORD_H = r'''
#pragma once
#include "vk.h"
#ifdef __cplusplus
extern "C" {
#endif
void rec_drain(void);
void rec_CmdCopyBufferToImage(VkCommandBuffer, VkBuffer, VkImage, VkImageLayout, uint32_t, const VkBufferImageCopy *);
#ifdef __cplusplus
}
#endif
'''

VK_GLUE_TEST_CPP = r'''
#include "imgui.h"
#include "imgui_impl_vulkan.h"
#include "vk.h"
#include "record.h"

#include <cassert>
#include <cstdio>
#include <unordered_map>
#include <unordered_set>

extern "C" {
bool vk_imgui_backend_init(void);
void vk_imgui_backend_shutdown(void);
uint64_t vk_imgui_texture_rgba(const void *rgba, int w, int h);
void vk_imgui_texture_destroy(uint64_t tex_id);
void vk_imgui_textures_destroy_all(void);
void vk_imgui_textures_flush_retired(void);
}

extern "C" {
VkDeviceState g_vk{};
VkCapsState g_vkc{1, 0};
}

static ImGuiContext *g_cur_ctx = nullptr;
static std::unordered_map<ImGuiContext *, ImGuiIO> g_ctx_io;
static uint64_t g_next_handle = 100;
static std::unordered_map<VkDescriptorSet, ImGuiContext *> g_live_descs;
static std::unordered_set<VkImageView> g_live_views;
static std::unordered_set<VkImage> g_live_images;
static int g_wait_idle_calls = 0;
static int g_rec_drain_calls = 0;
static int g_cross_ctx_errors = 0;
static int g_midframe_free_errors = 0;
static bool g_in_frame = false;

namespace ImGui {
ImGuiContext *GetCurrentContext() { return g_cur_ctx; }
void SetCurrentContext(ImGuiContext *ctx) { g_cur_ctx = ctx; }
ImGuiIO &GetIO() { return g_ctx_io[g_cur_ctx]; }
}

bool ImGui_ImplVulkan_Init(ImGui_ImplVulkan_InitInfo *) {
    ImGui::GetIO().BackendRendererUserData = reinterpret_cast<void *>(0x1);
    return true;
}
void ImGui_ImplVulkan_Shutdown() { ImGui::GetIO().BackendRendererUserData = nullptr; }
bool ImGui_ImplVulkan_CreateFontsTexture() { return true; }

VkDescriptorSet ImGui_ImplVulkan_AddTexture(VkSampler, VkImageView, VkImageLayout) {
    VkDescriptorSet d = g_next_handle++;
    g_live_descs[d] = ImGui::GetCurrentContext();
    return d;
}
void ImGui_ImplVulkan_RemoveTexture(VkDescriptorSet desc) {
    if (g_in_frame) g_midframe_free_errors++;
    auto it = g_live_descs.find(desc);
    assert(it != g_live_descs.end());
    if (it->second != ImGui::GetCurrentContext()) g_cross_ctx_errors++;
    g_live_descs.erase(it);
}

extern "C" {
VkRenderPass vkc_render_pass_for(int, const VkFormat *, VkFormat, VkFormat, VkSampleCountFlagBits, VkImageLayout) { return nullptr; }
VkResult vmaCreateImage(VmaAllocator, const VkImageCreateInfo *, const VmaAllocationCreateInfo *, VkImage *img, VmaAllocation *alloc, void *) {
    *img = g_next_handle++;
    *alloc = *img;
    g_live_images.insert(*img);
    return VK_SUCCESS;
}
void vmaDestroyImage(VmaAllocator, VkImage img, VmaAllocation) {
    if (g_in_frame) g_midframe_free_errors++;
    assert(g_live_images.erase(img) == 1);
}
VkResult vkCreateImageView(VkDevice, const VkImageViewCreateInfo *, const void *, VkImageView *view) {
    *view = g_next_handle++;
    g_live_views.insert(*view);
    return VK_SUCCESS;
}
void vkDestroyImageView(VkDevice, VkImageView view, const void *) {
    if (g_in_frame) g_midframe_free_errors++;
    assert(g_live_views.erase(view) == 1);
}
VkResult vkDeviceWaitIdle(VkDevice) {
    g_wait_idle_calls++;
    return VK_SUCCESS;
}
VkCommandBuffer vk_upload_cmd(void) { return nullptr; }
void vk_image_init_layout(VkCommandBuffer, VkImage, uint32_t) {}
VkSpan vk_transient_copy(const void *, uint64_t, uint64_t) { return {nullptr, 0}; }
VkSampler vk_default_sampler(bool) { return nullptr; }
void rec_drain(void) { g_rec_drain_calls++; }
void rec_CmdCopyBufferToImage(VkCommandBuffer, VkBuffer, VkImage, VkImageLayout, uint32_t, const VkBufferImageCopy *) {}
}

int main() {
    uint8_t px[16] = {255};
    ImGuiContext menu_ctx{1};
    ImGuiContext launcher_ctx{2};

    // ---- C1 Reproducer: menu.mm F1 context + launcher in-place reboot context
    ImGui::SetCurrentContext(&menu_ctx);
    assert(vk_imgui_backend_init());
    uint64_t menu_tex1 = vk_imgui_texture_rgba(px, 2, 2);
    uint64_t menu_tex2 = vk_imgui_texture_rgba(px, 2, 2);
    assert(menu_tex1 != 0 && menu_tex2 != 0);

    ImGui::SetCurrentContext(&launcher_ctx);
    assert(vk_imgui_backend_init());
    uint64_t l_tex1 = vk_imgui_texture_rgba(px, 2, 2);
    uint64_t l_tex2 = vk_imgui_texture_rgba(px, 2, 2);
    assert(l_tex1 != 0 && l_tex2 != 0);
    assert(g_live_descs.size() == 4 && g_live_images.size() == 4 && g_live_views.size() == 4);

    // Shutdown launcher context: MUST destroy ONLY launcher_ctx's 2 textures, NEVER menu_ctx's!
    vk_imgui_backend_shutdown();
    assert(g_cross_ctx_errors == 0);
    assert(g_live_descs.size() == 2 && g_live_images.size() == 2 && g_live_views.size() == 2);
    assert(g_live_descs.count(menu_tex1) == 1 && g_live_descs.count(menu_tex2) == 1);

    // ---- C2 Reproducer: mid-frame destroy & destroy_all defer until after vk_frame_end()
    ImGui::SetCurrentContext(&launcher_ctx);
    assert(vk_imgui_backend_init());
    g_wait_idle_calls = 0;
    g_rec_drain_calls = 0;
    g_in_frame = true;
    uint64_t batch[10];
    for (int i = 0; i < 10; i++) {
        batch[i] = vk_imgui_texture_rgba(px, 2, 2);
        assert(batch[i] != 0);
    }
    for (int i = 0; i < 5; i++) vk_imgui_texture_destroy(batch[i]);
    vk_imgui_textures_destroy_all();  // retires remaining 5 launcher textures, leaves menu_ctx untouched!

    // Zero mid-frame vkDeviceWaitIdle/rec_drain stalls and zero mid-frame frees!
    assert(g_wait_idle_calls == 0);
    assert(g_rec_drain_calls == 0);
    assert(g_midframe_free_errors == 0);
    assert(g_live_descs.size() == 12);  // 2 menu + 10 retired-pending

    // Between frames (after vk_frame_end()): single batched drain + wait frees all 10 launcher textures
    g_in_frame = false;
    vk_imgui_textures_flush_retired();
    assert(g_wait_idle_calls == 1);  // Single batched wait, NOT 10!
    assert(g_rec_drain_calls == 1);  // Single batched drain, NOT 10!
    assert(g_cross_ctx_errors == 0);
    assert(g_midframe_free_errors == 0);
    assert(g_live_descs.size() == 2 && g_live_images.size() == 2 && g_live_views.size() == 2);
    assert(g_live_descs.count(menu_tex1) == 1 && g_live_descs.count(menu_tex2) == 1);

    // Cleanly shut down both contexts -> zero leaks
    vk_imgui_backend_shutdown();
    ImGui::SetCurrentContext(&menu_ctx);
    vk_imgui_backend_shutdown();
    assert(g_cross_ctx_errors == 0);
    assert(g_live_descs.empty() && g_live_images.empty() && g_live_views.empty());

    std::printf("ok: real imgui_glue.cpp C1 cross-context & C2 deferred-retire tests passed\n");
    return 0;
}
'''


def find_cxx():
    env_cxx = os.environ.get("CXX", "").strip()
    if env_cxx:
        return shlex.split(env_cxx)
    for cand in ("clang++", "g++", "c++"):
        p = shutil.which(cand)
        if p:
            return [p]
    raise RuntimeError("No C++17 compiler found")


def find_sanitizer_cxx(primary_cxx, flag):
    candidates = [primary_cxx]
    for cand in ("clang++", "g++"):
        p = shutil.which(cand)
        if p and [p] != primary_cxx:
            candidates.append([p])
    probe_src = "int main() { return 0; }\n"
    with tempfile.TemporaryDirectory(prefix="m2-san-probe-") as td:
        src = Path(td) / "probe.cpp"
        exe = Path(td) / "probe"
        src.write_text(probe_src, encoding="utf-8")
        for cand in candidates:
            r = subprocess.run([*cand, "-std=c++17", flag, str(src), "-o", str(exe)],
                               capture_output=True, text=True)
            if r.returncode == 0:
                return cand
    return None


def exe_name(td, base):
    suffix = ".exe" if os.name == "nt" else ""
    return Path(td) / f"{base}{suffix}"


def build_import_archives(d):
    """Archives made by something other than the launcher, for test_save_zip_import."""
    d.mkdir(parents=True, exist_ok=True)

    def z(name, entries, method=zipfile.ZIP_STORED):
        with zipfile.ZipFile(d / name, "w", method) as f:
            for entry, data in entries:
                f.writestr(entry, data)
        return d / name

    def patched(name, data):
        (d / name).write_bytes(data)

    z("deflate.zip", [("Violet/", b""), ("Violet/main", b"FOREIGN_deflate.zip"), ("Violet/pad", b"ab" * 40000)], zipfile.ZIP_DEFLATED)
    z("save_folder.zip", [("save/save_0/main", b"FOREIGN_save_folder.zip")])
    z("no_save.zip", [("readme.txt", b"hello")])

    class Pipe(io.RawIOBase):  # (can't seek: zipfile then writes sizes and CRC after the data)
        def __init__(self):
            self.b = bytearray()

        def writable(self):
            return True

        def write(self, x):
            self.b += bytes(x)
            return len(x)

    pipe = Pipe()
    with zipfile.ZipFile(pipe, "w", zipfile.ZIP_DEFLATED) as f:
        f.writestr("save_0/main", b"FOREIGN_streamed.zip")
    assert pipe.b[6] & 8, "not a streamed ZIP"
    patched("streamed.zip", bytes(pipe.b))

    # "C\x87pia" (code page 850), without the UTF-8 flag
    raw = z("oem_name.zip", [("C#pia/main", b"FOREIGN_oem_name.zip")]).read_bytes()
    assert raw.count(b"C#pia") == 2
    patched("oem_name.zip", raw.replace(b"C#pia", b"C\x87pia"))

    good = z("bad_crc.zip", [("save_0/main", b"PAYLOAD_PAYLOAD")]).read_bytes()
    patched("bad_crc.zip", good.replace(b"PAYLOAD_PAYLOAD", b"PAYLOAD_payload"))
    patched("truncated.zip", good[:-30])
    patched("header_only.zip", b"PK\x03\x04")
    raw = bytearray(z("bad_deflate.zip", [("save_0/main", b"0123456789" * 50)], zipfile.ZIP_DEFLATED).read_bytes())
    raw[30 + len("save_0/main")] = 0x07  # (block type 3 doesn't exist)
    patched("bad_deflate.zip", bytes(raw))
    raw = bytearray(good)
    raw[6] |= 1
    raw[raw.index(b"PK\x01\x02") + 8] |= 1
    patched("encrypted.zip", bytes(raw))

    # each with a save the launcher would take, if it only skipped the bad entry
    main = ("save_0/main", b"HOSTILE")
    z("dotdot.zip", [("../escaped.txt", b"x"), main])
    z("late_dotdot.zip", [main, ("save_0/../../../escaped.txt", b"x")])
    z("absolute.zip", [("/tmp/pokev_escaped.txt", b"x"), main])
    z("drive.zip", [("C:/pokev_escaped.txt", b"x"), main])
    raw = z("backslash.zip", [("..#escaped.txt", b"x"), main]).read_bytes()
    patched("backslash.zip", raw.replace(b"..#escaped", b"..\\escaped"))
    link = zipfile.ZipInfo("save_0/link")
    link.create_system = 3
    link.external_attr = 0o120777 << 16
    z("symlink.zip", [main, (link, b"/etc/passwd")])

    with tarfile.open(d / "legacy_tar.zip", "w") as t:
        body = b"FOREIGN_legacy_tar.zip"
        info = tarfile.TarInfo("save_0/main")
        info.size = len(body)
        t.addfile(info, io.BytesIO(body))
    return d


def build_and_run_controller_suite(cxx, extra_flags, label, td):
    src = Path(td) / "harness.cpp"
    src.write_text(HARNESS_CPP, encoding="utf-8")
    exe = exe_name(td, f"test_m2_{label}")
    scratch = Path(td) / f"scratch_{label}"
    scratch.mkdir(parents=True, exist_ok=True)

    sources = [
        str(src),
        str(ROOT / "runtime/ui/launcher/domain/cheats_model.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/diagnostics_model.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/gameplay_profile.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/party_reader.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/saves_model.cpp"),
        str(ROOT / "runtime/ui/launcher/app/build_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/cheat_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/dlc_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/launcher_controller.cpp"),
        str(ROOT / "runtime/ui/launcher/app/notifications.cpp"),
        str(ROOT / "runtime/ui/launcher/app/pokemon_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/save_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/infra/file_size_cache.cpp"),
        str(ROOT / "runtime/ui/launcher/infra/font_store.cpp"),
        str(ROOT / "runtime/ui/launcher/infra/job_runner.cpp"),
        str(ROOT / "runtime/ui/win_zip.cpp"),
    ]
    cmd = [
        *cxx, "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
        "-pthread",
        f"-I{ROOT / 'runtime/ui'}",
        f"-I{ROOT / 'runtime'}",
        *extra_flags,
        *sources,
        "-o", str(exe),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL compile ({label}):\n{r.stdout}\n{r.stderr}", file=sys.stderr)
        sys.exit(1)
    archives = build_import_archives(Path(td) / f"archives_{label}")
    run = subprocess.run([str(exe), str(scratch), str(archives)], capture_output=True, text=True)
    if run.returncode != 0:
        print(f"FAIL run ({label}):\n{run.stdout}\n{run.stderr}", file=sys.stderr)
        sys.exit(1)
    # Independently verify exported save ZIP using Python's zipfile module (PKZIP header, CRC-32, layout, no symlinks)
    exported_zip = scratch / "s3a_exported.zip"
    assert exported_zip.is_file(), f"missing exported zip: {exported_zip}"
    raw_head = exported_zip.read_bytes()[:4]
    assert raw_head == b"PK\x03\x04", f"bad ZIP magic: {raw_head!r}"
    with zipfile.ZipFile(exported_zip, "r") as zf:
        assert zf.testzip() is None, "ZIP CRC check failed"
        names = sorted(zf.namelist())
        assert names == ["save_0/main", "save_0/sub/extra.bin"], f"unexpected ZIP entries: {names}"
        assert zf.read("save_0/main") == b"VIOLET_ORIG_V1"
        assert zf.read("save_0/sub/extra.bin") == b"EXTRA_SAVE_BYTES_123456"
    print(f"PASS [{label}] ({Path(cxx[0]).name}): {run.stdout.strip()}")


def build_and_run_vk_glue_suite(cxx, extra_flags, label, td):
    mock_dir = Path(td) / f"vk_mock_{label}"
    mock_dir.mkdir(parents=True, exist_ok=True)
    (mock_dir / "imgui.h").write_text(VK_MOCK_IMGUI_H, encoding="utf-8")
    (mock_dir / "imgui_impl_vulkan.h").write_text(VK_MOCK_IMGUI_VK_H, encoding="utf-8")
    (mock_dir / "vk.h").write_text(VK_MOCK_VK_H, encoding="utf-8")
    (mock_dir / "record.h").write_text(VK_MOCK_RECORD_H, encoding="utf-8")
    test_cpp = mock_dir / "test_vk_glue.cpp"
    test_cpp.write_text(VK_GLUE_TEST_CPP, encoding="utf-8")
    # Copy verbatim real imgui_glue.cpp into mock_dir so quoted #include "vk.h"/"record.h"
    # resolves to our mock headers instead of the system Vulkan headers next to the original file.
    sut_cpp = mock_dir / "imgui_glue_sut.cpp"
    sut_cpp.write_text((ROOT / "runtime/nvn/vulkan/imgui_glue.cpp").read_text(encoding="utf-8"), encoding="utf-8")
    exe = exe_name(td, f"test_vk_glue_{label}")

    cmd = [
        *cxx, "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
        "-pthread",
        f"-I{mock_dir}",
        *extra_flags,
        str(test_cpp),
        str(sut_cpp),
        "-o", str(exe),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL compile vk_glue ({label}):\n{r.stdout}\n{r.stderr}", file=sys.stderr)
        sys.exit(1)
    run = subprocess.run([str(exe)], capture_output=True, text=True)
    if run.returncode != 0:
        print(f"FAIL run vk_glue ({label}):\n{run.stdout}\n{run.stderr}", file=sys.stderr)
        sys.exit(1)
    print(f"PASS [vk_glue:{label}] ({Path(cxx[0]).name}): {run.stdout.strip()}")


def check_cheat_icons():
    """Every item cheat's icon is the item the save editor gives,."""
    model = (ROOT / "runtime/ui/launcher/domain/cheats_model.cpp").read_text(encoding="utf-8")
    table = model[model.index("int cheat_icon_item("):model.index("int cheat_parse_clamp_qty(")]
    icons = {k: int(v) for k, v in re.findall(r'\{"(\w+)", (\d+)\}', table)}
    engine = (ROOT / "tools/zaimport/SaveCheatEngine.cs").read_text(encoding="utf-8")
    items = {k: int(v) for k, v in re.findall(r'\["(\w+)"\] = new\("\w+", InventoryType\.\w+, (\d+)\)', engine)}
    items["shiny_charm"] = int(re.search(r"const int ShinyCharmItem = (\d+);", engine).group(1))
    assert len(items) >= 11
    for k, v in items.items():
        assert icons.get(k) == v, f"{k}: icon {icons.get(k)}, item {v}"
    catalog = model[model.index("default_cheat_catalog()"):model.index("int cheat_icon_item(")]
    for k in icons:
        assert f'"{k}"' in catalog, f"{k}: not a cheat"
    print("OK cheat icons")


def build_and_run_party_icons_latch_suite(cxx, extra_flags, label, td):
    """Extracts the real party_icons_kick_for()/party_icons_kick() from runtime/ui/launcher.mm and
    proves:
      1. Missing romfs or zaprompts never latches last_root and retries once prerequisites appear.
      2. Steady-state .made.v3 latches last_root immediately (0 per-frame stat() calls).
      3. plat_spawn failure does not spin-loop; 3 failures stop spawning, for this version and these files only.
      4. Explicit Scarlet root works even while g_root is uninstalled Violet.
      5. shell_cb.pokemon.kick_icons checks GameReadiness::Ready and calls party_icons_kick_for()."""
    launcher_src = (ROOT / "runtime/ui/launcher.mm").read_text(encoding="utf-8")
    start_marker = "static PlatProc g_party_icons_proc;\n"
    start = launcher_src.index(start_marker)
    end = launcher_src.index("\n// The Tera Raid Shiny Cheat", start)
    fn_src = launcher_src[start:end]

    # Verify shell_cb.pokemon.kick_icons guards on GameReadiness::Ready and uses party_icons_kick_for().
    cb_start = launcher_src.index("shell_cb.pokemon.kick_icons =")
    cb_end = launcher_src.index("\n                };", cb_start)
    cb_block = launcher_src[cb_start:cb_end]
    assert "GameReadiness::Ready" in cb_block, f"shell_cb.pokemon.kick_icons missing readiness guard:\n{cb_block}"
    assert "party_icons_kick_for(" in cb_block, f"shell_cb.pokemon.kick_icons missing slot-aware kick:\n{cb_block}"

    # Verify redesigned AppShell PLAY path invokes plugin_prepare() with explicit PluginPrepStatus (no TOCTOU).
    play_start = launcher_src.index("launcher::views::render_app_shell(")
    play_end = launcher_src.index("if (use_legacy_shell)", play_start)
    play_block = launcher_src[play_start:play_end]
    assert "plugin_prepare(" in play_block, "native AppShell PLAY path must invoke plugin_prepare()"
    assert "PluginPrepStatus::Ready" in play_block, "native AppShell PLAY path must check PluginPrepStatus::Ready"
    assert "PluginPrepStatus::Preparing" in play_block, "native AppShell PLAY path must check PluginPrepStatus::Preparing"
    assert "set_plugin_preparing(" in play_block, "native AppShell PLAY path must update controller.set_plugin_preparing()"
    assert "g_play_pending = false;" in play_block, "native AppShell PLAY path must clear g_play_pending when launch_blocked"
    # The legacy shell's import (UI code, not in the harness) reads a .zip in-process as SaveWorkflow does, before tar.
    legacy_import = launcher_src[launcher_src.index("static void import_save() {"):]
    legacy_import = legacy_import[:legacy_import.index("\n}\n")]
    assert 0 < legacy_import.index("launcher::save_extract_zip(pick, tmp)") < legacy_import.index("run_tar_extract(pick, tmp"), \
        "import_save() must read a .zip in-process before it asks tar"
    assert "g_plugin_prep.shutdown();" in launcher_src, "launcher_run must join plugin prep worker on shutdown"
    # Verify worker-thread callbacks use atomic flags + party_mark_dirty() (never direct party_invalidate() from workers).
    assert "static std::atomic<int> g_hd_exit{" in launcher_src, "g_hd_exit must be std::atomic<int>"
    assert "static std::atomic<bool> g_save_scanned{" in launcher_src, "g_save_scanned must be std::atomic<bool>"
    assert "static std::atomic<bool> g_party_dirty{" in launcher_src, "g_party_dirty must be std::atomic<bool>"
    save_fin = launcher_src[launcher_src.index("ctrl_hooks.save_hooks.on_finished ="):launcher_src.index("ctrl_hooks.reveal_folder =")]
    assert "party_mark_dirty();" in save_fin and "party_invalidate();" not in save_fin, "save_hooks.on_finished must not call party_invalidate() from worker"
    cheat_mut = launcher_src[launcher_src.index("cdeps.on_save_mutated ="):launcher_src.index("cheat_workflow = std::make_unique")]
    assert "party_mark_dirty();" in cheat_mut and "party_invalidate();" not in cheat_mut, "cdeps.on_save_mutated must not call party_invalidate() from worker"

    harness = f'''
#include "log_private.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include <sys/stat.h>

#define LARECOMP_VERSION "v9.9.9"
#define PARTY_ICONS "cache/party_icons"
#define PLAT_EXE_SUFFIX ""

using PlatProc = intptr_t;
static std::string g_root = "extracted";
static bool g_tool_available = false;
static bool g_spawn_fail = false;
static int g_spawn_calls = 0;
static int g_stat_calls = 0;
static std::string g_last_romfs_arg;
static bool g_party_species_map_loaded = true;
static int g_wait = -1;  // (what plat_proc_wait says: -1 still running)
static int plat_proc_wait(PlatProc, bool) {{ return g_wait; }}

static bool file_exists(const std::string &p) {{
    g_stat_calls++;
    std::error_code ec;
    return std::filesystem::exists(p, ec);
}}
static bool is_dir(const std::string &p) {{
    std::error_code ec;
    return std::filesystem::is_directory(p, ec);
}}
static bool rt_resource(const char *, const char *, char *out, size_t n) {{
    if (!g_tool_available) return false;
    std::snprintf(out, n, "/fake/zaprompts");
    return true;
}}
static PlatProc plat_spawn(const char *const *argv, const char *, bool) {{
    g_spawn_calls++;
    if (argv && argv[1] && std::strcmp(argv[1], "--romfs") == 0 && argv[2]) {{
        g_last_romfs_arg = argv[2];
    }}
    return g_spawn_fail ? 0 : (PlatProc)g_spawn_calls;
}}
#ifdef _WIN32
#include <direct.h>
#define mkdir(p, m) _mkdir(p)
#endif

{fn_src}
static void party_icons_clear(void) {{}}
static std::string tried() {{
    std::ifstream f("cache/party_icons.v3.tried", std::ios::binary);
    std::string s;
    std::getline(f, s);
    return s;
}}

int main(int argc, char **argv) {{
    assert(argc >= 2);
    std::filesystem::path wd = argv[1];
    std::filesystem::create_directories(wd);
    std::filesystem::current_path(wd);

    // 1. No romfs, no zaprompts -> must NOT spawn and must NOT latch last_root.
    party_icons_kick();
    assert(g_spawn_calls == 0);
    assert(g_party_icons_proc == 0);
    assert(g_party_icons_state == PARTY_ICONS_NO_FILES);

    // 2. romfs.bin appears, but zaprompts still missing -> must NOT spawn and must NOT latch last_root.
    std::filesystem::create_directories(wd / "extracted");
    {{ std::ofstream f(wd / "extracted" / "romfs.bin", std::ios::binary); f << "ROMFS"; }}
    party_icons_kick();
    assert(g_spawn_calls == 0);
    assert(g_party_icons_proc == 0);
    assert(g_party_icons_state == PARTY_ICONS_NO_TOOL);

    // 3. zaprompts now becomes available for the SAME g_root -> must spawn immediately!
    g_tool_available = true;
    party_icons_kick();
    assert(g_spawn_calls == 1);
    assert(g_party_icons_proc == 1);
    assert(g_last_romfs_arg == "extracted/romfs.bin");
    assert(g_party_icons_state == PARTY_ICONS_MAKING);
    party_icons_drain();  // (still running)
    assert(g_party_icons_proc == 1 && tried().empty());  // a start alone isn't counted: closing the app isn't a failure

    // 4. Subsequent call while active or after draining on the same root must NOT double-spawn.
    party_icons_kick();
    assert(g_spawn_calls == 1);
    g_party_icons_proc = 0;
    party_icons_kick();
    assert(g_spawn_calls == 1);

    // 5. D2: Explicit Scarlet root works even while g_root stays "extracted"; missing Scarlet romfs does NOT latch.
    party_icons_kick_for("games/scarlet");
    assert(g_spawn_calls == 1);
    std::filesystem::create_directories(wd / "games/scarlet");
    {{ std::ofstream f(wd / "games/scarlet" / "romfs.bin", std::ios::binary); f << "SCARLET_ROMFS"; }}
    g_spawn_fail = true;  // Failed spawn must latch last_root (no spin-loop) and increment .v3.tried.
    party_icons_kick_for("games/scarlet");
    assert(g_spawn_calls == 2);
    assert(g_party_icons_proc == 0);
    assert(g_last_romfs_arg == "games/scarlet/romfs.bin");
    party_icons_kick_for("games/scarlet");
    assert(g_spawn_calls == 2);  // No spin-loop after failed spawn
    g_spawn_fail = false;

    assert(g_party_icons_state == PARTY_ICONS_FAILED);

    // 6. A failed zaprompts is counted, for this version and these files; the third stops it, "Try again" starts over.
    std::filesystem::create_directories(wd / "games/violet");
    {{ std::ofstream f(wd / "games/violet" / "romfs.bin", std::ios::binary); f << "V_ROMFS"; }}
    const std::string stamp = party_icons_stamp("games/violet/romfs.bin");
    assert(stamp.rfind("v9.9.9/7/", 0) == 0);
    {{ std::ofstream f(wd / "cache/party_icons.v3.tried", std::ios::binary); f << "3"; }}  // (v0.27.0 and before)
    party_icons_kick_for("games/violet");
    assert(g_spawn_calls == 3);
    g_wait = 1;
    party_icons_drain();
    g_wait = -1;
    assert(g_party_icons_proc == 0 && !g_party_species_map_loaded);
    assert(g_party_icons_state == PARTY_ICONS_FAILED && g_party_icons_exit == 1);
    assert(tried() == "1 " + stamp);
    party_icons_kick_for("games/violet");
    party_icons_kick_for("games/scarlet");
    assert(g_spawn_calls == 3);  // once a run each, also when two games are asked for in turn
    {{ std::ofstream f(wd / "cache/party_icons.v3.tried", std::ios::binary); f << "3 " << stamp; }}
    g_party_icons_roots.clear();  // (the next run)
    party_icons_kick_for("games/violet");
    assert(g_spawn_calls == 3 && g_party_icons_state == PARTY_ICONS_FAILED);
    {{ std::ofstream f(wd / "cache/party_icons.v3.tried", std::ios::binary); f << "3 v9.9.8" << stamp.substr(6); }}
    g_party_icons_roots.clear();
    party_icons_kick_for("games/violet");
    assert(g_spawn_calls == 4);  // another version's failures don't count
    g_party_icons_proc = 0;
    {{ std::ofstream f(wd / "cache/party_icons.v3.tried", std::ios::binary); f << "3 " << stamp; }}
    party_icons_retry();
    party_icons_kick_for("games/violet");
    assert(g_spawn_calls == 5 && tried().empty());
    g_wait = 0;
    party_icons_drain();
    assert(g_party_icons_state == PARTY_ICONS_OK && tried().empty());
    party_icons_retry();

    // 7. D1: Steady-state .made.v3 latches last_root immediately -> 0 stat() calls on subsequent frames!
    std::filesystem::create_directories(wd / "cache/party_icons");
    {{ std::ofstream f(wd / "cache/party_icons/.made.v3", std::ios::binary); f << "ok"; }}
    party_icons_kick_for("extracted");
    int stats_after_first = g_stat_calls;
    party_icons_kick_for("extracted");
    party_icons_kick_for("extracted");
    assert(g_stat_calls == stats_after_first);

    std::printf("ok: party_icons_kick prerequisite retry, steady-state latch & slot-aware regression passed\\n");
    return 0;
}}
'''
    test_cpp = Path(td) / f"test_party_icons_latch_{label}.cpp"
    test_cpp.write_text(harness, encoding="utf-8")
    exe = exe_name(td, f"test_party_icons_latch_{label}")
    scratch = Path(td) / f"scratch_party_icons_{label}"
    scratch.mkdir(parents=True, exist_ok=True)

    cmd = [
        *cxx, "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Werror",
        f"-I{ROOT / 'runtime'}",
        *extra_flags,
        str(test_cpp),
        "-o", str(exe),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL compile party_icons_latch ({label}):\n{r.stdout}\n{r.stderr}", file=sys.stderr)
        sys.exit(1)
    run = subprocess.run([str(exe), str(scratch)], capture_output=True, text=True)
    if run.returncode != 0:
        print(f"FAIL run party_icons_latch ({label}):\n{run.stdout}\n{run.stderr}", file=sys.stderr)
        sys.exit(1)
    print(f"PASS [party_icons_latch:{label}] ({Path(cxx[0]).name}): {run.stdout.strip()}")


# The production zaimport client (the other suites use a mock of it), with only the process calls faked: what it asks the
# helper to do, what it reads back, that no log stays behind, and which calls a cancellation may end.
ZAIMPORT_CLIENT_CPP = r"""
#include "launcher/infra/zaimport_client.h"
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
extern "C" {
#include "paths.h"
#include "platform.h"
}
static bool g_have = true;
static std::vector<std::string> g_args;
static std::string g_says;
static int g_exit = 0, g_polls = 0, g_kills = 0;  // g_polls: how often it is still running when asked
extern "C" bool rt_resource(const char *, const char *, char *out, size_t n) { std::snprintf(out, n, "tool"); return g_have; }
extern "C" PlatProc plat_spawn(const char *const argv[], const char *log, bool) {
    g_args.clear();
    for (int i = 1; argv[i]; i++) g_args.push_back(argv[i]);
    std::ofstream(std::filesystem::u8path(log), std::ios::binary) << g_says;
    return 1;
}
extern "C" int plat_proc_wait(PlatProc, bool block) { return !block && g_polls-- > 0 ? -1 : g_exit; }
extern "C" void plat_proc_kill(PlatProc) { g_kills++; }
using namespace launcher;
typedef std::vector<std::string> Args;
int main(int, char **argv) {
    const std::string dir = argv[1];
    const auto empty = [&] { return std::filesystem::is_empty(std::filesystem::u8path(dir)); };
    ProcessZaImportClient z;
    g_says = "warning: x\nstate: owned=1\r\n\n";
    ZaImportCallResult r = z.query_cheat("s/main", "violet", "shiny_charm", dir);
    assert(r.exit_code == 0 && r.last_line == "state: owned=1" && r.full_output.empty() && empty());
    assert((g_args == Args{"--cheat", "--save", "s/main", "--game", "violet", "--query", "shiny_charm"}));
    z.mutate_cheats("s/main", "scarlet", {{"master_ball", 9}, {"rare_candy", 5}}, "", dir);
    assert((g_args == Args{"--cheat", "--save", "s/main", "--game", "scarlet", "--apply", "master_ball:9", "--apply", "rare_candy:5"}));
    z.mutate_cheats("s/main", "scarlet", {{"master_ball", 9}}, "shiny_charm", dir);
    assert((g_args == Args{"--cheat", "--save", "s/main", "--game", "scarlet", "--remove", "shiny_charm"}));
    g_says = "{\"ok\":false}\nerror: broken";
    g_exit = 3;
    r = z.run_pokemon({"--list"}, dir);
    assert(r.exit_code == 3 && r.full_output == g_says && sanitize_zaimport_error(r.last_line) == "broken" && empty());
    assert((g_args == Args{"--pokemon", "--list"}));
    g_exit = 0;
    int asked = 0;
    g_polls = 1000;  // cancelled while it runs: ended, nothing left behind
    r = z.run_pokemon_cancellable({"--check"}, dir, [&] { return ++asked > 3; });
    assert(r.exit_code == -2 && g_kills == 1 && empty());
    g_args.clear();  // cancelled before: never started
    r = z.query_cheat_cancellable("s/main", "violet", "x", dir, [] { return true; });
    assert(r.exit_code == -2 && g_args.empty() && g_kills == 1);
    g_have = false;
    assert(!z.available() && z.run_pokemon({"--list"}, dir).exit_code == -1 && g_args.empty());
    std::puts("ok: production zaimport client");
    return 0;
}
"""


def build_and_run_zaimport_client_suite(cxx, extra_flags, label, td):
    src = Path(td) / f"zaimport_client_{label}.cpp"
    src.write_text(ZAIMPORT_CLIENT_CPP, encoding="utf-8")
    exe = exe_name(td, f"test_zaimport_client_{label}")
    logs = Path(td) / f"zaimport_logs_{label}"
    logs.mkdir()
    r = subprocess.run([*cxx, "-std=c++17", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-pthread",
                        f"-I{ROOT / 'runtime/ui'}", f"-I{ROOT / 'runtime'}", *extra_flags, str(src),
                        str(ROOT / "runtime/ui/launcher/infra/zaimport_client.cpp"), "-o", str(exe)], capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL compile zaimport_client ({label}):\n{r.stdout}\n{r.stderr}", file=sys.stderr)
        sys.exit(1)
    run = subprocess.run([str(exe), str(logs)], capture_output=True, text=True)
    if run.returncode != 0:
        print(f"FAIL run zaimport_client ({label}):\n{run.stdout}\n{run.stderr}", file=sys.stderr)
        sys.exit(1)
    print(f"PASS [zaimport_client:{label}] ({Path(cxx[0]).name}): {run.stdout.strip()}")


def main():
    require_san = os.environ.get("REQUIRE_SANITIZERS", "0") == "1"
    skip_san = os.environ.get("SKIP_SANITIZERS", "0") == "1" or os.name == "nt"
    check_cheat_icons()
    with tempfile.TemporaryDirectory(prefix="pokev-m2-test-") as td:
        cxx = find_cxx()
        build_and_run_controller_suite(cxx, ["-O2"], "standard", td)
        build_and_run_vk_glue_suite(cxx, ["-O2"], "standard", td)
        build_and_run_party_icons_latch_suite(cxx, ["-O2"], "standard", td)
        build_and_run_zaimport_client_suite(cxx, ["-O2"], "standard", td)

        if not skip_san:
            asan_cxx = find_sanitizer_cxx(cxx, "-fsanitize=address,undefined")
            if asan_cxx:
                build_and_run_controller_suite(
                    asan_cxx, ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"], "asan_ubsan", td)
                build_and_run_vk_glue_suite(
                    asan_cxx, ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"], "asan_ubsan", td)
                build_and_run_party_icons_latch_suite(
                    asan_cxx, ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"], "asan_ubsan", td)
                build_and_run_zaimport_client_suite(
                    asan_cxx, ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"], "asan_ubsan", td)
            elif require_san:
                print("FAIL: ASan/UBSan unavailable", file=sys.stderr)
                sys.exit(1)

            tsan_cxx = find_sanitizer_cxx(cxx, "-fsanitize=thread")
            if tsan_cxx:
                build_and_run_controller_suite(
                    tsan_cxx, ["-fsanitize=thread", "-fno-omit-frame-pointer"], "tsan", td)
                build_and_run_vk_glue_suite(
                    tsan_cxx, ["-fsanitize=thread", "-fno-omit-frame-pointer"], "tsan", td)
                build_and_run_party_icons_latch_suite(
                    tsan_cxx, ["-fsanitize=thread", "-fno-omit-frame-pointer"], "tsan", td)
            elif require_san:
                print("FAIL: TSan unavailable", file=sys.stderr)
                sys.exit(1)


if __name__ == "__main__":
    main()
