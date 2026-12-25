#!/usr/bin/env python3
"""Headless Dear ImGui C++17 UI, Accessibility & Sanitizer test suite for PokeV-Recomp Launcher (Milestone 4).

Compiles the REAL Dear ImGui v1.91.9 core + design/{icons,theme} + all launcher components & all 7 native views
without requiring a GPU/SDL window, and verifies under Standard -O2 and ASan+UBSan+LSan:
1. M4-C1 regression: ui::numeric_stepper uses a persistent per-ImGuiID buffer (simulates osk.mm async writeback
   in a later frame after numeric_stepper's stack frame has returned), clamps out-of-range values via
   cheat_parse_clamp_qty, and ignores non-numeric input.
2. M4-C2 regression: ui::text_field forwards (placeholder -> hint, osk_title -> title) in the exact order
   expected by ui_input_text().
3. M4-H10 accessibility regressions:
   - confirm_modal(..., destructive=true) cancels on Escape and GamepadFaceRight (B)
   - confirm_modal(..., confirm_enabled=false) never confirms when disabled
   - handle_shell_back_shortcut(..., popup_was_open=true) does NOT exit Settings on the same frame a popup closed
   - handle_shell_shortcuts suppresses Q/E when Ctrl is held or WantTextInput / ui_text_busy is active
4. Full 7-section native UI render matrix across 4 responsive viewports (960x640, 1600x900, 1920x1080, 5120x1440),
   all 4 languages (EN, PT, ES, ZH), and both Violet & Scarlet contexts with zero crashes, ImGui asserts, UB, or leaks.
"""
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

