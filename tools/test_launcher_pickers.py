#!/usr/bin/env python3
"""The start screen's file dialogs, from the button to what the frame loop makes of the answer: a closed dialog does nothing.

SDL hands a closed dialog over differently (src/dialog/ of 3.4.16 and 3.4.18): the Linux portal, Windows and macOS as an
empty list {NULL}, zenity (Linux without a portal) as one empty name {""}, an error as NULL.

The code under test is cut from runtime/ui/launcher.mm (the dialogs' hooks, every picked_* callback, the frame loop's
hand-over to the controller) and runs with the real LauncherController and its workflows, twice:
1. "answers": SDL's dialog functions replaced by ones that answer as each platform does. Everywhere.
2. "zenity": the real SDL3 library with a zenity script of ours in PATH. Linux, where the SDL3 the app is built with is
   there (build/linux/<arch>/deps or pkg-config); required on GitHub's Linux job, said to be NOT RUN elsewhere."""
import os
import platform
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import test_launcher_dlc as dlc  # noqa: E402  (COMMON, the controller's sources)
import test_launcher_ui as ui  # noqa: E402  (find_cxx, find_sanitizer_cxx)

HEAD = dlc.COMMON + r'''
#include "launcher/app/launcher_controller.h"
#include "launcher/infra/dialog_paths.h"
#include "pokemon_data.h"
#include <pthread.h>
using Names = std::vector<std::string>;

enum class How { Portal, Zenity, Error };  // (Portal: Windows and macOS too)
static How g_how = How::Portal;
static Names g_choice;                     // what the player picks; none: the dialog is closed
static std::atomic<int> g_opened{0}, g_answered{0};
static fs::path g_answer_file;             // (the zenity script's)

#ifdef REAL_SDL
#include <SDL3/SDL.h>
#else
#define SDLCALL
struct SDL_Window;
struct SDL_DialogFileFilter { const char *name, *pattern; };
typedef void (SDLCALL *SDL_DialogFileCallback)(void *userdata, const char *const *filelist, int filter);
static void fake_dialog(SDL_DialogFileCallback cb, void *ud) {
    std::thread([cb, ud] {  // (SDL calls back on any thread)
        std::vector<const char *> list;
        for (const auto &c : g_choice) list.push_back(c.c_str());
        if (list.empty() && g_how == How::Zenity) list.push_back("");
        list.push_back(nullptr);
        cb(ud, g_how == How::Error ? nullptr : list.data(), -1);
    }).join();
}
static void SDL_ShowOpenFileDialog(SDL_DialogFileCallback cb, void *ud, SDL_Window *, const SDL_DialogFileFilter *, int, const char *, bool) { fake_dialog(cb, ud); }
static void SDL_ShowSaveFileDialog(SDL_DialogFileCallback cb, void *ud, SDL_Window *, const SDL_DialogFileFilter *, int, const char *) { fake_dialog(cb, ud); }
static void SDL_ShowOpenFolderDialog(SDL_DialogFileCallback cb, void *ud, SDL_Window *, const char *, bool) { fake_dialog(cb, ud); }
#endif

// The callback the launcher gave SDL, and then a note that it returned (a closed dialog has nothing else to wait for)
struct Relay { SDL_DialogFileCallback cb; void *ud; };
static void SDLCALL relay(void *p, const char *const *files, int filter) {
    Relay *r = static_cast<Relay *>(p);
    r->cb(r->ud, files, filter);
    delete r;
    g_answered++;
}
#define SDL_ShowOpenFileDialog(cb, ud, ...) (g_opened++, (SDL_ShowOpenFileDialog)(relay, new Relay{cb, ud}, __VA_ARGS__))
#define SDL_ShowSaveFileDialog(cb, ud, ...) (g_opened++, (SDL_ShowSaveFileDialog)(relay, new Relay{cb, ud}, __VA_ARGS__))
#define SDL_ShowOpenFolderDialog(cb, ud, ...) (g_opened++, (SDL_ShowOpenFolderDialog)(relay, new Relay{cb, ud}, __VA_ARGS__))

// ---- what launcher.mm's cut parts use of the rest of it
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static std::string g_src, g_picked_dir, g_save_pick, g_export_pick;
static Names g_font_picks, g_dlc_pick, g_mods_installed;
static std::vector<std::pair<Names, std::string>> g_dlc_started;
static void dlc_start(const Names &pkgs, const std::string &keys) { if (!pkgs.empty()) g_dlc_started.push_back({pkgs, keys}); }
static void mod_install(const std::string &path) { g_mods_installed.push_back(path); }
struct CardSink { void check_gifts(const Names &, bool = false) {} };  // (the Pokemon page's workflow, for the frame's hand-over)
static CardSink g_card_sink, *pokemon_workflow = &g_card_sink;
'''

