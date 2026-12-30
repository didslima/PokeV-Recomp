#!/usr/bin/env python3
"""Add DLC, from the button to the files, without a window, a game or keys.

1. The model (domain/dlc_model.cpp): Ryujinx's dlc.json, the count of installed images.
2. LauncherController + DlcWorkflow: what the one button does (Ryujinx's packages, the file dialog, prod.keys), for which
   game, what is refused while an import runs, and that nothing stays busy after a success, a failure, an exception, a
   cancellation or the window closing.
3. The import itself, taken from runtime/ui/launcher.mm (import_packages, dlc_import, the pages' own dlc_start, the setup's
   import_game_files_step and the shell's dlc_import_for_shell) with the zaimport process simulated.

The clicks on Home and on the Games page's cards are in test_launcher_ui.py, the panel's layout in test_launcher_dpi.py."""
import os
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import test_launcher_ui as ui  # noqa: E402  (find_cxx, find_sanitizer_cxx)

COMMON = r'''
#undef NDEBUG
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
namespace fs = std::filesystem;

static void put(const fs::path &p, const std::string &s) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}
static std::string get(const fs::path &p) {
    std::ifstream f(p, std::ios::binary);
    std::stringstream s; s << f.rdbuf();
    return s.str();
}
template <class F> static void until(F f) {  // (a worker reaching a state; far more than it needs, sanitizers included)
    for (int i = 0; i < 20000 && !f(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    assert(f());
}
'''