HARNESS_CPP = r'''
#include "design/icons.h"
#include "design/theme.h"
#include "design/typography.h"
#include "launcher/app/cheat_workflow.h"
#include "launcher/app/launcher_controller.h"
#include "launcher/app/pokemon_workflow.h"
#include "launcher/components/dialogs.h"
#include "launcher/components/game_switcher.h"
#include "launcher/components/inputs.h"
#include "launcher/components/primitives.h"
#include "launcher/components/progress.h"
#include "launcher/components/toast_overlay.h"
#include "launcher/views/app_shell.h"
#include "launcher/views/enhancements_view.h"
#include "launcher/views/games_view.h"
#include "launcher/views/home_view.h"
#include "launcher/views/pokemon_view.h"
#include "launcher/views/saves_view.h"
#include "launcher/views/settings_view.h"
#include "launcher/views/shared_assets_view.h"
#include "launcher/views/tools_view.h"
#include "launcher/views/updates_view.h"
#include "imgui.h"
#include "imgui_internal.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace launcher;

namespace launcher {
std::string sanitize_zaimport_error(const std::string &line) {
    if (line.rfind("error: ", 0) == 0) return line.substr(7);
    return line.empty() ? std::string("unknown error") : line;
}
}  // namespace launcher

// ---- Minimal C / runtime stubs required by views & components ----
static int g_test_lang = 0;  // UI_LANG_EN=0, PT=1, ZH=2, ES=3

extern "C" {
#include "settings.h"
int settings_ui_language(void) { return g_test_lang; }
const char *ui_tr(const char *en, const char *pt) { return g_test_lang == 1 ? pt : en; }
void settings_save(void) {}
void bind_capture_cancel(void) {}
}

int g_tab_request_ext = -1;
void menu_draw_category_content(int, float, ImFont *, ImFont *) {
    ImGui::TextUnformatted("Headless Settings Category Pane");
}

bool ui_invisible_button(const char *id, ImVec2 size, ImGuiButtonFlags flags) {
    return ImGui::InvisibleButton(id, size, flags);
}

bool cjk_can_draw(const std::string &s) { return !s.empty(); }
void cjk_want_name(const char *) {}

// ---- Controllable OSK / ui_input_text harness (faithfully mimics osk.mm async buffer storage!) ----
struct MockOsk {
    bool open = false;
    bool busy = false;
    ImGuiID target_id = 0;
    char *saved_buf = nullptr;
    size_t saved_cap = 0;
    bool trigger_open_next = false;
    bool writeback_ready = false;
    std::string pending_writeback;
    std::string last_hint;
    std::string last_title;
} g_osk;

bool ui_input_text(const char *label, char *buf, size_t size, ImGuiInputTextFlags flags,
                   const char *hint, const char *title) {
    g_osk.last_hint = hint ? hint : "";
    g_osk.last_title = title ? title : "";
    ImGuiID id = ImGui::GetID(label);
    bool ret = ImGui::InputTextWithHint(label, hint ? hint : "", buf, size, flags);
    if (g_osk.trigger_open_next) {
        g_osk.trigger_open_next = false;
        g_osk.open = true;
        g_osk.busy = true;
        g_osk.target_id = id;
        g_osk.saved_buf = buf;
        g_osk.saved_cap = size;
    }
    if (g_osk.writeback_ready && g_osk.target_id == id) {
        g_osk.writeback_ready = false;
        return true;
    }
    return ret;
}

bool osk_is_open(void) { return g_osk.open; }
void osk_cancel(void) {
    g_osk.open = false;
    g_osk.busy = false;
    g_osk.saved_buf = nullptr;
    g_osk.saved_cap = 0;
}
bool ui_text_busy(void) { return g_osk.busy || g_osk.open; }

// Simulates osk_draw() running AFTER the widget's function stack frame has already returned!
static void simulate_osk_confirm(const char *typed_text) {
    assert(g_osk.open && g_osk.saved_buf && g_osk.saved_cap > 0);
    std::snprintf(g_osk.saved_buf, g_osk.saved_cap, "%s", typed_text);
    g_osk.open = false;
    g_osk.busy = false;
    g_osk.writeback_ready = true;
}

// ---- Mock backend services for AppShell / LauncherController ----
class NullUpdater final : public IUpdaterService {
public:
    UpdaterSnapshot snap{};
    void configure(const char *, const char *, bool, bool) override {}
    bool is_suppressed_by_launcher() const override { return false; }
    void start_check(bool) override {}
    void start_install() override {}
    void cancel_install() override {}
    bool launch_external_apply_and_exit_ready() override { return false; }
    bool is_recovery_blocked() const override { return false; }
    bool launch_windows_recovery_and_exit_ready() override { return false; }
    void shutdown() override {}
    UpdaterSnapshot snapshot() const override { return snap; }
    std::vector<UpdaterMdBlock> parse_markdown(const std::string &) const override { return {}; }
};

class NullZaClient final : public IZaImportClient {
public:
    bool available() const override { return false; }
    ZaImportCallResult query_cheat(const std::string &, const std::string &,
                                   const std::string &, const std::string &) override {
        return {1, "error: mock unavailable", ""};
    }
    ZaImportCallResult mutate_cheats(const std::string &, const std::string &,
                                     const std::vector<std::pair<std::string, int>> &,
                                     const std::string &, const std::string &) override {
        return {1, "error: mock unavailable", ""};
    }
    ZaImportCallResult run_pokemon(const std::vector<std::string> &, const std::string &) override {
        return {1, "error: mock unavailable", ""};
    }
};

static void begin_headless_frame(float w, float h) {
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2(w, h);
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame();
}

static void end_headless_frame() {
    ImGui::Render();
    ImDrawData *dd = ImGui::GetDrawData();
    assert(dd != nullptr && dd->Valid);
}

// ------------------------------------------------------------------ Test 1: M4-C1 & M4-C2
static void test_m4_c1_stepper_and_c2_text_field() {
    // M4-C2: ui::text_field must pass (placeholder -> hint, osk_title -> title)
    {
        char buf[64] = "";
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c2");
        ui::text_field("##tf", buf, sizeof buf, "Enter placeholder", 200.0f, 0, "Custom OSK Title");
        ImGui::End();
        end_headless_frame();
        assert(g_osk.last_hint == "Enter placeholder");
        assert(g_osk.last_title == "Custom OSK Title");

        // Null osk_title falls back to placeholder for OSK title
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c2");
        ui::text_field("##tf2", buf, sizeof buf, "Search saves...", 200.0f, 0, nullptr);
        ImGui::End();
        end_headless_frame();
        assert(g_osk.last_hint == "Search saves...");
        assert(g_osk.last_title == "Search saves...");
    }

    // M4-C1: ui::numeric_stepper persistent buffer survives across frames under ASan!
    {
        int qty = 99;
        // Frame 1: open OSK on stepper input (stores pointer to stepper buffer)
        g_osk.trigger_open_next = true;
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c1");
        ui::numeric_stepper("##qty_stepper", &qty, 1, 999, 10, true);
        ImGui::End();
        end_headless_frame();
        assert(g_osk.open && g_osk.saved_buf != nullptr);

        // Between frames (stack frame of numeric_stepper is GONE!): OSK writes "250" into saved_buf.
        // Under ASan with a stack buffer, this immediately faults with stack-use-after-scope/return!
        simulate_osk_confirm("250");

        // Frame 2: numeric_stepper picks up OSK completion and updates qty to 250
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c1");
        bool changed = ui::numeric_stepper("##qty_stepper", &qty, 1, 999, 10, true);
        ImGui::End();
        end_headless_frame();
        assert(changed && qty == 250);

        // Overflow value clamps to max_val (999)
        g_osk.trigger_open_next = true;
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c1");
        ui::numeric_stepper("##qty_stepper", &qty, 1, 999, 10, true);
        ImGui::End();
        end_headless_frame();
        simulate_osk_confirm("99999");
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c1");
        changed = ui::numeric_stepper("##qty_stepper", &qty, 1, 999, 10, true);
        ImGui::End();
        end_headless_frame();
        assert(changed && qty == 999);

        // Invalid text keeps previous qty (999) via cheat_parse_clamp_qty
        g_osk.trigger_open_next = true;
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c1");
        ui::numeric_stepper("##qty_stepper", &qty, 1, 999, 10, true);
        ImGui::End();
        end_headless_frame();
        simulate_osk_confirm("abc");
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##test_c1");
        changed = ui::numeric_stepper("##qty_stepper", &qty, 1, 999, 10, true);
        ImGui::End();
        end_headless_frame();
        assert(!changed && qty == 999);
    }
}

// ------------------------------------------------------------------ Test 2: M4-H10 Dialog & Shortcut Guards
static void test_m4_h10_dialogs_and_shortcuts(const fs::path &tmp) {
    // 1. Destructive confirm_modal cancels cleanly on Escape AND GamepadFaceRight (B)
    for (ImGuiKey cancel_key : {ImGuiKey_Escape, ImGuiKey_GamepadFaceRight}) {
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##modal_host");
        ImGui::OpenPopup("##m4_confirm_test");
        ui::ConfirmResult r1 = ui::confirm_modal("##m4_confirm_test", "Delete?", "Body", "Delete", "Cancel", true);
        ImGui::End();
        end_headless_frame();
        assert(r1 == ui::ConfirmResult::Open);

        ImGui::GetIO().AddKeyEvent(cancel_key, true);
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##modal_host");
        ui::ConfirmResult r2 = ui::confirm_modal("##m4_confirm_test", "Delete?", "Body", "Delete", "Cancel", true);
        ImGui::End();
        end_headless_frame();
        ImGui::GetIO().AddKeyEvent(cancel_key, false);
        begin_headless_frame(1280.0f, 720.0f);
        end_headless_frame();
        assert(r2 == ui::ConfirmResult::Cancelled);
    }

    // 2. confirm_modal with confirm_enabled=false renders cleanly without confirming
    {
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##modal_host");
        ImGui::OpenPopup("##m4_confirm_dis");
        ui::ConfirmResult r = ui::confirm_modal("##m4_confirm_dis", "No space", "Need 35 GB",
                                                "Not enough disk space", "Cancel", true, nullptr, false);
        ImGui::End();
        end_headless_frame();
        assert(r == ui::ConfirmResult::Open);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
        begin_headless_frame(1280.0f, 720.0f);
        ImGui::Begin("##modal_host");
        r = ui::confirm_modal("##m4_confirm_dis", "No space", "Need 35 GB",
                              "Not enough disk space", "Cancel", true, nullptr, false);
        ImGui::End();
        end_headless_frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
        begin_headless_frame(1280.0f, 720.0f);
        end_headless_frame();
        assert(r == ui::ConfirmResult::Cancelled);
    }

    // 3. Settings Esc/B popup_was_open guard & Ctrl+E / WantTextInput suppression
    {
        NullUpdater upd;
        LauncherBackendHooks hooks;
        hooks.probe_installation = [&](GameSlot s) {
            GameInstallation info;
            info.slot = s;
            info.readiness = GameReadiness::Ready;
            info.version = "4.0.0";
            return info;
        };
        hooks.probe_save = [&](GameSlot s) {
            SaveSummary ss;
            ss.slot = s;
            return ss;
        };
        hooks.load_party = [&](GameSlot) { return std::vector<PartyMon>{}; };
        LauncherController ctrl(std::move(hooks), &upd);
        ctrl.initialize("v0.25.0", tmp.u8string(), "Vulkan", GameSlot::Violet, 0, false);
        ctrl.navigate_to(NavSection::Settings);
        assert(ctrl.state().active_section == NavSection::Settings);

        // Press Esc with popup_was_open=true -> MUST stay in Settings!
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
        begin_headless_frame(1280.0f, 720.0f);
        views::handle_shell_back_shortcut(ctrl, false, /*popup_was_open=*/true);
        end_headless_frame();
        assert(ctrl.state().active_section == NavSection::Settings);

        // Release and press Esc with popup_was_open=false -> returns to Home!
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
        begin_headless_frame(1280.0f, 720.0f);
        end_headless_frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
        begin_headless_frame(1280.0f, 720.0f);
        views::handle_shell_back_shortcut(ctrl, false, /*popup_was_open=*/false);
        end_headless_frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
        begin_headless_frame(1280.0f, 720.0f);
        end_headless_frame();
        assert(ctrl.state().active_section == NavSection::Home);

        // Ctrl+E must NOT trigger E section cycling!
        ui_design::FontSet fonts{};
        views::AppShellCallbacks cb;
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftCtrl, true);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_E, true);
        begin_headless_frame(1600.0f, 900.0f);
        views::render_app_shell(ctrl, fonts, cb, true);
        end_headless_frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_E, false);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_LeftCtrl, false);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
        assert(ctrl.state().active_section == NavSection::Home);

        // Release frame before unmodified E
        begin_headless_frame(1600.0f, 900.0f);
        end_headless_frame();

        // Unmodified E DOES cycle Home -> Games
        ImGui::GetIO().AddKeyEvent(ImGuiKey_E, true);
        begin_headless_frame(1600.0f, 900.0f);
        views::render_app_shell(ctrl, fonts, cb, true);
        end_headless_frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_E, false);
        assert(ctrl.state().active_section == NavSection::Games);

        // Clear key state cleanly
        begin_headless_frame(1600.0f, 900.0f);
        end_headless_frame();

        ctrl.shutdown();
    }
}

// ------------------------------------------------------------------ Test 3: All 7 Views x 4 Viewports x 4 Languages
static void test_all_views_responsive_and_i18n(const fs::path &tmp) {
    NullUpdater upd;
    NullZaClient zaclient;
    LauncherBackendHooks hooks;
    hooks.probe_installation = [&](GameSlot s) {
        GameInstallation info;
        info.slot = s;
        info.readiness = (s == GameSlot::Violet) ? GameReadiness::Ready : GameReadiness::NotInstalled;
        info.version = (s == GameSlot::Violet) ? "4.0.0" : "";
        info.has_dlc = (s == GameSlot::Violet);
        info.dlc_count = (s == GameSlot::Violet) ? 2 : 0;
        info.install_dir = (s == GameSlot::Violet) ? "extracted" : "games/scarlet";
        info.build_cache_present = (s == GameSlot::Violet);
        return info;
    };
    hooks.probe_save = [&](GameSlot s) {
        SaveSummary ss;
        ss.slot = s;
        ss.exists = (s == GameSlot::Violet);
        ss.mtime = 1735050000;
        return ss;
    };
    hooks.load_party = [&](GameSlot) {
        PartyMon m;
        m.species = 906;
        m.level = 5;
        m.name = "Sprigatito";
        return std::vector<PartyMon>{m};
    };

    LauncherController ctrl(std::move(hooks), &upd);
    ctrl.initialize("v0.25.0", tmp.u8string(), "Vulkan", GameSlot::Violet, 0, false);

    CheatWorkflowDeps cdeps;
    cdeps.resolve_save_root = [&](GameSlot) { return tmp.u8string(); };
    cdeps.file_exists = [](const std::string &) { return false; };
    CheatWorkflow cwf(ctrl.jobs(), zaclient, ctrl.notifications(), std::move(cdeps));

    PokemonWorkflowDeps pdeps;
    pdeps.resolve_save_root = [&](GameSlot) { return tmp.u8string(); };
    PokemonWorkflow pwf(ctrl.jobs(), zaclient, ctrl.notifications(), std::move(pdeps));

    views::AppShellCallbacks cb;
    cb.pokemon.workflow = &pwf;
    cb.tools.cheat_workflow = &cwf;
    cb.tools.get_mods = []() {
        ModEntry m;
        m.name = "SampleMod";
        m.files = 4;
        m.global_on = true;
        m.violet_on = true;
        m.scarlet_on = false;
        return std::vector<ModEntry>{m};
    };
    cb.tools.probe_hd_textures = []() { return views::HdTexturesSnapshot{}; };
    cb.tools.probe_nuzlocke = [](GameSlot) {
        NuzlockeSummary n;
        n.state = NuzlockeState::Active;
        n.checksum_present = true;
        n.checksum_valid = true;
        n.areas.push_back("South Province");
        n.dead.push_back({"deadbeef", 10, "Lechonk"});
        n.recent_events.push_back({"1735050000", "catch", "Sprigatito"});
        return n;
    };

    ui_design::FontSet fonts{};
    const struct { float w, h; } kViewports[] = {
        {960.0f, 640.0f},
        {1600.0f, 900.0f},
        {1920.0f, 1080.0f},
        {5120.0f, 1440.0f},
    };

    for (const auto &vp : kViewports) {
        for (int lang = 0; lang < 4; lang++) {
            g_test_lang = lang;
            ctrl.set_ui_language(lang);
            ctrl.switch_active_game((lang & 1) ? GameSlot::Scarlet : GameSlot::Violet);
            for (int sec = 0; sec < static_cast<int>(NavSection::Count); sec++) {
                ctrl.navigate_to(static_cast<NavSection>(sec));
                if (sec == static_cast<int>(NavSection::Games)) {
                    for (int t = 0; t < 3; t++) {
                        ctrl.set_games_subtab(static_cast<GamesSubTab>(t));
                        begin_headless_frame(vp.w, vp.h);
                        views::render_app_shell(ctrl, fonts, cb, true);
                        end_headless_frame();
                    }
                } else if (sec == static_cast<int>(NavSection::Tools)) {
                    for (int t = 0; t < 5; t++) {
                        ctrl.set_tools_subtab(static_cast<ToolsSubTab>(t));
                        begin_headless_frame(vp.w, vp.h);
                        views::render_app_shell(ctrl, fonts, cb, true);
                        end_headless_frame();
                    }
                } else if (sec == static_cast<int>(NavSection::UpdatesDiagnostics)) {
                    for (int t = 0; t < 3; t++) {
                        ctrl.set_updates_subtab(static_cast<UpdatesSubTab>(t));
                        begin_headless_frame(vp.w, vp.h);
                        views::render_app_shell(ctrl, fonts, cb, true);
                        end_headless_frame();
                    }
                } else {
                    begin_headless_frame(vp.w, vp.h);
                    views::render_app_shell(ctrl, fonts, cb, true);
                    end_headless_frame();
                }
            }
        }
    }

    ctrl.shutdown();
}

static void test_pokemon_error_headings_and_states(const fs::path &tmp) {
    g_test_lang = 0;  // EN
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::NoSave)) == "No save file found");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperMissing)) == "Save editor helper missing");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperLaunchFailed)) == "Save editor helper failed to start");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperFailed)) == "Could not load Pokémon save");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::InvalidResponse)) == "Could not load Pokémon save");
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::HelperMissing, "")).find("zaimport") != std::string::npos);
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::HelperFailed, "custom detail")) == "custom detail");

    g_test_lang = 1;  // PT
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::NoSave)) == "Nenhum save encontrado");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperMissing)) == "Utilitário de edição ausente");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperLaunchFailed)) == "Falha ao iniciar o utilitário de edição");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperFailed)) == "Não foi possível carregar o save");
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::HelperMissing, "")).find("zaimport") != std::string::npos);
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::NoSave, "")).find("Nenhum save") != std::string::npos);
    g_test_lang = 0;

    // Verify rendering PokemonView at narrow (960x640) & standard viewports across all 4 languages when helper is missing
    NullUpdater upd;
    NullZaClient missing_client;
    LauncherController ctrl(LauncherBackendHooks{}, &upd);
    ctrl.initialize("v0.25.0", tmp.u8string(), "Vulkan", GameSlot::Violet, 0, false);

    PokemonWorkflowDeps pdeps;
    pdeps.resolve_save_root = [&](GameSlot) { return tmp.u8string(); };
    pdeps.save_key = [](GameSlot) { return std::string("save/save_0/main|4435308|1700000000"); };
    pdeps.ui_lang_code = []() { return std::string("en"); };
    PokemonWorkflow pwf(ctrl.jobs(), missing_client, ctrl.notifications(), std::move(pdeps));
    pwf.poll();
    ctrl.jobs().wait(PokemonWorkflow::kJobKey);
    pwf.poll();
    assert(!pwf.state().loaded);
    assert(pwf.state().error_kind == PokemonLoadErrorKind::HelperMissing);
    assert(pwf.state().error.find("zaimport") != std::string::npos);

    views::PokemonViewCallbacks pcb;
    pcb.workflow = &pwf;
    ui_design::FontSet fonts{};
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2(960.0f, 640.0f);
    io.DeltaTime = 1.0f / 60.0f;
    for (int lang = 0; lang < 4; lang++) {
        g_test_lang = lang;
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(960, 640));
        ImGui::Begin("##pk_err_host", nullptr, ImGuiWindowFlags_NoDecoration);
        views::render_pokemon_view(ctrl, fonts, pcb);
        ImGui::End();
        ImGui::Render();
        assert(!pwf.state().loaded);
        assert(pwf.state().error_kind == PokemonLoadErrorKind::HelperMissing);
    }
    g_test_lang = 0;
    ctrl.shutdown();
}

int main(int argc, char **argv) {
    assert(argc >= 2);
    fs::path tmp = fs::u8path(argv[1]);
    fs::create_directories(tmp);

    IMGUI_CHECKVERSION();
    ImGuiContext *ctx = ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.IniFilename = nullptr;
    unsigned char *pixels = nullptr;
    int tex_w = 0, tex_h = 0;
    io.Fonts->AddFontDefault();
    io.Fonts->GetTexDataAsRGBA32(&pixels, &tex_w, &tex_h);
    assert(pixels != nullptr && tex_w > 0 && tex_h > 0);
    ui_design::apply_imgui_style(ImGui::GetStyle());

    test_m4_c1_stepper_and_c2_text_field();
    test_m4_h10_dialogs_and_shortcuts(tmp);
    test_all_views_responsive_and_i18n(tmp);
    test_pokemon_error_headings_and_states(tmp);

    ImGui::DestroyContext(ctx);
    std::printf("ok: headless ImGui UI suite passed (M4-C1/C2/H10 + 7 views x 4 viewports x 4 langs)\n");
    return 0;
}
'''