TESTS = r'''
using namespace launcher;

static void sdl_answers(How how, const Names &choice) {
    g_how = how, g_choice = choice;
#ifdef REAL_SDL
    std::ofstream f(g_answer_file, std::ios::binary);
    f << (how == How::Error ? 5 : choice.empty() ? 1 : 0) << "\n";
    for (const auto &c : choice) f << c << "\n";
#endif
}
static void answered() { until([] { return g_answered == g_opened; }); }

struct Rig {
    fs::path dir;
    std::atomic<int> imports{0};
    std::atomic<int> dlc_count{0};
    std::string destination;
    int font_imports = 0;
    Names packages, fonts;
    std::string keys;
    GameSlot slot = GameSlot::Violet;
    std::unique_ptr<LauncherController> c;

    int tip_seen = 0;

    explicit Rig(const fs::path &d, bool tip = false) : dir(d) {
        for (const char *s : {"violet", "scarlet"}) put(dir / "save" / s / "save_0/main", std::string("old ") + s);
        LauncherBackendHooks h;
        h.probe_installation = [this](GameSlot s) {
            GameInstallation i;
            i.slot = s, i.readiness = GameReadiness::Ready, i.install_dir = slot_key(s);
            i.dlc_count = s == slot ? dlc_count.load() : 0;
            return i;
        };
        h.probe_fonts = [] { return FontStatus{}; };
        h.import_fonts = [this](const Names &p) { font_imports++, fonts = p; return FontImportResult{}; };
        h.save_hooks.resolve_save_root = [this](GameSlot s) { return (dir / "save" / slot_key(s)).u8string(); };
        production_hooks(h);
        h.set_custom_game_folder = [this](GameSlot s, const std::string &path, std::string &) {
            assert(s == GameSlot::Scarlet);
            destination = path;
            return true;
        };
        h.dlc_hooks.import_packages = [this](GameSlot, const std::string &, const Names &p, const std::string &k, const JobContext &) {
            packages = p, keys = k, imports++;
            DlcImportResult r;
            r.ok = !k.empty(), r.needs_keys = k.empty();
            if (r.needs_keys) r.message = "prod.keys not found";
            else dlc_count = 1;
            return r;
        };
        h.import_firmware = [this](const std::string &p, const std::string &k, const JobContext &) {
            packages = {p}, keys = k, imports++;
            DlcImportResult r;
            r.ok = !k.empty(), r.needs_keys = k.empty();
            if (r.needs_keys) r.message = "prod.keys not found";
            return r;
        };
        h.firmware_tip_due = [this, tip] { return tip && !tip_seen; };
        h.firmware_tip_seen = [this] { tip_seen++; };
        c = std::make_unique<LauncherController>(h);
        c->initialize("v0", dir.u8string(), "Vulkan", GameSlot::Violet, 0, false);
        frame();
    }
    void frame() { production_frame(*c); c->tick(); }
    void settle() {  // the dialog's answer, the job it may have started, and what the next frames make of both
        answered();
        frame();
        for (const char *k : {DlcWorkflow::kJobKey, SaveWorkflow::kJobKey, "firmware_import"}) c->jobs().wait(k);
        frame();
        frame();
    }
    size_t files() const {
        size_t n = 0;
        for (auto &e : fs::recursive_directory_iterator(dir)) n += e.path().filename() != "answer";
        return n;
    }
    void assert_untouched(size_t files_before, size_t toasts_before) {
        assert(!c->is_exclusive_action_blocked() && !c->is_globally_busy() && !c->save_workflow().is_busy() && !c->dlc_workflow().is_busy());
        assert(!c->state().save_op_busy && !c->state().maintenance_busy && !c->state().dlc.busy && c->can_play(GameSlot::Violet));
        assert(c->notifications().snapshot().size() == toasts_before);
        assert(files() == files_before);
        for (const char *s : {"violet", "scarlet"}) assert(get(dir / "save" / s / "save_0/main") == std::string("old ") + s);
    }
};

// Closed, twice over (the second time shows that the button opens the dialog again), then with a file: as before
static void test_dlc(const fs::path &tmp, How closed, GameSlot slot) {
    Rig r(tmp);
    r.slot = slot;
    const std::string pkg = (tmp / "teal mask.nsp").u8string(), pkg2 = (tmp / "indigo.nsp").u8string(), keys = (tmp / "prod.keys").u8string();
    const size_t files = r.files();
    const auto &st = [&]() -> const DlcSlotState & { return r.c->state().dlc.slots[slot_index(slot)]; };
    for (int i = 0; i < 2; i++) {
        const int before = g_opened;
        sdl_answers(closed, {});
        assert(r.c->request_add_dlc(slot) && g_opened == before + 1);
        r.settle();
        assert(r.imports == 0 && !st().failed && !st().needs_keys && st().packages.empty() && r.c->state().games[slot_index(slot)].dlc_count == 0);
        r.assert_untouched(files, 0);
    }
    sdl_answers(closed == How::Error ? How::Portal : closed, {pkg, pkg2});
    assert(r.c->request_add_dlc(slot));
    r.settle();
    assert(r.imports == 1 && r.packages == (Names{pkg, pkg2}) && r.keys.empty() && st().needs_keys);
    // prod.keys: closed, still asked for, for the same packages
    const size_t toasts = r.c->notifications().snapshot().size();
    for (int i = 0; i < 2; i++) {
        const int before = g_opened;
        sdl_answers(closed, {});
        assert(r.c->request_add_dlc(slot) && g_opened == before + 1);
        r.settle();
        assert(r.imports == 1 && st().needs_keys && st().packages == (Names{pkg, pkg2}));
        r.assert_untouched(files, toasts);
    }
    sdl_answers(closed == How::Error ? How::Portal : closed, {keys});
    assert(r.c->request_add_dlc(slot));
    r.settle();
    assert(r.imports == 2 && r.packages == (Names{pkg, pkg2}) && r.keys == keys && !st().failed);
    assert(r.c->state().games[slot_index(slot)].dlc_count == 1);
}

static void test_saves(const fs::path &tmp, How closed, GameSlot slot) {
    Rig r(tmp);
    const How open = closed == How::Error ? How::Portal : closed;
    const fs::path from = tmp / "from switch", zip = tmp / "my save.zip", current = tmp / "save" / slot_key(slot) / "save_0/main";
    put(from / "main", "new");
    const size_t files = r.files();
    for (int i = 0; i < 2; i++) {
        sdl_answers(closed, {});
        int before = g_opened;
        r.c->request_choose_save_import(slot);
        assert(g_opened == before + 1);
        r.settle();
        r.assert_untouched(files, 0);
        r.c->request_choose_save_export(slot);
        assert(g_opened == before + 2);
        r.settle();
        r.assert_untouched(files, 0);
    }
    sdl_answers(open, {zip.u8string()});
    r.c->request_choose_save_export(slot);
    r.settle();
    assert(fs::file_size(zip) > 0 && r.c->save_workflow().last_result().ok);
    sdl_answers(open, {from.u8string()});
    r.c->request_choose_save_import(slot);
    r.settle();
    assert(get(current) == "new" && r.c->save_workflow().last_result().ok);
    assert(!r.c->is_exclusive_action_blocked());
}

static void test_fonts_and_folder(const fs::path &tmp, How closed) {
    Rig r(tmp);
    const How open = closed == How::Error ? How::Portal : closed;
    const size_t files = r.files();
    r.c->set_setup_source_dir("/games/dump");
    for (int i = 0; i < 2; i++) {
        sdl_answers(closed, {});
        r.c->request_choose_fonts();
        r.settle();
        r.c->request_choose_folder();
        r.settle();
        r.c->request_choose_game_folder(GameSlot::Scarlet);
        r.settle();
        assert(r.destination.empty());
        assert(r.font_imports == 0 && r.c->state().setup_source_dir == "/games/dump");  // (the folder chosen before stays)
        r.assert_untouched(files, 0);
    }
    sdl_answers(open, {"/f/a.ttf", "/f/b.bfttf"});
    r.c->request_choose_fonts();
    r.settle();
    assert(r.font_imports == 1 && r.fonts == (Names{"/f/a.ttf", "/f/b.bfttf"}));
    sdl_answers(open, {"/games/other"});
    r.c->request_choose_folder();
    r.settle();
    sdl_answers(open, {"/ssd/destination"});
    r.c->request_choose_game_folder(GameSlot::Scarlet);
    r.settle();
    assert(r.destination == "/ssd/destination");
    assert(r.c->state().setup_source_dir == "/games/other");
}

// The firmware: closed, then a .zip, then the prod.keys it asks for
static void test_firmware(const fs::path &tmp, How closed) {
    Rig r(tmp);
    const How open = closed == How::Error ? How::Portal : closed;
    const std::string zip = (tmp / "firmware.zip").u8string(), keys = (tmp / "prod.keys").u8string();
    const size_t files = r.files();
    sdl_answers(closed, {});
    assert(r.c->request_add_firmware());
    r.settle();
    assert(r.imports == 0);
    r.assert_untouched(files, 0);
    sdl_answers(open, {zip});
    assert(r.c->request_add_firmware());
    r.settle();
    assert(r.imports == 1 && r.packages == Names{zip} && r.keys.empty() && r.c->state().firmware.needs_keys);
    sdl_answers(open, {keys});
    assert(r.c->request_add_firmware());
    r.settle();
    assert(r.imports == 2 && r.packages == Names{zip} && r.keys == keys);
    assert(!r.c->state().firmware.needs_keys && !r.c->state().firmware.failed && !r.c->state().firmware.busy);
}

// The one-time offer: due, shown once, and its button opens the firmware's dialog
static void test_firmware_tip(const fs::path &tmp) {
    for (bool accept : {false, true}) {
        Rig r(tmp / (accept ? "yes" : "no"), true);
        r.frame();
        assert(r.c->state().confirm_modal.kind == PendingConfirmKind::FirmwareTip);
        const int before = g_opened;
        sdl_answers(How::Portal, {});
        accept ? r.c->confirm_pending_modal() : r.c->cancel_pending_modal();
        r.settle();
        assert(r.tip_seen == 1 && g_opened == before + accept);
        assert(r.c->state().confirm_modal.kind == PendingConfirmKind::None);
    }
}

// A closed dialog leaves the callbacks' inboxes as they were: what was picked before, and not taken yet, stays
static void test_inboxes(How closed) {
    auto ask = [](SDL_DialogFileCallback cb) { SDL_ShowOpenFileDialog(cb, NULL, NULL, NULL, 0, NULL, true); answered(); };
    std::string *const one[] = {&g_src, &g_shell_game_folder_pick, &g_picked_dir, &g_save_pick, &g_export_pick, &g_shell_save_import_pick, &g_shell_save_export_pick, &g_shell_dlc_keys_pick, &g_shell_firmware_pick, &g_shell_firmware_keys_pick};
    Names *const many[] = {&g_font_picks, &g_shell_font_picks, &g_shell_dlc_pick};
    GameSlot *const slots[] = {&g_shell_game_folder_slot, &g_shell_save_import_slot, &g_shell_save_export_slot, &g_shell_dlc_slot, &g_shell_dlc_keys_slot};
    for (auto *p : one) *p = "/before";
    for (auto *p : many) *p = {"/before"};
    for (auto *p : slots) *p = GameSlot::Scarlet;
    g_shell_card_picks = {"/before"};
    sdl_answers(closed, {});
    for (auto cb : {picked_cards_shell, picked, picked_save, picked_export, picked_fonts, picked_save_shell, picked_export_shell, picked_fonts_shell,
                    picked_game_folder_shell, picked_dlc_shell, picked_dlc_keys_shell, picked_firmware_shell}) ask(cb);
    for (auto *p : one) assert(*p == "/before");
    for (auto *p : many) assert(*p == Names{"/before"});
    for (auto *p : slots) assert(*p == GameSlot::Scarlet);
    for (auto *p : one) p->clear();
    for (auto *p : many) p->clear();
    assert(g_shell_card_picks == Names{"/before"});
    sdl_answers(closed == How::Error ? How::Portal : closed, {"/c/a.wc9", "/c/b.wc9"});
    ask(picked_cards_shell);
    assert(g_shell_card_picks == (Names{"/before", "/c/a.wc9", "/c/b.wc9"}));
    g_shell_card_picks.clear();
}

// The callbacks of the pages before the redesign (LARECOMP_LEGACY_LAUNCHER=1) and of the mods page
static void test_other_callbacks(How closed) {
    const How open = closed == How::Error ? How::Portal : closed;
    const SDL_DialogFileCallback cbs[] = {picked, picked_save, picked_export, picked_fonts, picked_mod, picked_dlc, picked_dlc_keys};
    auto ask = [](SDL_DialogFileCallback cb) { SDL_ShowOpenFileDialog(cb, NULL, NULL, NULL, 0, NULL, true); answered(); };
    g_src = "/games/dump", g_picked_dir.clear(), g_save_pick.clear(), g_export_pick.clear(), g_font_picks.clear();
    g_mods_installed.clear(), g_dlc_started.clear(), g_dlc_pick = {"/d/teal.nsp"};
    sdl_answers(closed, {});
    for (auto cb : cbs) ask(cb);
    assert(g_src == "/games/dump" && g_picked_dir.empty() && g_save_pick.empty() && g_export_pick.empty());
    assert(g_font_picks.empty() && g_mods_installed.empty() && g_dlc_started.empty());
    sdl_answers(open, {"/x/y"});
    for (auto cb : cbs) ask(cb);
    assert(g_src == "/x/y" && g_picked_dir == "/x/y" && g_save_pick == "/x/y" && g_export_pick == "/x/y");
    assert(g_font_picks == Names{"/x/y"} && g_mods_installed == Names{"/x/y"});
    assert(g_dlc_started.size() == 2 && g_dlc_started[0] == std::make_pair(Names{"/x/y"}, std::string()));
    assert(g_dlc_started[1] == std::make_pair(Names{"/d/teal.nsp"}, std::string("/x/y")));
    g_picked_dir.clear();
}

static void test_names() {
    const char *none[] = {nullptr}, *empty[] = {"", nullptr}, *mixed[] = {"", "/a b", "", "/c", nullptr};
    assert(dialog_paths(nullptr).empty() && dialog_paths(none).empty() && dialog_paths(empty).empty());
    assert(dialog_paths(mixed) == (Names{"/a b", "/c"}));
}

int main(int, char **argv) {
    const fs::path tmp = fs::u8path(argv[1]);
    fs::create_directories(tmp);
#ifdef REAL_SDL
    g_answer_file = fs::u8path(argv[2]);
    assert(SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "zenity"));
    const std::pair<const char *, How> all[] = {{"zenity", How::Zenity}, {"error", How::Error}};
#else
    const std::pair<const char *, How> all[] = {{"portal", How::Portal}, {"zenity", How::Zenity}, {"error", How::Error}};
#endif
    test_names();
    for (auto [name, how] : all) {
        for (GameSlot s : {GameSlot::Violet, GameSlot::Scarlet}) {
            test_dlc(tmp / name / "dlc" / slot_key(s), how, s);
            test_saves(tmp / name / "saves" / slot_key(s), how, s);
        }
        test_fonts_and_folder(tmp / name / "fonts", how);
        test_firmware(tmp / name / "firmware", how);
        test_firmware_tip(tmp / name / "tip");
        test_inboxes(how);
        test_other_callbacks(how);
    }
#ifdef REAL_SDL
    SDL_Quit();
    std::printf("ok: real SDL %d dialogs through zenity\n", g_answered.load());
#else
    std::printf("ok: %d dialogs answered as the portal, Windows, macOS and zenity do\n", g_answered.load());
#endif
}
'''