CONTROLLER = COMMON + r'''
#include "launcher/app/launcher_controller.h"
#include "launcher/domain/dlc_model.h"
using namespace launcher;

static void test_model(const fs::path &tmp) {
    const fs::path game = tmp / "count";
    assert(count_dlc_images("") == 0 && count_dlc_images(game.u8string()) == 0);
    put(game / "aoc/.import.txt", "what a failed import leaves");
    put(game / "aoc/01008f6008c5f001.bin.part", "a cut one");
    assert(count_dlc_images(game.u8string()) == 0);  // (an aoc/ alone is no DLC)
    put(game / "aoc/01008f6008c5f001.bin", "x");
    put(game / "aoc/01008f6008c5f002.bin", "x");
    assert(count_dlc_images(game.u8string()) == 2);

    const auto p = parse_ryujinx_dlc_paths(
        R"([{"path": "C:\\Jogos\\Pok\u00e9mon \"DLC\".NSP", "dlc_nca_list": [{"path": "/abc.nca", "title_id": 1, "is_enabled": true}]},)"
        R"({"path": "/a/\ud83d\ude00.xci"}, {"path": "/a/b.nsp"}, {"path": "/a/b.nsp"}, {"path": "/a/save.txt"}])");
    assert(p.size() == 3);
    assert(p[0] == "C:\\Jogos\\Pok\xc3\xa9mon \"DLC\".NSP" && p[1] == "/a/\xf0\x9f\x98\x80.xci" && p[2] == "/a/b.nsp");
    // another program's file, cut anywhere or full of nonsense, is only a file without packages
    const std::string whole = R"([{"path": "/a/\ud83d\ude00\u00e9.nsp"}])";
    for (size_t n = 0; n <= whole.size(); n++) assert(parse_ryujinx_dlc_paths(whole.substr(0, n)).size() <= 1);
    assert(parse_ryujinx_dlc_paths("\"\\ud83d.nsp\"").at(0) == "\xef\xbf\xbd.nsp");
    assert(parse_ryujinx_dlc_paths("\"\\ud83d\\u0041.nsp\"").at(0) == "\xef\xbf\xbd" "A.nsp");
    assert(parse_ryujinx_dlc_paths("\"\\u12").empty() && parse_ryujinx_dlc_paths("\"abc.nsp\\").size() <= 1);

    // each game's own dlc.json, in any of Ryujinx's folders, and only packages that are still there
    const fs::path ry = tmp / "Ryujinx", pkg = tmp / "teal.nsp";
    put(pkg, "nsp");
    put(ry / "games/01008f6008c5e000/dlc.json", "[{\"path\": \"" + pkg.generic_u8string() + "\"}, {\"path\": \"/gone/indigo.nsp\"}]");
    const std::vector<std::string> dirs = {(tmp / "nowhere").u8string(), ry.u8string(), ry.u8string()};
    assert(find_ryujinx_dlc_packages(dirs, GameSlot::Violet) == std::vector<std::string>{pkg.generic_u8string()});
    assert(find_ryujinx_dlc_packages(dirs, GameSlot::Scarlet).empty());
    assert(find_ryujinx_dlc_packages({}, GameSlot::Violet).empty());
}

// ---- the controller with a backend that does what each test says
struct Backend {
    GameReadiness ready[2] = {GameReadiness::Ready, GameReadiness::Ready};
    std::atomic<int> dlc[2] = {{0}, {0}};
    std::vector<std::string> ryujinx[2];
    int package_dialogs[2] = {0, 0}, keys_dialogs[2] = {0, 0};
    std::atomic<int> imports{0}, deletes{0}, builds{0}, saves{0};
    std::function<DlcImportResult(const JobContext &)> run = [](const JobContext &) { DlcImportResult r; r.ok = true; return r; };
    GameSlot last_slot = GameSlot::Violet;
    std::string last_dir, last_keys;
    std::vector<std::string> last_packages;

    LauncherBackendHooks hooks(const fs::path &tmp) {
        LauncherBackendHooks h;
        h.probe_installation = [this](GameSlot s) {
            GameInstallation i;
            i.slot = s;
            i.readiness = ready[slot_index(s)];
            i.install_dir = std::string("games/") + slot_key(s);
            i.dlc_count = dlc[slot_index(s)];
            i.has_dlc = i.dlc_count > 0;
            i.build_cache_present = true;
            return i;
        };
        h.probe_fonts = [] { return FontStatus{}; };
        h.delete_game_files = [this](const std::string &, std::string &) { deletes++; return true; };
        h.clear_build_cache = [this](const std::string &, std::string &) { deletes++; return true; };
        h.build_hooks.import_files = [this](const std::string &, const std::string &, const JobContext &, SetupFailure &, std::string &) { builds++; return true; };
        h.build_hooks.compile_code = [this](const std::string &, const JobContext &, SetupFailure &, std::string &) { builds++; return true; };
        h.save_hooks.resolve_save_root = [this, tmp](GameSlot) { saves++; return (tmp / "save").u8string(); };
        h.dlc_hooks.find_ryujinx_packages = [this](GameSlot s) { return ryujinx[slot_index(s)]; };
        h.dlc_hooks.open_package_picker = [this](GameSlot s) { package_dialogs[slot_index(s)]++; };
        h.dlc_hooks.open_keys_picker = [this](GameSlot s) { keys_dialogs[slot_index(s)]++; };
        h.dlc_hooks.import_packages = [this](GameSlot s, const std::string &dir, const std::vector<std::string> &pkgs,
                                             const std::string &keys, const JobContext &ctx) {
            last_slot = s, last_dir = dir, last_packages = pkgs, last_keys = keys;
            imports++;
            DlcImportResult r = run(ctx);
            if (r.ok) dlc[slot_index(s)] = (int)pkgs.size();
            return r;
        };
        return h;
    }
};

struct Rig {
    Backend b;
    LauncherController c;
    explicit Rig(const fs::path &tmp, GameSlot active = GameSlot::Violet, const std::function<void(Backend &)> &before = {})
        : c((before ? before(b) : void(), b.hooks(tmp))) {
        c.initialize("v0", tmp.u8string(), "Vulkan", active, 0, false);
        c.tick();
    }
    void finish() {  // the import's end, and what the next frame makes of it
        c.jobs().wait(DlcWorkflow::kJobKey);
        c.tick();
        c.tick();
    }
    const DlcSlotState &last(GameSlot s) { return c.state().dlc.slots[slot_index(s)]; }
    bool toast(const std::string &title, const std::string &detail = "") {
        for (const auto &t : c.notifications().snapshot()) if (t.title == title && (detail.empty() || t.detail == detail)) return true;
        return false;
    }
    // Nothing is left busy: every action is open again, the state says so, and the button works
    void assert_free() {
        assert(!c.dlc_workflow().is_busy() && !c.state().dlc.busy && !c.state().maintenance_busy);
        assert(!c.is_globally_busy() && !c.is_exclusive_action_blocked());
        assert(c.can_play(c.state().active_game));
    }
};

static DlcImportResult failed(const char *why, bool keys = false) {
    DlcImportResult r; r.message = why; r.needs_keys = keys; return r;
}

static void test_ryujinx_found(const fs::path &tmp) {
    // Scarlet's button while Violet is the active game: Scarlet's packages, into Scarlet's folder
    Rig r(tmp, GameSlot::Violet, [](Backend &b) { b.ryujinx[1] = {"/r/teal.nsp", "/r/indigo.nsp"}; });
    assert(r.c.state().ryujinx_has_dlc[1] && !r.c.state().ryujinx_has_dlc[0]);
    assert(r.c.request_add_dlc(GameSlot::Scarlet));
    r.finish();
    assert(r.b.imports == 1 && r.b.last_slot == GameSlot::Scarlet && r.b.last_dir == "games/scarlet");
    assert(r.b.last_packages == r.b.ryujinx[1] && r.b.last_keys.empty());
    assert(r.b.package_dialogs[0] + r.b.package_dialogs[1] + r.b.keys_dialogs[0] + r.b.keys_dialogs[1] == 0);
    assert(r.toast("DLC added to Pok\xc3\xa9mon Scarlet"));
    // it shows: the count is read again, Ryujinx's isn't offered any more, the active game is what it was
    assert(r.c.state().games[1].dlc_count == 2 && r.c.state().games[1].has_dlc && r.c.state().games[0].dlc_count == 0);
    assert(!r.c.state().ryujinx_has_dlc[1] && r.c.state().active_game == GameSlot::Violet);
    assert(!r.last(GameSlot::Scarlet).failed);
    r.assert_free();
    // one more: Ryujinx's are in already, so the player picks the file
    assert(r.c.request_add_dlc(GameSlot::Scarlet));
    assert(r.b.imports == 1 && r.b.package_dialogs[1] == 1 && r.b.package_dialogs[0] == 0);
}

static void test_ryujinx_missing_then_added(const fs::path &tmp) {
    Rig r(tmp);
    assert(!r.c.state().ryujinx_has_dlc[0]);
    assert(r.c.request_add_dlc(GameSlot::Violet));
    assert(r.b.package_dialogs[0] == 1 && r.b.imports == 0);
    r.assert_free();  // (a file dialog, open or closed without a file, holds nothing)
    assert(!r.c.request_import_dlc(GameSlot::Violet, {}));
    r.assert_free();
    // added in Ryujinx with this window open: seen at the next look
    r.b.ryujinx[0] = {"/r/teal.nsp"};
    r.c.mark_refresh_needed();
    r.c.tick();
    assert(r.c.state().ryujinx_has_dlc[0]);
    // the picked file
    assert(r.c.request_import_dlc(GameSlot::Violet, {"/d/teal.nsp"}));
    r.finish();
    assert(r.b.last_packages == std::vector<std::string>{"/d/teal.nsp"} && r.c.state().games[0].dlc_count == 1);
    r.assert_free();
}

static void test_no_dlc_in_the_files(const fs::path &tmp) {
    // Ryujinx's list names something else (an update): said, and the next press asks for the file instead of trying it again
    Rig r(tmp, GameSlot::Violet, [](Backend &b) { b.ryujinx[0] = {"/r/update.nsp"}; });
    r.b.run = [](const JobContext &) { return failed("no Pok\xc3\xa9mon Violet DLC packages found in these files"); };
    assert(r.c.request_add_dlc(GameSlot::Violet));
    r.finish();
    assert(r.last(GameSlot::Violet).failed && !r.last(GameSlot::Violet).needs_keys && !r.last(GameSlot::Scarlet).failed);
    assert(r.last(GameSlot::Violet).message.find("no Pok\xc3\xa9mon Violet DLC") == 0);
    assert(r.toast("Could not add the DLC", r.last(GameSlot::Violet).message));
    assert(r.c.state().games[0].dlc_count == 0);
    r.assert_free();
    assert(r.c.request_add_dlc(GameSlot::Violet));
    assert(r.b.imports == 1 && r.b.package_dialogs[0] == 1);
}

static void test_keys_asked_for_next(const fs::path &tmp) {
    Rig r(tmp);
    r.b.run = [&r](const JobContext &) {
        if (r.b.last_keys != "/k/prod.keys") return failed("prod.keys missing", true);
        DlcImportResult ok; ok.ok = true; return ok;
    };
    assert(r.c.request_import_dlc(GameSlot::Scarlet, {"/d/a.nsp", "/d/b.nsp"}));
    r.finish();
    assert(r.last(GameSlot::Scarlet).needs_keys && !r.last(GameSlot::Violet).needs_keys);
    r.assert_free();
    assert(r.c.request_add_dlc(GameSlot::Violet) && r.b.package_dialogs[0] == 1);  // (the other game's button is unchanged)
    assert(r.c.request_add_dlc(GameSlot::Scarlet) && r.b.keys_dialogs[1] == 1 && r.b.package_dialogs[1] == 0);
    assert(!r.c.request_import_dlc_keys(GameSlot::Violet, "/k/prod.keys"));       // (nothing waits for keys there)
    assert(r.c.request_import_dlc_keys(GameSlot::Scarlet, "/k/other.txt"));         // not a prod.keys: asked again
    r.finish();
    assert(r.last(GameSlot::Scarlet).needs_keys);
    assert(r.c.request_import_dlc_keys(GameSlot::Scarlet, "/k/prod.keys"));
    r.finish();
    assert(r.b.last_packages == (std::vector<std::string>{"/d/a.nsp", "/d/b.nsp"}) && r.b.last_slot == GameSlot::Scarlet);
    assert(!r.last(GameSlot::Scarlet).failed && r.c.state().games[1].dlc_count == 2);
    r.assert_free();
}

// The Games page's button: every game that is set up, each taking its own
static void test_both_games(const fs::path &tmp) {
    const std::string none = "no Pok\xc3\xa9mon DLC packages found in these files";
    auto for_slots = [none](Rig &r, bool violet, bool scarlet) {  // (whose DLC the picked files hold)
        r.b.run = [&r, violet, scarlet, none](const JobContext &) {
            DlcImportResult res;
            res.ok = r.b.last_slot == GameSlot::Violet ? violet : scarlet;
            if (!res.ok) res.not_its_dlc = true, res.message = none;
            return res;
        };
    };
    for (int has = 0; has < 4; has++) {  // one dialog; the files are offered to both
        Rig r(tmp);
        const bool v = has & 1, s = has & 2;
        for_slots(r, v, s);
        assert(r.c.request_add_dlc_games() && r.b.package_dialogs[0] + r.b.package_dialogs[1] == 1);
        assert(r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp", "/d/b.nsp"}));
        r.finish();
        assert(r.b.imports == 2 && r.b.last_dir == "games/scarlet");
        assert(r.toast("DLC added to Pok\xc3\xa9mon Violet") == v && r.toast("DLC added to Pok\xc3\xa9mon Scarlet") == s);
        // the one that found nothing of its own is no failure beside the other; neither: said once
        assert(r.toast("Could not add the DLC", none) == !has && r.last(GameSlot::Violet).failed == !has && !r.last(GameSlot::Scarlet).failed);
        assert(r.c.state().games[0].has_dlc == v && r.c.state().games[1].has_dlc == s);
        r.assert_free();
    }
    {   // a real failure is told beside the other's success
        Rig r(tmp);
        r.b.run = [&r](const JobContext &) {
            if (r.b.last_slot == GameSlot::Scarlet) return failed("damaged");
            DlcImportResult ok; ok.ok = true; return ok;
        };
        assert(r.c.request_add_dlc_games() && r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}));
        r.finish();
        assert(r.toast("DLC added to Pok\xc3\xa9mon Violet") && r.toast("Could not add the DLC", "damaged") && r.last(GameSlot::Scarlet).failed);
        r.assert_free();
    }
    {   // the keys, asked for once, serve both
        Rig r(tmp);
        r.b.run = [&r](const JobContext &) {
            if (r.b.last_keys.empty()) return failed("prod.keys missing", true);
            DlcImportResult ok; ok.ok = true; return ok;
        };
        assert(r.c.request_add_dlc_games() && r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}));
        r.finish();
        assert(r.b.imports == 2 && r.c.request_add_dlc_games() && r.b.keys_dialogs[0] + r.b.keys_dialogs[1] == 1);
        assert(r.c.request_import_dlc_keys(GameSlot::Violet, "/k/prod.keys"));
        r.finish();
        assert(r.b.imports == 4 && r.c.state().games[0].has_dlc && r.c.state().games[1].has_dlc);
        r.assert_free();
    }
    {   // Ryujinx's, each game's own, by the click
        Rig r(tmp, GameSlot::Violet, [](Backend &b) { b.ryujinx[0] = {"/r/v.nsp"}; b.ryujinx[1] = {"/r/s.nsp"}; });
        std::vector<std::string> seen;
        r.b.run = [&](const JobContext &) { seen.push_back(slot_key(r.b.last_slot) + r.b.last_packages.at(0)); DlcImportResult ok; ok.ok = true; return ok; };
        assert(r.c.request_add_dlc_games());
        r.finish();
        assert((seen == std::vector<std::string>{"violet/r/v.nsp", "scarlet/r/s.nsp"}) && r.b.package_dialogs[0] + r.b.package_dialogs[1] == 0);
        r.assert_free();
    }
    {   // cancelled during the first: the second doesn't start
        Rig r(tmp);
        std::atomic<bool> in{false};
        r.b.run = [&in](const JobContext &ctx) { in = true; until([&] { return ctx.is_cancelled(); }); return failed("cancelled"); };
        assert(r.c.request_add_dlc_games() && r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}));
        until([&] { return in.load(); });
        r.c.request_cancel_dlc();
        r.finish();
        assert(r.b.imports == 1 && !r.last(GameSlot::Violet).failed && !r.last(GameSlot::Scarlet).failed);
        r.assert_free();
    }
    {   // one game set up: that one alone; Home's button after a dialog of the other: its game alone again
        Rig r(tmp, GameSlot::Violet, [](Backend &b) { b.ready[1] = GameReadiness::NotInstalled; });
        assert(r.c.request_add_dlc_games() && r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}));
        r.finish();
        assert(r.b.imports == 1 && r.b.last_slot == GameSlot::Violet);
        Rig q(tmp);
        assert(q.c.request_add_dlc_games() && q.c.request_add_dlc(GameSlot::Scarlet) && q.c.request_import_dlc(GameSlot::Scarlet, {"/d/a.nsp"}));
        q.finish();
        assert(q.b.imports == 1 && q.b.last_slot == GameSlot::Scarlet);
    }
}

static void test_game_that_cannot_take_it(const fs::path &tmp) {
    for (GameReadiness bad : {GameReadiness::NotInstalled, GameReadiness::ForeignFiles}) {
        Rig r(tmp, GameSlot::Violet, [bad](Backend &b) { b.ready[1] = bad; b.ryujinx[1] = {"/r/teal.nsp"}; });
        assert(!r.c.has_game_files(GameSlot::Scarlet) && !r.c.state().ryujinx_has_dlc[1]);
        assert(!r.c.request_add_dlc(GameSlot::Scarlet));
        assert(!r.c.request_import_dlc(GameSlot::Scarlet, {"/d/a.nsp"}));  // (deleted while the dialog was open)
        assert(r.toast("Could not add the DLC", "Set up the game first."));
        assert(r.b.imports == 0 && r.b.package_dialogs[1] == 0);
        r.assert_free();
        assert(r.c.request_add_dlc(GameSlot::Violet));  // (and never the other one's instead)
        assert(r.b.package_dialogs[0] == 1);
    }
    // copied but not compiled yet is a game: the DLC doesn't wait for the compiler
    Rig r(tmp, GameSlot::Violet, [](Backend &b) { b.ready[1] = GameReadiness::NeedsRebuild; });
    assert(r.c.has_game_files(GameSlot::Scarlet) && r.c.request_import_dlc(GameSlot::Scarlet, {"/d/a.nsp"}));
    r.finish();
    assert(r.b.imports == 1);
}

// Everything that writes game files or saves is refused while the DLC is written, for either game; and the other way round
static void test_conflicting_operations(const fs::path &tmp) {
    Rig r(tmp);
    put(tmp / "imported_save/main", "save");
    std::atomic<bool> go{false};
    r.b.run = [&go](const JobContext &ctx) {
        ctx.report_progress(0.4f, "");
        until([&] { return go.load(); });
        DlcImportResult ok; ok.ok = true; return ok;
    };
    r.c.open_confirm_delete_files(GameSlot::Violet);  // (a question that was already on screen)
    r.c.clear_confirm_open_flag();
    assert(r.c.state().confirm_modal.kind == PendingConfirmKind::DeleteGameFiles);
    assert(r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}));
    // (at once, not from the next frame on)
    assert(r.c.state().dlc.busy && r.c.state().maintenance_busy && r.c.is_globally_busy() && r.c.is_exclusive_action_blocked());
    until([&] { return r.c.dlc_workflow().snapshot().progress == 0.4f; });
    r.c.tick();
    assert(r.c.state().dlc.busy && r.c.state().dlc.target_slot == GameSlot::Violet && r.c.state().dlc.progress == 0.4f);
    assert(r.c.state().maintenance_busy && r.c.is_globally_busy() && r.c.is_exclusive_action_blocked());  // (still, frames later)

    r.c.confirm_pending_modal();
    for (GameSlot s : {GameSlot::Violet, GameSlot::Scarlet}) {
        r.c.open_confirm_delete_files(s);
        assert(r.c.state().confirm_modal.kind == PendingConfirmKind::None);
        r.c.open_confirm_clear_cache(s);
        assert(r.c.state().confirm_modal.kind == PendingConfirmKind::None);
        r.c.open_confirm_restore_backup(s, "save/backup-1", "1");
        assert(r.c.state().confirm_modal.kind == PendingConfirmKind::None);
        r.c.set_setup_source_dir("/d");
        assert(!r.c.request_setup(s) && !r.c.request_compile_only(s) && !r.c.request_recompile(s));
        assert(!r.c.can_play(s) && !r.c.request_import_save(s, (tmp / "imported_save").u8string()) && !r.c.request_export_save(s, (tmp / "x.zip").u8string()));
        assert(!r.c.request_add_dlc(s) && !r.c.request_import_dlc(s, {"/d/b.nsp"}));
    }
    assert(!r.c.switch_active_game(GameSlot::Scarlet) && !r.c.request_play());
    assert(!r.c.navigate_to(NavSection::Pokemon));
    for (const char *key : {"delete_game_files", "clear_build_cache", "save_op"}) r.c.jobs().wait(key);  // (one that got through would count below)
    assert(r.b.deletes == 0 && r.b.builds == 0 && r.b.saves == 0 && r.b.imports == 1);
    assert(r.b.package_dialogs[0] + r.b.package_dialogs[1] == 0);
    go = true;
    r.finish();
    r.assert_free();

    // ... and the DLC waits for a deletion and for a build
    std::atomic<bool> held{true};
    for (const char *key : {"delete_game_files", "clear_build_cache", "save_op", "cheat_apply", "pokemon_op"}) {
        held = true;
        assert(r.c.jobs().start(key, [&held](const JobContext &) { until([&] { return !held; }); return JobResult{true, false, ""}; }));
        assert(!r.c.request_add_dlc(GameSlot::Violet) && !r.c.request_import_dlc(GameSlot::Violet, {"/d/c.nsp"}));
        held = false;
        r.c.jobs().wait(key);
        r.c.tick();
        r.assert_free();
    }
    BuildStateSnapshot building;
    building.busy = true;
    r.c.sync_external_build_snapshot(building);
    assert(!r.c.request_add_dlc(GameSlot::Scarlet) && !r.c.request_import_dlc(GameSlot::Scarlet, {"/d/c.nsp"}));
    r.c.sync_external_build_snapshot({});
    r.c.tick();
    assert(r.b.imports == 1);
}

static void test_busy_is_always_released(const fs::path &tmp) {
    Rig r(tmp);
    auto again = [&r] { return r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}); };
    // a failure, with and without a reason
    r.b.run = [](const JobContext &) { return failed("damaged"); };
    assert(again()); r.finish(); r.assert_free();
    assert(r.last(GameSlot::Violet).message == "damaged");
    r.b.run = [](const JobContext &) { return failed(""); };
    assert(again()); r.finish(); r.assert_free();
    assert(r.last(GameSlot::Violet).message == "The DLC couldn't be added.");
    // an exception of either kind
    r.b.run = [](const JobContext &) -> DlcImportResult { throw std::runtime_error("disk full"); };
    assert(again()); r.finish(); r.assert_free();
    assert(r.last(GameSlot::Violet).failed && r.toast("Could not add the DLC", "The DLC couldn't be added."));
    r.b.run = [](const JobContext &) -> DlcImportResult { throw 7; };
    assert(again()); r.finish(); r.assert_free();
    assert(r.last(GameSlot::Violet).failed);
    // cancelled: no error, the button is what it was
    std::atomic<bool> in{false};
    r.b.run = [&in](const JobContext &ctx) {
        in = true;
        until([&] { return ctx.is_cancelled(); });
        return failed("cancelled");
    };
    assert(again());
    until([&] { return in.load(); });
    r.c.request_cancel_dlc();
    assert(r.c.state().dlc.cancel_requested);
    r.finish(); r.assert_free();
    assert(!r.last(GameSlot::Violet).failed && r.toast("Adding the DLC was cancelled"));
    assert(r.c.state().games[0].dlc_count == 0);
    // cancelled too late: it is in, and says so
    in = false;
    r.b.run = [&in](const JobContext &ctx) {
        in = true;
        until([&] { return ctx.is_cancelled(); });
        DlcImportResult ok; ok.ok = true; return ok;
    };
    assert(again());
    until([&] { return in.load(); });
    r.c.request_cancel_dlc();
    r.finish(); r.assert_free();
    assert(r.c.state().games[0].dlc_count == 1 && r.toast("DLC added to Pok\xc3\xa9mon Violet"));
    r.c.request_cancel_dlc();  // (nothing runs)
    r.assert_free();
}

static void test_window_closed_and_worker_refused(const fs::path &tmp) {
    std::atomic<bool> in{false}, out{false};
    {
        Rig r(tmp);
        r.b.run = [&](const JobContext &ctx) {
            in = true;
            until([&] { return ctx.is_cancelled(); });
            out = true;
            return failed("cancelled");
        };
        assert(r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}));
        until([&] { return in.load(); });
        r.c.shutdown();  // (ends the import and waits for it)
        assert(out && !r.c.dlc_workflow().is_busy());
        // no worker any more: refused, and not left busy
        assert(!r.c.request_import_dlc(GameSlot::Violet, {"/d/a.nsp"}));
        assert(!r.c.dlc_workflow().is_busy());
    }
}

static void test_results_of_a_setup_and_deletion(const fs::path &tmp) {
    Rig r(tmp);
    r.c.report_setup_dlc(GameSlot::Scarlet, {"/d/a.nsp"}, failed("prod.keys missing", true));
    r.c.tick();
    assert(r.last(GameSlot::Scarlet).needs_keys && r.toast("Could not add the DLC", "prod.keys missing"));
    assert(r.c.request_add_dlc(GameSlot::Scarlet) && r.b.keys_dialogs[1] == 1);  // (the packages it found are remembered)
    // the game deleted: that failure is about nothing now
    r.c.open_confirm_delete_files(GameSlot::Scarlet);
    r.c.confirm_pending_modal();
    r.c.jobs().wait("delete_game_files");
    r.c.tick();
    assert(r.b.deletes == 1 && !r.last(GameSlot::Scarlet).failed && !r.last(GameSlot::Scarlet).needs_keys);
    // set up again: likewise
    r.c.report_setup_dlc(GameSlot::Violet, {"/d/a.nsp"}, failed("damaged"));
    r.c.set_setup_source_dir("/d");
    assert(r.c.request_setup(GameSlot::Violet));
    r.c.jobs().shutdown();
    r.c.tick();
    assert(!r.last(GameSlot::Violet).failed);
    DlcImportResult ok; ok.ok = true;
    r.c.report_setup_dlc(GameSlot::Violet, {"/d/a.nsp"}, ok);
    assert(r.toast("DLC added to Pok\xc3\xa9mon Violet"));
}

int main(int, char **argv) {
    const fs::path tmp = fs::u8path(argv[1]);
    fs::create_directories(tmp);
    test_model(tmp);
    test_ryujinx_found(tmp);
    test_ryujinx_missing_then_added(tmp);
    test_no_dlc_in_the_files(tmp);
    test_keys_asked_for_next(tmp);
    test_both_games(tmp);
    test_game_that_cannot_take_it(tmp);
    test_conflicting_operations(tmp);
    test_busy_is_always_released(tmp);
    test_window_closed_and_worker_refused(tmp);
    test_results_of_a_setup_and_deletion(tmp);
    std::printf("ok: DLC model, workflow and controller\n");
}
'''

