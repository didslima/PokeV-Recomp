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
#include <fstream>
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
// Note: ui_tr() is linked directly from REAL runtime/ui_text.c (not stubbed!) so EN/PT/ES/ZH
// render authentic localized strings with real Spanish/Portuguese/Chinese widths.
extern "C" {
#include "settings.h"
Settings g_settings = [] { Settings s{}; s.shiny_intro_seen = true; return s; }();  // (the one-time popup would take the clicks)
static int g_test_lang = UI_LANG_EN;  // Real UI_LANG_* constants (EN=1, PT=2, ZH=3, ES=4)
int settings_ui_language(void) { return g_test_lang == UI_LANG_AUTO ? UI_LANG_EN : g_test_lang; }
void settings_save(void) {}
bool settings_sv_higher_shiny_rate_for(const Settings *s, const char *slot) {
    if (!s) return false;
    return (slot && std::strcmp(slot, "scarlet") == 0) ? s->sv_higher_shiny_rate_scarlet : s->sv_higher_shiny_rate_violet;
}
int settings_sv_shiny_rate_for(const Settings *s, const char *slot) {
    if (!s) return 64;
    return (slot && std::strcmp(slot, "scarlet") == 0) ? s->sv_shiny_rate_scarlet : s->sv_shiny_rate_violet;
}
void bind_capture_cancel(void) {}
#include "ui/online_presence.h"
void online_presence_set_state(const char *, const char *) {}
void online_presence_set_enabled(bool) {}
void online_presence_snapshot(OnlinePresenceSnapshot *out) { if (out) *out = {}; }
#include "ui/battle_poll.h"
void battle_poll_refresh(void) {}
void battle_poll_vote(int) {}
void battle_poll_snapshot(BattleSnapshot *out) { *out = {}; }
}

int g_tab_request_ext = -1;
void menu_draw_category_content(int, float, ImFont *, ImFont *) {
    ImGui::TextUnformatted("Headless Settings Category Pane");
}

struct RecordedInput {
    ImVec2 min{};
    ImVec2 max{};
    ImVec2 win_min{};
    ImVec2 win_max{};
    bool seen = false;
};
static std::map<std::string, RecordedInput> g_recorded_inputs;
static std::map<std::string, RecordedInput> g_recorded_buttons;

void pokev_ui_test_record_button(const char *id, ImVec2 min, ImVec2 max) {
    if (!id) return;
    ImGuiWindow *w = ImGui::GetCurrentWindowRead();
    ImVec2 wmin = w ? w->Rect().Min : ImVec2(0, 0);
    ImVec2 wmax = w ? w->Rect().Max : ImVec2(0, 0);
    g_recorded_buttons[id] = {min, max, wmin, wmax, true};
}

bool cjk_can_draw(const std::string &s) { return !s.empty(); }
void cjk_want_name(const char *) {}
static std::string g_cjk_wanted;
void cjk_want(const char *s, const ImFont *, int) { g_cjk_wanted += s; }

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
    if (label) {
        ImGuiWindow *w = ImGui::GetCurrentWindowRead();
        ImVec2 wmin = w ? w->Rect().Min : ImVec2(0, 0);
        ImVec2 wmax = w ? w->Rect().Max : ImVec2(0, 0);
        g_recorded_inputs[label] = {ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), wmin, wmax, true};
    }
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

// Minimal valid single-Pokemon mock client to exercise populated PokemonView & ##pk_row1 under ASan/UBSan.
class MockPokemonZaClient final : public IZaImportClient {
public:
    bool available() const override { return true; }
    ZaImportCallResult query_cheat(const std::string &, const std::string &,
                                   const std::string &, const std::string &) override {
        return {0, "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=10/400", ""};
    }
    ZaImportCallResult mutate_cheats(const std::string &, const std::string &,
                                     const std::vector<std::pair<std::string, int>> &,
                                     const std::string &, const std::string &) override {
        return {0, "ok: applied", ""};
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
            return {0, "",
                    "{\"ok\":true,\"boxes\":1,\"slotsPerBox\":30,\"boxNames\":[\"Box 1\"],\"pokemon\":[{"
                    "\"box\":-1,\"slot\":0,\"species\":906,\"form\":0,\"gender\":0,\"maxNickname\":12,"
                    "\"fingerprint\":\"fp-1\",\"name\":\"Sprigatito\",\"trainer\":\"Ash\","
                    "\"egg\":false,\"locked\":false,\"legal\":true,\"teraEditable\":true,"
                    "\"abilities\":[{\"slot\":0,\"id\":65},{\"slot\":1,\"id\":65},{\"slot\":2,\"id\":65}],"
                    "\"issues\":[],\"legalMoves\":[33],\"types\":[11],"
                    "\"nickname\":\"Sprigatito\",\"level\":10,\"nature\":12,\"statNature\":12,"
                    "\"abilitySlot\":0,\"heldItem\":0,\"teraType\":11,\"ball\":4,\"shiny\":false,"
                    "\"ivs\":[10,10,10,10,10,10],\"evs\":[101,252,0,0,0,152],\"moves\":[33,0,0,0],"
                    "\"stats\":[30,20,18,16,16,22],\"baseStats\":[40,61,54,45,45,65]}]}"};
        }
        return {0, "", "{\"ok\":true,\"legal\":true,\"issues\":[]}"};
    }
};

static void begin_headless_frame(float w, float h) {
    g_recorded_inputs.clear();
    g_recorded_buttons.clear();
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
void pokev_ui_test_record_text(const char *, float, float) {}
void pokev_ui_test_record_badge(const char *, ImVec2, ImVec2) {}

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

    const int kAllLangs[4] = {UI_LANG_EN, UI_LANG_PT, UI_LANG_ES, UI_LANG_ZH};
    for (const auto &vp : kViewports) {
        for (int li = 0; li < 4; li++) {
            const int lang = kAllLangs[li];
            g_test_lang = lang;
            ctrl.set_ui_language(lang);
            ctrl.switch_active_game((li & 1) ? GameSlot::Scarlet : GameSlot::Violet);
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
    g_test_lang = UI_LANG_EN;
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::NoSave)) == "No save file found");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperMissing)) == "Save editor helper missing");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperLaunchFailed)) == "Save editor helper failed to start");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperFailed)) == "Could not load Pokémon save");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::InvalidResponse)) == "Could not load Pokémon save");
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::HelperMissing, "")).find("zaimport") != std::string::npos);
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::HelperFailed, "custom detail")) == "custom detail");

    g_test_lang = UI_LANG_PT;
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::NoSave)) == "Nenhum save encontrado");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperMissing)) == "Utilitário de edição ausente");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperLaunchFailed)) == "Falha ao iniciar o utilitário de edição");
    assert(std::string(views::pokemon_error_heading(PokemonLoadErrorKind::HelperFailed)) == "Não foi possível carregar o save");
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::HelperMissing, "")).find("zaimport") != std::string::npos);
    assert(std::string(views::pokemon_error_body(PokemonLoadErrorKind::NoSave, "")).find("Nenhum save") != std::string::npos);
    g_test_lang = UI_LANG_EN;

    // Verify rendering PokemonView at narrow (960x640) & standard viewports across all 4 languages when helper is missing
    NullUpdater upd;
    NullZaClient missing_client;
    LauncherController ctrl(LauncherBackendHooks{}, &upd);
    ctrl.initialize("v0.25.0", tmp.u8string(), "Vulkan", GameSlot::Violet, UI_LANG_EN, false);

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
    const int kLangs[4] = {UI_LANG_EN, UI_LANG_PT, UI_LANG_ES, UI_LANG_ZH};
    for (int lang : kLangs) {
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
    g_test_lang = UI_LANG_EN;
    ctrl.shutdown();
}