ZENITY = """#!/bin/sh
# answer: the exit code, then the picked names
[ "$1" = --version ] && { echo 4.0.0; exit 0; }
{ read -r code; cat; } < "$(dirname "$0")/answer"
exit "$code"
"""


def harness():
    s = (ROOT / "runtime/ui/launcher.mm").read_text(encoding="utf-8")

    def cut(a, b):
        i = s.index(a)
        return s[i:s.index(b, i)] + "\n"
    old = ["picked_dlc", "picked_dlc_keys", "picked", "picked_save", "picked_fonts", "picked_mod", "picked_export"]
    new = cut("// One-shot picker inboxes", "// DlcWorkflow's import (worker thread)")
    # (a dialog added later belongs in here)
    known = {*old, "picked_game_folder_shell", "picked_save_shell", "picked_export_shell", "picked_fonts_shell", "picked_dlc_shell", "picked_dlc_keys_shell",
             "picked_firmware_shell",
             "picked_cards_shell"}
    found = {ln.split("(")[0].split()[-1] for ln in s.splitlines() if ln.startswith("static void SDLCALL ")}
    if found != known:
        sys.exit(f"FAIL: dialog callbacks not covered here: {sorted(found ^ known)}")
    return (HEAD + "".join(cut(f"static void SDLCALL {n}(", "\n}\n") + "}\n" for n in old) + new +
            "static void production_hooks(launcher::LauncherBackendHooks &ctrl_hooks) {\n    SDL_Window *win = NULL;\n" +
            cut("ctrl_hooks.open_folder_picker = ", "ctrl_hooks.set_custom_game_folder = ") +
            cut("ctrl_hooks.open_save_import_picker = ", "ctrl_hooks.dlc_hooks.find_ryujinx_packages = ") +
            cut("ctrl_hooks.dlc_hooks.open_package_picker = ", "ctrl_hooks.persist_active_game = ") + "}\n" +
            "static void production_frame(launcher::LauncherController &controller) {\n    const bool use_legacy_shell = false;\n"
            "    pthread_mutex_lock(&g_lock);\n" + cut("std::string fresh_pick;", "std::string cur_job = g_job;") +
            "    pthread_mutex_unlock(&g_lock);\n" +
            cut("if (!use_legacy_shell && !fresh_pick.empty()) {", "if (!use_legacy_shell && fresh_setup_dlc.set) {") + "}\n" + TESTS)