IMPORT_HEAD = COMMON + r'''
#include <algorithm>
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include "launcher/app/dlc_workflow.h"
#include "launcher/infra/dialog_paths.h"
#include "launcher/infra/install_location.h"
static struct { std::string game_dir_scarlet, game_dir_violet; } g_settings;
#include "launcher/domain/dlc_model.h"
extern "C" {
#include "log_private.h"
}
#ifdef _WIN32
#include <direct.h>
#define mkdir(p, m) _mkdir(p)
#define realpath(p, out) _fullpath(out, p, 4096)
#endif
#define LARECOMP_VERSION "test"
#define PLAT_EXE_SUFFIX ""
#define SDLCALL
#define TR(en, pt) (en)
static void SDL_Delay(int) { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }

// ---- the launcher around it
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_busy;
static std::string g_root = "active", g_job;
static std::atomic<unsigned long long> g_done, g_total;
static unsigned long long g_phase_base;
static std::atomic<bool> g_import_mode{false}, g_dlc_busy{false};
static float extract_progress() { return g_total ? (float)((double)g_done / (double)g_total) : 0; }
enum { FAIL_NOT_FOUND = 1, FAIL_UNUSABLE, FAIL_KEYS, FAIL_VERSION, FAIL_IMPORT, FAIL_COPY };
static int g_fail;
static void set_failure(int f, const std::string & = "") { g_fail = f; }
static const char *fail_head(int, bool) { return "No prod.keys"; }
static const char *fail_hint(int, bool) { return "Put it next to the files."; }
static void set_job(const char *j) { g_job = j; }
static bool is_dir(const std::string &p) { return fs::is_directory(fs::u8path(p)); }
static bool is_nup(const std::string &p) { return fs::u8path(p).extension() == ".nup"; }
static std::vector<std::string> only_nups(const std::vector<std::string> &v, bool nup = true) {
    std::vector<std::string> o;
    for (auto &p : v) if (is_nup(p) == nup) o.push_back(p);
    return o;
}
enum { KEYS_NONE, KEYS_PROD };
static int keys_kind(const std::string &p) { return get(fs::u8path(p)).find("header_key") != std::string::npos ? KEYS_PROD : KEYS_NONE; }
static std::string find_keys(const std::string &dir, std::string *) { return keys_kind(dir + "/prod.keys") == KEYS_PROD ? dir + "/prod.keys" : ""; }
static std::string find_title_keys(const std::string &, const std::string &) { return ""; }
struct GameIdentity { const char *slot; };
static const GameIdentity *game_identity_for_dir(const char *dir) {
    static const GameIdentity v = {"violet"}, s = {"scarlet"};
    const std::string m = get(fs::u8path(dir) / "exefs/main");
    return m == "violet" ? &v : m == "scarlet" ? &s : nullptr;
}
static std::string check_copied_files(const std::string &d) { return fs::exists(fs::u8path(d) / "exefs/main") ? "" : "missing"; }
static bool rt_resource(const char *, const char *, char *out, size_t n) { std::snprintf(out, n, "zaimport"); return true; }

// ---- zaimport, simulated: writes as the real one does (<id>.bin.part, moved into place when whole), one step per poll
typedef intptr_t PlatProc;
struct Proc { std::vector<std::string> args; std::string log; int polls = 0; bool killed = false; };
static std::vector<Proc> g_procs;
static int g_exit = 0;
static std::string g_last_line = "done: aoc-only, 1 DLC";
static std::function<void(int)> g_on_poll;
static PlatProc plat_spawn(const char *const *argv, const char *log, bool) {
    Proc p;
    for (; *argv; argv++) p.args.push_back(*argv);
    p.log = log;
    std::ofstream(log, std::ios::binary) << "packages read\n";
    g_procs.push_back(p);
    return (PlatProc)g_procs.size();
}
static void plat_proc_kill(PlatProc p) { g_procs[p - 1].killed = true; }
static std::string proc_root(const Proc &p) {  // (<out dir>: after the options and, without --nup, the keys)
    size_t i = 1; bool nup = false;
    for (; i < p.args.size() && p.args[i].rfind("--", 0) == 0; i++) {
        if (p.args[i] == "--nup") nup = true;
        if (p.args[i] == "--game" || p.args[i] == "--title-keys") i++;
    }
    return p.args[nup ? i : i + 1];
}
static int plat_proc_wait(PlatProc h, bool) {
    Proc &p = g_procs[h - 1];
    const fs::path aoc = fs::u8path(proc_root(p)) / "aoc";
    p.polls++;
    if (g_on_poll) g_on_poll(p.polls);
    std::ofstream log(p.log, std::ios::binary | std::ios::app);
    if (p.polls <= 3) {
        if (!g_exit) put(aoc / "0100000000001001.bin.part", "half");
        log << "progress " << p.polls * 25 << " 100\n";
        return -1;
    }
    if (!g_exit) fs::rename(aoc / "0100000000001001.bin.part", aoc / "0100000000001001.bin");
    log << g_last_line << "\n";
    return g_exit;
}

// ---- what the setup's step uses besides
static std::string g_find_exefs, g_find_romfs;
static std::vector<std::string> g_find_packages;
static bool rt_game_files_foreign(const char *, char *, size_t) { return false; }
static void find_game(const std::string &, int, std::string &e, std::string &r, bool &) { e = g_find_exefs, r = g_find_romfs; }
static void find_packages(const std::string &, int, std::vector<std::string> &out, int &) { out.insert(out.end(), g_find_packages.begin(), g_find_packages.end()); }
static bool build_id_ok(const std::string &p) { return fs::exists(fs::u8path(p)); }
static std::string build_id_detail(const std::string &) { return ""; }
static bool rt_remove_game_files(const char *d) { fs::remove_all(fs::u8path(d)); return true; }
static void ensure_dir_for_root(const std::string &d) { fs::create_directories(fs::u8path(d)); }
static unsigned long long romfs_dir_bytes(const char *) { return 1; }
static void setup_progress(unsigned long long) {}
template <class F> static bool romfs_copy_tree(const char *a, const char *b, F) {
    fs::copy(fs::u8path(a), fs::u8path(b), fs::copy_options::recursive);
    return true;
}
'''