def find_cxx():
    env_cxx = os.environ.get("CXX")
    if env_cxx:
        parts = shlex.split(env_cxx)
        if parts and shutil.which(parts[0]):
            return parts
    for name in ("clang++", "g++"):
        p = shutil.which(name)
        if p:
            return [p]
    raise RuntimeError("No C++17 compiler found")


def find_sanitizer_cxx(primary, san_flag):
    cands = [primary]
    for name in ("g++", "clang++"):
        p = shutil.which(name)
        if p and [p] != primary:
            cands.append([p])
    with tempfile.TemporaryDirectory(prefix="pokev-ui-san-") as td:
        probe = Path(td) / "p.cpp"
        out = Path(td) / "p"
        probe.write_text("int main(){return 0;}\n", encoding="utf-8")
        for cand in cands:
            r = subprocess.run([*cand, "-std=c++17", san_flag, str(probe), "-o", str(out)],
                               capture_output=True, text=True)
            if r.returncode == 0:
                rr = subprocess.run([str(out)], capture_output=True, text=True)
                if rr.returncode == 0:
                    return cand
    return None


def build_and_run(cxx, extra_flags, label, td, env_extra=None):
    src = Path(td) / "ui_harness.cpp"
    src.write_text(HARNESS_CPP, encoding="utf-8")
    suffix = ".exe" if os.name == "nt" else ""
    exe = Path(td) / f"test_launcher_ui_{label}{suffix}"
    scratch = Path(td) / f"scratch_{label}"
    scratch.mkdir(parents=True, exist_ok=True)

    sources = [
        str(src),
        str(ROOT / "third_party/imgui/imgui.cpp"),
        str(ROOT / "third_party/imgui/imgui_draw.cpp"),
        str(ROOT / "third_party/imgui/imgui_tables.cpp"),
        str(ROOT / "third_party/imgui/imgui_widgets.cpp"),
        str(ROOT / "runtime/ui/design/icons.cpp"),
        str(ROOT / "runtime/ui/design/theme.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/cheats_model.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/diagnostics_model.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/gameplay_profile.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/mods_model.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/nuzlocke_reader.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/party_reader.cpp"),
        str(ROOT / "runtime/ui/launcher/domain/saves_model.cpp"),
        str(ROOT / "runtime/ui/launcher/infra/file_size_cache.cpp"),
        str(ROOT / "runtime/ui/launcher/infra/font_store.cpp"),
        str(ROOT / "runtime/ui/launcher/infra/job_runner.cpp"),
        str(ROOT / "runtime/ui/launcher/app/build_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/cheat_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/launcher_controller.cpp"),
        str(ROOT / "runtime/ui/launcher/app/notifications.cpp"),
        str(ROOT / "runtime/ui/launcher/app/pokemon_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/save_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/components/dialogs.cpp"),
        str(ROOT / "runtime/ui/launcher/components/game_switcher.cpp"),
        str(ROOT / "runtime/ui/launcher/components/inputs.cpp"),
        str(ROOT / "runtime/ui/launcher/components/primitives.cpp"),
        str(ROOT / "runtime/ui/launcher/components/progress.cpp"),
        str(ROOT / "runtime/ui/launcher/components/toast_overlay.cpp"),
        str(ROOT / "runtime/ui/launcher/views/app_shell.cpp"),
        str(ROOT / "runtime/ui/launcher/views/enhancements_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/games_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/home_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/pokemon_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/saves_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/settings_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/shared_assets_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/tools_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/updates_view.cpp"),
    ]
    cmd = [
        *cxx, "-std=c++17", "-O1", "-g",
        "-pthread",
        f"-I{ROOT / 'third_party/imgui'}",
        f"-I{ROOT / 'runtime/ui'}",
        f"-I{ROOT / 'runtime'}",
        *extra_flags,
        *sources,
        "-o", str(exe),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode != 0:
        print(f"FAIL compile ui ({label}):\n{r.stdout}\n{r.stderr}", file=sys.stderr)
        sys.exit(1)
    env = os.environ.copy()
    if env_extra:
        env.update(env_extra)
    run = subprocess.run([str(exe), str(scratch)], capture_output=True, text=True, env=env)
    if run.returncode != 0:
        print(f"FAIL run ui ({label}):\n{run.stdout}\n{run.stderr}", file=sys.stderr)
        sys.exit(1)
    print(f"PASS [ui:{label}] ({Path(cxx[0]).name}): {run.stdout.strip()}")


def main():
    require_san = os.environ.get("REQUIRE_SANITIZERS", "0") == "1"
    skip_san = os.environ.get("SKIP_SANITIZERS", "0") == "1" or os.name == "nt"
    with tempfile.TemporaryDirectory(prefix="pokev-ui-test-") as td:
        cxx = find_cxx()
        build_and_run(cxx, ["-O2"], "standard", td)
        if not skip_san:
            asan_cxx = find_sanitizer_cxx(cxx, "-fsanitize=address,undefined")
            if asan_cxx:
                env_extra = {}
                if sys.platform.startswith("linux"):
                    env_extra["ASAN_OPTIONS"] = os.environ.get(
                        "ASAN_OPTIONS", "detect_leaks=1:abort_on_error=1:detect_stack_use_after_return=1"
                    )
                build_and_run(
                    asan_cxx,
                    ["-fsanitize=address,undefined", "-fno-omit-frame-pointer"],
                    "asan_ubsan_lsan",
                    td,
                    env_extra=env_extra,
                )
            elif require_san:
                print("FAIL: ASan/UBSan unavailable", file=sys.stderr)
                sys.exit(1)


if __name__ == "__main__":
    main()