def find_sdl():
    """(compiler flags, library folder) of the SDL3 the app is built with, or None"""
    dirs = [os.environ.get("POKEV_SDL3_DIR"), str(ROOT / f"build/linux/{platform.machine()}/deps")]
    for d in filter(None, dirs):
        if (Path(d) / "lib/libSDL3.so").exists() and (Path(d) / "include/SDL3/SDL.h").exists():
            return [f"-I{d}/include", f"-L{d}/lib", f"-Wl,-rpath,{d}/lib", "-lSDL3"]
    try:
        r = subprocess.run(["pkg-config", "--cflags", "--libs", "sdl3"], capture_output=True, text=True)
    except OSError:
        return None
    return r.stdout.split() if r.returncode == 0 else None


def run(suite, cxx, flags, label, sdl, td):
    src, exe = Path(td) / f"{suite}_{label}.cpp", Path(td) / f"{suite}_{label}{'.exe' if os.name == 'nt' else ''}"
    src.write_text(harness(), encoding="utf-8")
    cmd = [*cxx, "-std=c++17", "-g", "-Wall", "-Wextra", "-Wno-unused-function", "-Wno-unused-variable", "-pthread", *flags,
           f"-I{dlc.UI}", f"-I{ROOT / 'runtime'}", str(src), *(str(dlc.UI / f) for f in dlc.SUITES["controller"][1]), "-o", str(exe)]
    env, args = dict(os.environ), [str(Path(td) / f"scratch_{suite}_{label}")]
    if suite == "zenity":
        cmd += ["-DREAL_SDL", *sdl]
        bin_dir = Path(td) / f"bin_{label}"
        bin_dir.mkdir()
        (bin_dir / "zenity").write_text(ZENITY, encoding="utf-8")
        (bin_dir / "zenity").chmod(0o755)
        env["PATH"] = f"{bin_dir}{os.pathsep}{env.get('PATH', '')}"
        args.append(str(bin_dir / "answer"))
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        return f"FAIL compile {suite} ({label}):\n{r.stdout}\n{r.stderr}"
    r = subprocess.run([str(exe), *args], capture_output=True, text=True, encoding="utf-8", errors="replace", timeout=300, env=env)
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
    suites = ["answers"]
    sdl = find_sdl() if sys.platform.startswith("linux") else None
    if sdl:
        suites.append("zenity")
    elif sys.platform.startswith("linux") and os.environ.get("GITHUB_ACTIONS") == "true":
        sys.exit("FAIL: the app's SDL3 isn't there (build/linux/<arch>/deps): the real zenity dialog can't be tested")
    else:
        print("NOT RUN zenity: the real SDL3 with a zenity script (Linux, with the SDL3 the app is built with)")
    with tempfile.TemporaryDirectory(prefix="pokev-pickers-") as td, ThreadPoolExecutor(3) as ex:
        bad = [e for e in ex.map(lambda a: run(*a, td), [(s, c, f, l, sdl) for l, c, f in kinds for s in suites]) if e]
    if bad:
        sys.exit("\n".join(bad))


if __name__ == "__main__":
    main()