IMPORT_TESTS = r'''
static bool has_arg(const Proc &p, const std::string &a, const std::string &next = "") {
    for (size_t i = 0; i < p.args.size(); i++) if (p.args[i] == a && (next.empty() || (i + 1 < p.args.size() && p.args[i + 1] == next))) return true;
    return false;
}
static void reset(int exit = 0, const std::string &line = "done: aoc-only, 1 DLC") {
    g_procs.clear(), g_exit = exit, g_last_line = line, g_on_poll = nullptr, g_fail = 0;
}
static const char kBin[] = "aoc/0100000000001001.bin";
static std::string game(const fs::path &tmp, const char *name, const char *slot) {
    const fs::path d = tmp / name;
    fs::remove_all(d);
    put(d / "exefs/main", slot);
    put(d / "romfs.bin", "the game");
    return d.u8string();
}
static void assert_game_untouched(const std::string &d, const char *slot) {
    assert(get(fs::u8path(d) / "exefs/main") == slot && get(fs::u8path(d) / "romfs.bin") == "the game");
}

static void test_import(const fs::path &tmp) {
    const std::string dl = (tmp / "dl").u8string(), nsp = dl + "/teal.nsp", nup = dl + "/teal.nup";
    put(fs::u8path(nsp), "nsp"), put(fs::u8path(nup), "nup"), put(fs::u8path(dl) / "prod.keys", "header_key = 00");
    std::string err;

    // each game's own title id, its own folder; the game's files as they were; the log says how it went, without paths
    for (const char *slot : {"violet", "scarlet"}) {
        reset();
        err.clear();
        const std::string g = game(tmp, slot, slot);
        assert(dlc_import(g, {nsp}, dl, err) && err.empty() && !g_dlc_need_keys);
        assert(g_procs.size() == 1 && has_arg(g_procs[0], "--aoc-only") && !has_arg(g_procs[0], "--nup"));
        assert(has_arg(g_procs[0], "--game", !std::strcmp(slot, "scarlet") ? "0100A3D008C5C000" : "01008F6008C5E000"));
        assert(proc_root(g_procs[0]) == g && has_arg(g_procs[0], dl + "/prod.keys") && dlc_count(g) == 1);
        assert_game_untouched(g, slot);
        const std::string log = get(fs::u8path(g) / "aoc/.import.txt");
        assert(log.find("prod.keys: found") != std::string::npos && log.find("done: aoc-only") != std::string::npos);
        assert(log.find("progress") == std::string::npos && log.find(dl) == std::string::npos);
        assert(!fs::exists(fs::u8path(g) / "import.log"));
    }

    // .nup: no keys asked for; with a .nsp too, one run each
    reset();
    std::string g = game(tmp, "nup", "violet");
    assert(dlc_import(g, {nup}, (tmp / "nokeys").u8string(), err) && !g_dlc_need_keys && has_arg(g_procs[0], "--nup"));
    reset();
    assert(dlc_import(g, {nup, nsp}, dl, err) && g_procs.size() == 2);

    // no keys: nothing runs, the button knows; the keys picked by the player, and a file that isn't keys
    reset();
    g = game(tmp, "keys", "violet");
    err.clear();
    assert(!dlc_import(g, {nsp}, (tmp / "nokeys").u8string(), err) && g_dlc_need_keys && g_procs.empty() && !err.empty());
    assert(dlc_count(g) == 0);
    assert(!dlc_import(g, {nsp}, dl, err, nsp) && g_dlc_need_keys && g_procs.empty());
    assert(dlc_import(g, {nsp}, (tmp / "nokeys").u8string(), err, dl + "/prod.keys") && !g_dlc_need_keys && dlc_count(g) == 1);

    // files without a DLC: zaimport's reason, a DLC that was there stays
    reset(1, "error: no Pok\xc3\xa9mon Violet DLC packages found in these files");
    put(fs::u8path(g) / kBin, "the one before");
    err.clear();
    assert(!dlc_import(g, {nsp}, dl, err) && err == "no Pok\xc3\xa9mon Violet DLC packages found in these files");
    assert(get(fs::u8path(g) / kBin) == "the one before" && dlc_count(g) == 1);
    assert_game_untouched(g, "violet");

    // cancelled while it writes: zaimport is ended, no half file stays, a DLC that was there does
    reset();
    std::atomic<bool> cancel{false};
    g_on_poll = [&](int n) { if (n == 2) cancel = true; };
    assert(!dlc_import(g, {nsp}, dl, err, "", [&] { return cancel.load(); }));
    assert(g_procs.size() == 1 && g_procs[0].killed && g_procs[0].polls == 2);
    assert(get(fs::u8path(g) / kBin) == "the one before" && !fs::exists(fs::u8path(g) / (std::string(kBin) + ".part")));
    assert(get(fs::u8path(g) / "aoc/.import.txt").find("cancelled") != std::string::npos);
    assert_game_untouched(g, "violet");
    // ... and the second kind of package isn't started
    reset();
    cancel = false;
    g_on_poll = [&](int n) { if (n == 2) cancel = true; };
    assert(!dlc_import(g, {nup, nsp}, dl, err, "", [&] { return cancel.load(); }) && g_procs.size() == 1);
}

// DlcWorkflow with the shell's real hook: progress, the wrong game's folder, cancellation, the bar given back
static void test_shell_hook(const fs::path &tmp) {
    using namespace launcher;
    const std::string dl = (tmp / "dl").u8string(), nsp = dl + "/teal.nsp";
    const std::string violet = game(tmp, "shell_v", "violet");
    JobRunner jobs;
    DlcBackendHooks h;
    h.import_packages = dlc_import_for_shell;
    DlcImportResult last;
    h.on_finished = [&](GameSlot, const DlcImportResult &r) { last = r; };
    DlcWorkflow wf(jobs, h);

    reset();
    float seen = 0;
    g_on_poll = [&](int) { seen = std::max(seen, jobs.snapshot(DlcWorkflow::kJobKey).progress); };
    assert(wf.start_import(GameSlot::Violet, violet, {nsp}, ""));
    jobs.wait(DlcWorkflow::kJobKey);
    assert(last.ok && !wf.is_busy() && !g_dlc_busy && dlc_count(violet) == 1);
    assert(seen > 0.2f && seen < 1.0f);

    // Scarlet's button on a folder that holds Violet, and a game that is gone
    reset();
    assert(wf.start_import(GameSlot::Scarlet, violet, {nsp}, ""));
    jobs.wait(DlcWorkflow::kJobKey);
    assert(!last.ok && !last.needs_keys && last.message == "Set up the game first." && g_procs.empty());
    assert(wf.start_import(GameSlot::Violet, (tmp / "nothing").u8string(), {nsp}, ""));
    jobs.wait(DlcWorkflow::kJobKey);
    assert(!last.ok && g_procs.empty() && !fs::exists(tmp / "nothing"));

    // no keys, then the picked ones
    put(tmp / "bare/teal.nsp", "nsp");
    const std::string bare = (tmp / "bare/teal.nsp").u8string();
    assert(wf.start_import(GameSlot::Violet, violet, {bare}, ""));
    jobs.wait(DlcWorkflow::kJobKey);
    assert(!last.ok && last.needs_keys && wf.snapshot().slots[0].needs_keys);
    assert(wf.start_import(GameSlot::Violet, violet, {bare}, dl + "/prod.keys"));
    jobs.wait(DlcWorkflow::kJobKey);
    assert(last.ok && !last.needs_keys);

    reset();
    g_on_poll = [&](int n) { if (n == 2) wf.request_cancel(); };
    assert(wf.start_import(GameSlot::Violet, violet, {nsp}, ""));
    jobs.wait(DlcWorkflow::kJobKey);
    assert(last.cancelled && !last.ok && g_procs[0].killed && !wf.is_busy() && !g_dlc_busy && !wf.snapshot().slots[0].failed);

    // an exception inside it gives the bar back too
    reset();
    g_on_poll = [&](int) { throw std::runtime_error("no space"); };
    assert(wf.start_import(GameSlot::Violet, violet, {nsp}, ""));
    jobs.wait(DlcWorkflow::kJobKey);
    assert(!last.ok && !wf.is_busy() && !g_dlc_busy && wf.snapshot().slots[0].failed);
}

// The pages before the redesign (LARECOMP_LEGACY_LAUNCHER): what #203 added works as it did
static void test_legacy_start(const fs::path &tmp) {
    const std::string dl = (tmp / "dl").u8string(), nsp = dl + "/teal.nsp";
    auto wait = [] { until([] { pthread_mutex_lock(&g_lock); bool b = g_busy; pthread_mutex_unlock(&g_lock); return !b; }); };
    reset();
    g_dlc_root = game(tmp, "legacy", "scarlet");
    const char *files[] = {nsp.c_str(), nullptr}, *none[] = {nullptr};
    picked_dlc(nullptr, none, 0);     // (the dialog closed without a file)
    picked_dlc(nullptr, nullptr, 0);  // (or failed)
    assert(!g_busy && g_procs.empty());
    picked_dlc(nullptr, files, 0);
    wait();
    assert(dlc_count(g_dlc_root) == 1 && g_dlc_msg == "DLC added." && !g_dlc_failed && !g_dlc_busy);
    const std::string bare = (tmp / "bare/teal.nsp").u8string(), keys = dl + "/prod.keys";
    const char *bare_f[] = {bare.c_str(), nullptr}, *keys_f[] = {keys.c_str(), nullptr};
    picked_dlc(nullptr, bare_f, 0);
    wait();
    assert(g_dlc_need_keys && g_dlc_failed && !g_busy);
    picked_dlc_keys(nullptr, keys_f, 0);
    wait();
    assert(!g_dlc_need_keys && !g_dlc_failed && !g_busy);
    // a setup started while the dialog was open: not both
    const size_t ran = g_procs.size();
    g_busy = true;
    picked_dlc(nullptr, files, 0);
    assert(g_procs.size() == ran && g_busy && !g_dlc_busy);
    g_busy = false;
}

// A setup from extracted folders takes the DLC next to them into the game being set up, whichever is active
static void test_setup_step(const fs::path &tmp) {
    const std::string src = (tmp / "dl").u8string(), target = (tmp / "setup").u8string();
    put(tmp / "dl/exefs/main", "scarlet"), put(tmp / "dl/romfs/a", "data");
    g_find_exefs = src + "/exefs", g_find_romfs = src + "/romfs";
    g_root = (tmp / "active").u8string();

    reset();
    g_find_packages = {src + "/teal.nsp"};
    assert(import_game_files_step(target, src));
    assert(dlc_count(target) == 1 && g_dlc_msg == "DLC added." && !g_dlc_failed && g_dlc_root == target && g_dlc_pick == g_find_packages);
    assert(proc_root(g_procs.at(0)) == target && !fs::exists(tmp / "active"));
    assert(get(tmp / "setup/romfs/a") == "data");

    reset(1, "error: damaged");  // the DLC's failure isn't the setup's
    assert(import_game_files_step(target, src) && g_fail == 0 && g_dlc_failed && g_dlc_msg == "damaged" && dlc_count(target) == 0);

    reset();
    g_find_packages.clear();     // no DLC there: nothing to say, not the last setup's words either
    assert(import_game_files_step(target, src) && g_procs.empty() && g_dlc_msg.empty() && !g_dlc_failed && g_dlc_pick.empty());

    const auto custom = tmp / "other drive";
    g_settings.game_dir_scarlet = custom.u8string();
    assert(!import_game_files_step(custom.u8string(), src));  // offline
    fs::create_directory(custom);
    reset();
    assert(import_game_files_step(custom.u8string(), src));
    assert(get(custom / "romfs/a") == "data");
    put(custom / "keep", "untouched");
    assert(!import_game_files_step(custom.u8string(), src) && get(custom / "keep") == "untouched");
    const auto wrong = tmp / "wrong game";
    fs::create_directory(wrong);
    g_settings.game_dir_violet = wrong.u8string();
    assert(!import_game_files_step(wrong.u8string(), src) && g_fail == FAIL_VERSION);
    const auto nested = tmp / "dl/romfs/nested";
    fs::create_directory(nested);
    g_settings.game_dir_scarlet = nested.u8string();
    assert(!import_game_files_step(nested.u8string(), src) && fs::is_empty(nested));

    reset();                     // cancelled while the DLC is read: the setup stops, the game's files are in
    g_find_packages = {src + "/teal.nsp"};
    std::atomic<bool> cancel{false};
    g_on_poll = [&](int n) { if (n == 2) cancel = true; };
    assert(!import_game_files_step(target, src, [&] { return cancel.load(); }));
    assert(g_procs.at(0).killed && g_dlc_msg.empty() && dlc_count(target) == 0 && get(tmp / "setup/romfs/a") == "data");
}

int main(int, char **argv) {
    const fs::path tmp = fs::u8path(argv[1]);
    fs::create_directories(tmp);
    test_import(tmp);
    test_shell_hook(tmp);
    test_legacy_start(tmp);
    test_setup_step(tmp);
    std::printf("ok: DLC import (launcher.mm)\n");
}
'''