// ------------------------------------------------------------------ Test 5: M1 & M6 Behavioral UI Suite
// Exercises:
//  1) Populated PokemonView & ##pk_row1 table rendering path under standard + ASan/UBSan.
//  2) Language dropdown (##lang_trigger / ##lang_dropdown / ##lang_row) in expanded & collapsed modes across EN/PT/ES/ZH.
//  3) M1 Escape & Gamepad B popup cancellation (closes dropdown without navigating to Home) vs normal back-to-Home.
//  4) Scroll-state isolation when returning to Home + Home Ready CTA button alignment/heights.
//  5) Tools -> Cheats per-slot Higher Shiny Rate toggle isolation (real widget click, non-vacuous).
static void test_uat_navigation_and_isolation(const fs::path &tmp) {
    NullUpdater upd;
    LauncherBackendHooks hooks;
    hooks.probe_installation = [&](GameSlot s) {
        GameInstallation info;
        info.slot = s;
        info.readiness = GameReadiness::Ready;
        info.version = "4.0.0";
        info.install_dir = tmp.u8string();
        info.has_dlc = true;
        return info;
    };
    hooks.probe_save = [&](GameSlot s) {
        SaveSummary ss;
        ss.slot = s;
        ss.exists = true;
        ss.mtime = 1700000000;
        return ss;
    };
    hooks.load_party = [&](GameSlot) {
        std::vector<PartyMon> p;
        for (int i = 0; i < 6; i++) {
            PartyMon m;
            m.species = 25 + i;
            m.level = 50 + i;
            m.shiny = (i == 0);
            m.name = "Mon" + std::to_string(i + 1);
            p.push_back(m);
        }
        return p;
    };
    bool folder_opened = false;
    hooks.reveal_folder = [&](const std::string &) { folder_opened = true; };
    hooks.persist_ui_language = [](int lang) { g_test_lang = lang; };

    LauncherController ctrl(std::move(hooks), &upd);
    ctrl.initialize("v0.25.0", tmp.u8string(), "Vulkan", GameSlot::Violet, UI_LANG_EN, false);

    // Populated PokemonWorkflow backed by MockPokemonZaClient so ##pk_row1 genuinely executes!
    MockPokemonZaClient pk_client;
    PokemonWorkflowDeps pdeps;
    pdeps.resolve_save_root = [&](GameSlot) { return tmp.u8string(); };
    pdeps.save_key = [](GameSlot s) { return std::string(slot_key(s)) + "|main|4435308|1700000000"; };
    pdeps.ui_lang_code = []() { return std::string("en"); };
    PokemonWorkflow pwf(ctrl.jobs(), pk_client, ctrl.notifications(), std::move(pdeps));
    pwf.poll();
    ctrl.jobs().wait(PokemonWorkflow::kJobKey);
    pwf.poll();
    assert(pwf.state().loaded);
    assert(pwf.state().has_sel);

    // Per-game runtime cheat state (starts at 1 = 1/4096 for both slots; verified via real Tools -> Cheats clicks!)
    uint32_t rt_rate[2] = {1u, 1u};
    int rt_get_calls[2] = {0, 0};
    views::AppShellCallbacks scb;
    scb.pokemon.workflow = &pwf;
    scb.tools.get_mods = []() {
        std::vector<ModEntry> out;
        ModEntry m;
        m.name = "SampleCodeMod";
        m.files = 12;
        m.global_on = true;
        m.violet_on = true;
        m.scarlet_on = false;
        m.has_unrun_code = true;
        out.push_back(std::move(m));
        return out;
    };
    scb.tools.get_shiny_rate = [&](GameSlot slot) -> uint32_t {
        rt_get_calls[slot_index(slot)]++;
        return rt_rate[slot_index(slot)];
    };
    scb.tools.set_shiny_rate = [&](GameSlot slot, uint32_t rate) {
        rt_rate[slot_index(slot)] = rate;
    };
    scb.tools.get_runtime_cheat = [&](GameSlot slot, const std::string &id) {
        if (id == "higher_shiny_rate") {
            rt_get_calls[slot_index(slot)]++;
            return rt_rate[slot_index(slot)] > 1u;
        }
        return false;
    };
    scb.tools.set_runtime_cheat = [&](GameSlot slot, const std::string &id, bool on) {
        if (id == "higher_shiny_rate") rt_rate[slot_index(slot)] = on ? 64u : 1u;
    };
    scb.tools.has_save_for_slot = [](GameSlot) { return true; };

    ui_design::FontSet fonts{};
    auto render_shell_frame = [&](float w, float h) {
        begin_headless_frame(w, h);
        views::render_app_shell(ctrl, fonts, scb, false);
        views::handle_shell_back_shortcut(ctrl, false, false);
        end_headless_frame();
    };
    auto find_top_child = [&](const char *needle) -> ImGuiWindow * {
        for (ImGuiWindow *w : GImGui->Windows) {
            if (!w || !w->Name) continue;
            const char *p = std::strstr(w->Name, needle);
            if (p && std::strchr(p, '/') == nullptr) return w;
        }
        return nullptr;
    };

    auto find_window_containing = [&](const char *needle) -> ImGuiWindow * {
        for (ImGuiWindow *w : GImGui->Windows) {
            if (!w || !w->Name) continue;
            if (std::strstr(w->Name, needle)) return w;
        }
        return nullptr;
    };
    auto click_at = [&](float x, float y, float w, float h) {
        ImGuiIO &io = ImGui::GetIO();
        io.AddMousePosEvent(x, y);
        render_shell_frame(w, h);
        io.AddMouseButtonEvent(0, true);
        render_shell_frame(w, h);
        io.AddMouseButtonEvent(0, false);
        render_shell_frame(w, h);
    };
    auto press_key_once = [&](ImGuiKey key, float w, float h) {
        ImGuiIO &io = ImGui::GetIO();
        io.AddKeyEvent(key, true);
        render_shell_frame(w, h);
        io.AddKeyEvent(key, false);
        render_shell_frame(w, h);
    };

    // ---- 1. Populated PokemonView & ##pk_row1 rendering path (wide + narrow viewports)
    ctrl.navigate_to(NavSection::Pokemon);
    for (const ImVec2 vp : {ImVec2(1600.0f, 900.0f), ImVec2(960.0f, 640.0f)}) {
        render_shell_frame(vp.x, vp.y);
        render_shell_frame(vp.x, vp.y);
        // Verify ##nick and ##level inputs inside ##pk_row1 rendered on the exact same horizontal baseline
        assert(g_recorded_inputs["##nick"].seen);
        assert(g_recorded_inputs["##level"].seen);
        const auto &nr = g_recorded_inputs["##nick"];
        const auto &lr = g_recorded_inputs["##level"];
        assert(std::fabs(nr.min.y - lr.min.y) < 0.5f);
        assert(std::fabs((nr.max.y - nr.min.y) - (lr.max.y - lr.min.y)) < 0.5f);
        assert(nr.max.x < lr.min.x);
        assert(lr.max.x < vp.x);
        // Verify the real 5-column ##pk_row1 ImGuiTable was created & stretched properly
        bool found_pk_row1 = false;
        for (int ti = 0; ti < GImGui->Tables.GetBufSize(); ti++) {
            ImGuiTable *tbl = GImGui->Tables.GetByIndex(ti);
            if (!tbl || tbl->ColumnsCount != 5 || !tbl->OuterWindow || !tbl->OuterWindow->Name) continue;
            if (std::strstr(tbl->OuterWindow->Name, "##pk_form_scroll")) {
                found_pk_row1 = true;
                assert(tbl->Columns[0].WidthGiven > 80.0f);   // Nickname stretched
                assert(tbl->Columns[1].WidthGiven >= 30.0f);  // Gender fixed
                assert(tbl->Columns[2].WidthGiven > 80.0f);   // Held item stretched
                assert(tbl->Columns[2].WidthGiven >= 72.0f);  // Level fixed
                assert(tbl->Columns[3].WidthGiven >= 52.0f);  // Shiny fixed
                assert(tbl->OuterRect.Max.x <= vp.x);
            }
        }
        assert(found_pk_row1);
        // Verify vertical IV column (##iv0..##iv5) inside Stats, IVs & EVs stays aligned on one X axis and within viewport
        assert(g_recorded_inputs["##iv0"].seen && g_recorded_inputs["##iv5"].seen);
        assert(std::fabs(g_recorded_inputs["##iv0"].min.x - g_recorded_inputs["##iv5"].min.x) < 0.5f);
        assert(g_recorded_inputs["##iv0"].min.y < g_recorded_inputs["##iv5"].min.y);
        assert(g_recorded_inputs["##iv5"].max.x < vp.x);
    }
    // Rendering the Smogon EV slider must NOT silently round or dirty existing non-multiple-of-4 EVs (101 HP)
    assert(pwf.state().loaded);
    assert(pwf.state().edits.empty());
    {
        const pk::Mon *loaded_m = pwf.state().save.at(-1, 0);
        assert(loaded_m != nullptr && loaded_m->has_base_stats && loaded_m->base_stats[0] == 40 &&
               loaded_m->v.evs[0] == 101 && loaded_m->v.evs[1] == 252 && loaded_m->v.evs[5] == 152);
    }

    // ---- 2. Home Ready CTA button alignment & heights + scroll isolation from a scrolled non-Home section
    bool play_clicked = false;
    scb.home.on_play_triggered = [&]() { play_clicked = true; };
    ctrl.navigate_to(NavSection::Games);
    render_shell_frame(1600.0f, 900.0f);
    ImGuiWindow *games_win = find_top_child("##shell_content_games");
    assert(games_win != nullptr);
    games_win->Scroll.y = 240.0f;  // Simulate user scrolling Games down
    render_shell_frame(1600.0f, 900.0f);

    // Return to Home: MUST land at Scroll.y == 0 on frame 0 (no 1-frame flash) and have 0 legacy ##shell_center_col
    ctrl.navigate_to(NavSection::Home);
    render_shell_frame(1600.0f, 900.0f);
    ImGuiWindow *home_win = find_top_child("##shell_content_home");
    assert(home_win != nullptr);
    assert(home_win->Scroll.y == 0.0f);
    assert(find_top_child("##shell_center_col") == nullptr);

    // Verify Home top (Active Game + Session Summary) & lower (Active Party + Quick Actions) 2-column tables
    // exist cleanly inside ##shell_content_home with independent non-overlapping cards.
    int home_two_col_tables = 0;
    for (int ti = 0; ti < GImGui->Tables.GetBufSize(); ti++) {
        ImGuiTable *tbl = GImGui->Tables.GetByIndex(ti);
        if (!tbl || tbl->ColumnsCount != 2 || !tbl->OuterWindow || !tbl->OuterWindow->Name) continue;
        if (std::strstr(tbl->OuterWindow->Name, "##shell_content_home")) home_two_col_tables++;
    }
    assert(home_two_col_tables >= 2);

    // Real click on Home Play & Game Folder CTAs (inside independent ##home_hero card) confirms alignment & wiring,
    // and verify ##home_summary_card sits independently to the right without overlapping ##home_hero.
    ImGuiWindow *hero_win = find_window_containing("##home_hero");
    ImGuiWindow *summary_win = find_window_containing("##home_summary_card");
    assert(hero_win != nullptr && summary_win != nullptr);
    assert(hero_win->Pos.x + hero_win->Size.x <= summary_win->Pos.x + 1.0f);
    const ImRect play_rel = hero_win->NavRectRel[0];
    const float play_w_actual = play_rel.Max.x - play_rel.Min.x;
    const float play_h_actual = play_rel.Max.y - play_rel.Min.y;
    assert(std::fabs(play_w_actual - 152.0f) < 1.0f);
    assert(std::fabs(play_h_actual - 42.0f) < 1.0f);
    const float cta_cy = hero_win->Pos.y + (play_rel.Min.y + play_rel.Max.y) * 0.5f;
    const float play_cx = hero_win->Pos.x + (play_rel.Min.x + play_rel.Max.x) * 0.5f;
    click_at(play_cx, cta_cy, 1600.0f, 900.0f);
    assert(!play_clicked);  // (the animation first, then the game)
    for (int i = 0; i < 90 && !play_clicked; i++) render_shell_frame(1600.0f, 900.0f);
    assert(play_clicked);
    // Game Folder button must sit on the exact same horizontal baseline (cta_cy) as Play & Recompile
    const float rec_est_w = ImGui::CalcTextSize("Recompile", nullptr, true).x + 51.0f;
    const float folder_x = hero_win->Pos.x + play_rel.Max.x + ui_design::SP_2 + rec_est_w + ui_design::SP_2 + 24.0f;
    click_at(folder_x, cta_cy, 1600.0f, 900.0f);
    assert(folder_opened);

    // Revisiting Games resets its scroll cleanly to 0 on frame 0
    ctrl.navigate_to(NavSection::Games);
    render_shell_frame(1600.0f, 900.0f);
    assert(find_top_child("##shell_content_games")->Scroll.y == 0.0f);

    // ---- 3. Language selector dropdown in expanded (1600x900) and collapsed (960x640) sidebar modes across EN/PT/ES/ZH
    auto click_lang_trigger = [&](float w, float h) {
        const bool collapsed = w < ui_design::SIDEBAR_COLLAPSE_BREAKPOINT;
        const float sb_w = collapsed ? ui_design::SIDEBAR_COLLAPSED_WIDTH : ui_design::SIDEBAR_WIDTH;
        const float main_h = h - ui_design::STATUS_BAR_HEIGHT;
        click_at(sb_w * 0.5f, main_h - 88.0f + 17.0f, w, h);
    };
    const struct { int row_idx; int expected_lang; } kPickOrder[4] = {
        {1, UI_LANG_PT},
        {2, UI_LANG_ES},
        {3, UI_LANG_ZH},
        {0, UI_LANG_EN},
    };
    for (const ImVec2 vp : {ImVec2(1600.0f, 900.0f), ImVec2(960.0f, 640.0f)}) {
        for (const auto &step : kPickOrder) {
            click_lang_trigger(vp.x, vp.y);
            // Allow ImGui auto-sized popup (Size.y == 0 with bottom-left pivot) 1 frame to finalize Pos/Size
            render_shell_frame(vp.x, vp.y);
            assert(ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
            assert(GImGui->OpenPopupStack.Size > 0);
            ImGuiWindow *pop = GImGui->OpenPopupStack.back().Window;
            assert(pop != nullptr && pop->Size.y > 100.0f);
            // Row i inside ##lang_dropdown: WindowPadding.y (6) + i * (row_h 30 + spacing 2) + 15
            const float row_y = pop->Pos.y + 6.0f + step.row_idx * 32.0f + 15.0f;
            click_at(pop->Pos.x + pop->Size.x * 0.5f, row_y, vp.x, vp.y);
            assert(ctrl.state().ui_lang == step.expected_lang);
            assert(g_test_lang == step.expected_lang);
            assert(!ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
        }
    }

    // ---- 4. M1 Regression: Escape / Gamepad B closes ##lang_dropdown WITHOUT changing active section,
    // while Escape / Gamepad B with NO popup open still navigates back to Home!
    // 4a. Games -> open ##lang_dropdown -> Escape -> closes dropdown, stays on Games!
    ctrl.navigate_to(NavSection::Games);
    render_shell_frame(1600.0f, 900.0f);
    click_lang_trigger(1600.0f, 900.0f);
    assert(ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
    press_key_once(ImGuiKey_Escape, 1600.0f, 900.0f);
    assert(!ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
    assert(ctrl.state().active_section == NavSection::Games);

    // 4b. Pokémon (collapsed sidebar) -> open ##lang_dropdown -> Gamepad B -> closes dropdown, stays on Pokémon!
    ctrl.navigate_to(NavSection::Pokemon);
    render_shell_frame(960.0f, 640.0f);
    click_lang_trigger(960.0f, 640.0f);
    assert(ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
    press_key_once(ImGuiKey_GamepadFaceRight, 960.0f, 640.0f);
    assert(!ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
    assert(ctrl.state().active_section == NavSection::Pokemon);

    // 4c. Settings -> open ##lang_dropdown -> Escape -> closes dropdown, stays on Settings!
    ctrl.navigate_to(NavSection::Settings);
    render_shell_frame(1600.0f, 900.0f);
    click_lang_trigger(1600.0f, 900.0f);
    assert(ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
    press_key_once(ImGuiKey_Escape, 1600.0f, 900.0f);
    assert(!ImGui::IsPopupOpen("##lang_dropdown", ImGuiPopupFlags_AnyPopupId));
    assert(ctrl.state().active_section == NavSection::Settings);

    // 4d. Tools -> Escape with NO popup open -> navigates back to Home!
    ctrl.navigate_to(NavSection::Tools);
    render_shell_frame(1600.0f, 900.0f);
    assert(!ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId));
    press_key_once(ImGuiKey_Escape, 1600.0f, 900.0f);
    assert(ctrl.state().active_section == NavSection::Home);

    // 4e. Games -> Gamepad B with NO popup open -> navigates back to Home!
    ctrl.navigate_to(NavSection::Games);
    render_shell_frame(1600.0f, 900.0f);
    press_key_once(ImGuiKey_GamepadFaceRight, 1600.0f, 900.0f);
    assert(ctrl.state().active_section == NavSection::Home);

    // ---- 5. Tools -> Cheats per-slot 5-tier Higher Shiny Rate selector isolation (real UI interaction)
    ctrl.switch_active_game(GameSlot::Violet);
    ctrl.set_tools_subtab(ToolsSubTab::Cheats);
    ctrl.navigate_to(NavSection::Tools);
    render_shell_frame(1600.0f, 900.0f);
    assert(rt_get_calls[0] > 0);
    assert(rt_rate[0] == 1u && rt_rate[1] == 1u);
    ImGuiWindow *tools_scroll = find_top_child("##shell_content_tools");
    assert(tools_scroll != nullptr);
    tools_scroll->Scroll.y = 9999.0f;  // Scroll to bottom so Shiny Cheats rows (indices 11, 12, 13) are in viewport
    render_shell_frame(1600.0f, 900.0f);
    render_shell_frame(1600.0f, 900.0f);
    ImGuiWindow *cheats_list = find_window_containing("##tools_cheats_list");
    assert(cheats_list != nullptr);
    // Higher Shiny Rate row has `-` (##odds_less) at right - 160px and `+` (##odds_more) at right - 32px
    const float more_x = cheats_list->Pos.x + cheats_list->Size.x - 20.0f - 16.0f - 16.0f;
    const float less_x = cheats_list->Pos.x + cheats_list->Size.x - 20.0f - 16.0f - 160.0f + 16.0f;
    float higher_row_y = -1.0f;
    for (float dy = 120.0f; dy <= 780.0f; dy += 20.0f) {  // (the three shiny options are under it)
        const float cand_y = cheats_list->Pos.y + cheats_list->Size.y - dy;
        click_at(more_x, cand_y, 1600.0f, 900.0f);
        if (rt_rate[0] == 2u) {
            higher_row_y = cand_y;
            break;
        }
    }
    assert(higher_row_y > 0.0f);
    assert(rt_rate[0] == 2u && rt_rate[1] == 1u);  // Violet stepped 1/4096 -> 1/2048; Scarlet stays 1/4096
    // Step Violet through all 5 tiers: 2 -> 4 -> 8 -> 64 (clamps at 64)
    click_at(more_x, higher_row_y, 1600.0f, 900.0f);
    assert(rt_rate[0] == 4u && rt_rate[1] == 1u);
    click_at(more_x, higher_row_y, 1600.0f, 900.0f);
    assert(rt_rate[0] == 8u && rt_rate[1] == 1u);
    click_at(more_x, higher_row_y, 1600.0f, 900.0f);
    assert(rt_rate[0] == 64u && rt_rate[1] == 1u);

    // Switch active game to Scarlet -> Tools -> Cheats steps Scarlet independently without touching Violet
    ctrl.switch_active_game(GameSlot::Scarlet);
    render_shell_frame(1600.0f, 900.0f);
    assert(rt_get_calls[1] > 0);
    assert(rt_rate[0] == 64u && rt_rate[1] == 1u);
    click_at(more_x, higher_row_y, 1600.0f, 900.0f);
    assert(rt_rate[0] == 64u && rt_rate[1] == 2u);
    click_at(more_x, higher_row_y, 1600.0f, 900.0f);
    assert(rt_rate[0] == 64u && rt_rate[1] == 4u);
    click_at(less_x, higher_row_y, 1600.0f, 900.0f);
    assert(rt_rate[0] == 64u && rt_rate[1] == 2u);
    click_at(less_x, higher_row_y, 1600.0f, 900.0f);
    assert(rt_rate[0] == 64u && rt_rate[1] == 1u);  // Scarlet back to 1/4096; Violet remains 1/64!

    // ---- 6. Mods with has_unrun_code & Compass plugin_preparing UI rendering
    ctrl.set_tools_subtab(ToolsSubTab::Mods);
    render_shell_frame(1600.0f, 900.0f);
    ctrl.navigate_to(NavSection::Home);
    ctrl.set_plugin_preparing(true, "Pokemon Compass");
    render_shell_frame(1600.0f, 900.0f);
    ctrl.set_plugin_preparing(false);
    render_shell_frame(1600.0f, 900.0f);

    g_test_lang = UI_LANG_EN;
    ctrl.shutdown();
}

// ------------------------------------------------------------------ Test 5a: the player's own text is asked of the Chinese
// font by the first frame that shows it, no other page needed: the party on Home, a mod's name (#165)
static void test_player_text_wanted(const fs::path &tmp) {
    NullUpdater upd;
    LauncherBackendHooks hooks;
    hooks.probe_installation = [&](GameSlot s) {
        GameInstallation i; i.slot = s; i.readiness = GameReadiness::Ready; i.install_dir = tmp.u8string() + "/\xe6\xb8\xb8\xe6\x88\x8f";
        return i;
    };
    hooks.load_party = [](GameSlot) { PartyMon m; m.species = 448; m.level = 29; m.name = "\xe8\xb7\xaf\xe5\x8d\xa1\xe5\x88\xa9\xe6\xac\xa7"; return std::vector<PartyMon>{m}; };
    LauncherController ctrl(std::move(hooks), &upd);
    ctrl.initialize("v0", tmp.u8string(), "Vulkan", GameSlot::Violet, UI_LANG_ZH, false);
    views::AppShellCallbacks cb;
    ui_design::FontSet fonts{};
    cb.tools.get_mods = [] { ModEntry m; m.name = "\xe7\x99\xbe\xe5\x8f\x98"; return std::vector<ModEntry>{m}; };
    g_cjk_wanted.clear();
    for (NavSection page : {NavSection::Home, NavSection::Tools}) {
        ctrl.set_tools_subtab(ToolsSubTab::Mods);
        ctrl.navigate_to(page);
        ctrl.tick();
        begin_headless_frame(1600.0f, 1000.0f);
        views::render_app_shell(ctrl, fonts, cb, false);
        end_headless_frame();
        if (page == NavSection::Home) assert(g_cjk_wanted.find("\xe8\xb7\xaf\xe5\x8d\xa1") != std::string::npos);
    }
    for (const char *s : {"\xe8\xb7\xaf\xe5\x8d\xa1\xe5\x88\xa9\xe6\xac\xa7", "\xe7\x99\xbe\xe5\x8f\x98", "/\xe6\xb8\xb8\xe6\x88\x8f"})
        assert(g_cjk_wanted.find(s) != std::string::npos);
    ctrl.shutdown();
}

// ------------------------------------------------------------------ Test 5b: Add DLC, clicked where it is drawn: Home (the
// active game) and each game's card on the Games page start the one workflow, for the game whose button it is.
static void test_dlc_entry_points(const fs::path &tmp) {
    NullUpdater upd;
    int dlc[2] = {0, 0}, dialogs[2] = {0, 0}, keys[2] = {0, 0};
    std::vector<std::string> ryujinx[2];
    std::atomic<int> imports{0}, imported_slot{-1};
    std::atomic<bool> hold{false};
    DlcImportResult answer;
    LauncherBackendHooks hooks;
    hooks.probe_installation = [&](GameSlot s) {
        GameInstallation i;
        i.slot = s;
        i.readiness = GameReadiness::Ready;
        i.install_dir = tmp.u8string();
        i.build_cache_present = true;
        i.dlc_count = dlc[slot_index(s)];
        i.has_dlc = i.dlc_count > 0;
        return i;
    };
    hooks.dlc_hooks.find_ryujinx_packages = [&](GameSlot s) { return ryujinx[slot_index(s)]; };
    hooks.dlc_hooks.open_package_picker = [&](GameSlot s) { dialogs[slot_index(s)]++; };
    hooks.dlc_hooks.open_keys_picker = [&](GameSlot s) { keys[slot_index(s)]++; };
    hooks.dlc_hooks.import_packages = [&](GameSlot s, const std::string &, const std::vector<std::string> &, const std::string &, const JobContext &ctx) {
        imported_slot = slot_index(s);
        imports++;
        while (hold && !ctx.is_cancelled()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        return answer;
    };
    LauncherController ctrl(std::move(hooks), &upd);
    ctrl.initialize("v0", tmp.u8string(), "Vulkan", GameSlot::Violet, UI_LANG_EN, false);
    views::AppShellCallbacks cb;
    ui_design::FontSet fonts{};
    auto frame = [&] {
        g_recorded_buttons.clear();
        ctrl.tick();
        begin_headless_frame(1600.0f, 1000.0f);
        views::render_app_shell(ctrl, fonts, cb, false);
        end_headless_frame();
    };
    auto drawn = [&](const char *id) { frame(); frame(); return g_recorded_buttons.count(id) != 0; };
    auto click = [&](const char *id) {
        assert(drawn(id));
        const RecordedInput r = g_recorded_buttons[id];
        ImGuiIO &io = ImGui::GetIO();
        io.AddMousePosEvent((r.min.x + r.max.x) * 0.5f, (r.min.y + r.max.y) * 0.5f); frame();
        io.AddMouseButtonEvent(0, true); frame();
        io.AddMouseButtonEvent(0, false); frame();
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); frame();
    };
    auto finish = [&] { ctrl.jobs().wait(DlcWorkflow::kJobKey); frame(); frame(); };
    auto games = [&] { ctrl.set_games_subtab(GamesSubTab::Installations); assert(ctrl.navigate_to(NavSection::Games)); };

    // Home: the file dialog, for the active game
    ctrl.navigate_to(NavSection::Home);
    click("##home_dlc_add_violet");
    assert(dialogs[0] == 1 && dialogs[1] == 0 && imports == 0);
    // Home, Ryujinx has it: imported by the click
    ryujinx[0] = {"/r/a.nsp"};
    answer.ok = true;
    dlc[0] = 1;  // (what the import leaves, seen by the refresh after it)
    click("##home_dlc_add_violet");
    finish();
    assert(imports == 1 && imported_slot == 0 && dialogs[0] == 1);
    assert(!drawn("##home_dlc_add_violet") && drawn("##home_play"));  // (nothing left to offer: Home is as before)

    // Games: one button for both games, none on the cards; Violet has its DLC and Ryujinx nothing: the file dialog
    games();
    assert(drawn("##gc_clear_cache"));
    const auto &open = g_recorded_buttons.at("##gc_open_dir");
    const auto &recompile = g_recorded_buttons.at("##gc_recompile");
    const auto &files = g_recorded_buttons.at("##gc_change_dir");
    const auto &move = g_recorded_buttons.at("##copy_install");
    const auto &clear = g_recorded_buttons.at("##gc_clear_cache");
    assert(open.min.y == move.min.y && clear.min.y > move.max.y);
    assert(open.max.x < move.min.x);
    assert(recompile.min.y == files.min.y && recompile.max.x < files.min.x);
    assert(std::abs(clear.max.x - move.max.x) <= 2.0f);
    assert(!drawn("##gc_dlc_add_scarlet") && !drawn("##gc_dlc_add_violet"));
    click("##games_dlc_add");
    assert(dialogs[0] + dialogs[1] == 2 && imports == 1 && ctrl.state().active_game == GameSlot::Violet);

    // Running: the bar and Cancel in place of the button, everything that touches game files greyed out
    ryujinx[1] = {"/r/s.nsp"};
    hold = true;
    answer = DlcImportResult{};
    answer.message = "cancelled";
    click("##games_dlc_add");
    assert(ctrl.state().dlc.busy && ctrl.state().dlc.target_slot == GameSlot::Scarlet);
    assert(drawn("##games_dlc_cancel") && !drawn("##games_dlc_add"));
    assert(!drawn("##gc_delete"));
    click("##gc_clear_cache");
    click("##gc_recompile");
    assert(ctrl.state().confirm_modal.kind == PendingConfirmKind::None && !ctrl.state().build.busy);
    click("##games_dlc_cancel");
    finish();
    assert(imports == 2 && !ctrl.state().dlc.busy && !ctrl.is_exclusive_action_blocked());
    assert(drawn("##games_dlc_add") && !drawn("##games_dlc_cancel"));

    // No prod.keys: the same button asks for them, here and on Home
    hold = false;
    answer.needs_keys = true;
    click("##games_dlc_add");
    finish();
    click("##games_dlc_add");
    assert(imports == 3 && keys[1] == 1 && dialogs[0] + dialogs[1] == 2);
    assert(ctrl.switch_active_game(GameSlot::Scarlet));
    ctrl.navigate_to(NavSection::Home);
    click("##home_dlc_add_scarlet");
    assert(keys[1] == 2 && keys[0] == 0 && dialogs[0] + dialogs[1] == 2);
    ctrl.shutdown();
}

static ui_design::FontSet build_dejavu_fontset(ImGuiIO &io, const fs::path &font_dir, float ui_scale) {
    io.Fonts->Clear();
    const std::string reg_p = (font_dir / "DejaVuSans.ttf").string();
    const std::string bold_p = (font_dir / "DejaVuSans-Bold.ttf").string();
    ui_design::FontSet fs_out{};
    fs_out.body = io.Fonts->AddFontFromFileTTF(reg_p.c_str(), ui_design::TYPE_BODY * ui_scale);
    fs_out.body_bold = io.Fonts->AddFontFromFileTTF(bold_p.c_str(), ui_design::TYPE_BODY * ui_scale);
    fs_out.display = io.Fonts->AddFontFromFileTTF(bold_p.c_str(), ui_design::TYPE_DISPLAY * ui_scale);
    fs_out.h1 = io.Fonts->AddFontFromFileTTF(bold_p.c_str(), ui_design::TYPE_H1 * ui_scale);
    fs_out.h2 = io.Fonts->AddFontFromFileTTF(bold_p.c_str(), ui_design::TYPE_H2 * ui_scale);
    fs_out.caption = io.Fonts->AddFontFromFileTTF(reg_p.c_str(), ui_design::TYPE_CAPTION * ui_scale);
    fs_out.kicker = io.Fonts->AddFontFromFileTTF(bold_p.c_str(), ui_design::TYPE_KICKER * ui_scale);
    io.FontDefault = fs_out.body;
    unsigned char *pixels = nullptr;
    int tw = 0, th = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &tw, &th);
    assert(pixels != nullptr && tw > 0 && th > 0);
    assert(fs_out.body && fs_out.body_bold && fs_out.caption);
    return fs_out;
}

// ------------------------------------------------------------------ Test 6: Real ui_text.c + DejaVu Sans + HiDPI Geometry
static void test_hidpi_geometry_and_i18n_layout(const fs::path &tmp, const fs::path &font_dir) {
    // 1. Verify REAL runtime/ui_text.c translations are active (especially Spanish stat abbreviations & Runtime)
    g_test_lang = UI_LANG_ES;
    assert(std::strcmp(UI_TR("HP", "HP"), "PS") == 0);
    assert(std::strcmp(UI_TR("Atk", "Atq"), "Atq") == 0);
    assert(std::strcmp(UI_TR("Def", "Def"), "Def") == 0);
    assert(std::strcmp(UI_TR("SpA", "AtE"), "At.Esp") == 0);
    assert(std::strcmp(UI_TR("SpD", "DfE"), "Df.Esp") == 0);
    assert(std::strcmp(UI_TR("Spe", "Vel"), "Vel") == 0);
    assert(std::strcmp(UI_TR("Runtime", "Runtime"), "Tiempo real") == 0);

    // 2. Verify query_hd_free_disk_bytes() works on st.data_root (and non-existent child subdirs)
    assert(views::query_hd_free_disk_bytes(tmp.string()) > 0.0);
    assert(views::query_hd_free_disk_bytes((tmp / "nonexistent_hd_root" / "nested").string()) > 0.0);

    // 3. Verify request_open_logs_folder() passes <data_root>/logs
    std::string revealed_dir;
    NullUpdater upd;
    NullZaClient zaclient;
    LauncherBackendHooks hooks;
    hooks.probe_installation = [&](GameSlot s) {
        GameInstallation info;
        info.slot = s;
        info.readiness = GameReadiness::Ready;
        info.version = "4.0.0";
        info.has_dlc = true;
        info.install_dir = (tmp / (s == GameSlot::Scarlet ? "games/scarlet" : "extracted")).string();
        return info;
    };
    hooks.probe_save = [&](GameSlot s) {
        SaveSummary ss;
        ss.slot = s;
        ss.exists = true;
        ss.has_main = true;
        ss.mtime = 1735050000;
        ss.bytes = 1024 * 1024;
        ss.save_root = (tmp / (s == GameSlot::Scarlet ? "save/scarlet" : "save")).string();
        return ss;
    };
    hooks.load_party = [](GameSlot) {
        PartyMon m;
        m.species = 906;
        m.level = 50;
        m.shiny = true;
        m.name = "Sprigatito";
        return std::vector<PartyMon>{m};
    };
    hooks.reveal_folder = [&](const std::string &dir) { revealed_dir = dir; };

    LauncherController ctrl(std::move(hooks), &upd);
    ctrl.initialize("v0.26.0", tmp.string(), "Vulkan", GameSlot::Violet, UI_LANG_ES, false);
    ctrl.request_open_logs_folder();
    assert(revealed_dir == (tmp.string() + "/logs"));

    // 4. Populate real PokemonWorkflow state with 1 party mon (Modest nature: +SpA / -Atk)
    class PopulatedPkClient final : public IZaImportClient {
    public:
        bool available() const override { return true; }
        ZaImportCallResult query_cheat(const std::string &, const std::string &,
                                       const std::string &, const std::string &) override {
            return {0, "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=10/400", ""};
        }
        ZaImportCallResult mutate_cheats(const std::string &, const std::string &,
                                         const std::vector<std::pair<std::string, int>> &,
                                         const std::string &, const std::string &) override {
            return {0, "ok: applied", ""};
        }
        ZaImportCallResult run_pokemon(const std::vector<std::string> &args, const std::string &) override {
            for (const auto &a : args) {
                if (a == "--catalog") {
                    std::string nats;
                    for (int i = 0; i < 25; i++) {
                        if (i) nats += ",";
                        nats += "{\"id\":" + std::to_string(i) + ",\"name\":\"Nat" + std::to_string(i) + "\"}";
                    }
                    return {0, "",
                        "{\"ok\":true,\"moves\":[{\"id\":84,\"name\":\"Thunder Shock\",\"type\":12,\"pp\":30,\"category\":2}],"
                        "\"items\":[{\"id\":1,\"name\":\"Master Ball\"}],\"abilities\":[{\"id\":9,\"name\":\"Static\"}],"
                        "\"natures\":[" + nats + "],"
                        "\"types\":[{\"id\":11,\"name\":\"Grass\"},{\"id\":12,\"name\":\"Electric\"}],"
                        "\"balls\":[{\"id\":4,\"name\":\"Poké Ball\"}]}"};
                }
            }
            return {0, "",
                "{\"ok\":true,\"boxes\":1,\"slotsPerBox\":30,\"boxNames\":[\"Box 1\"],\"pokemon\":["
                "{\"box\":-1,\"slot\":0,\"fingerprint\":\"fp0\",\"species\":25,\"form\":0,\"name\":\"Pikachu\","
                "\"nickname\":\"Pikachu\",\"nicknamed\":false,\"egg\":false,\"level\":50,\"gender\":0,\"shiny\":false,"
                "\"nature\":15,\"statNature\":15,\"ability\":9,\"abilitySlot\":0,"
                "\"abilities\":[{\"slot\":0,\"id\":9},{\"slot\":1,\"id\":9},{\"slot\":2,\"id\":9}],\"ivs\":[31,0,31,31,31,31],\"evs\":[0,0,0,252,4,252],"
                "\"stats\":[110,54,60,112,71,142],\"baseStats\":[35,55,40,50,50,90],\"moves\":[84,0,0,0],"
                "\"heldItem\":0,\"teraType\":12,\"teraOriginal\":12,\"teraEditable\":true,\"ball\":4,"
                "\"trainer\":\"Ash\",\"trainerId\":1,\"maxNickname\":12,\"locked\":false,\"legal\":true,"
                "\"issues\":[],\"types\":[12],\"legalMoves\":[84]}]}"};
        }
    };
    PopulatedPkClient pk_client;
    CheatWorkflowDeps cdeps;
    cdeps.resolve_save_root = [&](GameSlot) { return (tmp / "save").string(); };
    cdeps.file_exists = [](const std::string &) { return true; };
    cdeps.save_fingerprint = [](const std::string &s, const std::string &) { return s + "|1"; };
    CheatWorkflow cwf(ctrl.jobs(), pk_client, ctrl.notifications(), std::move(cdeps));

    PokemonWorkflowDeps pdeps;
    pdeps.resolve_save_root = [&](GameSlot) { return (tmp / "save").string(); };
    pdeps.save_key = [](GameSlot) { return std::string("violet|100|1"); };
    pdeps.ui_lang_code = []() { return std::string("es"); };
    pdeps.now_ms = []() -> uint64_t { return 1000; };
    PokemonWorkflow pwf(ctrl.jobs(), pk_client, ctrl.notifications(), std::move(pdeps));
    pwf.select_slot(GameSlot::Violet);
    pwf.poll();
    ctrl.jobs().wait(PokemonWorkflow::kJobKey);
    pwf.poll();
    assert(pwf.state().loaded && pwf.state().has_sel);

    // Toggle Shiny as an unsaved edit -> exercises filter chip live edit count path too!
    pk::Values edited = pwf.state().save.at(-1, 0)->v;
    edited.shiny = true;
    pwf.set_edit({-1, 0}, edited);

    views::AppShellCallbacks cb;
    cb.pokemon.workflow = &pwf;
    cb.tools.cheat_workflow = &cwf;
    cb.tools.has_save_for_slot = [](GameSlot) { return true; };
    cb.tools.get_shiny_rate = [](GameSlot) { return 64u; };
    cb.tools.probe_hd_textures = []() {
        views::HdTexturesSnapshot s;
        s.have_tool = true;
        s.have_game = true;
        s.has_progress = true;
        s.done = 100;
        s.total = 100;
        s.ready = false;  // Made, not checked yet -> must show Continue!
        return s;
    };

    // 5. Matrix across Windows HiDPI scales (1.0x, 1.5x, 2.0x) x Viewports x Real Languages (EN, PT, ES, ZH)
    const float scales[3] = {1.0f, 1.5f, 2.0f};
    const int langs[4] = {UI_LANG_EN, UI_LANG_PT, UI_LANG_ES, UI_LANG_ZH};
    for (float sc : scales) {
        ui_design::FontSet fonts = build_dejavu_fontset(ImGui::GetIO(), font_dir, sc);
        ui_design::apply_imgui_style(ImGui::GetStyle(), sc);

        // At 1.5x/2.0x Windows DPI, physical display sizes scale proportionally (e.g. 960x640 logical -> 1440x960 at 1.5x, 1920x1280 at 2x).
        const ImVec2 vps[3] = {
            {960.0f * sc, 640.0f * sc},
            {1600.0f * sc, 900.0f * sc},
            {1920.0f * sc, 1080.0f * sc},
        };
        for (int lang : langs) {
            g_test_lang = lang;
            ctrl.set_ui_language(lang);
            for (const ImVec2 &vp : vps) {
                // (a) Home: ##home_profile_btn stays strictly inside ##home_summary_card
                ctrl.navigate_to(NavSection::Home);
                for (int f = 0; f < 2; f++) {
                    begin_headless_frame(vp.x, vp.y);
                    views::render_app_shell(ctrl, fonts, cb, true);
                    end_headless_frame();
                }
                assert(g_recorded_buttons["##home_profile_btn"].seen);
                {
                    const auto &pb = g_recorded_buttons["##home_profile_btn"];
                    assert(pb.max.x <= pb.win_max.x + 1.0f);
                }

                // (b) Saves: ##saves_import_btn and ##saves_export_btn stay inside card and never overlap
                ctrl.navigate_to(NavSection::Games);
                ctrl.set_games_subtab(GamesSubTab::Saves);
                for (int f = 0; f < 2; f++) {
                    begin_headless_frame(vp.x, vp.y);
                    views::render_app_shell(ctrl, fonts, cb, true);
                    end_headless_frame();
                }
                assert(g_recorded_buttons["##saves_import_btn"].seen && g_recorded_buttons["##saves_export_btn"].seen);
                {
                    const auto &ib = g_recorded_buttons["##saves_import_btn"];
                    const auto &eb = g_recorded_buttons["##saves_export_btn"];
                    assert(ib.max.x <= ib.win_max.x + 1.0f);
                    assert(eb.max.x <= eb.win_max.x + 1.0f);
                    const bool overlap_x = (ib.min.x < eb.max.x - 0.5f) && (eb.min.x < ib.max.x - 0.5f);
                    const bool overlap_y = (ib.min.y < eb.max.y - 0.5f) && (eb.min.y < ib.max.y - 0.5f);
                    assert(!(overlap_x && overlap_y));
                }

                // (c) Pokémon Editor: footer ##pk_save never clipped vertically OR horizontally; stat cells never overlap EV slider!
                ctrl.navigate_to(NavSection::Pokemon);
                for (int f = 0; f < 2; f++) {
                    begin_headless_frame(vp.x, vp.y);
                    views::render_app_shell(ctrl, fonts, cb, true);
                    end_headless_frame();
                }
                assert(g_recorded_buttons["##pk_save"].seen);
                {
                    const auto &sb = g_recorded_buttons["##pk_save"];
                    assert(sb.max.y <= sb.win_max.y + 1.0f);
                    assert(sb.max.x <= sb.win_max.x + 1.0f);
                }
                const char *stat_en[6] = {"HP", "Atk", "Def", "SpA", "SpD", "Spe"};
                const char *stat_pt[6] = {"HP", "Atq", "Def", "AtE", "DfE", "Vel"};
                ImFont *cf = fonts.caption ? fonts.caption : ImGui::GetFont();
                ImFont *bf = fonts.body_bold ? fonts.body_bold : ImGui::GetFont();
                for (int k = 1; k <= 5; k++) {
                    char st_id[16];
                    std::snprintf(st_id, sizeof st_id, "##st%d", k);
                    assert(g_recorded_buttons[st_id].seen);
                    const auto &sr = g_recorded_buttons[st_id];
                    const char *snm = UI_TR(stat_en[k], stat_pt[k]);
                    const float text_w = cf->CalcTextSizeA(cf->FontSize, FLT_MAX, 0.0f, snm).x;
                    const float plus_w = bf->CalcTextSizeA(bf->FontSize, FLT_MAX, 0.0f, "+").x;
                    assert((sr.max.x - sr.min.x) >= text_w + plus_w + ui_design::sc(12.0f));
                    assert(sr.max.x < sr.win_max.x);
                }

                // (d) Tools -> Cheats: ##odds_less & ##odds_more stay inside card AND leave room for Runtime / "Tiempo real" badge!
                ctrl.navigate_to(NavSection::Tools);
                ctrl.set_tools_subtab(ToolsSubTab::Cheats);
                for (int f = 0; f < 2; f++) {
                    begin_headless_frame(vp.x, vp.y);
                    views::render_app_shell(ctrl, fonts, cb, true);
                    end_headless_frame();
                }
                assert(g_recorded_buttons["##odds_less"].seen && g_recorded_buttons["##odds_more"].seen);
                {
                    const auto &ol = g_recorded_buttons["##odds_less"];
                    const auto &om = g_recorded_buttons["##odds_more"];
                    assert(ol.max.x < om.min.x);
                    assert(om.max.x <= om.win_max.x + 1.0f);
                    // Badge sits at ol.min.x - sc(10) - badge_w; must fit cleanly inside card left bound!
                    const float rt_bw = ImGui::CalcTextSize(UI_TR("Runtime", "Runtime"), nullptr, true).x + ui_design::sc(16.0f);
                    assert(ol.min.x - ui_design::sc(10.0f) - rt_bw > ol.win_min.x + ui_design::sc(60.0f));
                }

                // (e) Tools -> HD Textures: renders Continue button when made-not-checked
                ctrl.set_tools_subtab(ToolsSubTab::HdTextures);
                begin_headless_frame(vp.x, vp.y);
                views::render_app_shell(ctrl, fonts, cb, true);
                end_headless_frame();
                assert(g_recorded_buttons["##tools_hd_start"].seen);
            }
        }
    }

    // 6. Diagnostics post-reboot refresh: destroying & recreating ImGuiContext refreshes log tail immediately
    {
        fs::create_directories(tmp / "logs");
        {
            std::ofstream lf(tmp / "logs/play.log", std::ios::binary);
            lf << "boot-session-1\n";
        }
        ctrl.navigate_to(NavSection::UpdatesDiagnostics);
        ctrl.set_updates_subtab(UpdatesSubTab::Diagnostics);
        ui_design::FontSet fonts = build_dejavu_fontset(ImGui::GetIO(), font_dir, 1.0f);
        ui_design::apply_imgui_style(ImGui::GetStyle(), 1.0f);
        begin_headless_frame(1600.0f, 900.0f);
        views::render_app_shell(ctrl, fonts, cb, true);
        end_headless_frame();

        // Write new log line & simulate in-place reboot with a brand-new ImGuiContext (frame count resets to 0!)
        {
            std::ofstream lf(tmp / "logs/play.log", std::ios::binary | std::ios::app);
            lf << "boot-session-2\n";
        }
        ImGuiContext *old_ctx = ImGui::GetCurrentContext();
        ImGuiContext *new_ctx = ImGui::CreateContext();
        ImGui::SetCurrentContext(new_ctx);
        ImGui::GetIO().IniFilename = nullptr;
        ui_design::FontSet fonts2 = build_dejavu_fontset(ImGui::GetIO(), font_dir, 1.0f);
        ui_design::apply_imgui_style(ImGui::GetStyle(), 1.0f);
        begin_headless_frame(1600.0f, 900.0f);
        views::render_app_shell(ctrl, fonts2, cb, true);
        end_headless_frame();
        ImGui::DestroyContext(new_ctx);
        ImGui::SetCurrentContext(old_ctx);
    }

    // Restore 1.0x style and EN language
    g_test_lang = UI_LANG_EN;
    ui_design::apply_imgui_style(ImGui::GetStyle(), 1.0f);
    ctrl.shutdown();
}

int main(int argc, char **argv) {
    assert(argc >= 3);
    fs::path tmp = fs::u8path(argv[1]);
    fs::path font_dir = fs::u8path(argv[2]);
    fs::create_directories(tmp);

    IMGUI_CHECKVERSION();
    ImGuiContext *ctx = ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.IniFilename = nullptr;
    ui_design::FontSet default_fonts = build_dejavu_fontset(io, font_dir, 1.0f);
    (void)default_fonts;
    ui_design::apply_imgui_style(ImGui::GetStyle(), 1.0f);

    test_m4_c1_stepper_and_c2_text_field();
    test_m4_h10_dialogs_and_shortcuts(tmp);
    test_all_views_responsive_and_i18n(tmp);
    test_pokemon_error_headings_and_states(tmp);
    test_uat_navigation_and_isolation(tmp);
    test_player_text_wanted(tmp);
    test_dlc_entry_points(tmp);
    test_hidpi_geometry_and_i18n_layout(tmp, font_dir);

    ImGui::DestroyContext(ctx);
    std::printf("ok: headless ImGui UI suite passed (real ui_text.c + DejaVu + 1x/1.5x/2x HiDPI geometry + 7 views x 4 langs)\n");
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


def extract_shiny_tier_helpers():
    src = (ROOT / "runtime/hle/sv_shiny_rate.c").read_text(encoding="utf-8")
    start = src.index("static const uint16_t k_tiers[] =")
    end = src.index("\nstatic bool sv_shiny_rate_enabled_for_active_slot", start)
    return src[start:end]


def build_harness(cxx, extra_flags, label, td, harness, name):
    """`harness` with the real views, components, workflows and translations (test_launcher_dpi.py builds its own too)."""
    src = Path(td) / f"{name}.cpp"
    shiny_helpers = "\nextern \"C\" {\n" + extract_shiny_tier_helpers() + "\n}\n"
    src.write_text(harness + shiny_helpers, encoding="utf-8")
    suffix = ".exe" if os.name == "nt" else ""
    exe = Path(td) / f"{name}_{label}{suffix}"

    # Compile real runtime/ui_text.c with matching C compiler so EN/PT/ES/ZH translations are genuine.
    cxx0 = Path(cxx[0]).name
    cc_bin = "gcc" if "g++" in cxx0 else "clang"
    cc_path = shutil.which(cc_bin) or shutil.which("clang") or shutil.which("gcc") or "cc"
    ui_text_obj = Path(td) / f"ui_text_{label}.o"
    cc_cmd = [
        cc_path, "-std=c11", "-O1", "-g",
        f"-I{ROOT / 'runtime'}",
        *extra_flags,
        "-c", str(ROOT / "runtime/ui_text.c"),
        "-o", str(ui_text_obj),
    ]
    rc_c = subprocess.run(cc_cmd, capture_output=True, text=True)
    if rc_c.returncode != 0:
        print(f"FAIL compile ui_text.c ({label}):\n{rc_c.stdout}\n{rc_c.stderr}", file=sys.stderr)
        sys.exit(1)

    sources = [
        str(src),
        str(ui_text_obj),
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
        str(ROOT / "runtime/ui/launcher/app/dlc_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/launcher_controller.cpp"),
        str(ROOT / "runtime/ui/launcher/app/notifications.cpp"),
        str(ROOT / "runtime/ui/launcher/app/pokemon_workflow.cpp"),
        str(ROOT / "runtime/ui/launcher/app/save_workflow.cpp"),
        str(ROOT / "runtime/ui/win_zip.cpp"),
        str(ROOT / "runtime/ui/launcher/components/dialogs.cpp"),
        str(ROOT / "runtime/ui/launcher/components/game_switcher.cpp"),
        str(ROOT / "runtime/ui/launcher/components/inputs.cpp"),
        str(ROOT / "runtime/ui/launcher/components/primitives.cpp"),
        str(ROOT / "runtime/ui/launcher/components/progress.cpp"),
        str(ROOT / "runtime/ui/launcher/components/toast_overlay.cpp"),
        str(ROOT / "runtime/ui/launcher/views/app_shell.cpp"),
        str(ROOT / "runtime/ui/launcher/views/battle_view.cpp"),
        str(ROOT / "runtime/ui/launcher/views/dlc_panel.cpp"),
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
        "-DPOKEV_UI_TEST_RECORD_BUTTON",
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
    return exe


def build_and_run(cxx, extra_flags, label, td, env_extra=None):
    exe = build_harness(cxx, extra_flags, label, td, HARNESS_CPP, "test_launcher_ui")
    scratch = Path(td) / f"scratch_{label}"
    scratch.mkdir(parents=True, exist_ok=True)
    env = os.environ.copy()
    if env_extra:
        env.update(env_extra)
    font_dir = ROOT / "third_party/fonts/DejaVu"
    run = subprocess.run([str(exe), str(scratch), str(font_dir)], capture_output=True, text=True, env=env)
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