def import_harness():
    s = (ROOT / "runtime/ui/launcher.mm").read_text(encoding="utf-8")

    def cut(a, b):
        i = s.index(a)
        return s[i:s.index(b, i)] + "\n"
    return (IMPORT_HEAD + cut("static bool import_packages(", "\n}\n") + "}\n" +
            cut("static std::string g_dlc_root, g_dlc_msg;", "static void *extract_thread(void *) {") +
            cut("static launcher::DlcImportResult dlc_import_for_shell(", "\n}\n") + "}\n" + IMPORT_TESTS)


UI = ROOT / "runtime/ui"
DLC = ["launcher/domain/dlc_model.cpp", "launcher/app/dlc_workflow.cpp", "launcher/infra/job_runner.cpp"]
SUITES = {
    "controller": (CONTROLLER, DLC + [
        "launcher/app/launcher_controller.cpp", "launcher/app/build_workflow.cpp", "launcher/app/save_workflow.cpp",
        "launcher/app/notifications.cpp", "launcher/domain/cheats_model.cpp", "launcher/domain/diagnostics_model.cpp",
        "launcher/domain/gameplay_profile.cpp", "launcher/domain/saves_model.cpp", "launcher/infra/file_size_cache.cpp",
        "launcher/infra/font_store.cpp", "launcher/domain/party_reader.cpp", "win_zip.cpp"]),
    "import": (None, DLC),
}


def run(suite, cxx, flags, label, td):
    harness, sources = SUITES[suite]
    src = Path(td) / f"{suite}_{label}.cpp"
    src.write_text(harness or import_harness(), encoding="utf-8")
    exe = Path(td) / f"{suite}_{label}{'.exe' if os.name == 'nt' else ''}"
    r = subprocess.run([*cxx, "-std=c++17", "-g", "-Wall", "-Wextra", "-Wno-unused-function", "-Wno-unused-variable", "-pthread", *flags,
                        f"-I{UI}", f"-I{ROOT / 'runtime'}", str(src), *(str(UI / f) for f in sources), "-o", str(exe)],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        return f"FAIL compile {suite} ({label}):\n{r.stdout}\n{r.stderr}"
    r = subprocess.run([str(exe), str(Path(td) / f"scratch_{suite}_{label}")], capture_output=True, text=True, encoding="utf-8",
                       errors="replace", timeout=300)
    if r.returncode or not r.stdout.startswith("ok"):
        return f"FAIL {suite} ({label}), exit {r.returncode}:\n{r.stdout[-2000:]}\n{r.stderr[-6000:]}"
    print(f"PASS {suite} [{label}]: {r.stdout.strip()}", flush=True)
    return None


def main():
    skip_san = os.environ.get("SKIP_SANITIZERS", "0") == "1" or os.name == "nt"
    cxx = ui.find_cxx()
    kinds = [("standard", cxx, ["-O1"])]
    if not skip_san:
        for label, flag in (("asan_ubsan", "-fsanitize=address,undefined"), ("tsan", "-fsanitize=thread")):
            san = ui.find_sanitizer_cxx(cxx, flag)
            if san:
                kinds.append((label, san, ["-O1", flag, "-fno-omit-frame-pointer"]))
            elif os.environ.get("REQUIRE_SANITIZERS", "0") == "1":
                sys.exit(f"FAIL: {label} unavailable")
            else:
                print(f"SKIP {label}: no compiler here has it")
    with tempfile.TemporaryDirectory(prefix="pokev-dlc-") as td, ThreadPoolExecutor(3) as ex:
        bad = [e for e in ex.map(lambda a: run(*a, td), [(s, c, f, l) for l, c, f in kinds for s in SUITES]) if e]
    if bad:
        sys.exit("\n".join(bad))


if __name__ == "__main__":
    main()
