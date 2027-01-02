// Start screen, shown before the game boots (user 2026-10-08, styled after Dusklight's launcher): PLAY (with
// ‹ Vanilla / seed › picker), SETTINGS, QUIT, game-files status at the lower left. Nothing of the game ships with
// LAS Recomp: on first launch the user picks the folder with their own game files (v1.0.0), we check the main
// module's build id, copy the files and build the game's data image; PLAY stays disabled until that worked. The background is a frame of the game's own title movie (from the user's files) once extracted.
//
// Skipped with --play, LARECOMP_NO_LAUNCHER=1, or any scripted test run (LARECOMP_INPUT): tests boot straight in.
// The in-game menu's "Title screen" comes back here without leaving the process (runtime/main.c reboots the game).
#ifdef RT_METAL
#import <AppKit/AppKit.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#endif
#include <SDL3/SDL.h>
#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <string>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <atomic>

#include "imgui.h"
#include "../sv_plugin.h"
#include "../log_private.h"
#include "imgui_internal.h"  // (SetKeyOwner)
#include "option_rows.h"
#include "osk.h"
#include "pad_nav.h"
#include "online_presence.h"
#include "battle_poll.h"
#include "updater.h"
#include "../services/net_common.h"
#ifdef RT_METAL
#include "imgui_impl_metal.h"
#else
#include "imgui_impl_vulkan.h"
#endif
#include "imgui_impl_sdl3.h"

#include "cjk_font.h"
#include "design/tokens.h"
#include "launcher/app/launcher_controller.h"
#include "launcher/domain/cheats_model.h"
#include "launcher/domain/dlc_model.h"
#include "launcher/domain/enhancements.h"
#include "launcher/domain/mods_model.h"
#include "launcher/domain/party_reader.h"
#include "launcher/app/cheat_workflow.h"
#include "launcher/app/plugin_prep.h"
#include "launcher/app/pokemon_workflow.h"
#include "launcher/infra/dialog_paths.h"
#include "launcher/infra/install_location.h"
#include "launcher/infra/file_size_cache.h"
#include "launcher/infra/font_store.h"
#include "launcher/infra/mod_archive.h"
#include "launcher/infra/render_host.h"
#include "launcher/infra/save_edit.h"
#include "launcher/infra/texture_store.h"
#include "launcher/infra/updater_adapter.h"
#include "launcher/infra/utf8_path.h"
#include "launcher/infra/zaimport_client.h"
#include "launcher/views/app_shell.h"
extern "C" {
#include "platform.h"
#include "paths.h"
#include "path_overlap.h"
#include "game_identity.h"
#include "save_lock.h"
#include "build_cache.h"
#include "gamebuild.h"
#include "gamelib.h"
#include "romfs_build.h"
#include "settings.h"
#include "../hle/sv_battle_tower.h"
#include "../hle/sv_hisui_forms.h"
#include "../hle/sv_spawn_random.h"
#include "../hle/sv_spawn_settings.h"
#include "../hle/sv_shiny_sparkle.h"
#include "../hle/sv_spawn_distance.h"
#include "../hle/sv_opposite_legendary.h"
#include "input_bind.h"
#include "xbox_attack_layout.h"
#include "../nvn/hd_read.h"  // (hd_pack_check: the pack's texture hash)
#include "../nvn/tex_hash.h"
bool controls_ui_took_back(void);  // ui/controls_ui.mm: B went back a step on Configure inputs
void input_mouse_release(SDL_Window *w);   // runtime/hle/input.c
void ui_window_init(void);
SDL_Window *ui_window(void);
#ifdef RT_METAL
void *ui_metal_layer(void);
void *ui_metal_device(void);
#else
// runtime/nvn/vulkan: window frames and ImGui plumbing
bool vk_frame_begin(const float clear[4]);
void vk_frame_end(const char *shot_path);
void *vk_frame_cmd(void);
bool vk_imgui_backend_init(void);
void vk_imgui_backend_shutdown(void);
void vk_imgui_fonts_refresh(void);
uint64_t vk_imgui_texture_rgba(const void *rgba, int w, int h);
#endif
}

// The version of a main module's build id: NULL = not Pokémon Violet 4.0.0 (runtime/game_identity.h). Link's
// Awakening, Z-A and Legends: Arceus builds used to pass here too, so another recomp's extracted/ in the data folder
// counted as set up ("Compile now" on Arceus's files, issue #1): they are refused now, by name.
static const char *build_version(const uint8_t id[8]) { return game_identity_supported(id); }
// Set up from the player's .xci / .nsp and keys by the bundled tools/zaimport (romfs.bin + aoc/, no romfs/ copy), or
// from an extracted exefs + romfs (a romfs/ folder): every supported build is a packaged one (no region_common/)
static bool build_is_za(const uint8_t id[8]) { return build_version(id) != NULL; }
// The release tag this build is (also names the release files; Makefile / tools/bundle_macos.sh / make_dmg.sh read
// it): PokeV-Recomp's v<major>.<minor>.<patch> (didslima/PokeV-Recomp releases).
#define LARECOMP_VERSION "v0.36.0"
extern "C" const char *rt_version(void) { return LARECOMP_VERSION; }  // (runtime/main.c: the log's first line)
extern "C" const char *larecomp_version(void) { return LARECOMP_VERSION; }  // (the shader caches' tag)

// ------------------------------------------------------------------ language
// The start screen speaks English, Portuguese, Spanish or Simplified Chinese: settings ui_lang (the PT | EN | ES | 中文 switch in its
// top bar), auto = the system's language when it is one of them, else English. TR("English", "Português") picks the line,
// the Chinese and Spanish ones from the table in runtime/ui_text.c. Logs stay English.
// The F1 menu follows the same setting (UI_TR, runtime/settings.h).
static bool g_pt;
#define TR(en, pt) UI_TR(en, pt)
static void lang_update(void) { g_pt = settings_ui_language() == UI_LANG_PT; }  // (runtime/settings.c: the F1 menu speaks it too)

// ------------------------------------------------------------------ update check
// The start screen asks GitHub for the project's releases once per launch (a background curl, which macOS and
// Windows 10+ ship) and offers the best one if it outranks this build: any v<x.y.z> above every beta, betas by
// number; other tags are ignored. Offline / no curl / anything unexpected: nothing is shown.
// (PokeV-Recomp's own releases: until v0.0.15 this asked the releases of the project it was forked from, so the start screen offered another project's
// versions as updates)
#define RELEASE_PAGE "https://github.com/didslima/PokeV-Recomp/releases/tag/"

// "Beta 2" / "1.0.0" (with_word: "Version 1.0.0")
static std::string tag_label(const std::string &t, bool with_word) {
    int n;
    char end;
    if (sscanf(t.c_str(), "beta_%d%c", &n, &end) == 1) return "Beta " + std::to_string(n);
    std::string v = t.size() > 1 && t[0] == 'v' ? t.substr(1) : t;
    return with_word ? "Version " + v : v;
}

static std::string g_update_tag;  // a newer release's tag (g_update_lock)
static std::string g_update_url;  // its Windows zip (browser_download_url: the download counts on GitHub as a click)
static long long g_update_size;
static pthread_mutex_t g_update_lock = PTHREAD_MUTEX_INITIALIZER;
#define UPDATE_ASSET "PokeV-Recomp-windows-x64.zip"

// ------------------------------------------------------------------ updater (Windows, #75)
// "Update now" on the start screen: the release's zip from GitHub (its own download link - counted there like a click,
// no server of ours), unpacked by Windows' tar into <program folder>/_update, and its files moved over the program's.
// A file in use (this exe, its DLLs) can be renamed but not overwritten: the old one becomes <name>.old (deleted at
// the next start). The player's larecomp.ini is never replaced; the data folder (extracted game and its compiled code,
// saves, caches, mods) is elsewhere or not in the zip, untouched - only a release that changes the game code's id
// compiles it again. Then the program starts again. Any failure: a message, the files as they were, the download page.
enum { UPD_IDLE, UPD_DOWNLOAD, UPD_UNPACK, UPD_INSTALL, UPD_DONE, UPD_FAILED };
static std::atomic<int> g_upd_state{UPD_IDLE};
static std::string g_upd_error;  // (g_update_lock)
static std::string g_upd_zip;    // the download's path (progress: its size)
static bool g_update_go;         // "Update now" clicked (the start screen's thread)
static std::string g_updated_tag;  // this run follows an update to it ("Updated to version ..." on the bar; g_update_lock)

namespace fs = std::filesystem;
#ifdef _WIN32
static fs::path u8p(const std::string &s) { return fs::u8path(s); }

static void upd_fail(const char *what) {
    log_err("[update] failed: %s\n", what);
    pthread_mutex_lock(&g_update_lock);
    g_upd_error = what;
    pthread_mutex_unlock(&g_update_lock);
    g_upd_state = UPD_FAILED;
}

static void *upd_thread(void *) {
    pthread_mutex_lock(&g_update_lock);
    std::string url = g_update_url, tag = g_update_tag;
    pthread_mutex_unlock(&g_update_lock);
    std::string dir = rt_exe_dir(), work = dir + "\\_update", zip = work + "\\" UPDATE_ASSET;
    std::error_code ec;
    fs::remove_all(u8p(work), ec);
    fs::create_directories(u8p(work), ec);
    if (ec) return upd_fail("can't create the _update folder next to the program"), (void *)NULL;
    const char *sr = getenv("SystemRoot");
    std::string sys = std::string(sr ? sr : "C:\\Windows") + "\\System32\\";
    log_err("[update] %s: %s -> %s\n", tag.c_str(), url.c_str(), zip.c_str());
    if (url.compare(0, 5, "file:") == 0) {
        fs::copy_file(u8p(url.substr(5)), u8p(zip), fs::copy_options::overwrite_existing, ec);
        if (ec) return upd_fail("can't copy the test zip"), (void *)NULL;
    } else {
        g_upd_zip = zip;
        std::string curl = sys + "curl.exe";
        const char *av[] = {curl.c_str(), "-fsSL", "--retry", "2", "--max-time", "1800", "-A", "PokeV-Recomp/" LARECOMP_VERSION,
                            "-o", zip.c_str(), url.c_str(), NULL};
        PlatProc p = plat_spawn(av, NULL, false);
        if (!p || plat_proc_wait(p, true) != 0) return upd_fail("the download didn't finish"), (void *)NULL;
    }
    g_upd_state = UPD_UNPACK;
    {
        std::string tar = sys + "tar.exe";
        const char *av[] = {tar.c_str(), "-xf", zip.c_str(), "-C", work.c_str(), NULL};
        PlatProc p = plat_spawn(av, NULL, false);
        if (!p || plat_proc_wait(p, true) != 0) return upd_fail("the zip couldn't be unpacked"), (void *)NULL;
    }
    fs::path src = u8p(work) / u8p("PokeV-Recomp");  // (tools/za/dist.sh's folder; releases before it: "ZA Recomp")
    if (!fs::exists(src)) src = u8p(work) / u8p("ZA Recomp");
    if (!fs::exists(src / "PokeV-Recomp.exe") && !fs::exists(src / "lasrecomp.exe")) return upd_fail("the zip isn't a PokeV-Recomp release"), (void *)NULL;
    g_upd_state = UPD_INSTALL;
    // every file first: a half-moved update would mix two versions - moves only once the list is complete
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(src, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) files.push_back(fs::relative(it->path(), src, ec));
    if (ec || files.empty()) return upd_fail("the unpacked files can't be listed"), (void *)NULL;
    int moved = 0, kept = 0;
    for (const fs::path &rel : files) {
        fs::path to = u8p(dir) / rel, from = src / rel;
        if (rel == u8p("larecomp.ini") && fs::exists(to)) { kept++; continue; }  // (the player's settings)
        fs::create_directories(to.parent_path(), ec);
        if (fs::exists(to)) {
            fs::path old = to;
            old += ".old";
            fs::remove(old, ec);
            if (fs::exists(old)) {  // (an .old still in use: another name)
                old = to;
                old += "." + std::to_string((long long)time(NULL)) + ".old";
            }
            fs::rename(to, old, ec);
            if (ec) { log_err("[update] %s: %s\n", to.u8string().c_str(), ec.message().c_str()); return upd_fail("a program file couldn't be replaced (in use?)"), (void *)NULL; }
        }
        fs::rename(from, to, ec);
        if (ec) { log_err("[update] %s: %s\n", to.u8string().c_str(), ec.message().c_str()); return upd_fail("a new file couldn't be put in place"), (void *)NULL; }
        moved++;
    }
    fs::remove_all(u8p(work), ec);
    log_err("[update] %s installed: %d files (%d of the player's kept)\n", tag.c_str(), moved, kept);
    if (FILE *f = fopen((dir + "\\_updated.txt").c_str(), "wb")) { fputs(tag.c_str(), f); fclose(f); }  // (the next run says so)
    g_upd_state = UPD_DONE;
    return NULL;
}

// At start: the files an update renamed (<name>.old, <name>.<time>.old), no longer in use, and a left _update folder
static void *upd_cleanup(void *) {
    std::error_code ec;
    fs::path dir = u8p(rt_exe_dir());
    fs::remove_all(dir / "_update", ec);
    std::string note = (dir / "_updated.txt").u8string();
    if (FILE *f = fopen(note.c_str(), "rb")) {
        char tag[64] = {0};
        if (fgets(tag, sizeof tag, f)) {
            pthread_mutex_lock(&g_update_lock);
            g_updated_tag = tag;
            pthread_mutex_unlock(&g_update_lock);
            log_err("[update] this run follows the update to %s\n", tag);
        }
        fclose(f);
        remove(note.c_str());
    }
    int n = 0;
    for (auto it = fs::recursive_directory_iterator(dir, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (it->is_directory(ec)) {
            std::string name = it->path().filename().u8string();
            if (name == "extracted" || name == "games" || name == "save" || name == "cache" || name == "mods" || name == "textures" || name == "logs")
                it.disable_recursion_pending();
            continue;
        }
        if (it->path().extension() == ".old" && fs::remove(it->path(), ec)) n++;
    }
    if (n) log_err("[update] %d replaced files deleted\n", n);
    return NULL;
}
#endif

// ------------------------------------------------------------------ game files
static std::string g_root;  // extracted game: <root>/exefs, <root>/romfs

static void ensure_dir_for_root(const std::string &r) {
    if (r.rfind("games/", 0) == 0 || r.rfind("games\\", 0) == 0) mkdir("games", 0755);
    mkdir(r.c_str(), 0755);
}

static std::string resolve_slot_dir(const char *slot) {
    char buf[1024];
    const char *custom = (slot && !strcmp(slot, "scarlet")) ? g_settings.game_dir_scarlet : g_settings.game_dir_violet;
    return game_identity_resolve_dir_custom(slot, custom, buf, sizeof buf);
}

static const char *active_slot_name(void) {
    const GameIdentity *gid = game_identity_for_dir(g_root.c_str());
    if (gid && gid->slot) return gid->slot;
    if (g_root.rfind("games/scarlet", 0) == 0 || g_root.rfind("games\\scarlet", 0) == 0) return "scarlet";
    if (g_root.rfind("games/violet", 0) == 0 || g_root.rfind("games\\violet", 0) == 0) return "violet";
    return game_identity_active_slot(g_settings.active_game, NULL);
}

static bool file_exists(const std::string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0;
}

// The main module's build id (false: no such file)
static bool read_build_id(const std::string &main_path, uint8_t id[8]) {
    FILE *f = fopen(main_path.c_str(), "rb");
    if (!f) return false;
    memset(id, 0, 8);
    fseek(f, 0x40, SEEK_SET);
    size_t n = fread(id, 1, 8, f);
    fclose(f);
    return n == 8;
}

// The copied game files alone ("" = there), without the game code built from them
static std::string check_copied_files(const std::string &root) {
    uint8_t id[8];
    if (!read_build_id(root + "/exefs/main", id)) return "No game files";
    if (!build_version(id)) return "Wrong game version";
    // (the game data: romfs.bin - the game's packages, read by zaimport - or the copied romfs/ folder, which
    // runtime/services/fs.c serves itself)
    if (!file_exists(root + "/romfs.bin") && !file_exists(root + (build_is_za(id) ? "/romfs" : "/romfs/region_common")))
        return "Game data missing";
    return "";
}

// "Nintendo Switch · v2.0.0" under the status line: the set-up files' version
static std::string game_version(const std::string &root) {
    uint8_t id[8];
    const char *v = read_build_id(root + "/exefs/main", id) ? build_version(id) : NULL;
    return v ? v : "?";
}

// "" = ready to play, else what is wrong
static std::string check_game_files(const std::string &root) {
    std::string why = check_copied_files(root);
    if (why.empty() && !gamelib_present(root.c_str())) return "Game code not built yet";
    return why;
}

// ------------------------------------------------------------------ setup (background thread)
// The player brings their own game files: a folder holding exefs/ and romfs/ (or the game's .xci / .nsp packages,
// read by zaimport into exefs/ and romfs.bin). They're copied into the data root (APFS clones / hard links where the
// file system allows); the game reads romfs/ in place (runtime/services/fs.c).
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static std::string g_src;           // the picked folder (legacy shell)
static std::string g_picked_dir;    // one-shot folder picker inbox consumed by AppShell's LauncherController
static std::atomic<bool> g_controller_refresh_needed{false};
static std::string g_job;           // current setup step / result for the status line
static std::string g_job_hint;      // a failure: what to do about it (shown under it)
static bool g_busy, g_job_failed;
static bool g_confirm_delete;       // game-files page: "Delete the game files?" shown

static void set_job(const std::string &s, bool failed = false, const std::string &hint = "") {
    pthread_mutex_lock(&g_lock);
    g_job = s;
    g_job_failed = failed;
    g_job_hint = hint;
    pthread_mutex_unlock(&g_lock);
}

// Setup failures: a short headline and what to do next (also LARECOMP_LAUNCHER_SHOT=<f>:fail<1-8>, screenshots). The
// job line keeps the English (the log, tests); the start screen shows fail_head / fail_hint in its language.
enum { FAIL_NOT_FOUND = 1, FAIL_UNUSABLE, FAIL_COPY, FAIL_VERSION, FAIL_MISSING, FAIL_BUILD, FAIL_KEYS, FAIL_IMPORT };
static int g_fail;                 // the last failure's kind (0: none)
static std::string g_fail_detail;  // (from zaimport or the check: technical, as it came)
static const char *fail_head(int k, bool shown) {  // (shown: in the screen's language)
    static const char *const en[] = {"", "No game files found in that folder", "Those files can't be used",
                                     "Setup didn't finish", "Wrong version of the game", "Game files incomplete",
                                     "The game code didn't build", "prod.keys not found",
                                     "The game couldn't be read from your files"};
    static const char *const ptb[] = {"", "Nenhum arquivo do jogo nessa pasta", "Esses arquivos não servem",
                                      "A preparação não terminou", "Versão errada do jogo", "Arquivos do jogo incompletos",
                                      "O código do jogo não compilou", "prod.keys não encontrado",
                                      "Não deu para ler o jogo dos seus arquivos"};
    return k >= 1 && k <= 8 ? (shown ? TR(en[k], ptb[k]) : en[k]) : "";
}
static const char *fail_hint(int k, bool shown) {
    static const char *const en[] = {
        "",
        "Choose the folder with your Pok\xc3\xa9mon Violet as a .nup (no keys needed), extracted (exefs and romfs "
        "folders), or as your dump (.xci / .nsp) with your prod.keys.",
        "Pok\xc3\xa9mon Violet's base game isn't among those files. Choose the folder with your own dump.",
        "Make sure there's about 12 GB free and try again.",
        "PokeV-Recomp runs version 4.0.0 of the game (base game + update v786432).",
        "Some files are missing. Choose the folder again; if it happens again, dump the game again.",
        "Make sure there's about 4 GB free and check lasrecomp.log next to the program for details. If it keeps happening, report it on GitHub.",
        "Put the prod.keys (and title.keys) dumped from your own Switch in the folder with the game files. Any file "
        "name works (prod.keys.txt, keys.txt...): it is recognized by what is inside it.",
        "The full reason is in lasrecomp.log next to the program."};
    static const char *const ptb[] = {
        "",
        "Escolha a pasta com o seu Pokémon Violet em .nup (sem precisar de keys), extraído (pastas exefs e romfs), ou "
        "com o seu dump (.xci / .nsp) e o seu prod.keys.",
        "O jogo base de Pokémon Violet não está entre esses arquivos. Escolha a pasta com o seu próprio dump.",
        "Veja se há uns 12 GB livres e tente de novo.",
        "O PokeV-Recomp roda a versão 4.0.0 do jogo (jogo base + atualização v786432).",
        "Faltam arquivos. Escolha a pasta de novo; se acontecer outra vez, faça o dump do jogo de novo.",
        "Veja se há uns 4 GB livres e confira o lasrecomp.log ao lado do programa para detalhes. Se continuar, avise no GitHub.",
        "Coloque o prod.keys (e o title.keys) do seu próprio Switch na pasta dos arquivos do jogo. Qualquer nome serve "
        "(prod.keys.txt, keys.txt...): ele é reconhecido pelo conteúdo.",
        "O motivo completo está no lasrecomp.log, ao lado do programa."};
    return k >= 1 && k <= 8 ? (shown ? TR(en[k], ptb[k]) : en[k]) : "";
}
static void set_failure(int k, const std::string &detail = "") {
    if (k < 1 || k > 8) return;
    pthread_mutex_lock(&g_lock);
    g_fail = k;
    g_fail_detail = detail;
    g_job = fail_head(k, false);
    g_job_failed = true;
    g_job_hint = detail.empty() ? fail_hint(k, false) : detail + "\n" + fail_hint(k, false);
    pthread_mutex_unlock(&g_lock);
}

static bool is_dir(const std::string &p) {
    struct stat st;
    return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// exefs: the folder with main and main.npdm; romfs: the folder with region_common (Link's Awakening's data root) or
// arc/data.trpfs (the game's: its packs). Found in the picked folder or a few levels below it (some folder layouts
// nest them).
static void find_game(const std::string &dir, int depth, std::string &exefs, std::string &romfs, bool &unusable) {
    if (depth > 4 || (!exefs.empty() && !romfs.empty())) return;
    if (exefs.empty() && file_exists(dir + "/main") && file_exists(dir + "/main.npdm")) exefs = dir;
    if (romfs.empty() && (is_dir(dir + "/region_common") || file_exists(dir + "/arc/data.trpfs"))) romfs = dir;
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::string> sub;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name;
        if (n[0] == '.') continue;
        std::string ext = n.size() > 4 ? n.substr(n.size() - 4) : "";
        for (auto &ch : ext) ch = (char)tolower((unsigned char)ch);
        if (ext == ".xci" || ext == ".nsp" || ext == ".nca" || ext == ".nsz" || ext == ".xcz" || ext == ".nup")
            unusable = true;
        if (n != "region_common" && n != "arc" && is_dir(dir + "/" + n)) sub.push_back(dir + "/" + n);
    }
    closedir(d);
    std::sort(sub.begin(), sub.end());
    for (auto &s : sub) find_game(s, depth + 1, exefs, romfs, unusable);
}

static bool build_id_ok(const std::string &main_path) {
    uint8_t id[8];
    return read_build_id(main_path, id) && build_version(id);
}

// A refused main module, for the failure panel: which game / version it is ("" when it can't be read)
static std::string build_id_detail(const std::string &main_path) {
    uint8_t id[8];
    if (!read_build_id(main_path, id)) return "";
    char what[128];
    game_identity_describe(id, what, sizeof what);
    log_err("[launcher] %s: %s, not Pok\xc3\xa9mon Violet 4.0.0 - refused\n", main_path.c_str(), what);
    return std::string(TR("These files are ", "Esses arquivos são de ")) + what + ".";
}

// ------------------------------------------------------------------ the player's packages -> game files
// A .nup package (github.com/a55uka/nup): the player's own dump unencrypted - base game, update and DLC in one file -
// so zaimport --nup reads it without prod.keys or title.keys (tools/zaimport/NupPackage.cs)
static bool is_nup(const std::string &p) {
    std::string ext = p.size() > 4 ? p.substr(p.size() - 4) : "";
    for (auto &ch : ext) ch = (char)tolower((unsigned char)ch);
    return ext == ".nup";
}
static std::vector<std::string> only_nups(const std::vector<std::string> &pkgs, bool nup = true) {
    std::vector<std::string> out;
    for (auto &p : pkgs) if (is_nup(p) == nup) out.push_back(p);
    return out;
}

// Game packages (.xci / .nsp / .nup) in the picked folder or a few levels below it
// (compressed: .nsz / .xcz seen - NSZ's compressed packages, not readable here)
static void find_packages(const std::string &dir, int depth, std::vector<std::string> &out, int &compressed) {
    if (depth > 3) return;
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::string> sub;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name;
        if (n[0] == '.') continue;
        std::string ext = n.size() > 4 ? n.substr(n.size() - 4) : "";
        for (auto &ch : ext) ch = (char)tolower((unsigned char)ch);
        if (is_dir(dir + "/" + n)) sub.push_back(dir + "/" + n);
        else if (ext == ".xci" || ext == ".nsp" || ext == ".nup") out.push_back(dir + "/" + n);
        else if (ext == ".nsz" || ext == ".xcz") compressed++;
    }
    closedir(d);
    std::sort(sub.begin(), sub.end());
    for (auto &s : sub) find_packages(s, depth + 1, out, compressed);
}

// The player's keys files, told apart by what is in them, whatever they are named (prod.keys, prod.keys.txt - Windows'
// hidden extensions -, "prod (1).keys", keys.txt...): a file named *.keys / *.key / *.txt (under 1 MB) is
// KEYS_PROD with a header_key line, KEYS_TITLE when its lines are "<rights id> = <title key>" (32 hex digits each).
enum { KEYS_NONE, KEYS_PROD, KEYS_TITLE };
static bool keys_file_name(std::string n) {
    for (auto &ch : n) ch = (char)tolower((unsigned char)ch);
    auto ends = [&](const char *x) { size_t k = strlen(x); return n.size() > k && !n.compare(n.size() - k, k, x); };
    return ends(".keys") || ends(".key") || ends(".txt");
}
static bool hex32(const std::string &s) {
    if (s.size() != 32) return false;
    for (char c : s)
        if (!isxdigit((unsigned char)c)) return false;
    return true;
}
static int keys_kind(const std::string &path) {
    struct stat st;
    if (stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode) || st.st_size <= 0 || st.st_size > (1 << 20)) return KEYS_NONE;
    FILE *f = fopen(path.c_str(), "rb");
    if (!f) return KEYS_NONE;
    std::string s((size_t)st.st_size, 0);
    s.resize(fread(&s[0], 1, s.size(), f));
    fclose(f);
    for (auto &ch : s) ch = (char)tolower((unsigned char)ch);
    if (s.find("header_key") != std::string::npos) return KEYS_PROD;
    int title = 0;
    size_t at = 0;
    while (at < s.size()) {
        size_t end = s.find('\n', at);
        if (end == std::string::npos) end = s.size();
        std::string line;
        for (size_t i = at; i < end; i++)
            if (!isspace((unsigned char)s[i])) line += s[i];
        size_t eq = line.find('=');
        if (eq != std::string::npos && hex32(line.substr(0, eq)) && hex32(line.substr(eq + 1))) title++;
        at = end + 1;
    }
    return title ? KEYS_TITLE : KEYS_NONE;
}

// A keys file of that kind in dir (prod.keys / title.keys first), "" if none. bad: a keys-named file that is neither
// (for the error: the player sees which file was looked at).
static std::string keys_in_dir(const std::string &dir, int kind, std::string *bad) {
    std::string named = dir + (kind == KEYS_PROD ? "/prod.keys" : "/title.keys");
    if (keys_kind(named) == kind) return named;
    DIR *d = opendir(dir.c_str());
    if (!d) return "";
    std::vector<std::string> names;
    while (struct dirent *e = readdir(d))
        if (e->d_name[0] != '.' && keys_file_name(e->d_name)) names.push_back(e->d_name);
    closedir(d);
    std::sort(names.begin(), names.end());
    for (auto &n : names) {
        int k = keys_kind(dir + "/" + n);
        if (k == kind) return dir + "/" + n;
        if (k == KEYS_NONE && bad && bad->empty()) *bad = n;
    }
    return "";
}

// The player's prod.keys: in the picked folder (or a few levels below it), next to the app (keys/), or where emulators
// keep them
static std::string find_keys(const std::string &src, std::string *bad) {
    std::vector<std::string> stack = {src, src + "/keys"};
    for (int depth = 0; depth < 3; depth++) {
        std::vector<std::string> next;
        for (auto &dir : stack) {
            std::string k = keys_in_dir(dir, KEYS_PROD, bad);
            if (!k.empty()) return k;
            DIR *d = opendir(dir.c_str());
            if (!d) continue;
            while (struct dirent *e = readdir(d)) {
                std::string n = e->d_name;
                if (n[0] != '.' && is_dir(dir + "/" + n)) next.push_back(dir + "/" + n);
            }
            closedir(d);
        }
        std::sort(next.begin(), next.end());
        stack.swap(next);
    }
    std::vector<std::string> dirs = {src + "/..", "keys", "."};
    if (const char *a = getenv("APPDATA")) {
        dirs.push_back(std::string(a) + "/Ryujinx/system");
        dirs.push_back(std::string(a) + "/yuzu/keys");
    }
#ifndef _WIN32
    if (const char *h = getenv("HOME")) dirs.push_back(std::string(h) + "/.config/Ryujinx/system");
#endif
    if (const char *h = getenv("USERPROFILE")) dirs.push_back(std::string(h) + "/.switch");
    if (const char *h = getenv("HOME")) dirs.push_back(std::string(h) + "/.switch");
    for (auto &d : dirs) {
        std::string k = keys_in_dir(d, KEYS_PROD, NULL);
        if (!k.empty()) return k;
    }
    return "";
}

// title.keys (only needed for packages without their tickets): next to prod.keys or in the picked folder
static std::string find_title_keys(const std::string &src, const std::string &prod) {
    std::string dir = prod.substr(0, prod.find_last_of("/\\"));
    std::string k = keys_in_dir(dir, KEYS_TITLE, NULL);
    return k.empty() ? keys_in_dir(src, KEYS_TITLE, NULL) : k;
}

static std::atomic<unsigned long long> g_done, g_total;  // (progress: below)
static std::atomic<bool> g_import_mode{false};           // packages: the bar is the import, then the build

// zaimport (tools/zaimport, shipped as zaimport/zaimport.exe) writes <root>/exefs, romfs.bin, aoc/; its progress
// lines ("progress <done> <total>") go to the bar, its last line is the reason when it fails. Only .nup packages:
// --nup, and no keys (they're never read for those)
static bool import_packages(const std::vector<std::string> &pkgs, const std::string &keys, const std::string &title_keys,
                            std::string &err, bool aoc_only = false, const std::string &root = g_root,
                            const std::function<bool()> &is_cancelled = nullptr) {
    bool nup = !pkgs.empty() && only_nups(pkgs).size() == pkgs.size();
    char tool[1100];
    if (!rt_resource("zaimport/zaimport" PLAT_EXE_SUFFIX, "build/zaimport/zaimport" PLAT_EXE_SUFFIX,
                     tool, sizeof tool)) {
        err = "the game file importer is missing from this copy of PokeV-Recomp";
        return false;
    }
    std::string log = root + "/import.log";
    std::vector<const char *> argv = {tool};
    if (nup) argv.push_back("--nup");
    if (aoc_only) argv.push_back("--aoc-only");
    // (DLC for a game already there: that game's only - Scarlet's in Violet's aoc/ would never be found by it)
    const GameIdentity *gid = aoc_only ? game_identity_for_dir(root.c_str()) : NULL;
    if (gid && gid->slot) {
        argv.push_back("--game");
        argv.push_back(!strcmp(gid->slot, "scarlet") ? "0100A3D008C5C000" : "01008F6008C5E000");
    }
    if (!nup && !title_keys.empty()) argv.push_back("--title-keys"), argv.push_back(title_keys.c_str());
    if (!nup) argv.push_back(keys.c_str());
    argv.push_back(root.c_str());
    for (auto &p : pkgs) argv.push_back(p.c_str());
    argv.push_back(NULL);
    PlatProc p = plat_spawn(argv.data(), log.c_str(), false);
    if (!p) { err = "the game file importer didn't start"; return false; }
    int r;
    char last[512] = "";
    for (;;) {
        if (is_cancelled && is_cancelled()) {
            plat_proc_kill(p);
            remove(log.c_str());
            err = "cancelled";
            return false;
        }
        r = plat_proc_wait(p, false);
        FILE *f = fopen(log.c_str(), "rb");
        if (f) {  // the newest progress line
            char buf[4096];
            fseek(f, 0, SEEK_END);
            long size = ftell(f);
            fseek(f, size > (long)sizeof buf - 1 ? size - (long)sizeof buf + 1 : 0, SEEK_SET);
            size_t k = fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
            buf[k] = 0;
            while (k && (buf[k - 1] == '\n' || buf[k - 1] == '\r')) buf[--k] = 0;
            char *nl = strrchr(buf, '\n');
            snprintf(last, sizeof last, "%s", nl ? nl + 1 : buf);
            unsigned long long d, t;
            const char *pl = NULL;
            for (const char *q = strstr(buf, "progress "); q; q = strstr(q + 1, "progress ")) pl = q;
            if (pl && sscanf(pl, "progress %llu %llu", &d, &t) == 2) g_total = t, g_done = d;
        }
        if (r >= 0) break;
        SDL_Delay(100);
    }
    log_err("[launcher] zaimport: exit %d, %s\n", r, last);
    if (aoc_only) {  // (what it read and how it ended stays in aoc/.import.txt: the game's log repeats it, services/misc.c)
        FILE *in = fopen(log.c_str(), "rb"), *out = fopen((root + "/aoc/.import.txt").c_str(), "ab");
        char line[512];
        while (in && fgets(line, sizeof line, in)) {
            if (!strncmp(line, "progress ", 9)) continue;
            line[strcspn(line, "\r\n")] = 0;
            log_err("[launcher] zaimport: %s\n", line);
            if (out) fprintf(out, "%s\n", line);
        }
        if (in) fclose(in);
        if (out) fclose(out);
    }
    if (r != 0) {
        err = !strncmp(last, "error: ", 7) ? last + 7 : last;
        return false;
    }
    remove(log.c_str());
    return true;
}

// The game's button icons redrawn for the keyboard and the controllers (textures/prompts/<style>/, the one
// runtime/hle/pl.c picks at boot) from the player's own game files by zaprompts (tools/za/prompt_textures.py frozen,
// with ooz: GPLv3, a program of its own - third_party/ooz/README.ZARecomp.md). Each icon names the key or button bound
// to its input, so they are made for one set of bindings: textures/prompts/.made holds the stamp they were made for
// (PROMPTS_VERSION + a hash of the bindings), and they are made again when it differs - at the setup (waited for: the
// first boot has them), at a boot (runtime/main.c: a set-up copy skips this screen) and right after a rebind in the
// Controls tab (both in the background: from the next start). zaprompts --install draws them into textures/prompts.new
// and swaps that in whole itself (a game never sees half a set). Up to 3 tries per stamp (textures/prompts.tried):
// failing leaves the game's own icons. Log: textures/prompts.log.
#define PROMPTS_VERSION "5-xbox1"  // (5: Scarlet / Violet's own icons, named by the hash the runtime looks up)
static std::atomic<bool> g_prompts_busy{false};
static PlatProc g_prompts_proc;  // (the one left running: a newer rebind ends it and starts over)
static std::string prompts_stamp(const std::string &target_root = g_root) {
    uint64_t h = 0xcbf29ce484222325ull;
    auto mix = [&](const void *p, size_t n) {
        for (size_t i = 0; i < n; i++) h = (h ^ ((const uint8_t *)p)[i]) * 0x100000001b3ull;
    };
    mix(g_bind_pad, sizeof g_bind_pad);
    mix(g_bind_key, sizeof g_bind_key);
    // An imported/replaced game must regenerate its private resources too, even
    // when bindings did not change. Runtime still verifies the actual source bytes.
    for (const char *name : {"/romfs.bin", "/exefs/main"}) {
        struct stat sb;
        uint64_t identity[2] = {0, 0};
        if (!stat((target_root + name).c_str(), &sb)) identity[0] = sb.st_size, identity[1] = sb.st_mtime;
        mix(identity, sizeof identity);
    }
    uint8_t build_id[32] = {0};  // NSO build ID: updates with preserved size/mtime must not reuse old assets
    if (FILE *f = fopen((target_root + "/exefs/main").c_str(), "rb")) {
        if (!fseek(f, 0x40, SEEK_SET)) fread(build_id, 1, sizeof build_id, f);
        fclose(f);
    }
    mix(build_id, sizeof build_id);
    char s[48];
    snprintf(s, sizeof s, "%s-%016llx", PROMPTS_VERSION, (unsigned long long)h);
    return s;
}
// a marker file holding this stamp, and (textures/prompts.tried: "<stamp> <tries>") its count
static bool prompts_marked(const char *path, int *tries = NULL, const std::string &target_root = g_root) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    char v[48] = "";
    int n = 0;
    bool ok = fscanf(f, "%47s %d", v, &n) >= (tries ? 2 : 1) && prompts_stamp(target_root) == v;
    fclose(f);
    if (tries) *tries = ok ? n : 0;
    return ok;
}
// A negative preparation is remembered only for this game/helper stamp. An
// unsupported layout must not make every launch redraw all controller icons.
static bool xbox_layout_wanted(void) {
    int ready = 0;
    if (!prompts_marked(XBOX_ATTACK_STATUS, &ready)) return true;
    if (!ready) return false;
    if (ready != 1) return true;
    uint8_t bytes[XBOX_ATTACK_METADATA_SIZE];
    XboxAttackResource xr;
    FILE *f = fopen(XBOX_ATTACK_METADATA, "rb");
    if (!f) return true;
    bool ok = fread(bytes, 1, sizeof bytes, f) == sizeof bytes && fgetc(f) == EOF && !ferror(f) &&
              xbox_attack_resource(bytes, sizeof bytes, &xr);
    fclose(f);
    struct stat sb;
    return !ok || stat(XBOX_ATTACK_HOST, &sb) || (uint64_t)sb.st_size != xr.arc_size;
}
// (3 tries: a game closed before zaprompts is done may end it with the process)
static bool prompts_wanted(const std::string &target_root = g_root) {
    char tool[1100];
    int tries = 0;
    prompts_marked("textures/prompts.tried", &tries, target_root);
    return rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool) &&
           file_exists(target_root + "/romfs.bin") && !prompts_marked("textures/prompts/.made", NULL, target_root) && tries < 3;
}
// wait: until made (the setup), else started and left running (a boot, a rebind)
static bool make_prompts(bool wait, const std::string &target_root = g_root) {
    char tool[1100];
    if (g_prompts_busy.exchange(true)) return false;
    if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        g_prompts_busy = false;
        return false;
    }
    if (g_prompts_proc && plat_proc_wait(g_prompts_proc, false) < 0) plat_proc_kill(g_prompts_proc);  // (made for old bindings)
    g_prompts_proc = 0;
    mkdir("textures", 0755);
    std::string stamp = prompts_stamp(target_root);
    int tries = 0;
    prompts_marked("textures/prompts.tried", &tries, target_root);
    if (FILE *f = fopen("textures/prompts.tried", "wb")) fprintf(f, "%s %d", stamp.c_str(), tries + 1), fclose(f);
    std::string romfs = target_root + "/romfs.bin";
    const char *ini = getenv("LARECOMP_SETTINGS");  // (as runtime/settings.c: the bindings the icons name)
    if (!ini || !*ini) ini = "larecomp.ini";
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--settings", ini, "--mods", "mods", "--out", "textures/prompts",
                          "--install", stamp.c_str(), NULL};
    PlatProc p = plat_spawn(argv, "textures/prompts.log", false);
    if (!wait || !p) {
        log_err("[launcher] button icons: %s\n", p ? "being made (zaprompts, textures/prompts.log)" : "zaprompts didn't start");
        g_prompts_proc = p;
        g_prompts_busy = false;
        return p != 0;
    }
    int r = plat_proc_wait(p, true);
    log_err("[launcher] button icons: %s (zaprompts exit %d; textures/prompts.log)\n", r == 0 ? "made" : "not made", r);
    g_prompts_busy = false;
    return r == 0;
}
// ---- HD textures (Files > HD textures): zahd (tools/za/hd_pack.py auto, frozen by tools/zahd.spec) scales the game's
// colour textures 2x on the graphics card (Real-ESRGAN, ncnn Vulkan) from the player's own romfs.bin into
// textures/hd/<hash>.dds, which runtime/nvn/vulkan/textures.c draws in the game's textures' place (F1 > Textures: HD).
// The whole game takes hours (Violet: ~18,000 distinct textures, ~12 h on an RTX 4060, ~30 GB), so it goes batch by
// batch, can be stopped at any point and goes on from there; it is stopped when a game starts (it would take the GPU
// from it) and resumed when this screen opens again while textures/hd.wanted says it was asked for and isn't done.
// textures/hd.progress: "<done> <total> <bytes still to write>" (zahd's), log textures/hd.log. textures/hd.status: how
// zahd's last run ended, "<code> <text>" (tools/za/hd_pack.py: 0 every texture made and checked, 3 some not made, 4
// Real-ESRGAN / texconv made nothing, 5 disk space, 6 a pack of another texture hash, 1 any other error): the pack is
// only shown ready on a 0. An error isn't resumed by itself (it would fail again): Continue, once its cause is fixed.
static PlatProc g_hd_proc;
static std::atomic<int> g_hd_exit{-2};  // (the last run's exit code this session; -2: none)
static bool hd_tool(char *tool, size_t n) {
    return rt_resource("zahd/zahd" PLAT_EXE_SUFFIX, "build/helper/zahd/zahd" PLAT_EXE_SUFFIX, tool, n);
}
static bool hd_progress(long *done, long *total, double *left_bytes = NULL) {
    FILE *f = fopen("textures/hd.progress", "rb");
    if (!f) return false;
    double left = -1;
    bool ok = fscanf(f, "%ld %ld %lf", done, total, &left) >= 2 && *total > 0;
    fclose(f);
    if (left_bytes) *left_bytes = left;
    return ok;
}
// zahd's last run: its exit code (-1: no textures/hd.status - none yet, or a pack made before it) and text
static int hd_status(char *text, size_t n) {
    FILE *f = fopen("textures/hd.status", "rb");
    if (n) text[0] = 0;
    if (!f) return -1;
    int code = -1;
    if (fscanf(f, "%d ", &code) == 1 && n && fgets(text, (int)n, f)) text[strcspn(text, "\r\n")] = 0;
    fclose(f);
    return code;
}
static bool hd_running(void) {
    if (!g_hd_proc) return false;
    int r = plat_proc_wait(g_hd_proc, false);
    if (r < 0) return true;
    g_hd_proc = 0, g_hd_exit = r;
    remove("textures/hd.wanted");  // (done; or an error: not resumed by itself, see above)
    log_err("[launcher] HD textures: zahd exit %d (textures/hd.log)\n", r);
    return false;
}
static void hd_start(void) {
    char tool[1100];
    if (g_hd_proc || !hd_tool(tool, sizeof tool) || !file_exists(g_root + "/romfs.bin")) return;
    mkdir("textures", 0755);
    if (FILE *f = fopen("textures/hd.wanted", "wb")) fclose(f);
    // (the last run's outcome goes: a run that ends before zahd writes its own - zahd missing a library, killed -
    // would leave an earlier "0 done", read with a full textures/hd.progress as this run's Ready; zahd removes it too)
    remove("textures/hd.status");
    std::string romfs = g_root + "/romfs.bin";
    const char *argv[] = {tool, "auto", "--romfs", romfs.c_str(), "--mods", "mods", "--work", "textures/hd-work",
                          "--out", "textures/hd", "--progress", "textures/hd.progress", NULL};
    g_hd_proc = plat_spawn(argv, "textures/hd.log", true);
    g_hd_exit = -2;
    log_err("[launcher] HD textures: %s\n", g_hd_proc ? "being made (zahd, textures/hd.log)" : "zahd didn't start");
    if (g_hd_proc && !g_settings.tex_hd) g_settings.tex_hd = true, settings_save();  // (what they're made for)
}
// a pack zahd made before one of its fixes (tools/za/hd_pack.py FIXES, one line each in pack.txt): "alpha straight"
// (resize: the colour under alpha 0 went black - white eyes on Mudbray, Bonsly, Petilil...), "bc1 alpha" (bc1_alpha:
// BC1's 1-bit alpha read as opaque black - black boxes on the DLC title cards). Not ready: Continue makes again the
// textures a missing one got wrong (the rest stays)
static const char *const HD_PACK_FIXES[] = {"alpha straight", "bc1 alpha"};
static bool hd_alpha_old(void) {
    FILE *f = fopen("textures/hd/pack.txt", "rb");
    if (!f) return is_dir("textures/hd");
    char line[200];
    unsigned have = 0;
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        for (unsigned i = 0; i < sizeof HD_PACK_FIXES / sizeof *HD_PACK_FIXES; i++)
            if (!strcmp(line, HD_PACK_FIXES[i])) have |= 1u << i;
    }
    fclose(f);
    return have != (1u << (sizeof HD_PACK_FIXES / sizeof *HD_PACK_FIXES)) - 1;
}
// forget: not resumed at the next start either
static void hd_stop(bool forget) {
    if (g_hd_proc) plat_proc_kill(g_hd_proc);
    g_hd_proc = 0;
    if (forget) remove("textures/hd.wanted");
}

// The Xbox battle layout (only with its option on): zaprompts takes the one battle archive out of the game into
// mods/_XboxAttackLayout before the game mounts the RomFS. Only that archive, not the icons: a second or two.
static void xbox_layout_before_play(void) {
    if (!g_settings.xbox_attack_layout || !xbox_layout_wanted()) return;
    char tool[1100];
    if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool) ||
        !file_exists(g_root + "/romfs.bin"))
        return;
    mkdir("textures", 0755);
    std::string stamp = prompts_stamp(), romfs = g_root + "/romfs.bin";
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--mods", "mods", "--install", stamp.c_str(),
                          "--xbox-attack-layout-only", NULL};
    PlatProc p = plat_spawn(argv, "textures/xbox-layout.log", false);
    int r = p ? plat_proc_wait(p, true) : -1;
    log_err("[launcher] Xbox battle layout: %s (zaprompts exit %d; textures/xbox-layout.log)\n",
            r == 0 ? "prepared" : "not prepared", r);
}
// runtime/main.c, a set-up copy booting straight into the game: the icons made in the background if they never were,
// or were made for other bindings
extern "C" void launcher_prompts_kick(const char *root) {
    g_root = root;
    settings_load();  // (the bindings: the boot loads them later, runtime/main.c boot)
    xbox_layout_before_play();
    if (prompts_wanted()) make_prompts(false);
}
// runtime/ui/controls_ui.mm, a binding changed (larecomp.ini saved): the icons made again for it, from the next start
extern "C" void launcher_prompts_refresh(void) {
    if (!g_root.empty() && prompts_wanted()) make_prompts(false);
}

// progress (the overlay's bar): the romfs copy, then the image build - each about the size of romfs/ (g_done, g_total)
// The bar: copying and the data image are the first tenth, building the game code (runtime/gamebuild.c) the rest
static unsigned long long g_phase_base;
static std::atomic<float> g_build_frac{-1};  // -1: not building
static std::atomic<bool> g_cancel_build{false};  // (the Play page's Cancel while compiling)
static thread_local const std::function<bool()> *t_build_cancel_fn = nullptr;
static bool build_cancelled(void) {
    if (g_cancel_build.load(std::memory_order_acquire)) return true;
    return t_build_cancel_fn && *t_build_cancel_fn && (*t_build_cancel_fn)();
}
static std::atomic<bool> g_copy_skipped{false};  // (only the game code to build: the bar is all of that)
static bool g_prep_stdout_progress = false;
static double g_prep_base = 0.0;
static void setup_progress(uint64_t done, uint64_t) { g_done = g_phase_base + done; }
static void build_progress(double f, const char *step) {
    g_build_frac = (float)f;
    static const char *last;
    if (step != last) last = step, set_job(step);
    if (g_prep_stdout_progress) {
        static const char *last_prep_step = NULL;
        static double last_prep_f = -1.0;
        double overall = g_prep_base + (0.93 - g_prep_base) * (f < 0 ? 0 : f > 1 ? 1 : f);
        if (step != last_prep_step || overall - last_prep_f >= 0.02 || f >= 1.0) {
            last_prep_step = step;
            last_prep_f = overall;
            printf("progress %.2f %s\n", overall, step && *step ? step : "Building game code...");
            fflush(stdout);
        }
    }
}
static std::atomic<bool> g_dlc_busy{false};  // (g_busy is the DLC being added, not a setup: the bar is all of that)
static float extract_progress(void) {
    unsigned long long t = g_total, d = g_done;
    if (g_dlc_busy) return t ? fminf(0.99f, (float)((double)d / (double)t)) : 0;
    float pre = g_import_mode ? 0.25f : 0.1f;  // (the game: reading the packages is a quarter of it)
    float b = g_build_frac, f = b >= 0 ? (g_copy_skipped ? b : pre + (1 - pre) * b) : t ? pre * (float)((double)d / (double)t) : 0;
    return f < 0 ? 0 : f > 0.99f ? 0.99f : f;
}

static launcher::SetupFailure map_legacy_fail_code(int fc, const std::string &detail) {
    switch (fc) {
        case FAIL_NOT_FOUND: return launcher::SetupFailure::NotFound;
        case FAIL_UNUSABLE:
            return (detail.find(".nsz") != std::string::npos || detail.find(".xcz") != std::string::npos)
                       ? launcher::SetupFailure::Compressed
                       : launcher::SetupFailure::ImportFailed;
        case FAIL_COPY:      return launcher::SetupFailure::ImportFailed;
        case FAIL_VERSION:
            return (detail.find("another app") != std::string::npos ||
                    detail.find("de outro programa") != std::string::npos)
                       ? launcher::SetupFailure::ForeignGame
                       : launcher::SetupFailure::WrongVersion;
        case FAIL_MISSING:   return launcher::SetupFailure::NotFound;
        case FAIL_BUILD:     return launcher::SetupFailure::CompileFailed;
        case FAIL_KEYS:
            return (detail.find("header_key") != std::string::npos)
                       ? launcher::SetupFailure::BadKeys
                       : launcher::SetupFailure::NoKeys;
        case FAIL_IMPORT:    return launcher::SetupFailure::ImportFailed;
        default:             return launcher::SetupFailure::None;
    }
}

// Builds the game code from the copied files (a few minutes); false = failed (the job line says so).
// Takes explicit target_root & cancellation callback so JobRunner worker threads never touch global g_root.
static bool build_game_code(const std::string &target_root = g_root,
                            const std::function<bool()> &is_cancelled = nullptr) {
    struct ScopedCancel {
        const std::function<bool()> *prev;
        explicit ScopedCancel(const std::function<bool()> *fn) : prev(t_build_cancel_fn) {
            t_build_cancel_fn = fn;
        }
        ~ScopedCancel() { t_build_cancel_fn = prev; }
    } scoped_cancel(is_cancelled ? &is_cancelled : nullptr);

    int cores = SDL_GetNumLogicalCPUCores(), ram_gb = SDL_GetSystemRAM() / 1024;
    // Each compiler job needs ~2 GB RAM. Limit parallel jobs to prevent OOM termination:
    int ram_jobs = ram_gb >= 4 ? (ram_gb - 2) / 2 : 1;
    int jobs = cores < ram_jobs ? cores : ram_jobs;
    if (jobs < 1) jobs = 1;
    if (jobs > 10) jobs = 10;
    GameBuildOpts o = {build_progress, jobs, build_cancelled};
    // (only Pokémon Violet / Scarlet 4.0.0's code is ever compiled: every path here checked it already - this is the
    // last word, so no other game's files in the data folder can reach the generator, issue #1)
    if (!build_id_ok(target_root + "/exefs/main")) {
        set_failure(FAIL_VERSION, build_id_detail(target_root + "/exefs/main"));
        return false;
    }
    char why[256] = "";
    g_build_frac = 0;
    std::string shared = std::string(rt_data_root()) + "/cache/objects";
    gamebuild_set_shared_cache(shared.c_str());
    bool ok = gamebuild_run(target_root.c_str(), &o, why, sizeof why);
    if (!ok) {
        log_err("[launcher] game code: %s\n", why);
        if (build_cancelled()) set_job("Compilation cancelled. Completed files are kept.");
        else set_failure(FAIL_BUILD, why[0] ? why : "");
    }
    return ok;
}

// ---- DLC added to a game already set up (Files > Add DLC), or found next to an extracted game's folders, which never
// hold it (issue #202: a save made with the DLC elsewhere loads, and the game then refuses to fly to its areas)
static std::string g_dlc_root, g_dlc_msg;  // (g_lock) the game folder it goes to; how it went, for the Files page
static std::vector<std::string> g_dlc_pick;  // (g_lock)
static bool g_dlc_failed;
static std::string g_dlc_keys;                    // (g_lock) the prod.keys the player picked for it ("": looked for)
static std::atomic<bool> g_dlc_need_keys{false};  // the last import found none: the button asks for that file next

// The DLC packages Ryujinx has for this game, still there (games/<title id>/dlc.json in
// its data folder, a list of {"path": <package>, "dlc_nca_list": [...]}): most players with the DLC in an emulator
// expect it here too, and don't remember where its file is (issue #202)
static std::vector<std::string> ryujinx_dlc(const char *slot) {
    std::vector<std::string> dirs;
#ifdef _WIN32
    if (const char *a = getenv("APPDATA")) dirs.push_back(std::string(a) + "/Ryujinx");
#else
    if (const char *h = getenv("HOME")) {
        dirs.push_back(std::string(h) + "/.config/Ryujinx");
        dirs.push_back(std::string(h) + "/Library/Application Support/Ryujinx");
    }
#endif
    return launcher::find_ryujinx_dlc_packages(dirs, launcher::slot_from_name(slot));
}

static int dlc_count(const std::string &root) { return launcher::count_dlc_images(root); }
// What a cancelled import leaves: <title id>.bin.part, GBs of it
static void dlc_remove_parts(const std::string &root) {
    std::vector<std::string> parts;
    DIR *d = opendir((root + "/aoc").c_str());
    if (!d) return;
    while (struct dirent *e = readdir(d)) {
        size_t k = strlen(e->d_name);
        if (k > 9 && !strcmp(e->d_name + k - 9, ".bin.part")) parts.push_back(root + "/aoc/" + e->d_name);
    }
    closedir(d);
    for (auto &p : parts) remove(p.c_str());
}
// The DLC in these packages into <root>/aoc (the game's own files stay as they are). .nup ones need no keys; the
// others' are looked for in dir, then where find_keys looks
static bool dlc_import(const std::string &root, const std::vector<std::string> &pkgs, const std::string &dir, std::string &err,
                       const std::string &keys_file = "", const std::function<bool()> &is_cancelled = nullptr) {
    std::vector<std::string> nups = only_nups(pkgs), rest = only_nups(pkgs, false);
    std::string keys, title_keys, bad;
    g_dlc_need_keys = false;
    mkdir((root + "/aoc").c_str(), 0755);
    auto note = [&](const std::string &s) {  // (aoc/.import.txt: this import's, no paths)
        log_err("[launcher] DLC import: %s\n", s.c_str());
        if (FILE *f = fopen((root + "/aoc/.import.txt").c_str(), "ab")) fprintf(f, "%s\n", s.c_str()), fclose(f);
    };
    remove((root + "/aoc/.import.txt").c_str());
    note("PokeV-Recomp " LARECOMP_VERSION);
    for (auto &p : pkgs) {
        std::error_code ec;
        auto size = std::filesystem::file_size(std::filesystem::u8path(p), ec);
        size_t dot = p.find_last_of("./\\");
        note("package " + (dot != std::string::npos && p[dot] == '.' ? p.substr(dot) : "?") + ", " +
             (ec ? "can't be read: " + ec.message() : std::to_string((unsigned long long)size) + " bytes"));
    }
    if (!rest.empty()) {
        keys = keys_file.empty() ? find_keys(dir, &bad) : keys_kind(keys_file) == KEYS_PROD ? keys_file : "";
        note(keys.empty() ? (bad.empty() ? "prod.keys: not found" : "prod.keys: not found (a keys file without header_key was)")
                          : "prod.keys: found");
        g_dlc_need_keys = keys.empty();
        if (keys.empty()) {
            err = std::string(fail_head(FAIL_KEYS, true)) + ". " + fail_hint(FAIL_KEYS, true);
            return false;
        }
        title_keys = find_title_keys(dir, keys);
        note(title_keys.empty() ? "title.keys: none" : "title.keys: found");
    }
    bool ok = false;  // (one kind having the DLC is enough: the other may be the base game's or the update's package)
    for (auto *set : {&nups, &rest}) {
        std::string why;
        if (set->empty()) continue;
        if (import_packages(*set, keys, title_keys, why, true, root, is_cancelled)) ok = true;
        else err = why;
        if (is_cancelled && is_cancelled()) {
            // (killed while it wrote: a DLC already there is whole, zaimport moves each file into place once it's done)
            dlc_remove_parts(root);
            if (!ok) note("cancelled");
            break;
        }
    }
    log_err("[launcher] DLC: %d in %s/aoc%s%s\n", dlc_count(root), root.c_str(), err.empty() ? "" : "; ", err.c_str());
    return ok;
}
static void dlc_result(const std::string &msg, bool failed) {
    pthread_mutex_lock(&g_lock);
    g_dlc_msg = msg, g_dlc_failed = failed;
    pthread_mutex_unlock(&g_lock);
}
static void *dlc_thread(void *) {
    pthread_mutex_lock(&g_lock);
    std::string root = g_dlc_root, err;
    std::vector<std::string> pkgs = g_dlc_pick;
    std::string keys = g_dlc_keys;
    pthread_mutex_unlock(&g_lock);
    bool ok = dlc_import(root, pkgs, pkgs[0].substr(0, pkgs[0].find_last_of("/\\")), err, keys);
    dlc_result(ok ? TR("DLC added.", "DLC adicionada.") : err, !ok);
    pthread_mutex_lock(&g_lock);
    g_busy = false;
    g_dlc_busy = false;
    pthread_mutex_unlock(&g_lock);
    return NULL;
}
// keys: the player's prod.keys file for it ("": looked for)
static void dlc_start(const std::vector<std::string> &pkgs, const std::string &keys) {
    if (pkgs.empty()) return;
    pthread_mutex_lock(&g_lock);
    bool start = !g_busy;  // (a setup started while the dialog was open)
    if (start) {
        g_dlc_pick = pkgs, g_dlc_keys = keys;
        g_dlc_need_keys = false;
        g_dlc_msg.clear();
        g_done = 0, g_total = 0;
        g_busy = true, g_dlc_busy = true;
    }
    pthread_mutex_unlock(&g_lock);
    pthread_t t;
    if (!start) return;
    if (pthread_create(&t, NULL, dlc_thread, NULL) == 0) { pthread_detach(t); return; }
    pthread_mutex_lock(&g_lock);
    g_busy = false, g_dlc_busy = false;
    pthread_mutex_unlock(&g_lock);
}
static void SDLCALL picked_dlc(void *, const char *const *files, int) {
    dlc_start(launcher::dialog_paths(files), "");
}
static void SDLCALL picked_dlc_keys(void *, const char *const *files, int) {  // (for the packages picked before)
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    std::vector<std::string> pkgs = g_dlc_pick;
    pthread_mutex_unlock(&g_lock);
    dlc_start(pkgs, picks[0]);
}

// Imports or copies game files from source_dir into target_root (never mutates global g_root or g_src).
static bool import_game_files_step(const std::string &target_root, const std::string &src,
                                   const std::function<bool()> &is_cancelled = nullptr) {
    std::string exefs, romfs;
    std::vector<std::string> pkgs;
    bool unusable = false;
    {
        char what[160];
        if (rt_game_files_foreign(target_root.c_str(), what, sizeof what)) {
            log_err("[launcher] %s holds %s's game files (another app's): not set up over them\n",
                    target_root.c_str(), what);
            set_failure(FAIL_VERSION, std::string(TR("The data folder holds ", "A pasta de dados tem os arquivos de ")) +
                                          what + TR("'s files, from another app: they are left as they are. Start "
                                                    "PokeV-Recomp with its own data folder.", ", de outro programa: eles "
                                                    "ficam como estão. Abra o PokeV-Recomp com a pasta de dados dele."));
            return false;
        }
    }
    if (is_cancelled && is_cancelled()) return false;
    const bool custom = target_root == g_settings.game_dir_violet || target_root == g_settings.game_dir_scarlet;
    // A selected directory belongs to the player. Only write a new installation into an empty folder,
    // and re-check after scanning the source (it may have disappeared or been filled in the meantime).
    auto prepare_target = [&]() {
        if (custom) {
            if (launcher::location::can_import(src, target_root) &&
                (exefs.empty() || launcher::location::can_import(exefs, target_root)) &&
                (romfs.empty() || launcher::location::can_import(romfs, target_root))) return true;
            set_failure(FAIL_COPY, TR("Choose an empty, available destination separate from the source.",
                                      "Escolha um destino vazio, disponível e separado da origem."));
            return false;
        }
        if (is_dir(target_root) && !rt_remove_game_files(target_root.c_str())) {
            set_failure(FAIL_COPY);
            return false;
        }
        ensure_dir_for_root(target_root);
        return true;
    };
    auto correct_game = [&]() {
        if (!custom) return true;
        const auto *id = game_identity_for_dir(target_root.c_str());
        const char *expected = target_root == g_settings.game_dir_scarlet ? "scarlet" : "violet";
        if (id && !strcmp(id->slot, expected)) return true;
        set_failure(FAIL_VERSION, TR("The files belong to a different game.", "Os arquivos são de outro jogo."));
        return false;
    };
    set_job("Looking for the game files...");
    find_game(src, 0, exefs, romfs, unusable);
    if (!is_dir(src) && is_nup(src)) unusable = true;  // (a .nup dropped on the window: that file)
    if ((exefs.empty() || romfs.empty()) && unusable) {  // packages: the game's (zaimport reads them)
        int compressed = 0;
        if (is_dir(src)) find_packages(src, 0, pkgs, compressed);
        else pkgs.push_back(src);
        if (pkgs.empty() && compressed) {
            set_failure(FAIL_UNUSABLE, TR("Your dump is compressed (.nsz / .xcz): decompress it to .nsp / .xci with "
                                          "NSZ first.", "O seu dump está comprimido (.nsz / .xcz): descomprima para .nsp / "
                                          ".xci com o NSZ antes."));
            return false;
        }
        std::vector<std::string> nups = only_nups(pkgs);
        if (!nups.empty()) pkgs = nups;
        std::string bad, keys = nups.empty() ? find_keys(src, &bad) : "", err;
        if (nups.empty() && keys.empty()) {
            set_failure(FAIL_KEYS, bad.empty() ? "" : "\"" + bad + TR("\" isn't a prod.keys: it has no header_key line.",
                                                                       "\" não é um prod.keys: não tem a linha header_key."));
            return false;
        }
        std::string title_keys = keys.empty() ? "" : find_title_keys(src, keys);
        log_err("[launcher] %zu package(s)%s, keys %s, title keys %s\n", pkgs.size(), nups.empty() ? "" : " (.nup)",
                keys.empty() ? "-" : keys.c_str(), title_keys.empty() ? "-" : title_keys.c_str());
        if (!prepare_target()) return false;
        g_import_mode = true;
        set_job("Reading your game files...");
        if (!import_packages(pkgs, keys, title_keys, err, false, target_root, is_cancelled)) {
            if (is_cancelled && is_cancelled()) return false;
            set_failure(err.find("base game") != std::string::npos || err.find("no game packages") != std::string::npos
                            ? FAIL_UNUSABLE : FAIL_IMPORT, err);
            return false;
        }
        if (!build_id_ok(target_root + "/exefs/main")) {
            set_failure(FAIL_VERSION, build_id_detail(target_root + "/exefs/main"));
            return false;
        }
        return correct_game();
    }
    if (exefs.empty() || romfs.empty()) {
        set_failure(unusable ? FAIL_UNUSABLE : FAIL_NOT_FOUND);
        return false;
    }
    if (!build_id_ok(exefs + "/main")) {
        set_failure(FAIL_VERSION, build_id_detail(exefs + "/main"));
        return false;
    }
    {
        char a[4096], b[4096];
        if (!custom) ensure_dir_for_root(target_root);
        if (realpath(exefs.c_str(), a) && realpath(target_root.c_str(), b) && !strncmp(a, b, strlen(b)) &&
            (a[strlen(b)] == '/' || a[strlen(b)] == '\\' || !a[strlen(b)])) {
            set_failure(FAIL_NOT_FOUND);
            return false;
        }
        if (!prepare_target()) return false;
        unsigned long long rbytes = romfs_dir_bytes(romfs.c_str());
        g_total = rbytes;
        set_job("Copying the game files...");
        if (!romfs_copy_tree(exefs.c_str(), (target_root + "/exefs").c_str(), NULL) ||
            !romfs_copy_tree(romfs.c_str(), (target_root + "/romfs").c_str(), setup_progress)) {
            set_failure(FAIL_COPY);
            return false;
        }
        if (!correct_game()) return false;
        g_phase_base = rbytes, g_done = rbytes;
        // (no data image: runtime/services/fs.c serves the copied romfs/ folder itself.)
        {   // the DLC's packages next to the folders (they were passed over without a word until issue #202). Not a
            // failure of the setup: the game plays without them, and Add DLC takes them later
            int compressed = 0;
            std::string err;
            find_packages(src, 0, pkgs, compressed);
            pthread_mutex_lock(&g_lock);
            g_dlc_root = target_root, g_dlc_pick = pkgs, g_dlc_keys.clear(), g_dlc_msg.clear(), g_dlc_failed = false;
            pthread_mutex_unlock(&g_lock);
            if (!pkgs.empty()) {
                if (is_cancelled && is_cancelled()) return false;
                set_job("Reading your DLC...");
                g_done = 0, g_total = 0;
                bool ok = dlc_import(target_root, pkgs, src, err, "", is_cancelled);
                if (!ok && is_cancelled && is_cancelled()) return false;  // (the game's files are in: a retry only compiles)
                dlc_result(ok ? TR("DLC added.", "DLC adicionada.") : err, !ok);
            }
        }
    }
    return true;
}

static void *extract_thread(void *) {
    std::string src;
    const std::string target_root = g_root;
    pthread_mutex_lock(&g_lock);
    src = g_src;
    g_fail = 0;
    g_fail_detail.clear();
    pthread_mutex_unlock(&g_lock);
    g_done = 0, g_total = 0, g_phase_base = 0, g_build_frac = -1, g_copy_skipped = false, g_import_mode = false;
    g_cancel_build = false;
    {
        char what[160];
        if (rt_game_files_foreign(target_root.c_str(), what, sizeof what)) {
            log_err("[launcher] %s holds %s's game files (another app's): not set up over them\n",
                    target_root.c_str(), what);
            set_failure(FAIL_VERSION, std::string(TR("The data folder holds ", "A pasta de dados tem os arquivos de ")) +
                                          what + TR("'s files, from another app: they are left as they are. Start "
                                                    "PokeV-Recomp with its own data folder.", ", de outro programa: eles "
                                                    "ficam como estão. Abra o PokeV-Recomp com a pasta de dados dele."));
            goto done;
        }
    }
    if (src.empty() && check_copied_files(target_root).empty()) {  // copied already (an update needs new game code)
        g_copy_skipped = true;
        if (!build_game_code(target_root)) goto done;
        goto check;
    }
    if (!import_game_files_step(target_root, src)) goto done;
    pthread_mutex_lock(&g_lock);
    g_src.clear();
    pthread_mutex_unlock(&g_lock);
    if (!build_game_code(target_root)) goto done;
check:
    {
        std::string why = check_game_files(target_root);
        if (why.empty() && prompts_wanted(target_root)) {
            set_job("Drawing the button icons for your controller...");
            make_prompts(true, target_root);
        }
        if (why.empty()) set_job("Game files ready.");
        else set_failure(why.find("version") != std::string::npos ? FAIL_VERSION : FAIL_MISSING);
    }
done:
    pthread_mutex_lock(&g_lock);
    g_busy = false;
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

// ------------------------------------------------------------------ folder dialog (SDL calls back on any thread)
static void SDLCALL picked(void *, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    g_src = picks[0];
    g_picked_dir = picks[0];
    pthread_mutex_unlock(&g_lock);
}

// ------------------------------------------------------------------ a save from the player's Switch (or another copy)
// The game's save is its own files, as JKSV backs them up on a modded Switch (SD card: JKSV/<game>/<user - date>/,
// holding "main") and as save/save_0/ holds them here (runtime/services/fs.c): copied over as they are. The picked
// folder may be that backup, or one above it (the game's JKSV folder: its newest backup). The current save is moved
// to save/backup-<date>/ first.
static std::string g_save_pick, g_save_msg;
static bool g_save_failed;

static void SDLCALL picked_save(void *, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    g_save_pick = picks[0];
    pthread_mutex_unlock(&g_lock);
}

// the folder holding "main" (the newest one, a few levels down)
static void find_save(const std::string &dir, int depth, std::string &best, time_t &best_t) {
    struct stat st;
    if (stat((dir + "/main").c_str(), &st) == 0 && S_ISREG(st.st_mode) && (best.empty() || st.st_mtime > best_t))
        best = dir, best_t = st.st_mtime;
    if (depth >= 3) return;
    DIR *d = opendir(dir.c_str());
    if (!d) return;
    std::vector<std::string> sub;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name;
        if (n[0] != '.' && is_dir(dir + "/" + n)) sub.push_back(dir + "/" + n);
    }
    closedir(d);
    for (auto &s : sub) find_save(s, depth + 1, best, best_t);
}

// plain copies (never links or symlinks: the game writes its save in place, the backup it came from stays as it was)
static bool copy_save_tree(const std::string &src, const std::string &dst) {
    mkdir(dst.c_str(), 0755);
    DIR *d = opendir(src.c_str());
    if (!d) return false;
    bool ok = true;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name;
        if (n == "." || n == "..") continue;
        std::string a = src + "/" + n, b = dst + "/" + n;
        std::error_code sym_ec;
        if (std::filesystem::is_symlink(launcher::utf8_path(a), sym_ec) || sym_ec) continue;
        if (is_dir(a)) { ok &= copy_save_tree(a, b); continue; }
        FILE *in = fopen(a.c_str(), "rb"), *out = in ? fopen(b.c_str(), "wb") : NULL;
        if (in && out) {
            std::vector<char> buf(65536);  // (not on the stack: this recurses on a thread with a 512 KB stack on macOS)
            size_t k;
            while ((k = fread(buf.data(), 1, buf.size(), in)) > 0) ok &= fwrite(buf.data(), 1, k, out) == k;
        } else {
            ok = false;
        }
        if (in) fclose(in);
        if (out && fclose(out) != 0) ok = false;
    }
    closedir(d);
    return ok;
}

static bool run_tar_extract(const std::string &archive_path, const std::string &dest_dir, const char *log_path);

static std::string system_tar(void);
static bool run_tool(const std::vector<const char *> &args, const char *log);
static std::string save_root_for_slot(const char *slot) {
    const char *sd = getenv("LARECOMP_SAVE_DIR");
    if (sd && *sd) return std::string(sd);
    return (slot && !strcmp(slot, "scarlet")) ? "save/scarlet" : "save";
}
static std::string save_slot0_for_slot(const char *slot) { return save_root_for_slot(slot) + "/save_0"; }
static std::string save_root_dir(void) {
    const char *sd = getenv("LARECOMP_SAVE_DIR");
    if (sd && *sd) return std::string(sd);
    char buf[128];
    const GameIdentity *gid = game_identity_for_dir(g_root.c_str());
    return game_identity_save_root(gid, buf, sizeof buf);
}
static std::string save_slot0_dir(void) { return save_root_dir() + "/save_0"; }
static void ensure_save_root(const std::string &root) {
    mkdir("save", 0755);
    if (root != "save") mkdir(root.c_str(), 0755);
}
// Held while the start screen rewrites a save (import, restore, cheats): refused while a copy of the game runs on it
// (save_lock.h; game_in_play() knows only Link's Awakening, and only this process). Without locks (NONE) it goes on as
// it always did.
// (An editor, which changes the save in place, needs more than the lock: launcher/infra/save_edit.h)
struct SaveEditGuard {
    SaveLock l = {};
    SaveLockResult r;
    explicit SaveEditGuard(const std::string &root) { ensure_save_root(root); r = save_lock_edit(root.c_str(), &l); }
    ~SaveEditGuard() { if (r == SAVE_LOCK_OK) save_lock_release(&l); }
    SaveEditGuard(const SaveEditGuard &) = delete;
    SaveEditGuard &operator=(const SaveEditGuard &) = delete;
    bool busy() const { return r == SAVE_LOCK_BUSY; }
};
static const char *save_busy_text(void) {
    return TR("The game is open on this save: close it first. Nothing was changed.",
              "O jogo está aberto com este save: feche-o primeiro. Nada foi alterado.");
}
static std::string g_saves_slot;  // independent game selected in Saves ("violet" / "scarlet")
static std::string g_files_slot;  // independent game selected in Files ("violet" / "scarlet")
static std::string g_cheats_slot; // independent game selected in Cheats ("violet" / "scarlet")
static const char *saves_slot_name(void) {
    if (g_saves_slot != "violet" && g_saves_slot != "scarlet") g_saves_slot = active_slot_name();
    return g_saves_slot.c_str();
}
static const char *files_slot_name(void) {
    if (g_files_slot != "violet" && g_files_slot != "scarlet") g_files_slot = active_slot_name();
    return g_files_slot.c_str();
}
static const char *cheats_slot_name(void) {
    if (g_cheats_slot != "violet" && g_cheats_slot != "scarlet") g_cheats_slot = active_slot_name();
    return g_cheats_slot.c_str();
}
static void import_save() {
    pthread_mutex_lock(&g_lock);
    std::string pick;
    pick.swap(g_save_pick);
    pthread_mutex_unlock(&g_lock);
    if (pick.empty()) return;
    g_save_failed = true;
    std::string sr = save_root_for_slot(saves_slot_name()), s0 = sr + "/save_0";
    SaveEditGuard guard(sr);
    if (guard.busy()) { g_save_msg = save_busy_text(); return; }
    std::string tmp;
    if (!is_dir(pick)) {  // a file: a .zip of the save (JKSV can zip its backups), opened into <save_root>/.import
        tmp = sr + "/.import";
        plat_remove_tree(tmp.c_str());
        mkdir(tmp.c_str(), 0755);
        std::string log = std::string(rt_data_root()) + "/" + sr + "/.import.log";
        // (a .zip is read here: GNU tar, the fallback where there is no bsdtar, can't. tar keeps the old TAR exports, .7z...)
        const launcher::SaveZipResult zip = launcher::save_extract_zip(pick, tmp);
        if (zip == launcher::SaveZipResult::Refused) {
            g_save_msg = TR("That .zip is damaged or isn't safe to open. Nothing was changed.",
                            "Esse .zip está danificado ou não é seguro para abrir. Nada foi alterado.");
            return;
        }
        if (zip == launcher::SaveZipResult::NotZip && !run_tar_extract(pick, tmp, log.c_str())) {
            plat_remove_tree(tmp.c_str());
            remove(log.c_str());
            g_save_msg = TR("That file couldn't be opened: choose the save's folder, or a .zip of it.",
                            "Não deu para abrir esse arquivo: escolha a pasta do save, ou um .zip dela.");
            return;
        }
        remove(log.c_str());
    }
    std::string from;
    time_t t = 0;
    find_save(tmp.empty() ? pick : tmp, 0, from, t);
    if (from.empty()) {
        if (!tmp.empty()) plat_remove_tree(tmp.c_str());
        g_save_msg = TR("No save found there (a folder with the file \"main\").",
                        "Nenhum save aí (uma pasta com o arquivo \"main\").");
        return;
    }
    std::string backup;
    if (is_dir(s0.c_str())) {
        char name[64];
        time_t now = time(NULL);
        strftime(name, sizeof name, "backup-%Y%m%d-%H%M%S", localtime(&now));
        backup = sr + "/" + name;
        if (rename(s0.c_str(), backup.c_str()) != 0) {
            if (!tmp.empty()) plat_remove_tree(tmp.c_str());
            g_save_msg = TR("The current save couldn't be moved aside: nothing changed.",
                            "Não deu para guardar o save atual: nada mudou.");
            return;
        }
    }
    bool ok = copy_save_tree(from, s0);
    if (!tmp.empty()) plat_remove_tree(tmp.c_str());
    if (!ok) {
        g_save_msg = std::string(TR("The save couldn't be copied.", "Não deu para copiar o save.")) +
                     (backup.empty() ? "" : std::string(TR(" Your previous save is in ", " O seu save anterior está em ")) + backup + ".");
        return;
    }
    log_err("[launcher] save imported from %s%s%s\n", pick.c_str(), backup.empty() ? "" : ", previous one in ", backup.c_str());
    g_save_failed = false;
    g_save_msg = std::string(TR("Save imported.", "Save importado.")) +
                 (backup.empty() ? "" : std::string(TR(" Your previous save was kept as a backup.", " O seu save anterior virou um backup.")));
}

static launcher::FileSizeCache g_files_size_cache;
static bool g_files_size_cache_suspended = false;

static void files_size_cache_sync_busy(bool busy) {
    if (g_files_size_cache_suspended != busy) {
        g_files_size_cache_suspended = busy;
        g_files_size_cache.set_suspended(busy);
    }
}

// ------------------------------------------------------------------ the user's own Nintendo fonts (not shipped)
// runtime/hle/pl.c loads fonts/ first, else a close substitute (Hiragino Sans). Import copies recognized files only.
static const char *FONT_STD[] = {"nintendo_udsg-r_std_003.bfttf", "nintendo_udsg-r_std_003.ttf",
                                 "nintendo_udsgr_std_003.ttf", "nintendo_udsgr_std_003.bfttf"};
static const char *FONT_EXT[] = {"nintendo_ext_003.bfttf", "nintendo_ext_003.ttf"};
static std::vector<std::string> g_font_picks;
static std::string g_font_msg;

static bool have_font(const char *const *names, int n) {
    for (int i = 0; i < n; i++)
        if (file_exists(std::string("fonts/") + names[i])) return true;
    return false;
}

static void SDLCALL picked_fonts(void *, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    pthread_mutex_lock(&g_lock);
    g_font_picks.insert(g_font_picks.end(), picks.begin(), picks.end());
    pthread_mutex_unlock(&g_lock);
}

static void import_fonts() {
    pthread_mutex_lock(&g_lock);
    std::vector<std::string> picks;
    picks.swap(g_font_picks);
    pthread_mutex_unlock(&g_lock);
    if (picks.empty()) return;
    launcher::FontImportResult r = launcher::font_store_import(picks, "fonts");
    g_font_msg = std::to_string(r.imported) + " font file(s) imported" +
                 (r.skipped ? ", " + std::to_string(r.skipped) + " not recognized" : "") +
                 (r.failed ? ", " + std::to_string(r.failed) + " failed" : "") +
                 ". Used from the next game start.";
}

static void remove_fonts() {
    launcher::font_store_remove_all("fonts");
    g_font_msg = "Imported fonts removed: the substitute font is used.";
}

// ------------------------------------------------------------------ helpers for the Mods and Saves pages
// A system tool beside the OS: Windows 10+ ships bsdtar (libarchive: .zip, .rar, .7z) as System32\tar.exe; macOS's
// tar is bsdtar too; Linux: bsdtar when installed, else GNU tar (.tar archives only)
static std::string system_tar(void) {
#ifdef _WIN32
    const char *sr = getenv("SystemRoot");
    return std::string(sr ? sr : "C:\\Windows") + "\\System32\\tar.exe";
#else
    return file_exists("/usr/bin/bsdtar") ? "/usr/bin/bsdtar" : "/usr/bin/tar";
#endif
}
static bool system_tar_is_bsdtar(void) {
#ifdef __linux__
    return system_tar() == "/usr/bin/bsdtar";
#else
    return true;
#endif
}
static bool run_tool(const std::vector<const char *> &args, const char *log) {
    std::vector<const char *> av = args;
    av.push_back(NULL);
    PlatProc p = plat_spawn(av.data(), log, false);
    return p && plat_proc_wait(p, true) == 0;
}
static bool run_tar_extract(const std::string &archive_path, const std::string &dest_dir, const char *log_path) {
    if (archive_path.empty() || archive_path == "-") return false;
    std::string tar = system_tar();
    std::vector<const char *> args = {tar.c_str()};
#if defined(__linux__)
    // GNU tar interprets colons in -f as remote host:path unless --force-local is passed.
    if (tar == "/usr/bin/tar") args.push_back("--force-local");
#endif
    args.push_back("-x");
    args.push_back("-f");
    args.push_back(archive_path.c_str());
    args.push_back("-C");
    args.push_back(dest_dir.c_str());
    return run_tool(args, log_path);
}
static std::string lower(std::string s) {
    for (auto &c : s) c = (char)tolower((unsigned char)c);
    return s;
}
static std::string base_name(const std::string &p) {
    std::string s = p;
    while (!s.empty() && (s.back() == '/' || s.back() == '\\')) s.pop_back();
    size_t k = s.find_last_of("/\\");
    return k == std::string::npos ? s : s.substr(k + 1);
}
static bool is_archive(const std::string &p) {
    std::string l = lower(p);
    for (const char *x : {".zip", ".rar", ".7z", ".tar", ".tar.gz", ".tgz"})
        if (l.size() > strlen(x) && !l.compare(l.size() - strlen(x), strlen(x), x)) return true;
    return false;
}
static std::string strip_archive_ext(std::string n) {
    std::string l = lower(n);
    for (const char *x : {".tar.gz", ".tgz", ".zip", ".rar", ".7z", ".tar"})
        if (l.size() > strlen(x) && !l.compare(l.size() - strlen(x), strlen(x), x)) return n.substr(0, n.size() - strlen(x));
    return n;
}
// a folder name that works on every OS: no separators or reserved characters, no trailing dots / spaces
static std::string safe_name(std::string n) {
    std::string o;
    for (char c : n) o += strchr("<>:\"/\\|?*", c) || (unsigned char)c < 32 ? '_' : c;
    while (!o.empty() && (o.back() == '.' || o.back() == ' ')) o.pop_back();
    while (!o.empty() && (o[0] == '.' || o[0] == '_' || o[0] == ' ')) o.erase(0, 1);  // (fs.c: those are off)
    return o.empty() ? "mod" : o;
}
static int count_files(const std::string &dir, int depth = 0) {
    if (depth > 12) return 0;
    DIR *d = opendir(dir.c_str());
    if (!d) return 0;
    int n = 0;
    while (struct dirent *e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        std::string p = dir + "/" + e->d_name;
        n += is_dir(p) ? count_files(p, depth + 1) : 1;
    }
    closedir(d);
    return n;
}
// newest file time and total size under dir
static void tree_stat(const std::string &dir, time_t &newest, unsigned long long &bytes, int depth = 0) {
    DIR *d = depth < 8 ? opendir(dir.c_str()) : NULL;
    if (!d) return;
    while (struct dirent *e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        std::string p = dir + "/" + e->d_name;
        struct stat st;
        if (stat(p.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) tree_stat(p, newest, bytes, depth + 1);
        else bytes += (unsigned long long)st.st_size, newest = st.st_mtime > newest ? st.st_mtime : newest;
    }
    closedir(d);
}
static std::string fmt_time(time_t t) {
    char b[64];
    strftime(b, sizeof b, g_pt || settings_ui_language() == UI_LANG_ES ? "%d/%m/%Y, %H:%M" : "%Y-%m-%d, %H:%M", localtime(&t));
    return b;
}
static std::string fmt_size(unsigned long long n) {
    char b[32];
    if (n >= (1ull << 30)) snprintf(b, sizeof b, "%.1f GB", n / 1073741824.0);
    else if (n >= (1ull << 20)) snprintf(b, sizeof b, "%.1f MB", n / 1048576.0);
    else snprintf(b, sizeof b, "%llu KB", (n + 1023) / 1024);
    std::string s = b;
    if (g_pt || settings_ui_language() == UI_LANG_ES) for (auto &c : s) if (c == '.') c = ',';
    return s;
}

// ------------------------------------------------------------------ mods (mods/<name>/romfs: runtime/services/fs.c)
// The list in the order fs.c layers them (settings mods_order, the rest by name: the first one wins where two replace
// the same file), each on unless it's in mods_off. Installed from a downloaded archive (.zip / .rar / .7z, by the
// system's tar) or a folder: the folder holding a romfs/ (or an arc/ - a romfs without its own folder) in it becomes
// mods/<name>/romfs. Mods of the game's code alone (exefs, IPS patches, cheats) are refused: this port has no such layer.
// One with both (Pokémon Compass: its scripts call functions its exefs/subsdk9 adds) is installed switched off and says
// so: its files without its code can break the game far from the cause. Its exefs is kept, not run - except the plugins
// runtime/sv_plugin.c knows, which are compiled before the game starts (plugin_prepare).
struct ModEntry { std::string name; bool on; bool violet; bool scarlet; int files; bool code; };
static std::vector<ModEntry> g_mods;
static pthread_mutex_t g_mod_lock = PTHREAD_MUTEX_INITIALIZER;
static std::string g_mod_pick, g_mod_msg;  // a pick waiting to install; the last install's result
static std::string g_mod_installed;        // its folder name, for the UI thread to put first (g_mod_lock)
static bool g_mod_failed;
static bool g_mod_installed_off;           // that mod has code: it starts switched off (g_mod_lock)
static std::atomic<bool> g_mod_busy{false}, g_mods_changed{true};

// The Brazilian Portuguese translation by PKG Traduções (https://pkgtraducoes.com.br/): not shipped with the port (its
// files are the game's texts), installed like any mod from the archive they publish - the Mods page offers their
// download and credits them, as they asked in exchange for the permission. LARECOMP_PTBR_URL overrides the link.
#define PTBR_DOWNLOAD_URL "https://drive.google.com/drive/folders/1Z_AzEoPSfvaUxr23TY9Lq2DbLgGoBmES"
#define PTBR_SITE_URL "https://pkgtraducoes.com.br/"
static bool mod_is_ptbr(const std::string &n) {  // (a folder named after a Portuguese translation: "Tradução PT-BR"...)
    std::string l = n;
    for (auto &c : l) c = (char)tolower((unsigned char)c);
    return l.find("tradu") != std::string::npos || l.find("pt-br") != std::string::npos || l.find("ptbr") != std::string::npos;
}

// a mod's exefs folder has code in it (a program module or a patch; a main.npdm alone changes nothing here)
static bool exefs_has_code(const std::string &dir) {
    DIR *d = opendir(dir.c_str());
    if (!d) return false;
    bool code = false;
    while (struct dirent *e = readdir(d)) {
        std::string n = lower(e->d_name);
        auto ends = [&](const char *x) { size_t k = strlen(x); return n.size() > k && !n.compare(n.size() - k, k, x); };
        if (n == "main" || n == "sdk" || n == "rtld" || !n.compare(0, 6, "subsdk") || ends(".ips") || ends(".pchtxt")) code = true;
    }
    closedir(d);
    return code;
}
// the exefs folder beside a mod's romfs, if it has code ("": none)
static std::string mod_code_beside(const std::string &romfs) {
    std::string parent = romfs.substr(0, romfs.find_last_of('/')), r;
    DIR *d = opendir(parent.c_str());
    if (!d) return "";
    while (struct dirent *e = readdir(d))
        if (lower(e->d_name) == "exefs" && exefs_has_code(parent + "/" + e->d_name)) r = parent + "/" + e->d_name;
    closedir(d);
    return r;
}

static void mods_reload(void) {
    std::vector<std::string> names;
    if (DIR *d = opendir("mods")) {
        while (struct dirent *e = readdir(d))
            if (e->d_name[0] != '.' && e->d_name[0] != '_' && is_dir(std::string("mods/") + e->d_name + "/romfs"))
                names.push_back(e->d_name);
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    std::vector<std::string> ordered;
    for (const char *p = g_settings.mods_order; *p;) {  // (listed ones that still exist, in their order)
        const char *bar = strchr(p, '|');
        std::string n(p, bar ? (size_t)(bar - p) : strlen(p));
        if (std::find(names.begin(), names.end(), n) != names.end() &&
            std::find(ordered.begin(), ordered.end(), n) == ordered.end())
            ordered.push_back(n);
        if (!bar) break;
        p = bar + 1;
    }
    for (auto &n : names)
        if (std::find(ordered.begin(), ordered.end(), n) == ordered.end()) ordered.push_back(n);
    g_mods.clear();
    for (auto &n : ordered)
        g_mods.push_back({n, !settings_list_has(g_settings.mods_off, n.c_str()),
                          !settings_list_has(g_settings.mods_violet_off, n.c_str()),
                          !settings_list_has(g_settings.mods_scarlet_off, n.c_str()),
                          count_files("mods/" + n + "/romfs"),
                          exefs_has_code("mods/" + n + "/exefs") && !sv_plugin_known(("mods/" + n + "/" SV_PLUGIN_FILE).c_str())});
}
static void mods_store(void) {
    std::string order, off, v_off, s_off;
    for (auto &m : g_mods) {
        order += (order.empty() ? "" : "|") + m.name;
        if (!m.on) off += (off.empty() ? "" : "|") + m.name;
        if (!m.violet) v_off += (v_off.empty() ? "" : "|") + m.name;
        if (!m.scarlet) s_off += (s_off.empty() ? "" : "|") + m.name;
    }
    snprintf(g_settings.mods_order, sizeof g_settings.mods_order, "%s", order.c_str());
    snprintf(g_settings.mods_off, sizeof g_settings.mods_off, "%s", off.c_str());
    snprintf(g_settings.mods_violet_off, sizeof g_settings.mods_violet_off, "%s", v_off.c_str());
    snprintf(g_settings.mods_scarlet_off, sizeof g_settings.mods_scarlet_off, "%s", s_off.c_str());
    settings_save();
}

// the mod's romfs inside dir (a few levels down): a folder named romfs, or one holding arc/ (the game's packs).
// exefs: a folder named exefs was seen (a code mod).
static std::string find_mod_romfs(const std::string &dir, int depth, bool &exefs) {
    if (depth > 5) return "";
    {
        std::error_code sym_ec;
        if (std::filesystem::is_symlink(launcher::utf8_path(dir), sym_ec) || sym_ec) return "";
    }
    if (is_dir(dir + "/arc")) {
        std::error_code arc_sym_ec;
        if (!std::filesystem::is_symlink(launcher::utf8_path(dir + "/arc"), arc_sym_ec) && !arc_sym_ec) return dir;
    }
    DIR *d = opendir(dir.c_str());
    if (!d) return "";
    std::vector<std::string> sub;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name;
        std::string child = dir + "/" + n;
        if (n == "." || n == ".." || !is_dir(child)) continue;
        std::error_code sym_ec;
        if (std::filesystem::is_symlink(launcher::utf8_path(child), sym_ec) || sym_ec) continue;
        if (lower(n) == "romfs") { closedir(d); return child; }
        if (lower(n) == "exefs") exefs = true;
        sub.push_back(child);
    }
    closedir(d);
    std::sort(sub.begin(), sub.end());
    for (auto &s : sub) {
        std::string r = find_mod_romfs(s, depth + 1, exefs);
        if (!r.empty()) return r;
    }
    return "";
}

// the list again, with the mod just installed (if any) put in the settings (UI thread)
static void mods_refresh(void) {
    pthread_mutex_lock(&g_mod_lock);
    std::string fresh;
    fresh.swap(g_mod_installed);
    bool fresh_off = g_mod_installed_off;
    pthread_mutex_unlock(&g_mod_lock);
    if (!fresh.empty()) {  // on and first: a mod just installed wins over the older ones
        std::string order = fresh + (g_settings.mods_order[0] ? "|" : "") + g_settings.mods_order;
        snprintf(g_settings.mods_order, sizeof g_settings.mods_order, "%s", order.c_str());
    }
    mods_reload();
    for (auto &m : g_mods)
        if (fresh_off && !fresh.empty() && m.name == fresh) m.on = false;
    if (!fresh.empty()) mods_store();
}

// ---- a mod's own code (runtime/sv_plugin.c): compiled when PLAY is pressed with the mod on and no library for it yet (a
// new mod, or an update of PokeV-Recomp), on an owned joinable worker thread (PluginPrepCoordinator). A failure switches
// the mod off and says so: the game starts without it at the next PLAY, never with half of it.
static launcher::PluginPrepCoordinator g_plugin_prep;
static std::string g_plugin_msg;
static std::atomic<bool> g_plugin_cancel{false};  // (GameBuildOpts.cancelled takes no argument)

static void init_plugin_prep_hooks() {
    static bool inited = false;
    if (inited) return;
    inited = true;
    launcher::PluginPrepHooks hooks;
    hooks.is_ready = [](const std::string &slot) {
        return sv_plugin_ready(slot.c_str()) != 0;
    };
    hooks.find_pending_mod = [](const std::string &slot) -> std::string {
        char mod[256] = "";
        if (!sv_plugin_mod(slot.c_str(), mod, sizeof mod)) return {};
        return std::string(mod);
    };
    hooks.build_plugin = [](const std::string &mod_name, std::string &out_why) -> bool {
        const std::string nso = "mods/" + mod_name + "/" SV_PLUGIN_FILE;
        char lib[1100], id[128], why[256] = "";
        int jobs = SDL_GetNumLogicalCPUCores(), ram = SDL_GetSystemRAM() / 2048;  // (small files: far from 2 GB each)
        jobs = jobs < ram ? jobs : ram;
        GameBuildOpts o = {NULL, jobs < 1 ? 1 : jobs > 8 ? 8 : jobs, []() -> bool { return g_plugin_cancel.load(); }};
        const bool ok = sv_plugin_lib(nso.c_str(), lib, sizeof lib, id, sizeof id) &&
                        gamebuild_plugin(nso.c_str(), lib, id, &o, why, sizeof why);
        if (!ok) {
            out_why = why[0] ? std::string(why) : std::string("plugin build failed");
        }
        return ok;
    };
    hooks.set_cancel = [](bool on) { g_plugin_cancel = on; };
    hooks.on_failed = [](const std::string &mod_name, const std::string &why) {
        for (auto &m : g_mods) {
            if (m.name == mod_name) m.on = false;
        }
        mods_store();
        g_plugin_msg = mod_name +
                       TR(" was switched off: its code couldn't be prepared. ",
                          " foi desligado: não deu para preparar o código dele. ") +
                       why;
        log_err("[launcher] plugin of mod %s: %s\n", mod_name.c_str(), why.c_str());
    };
    g_plugin_prep.set_hooks(std::move(hooks));
}

static launcher::PluginPrepResult plugin_prepare(const char *slot) {
    init_plugin_prep_hooks();
    const std::string s = (slot && *slot) ? std::string(slot) : std::string{};
    if (!g_plugin_prep.is_preparing()) {
        g_plugin_msg.clear();
    }
    return g_plugin_prep.prepare(s);
}

static void *mod_install_thread(void *) {
    pthread_mutex_lock(&g_mod_lock);
    std::string pick;
    pick.swap(g_mod_pick);
    pthread_mutex_unlock(&g_mod_lock);
    std::string msg;
    bool ok = false, has_code = false;
    mkdir("mods", 0755);
    const std::string tmp = "mods/.install";  // (fs.c skips '.' folders)
    plat_remove_tree(tmp.c_str());
    std::string base = pick, name = safe_name(strip_archive_ext(base_name(pick)));
    bool archive = !is_dir(pick);
    if (archive) {
        mkdir(tmp.c_str(), 0755);
        std::string log = std::string(rt_data_root()) + "/mods/.install.log";
        std::string detail;
        const launcher::ModArchiveResult opened = launcher::extract_mod_archive(
            pick, tmp, system_tar_is_bsdtar(), [&] { return run_tar_extract(pick, tmp, log.c_str()); }, detail);
        remove(log.c_str());
        if (!detail.empty()) log_err("[launcher] mod archive: %s\n", detail.c_str());
        if (opened == launcher::ModArchiveResult::NeedsTool) {
            msg = TR("This system can't open .rar or .7z files here. Extract it first, then use Install folder.",
                     "Este sistema não abre arquivos .rar ou .7z por aqui. Extraia antes e use Instalar pasta.");
            goto done;
        }
        if (opened != launcher::ModArchiveResult::Extracted) {
            msg = TR("That file couldn't be opened: it's damaged, isn't a .zip, .rar or .7z, or there's no room to extract it.",
                     "Não deu para abrir esse arquivo: está corrompido, não é .zip, .rar ou .7z, ou falta espaço para extrair.");
            goto done;
        }
        base = tmp;
    }
    {
        bool exefs = false;
        std::string romfs = find_mod_romfs(base, 0, exefs);
        if (romfs.empty()) {
            msg = exefs ? TR("This mod changes the game's code (exefs/pchtxt). Performance mods like 60 FPS are already built into PokeV-Recomp! For visual mods, use RomFS.",
                             "Esse mod altera o código binário (exefs/pchtxt). Ajustes como 60 FPS já são nativos do PokeV-Recomp! Para texturas e modelos, use mods com RomFS.")
                  : launcher::is_trinity_loose_files(base)
                      ? TR("These are the mod's loose files, made for the Trinity mod loader. Download the version of the mod that has a romfs folder (often called Standalone).",
                           "Estes são os arquivos soltos do mod, feitos para o carregador Trinity. Baixe a versão do mod que tem a pasta romfs (costuma se chamar Standalone).")
                        : TR("No romfs folder in it: this doesn't look like a mod of the game's files.",
                             "Não tem pasta romfs: não parece um mod dos arquivos do jogo.");
            goto done;
        }
        // the mod's name: the folder around its romfs (as mods come: "<Name>/romfs"), else the file / folder name
        std::string parent = romfs.substr(0, romfs.find_last_of('/'));
        if (lower(base_name(romfs)) == "romfs" && parent != base && parent.size() > base.size()) name = safe_name(base_name(parent));
        std::string code = lower(base_name(romfs)) == "romfs" ? mod_code_beside(romfs) : "";
        std::string dst = "mods/" + name;
        for (int i = 2; file_exists(dst); i++) dst = "mods/" + name + " (" + std::to_string(i) + ")";
        name = dst.substr(5);
        mkdir(dst.c_str(), 0755);
        // Copy regular file bytes only (never rename untrusted archive trees that may contain symlinks).
        ok = copy_save_tree(romfs, dst + "/romfs");
        if (ok && !code.empty()) {
            has_code = !sv_plugin_known((code + "/subsdk9").c_str());  // (Pokémon Compass's runs: runtime/sv_plugin.c)
            ok = copy_save_tree(code, dst + "/exefs");
        }
        if (!ok) {
            plat_remove_tree(dst.c_str());
            msg = TR("The mod couldn't be copied into the mods folder (disk full?).",
                     "Não deu para copiar o mod para a pasta de mods (disco cheio?).");
            goto done;
        }
        msg = std::string(TR("Installed: ", "Instalado: ")) + name;
        if (has_code)
            msg += TR(". Switched off: it also changes the game's code (exefs), which doesn't run here yet. Without it the mod can break the game.",
                      ". Ficou desligado: ele também altera o código do jogo (exefs), que ainda não roda aqui. Sem isso, o mod pode quebrar o jogo.");
        log_err("[launcher] mod installed: %s -> %s\n", pick.c_str(), dst.c_str());
    }
done:
    if (archive) plat_remove_tree(tmp.c_str());
    if (!ok) log_err("[launcher] mod install from %s: %s\n", pick.c_str(), msg.c_str());
    pthread_mutex_lock(&g_mod_lock);
    g_mod_msg = msg, g_mod_failed = !ok;
    if (ok) g_mod_installed = name, g_mod_installed_off = has_code;
    pthread_mutex_unlock(&g_mod_lock);
    g_mods_changed = true;
    g_mod_busy = false;
    return NULL;
}
static std::atomic<bool> g_mod_refused{false};  // a mod was given while one was being installed or prepared: said by the main loop
static void mod_install(const std::string &path) {
    if (path.empty()) return;
    if (g_plugin_prep.is_preparing() || g_mod_busy.exchange(true)) { g_mod_refused = true; return; }
    pthread_mutex_lock(&g_mod_lock);
    g_mod_pick = path, g_mod_msg = TR("Installing...", "Instalando...");
    g_mod_failed = false;
    pthread_mutex_unlock(&g_mod_lock);
    pthread_t t;
    if (pthread_create(&t, NULL, mod_install_thread, NULL) == 0) pthread_detach(t);
    else g_mod_busy = false;
}
static void SDLCALL picked_mod(void *, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (!picks.empty()) mod_install(picks[0]);
}

// ------------------------------------------------------------------ saves (save/save_0 for Violet, save/scarlet/save_0 for Scarlet)
struct SaveBackup { std::string dir; time_t when; };
static std::vector<SaveBackup> g_backups;
static time_t g_save_time;
static unsigned long long g_save_bytes;
static std::atomic<bool> g_save_scanned{false};
static std::string g_export_pick;

static void saves_scan(void) {
    g_save_time = 0, g_save_bytes = 0;
    std::string sr = save_root_for_slot(saves_slot_name()), s0 = sr + "/save_0";
    if (is_dir(s0.c_str())) tree_stat(s0.c_str(), g_save_time, g_save_bytes);
    g_backups.clear();
    if (DIR *d = opendir(sr.c_str())) {
        while (struct dirent *e = readdir(d)) {
            int Y, M, D, h, m, sec;
            if (sscanf(e->d_name, "backup-%4d%2d%2d-%2d%2d%2d", &Y, &M, &D, &h, &m, &sec) != 6) continue;
            struct tm tm = {};
            tm.tm_year = Y - 1900, tm.tm_mon = M - 1, tm.tm_mday = D, tm.tm_hour = h, tm.tm_min = m, tm.tm_sec = sec;
            tm.tm_isdst = -1;
            g_backups.push_back({sr + "/" + e->d_name, mktime(&tm)});
        }
        closedir(d);
    }
    std::sort(g_backups.begin(), g_backups.end(), [](const SaveBackup &a, const SaveBackup &b) { return a.when > b.when; });
    g_save_scanned = true;
}
// the current save moved aside as a dated backup ("" when there was none; false: it couldn't be)
static bool save_set_aside(std::string &backup) {
    backup.clear();
    std::string sr = save_root_for_slot(saves_slot_name()), s0 = sr + "/save_0";
    if (!is_dir(s0.c_str())) return true;
    ensure_save_root(sr);
    char name[64];
    time_t now = time(NULL);
    strftime(name, sizeof name, "backup-%Y%m%d-%H%M%S", localtime(&now));
    std::string base = sr + "/" + name;
    backup = base;
    for (int i = 2; file_exists(backup); i++) backup = base + "-" + std::to_string(i);
    return rename(s0.c_str(), backup.c_str()) == 0;
}
static void save_restore(const std::string &dir) {
    std::string backup;
    g_save_failed = true;
    SaveEditGuard guard(save_root_for_slot(saves_slot_name()));
    if (guard.busy()) { g_save_msg = save_busy_text(); return; }
    if (!save_set_aside(backup)) { g_save_msg = TR("The current save couldn't be moved aside: nothing changed.",
                                                   "Não deu para guardar o save atual: nada mudou."); return; }
    std::string sr = save_root_for_slot(saves_slot_name()), s0 = sr + "/save_0";
    ensure_save_root(sr);
    if (!copy_save_tree(dir, s0)) {
        g_save_msg = TR("The backup couldn't be copied.", "Não deu para copiar o backup.");
        return;
    }
    log_err("[launcher] save restored from %s%s%s\n", dir.c_str(), backup.empty() ? "" : ", previous one in ",
            backup.c_str());
    g_save_failed = false;
    g_save_msg = TR("Backup restored. The save it replaced is now a backup too.",
                    "Backup restaurado. O save que estava antes também virou backup.");
}
static void SDLCALL picked_export(void *, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    g_export_pick = picks[0];
    pthread_mutex_unlock(&g_lock);
}
static void save_export(void) {
    pthread_mutex_lock(&g_lock);
    std::string out;
    out.swap(g_export_pick);
    pthread_mutex_unlock(&g_lock);
    if (out.empty()) return;
    if (lower(out).size() < 4 || lower(out).compare(lower(out).size() - 4, 4, ".zip")) out += ".zip";
    std::string sr = save_root_for_slot(saves_slot_name());
    std::string tmp_zip = out + ".tmp.zip";
    remove(tmp_zip.c_str());
    bool ok = launcher::save_write_zip_archive(sr, tmp_zip);
    if (ok) {
        remove(out.c_str());
        if (plat_rename(tmp_zip.c_str(), out.c_str()) != 0) {
            remove(tmp_zip.c_str());
            ok = false;
        }
    } else {
        remove(tmp_zip.c_str());
    }
    g_save_failed = !ok;
    g_save_msg = ok ? std::string(TR("Save exported to ", "Save exportado para ")) + out
                    : TR("The save couldn't be exported (save/.export.log says why).",
                         "Não deu para exportar o save (o motivo está em save/.export.log).");
    log_err("[launcher] save export to %s: %s\n", out.c_str(), ok ? "ok" : "failed");
}

// ------------------------------------------------------------------ cheats (save-backed via zaimport --cheat / PKHeX.Core)
extern "C" int game_in_play(void);
enum { CHEAT_CAT_ALL = 0, CHEAT_CAT_ITEMS = 1, CHEAT_CAT_TRAINING = 2, CHEAT_CAT_TMS = 3, CHEAT_CAT_SHINY = 4, N_CHEAT_CATS };
struct CheatEntry {
    const char *id;
    int category;
    const char *name_en, *name_pt;
    const char *desc_en, *desc_pt;
    bool has_qty;
    int default_qty, max_qty;
    bool supported;
    int qty;
    bool applied;
    bool toggle;  // ON/OFF read from the save (zaimport --query), not a quantity; left out of "Apply all in category"
    bool runtime; // ON/OFF kept in the settings (larecomp.ini), not in the save: never sent to zaimport
};
static CheatEntry g_cheats[] = {
    {"master_ball", CHEAT_CAT_ITEMS, "Master Balls", "Master Balls",
     "Set Master Ball quantity in your Balls pocket (1-999).", "Define a quantidade de Master Balls na mochila (1-999).",
     true, 99, 999, true, 99, false},
    {"shiny_charm", CHEAT_CAT_SHINY, "Shiny Charm", "Shiny Charm",
     "Adds the Shiny Charm to your Key Items. Can be turned off only while the Paldea Pokédex is incomplete.",
     "Adiciona o Shiny Charm aos Itens-chave. Só pode ser desligado enquanto a Pokédex de Paldea estiver incompleta.",
     false, 1, 1, true, 1, false, true},
    {"gold_bottle_cap", CHEAT_CAT_ITEMS, "Golden Bottle Caps", "Tampas Douradas",
     "Set Gold Bottle Cap quantity for Hyper Training (1-999).", "Define a quantidade de Gold Bottle Caps para Hyper Training (1-999).",
     true, 99, 999, true, 99, false},
    {"rare_candy", CHEAT_CAT_TRAINING, "Rare Candies", "Rare Candies",
     "Set Rare Candy quantity in your Items pocket (1-999).", "Define a quantidade de Rare Candies na mochila (1-999).",
     true, 99, 999, true, 99, false},
    {"exp_candy_xs", CHEAT_CAT_TRAINING, "Exp. Candies XS", "Exp. Candies XS",
     "Set Exp. Candy XS quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
     "Define a quantidade de Exp. Candy XS na mochila (1-999); substitui a quantidade atual, não soma.",
     true, 99, 999, true, 99, false},
    {"exp_candy_s", CHEAT_CAT_TRAINING, "Exp. Candies S", "Exp. Candies S",
     "Set Exp. Candy S quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
     "Define a quantidade de Exp. Candy S na mochila (1-999); substitui a quantidade atual, não soma.",
     true, 99, 999, true, 99, false},
    {"exp_candy_m", CHEAT_CAT_TRAINING, "Exp. Candies M", "Exp. Candies M",
     "Set Exp. Candy M quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
     "Define a quantidade de Exp. Candy M na mochila (1-999); substitui a quantidade atual, não soma.",
     true, 99, 999, true, 99, false},
    {"exp_candy_l", CHEAT_CAT_TRAINING, "Exp. Candies L", "Exp. Candies L",
     "Set Exp. Candy L quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
     "Define a quantidade de Exp. Candy L na mochila (1-999); substitui a quantidade atual, não soma.",
     true, 99, 999, true, 99, false},
    {"exp_candy_xl", CHEAT_CAT_TRAINING, "Exp. Candies XL", "Exp. Candies XL",
     "Set Exp. Candy XL quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
     "Define a quantidade de Exp. Candy XL na mochila (1-999); substitui a quantidade atual, não soma.",
     true, 99, 999, true, 99, false},
    {"ability_capsule", CHEAT_CAT_TRAINING, "Ability Capsules", "Cápsulas de Habilidade",
     "Set Ability Capsule quantity to switch standard abilities (1-999).", "Define a quantidade de Ability Capsules para trocar habilidades padrão (1-999).",
     true, 99, 999, true, 99, false},
    {"ability_patch", CHEAT_CAT_TRAINING, "Ability Patches", "Patches de Habilidade",
     "Set Ability Patch quantity to switch Hidden Abilities (1-999).", "Define a quantidade de Ability Patches para trocar habilidades ocultas (1-999).",
     true, 99, 999, true, 99, false},
    {"all_tms", CHEAT_CAT_TMS, "All TMs", "Todas as TMs",
     "Unlock all legal Technical Machines for your save revision with at least this quantity (1-999).",
     "Desbloqueia todas as TMs legais para a revisão do seu save com pelo menos esta quantidade (1-999).",
     true, 1, 999, true, 1, false},
    // Higher Shiny Rate: g_settings.sv_higher_shiny_rate (runtime/hle/sv_shiny_rate.c). Wild encounters only: Tera Raids,
    // eggs, fixed encounters, raid partners and shiny-locked Pokémon are never touched; the save isn't edited. Its row
    // picks the base odds (g_settings.sv_shiny_rate, issue #183) instead of a switch: 1/4096, the game's own, is off.
    {"higher_shiny_rate", CHEAT_CAT_SHINY, "Higher Shiny Rate", "Higher Shiny Rate",
     "Wild Pokémon only: the base shiny odds; the Shiny Charm still triples them. Not raids, eggs or fixed encounters.",
     "Só Pokémon selvagens: a chance base de shiny; o Shiny Charm ainda a triplica. Não vale para raids, ovos ou encontros fixos.",
     false, 0, 0, true, 0, false, false, true},
    // Tera Raid Shiny Cheat: g_settings.sv_tera_raid_shiny (runtime/hle/sv_tera_raid_shiny.c). Normal offline Paldea
    // raids only: the generation uses another seed of the same encounter whose Pokémon is shiny (all of it from that
    // seed: legal); event and black raids, raid partners and the den's seed in the save are never touched.
    {"tera_raid_shiny", CHEAT_CAT_SHINY, "Tera Raid Shiny Cheat", "Tera Raid Shiny Cheat",
     "Normal Paldea Tera Raids, offline: the raid Pokémon is shiny. Same species, stars and Tera Type; its IVs, nature, "
     "ability and size are those of the shiny version. Not event or black raids, except the enhancement's Walking Wake and Iron Leaves (from the next start).",
     "Tera Raids normais de Paldea, offline: o Pokémon da raid é shiny. Mesma espécie, estrelas e Tera Type; IVs, "
     "natureza, habilidade e tamanho são os da versão shiny. Não vale para raids de evento ou pretas, exceto o Walking Wake e o Iron Leaves do aprimoramento (a partir da próxima abertura do jogo).",
     false, 0, 0, true, 0, false, false, true},
    // Shiny Alert: g_settings.sv_shiny_alert (runtime/hle/sv_shiny_alert.c), also in F1 > Cheats.
    {"shiny_sound", CHEAT_CAT_SHINY, "Shiny sound", "Som de shiny",
     "A soft chime when a wild Pokémon appears shiny, at most one every 4 seconds. It may still be out of sight. Not raids, eggs or fixed encounters.",
     "Um som suave quando um Pokémon selvagem aparece shiny, no máximo um a cada 4 segundos. Ele ainda pode estar fora de vista. Não vale para raids, ovos nem encontros fixos.",
     false, 0, 0, true, 0, false, false, true},
    {"shiny_notice", CHEAT_CAT_SHINY, "Shiny message", "Aviso de shiny na tela",
     "A notice in the top right corner when a wild Pokémon appears shiny, at most one every 4 seconds. Leave it off if you play with a high shiny rate.",
     "Um aviso no canto superior direito quando um Pokémon selvagem aparece shiny, no máximo um a cada 4 segundos. Deixe desligado se joga com a chance de shiny alta.",
     false, 0, 0, true, 0, false, false, true},
    {"shiny_sparkle", CHEAT_CAT_SHINY, "Shiny sparkle", "Brilho no shiny",
      "A sparkle over a wild Pokémon that is shiny, for as long as it is there (in battle too). Pokémon that appear after this is turned on.",
      "Um brilho sobre o Pokémon selvagem que é shiny, enquanto ele estiver lá (na batalha também). Vale para os que aparecerem depois de ligar.",
      false, 0, 0, true, 0, false, false, true},
    // Exp. Share toggle: g_settings.exp_share (runtime/sv_plugin.c), also in F1 > Cheats. Forced off in Nuzlocke.
    {"exp_share", CHEAT_CAT_TRAINING, "Exp. Share", "Exp. Share",
     "Share battle experience with the whole party (on by default). Turn off so only Pokémon that enter battle earn experience. Off in Nuzlocke mode unless that rule is turned off.",
     "Divide a experiência da batalha com o time inteiro (ligado por padrão). Desligue para que só os Pokémon que entram em batalha ganhem experiência. Desligado no modo Nuzlocke, a menos que essa regra seja desativada.",
     false, 0, 0, true, 0, false, false, true},
    // Trade evolutions by level: g_settings.sv_trade_evo_level (runtime/hle/sv_cheats.c), also in F1 > Cheats.
    {"trade_evolution", CHEAT_CAT_TRAINING, "Trade evolutions by level", "Evoluções por troca por nível",
     "Pokémon that evolve by trade evolve on level up instead; those that need an item must still be holding it. Inkay and Finizen evolve on level up too.",
     "Pokémon que evoluem por troca passam a evoluir ao subir de nível; os que precisam de um item ainda têm que segurá-lo. Inkay e Finizen também evoluem ao subir de nível.",
     false, 0, 0, true, 0, false, false, true},
};
// a runtime entry's setting (larecomp.ini)
static bool *cheat_runtime_flag(const CheatEntry &c) {
    if (!strcmp(c.id, "tera_raid_shiny")) return &g_settings.sv_tera_raid_shiny;
    if (!strcmp(c.id, "trade_evolution")) return &g_settings.sv_trade_evo_level;
    if (!strcmp(c.id, "exp_share")) return &g_settings.exp_share;
    if (!strcmp(c.id, "shiny_sound")) return &g_settings.sv_shiny_sound;
    if (!strcmp(c.id, "shiny_notice")) return &g_settings.sv_shiny_notice;
    if (!strcmp(c.id, "shiny_sparkle")) return &g_settings.sv_shiny_sparkle;
    return &g_settings.sv_higher_shiny_rate;
}
extern "C" uint32_t rt_sv_shiny_rate_effective(int enabled, long multiplier);  // (runtime/hle/sv_shiny_rate.c)
extern "C" uint32_t rt_sv_shiny_tier_step(uint32_t rate, int dir);
extern "C" int rt_sv_shiny_tier_label(char *out, size_t n, uint32_t rate);
static void raid_tables_kick(void);
static void menu_font_kick(void);
static void zukan_units_kick(void);
static void battle_tower_kick(void);
static int g_cheat_cat = CHEAT_CAT_ALL;
static char g_cheat_search[64] = "";
static std::string g_cheat_msg;
static bool g_cheat_failed;

// Parse a manually entered cheat quantity; rejects empty/non-digit/non-positive text (keeps current_qty)
// and clamps values above max_qty to max_qty.
using launcher::cheat_parse_clamp_qty;

// Copy current save_0 into backup-YYYYMMDD-HHMMSS without removing save_0 (so Saves tab can restore it anytime).
static bool cheat_backup_save(const std::string &slot, std::string &backup_dir) {
    backup_dir.clear();
    std::string sr = save_root_for_slot(slot.c_str()), s0 = sr + "/save_0";
    if (!is_dir(s0.c_str()) || !file_exists(s0 + "/main")) return false;
    ensure_save_root(sr);
    backup_dir = launcher::saves_next_backup_path(sr, time(NULL), [](const std::string &cand) {
        return file_exists(cand);
    });
    if (backup_dir.empty()) return false;
    if (!copy_save_tree(s0, backup_dir)) {
        plat_remove_tree(backup_dir.c_str());
        backup_dir.clear();
        return false;
    }
    return true;
}

// The Shiny Charm toggle's state, read from the save itself (zaimport --cheat --query shiny_charm: read-only) whenever
// the selected game or its save file changes, and after every edit. Nothing is offered while it can't be read: no OFF
// from a presumed state. can_remove comes from zaimport (owned, and the Paldea Pokédex known to be incomplete).
using launcher::CheatToggleState;
using launcher::cheat_parse_state;
static CheatToggleState g_shiny_state;

// Runs the save helper with args (after "--cheat --save <main> --game <slot>"); returns its exit status (-1 when it
// couldn't start) and its last output line.
static int cheat_run_tool(const char *slot, const std::vector<const char *> &extra, std::string &last_line) {
    last_line.clear();
    std::string sr = save_root_for_slot(slot), main_path = sr + "/save_0/main";
    char tool[1100];
    if (!rt_resource("zaimport/zaimport" PLAT_EXE_SUFFIX, "build/zaimport/zaimport" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        last_line = "error: save editor helper (zaimport) is missing";
        return -1;
    }
    std::string log = sr + "/.cheat-query.log";
    std::vector<const char *> argv = {tool, "--cheat", "--save", main_path.c_str(), "--game", slot};
    for (const char *a : extra) argv.push_back(a);
    argv.push_back(NULL);
    PlatProc p = plat_spawn(argv.data(), log.c_str(), false);
    if (!p) {
        last_line = "error: failed to start the save editor helper";
        return -1;
    }
    int r = plat_proc_wait(p, true);
    if (FILE *f = fopen(log.c_str(), "rb")) {
        char buf[2048];
        size_t k = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[k] = 0;
        while (k && (buf[k - 1] == '\n' || buf[k - 1] == '\r')) buf[--k] = 0;
        char *nl = strrchr(buf, '\n');
        last_line = nl ? nl + 1 : buf;
    }
    remove(log.c_str());
    return r;
}

static void cheat_refresh_shiny(const char *slot, bool force) {
    std::string s0 = save_slot0_for_slot(slot), main_path = s0 + "/main";
    struct stat sb;
    std::string key = std::string(slot) + "|";
    if (stat(main_path.c_str(), &sb) == 0) key += std::to_string((long long)sb.st_size) + "|" + std::to_string((long long)sb.st_mtime);
    if (!force && key == g_shiny_state.key) return;
    CheatToggleState st = {};
    st.key = key;
    pthread_mutex_lock(&g_lock);
    bool job_busy = g_busy;
    pthread_mutex_unlock(&g_lock);
    if (!file_exists(main_path)) {
        st.err = TR("No save file found for this game yet.", "Nenhum save encontrado para este jogo ainda.");
    } else if (game_in_play() || job_busy) {
        st.key.clear();  // (try again once the game is closed)
        st.err = TR("Close the game to read the save.", "Feche o jogo para ler o save.");
    } else {
        std::string last;
        int r = cheat_run_tool(slot, {"--query", "shiny_charm"}, last);
        if (r == 0 && cheat_parse_state(last.c_str(), st)) {
            st.valid = true;
        } else {
            st = {};
            st.key = key;
            st.err = std::string(TR("Couldn't read the save: ", "Não foi possível ler o save: ")) +
                     (!strncmp(last.c_str(), "error: ", 7) ? last.c_str() + 7 : (last.empty() ? "unknown error" : last.c_str()));
        }
        log_err("[launcher] shiny charm state (%s): %s\n", slot, last.c_str());
    }
    g_shiny_state = st;
}

static bool cheats_apply(const char *slot, const std::vector<int> &indices, const char *remove_id = NULL) {
    g_cheat_failed = true;
    if (indices.empty() && !remove_id) {
        g_cheat_msg = TR("No cheats selected in this view.", "Nenhum cheat selecionado nesta categoria.");
        return false;
    }
    pthread_mutex_lock(&g_lock);
    bool job_busy = g_busy;
    pthread_mutex_unlock(&g_lock);
    if (game_in_play() || job_busy) {
        g_cheat_msg = TR("Close the game and wait for setup to finish before editing saves.",
                         "Feche o jogo e aguarde a preparação terminar antes de editar saves.");
        return false;
    }
    std::string sr = save_root_for_slot(slot), s0 = sr + "/save_0", main_path = s0 + "/main";
    if (!file_exists(main_path)) {
        g_cheat_msg = TR("No save file found for this game yet. Launch and save at least once first.",
                         "Nenhum arquivo de save encontrado para este jogo. Abra e salve pelo menos uma vez antes.");
        return false;
    }
    char tool[1100];
    if (!rt_resource("zaimport/zaimport" PLAT_EXE_SUFFIX, "build/zaimport/zaimport" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        g_cheat_msg = TR("Save editor helper (zaimport) is missing from this build.",
                         "O utilitário de edição de save (zaimport) não foi encontrado nesta build.");
        return false;
    }
    SaveEditGuard guard(sr);
    if (guard.busy()) { g_cheat_msg = save_busy_text(); return false; }
    std::string backup_dir;
    if (!cheat_backup_save(slot, backup_dir)) {
        g_cheat_msg = TR("Could not create automatic save backup: nothing was modified.",
                         "Não foi possível criar o backup automático do save: nada foi alterado.");
        return false;
    }

    std::vector<std::string> specs;
    if (remove_id) specs.push_back(remove_id);
    for (int idx : indices) {
        if (idx < 0 || idx >= (int)(sizeof g_cheats / sizeof *g_cheats) || !g_cheats[idx].supported ||
            g_cheats[idx].runtime)
            continue;  // (a runtime option is a setting, not a save edit)
        int q = g_cheats[idx].qty;
        if (q < 1) q = 1;
        if (q > g_cheats[idx].max_qty) q = g_cheats[idx].max_qty;
        g_cheats[idx].qty = q;
        specs.push_back(std::string(g_cheats[idx].id) + ":" + std::to_string(q));
    }
    if (specs.empty()) {
        g_cheat_msg = TR("No supported cheats selected.", "Nenhum cheat suportado selecionado.");
        return false;
    }

    std::string log = sr + "/.cheat.log";
    std::vector<const char *> argv = {tool, "--cheat", "--save", main_path.c_str(), "--game", slot};
    for (auto &sp : specs) argv.push_back(remove_id ? "--remove" : "--apply"), argv.push_back(sp.c_str());
    argv.push_back(NULL);

    launcher::SaveRecordCarry carry(s0);
    PlatProc p = plat_spawn(argv.data(), log.c_str(), false);
    if (!p) {
        g_cheat_msg = TR("Failed to start save editor helper.", "Falha ao iniciar o utilitário de edição de save.");
        return false;
    }
    int r = plat_proc_wait(p, true);
    char last[512] = "";
    if (FILE *f = fopen(log.c_str(), "rb")) {
        char buf[2048];
        size_t k = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
        buf[k] = 0;
        while (k && (buf[k - 1] == '\n' || buf[k - 1] == '\r')) buf[--k] = 0;
        char *nl = strrchr(buf, '\n');
        snprintf(last, sizeof last, "%s", nl ? nl + 1 : buf);
    }
    remove(log.c_str());

    if (r != 0) {
        const char *reason = !strncmp(last, "error: ", 7) ? last + 7 : (*last ? last : "unknown error");
        g_cheat_msg = std::string(TR("Save validation/edit failed (original save untouched): ",
                                     "Falha na validação/edição do save (save original intacto): ")) + reason;
        return false;
    }

    for (int idx : indices) {
        if (idx >= 0 && idx < (int)(sizeof g_cheats / sizeof *g_cheats) && g_cheats[idx].supported)
            g_cheats[idx].applied = true;
    }
    g_save_scanned = false;
    g_shiny_state.key.clear();  // (re-read from the edited save)
    g_cheat_failed = false;
    g_cheat_msg = std::string(TR("Applied and verified! Backup saved at: ",
                                 "Aplicado e verificado! Backup salvo em: ")) + backup_dir;
    return true;
}

// ------------------------------------------------------------------ screen
// PokeV-Recomp's start screen (2026-10-27, its own look - not LAS Recomp's): a top bar (logo, version, the pages Play,
// Mods, Saves, Settings and About, PT | EN), the page under it over a night city of our own (drawn here: nothing of
// the game's), a status bar at the bottom. Layout in 1280 x 720 units scaled to the window's height.
static ImFont *g_font_title, *g_font_menu, *g_font_small;  // (the in-game menu's tabs and the first-play questions)
static ImFont *F_BODY, *F_SMALL, *F_LABEL, *F_H2, *F_H1, *F_BTN;  // the start screen's own sizes
static float g_fb = 1;  // pixel size per unit of a font's nominal size (Baloo 2 runs small: 1.5)
static float g_s = 1;   // window pixels per layout unit
static ImVec2 g_o;      // the window's top left
static float W_ = 1280, H_ = 720;  // the window in layout units
extern "C" int g_start_screen;  // runtime/hle/warp.c: the start screen is up (no game loaded: don't read its memory)
void menu_tabs_draw(float scale, ImFont *font, ImFont *font_big, bool in_game, void (*prelaunch)(float));  // menu.mm
void menu_tabs_focus(bool first_tab);
extern int g_tab_request_ext;
extern "C" void menu_apply_window_requests(void *sdl_window);
// The Randomizer tab's Play / Play Now on the start screen (rando_tab.mm, Link's Awakening): start with that seed
static bool g_play_pending;
extern "C" void launcher_play_seed(const char *seed) {
    snprintf(g_settings.rando_seed, sizeof g_settings.rando_seed, "%s", seed ? seed : "");
    g_play_pending = true;
}

static const ImU32 C_TEXT = IM_COL32(238, 243, 246, 255), C_SOFT = IM_COL32(194, 209, 219, 255),
                   C_MUTED = IM_COL32(159, 179, 194, 255), C_GOLD = IM_COL32(242, 181, 68, 255),
                   C_GOLD_HI = IM_COL32(255, 215, 122, 255), C_TEAL = IM_COL32(63, 208, 201, 255),
                   C_GREEN = IM_COL32(74, 208, 138, 255), C_RED = IM_COL32(255, 138, 112, 255),
                   C_INK = IM_COL32(27, 20, 5, 255), C_PANEL = IM_COL32(8, 19, 31, 218),
                   C_LINE = IM_COL32(255, 255, 255, 28), C_GLASS = IM_COL32(255, 255, 255, 16);

static ImVec2 P(float x, float y) { return ImVec2(g_o.x + x * g_s, g_o.y + y * g_s); }
// the last item is hovered, or has the keyboard / controller cursor while that cursor shows (not the focus a mouse
// user never sees)
static bool item_hot(void) { return ImGui::IsItemHovered() || (ImGui::IsItemFocused() && GImGui->NavCursorVisible); }
static ImVec2 S(float w, float h) { return ImVec2(w * g_s, h * g_s); }
// text of `size` units (the design's px at 720p); wrap: units, 0 = one line. Returns its size in units.
static ImVec2 text_size(ImFont *f, float size, const char *t, float wrap = 0) {
    cjk_want(t, f, f == F_H1 || f == F_BTN ? CJK_TITLES : CJK_SEEN);  // (a name in Chinese or Japanese: the fonts get its characters before the next frame)
    ImVec2 v = f->CalcTextSizeA(size * g_fb * g_s, FLT_MAX, wrap * g_s, t);
    return ImVec2(v.x / g_s, v.y / g_s);
}
static ImVec2 text(ImDrawList *dl, ImFont *f, float size, float x, float y, ImU32 col, const char *t, float wrap = 0) {
    dl->AddText(f, size * g_fb * g_s, P(x, y), col, t, NULL, wrap * g_s);
    return text_size(f, size, t, wrap);
}
static void panel(ImDrawList *dl, float x, float y, float w, float h, ImU32 fill = C_PANEL, ImU32 border = C_LINE,
                  float r = 18) {
    dl->AddRectFilled(P(x, y), P(x + w, y + h), fill, r * g_s);
    if (border) dl->AddRect(P(x, y), P(x + w, y + h), border, r * g_s, 0, 1.2f * g_s);
}

// line icons, drawn (the fonts have none): size = the box's side in units, centred on cx, cy
enum Icon { IC_NONE, IC_PLAY, IC_FOLDER, IC_UP_ARROW, IC_DOWN_ARROW, IC_CHECK, IC_CHEV_UP, IC_CHEV_DOWN, IC_TRASH,
            IC_LAYERS, IC_SAVE, IC_RESTORE, IC_GLOBE };
static void icon(ImDrawList *dl, int k, float cx, float cy, float size, ImU32 col) {
    float u = size / 24, t = 2.0f * u * g_s;
    auto Q = [&](float x, float y) { return P(cx + (x - 12) * u, cy + (y - 12) * u); };
    auto L = [&](float x0, float y0, float x1, float y1) { dl->AddLine(Q(x0, y0), Q(x1, y1), col, t); };
    switch (k) {
    case IC_PLAY: dl->AddTriangleFilled(Q(7, 4), Q(20, 12), Q(7, 20), col); break;
    case IC_FOLDER: {
        ImVec2 p[] = {Q(3, 6), Q(9, 6), Q(11, 8), Q(21, 8), Q(21, 19), Q(3, 19)};
        dl->AddPolyline(p, 6, col, ImDrawFlags_Closed, t);
        break;
    }
    case IC_UP_ARROW: L(12, 16, 12, 4), L(7, 9, 12, 4), L(17, 9, 12, 4), L(4, 20, 20, 20); break;
    case IC_DOWN_ARROW: L(12, 4, 12, 16), L(7, 11, 12, 16), L(17, 11, 12, 16), L(4, 20, 20, 20); break;
    case IC_CHECK: L(5, 12, 10, 17), L(10, 17, 19, 7); break;
    case IC_CHEV_UP: L(6, 15, 12, 9), L(12, 9, 18, 15); break;
    case IC_CHEV_DOWN: L(6, 9, 12, 15), L(12, 15, 18, 9); break;
    case IC_TRASH: L(4, 7, 20, 7), L(9, 7, 9, 4), L(9, 4, 15, 4), L(15, 4, 15, 7), L(6, 7, 7, 20), L(7, 20, 17, 20),
                   L(17, 20, 18, 7); break;
    case IC_LAYERS: {
        ImVec2 a[] = {Q(12, 3), Q(21, 8), Q(12, 13), Q(3, 8)};
        dl->AddPolyline(a, 4, col, ImDrawFlags_Closed, t);
        L(3, 13, 12, 18), L(12, 18, 21, 13);
        break;
    }
    case IC_SAVE: {
        ImVec2 a[] = {Q(5, 3), Q(16, 3), Q(19, 6), Q(19, 21), Q(5, 21)};
        dl->AddPolyline(a, 5, col, ImDrawFlags_Closed, t);
        L(8, 3, 8, 9), L(8, 9, 16, 9), L(16, 9, 16, 3);
        break;
    }
    case IC_RESTORE:
        dl->PathArcTo(Q(12, 12), 8 * u * g_s, 3.14159f * 1.15f, 3.14159f * 2.95f, 20);
        dl->PathStroke(col, 0, t);
        L(4, 4, 4, 8), L(4, 8, 8, 8);
        break;
    case IC_GLOBE:
        dl->AddCircle(Q(12, 12), 9 * u * g_s, col, 24, t);
        dl->AddEllipse(Q(12, 12), ImVec2(4 * u * g_s, 9 * u * g_s), col, 0, 24, t);
        L(3, 12, 21, 12);
        break;
    }
}
// the project's mark: a hexagon with a Z (drawn: no image file)
static void logo(ImDrawList *dl, float x, float y, float size) {
    float u = size / 30;
    auto Q = [&](float a, float b) { return P(x + a * u, y + b * u); };
    dl->AddCircle(Q(15, 15), 13 * u, C_GOLD, 32, 2 * u * g_s);
    dl->AddLine(Q(15, 2), Q(15, 28), C_GOLD, 1.5f * u * g_s);
    dl->AddLine(Q(2, 15), Q(28, 15), C_GOLD, 1.5f * u * g_s);
    ImVec2 a_pts[] = {Q(9.5f, 22), Q(15, 8), Q(20.5f, 22)};
    dl->AddPolyline(a_pts, 3, C_TEXT, 0, 2.2f * u * g_s);
    dl->AddLine(Q(11.5f, 17), Q(18.5f, 17), C_TEXT, 2.0f * u * g_s);
}

// A button. kind: primary (gold), secondary (glass), ghost (text), tab. w <= 0: as wide as its text. True when pressed.
enum { BTN_PRIMARY, BTN_SECONDARY, BTN_GHOST, BTN_DANGER };
static bool button(const char *id, const char *label, float x, float y, float w, float h, int kind, bool enabled = true,
                   int ic = IC_NONE, ImFont *f = NULL, float fs = 15, bool default_focus = false) {
    if (!f) f = F_LABEL;
    float isz = fs * 1.15f, pad = h * 0.42f, tw = text_size(f, fs, label).x, gap = ic ? isz * 0.55f : 0;
    if (w <= 0) w = tw + 2 * pad + (ic ? isz + gap : 0);
    ImGui::SetCursorScreenPos(P(x, y));
    ImGui::BeginDisabled(!enabled);
    bool pressed = ui_invisible_button(id, S(w, h), ImGuiButtonFlags_EnableNav);
    if (default_focus) ImGui::SetItemDefaultFocus();
    bool hot = enabled && item_hot();
    ImGui::EndDisabled();
    if (hot && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float r = fminf(14, h * 0.3f);
    ImU32 fg = C_TEXT;
    if (!enabled && kind == BTN_GHOST) {
        fg = IM_COL32(159, 179, 194, 70);  // (an arrow with nowhere to go: just faded)
    } else if (!enabled) {
        dl->AddRectFilled(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, 14), r * g_s);
        dl->AddRect(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, 30), r * g_s, 0, 1.2f * g_s);
        fg = C_MUTED;
    } else if (kind == BTN_PRIMARY) {
        dl->AddRectFilled(P(x, y + 4), P(x + w, y + h + 6), IM_COL32(242, 181, 68, hot ? 70 : 40), r * g_s);  // (glow)
        dl->AddRectFilled(P(x, y), P(x + w, y + h), hot ? IM_COL32(255, 206, 102, 255) : C_GOLD, r * g_s);
        dl->AddRectFilled(P(x + 2, y + 2), P(x + w - 2, y + h * 0.48f), IM_COL32(255, 255, 255, hot ? 46 : 30), r * g_s,
                          ImDrawFlags_RoundCornersTop);
        fg = C_INK;
    } else if (kind == BTN_SECONDARY || kind == BTN_DANGER) {
        dl->AddRectFilled(P(x, y), P(x + w, y + h), hot ? IM_COL32(255, 255, 255, 34) : C_GLASS, r * g_s);
        dl->AddRect(P(x, y), P(x + w, y + h), kind == BTN_DANGER ? IM_COL32(255, 138, 112, hot ? 200 : 120)
                                              : IM_COL32(255, 255, 255, hot ? 90 : 42), r * g_s, 0, 1.2f * g_s);
        if (kind == BTN_DANGER) fg = C_RED;
    } else {
        if (hot) dl->AddRectFilled(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, 22), r * g_s);
        fg = hot ? C_TEXT : C_SOFT;
    }
    float cx = x + (w - tw - (ic ? isz + gap : 0)) / 2, th = text_size(f, fs, label).y;
    if (ic) icon(dl, ic, cx + isz / 2, y + h / 2, isz, fg), cx += isz + gap;
    text(dl, f, fs, cx, y + (h - th) / 2, fg, label);
    return pressed;
}
// an on / off switch (a button: A / click flips it)
static bool toggle(const char *id, bool *v, float x, float y) {
    float w = 54, h = 30;
    ImGui::SetCursorScreenPos(P(x, y));
    bool pressed = ui_invisible_button(id, S(w, h), ImGuiButtonFlags_EnableNav);
    bool hot = item_hot();
    if (pressed) *v = !*v;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(P(x, y), P(x + w, y + h), *v ? IM_COL32(63, 191, 127, 255) : IM_COL32(255, 255, 255, hot ? 70 : 46),
                      h / 2 * g_s);
    float kx = *v ? x + w - h / 2 : x + h / 2;
    dl->AddCircleFilled(P(kx, y + h / 2), (h / 2 - 3) * g_s, *v ? IM_COL32(255, 255, 255, 255) : C_SOFT);
    return pressed;
}

// ---- the background: a night of our own for Pokémon Violet (a violet sky, an aurora, a crescent moon, a mountain with
// a crater and a cyan light rising from it through rings and hexagons, a town's lights on the hills), drawn to cover the
// window (a 1280 x 720 picture, cropped to the window's shape). No game artwork.
static void draw_art(ImDrawList *dl, ImVec2 o, ImVec2 ds) {
    float k = fmaxf(ds.x / 1280, ds.y / 720);
    ImVec2 off(o.x + (ds.x - 1280 * k) / 2, o.y + (ds.y - 720 * k) / 2);
    auto A = [&](float x, float y) { return ImVec2(off.x + x * k, off.y + y * k); };
    auto band = [&](float y0, float y1, ImU32 a, ImU32 b) { dl->AddRectFilledMultiColor(A(0, y0), A(1280, y1), a, a, b, b); };
    auto poly = [&](const short (*p)[2], int n, ImU32 col) {  // (a silhouette: any shape, at most 24 points)
        ImVec2 v[24];
        for (int i = 0; i < n; i++) v[i] = A(p[i][0], p[i][1]);
        dl->AddConcavePolyFilled(v, n, col);
    };
    band(0, 360, IM_COL32(9, 6, 24, 255), IM_COL32(26, 15, 58, 255));
    band(360, 590, IM_COL32(26, 15, 58, 255), IM_COL32(52, 28, 96, 255));
    band(590, 720, IM_COL32(52, 28, 96, 255), IM_COL32(78, 44, 120, 255));
    for (int i = 0; i < 18; i++)  // (a soft violet aurora up left: stacked translucent discs)
        dl->AddCircleFilled(A(320, 150), (640 - i * 34) * k, IM_COL32(124, 92, 255, 3), 64);
    for (int i = 0; i < 12; i++)  // (its cyan edge)
        dl->AddCircleFilled(A(150, 60), (420 - i * 30) * k, IM_COL32(64, 224, 232, 2), 64);
    static const float stars[][4] = {{64, 48, 1.2f, .8f}, {142, 110, .9f, .6f}, {230, 36, 1.4f, .9f}, {318, 88, .8f, .5f},
                                     {402, 22, 1.1f, .7f}, {470, 140, .9f, .5f}, {556, 64, 1.3f, .8f}, {640, 30, .8f, .6f},
                                     {712, 118, 1, .6f}, {790, 52, 1.4f, .9f}, {860, 96, .9f, .5f}, {934, 28, 1.1f, .7f},
                                     {1180, 60, 1.2f, .8f}, {1240, 132, .9f, .6f}, {1112, 210, .8f, .5f}, {96, 190, 1, .5f},
                                     {276, 226, .8f, .4f}, {602, 198, .9f, .4f}, {760, 250, .8f, .4f}, {1004, 170, 1, .5f}};
    float tw = (float)ImGui::GetTime();
    for (int i = 0; i < 20; i++) {  // (a slow twinkle)
        float a = stars[i][3] * (0.75f + 0.25f * sinf(tw * 1.3f + i * 1.7f));
        dl->AddCircleFilled(A(stars[i][0], stars[i][1]), stars[i][2] * k * 1.2f, IM_COL32(232, 226, 250, (int)(a * 255)));
    }
    dl->AddCircleFilled(A(1060, 132), 38 * k, IM_COL32(244, 230, 191, 235), 48);  // crescent moon
    dl->AddCircleFilled(A(1076, 120), 35 * k, IM_COL32(14, 9, 34, 255), 48);
    static const short far_[][2] = {{0, 470}, {70, 440}, {150, 468}, {230, 420}, {300, 455}, {380, 430}, {470, 474},
                                    {540, 446}, {610, 470}, {700, 452}, {1100, 460}, {1180, 440}, {1230, 418}, {1280, 446},
                                    {1280, 720}, {0, 720}};
    poly(far_, 16, IM_COL32(36, 22, 78, 255));  // the far range
    for (int i = 0; i < 16; i++)  // a violet glow behind the mountain, low right
        dl->AddCircleFilled(A(880, 560), (560 - i * 32) * k, IM_COL32(124, 92, 255, 5), 64);
    dl->AddRectFilledMultiColor(A(872, 60), A(888, 440), IM_COL32(120, 226, 255, 0), IM_COL32(120, 226, 255, 0),
                                IM_COL32(120, 226, 255, 80), IM_COL32(120, 226, 255, 80));  // the light rising from the crater
    static const short massif[][2] = {{540, 720}, {560, 612}, {640, 560}, {700, 575}, {760, 500}, {800, 515}, {836, 440},
                                      {852, 452}, {866, 428}, {880, 446}, {894, 428}, {910, 455}, {930, 445}, {975, 520},
                                      {1010, 505}, {1070, 585}, {1120, 570}, {1210, 640}, {1280, 620}, {1280, 720}};
    poly(massif, 20, IM_COL32(20, 11, 48, 255));  // the mountain, a crater at its top
    static const short lit[][2] = {{866, 428}, {852, 452}, {836, 440}, {800, 515}, {824, 508}, {842, 470}, {856, 482},
                                   {872, 438}};
    poly(lit, 8, IM_COL32(46, 28, 98, 255));  // (its lit left face)
    for (int i = 0; i < 16; i++)  // the glow at the crater's mouth
        dl->AddCircleFilled(A(880, 440), (84 - i * 5) * k, IM_COL32(120, 226, 255, 5), 48);
    float ring_a = 0.75f + 0.25f * sinf(tw * 0.9f);  // (the rings widen as they rise, inside a faint hexagon; a slow pulse)
    dl->AddNgon(A(880, 300), 104 * k, IM_COL32(110, 230, 255, 34), 6, 1.5f * k);
    dl->AddEllipse(A(880, 404), ImVec2(34 * k, 7 * k), IM_COL32(110, 230, 255, (int)(215 * ring_a)), 0, 40, 2 * k);
    dl->AddEllipse(A(880, 352), ImVec2(48 * k, 10 * k), IM_COL32(110, 230, 255, (int)(150 * ring_a)), 0, 40, 2 * k);
    dl->AddEllipse(A(880, 292), ImVec2(64 * k, 13 * k), IM_COL32(110, 230, 255, (int)(100 * ring_a)), 0, 48, 2 * k);
    static const short hex[][4] = {{1012, 248, 22, 46}, {764, 214, 16, 38}, {1134, 330, 14, 34}, {690, 330, 10, 30}};
    for (auto &x : hex) dl->AddNgon(A(x[0], x[1]), x[2] * k, IM_COL32(110, 230, 255, x[3]), 6, 1.5f * k);
    dl->AddCircleFilled(A(880, 440), 4 * k, IM_COL32(214, 246, 255, 255));
    static const short mid[][2] = {{0, 560}, {120, 530}, {260, 556}, {400, 522}, {540, 560}, {700, 604}, {860, 640},
                                   {1280, 668}, {1280, 720}, {0, 720}};
    poly(mid, 10, IM_COL32(22, 13, 52, 255));  // the hills in front, a town's lit windows on them
    static const short win[][3] = {{96, 548, 8}, {116, 544, 5}, {134, 552, 7}, {236, 566, 6}, {258, 570, 9}, {282, 566, 5},
                                   {372, 540, 7}, {394, 536, 9}, {416, 544, 6}, {438, 552, 8}, {508, 568, 5}, {530, 574, 8},
                                   {596, 594, 6}, {640, 604, 7}};
    for (auto &w : win) dl->AddRectFilled(A(w[0], w[1]), A(w[0] + 5, w[1] + 7), IM_COL32(242, 199, 102, w[2] * 26));
    static const short near_[][2] = {{0, 640}, {160, 618}, {330, 646}, {520, 628}, {700, 655}, {900, 636}, {1080, 660},
                                     {1280, 632}, {1280, 720}, {0, 720}};
    poly(near_, 10, IM_COL32(9, 5, 24, 255));
    for (int i = 0; i < 11; i++)
        dl->AddCircleFilled(A(60 + i * 120.0f, i & 1 ? 696 : 690), 2 * k, IM_COL32(110, 230, 255, i & 1 ? 150 : 180));
}

// ---- first PLAY ever: the aspect ratio question, then how to open the in-game menu
static bool g_tip_test;  // (LARECOMP_LAUNCHER_SHOT=<frame>:tip / :aspect)
static bool g_profile_test;  // (LARECOMP_LAUNCHER_SHOT=<frame>:profile - Vanilla or Complete Edition)
static bool g_units_test;  // (LARECOMP_LAUNCHER_SHOT=<frame>:units - the Pokédex units question)
static bool begin_question(const char *id, float s) {
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, ds.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fminf(ds.x * 0.8f, 760 * s), 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(36 * s, 28 * s));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 16 * s);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.03f, 0.07f, 0.12f, 0.97f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.95f, 0.71f, 0.27f, 0.5f));
    bool open = ImGui::BeginPopupModal(id, NULL, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                       ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    if (open) ImGui::SetWindowFontScale(1.25f);
    return open;
}
static bool aspect_prompt(float s) {
    bool done = false;
    if (begin_question("##aspect", s)) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(TR("How would you like to play?", "Como você quer jogar?"));
        ImGui::Spacing();
        ImGui::TextDisabled("%s", TR("You can change this any time in Settings.", "Dá para mudar isso quando quiser em Configurações."));
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 14 * s));
        float bw = 300 * s, gap = 20 * s;
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 2 * bw - gap) * 0.5f);
        int pick = -1;
        ImGui::SetItemDefaultFocus();
        if (ImGui::Button(TR("Authentic 16:9", "16:9 original"), ImVec2(bw, 44 * s))) pick = ASPECT_ORIGINAL;
        ImGui::SameLine(0, gap);
        if (ImGui::Button(TR("Unlocked (fill the screen)", "Livre (tela toda)"), ImVec2(bw, 44 * s))) pick = ASPECT_UNLOCKED;
        if (pick >= 0) {
            g_settings.aspect = pick;
            g_settings.aspect_asked = true;
    settings_save();
            ImGui::CloseCurrentPopup();
            done = true;
        }
        ImGui::EndPopup();
    }
    return done;
}
// ---- first PLAY in English (settings units_asked; older settings files too: the option is new): the Pokédex's units.
// English is the one text language whose heights / weights are imperial (runtime/settings.h units), so only an English
// player is asked; switching to English later asks then. Settings > Game changes it afterwards.
static bool units_question_due(void) { return !g_settings.units_asked && !strncmp(settings_language(), "en", 2); }
static bool units_prompt(float s) {
    bool done = false;
    if (begin_question("##units", s)) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(TR("Pokédex heights and weights in:", "Altura e peso na Pokédex em:"));
        ImGui::Spacing();
        ImGui::TextDisabled("%s", TR("You can change this any time in Settings > Game.",
                                     "Dá para mudar isso quando quiser em Configurações > Jogo."));
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 14 * s));
        float bw = 300 * s, gap = 20 * s;
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 2 * bw - gap) * 0.5f);
        int pick = -1;
        ImGui::SetItemDefaultFocus();
        if (ImGui::Button(TR("Metric (m, kg)", "Métrico (m, kg)"), ImVec2(bw, 44 * s))) pick = UNITS_METRIC;
        ImGui::SameLine(0, gap);
        if (ImGui::Button(TR("Imperial (ft, lbs.)", "Imperial (pés, libras)"), ImVec2(bw, 44 * s))) pick = UNITS_IMPERIAL;
        if (pick >= 0) {
            g_settings.units = pick;
            g_settings.units_asked = true;
            settings_save();
            log_err("[launcher] Pokédex units: %s (asked)\n", pick == UNITS_METRIC ? "metric" : "imperial");
            ImGui::CloseCurrentPopup();
            done = true;
        }
        ImGui::EndPopup();
    }
    return done;
}
// ---- first PLAY since the Enhancements page does something (settings profile_asked; older settings files too): the original
// game, or Complete Edition. Asked once; the page changes it afterwards, and a change there first is an answer too.
static bool profile_prompt(float s, launcher::LauncherController &controller) {
    bool done = false;
    if (begin_question("##profile", s)) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(TR("How do you want to play Scarlet and Violet?", "Como você quer jogar Scarlet e Violet?"));
        ImGui::Spacing();
        ImGui::TextWrapped("%s", TR("Vanilla: the original game, unchanged.", "Vanilla: o jogo original, sem mudanças."));
        ImGui::TextWrapped("%s", TR("Complete Edition: the other version's exclusive wild Pokémon and Paradox Pokémon appear too, and Hisuian Pokémon with them; both of Charcadet's armors can be traded for; Paldea's three starters, the other version's Indigo Disk Paradoxes, Walking Wake and Iron Leaves are in Tera Raids; and Snacksworth's legendaries can be earned alone (beta).",
                                    "Edição Completa: os Pokémon selvagens exclusivos e os Pokémon Paradoxo da outra versão também aparecem, e os Pokémon de Hisui com eles; dá para trocar pelas duas armaduras do Charcadet; os três iniciais de Paldea, os Paradoxos do Disco Índigo da outra versão, Walking Wake e Iron Leaves estão em Tera Raids; e os lendários do Snacksworth podem ser conquistados sozinho (beta)."));
        ImGui::Spacing();
        ImGui::TextDisabled("%s", TR("It applies to both games. You can change this any time in Enhancements.",
                                     "Vale para os dois jogos. Dá para mudar quando quiser em Aprimoramentos."));
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 14 * s));
        float bw = 300 * s, gap = 20 * s;
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 2 * bw - gap) * 0.5f);
        int pick = -1;
        ImGui::SetItemDefaultFocus();
        if (ImGui::Button(TR("Vanilla", "Vanilla"), ImVec2(bw, 44 * s))) pick = 0;
        ImGui::SameLine(0, gap);
        if (ImGui::Button(TR("Complete Edition", "Edição Completa"), ImVec2(bw, 44 * s))) pick = 1;
        if (pick >= 0) {
            // (one that can't be saved is said by a toast, and asked again next time)
            if (controller.select_gameplay_profile(pick ? launcher::GameplayProfileKind::CompleteEdition : launcher::GameplayProfileKind::Vanilla))
                g_settings.profile_asked = true, settings_save();
            log_err("[launcher] gameplay profile: %s (asked)\n", pick ? "Complete Edition" : "Vanilla");
            ImGui::CloseCurrentPopup();
            done = true;
        }
        ImGui::EndPopup();
    }
    return done;
}
static bool menu_tip(float s) {
    bool go = false;
    if (begin_question("##menutip", s)) {
        // the controller's home button first (what players reach for: the PS button on a DualSense), the combo second
        static const char *const home_en[] = {"Home button", "Xbox button", "PlayStation button"};  // (bind_label_family)
        static const char *const home_pt[] = {"botão Home", "botão Xbox", "botão PlayStation"};
        static const char *const pad[] = {"Minus + Plus", "View + Menu", "Create + Options"};
        int fam = bind_label_family() % 3;
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(TR("PokeV-Recomp has its own menu for settings: F1 (or Minus+Plus on a controller).",
                                  "O PokeV-Recomp tem um menu próprio de configurações: F1 (ou Menos+Mais no controle)."));
        ImGui::Spacing();
        ImGui::Text(TR("Open it in game with F1 or Esc, or on a controller with the %s (or %s together).",
                       "Abra no jogo com F1 ou Esc, ou no controle com o %s (ou %s juntos)."), TR(home_en[fam], home_pt[fam]), pad[fam]);
        ImGui::PopTextWrapPos();
        ImGui::Dummy(ImVec2(0, 14 * s));
        ImGui::SetCursorPosX((ImGui::GetWindowWidth() - 180 * s) * 0.5f);
        ImGui::SetItemDefaultFocus();
        if (ImGui::Button("OK", ImVec2(180 * s, 44 * s)) || ImGui::IsKeyPressed(ImGuiKey_Enter) ||
            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown)) {
            g_settings.menu_tip_seen = true;
    settings_save();
            ImGui::CloseCurrentPopup();
            go = true;
        }
        ImGui::EndPopup();
    }
    return go;
}

// Controllers, as in the in-game menu (runtime/ui/menu.mm): read straight from SDL, confirm / back as the Controls
// tab's Confirm button says (pad_nav.h: the game's layout, or the controller's convention); d-pad / left stick move;
// L / R change pages. (ImGui's own SDL gamepad handling is switched off.)
static void launcher_pad_open_all(void) {
    int n = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    for (int i = 0; ids && i < n; i++) SDL_OpenGamepad(ids[i]);
    SDL_free(ids);
}
// true when the event was a controller event (handled here)
static bool launcher_pad_event(const SDL_Event &e) {
    ImGuiIO &io = ImGui::GetIO();
    switch (e.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        SDL_OpenGamepad(e.gdevice.which);
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        ImGuiKey k = ui_pad_key(e.gbutton.which, e.gbutton.button, e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        if (k != ImGuiKey_None) io.AddKeyEvent(k, e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
        return true;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        float v = e.gaxis.value / 32767.0f;
        // the left stick also works as the d-pad (ImGui moves between items with the d-pad only): pressed past half
        // way, released under 0.3
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX || e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
            static bool held[4];  // left, right, up, down
            bool x = e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX;
            int neg = x ? 0 : 2, pos = neg + 1;
            const ImGuiKey keys[4] = {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadUp,
                                      ImGuiKey_GamepadDpadDown};
            for (int i : {neg, pos}) {
                float m = i == neg ? -v : v;
                bool now = held[i] ? m > 0.3f : m > 0.5f;
                if (now != held[i]) { held[i] = now; io.AddKeyEvent(keys[i], now); }
            }
        }
        if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTX) {
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickLeft, v < -0.3f, v < -0.3f ? -v : 0);
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickRight, v > 0.3f, v > 0.3f ? v : 0);
        } else if (e.gaxis.axis == SDL_GAMEPAD_AXIS_LEFTY) {
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickUp, v < -0.3f, v < -0.3f ? -v : 0);
            io.AddKeyAnalogEvent(ImGuiKey_GamepadLStickDown, v > 0.3f, v > 0.3f ? v : 0);
        }
        return true;
    }
    default: return false;
    }
}

// Open a folder in Finder / Explorer (relative paths are in the data root, the working directory)
static void reveal_folder(const std::string &dir) {
    std::string path = dir;
    bool abs = !path.empty() && (path[0] == '/' || path[0] == '\\' || (path.size() > 1 && path[1] == ':'));
    if (!abs) path = std::string(rt_data_root()) + "/" + path;
    std::string url = "file://";
    if (path[0] != '/') url += "/";  // (Windows: file:///C:/...)
    for (char ch : path) {
        if (ch == '\\') ch = '/';
        if (ch == ' ') url += "%20";
        else if (ch == '%') url += "%25";
        else if (ch == '#') url += "%23";
        else url += ch;
    }
    SDL_OpenURL(url.c_str());
}

#ifdef _WIN32
extern "C" bool plat_reveal_file(const char *p);
#endif

// Open Finder / Explorer with `file_path` highlighted (Windows/macOS) or its containing folder (Linux).
static void reveal_file(const std::string &file_path) {
    std::string path = file_path;
    bool abs = !path.empty() && (path[0] == '/' || path[0] == '\\' || (path.size() > 1 && path[1] == ':'));
    if (!abs) path = std::string(rt_data_root()) + "/" + path;
#ifdef _WIN32
    if (plat_reveal_file(path.c_str())) return;
#elif defined(RT_METAL)  // (Objective-C++: the Metal build only)
    NSString *ns = [NSString stringWithUTF8String:path.c_str()];
    if (ns) {
        NSURL *url = [NSURL fileURLWithPath:ns];
        if (url) {
            [[NSWorkspace sharedWorkspace] activateFileViewerSelectingURLs:@[url]];
            return;
        }
    }
#endif
    const auto parent = launcher::utf8_path(path).parent_path();
    reveal_folder(parent.empty() ? std::string("logs") : parent.u8string());
}

// Settings' first tab, on the start screen only: the set-up game files (size, delete) and the player's own Switch
// fonts (import / back to the substitute)
static SDL_Window *g_launcher_win;
static bool g_files_deleted;

// ---- the pages
enum Tab { TAB_PLAY, TAB_MODS, TAB_SAVES, TAB_POKEMON, TAB_CHEATS, TAB_SETTINGS, TAB_FILES, TAB_ABOUT, N_TABS };
static int g_tab = TAB_PLAY;
static bool g_changing_folder;  // Play page: "Change game folder" pressed on a set-up copy
static bool g_focus_play;       // put the controller's cursor on PLAY (opening, back from a page)

// a status line's kind for the bottom bar
struct Status { ImU32 dot; std::string text; };

static void page_title(ImDrawList *dl, float x, float y, const char *kicker, const char *title) {
    if (kicker && *kicker) text(dl, F_SMALL, 13, x, y, C_TEAL, kicker), y += 24;
    text(dl, F_H1, 46, x, y, C_TEXT, title);
}

// chips under the Play page's title: version, mods on, the save's date
static float chip(ImDrawList *dl, float x, float y, int ic, const std::string &t) {
    float tw = text_size(F_BODY, 14, t.c_str()).x, w = tw + 30 + 22, h = 34;
    dl->AddRectFilled(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, 18), h / 2 * g_s);
    dl->AddRect(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, 32), h / 2 * g_s, 0, 1.2f * g_s);
    icon(dl, ic, x + 22, y + h / 2, 16, C_TEAL);
    text(dl, F_BODY, 14, x + 36, y + (h - text_size(F_BODY, 14, t.c_str()).y) / 2, C_TEXT, t.c_str());
    return w;
}

static int mods_on_count(void) {
    int n = 0;
    for (auto &m : g_mods) n += m.on;
    return n;
}
static int mods_on_for_active_count(void) {
    bool scarlet = !strcmp(active_slot_name(), "scarlet");
    int n = 0;
    for (auto &m : g_mods) n += (m.on && (scarlet ? m.scarlet : m.violet));
    return n;
}

// ------------------------------------------------------------------ "Your team" (the Play page, from the player's save)
// The party read straight out of save/save_0/main (read only), re-implemented from the format as PKHeX documents it:
// the file XORed with a 0x7F-byte pad (its last 32 bytes a SHA-256, not checked), then blocks of u32 key + type
// (+ size) + data, each XORed by a xorshift32 stream seeded by its key. The party is block 0x3AA1A9AD: 6 slots of
// 0x158, each a Gen 9 Pokémon (0x148 bytes LCG-encrypted from the encryption constant and shuffled in 4 blocks of
// 0x50, then the party stats, level at 0x148).
struct PartyMon { int species, form, level; bool egg, shiny; std::string name; };
static std::vector<PartyMon> g_party;
static std::string g_party_path;
static time_t g_party_time = -1;  // (path + mtime of the active save/main it was read for)
static std::atomic<bool> g_party_dirty{false};  // worker-safe invalidation flag drained on UI thread
static void party_invalidate(void) {
    g_party.clear();
    g_party_path.clear();
    g_party_time = -1;
    g_controller_refresh_needed.store(true, std::memory_order_release);
}
static void party_mark_dirty(void) {
    g_party_dirty.store(true, std::memory_order_release);
    g_controller_refresh_needed.store(true, std::memory_order_release);
}
static void party_drain_dirty(void) {
    if (g_party_dirty.exchange(false, std::memory_order_acq_rel)) {
        party_invalidate();
    }
}

struct SaveXs {  // the blocks' xorshift32 stream: bytes LSB first, the state advanced popcount(key) times first
    uint32_t s;
    int c = 0;
    static uint32_t adv(uint32_t s) { s ^= s << 2; s ^= s >> 15; s ^= s << 13; return s; }
    explicit SaveXs(uint32_t key) : s(key) { for (int i = __builtin_popcount(key); i > 0; i--) s = adv(s); }
    uint8_t next(void) {
        uint8_t r = (uint8_t)(s >> (c * 8));
        if (c == 3) s = adv(s), c = 0;
        else c++;
        return r;
    }
    uint32_t next32(void) { uint32_t v = next(); v |= next() << 8; v |= next() << 16; return v | (uint32_t)next() << 24; }
};

static uint32_t rd32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static bool party_block(std::vector<uint8_t> &p, std::vector<uint8_t> &out) {
    static const uint8_t pad[0x7F] = {
        0xA0, 0x92, 0xD1, 0x06, 0x07, 0xDB, 0x32, 0xA1, 0xAE, 0x01, 0xF5, 0xC5, 0x1E, 0x84, 0x4F, 0xE3, 0x53, 0xCA, 0x37,
        0xF4, 0xA7, 0xB0, 0x4D, 0xA0, 0x18, 0xB7, 0xC2, 0x97, 0xDA, 0x5F, 0x53, 0x2B, 0x75, 0xFA, 0x48, 0x16, 0xF8, 0xD4,
        0x8A, 0x6F, 0x61, 0x05, 0xF4, 0xE2, 0xFD, 0x04, 0xB5, 0xA3, 0x0F, 0xFC, 0x44, 0x92, 0xCB, 0x32, 0xE6, 0x1B, 0xB9,
        0xB1, 0x2E, 0x01, 0xB0, 0x56, 0x53, 0x36, 0xD2, 0xD1, 0x50, 0x3D, 0xDE, 0x5B, 0x2E, 0x0E, 0x52, 0xFD, 0xDF, 0x2F,
        0x7B, 0xCA, 0x63, 0x50, 0xA4, 0x67, 0x5D, 0x23, 0x17, 0xC0, 0x52, 0xE1, 0xA6, 0x30, 0x7C, 0x2B, 0xB6, 0x70, 0x36,
        0x5B, 0x2A, 0x27, 0x69, 0x33, 0xF5, 0x63, 0x7B, 0x36, 0x3F, 0x26, 0x9B, 0xA3, 0xED, 0x7A, 0x53, 0x00, 0xA4, 0x48,
        0xB3, 0x50, 0x9E, 0x14, 0xA0, 0x52, 0xDE, 0x7E, 0x10, 0x2B, 0x1B, 0x77, 0x6E};
    static const int width[18] = {0, 0, 0, 1, 0, 0, 0, 0, 1, 2, 4, 8, 1, 2, 4, 8, 4, 8};  // (types 8..17: numbers)
    if (p.size() < 64) return false;
    size_t n = p.size() - 32;
    for (size_t i = 0; i < n; i++) p[i] ^= pad[i % 0x7F];
    for (size_t o = 0; o + 5 <= n;) {
        uint32_t key = rd32(&p[o]);
        o += 4;
        SaveXs x(key);
        uint8_t t = p[o++] ^ x.next();
        uint64_t size;
        if (t == 1 || t == 2) continue;  // (a bool: no data)
        if (t == 4) {  // an object
            if (o + 4 > n) return false;
            size = rd32(&p[o]) ^ x.next32(), o += 4;
        } else if (t == 5) {  // an array of numbers
            if (o + 5 > n) return false;
            uint32_t cnt = rd32(&p[o]) ^ x.next32();
            uint8_t sub = p[o + 4] ^ x.next();
            o += 5;
            if (sub >= 18 || !width[sub]) return false;
            size = (uint64_t)cnt * width[sub];
        } else if (t < 18 && width[t]) size = width[t];
        else return false;  // (a type this doesn't know: the rest can't be walked)
        if (o + size > n) return false;
        if (key == 0x3AA1A9AD) {
            out.resize(size);
            for (uint64_t i = 0; i < size; i++) out[i] = p[o + i] ^ x.next();
            return true;
        }
        o += size;
    }
    return false;
}

static void party_decrypt(uint8_t *d) {  // one slot's first 0x158 bytes, in place
    static const uint8_t pos[96] = {0, 1, 2, 3, 0, 1, 3, 2, 0, 2, 1, 3, 0, 3, 1, 2, 0, 2, 3, 1, 0, 3, 2, 1, 1, 0, 2, 3, 1, 0,
                                    3, 2, 2, 0, 1, 3, 3, 0, 1, 2, 2, 0, 3, 1, 3, 0, 2, 1, 1, 2, 0, 3, 1, 3, 0, 2, 2, 1, 0, 3,
                                    3, 1, 0, 2, 2, 3, 0, 1, 3, 2, 0, 1, 1, 2, 3, 0, 1, 3, 2, 0, 2, 1, 3, 0, 3, 1, 2, 0, 2, 3,
                                    1, 0, 3, 2, 1, 0};
    uint32_t ec = rd32(d), seed = ec;
    for (int i = 8; i < 0x158; i += 2) {
        if (i == 0x148) seed = ec;  // (the party stats: their own run from the same seed)
        seed = 0x41C64E6D * seed + 0x6073;
        uint16_t v = (uint16_t)(d[i] | d[i + 1] << 8) ^ (uint16_t)(seed >> 16);
        d[i] = (uint8_t)v, d[i + 1] = (uint8_t)(v >> 8);
    }
    uint8_t src[0x140];
    memcpy(src, d + 8, sizeof src);
    int sv = (int)((ec >> 13) & 31) % 24;
    for (int b = 0; b < 4; b++) memcpy(d + 8 + 0x50 * b, src + 0x50 * pos[sv * 4 + b], 0x50);
}

static time_t file_mtime(const std::string &path) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 ? st.st_mtime : 0;
}

// Scarlet / Violet number the Gen 9 species their own way (917 - 1025: 960 is Squawkabilly, Wiglett in the
// National Dex), in their saves and in their model catalog. PartyMon.species is always the National Dex number, as the
// Pokémon page's (PKHeX) are: what comes from the game goes through this (PKHeX's SpeciesConverter.GetNational9).
static int party_national(int internal) {
    static const short gen9[109] = {  // 917 ... 1025
        982, 917, 918, 919, 920, 953, 954, 971, 972, 955, 956, 981, 960, 961, 977, 976, 963, 964, 928, 929, 930,
        951, 952, 938, 939, 965, 966, 968, 924, 925, 974, 975, 996, 997, 998, 978, 967, 921, 922, 923, 940, 941,
        962, 931, 973, 950, 932, 933, 934, 969, 970, 944, 945, 926, 927, 942, 943, 946, 947, 999, 1000, 984, 986,
        1009, 989, 985, 987, 988, 1005, 990, 1010, 994, 992, 993, 995, 991, 1006, 1003, 1002, 1001, 1004, 1007,
        1008, 957, 958, 959, 935, 936, 937, 948, 949, 983, 980, 979, 1017, 1011, 1019, 1014, 1015, 1016, 1020, 1021,
        1023, 1022, 1024, 1025, 1018, 1012, 1013};
    return internal >= 917 && internal <= 1025 ? gen9[internal - 917] : internal;
}

static int party_model(int species);
static void party_load(const std::string &main_path, time_t mtime) {
    g_party.clear();
    g_party_path = main_path;
    g_party_time = mtime;
    FILE *f = fopen(main_path.c_str(), "rb");
    if (!f) return;
    std::vector<uint8_t> p, blk;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size > 0 && size < (64 << 20)) {
        p.resize(size);
        if (fread(p.data(), 1, size, f) != (size_t)size) p.clear();
    }
    fclose(f);
    if (!party_block(p, blk)) {
        if (!p.empty()) log_err("[launcher] team: no party in %s\n", main_path.c_str());
        return;
    }
    for (size_t i = 0; i + 0x158 <= blk.size() && i < 6 * 0x158; i += 0x158) {
        uint8_t d[0x158];
        memcpy(d, &blk[i], sizeof d);
        if (!rd32(d)) continue;  // (an empty slot)
        party_decrypt(d);
        PartyMon m;
        m.species = party_national(d[8] | d[9] << 8), m.form = d[0x24], m.level = d[0x148];
        m.egg = rd32(d + 0x8C) >> 30 & 1;
        uint32_t pid = rd32(d + 0x1C), id = rd32(d + 0x0C);
        m.shiny = ((pid >> 16) ^ (pid & 0xFFFF) ^ (id >> 16) ^ (id & 0xFFFF)) < 16;
        for (int k = 0; k < 13; k++) {  // the nickname (the species' name when not nicknamed), UTF-16 -> UTF-8
            unsigned c = d[0x58 + 2 * k] | d[0x59 + 2 * k] << 8;
            if (!c) break;
            if (c < 0x80) m.name += (char)c;
            else if (c < 0x800) m.name += (char)(0xC0 | c >> 6), m.name += (char)(0x80 | (c & 63));
            else m.name += (char)(0xE0 | c >> 12), m.name += (char)(0x80 | (c >> 6 & 63)), m.name += (char)(0x80 | (c & 63));
        }
        if (m.species <= 0 || m.species > 1025 || m.level > 100) continue;  // (not a Pokémon: a format this misreads)
        g_party.push_back(m);
    }
    log_err("[launcher] team: %d in the party\n", (int)g_party.size());
    for (auto &m : g_party)  // (what each card's icon is looked up by: party_icon)
        log_err("[launcher]   %s: species %d form %d model %d%s, level %d\n", m.egg ? "egg" : m.name.c_str(), m.species,
                m.form, party_model(m.species), m.shiny ? " shiny" : "", m.level);
}

// The icons: the game's own (pm<model>_<form>_<region>_00_<0|1>, 0 normal / 1 shiny), drawn from the player's romfs.bin into
// cache/party_icons/ by zaprompts --party-icons (tools/za/prompt_textures.py: ~10 s, in the background, once; never
// shipped). The model numbers are the National Dex ones up to Gen 5 and the game's own after that: Kalos in X / Y's
// development order, the later ones in theirs (matched by eye to the game's icons).
#define PARTY_ICONS "cache/party_icons"
static int party_model(int species) {
    static const short kalos[72] = {  // 650 Chespin ... 721 Volcanion
        720, 721, 722, 717, 718, 719, 723, 724, 725, 711, 712, 753, 754, 755, 706, 707, 708, 704, 705, 713, 714, 715, 728, 729,
        752, 730, 701, 733, 734, 744, 745, 746, 758, 759, 742, 743, 726, 727, 747, 748, 709, 710, 756, 757, 731, 732, 737, 738,
        739, 740, 767, 761, 741, 766, 763, 764, 765, 760, 702, 703, 735, 736, 749, 751, 716, 762, 768, 769, 770, 772, 774, 773};
    static const short later[][2] = {
        {739, 859}, {740, 860}, {767, 866}, {768, 867}, {769, 822}, {770, 823}, {778, 819}, {780, 856}, {801, 882},
        {802, 883}, {807, 888}, {808, 891}, {809, 892}, {821, 918}, {822, 919}, {823, 920}, {827, 901}, {828, 902},
        {848, 921}, {849, 922}, {850, 923}, {851, 923}, {852, 964}, {853, 965}, {876, 942}, {877, 941}, {920, 1025},
        {926, 1074}, {927, 1075}, {931, 1064}, {932, 1067}, {933, 1068}, {934, 1069}, {935, 1107}, {936, 1108},
        {937, 1109}, {942, 1076}, {943, 1077}, {951, 1042}, {952, 1043}, {957, 1104}, {958, 1105}, {959, 1106},
        {965, 1046}, {966, 1047}, {967, 1057}, {969, 1070}, {970, 1071}, {971, 1028}, {972, 1029}, {973, 1065},
        {977, 1035}, {978, 1056}, {979, 1114}, {996, 1053}, {997, 1054}, {998, 1055}, {999, 1080}, {1000, 1081}};
    if (species < 650) return species;
    if (species <= 721) return kalos[species - 650];
    for (auto &l : later)
        if (l[0] == species) return l[1];
    return -1;
}

struct PartySpeciesEntry { int species, form, model, mform, region; };
static std::vector<PartySpeciesEntry> g_party_species_map;
static bool g_party_species_map_loaded;
static void party_species_map_load(void) {
    if (g_party_species_map_loaded) return;
    g_party_species_map_loaded = true;
    g_party_species_map.clear();
    FILE *f = fopen(PARTY_ICONS "/species_map.txt", "rb");
    if (!f) return;
    char line[96];
    while (fgets(line, sizeof line, f)) {
        int sp = 0, fm = 0, mdl = 0, mfm = 0, reg = 0;  // (no region: a file from before v3, until it's made again)
        if (sscanf(line, "%d %d %d %d %d", &sp, &fm, &mdl, &mfm, &reg) < 4) continue;
        g_party_species_map.push_back({party_national(sp), fm, mdl, mfm, reg});  // (the catalog has the game's own numbers)
    }
    fclose(f);
}
static bool party_resolve_icon_model(int species, int form, int *out_model, int *out_form, int *out_region) {
    party_species_map_load();
    *out_region = 0;
    for (const auto &e : g_party_species_map) {
        if (e.species == species && e.form == form) {
            *out_model = e.model;
            *out_form = e.mform;
            *out_region = e.region;
            return true;
        }
    }
    if (form != 0) {
        for (const auto &e : g_party_species_map) {
            if (e.species == species && e.form == 0) {
                *out_model = e.model;
                *out_form = form;
                return true;
            }
        }
    }
    int m = party_model(species);
    if (m >= 0) {
        *out_model = m;
        *out_form = form;
        return true;
    }
    return false;
}

static PlatProc g_party_icons_proc;
// What the start screen says under the team when there are no icons (issue #216: a player saw only the drawn balls, and
// nothing told why). Set by the kick and the drain below, on the UI thread.
enum { PARTY_ICONS_OK, PARTY_ICONS_MAKING, PARTY_ICONS_NO_FILES, PARTY_ICONS_NO_TOOL, PARTY_ICONS_FAILED };
static int g_party_icons_state = PARTY_ICONS_OK;
static int g_party_icons_exit;           // (PARTY_ICONS_FAILED: zaprompts' exit code, 0 = it didn't start or not known)
static std::string g_party_icons_stamp;  // (what the running zaprompts was started for: party_icons_stamp)
static std::vector<std::string> g_party_icons_roots;  // (the game roots settled in this run: each is tried once)
static void party_icons_clear(void);
// This version and these game files: failures are counted for them alone, so an update or a new setup tries again. (Until
// v0.27.0 a plain number, never cleared: three failures, or three starts closed too early, and there were no icons ever)
static std::string party_icons_stamp(const std::string &romfs) {
    struct stat sb;
    char v[96];
    if (stat((is_dir(romfs) ? romfs + "/arc/data.trpfs" : romfs).c_str(), &sb)) sb.st_size = 0, sb.st_mtime = 0;
    snprintf(v, sizeof v, "%s/%lld/%lld", LARECOMP_VERSION, (long long)sb.st_size, (long long)sb.st_mtime);
    return v;
}
static int party_icons_tries(const std::string &stamp) {
    char v[96] = "";
    int tries = 0;
    FILE *f = fopen(PARTY_ICONS ".v3.tried", "rb");
    if (!f) return 0;
    bool ok = fscanf(f, "%d %95s", &tries, v) == 2 && stamp == v;
    fclose(f);
    return ok ? tries : 0;
}
static void party_icons_failed(int exit_code) {
    int tries = party_icons_tries(g_party_icons_stamp) + 1;
    if (FILE *f = fopen(PARTY_ICONS ".v3.tried", "wb")) fprintf(f, "%d %s", tries, g_party_icons_stamp.c_str()), fclose(f);
    char last[300] = "", line[300];  // (its last words into our log, the file players send)
    if (FILE *f = fopen(PARTY_ICONS ".log", "rb")) {
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (line[0]) memcpy(last, line, sizeof last);
        }
        fclose(f);
    }
    log_err("[launcher] team icons: not made (zaprompts exit %d, try %d): %s\n", exit_code, tries, last);
    g_party_icons_state = PARTY_ICONS_FAILED, g_party_icons_exit = exit_code;
}
static void party_icons_kick_for(const std::string &root) {  // made when missing (3 failures: cache/party_icons.v3.tried)
    char tool[1100];
    if (root.empty() || g_party_icons_proc) return;
    for (auto &r : g_party_icons_roots)  // (once per game root, only after prerequisites are present or icons already exist)
        if (r == root) return;
    if (file_exists(PARTY_ICONS "/.made.v3")) {
        g_party_icons_roots.push_back(root);
        g_party_icons_state = PARTY_ICONS_OK;
        return;
    }
    // (the game's data: the RomFS image the setup makes, else a romfs/ folder extracted by the player)
    std::string romfs = file_exists(root + "/romfs.bin") ? root + "/romfs.bin" : root + "/romfs";
    if (!file_exists(romfs + (is_dir(romfs) ? "/arc/data.trpfs" : ""))) {
        g_party_icons_state = PARTY_ICONS_NO_FILES;
        return;
    }
    if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        g_party_icons_state = PARTY_ICONS_NO_TOOL;  // (an antivirus took it, or an incomplete copy)
        return;
    }
    g_party_icons_roots.push_back(root);
    g_party_icons_stamp = party_icons_stamp(romfs);
    if (party_icons_tries(g_party_icons_stamp) >= 3) {
        g_party_icons_state = PARTY_ICONS_FAILED, g_party_icons_exit = 0;
        log_err("[launcher] team icons: failed 3 times before, not tried again (Try again on Home does)\n");
        return;
    }
    mkdir("cache", 0755);
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--party-icons", PARTY_ICONS, NULL};
    g_party_icons_proc = plat_spawn(argv, PARTY_ICONS ".log", false);
    if (!g_party_icons_proc) {
        party_icons_failed(0);
        return;
    }
    g_party_icons_state = PARTY_ICONS_MAKING;
    log_err("[launcher] team icons: being made (" PARTY_ICONS ".log)\n");
}
// Once a frame, between frames: zaprompts ended? Only a failure is counted: closing the start screen ends it too (Windows'
// job object), and that says nothing about the next try.
static void party_icons_drain(void) {
    int r = g_party_icons_proc ? plat_proc_wait(g_party_icons_proc, false) : -1;
    if (r < 0) return;
    g_party_icons_proc = 0;
    if (r == 0) g_party_icons_state = PARTY_ICONS_OK;
    else party_icons_failed(r);
    party_icons_clear();  // (made: looked for again)
    g_party_species_map_loaded = false;
}
static void party_icons_retry(void) {  // (Home's "Try again")
    if (g_party_icons_proc) return;
    remove(PARTY_ICONS ".v3.tried");
    g_party_icons_roots.clear();
    g_party_icons_state = PARTY_ICONS_OK;
}
static void party_icons_kick(void) { party_icons_kick_for(g_root); }

// The Tera Raid Shiny Cheat's encounter tables (runtime/hle/sv_tera_raid_shiny.c): drawn from the player's romfs.bin
// into cache/sv_raid_tables.txt by zaprompts --raid-tables (tools/za/sv_raid_tables.py: a few seconds, in the
// background; never shipped). Made when the option is on and the file is missing (3 tries).
#define RAID_TABLES "cache/sv_raid_tables.txt"
static PlatProc g_raid_tables_proc;
static void raid_tables_kick(void) {
    static std::string last_root;  // (once per game root)
    char tool[1100];
    if (!g_settings.sv_tera_raid_shiny || last_root == g_root) return;
    std::string romfs = file_exists(g_root + "/romfs.bin") ? g_root + "/romfs.bin" : g_root + "/romfs";
    if (file_exists(RAID_TABLES) || !file_exists(romfs + (is_dir(romfs) ? "/arc/data.trpfs" : "")) ||
        !rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool))
        return;
    last_root = g_root;
    int tries = 0;
    if (FILE *f = fopen(RAID_TABLES ".tried", "rb")) tries = fscanf(f, "%d", &tries) == 1 ? tries : 0, fclose(f);
    if (tries >= 3) return;
    mkdir("cache", 0755);
    if (FILE *f = fopen(RAID_TABLES ".tried", "wb")) fprintf(f, "%d", tries + 1), fclose(f);
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--raid-tables", RAID_TABLES, NULL};
    g_raid_tables_proc = plat_spawn(argv, RAID_TABLES ".log", false);
    log_err("[launcher] raid tables: %s\n", g_raid_tables_proc ? "being made (" RAID_TABLES ".log)" : "zaprompts didn't start");
}

// The F1 menu's font: the game's own (FOT-RodinNTLG Pro), taken from the player's romfs.bin into cache/menu_font/ by
// zaprompts --menu-font (~12 s, in the background; never shipped). Made when missing (3 tries); without it the menu keeps
// Baloo 2 (ui/menu.mm fonts_load, which takes it up as soon as it is there).
#define MENU_FONT "cache/menu_font"
static PlatProc g_menu_font_proc;
static void menu_font_kick(void) {
    static std::string last_root;  // (once per game root)
    char tool[1100];
    if (last_root == g_root) return;
    std::string romfs = file_exists(g_root + "/romfs.bin") ? g_root + "/romfs.bin" : g_root + "/romfs";
    if (file_exists(MENU_FONT "/title.otf") && file_exists(MENU_FONT "/text.otf")) return;
    if (!file_exists(romfs + (is_dir(romfs) ? "/arc/data.trpfs" : "")) ||
        !rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool))
        return;
    last_root = g_root;
    int tries = 0;
    if (FILE *f = fopen(MENU_FONT ".tried", "rb")) tries = fscanf(f, "%d", &tries) == 1 ? tries : 0, fclose(f);
    if (tries >= 3) return;
    mkdir("cache", 0755);
    if (FILE *f = fopen(MENU_FONT ".tried", "wb")) fprintf(f, "%d", tries + 1), fclose(f);
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--menu-font", MENU_FONT, NULL};
    g_menu_font_proc = plat_spawn(argv, MENU_FONT ".log", false);
    log_err("[launcher] menu font: %s\n", g_menu_font_proc ? "being made (" MENU_FONT ".log)" : "zaprompts didn't start");
}

// The items' icons, for the cheats and what the Pokémon hold: all the bag's (item_<number>), the same way, into
// cache/item_icons/<number>.png (~20 MB, about ten seconds). ITEM_ICONS_SET is what .made then says: an older version made
// the cheats' alone.
#define ITEM_ICONS "cache/item_icons"
#define ITEM_ICONS_SET "all"
static PlatProc g_item_icons_proc;
static std::vector<std::pair<int, uint64_t>> g_item_icons;  // (item -> texture, 0 = none: emptied when made)
static void item_icons_kick_for(const std::string &root) {
    static std::string last_root;
    if (root.empty() || g_item_icons_proc || last_root == root) return;
    char made[8] = "", tool[1100];
    if (FILE *f = fopen(ITEM_ICONS "/.made", "rb")) {
        if (!fgets(made, sizeof made, f)) made[0] = 0;
        fclose(f);
    }
    if (!strcmp(made, ITEM_ICONS_SET)) { last_root = root; return; }
    std::string romfs = file_exists(root + "/romfs.bin") ? root + "/romfs.bin" : root + "/romfs";
    if (!file_exists(romfs + (is_dir(romfs) ? "/arc/data.trpfs" : "")) ||
        !rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool))
        return;
    last_root = root;  // (once a run of the start screen: a failure isn't tried again until the next)
    mkdir("cache", 0755);
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--item-icons", ITEM_ICONS, "--items", ITEM_ICONS_SET, NULL};
    g_item_icons_proc = plat_spawn(argv, ITEM_ICONS ".log", false);
    log_err("[launcher] item icons: %s\n", g_item_icons_proc ? "being made (" ITEM_ICONS ".log)" : "zaprompts didn't start");
}

// The Pokédex units option (settings units, runtime/services/fs.c units_layer): the heights / weights in the other unit
// system, drawn from the player's romfs.bin into cache/zukan_units/ by zaprompts --zukan-units (tools/za/sv_zukan_units.py:
// a few seconds, in the background; never shipped). Made once whatever the option says, so turning it on in the F1 menu
// works from the next start without another wait (3 tries).
#define ZUKAN_UNITS "cache/zukan_units"
static PlatProc g_zukan_units_proc;
static void zukan_units_kick(void) {
    static std::string last_root;  // (once per game root)
    char tool[1100];
    if (last_root == g_root) return;
    std::string romfs = file_exists(g_root + "/romfs.bin") ? g_root + "/romfs.bin" : g_root + "/romfs";
    if (file_exists(ZUKAN_UNITS "/.made") || !file_exists(romfs + (is_dir(romfs) ? "/arc/data.trpfs" : "")) ||
        !rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool))
        return;
    last_root = g_root;
    int tries = 0;
    if (FILE *f = fopen(ZUKAN_UNITS ".tried", "rb")) tries = fscanf(f, "%d", &tries) == 1 ? tries : 0, fclose(f);
    if (tries >= 3) return;
    mkdir("cache", 0755);
    if (FILE *f = fopen(ZUKAN_UNITS ".tried", "wb")) fprintf(f, "%d", tries + 1), fclose(f);
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--zukan-units", ZUKAN_UNITS, NULL};
    g_zukan_units_proc = plat_spawn(argv, ZUKAN_UNITS ".log", false);
    log_err("[launcher] Pokédex units: %s\n", g_zukan_units_proc ? "being made (" ZUKAN_UNITS ".log)" : "zaprompts didn't start");
}

// The Battle Tower's files (runtime/hle/sv_battle_tower.c): the game's trainer table and the teams' pool, drawn from the
// player's romfs.bin into cache/battle_tower/<game>/ by zaprompts --battle-tower (tools/za/sv_battle_tower.py: a few
// seconds, in the background; never shipped). Made once whatever the option says, as the units above; again when this
// version makes them otherwise, or when the player's own sets (battle_tower_teams.txt) change (3 tries each).
#define TOWER_TEAMS "battle_tower_teams.txt"
static PlatProc g_battle_tower_proc;
static void battle_tower_kick(void) {
    static std::string last_root;  // (once per game root)
    char tool[1100];
    if (last_root == g_root) return;
    std::string romfs = file_exists(g_root + "/romfs.bin") ? g_root + "/romfs.bin" : g_root + "/romfs";
    std::string slot = active_slot_name(), out = std::string(TOWER_DIR "/") + slot;
    if (!file_exists(romfs + (is_dir(romfs) ? "/arc/data.trpfs" : "")) ||
        !rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool))
        return;
    last_root = g_root;
    // (what it was made from: this version, and the player's file's size and date)
    struct stat sb;
    bool own = !stat(TOWER_TEAMS, &sb);
    char want[96], got[96] = "";
    snprintf(want, sizeof want, "%d-%lld-%lld", TOWER_VERSION, own ? (long long)sb.st_size : 0LL, own ? (long long)sb.st_mtime : 0LL);
    int tries = 0;
    if (FILE *f = fopen((out + ".tried").c_str(), "rb")) {
        if (fscanf(f, "%95s %d", got, &tries) != 2) tries = 0;
        fclose(f);
    }
    bool same = !strcmp(got, want);
    if (same && (file_exists(out + "/.made") || tries >= 3)) return;
    mkdir("cache", 0755), mkdir(TOWER_DIR, 0755);
    if (FILE *f = fopen((out + ".tried").c_str(), "wb")) fprintf(f, "%s %d", want, same ? tries + 1 : 1), fclose(f);
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--battle-tower", out.c_str(), own ? "--tower-teams" : NULL, TOWER_TEAMS, NULL};
    g_battle_tower_proc = plat_spawn(argv, (out + ".log").c_str(), false);
    log_err("[launcher] Battle Tower: %s\n", g_battle_tower_proc ? "being made" : "zaprompts didn't start");
}

// The other version's legendary (the Enhancements page; runtime/hle/sv_opposite_legendary.c): the scene it stands in, drawn
// from the player's romfs.bin into cache/opposite_legendary/<game>/ by zaprompts --opposite-legendary (a second or two, in
// the background; never shipped). Only while it is chosen, and again if the file is damaged. Once per game and run: one that
// fails is said on the page. Called every frame.
static launcher::LauncherAppState::ScenePrep opposite_scene_kick(int game, bool chosen) {
    using Prep = launcher::LauncherAppState::ScenePrep;
    static struct { PlatProc proc; Prep prep; std::string root; } g[launcher::kGameSlotCount];
    auto &s = g[game];
    std::string slot = active_slot_name(), dir = std::string(SV_OPPOSITE_DIR "/") + slot;
    if (s.proc) {
        int r = plat_proc_wait(s.proc, false);
        if (r < 0) return s.prep;
        s.proc = NULL;
        s.prep = sv_opposite_scene_made(slot.c_str()) == SV_OPPOSITE_MADE ? Prep::Ready : Prep::Failed;
        log_err("[launcher] the other version's legendary: %s (%d)\n", s.prep == Prep::Ready ? "made" : "NOT made, see its .log", r);
    }
    if (!chosen || s.root == g_root) return s.prep;
    s.root = g_root;
    s.prep = Prep::Ready;
    if (sv_opposite_scene_made(slot.c_str()) == SV_OPPOSITE_MADE) return s.prep;
    char tool[1100];
    std::string romfs = file_exists(g_root + "/romfs.bin") ? g_root + "/romfs.bin" : g_root + "/romfs";
    s.prep = Prep::Failed;
    if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        log_err("[launcher] the other version's legendary: no zaprompts here\n");
        return s.prep;
    }
    mkdir("cache", 0755), mkdir(SV_OPPOSITE_DIR, 0755);
    const char *argv[] = {tool, "--romfs", romfs.c_str(), "--opposite-legendary", dir.c_str(), slot.c_str(), NULL};
    s.proc = plat_spawn(argv, (dir + ".log").c_str(), false);
    if (s.proc) s.prep = Prep::Making;
    log_err("[launcher] the other version's legendary: %s\n", s.proc ? "being made" : "zaprompts didn't start");
    return s.prep;
}

static launcher::LauncherAppState::ScenePrep opposite_scene_step(launcher::LauncherController &controller) {
    const int i = launcher::slot_index(controller.state().active_game);
    bool chosen = false;
    for (const auto &item : controller.state().resolved_profile[i].items)
        if (item.effective && item.descriptor.id == launcher::kOppositeLegendaryId) chosen = true;
    auto prep = opposite_scene_kick(i, chosen);
    controller.set_opposite_scene(controller.state().active_game, prep);
    return prep;
}

// Hisuian Pokémon (the Enhancements page; runtime/hle/sv_hisui_forms.c): the encounter table with their rows, made from the
// player's romfs.bin into cache/hisui_forms/ by zaprompts --hisui-forms, as the scene above. One table for both games. Once
// per game folder and run. Called every frame.
static launcher::LauncherAppState::ScenePrep hisui_table_step(launcher::LauncherController &controller) {
    using Prep = launcher::LauncherAppState::ScenePrep;
    static PlatProc proc;
    static Prep prep;
    static std::string root;
    const int i = launcher::slot_index(controller.state().active_game);
    bool chosen = false;
    for (const auto &item : controller.state().resolved_profile[i].items)
        if (item.effective && item.descriptor.id == launcher::kHisuiFormsId) chosen = true;
    if (proc) {
        int r = plat_proc_wait(proc, false);
        if (r >= 0) {
            proc = NULL;
            prep = sv_hisui_table_made() == SV_HISUI_MADE ? Prep::Ready : Prep::Failed;
            log_err("[launcher] Hisuian Pokémon: %s (%d)\n", prep == Prep::Ready ? "made" : "NOT made, see its .log", r);
        }
    } else if (chosen && root != g_root) {
        root = g_root;
        prep = Prep::Ready;
        if (sv_hisui_table_made() != SV_HISUI_MADE) {
            char tool[1100];
            std::string romfs = file_exists(g_root + "/romfs.bin") ? g_root + "/romfs.bin" : g_root + "/romfs";
            prep = Prep::Failed;
            if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool))
                log_err("[launcher] Hisuian Pokémon: no zaprompts here\n");
            else {
                mkdir("cache", 0755), mkdir(SV_HISUI_DIR, 0755);
                const char *argv[] = {tool, "--romfs", romfs.c_str(), "--hisui-forms", SV_HISUI_DIR, NULL};
                proc = plat_spawn(argv, SV_HISUI_DIR ".log", false);
                if (proc) prep = Prep::Making;
                log_err("[launcher] Hisuian Pokémon: %s\n", proc ? "being made" : "zaprompts didn't start");
            }
        }
    }
    controller.set_hisui_table(controller.state().active_game, prep);
    return prep;
}

// The randomizer of wild Pokémon (Tools > Randomizer; runtime/hle/sv_spawn_random.c): the base stats and companions it
// reads, made from the player's romfs.bin into cache/spawn_random/ by zaprompts --spawn-random, as the table above. Once
// per game folder and run. Called every frame.
static launcher::LauncherAppState::ScenePrep spawn_data_step(launcher::LauncherController &controller) {
    using Prep = launcher::LauncherAppState::ScenePrep;
    static PlatProc proc;
    static Prep prep;
    static std::string root;
    static bool chosen;
    static unsigned looks;
    if (looks++ % 30 == 0) chosen = sv_spawn_on();  // (a file: not every frame)
    if (proc) {
        int r = plat_proc_wait(proc, false);
        if (r >= 0) {
            proc = NULL;
            prep = file_exists(SV_SPAWN_RANDOM_DATA) ? Prep::Ready : Prep::Failed;
            log_err("[launcher] spawn randomizer: %s (%d)\n", prep == Prep::Ready ? "made" : "NOT made, see its .log", r);
        }
    } else if (chosen && root != g_root) {
        root = g_root;
        prep = Prep::Ready;
        if (!file_exists(SV_SPAWN_RANDOM_DATA)) {
            char tool[1100];
            std::string romfs = file_exists(g_root + "/romfs.bin") ? g_root + "/romfs.bin" : g_root + "/romfs";
            prep = Prep::Failed;
            if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool))
                log_err("[launcher] spawn randomizer: no zaprompts here\n");
            else {
                mkdir("cache", 0755), mkdir(SV_SPAWN_RANDOM_DIR, 0755);
                const char *argv[] = {tool, "--romfs", romfs.c_str(), "--spawn-random", SV_SPAWN_RANDOM_DIR, NULL};
                proc = plat_spawn(argv, SV_SPAWN_RANDOM_DIR ".log", false);
                if (proc) prep = Prep::Making;
                log_err("[launcher] spawn randomizer: %s\n", proc ? "being made" : "zaprompts didn't start");
            }
        }
    }
    controller.set_spawn_data(controller.state().active_game, prep);
    return prep;
}

// The sparkle over a wild shiny (F1 > Cheats; runtime/hle/sv_shiny_sparkle.c): its templates, made from the player's
// romfs.bin into cache/shiny_sparkle/ by zaprompts --shiny-sparkle, with the option on or off (the menu turns it on in
// game). Once per game folder and run. Called every frame.
static void shiny_sparkle_step(void) {
    static PlatProc proc;
    static std::string root;
    if (proc) {
        int r = plat_proc_wait(proc, false);
        if (r >= 0) {
            proc = NULL;
            log_err("[launcher] shiny sparkle: %s (%d)\n", sv_sparkle_made() ? "made" : "NOT made, see its .log", r);
        }
    } else if (root != g_root) {
        const bool packed = file_exists(g_root + "/romfs.bin");
        if (!packed && !file_exists(g_root + "/romfs/arc/data.trpfs")) return;  // (no game there yet)
        root = g_root;
        if (sv_sparkle_made()) return;
        char tool[1100];
        std::string romfs = g_root + (packed ? "/romfs.bin" : "/romfs");
        if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
            log_err("[launcher] shiny sparkle: no zaprompts here\n");
            return;
        }
        mkdir("cache", 0755), mkdir(SV_SPARKLE_DIR, 0755);
        const char *argv[] = {tool, "--romfs", romfs.c_str(), "--shiny-sparkle", SV_SPARKLE_DIR, NULL};
        proc = plat_spawn(argv, SV_SPARKLE_DIR ".log", false);
        log_err("[launcher] shiny sparkle: %s\n", proc ? "being made" : "zaprompts didn't start");
    }
}

// Wild Pokémon from farther away (F1 > Graphics; runtime/hle/sv_spawn_distance.c): its tables, made from the player's
// romfs.bin into cache/spawn_distance/ by zaprompts --spawn-distance, whatever the option (the menu sets it in game).
// Once per game folder and run. Called every frame.
static void spawn_distance_step(void) {
    static PlatProc proc;
    static std::string root;
    if (proc) {
        int r = plat_proc_wait(proc, false);
        if (r >= 0) {
            proc = NULL;
            log_err("[launcher] spawn distance: %s (%d)\n", sv_spawn_made() ? "made" : "NOT made, see its .log", r);
        }
    } else if (root != g_root) {
        const bool packed = file_exists(g_root + "/romfs.bin");
        if (!packed && !file_exists(g_root + "/romfs/arc/data.trpfs")) return;  // (no game there yet)
        root = g_root;
        if (sv_spawn_made()) return;
        char tool[1100];
        std::string romfs = g_root + (packed ? "/romfs.bin" : "/romfs");
        if (!rt_resource("zaprompts/zaprompts" PLAT_EXE_SUFFIX, "build/helper/zaprompts/zaprompts" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
            log_err("[launcher] spawn distance: no zaprompts here\n");
            return;
        }
        mkdir("cache", 0755), mkdir(SV_SPAWN_DIR, 0755);
        const char *argv[] = {tool, "--romfs", romfs.c_str(), "--spawn-distance", SV_SPAWN_DIR, NULL};
        proc = plat_spawn(argv, SV_SPAWN_DIR ".log", false);
        log_err("[launcher] spawn distance: %s\n", proc ? "being made" : "zaprompts didn't start");
    }
}

static uint64_t party_texture(const void *rgba, int w, int h) {
    return launcher::backend_ui_texture_create_rgba(rgba, w, h);
}

static void item_icons_clear(void) {
    for (auto &l : g_item_icons)
        if (l.second) launcher::backend_ui_texture_destroy(l.second);
    g_item_icons.clear();
}
static uint64_t item_icon(int item) {  // 0: none (yet)
    for (auto &l : g_item_icons)
        if (l.first == item) return l.second;
    uint64_t tex = 0;
    const std::string name = ITEM_ICONS "/" + std::to_string(item) + ".png";
    if (SDL_Surface *s0 = file_exists(name) ? SDL_LoadPNG(name.c_str()) : NULL) {
        if (SDL_Surface *s = SDL_ConvertSurface(s0, SDL_PIXELFORMAT_ABGR8888)) {  // (R, G, B, A bytes)
            std::vector<uint8_t> px((size_t)s->w * s->h * 4);
            for (int y = 0; y < s->h; y++) memcpy(&px[(size_t)y * s->w * 4], (uint8_t *)s->pixels + (size_t)y * s->pitch, (size_t)s->w * 4);
            tex = party_texture(px.data(), s->w, s->h);
            SDL_DestroySurface(s);
        }
        SDL_DestroySurface(s0);
    }
    g_item_icons.push_back({item, tex});
    return tex;
}

static std::vector<std::pair<std::string, uint64_t>> g_party_icons;  // (mon -> texture, 0 = none: emptied when made)
static void party_icons_clear(void) {
    for (auto &l : g_party_icons) {
        if (l.second) launcher::backend_ui_texture_destroy(l.second);
    }
    g_party_icons.clear();
}
static uint64_t party_icon(const PartyMon &m) {  // 0: none (yet)
    int model = 0, mform = 0, region = 0;
    if (!m.egg && !party_resolve_icon_model(m.species, m.form, &model, &mform, &region)) return 0;
    char name[64];
    snprintf(name, sizeof name, "%d/%d/%d/%d/%d", model, mform, region, m.form, m.shiny);
    std::string key = name;
    for (auto &l : g_party_icons)
        if (l.first == key) return l.second;
    // the form's own icon (catalog form, raw form number, or 11 + it for species whose base form is 11: Vivillon, Furfrou...),
    // else the base form's; the shiny one, else the normal one. An all-grey icon is the game's own placeholder ball (no art
    // for that shiny form: Zygarde's 14 / 15, a grey ball on a shiny Zygarde's card): the next one is used instead. A
    // regional form's (Alola 11, Galar 31, Hisui 41, Paldea 51) come first, shiny or not: the others are another form's
    uint64_t tex = 0;
    int forms[5] = {m.egg ? 0 : mform, m.egg ? 0 : m.form, m.egg ? 0 : 11 + m.form, 0, 11};
    int shiny = m.shiny && !m.egg ? 1 : 0;
    for (int k = region ? 0 : 2; k < 4 && !tex; k++) {  // (its region's shiny, normal; then the plain shiny, normal)
        int sh = !(k & 1), reg = k < 2 ? region : 0;
        if (sh && !shiny) continue;
        for (int fi = 0; fi < (reg ? 1 : 5); fi++) {
            int form = forms[fi];
            bool dup = false;
            for (int pj = 0; pj < fi && !dup; pj++) dup = forms[pj] == form;
            if (dup) continue;
            snprintf(name, sizeof name, PARTY_ICONS "/pm%04d_%02d_%02d_00_%d.png", model, form, reg, sh);
            SDL_Surface *s0 = file_exists(name) ? SDL_LoadPNG(name) : NULL;
            if (!s0) continue;
            if (SDL_Surface *s = SDL_ConvertSurface(s0, SDL_PIXELFORMAT_ABGR8888)) {  // (R, G, B, A bytes)
                std::vector<uint8_t> px((size_t)s->w * s->h * 4);
                for (int y = 0; y < s->h; y++) memcpy(&px[(size_t)y * s->w * 4], (uint8_t *)s->pixels + (size_t)y * s->pitch, (size_t)s->w * 4);
                bool grey = true;
                for (size_t i = 0; i < px.size() && grey; i += 4)
                    grey = px[i + 3] < 16 || (px[i] == px[i + 1] && px[i + 1] == px[i + 2]);
                if (!grey) tex = party_texture(px.data(), s->w, s->h);
                SDL_DestroySurface(s);
            }
            SDL_DestroySurface(s0);
            if (tex) break;
        }
    }
    g_party_icons.push_back({key, tex});
    return tex;
}

// the panel: up to six cards (icon, name, level) - or an empty state when the active game's save has no party
// (looked for again every few seconds: the Play page asks every frame)
static const std::vector<std::string> &ryujinx_dlc_cached(const char *slot) {
    static std::vector<std::string> found;
    static std::string for_slot;
    static Uint64 at;
    if (for_slot != slot || SDL_GetTicks() - at > 5000) {
        size_t had = for_slot == slot ? found.size() : (size_t)-1;
        found = ryujinx_dlc(slot), for_slot = slot, at = SDL_GetTicks();
        if (found.size() != had) log_err("[launcher] Ryujinx's DLC packages for %s: %zu\n", slot, found.size());
    }
    return found;
}
// "Add DLC" (the Play and Files pages): Ryujinx's packages at once when it has them, else the player picks the file. No
// prod.keys found for them: the same button asks for that file next. True: pressed
static bool dlc_button(const char *id, float x, float y, bool enabled, const std::string &root, const char *slot, SDL_Window *win) {
    static const SDL_DialogFileFilter dlc_f[] = {{"DLC (.nsp, .xci, .nup)", "nsp;xci;nup"}},
                                      keys_f[] = {{"prod.keys", "keys;key;txt"}};
    pthread_mutex_lock(&g_lock);
    bool keys = g_dlc_need_keys && g_dlc_root == root && !g_dlc_pick.empty();
    pthread_mutex_unlock(&g_lock);
    if (!button(id, keys ? TR("Choose prod.keys", "Escolher prod.keys") : TR("Add DLC", "Adicionar DLC"), x, y, 0, 44,
                BTN_SECONDARY, enabled, IC_UP_ARROW))
        return false;
    pthread_mutex_lock(&g_lock);
    bool failed = g_dlc_failed && g_dlc_root == root && !g_dlc_msg.empty();
    g_dlc_root = root;
    if (!keys) g_dlc_msg.clear();
    pthread_mutex_unlock(&g_lock);
    std::vector<std::string> ry = ryujinx_dlc(slot);
    log_err("[launcher] Add DLC pressed (%s): %s\n", slot, keys ? "choosing prod.keys" : !ry.empty() && !failed ? "Ryujinx's" : "choosing the file");
    if (keys) SDL_ShowOpenFileDialog(picked_dlc_keys, NULL, win, keys_f, 1, NULL, false);
    else if (!ry.empty() && !failed && !dlc_count(root)) dlc_start(ry, "");  // (failed with those, or adding another: picked by hand)
    else SDL_ShowOpenFileDialog(picked_dlc, NULL, win, dlc_f, 1, NULL, true);
    return true;
}
static float party_panel(ImDrawList *dl, float x, float y, float w) {
    party_drain_dirty();
    std::string main_path = save_slot0_dir() + "/main";
    time_t mtime = file_mtime(main_path);
    if (g_party_path != main_path || g_party_time != mtime) party_load(main_path, mtime);
    text(dl, F_LABEL, 13, x, y, C_GOLD_HI, TR("YOUR TEAM", "SEU TIME"));
    y += 26;
    if (g_party.empty()) {
        float eh = 56;
        panel(dl, x, y, w, eh, IM_COL32(8, 19, 31, 160), C_LINE, 14);
        const char *msg = mtime ? TR("No Pokémon in your party yet.", "Nenhum Pokémon no seu time ainda.")
                                : TR("No save file yet for this game.", "Nenhum arquivo de save para este jogo ainda.");
        ImVec2 ts = text_size(F_BODY, 14, msg);
        text(dl, F_BODY, 14, x + 20, y + (eh - ts.y) / 2, C_MUTED, msg);
        return 26 + eh;
    }
    party_icons_drain();
    float gap = 10, cw = (w - gap * 5) / 6, ch = cw + 44;
    for (size_t i = 0; i < g_party.size(); i++) {
        const PartyMon &m = g_party[i];
        float cx = x + i * (cw + gap);
        panel(dl, cx, y, cw, ch, IM_COL32(8, 19, 31, 200), m.shiny ? IM_COL32(255, 215, 122, 110) : C_LINE, 14);
        float is = cw - 30;  // (inset: the art touched the card's border)
        if (uint64_t tex = party_icon(m))
            dl->AddImage((ImTextureID)tex, P(cx + 15, y + 12), P(cx + 15 + is, y + 12 + is));
        else {  // (no icon: a ball drawn in its place)
            ImVec2 c = P(cx + cw / 2, y + 12 + is / 2);
            float r = is * 0.3f * g_s;
            dl->AddCircleFilled(c, r, IM_COL32(255, 255, 255, 30), 32);
            dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), IM_COL32(255, 255, 255, 60), 2 * g_s);
            dl->AddCircle(c, r * 0.3f, IM_COL32(255, 255, 255, 60), 16, 2 * g_s);
        }
        if (m.shiny) {  // the sparkles mark (U+2728), drawn: one big four-pointed sparkle and two small ones (the start
                        // screen's font has neither U+2728 nor U+2605: a glyph showed "?")
            static const float sp[3][3] = {{-1.5f, 1.5f, 7.0f}, {5.0f, -5.0f, 3.4f}, {5.5f, 5.0f, 2.4f}};  // x, y, size
            for (const auto &q : sp) {
                ImVec2 c = P(cx + cw - 15 + q[0], y + 15 + q[1]), pts[8];
                for (int k = 0; k < 8; k++) {
                    float a = -1.5707963f + k * 0.7853982f, r = (k & 1 ? q[2] * 0.28f : q[2]) * g_s;
                    pts[k] = ImVec2(c.x + cosf(a) * r, c.y + sinf(a) * r);
                }
                dl->AddConcavePolyFilled(pts, 8, C_GOLD_HI);
            }
        }
        const char *nm = m.egg ? TR("Egg", "Ovo") : m.name.c_str();
        float nw = fminf(text_size(F_BODY, 13, nm).x, cw - 8);
        dl->PushClipRect(P(cx + 4, y), P(cx + cw - 4, y + ch), true);
        text(dl, F_BODY, 13, cx + (cw - nw) / 2, y + cw - 8, C_TEXT, nm);
        dl->PopClipRect();
        if (!m.egg) {
            char lv[24];
            snprintf(lv, sizeof lv, TR("Lv. %d", "Nv. %d"), m.level);
            text(dl, F_LABEL, 13, cx + (cw - text_size(F_LABEL, 13, lv).x) / 2, y + cw + 12, C_TEAL, lv);
        }
    }
    return 26 + ch;
}

#include "pokemon_tab.h"  // (the Pokémon page)

// The start screen's fonts, for the language it is in (again when that changes, or a name needs new characters).
static int g_fonts_lang;
static void launcher_fonts(ImGuiIO &io) {
    g_fonts_lang = settings_ui_language();
    static std::vector<ImVector<ImWchar>> keep;  // (the Chinese glyph lists: until the atlas is built)
    keep.clear();
    keep.reserve(16);
    io.Fonts->Clear();
    io.Fonts->Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight;
    cjk_want("中文", NULL);  // (the switch in the top bar, in every language)
    cjk_changed();
    // fonts belong to this context: back here via "Title screen" (in-place reboot) the previous run's are gone with
    // its context, so load them again (a stale pointer here aborted in PushFont - user, 0.1 RC)
    g_font_small = g_font_menu = g_font_title = NULL;
    F_BODY = F_SMALL = F_LABEL = F_H2 = F_H1 = F_BTN = NULL;
    // Baloo 2 SemiBold (OFL, shipped: third_party/fonts/Baloo2) - rounded, game-like; it runs small, hence the sizes
    char baloo[1024];
    std::string own = rt_resource("Baloo2-SemiBold.ttf", "third_party/fonts/Baloo2/Baloo2-SemiBold.ttf", baloo, sizeof baloo) ? baloo : "";
    const char *fonts[] = {getenv("LARECOMP_LAUNCHER_FONT") ? getenv("LARECOMP_LAUNCHER_FONT") : "",  // (test)
                           own.c_str(), "fonts/nintendo_udsgr_std_003.ttf", "/System/Library/Fonts/Avenir Next.ttc",
                           "/System/Library/Fonts/Helvetica.ttc", "C:/Windows/Fonts/segoeui.ttf"};
    // Latin-1 (Portuguese's accents) + ‹ › → ✓ ▸ — …
    // (cjk_font.mm keeps the same list: latin())
    static const ImWchar ranges[] = {0x20, 0xFF, 0x2014, 0x2014, 0x2026, 0x2026, 0x2039, 0x203A, 0x2192, 0x2192,
                                     0x2713, 0x2713, 0x25B8, 0x25B8, 0};
    for (const char *p : fonts) {
        if (g_font_menu || !*p || !file_exists(p)) continue;
        bool b2 = p == own.c_str() || getenv("LARECOMP_LAUNCHER_FONT");
        auto load = [&](float size, int sets, const std::string &more = "") {
            ImFont *f = io.Fonts->AddFontFromFileTTF(p, size, NULL, ranges);
            cjk_merge(io.Fonts, size, sets, keep, more);
            return f;
        };
        g_font_small = load(30 * (b2 ? 1.75f : 1), CJK_ALL);
        g_font_menu = load(52 * (b2 ? 1.85f : 1), CJK_SHORT);
        // the start screen's own sizes, built at 1.5x the 720p layout (sharp up to about 1080p)
        g_fb = b2 ? 1.5f : 1;
        auto add = [&](float units, int sets, const std::string &more = "") { return load(units * g_fb * 1.5f, sets, more); };
        F_SMALL = add(13, CJK_ALL | CJK_SEEN), F_BODY = add(15, CJK_ALL | CJK_SEEN | CJK_NAMES);
        F_LABEL = add(17, CJK_ALL | CJK_SEEN), F_H2 = add(26, CJK_SHORT | CJK_SEEN), F_BTN = add(28, CJK_TITLES, TR("PLAY", "JOGAR"));
        // (the page titles alone: at this size every character costs the texture 60 KB)
        F_H1 = add(56, CJK_TITLES, std::string(TR("Getting the game ready", "")) + TR("The game code needs a rebuild", "") + TR("Set up the game files to play", "") +
                          TR("Set up the game", "") + TR("Ready to play", "") + TR("Mods", "") + TR("Saves · Scarlet", "") + TR("Saves · Violet", "") +
                          TR("Cheats", "") + TR("Files · Scarlet", "") + TR("Files · Violet", ""));
    }
    if (!g_font_menu) {
        g_font_small = g_font_menu = io.Fonts->AddFontDefault();
        F_BODY = F_SMALL = F_LABEL = F_H2 = F_H1 = F_BTN = g_font_small;
    }
    g_font_title = g_font_menu;
    uint64_t t0 = plat_now_ns();
    io.Fonts->Build();
    if (getenv("LARECOMP_LAUNCHER_SHOT"))
        log_err("[launcher] fonts: %d x %d, %.0f ms\n", io.Fonts->TexWidth, io.Fonts->TexHeight, (double)(plat_now_ns() - t0) / 1e6);
}

static void sync_legacy_fonts_from_fontset(const ui_design::FontSet &fs) {
    ImFont *fallback = ImGui::GetFont();
    g_font_small = fs.body ? fs.body : fallback;
    g_font_menu = fs.h2 ? fs.h2 : g_font_small;
    g_font_title = fs.h1 ? fs.h1 : g_font_menu;
    F_SMALL = fs.caption ? fs.caption : g_font_small;
    F_BODY = fs.body ? fs.body : g_font_small;
    F_LABEL = fs.body_bold ? fs.body_bold : F_BODY;
    F_H2 = fs.h2 ? fs.h2 : F_LABEL;
    F_H1 = fs.h1 ? fs.h1 : F_H2;
    F_BTN = fs.h2 ? fs.h2 : F_H2;
    g_fb = 1.0f;
}

static launcher::GameInstallation probe_slot_installation(launcher::GameSlot slot) {
    launcher::GameInstallation inst;
    inst.slot = slot;
    inst.install_dir = resolve_slot_dir(launcher::slot_key(slot));
    const char *custom_cfg = (slot == launcher::GameSlot::Scarlet) ? g_settings.game_dir_scarlet : g_settings.game_dir_violet;
    inst.custom_dir = (custom_cfg[0] != '\0' && inst.install_dir == custom_cfg);
    if (inst.custom_dir && !is_dir(inst.install_dir)) {
        inst.unavailable = true;
        return inst;
    }
    const auto *identity = game_identity_for_dir(inst.install_dir.c_str());
    if (identity && strcmp(identity->slot, launcher::slot_key(slot))) {
        inst.readiness = launcher::GameReadiness::ForeignFiles;
        inst.foreign_description = identity->game;
        return inst;
    }

    char foreign[160] = "";
    if (rt_game_files_foreign(inst.install_dir.c_str(), foreign, sizeof foreign)) {
        inst.readiness = launcher::GameReadiness::ForeignFiles;
        inst.foreign_description = foreign;
        return inst;
    }

    inst.build_cache_present = build_cache_present(inst.install_dir.c_str());
    inst.build_resumable = build_cache_resumable(inst.install_dir.c_str());
    inst.dlc_count = dlc_count(inst.install_dir);
    inst.has_dlc = inst.dlc_count > 0;  // (not "there is an aoc/": a failed import leaves one with its log alone)

    if (check_game_files(inst.install_dir).empty()) {
        inst.readiness = launcher::GameReadiness::Ready;
        inst.version = game_version(inst.install_dir);
    } else if (check_copied_files(inst.install_dir).empty()) {
        inst.readiness = inst.build_resumable ? launcher::GameReadiness::ResumableBuild
                                              : launcher::GameReadiness::NeedsRebuild;
        inst.version = game_version(inst.install_dir);
    } else {
        inst.readiness = launcher::GameReadiness::NotInstalled;
    }
    return inst;
}

static launcher::SaveSummary probe_slot_save(launcher::GameSlot slot) {
    return launcher::scan_save_summary(slot, save_root_for_slot(launcher::slot_key(slot)));
}

// One-shot picker inboxes for AppShell native Saves & Shared Fonts views (guarded by g_lock).
static std::string g_shell_save_import_pick;
static launcher::GameSlot g_shell_save_import_slot = launcher::GameSlot::Violet;
static std::string g_shell_save_export_pick;
static launcher::GameSlot g_shell_save_export_slot = launcher::GameSlot::Violet;
static std::vector<std::string> g_shell_font_picks;
static std::vector<std::string> g_shell_dlc_pick;
static launcher::GameSlot g_shell_dlc_slot = launcher::GameSlot::Violet;
static std::string g_shell_dlc_keys_pick;
static launcher::GameSlot g_shell_dlc_keys_slot = launcher::GameSlot::Violet;
static bool g_shell_copy_install;
static std::string g_shell_game_folder_pick;
static launcher::GameSlot g_shell_game_folder_slot = launcher::GameSlot::Violet;
// (g_lock) the DLC a setup found next to an extracted game, and how adding it went: the frame loop tells the controller
static struct {
    bool set = false;
    launcher::GameSlot slot = launcher::GameSlot::Violet;
    std::vector<std::string> packages;
    launcher::DlcImportResult result;
} g_shell_setup_dlc;

static void SDLCALL picked_save_shell(void *userdata, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    g_shell_save_import_slot = (userdata != nullptr) ? launcher::GameSlot::Scarlet : launcher::GameSlot::Violet;
    g_shell_save_import_pick = picks[0];
    pthread_mutex_unlock(&g_lock);
}

static void SDLCALL picked_game_folder_shell(void *userdata, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    const auto action = reinterpret_cast<uintptr_t>(userdata);
    g_shell_copy_install = (action & 2) != 0;
    g_shell_game_folder_slot = (action & 1) ? launcher::GameSlot::Scarlet : launcher::GameSlot::Violet;
    g_shell_game_folder_pick = picks[0];
    pthread_mutex_unlock(&g_lock);
}

static void SDLCALL picked_export_shell(void *userdata, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    g_shell_save_export_slot = (userdata != nullptr) ? launcher::GameSlot::Scarlet : launcher::GameSlot::Violet;
    g_shell_save_export_pick = picks[0];
    pthread_mutex_unlock(&g_lock);
}

static std::vector<std::string> g_shell_card_picks;  // wonder cards and Pokémon files for the Pokémon page (under g_lock)
static bool g_shell_cards_to_party;                  // (picked from the party's "+", under g_lock)
// What the Pokémon page takes: .wc9 and the Pokémon files zaimport --gift reads (the dialog's filter is the same list)
#define GIFT_EXTENSIONS "wc9;pk1;pk2;sk2;pk3;ck3;xk3;pk4;bk4;rk4;pk5;pk6;pk7;pb7;pk8;pa8;pb8;pk9;pa9"
static bool is_gift_file(const std::string &p) {
    const size_t dot = p.find_last_of('.');
    if (dot == std::string::npos) return false;
    return std::string(";" GIFT_EXTENSIONS ";").find(";" + pk::fold(p.substr(dot + 1)) + ";") != std::string::npos;
}
static void add_card_pick(const std::string &path) {
    pthread_mutex_lock(&g_lock);
    g_shell_card_picks.push_back(path);
    pthread_mutex_unlock(&g_lock);
}
static void SDLCALL picked_cards_shell(void *to_party, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;  // (closed: nothing)
    pthread_mutex_lock(&g_lock);
    g_shell_cards_to_party = to_party != nullptr;
    pthread_mutex_unlock(&g_lock);
    for (const std::string &p : picks) add_card_pick(p);
}
static void SDLCALL picked_fonts_shell(void *, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    pthread_mutex_lock(&g_lock);
    g_shell_font_picks.insert(g_shell_font_picks.end(), picks.begin(), picks.end());
    pthread_mutex_unlock(&g_lock);
}

static std::string g_shell_firmware_pick, g_shell_firmware_keys_pick;  // (g_lock)

static void SDLCALL picked_firmware_shell(void *userdata, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    (userdata != nullptr ? g_shell_firmware_keys_pick : g_shell_firmware_pick) = picks[0];
    pthread_mutex_unlock(&g_lock);
}

static void SDLCALL picked_dlc_shell(void *userdata, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    g_shell_dlc_slot = (userdata != nullptr) ? launcher::GameSlot::Scarlet : launcher::GameSlot::Violet;
    g_shell_dlc_pick = picks;
    pthread_mutex_unlock(&g_lock);
}

static void SDLCALL picked_dlc_keys_shell(void *userdata, const char *const *files, int) {
    const std::vector<std::string> picks = launcher::dialog_paths(files);
    if (picks.empty()) return;
    pthread_mutex_lock(&g_lock);
    g_shell_dlc_keys_slot = (userdata != nullptr) ? launcher::GameSlot::Scarlet : launcher::GameSlot::Violet;
    g_shell_dlc_keys_pick = picks[0];
    pthread_mutex_unlock(&g_lock);
}

// DlcWorkflow's import (worker thread): what the pages before the redesign do on dlc_thread(), for the game it is told
static launcher::DlcImportResult dlc_import_for_shell(launcher::GameSlot slot, const std::string &game_dir,
                                                      const std::vector<std::string> &packages, const std::string &keys_file,
                                                      const launcher::JobContext &ctx) {
    launcher::DlcImportResult res;
    // (the state the button saw may be old: never the DLC of one game into the other's folder, or into no game's)
    const GameIdentity *gid = game_identity_for_dir(game_dir.c_str());
    if (!gid || !gid->slot || strcmp(gid->slot, launcher::slot_key(slot)) || !check_copied_files(game_dir).empty()) {
        res.message = "Set up the game first.";
        return res;
    }
    g_done = 0, g_total = 0;
    struct DlcBar {  // (the bar is the DLC's alone while this runs, however it ends)
        DlcBar() { g_dlc_busy = true; }
        ~DlcBar() { g_dlc_busy = false; }
    } bar;
    auto is_cancelled = [&ctx]() {  // (asked ten times a second while zaimport runs: the bar moves with it)
        ctx.report_progress(extract_progress(), "");
        return ctx.is_cancelled();
    };
    const std::string &first = packages[0];
    const size_t slash = first.find_last_of("/\\");
    res.ok = dlc_import(game_dir, packages, slash == std::string::npos ? "." : first.substr(0, slash), res.message, keys_file,
                        is_cancelled);
    res.needs_keys = !res.ok && g_dlc_need_keys;
    res.not_its_dlc = !res.ok && res.message.find("DLC packages") != std::string::npos &&
                      res.message.find("found in these files") != std::string::npos;  // (zaimport's: ZaImportLogic.Classify)
    return res;
}

// The console's fonts from the player's firmware .zip into fonts/ (zaimport --firmware), on the controller's worker
static launcher::DlcImportResult firmware_import_for_shell(const std::string &package, const std::string &keys_file,
                                                           const launcher::JobContext &ctx) {
    launcher::DlcImportResult res;
    const size_t slash = package.find_last_of("/\\");
    const std::string keys = keys_file.empty() ? find_keys(slash == std::string::npos ? "." : package.substr(0, slash), NULL)
                             : keys_kind(keys_file) == KEYS_PROD ? keys_file : "";
    log_err("[launcher] firmware fonts: prod.keys %s\n", keys.empty() ? "not found" : "found");
    if (keys.empty()) {
        res.needs_keys = true;
        res.message = std::string(fail_head(FAIL_KEYS, true)) + ". " + fail_hint(FAIL_KEYS, true);
        return res;
    }
    char tool[1100];
    if (!rt_resource("zaimport/zaimport" PLAT_EXE_SUFFIX, "build/zaimport/zaimport" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        res.message = "the game file importer is missing from this copy of PokeV-Recomp";
        return res;
    }
    const char *log = "firmware-import.log";
    const char *argv[] = {tool, "--firmware", keys.c_str(), "fonts", package.c_str(), NULL};
    PlatProc p = plat_spawn(argv, log, false);
    if (!p) { res.message = "the game file importer didn't start"; return res; }
    int r;
    while ((r = plat_proc_wait(p, false)) < 0) {
        if (ctx.is_cancelled()) {  // (the window is closing)
            plat_proc_kill(p);
            remove(log);
            return res;
        }
        SDL_Delay(50);
    }
    std::string last;  // (zaimport's last line: how many fonts, or why it failed)
    if (FILE *f = fopen(log, "rb")) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            if (*line) last = line;
        }
        fclose(f);
    }
    remove(log);
    log_err("[launcher] zaimport --firmware: exit %d, %s\n", r, last.c_str());
    res.ok = r == 0;
    if (!res.ok) res.message = !last.compare(0, 7, "error: ") ? last.substr(7) : "The firmware fonts couldn't be imported.";
    return res;
}

static std::vector<launcher::PartyMon> load_slot_party(launcher::GameSlot slot) {
    const std::string main_path = save_slot0_for_slot(launcher::slot_key(slot)) + "/main";
    std::vector<launcher::PartyMon> out;
    launcher::party_read_save_file(main_path, out);
    return out;
}

extern "C" void launcher_run(char *root, size_t root_cap) {
    g_root = root;
    g_start_screen = 1;
    settings_load();
    lang_update();
    online_presence_start(rt_data_root(), g_settings.online_presence);
    online_presence_set_state("launcher", active_slot_name());
    battle_poll_init(rt_data_root());
    if (g_settings.battle_poll) battle_poll_refresh();  // (each time the start screen opens)
    static bool update_checked;  // (once per launch, not again after a "Title screen" reboot)
    if (!update_checked) {
        update_checked = true;
        updater_configure(LARECOMP_VERSION, rt_data_root(), false, false);
        if (updater_get_snapshot().recovery_pending) {
            if (updater_launch_windows_recovery_and_exit_ready()) {
                updater_shutdown();
                exit(0);
            }
        }
        if (!updater_is_recovery_blocked()) updater_start_check(false);
#ifdef _WIN32
        pthread_t t;
        if (pthread_create(&t, NULL, upd_cleanup, NULL) == 0) pthread_detach(t);
#endif
    } else {
        // Re-arm updater after in-place "Quit to Start Screen" reboot (updater_shutdown sets g_shutting_down=true).
        updater_configure(LARECOMP_VERSION, rt_data_root(), false, false);
    }

    const bool use_legacy_shell = (getenv("LARECOMP_LEGACY_LAUNCHER") != NULL);
    long shot_at = getenv("LARECOMP_LAUNCHER_SHOT") ? atol(getenv("LARECOMP_LAUNCHER_SHOT")) : 0, frame = 0;

    launcher::RenderHost render_host;
    if (!render_host.init(settings_ui_language(), shot_at > 0)) {
        g_start_screen = 0;
        return;
    }
    SDL_Window *win = render_host.window();
    g_launcher_win = win;
    if (file_exists("textures/hd.wanted")) hd_start();  // (HD textures being made when a game started: on from there)

    ImGuiIO &io = ImGui::GetIO();
    if (use_legacy_shell) {
        launcher_fonts(io);
#ifdef RT_METAL
        ImGui_ImplMetal_DestroyFontsTexture();
        ImGui_ImplMetal_CreateFontsTexture((__bridge id<MTLDevice>)ui_metal_device());
#else
        vk_imgui_fonts_refresh();
#endif
    } else {
        sync_legacy_fonts_from_fontset(render_host.fonts());
    }
    launcher_pad_open_all();
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;

    std::string status = check_game_files(g_root);
    if (status.empty() && prompts_wanted()) make_prompts(false);  // (set up before the icons existed: made now, aside)
    g_tab = TAB_PLAY, g_focus_play = true, g_changing_folder = false;
    g_mods_changed.store(true, std::memory_order_release);
    g_save_scanned.store(false, std::memory_order_release);
    g_party_dirty.store(false, std::memory_order_release);
    // Discard any stale OS file-picker results left over from a previous launcher session.
    pthread_mutex_lock(&g_lock);
    g_picked_dir.clear();
    g_save_pick.clear();
    g_export_pick.clear();
    g_font_picks.clear();
    g_shell_save_import_pick.clear();
    g_shell_save_export_pick.clear();
    g_shell_font_picks.clear();
    g_shell_dlc_pick.clear();
    g_shell_dlc_keys_pick.clear();
    g_shell_setup_dlc = {};
    pthread_mutex_unlock(&g_lock);
    bool play = false;

    static int runs;  // (test: =once - only the first time, so a "Title screen" reboot lands on the start screen)
    const bool booted_once = (runs > 0);
    mods_reload();

    launcher::DefaultUpdaterService updater_svc;
    launcher::LauncherBackendHooks ctrl_hooks;
    ctrl_hooks.probe_installation = [](launcher::GameSlot s) { return probe_slot_installation(s); };
    ctrl_hooks.probe_save = [](launcher::GameSlot s) { return probe_slot_save(s); };
    ctrl_hooks.load_party = [](launcher::GameSlot s) { return load_slot_party(s); };
    ctrl_hooks.probe_session_summary = [](int active_mods_out[launcher::kGameSlotCount], int &total_mods_out,
                                          bool &battle_tower_out, bool &fps60_out) {
        int v_on = 0, s_on = 0;
        for (const auto &m : g_mods) {
            if (m.on && m.violet) v_on++;
            if (m.on && m.scarlet) s_on++;
        }
        active_mods_out[0] = v_on;
        active_mods_out[1] = s_on;
        total_mods_out = static_cast<int>(g_mods.size());
        battle_tower_out = g_settings.battle_tower;
        fps60_out = g_settings.fps60;
    };
    ctrl_hooks.build_hooks.remove_gamelib = [](const std::string &game_dir, std::string &out_err) {
        std::string lib = game_dir + "/" + GAMELIB_NAME;
        std::string lib_id = lib + ".id";
        if (remove(lib.c_str()) != 0 && file_exists(lib)) {
            out_err = "Could not remove existing compiled game library (is it in use?)";
            return false;
        }
        remove(lib_id.c_str());
        return true;
    };
    ctrl_hooks.build_hooks.import_files = [](const std::string &source_dir, const std::string &game_dir,
                                             const launcher::JobContext &ctx, launcher::SetupFailure &out_fail,
                                             std::string &out_detail) {
        if (ctx.is_cancelled()) return false;
        g_done = 0, g_total = 0, g_phase_base = 0, g_build_frac = -1, g_copy_skipped = false, g_import_mode = false;
        pthread_mutex_lock(&g_lock);
        g_job_failed = false;
        g_fail = 0;
        g_fail_detail.clear();
        pthread_mutex_unlock(&g_lock);
        auto is_cancelled = [&ctx]() { return ctx.is_cancelled(); };
        if (!import_game_files_step(game_dir, source_dir, is_cancelled)) {
            if (ctx.is_cancelled()) return false;
            pthread_mutex_lock(&g_lock);
            int fc = g_fail;
            std::string fd = g_fail_detail;
            pthread_mutex_unlock(&g_lock);
            out_fail = map_legacy_fail_code(fc, fd);
            out_detail = fd.empty() ? fail_hint(fc, true) : fd;
            return false;
        }
        pthread_mutex_lock(&g_lock);
        if (!g_dlc_msg.empty() && g_dlc_root == game_dir) {  // (it had DLC packages next to the extracted game)
            g_shell_setup_dlc.set = true;
            const GameIdentity *gid = game_identity_for_dir(game_dir.c_str());
            g_shell_setup_dlc.slot = launcher::slot_from_name(gid ? gid->slot : NULL);
            g_shell_setup_dlc.packages = g_dlc_pick;
            g_shell_setup_dlc.result = launcher::DlcImportResult{};
            g_shell_setup_dlc.result.ok = !g_dlc_failed;
            g_shell_setup_dlc.result.needs_keys = g_dlc_failed && g_dlc_need_keys;
            g_shell_setup_dlc.result.message = g_dlc_failed ? g_dlc_msg : "";
        }
        pthread_mutex_unlock(&g_lock);
        return true;
    };
    ctrl_hooks.build_hooks.compile_code = [](const std::string &game_dir, const launcher::JobContext &ctx,
                                             launcher::SetupFailure &out_fail, std::string &out_detail) {
        if (ctx.is_cancelled()) return false;
        char what[160];
        if (rt_game_files_foreign(game_dir.c_str(), what, sizeof what)) {
            out_fail = launcher::SetupFailure::ForeignGame;
            out_detail = std::string(what) + " files are present in this folder and were left untouched.";
            return false;
        }
        std::string copied_why = check_copied_files(game_dir);
        if (!copied_why.empty()) {
            out_fail = (copied_why.find("version") != std::string::npos)
                           ? launcher::SetupFailure::WrongVersion
                           : launcher::SetupFailure::NotFound;
            out_detail = copied_why;
            return false;
        }
        g_cancel_build = false;
        g_done = 0;
        g_total = 0;
        g_phase_base = 0;
        g_build_frac = 0.0;
        g_import_mode = false;
        g_copy_skipped = true;
        pthread_mutex_lock(&g_lock);
        g_job = TR("Compiling the game's code", "Compilando o código do jogo");
        g_job_failed = false;
        g_fail = 0;
        g_fail_detail.clear();
        pthread_mutex_unlock(&g_lock);
        auto is_cancelled = [&ctx]() { return ctx.is_cancelled(); };
        bool ok = build_game_code(game_dir, is_cancelled);
        if (ctx.is_cancelled() || g_cancel_build.load(std::memory_order_acquire)) return false;
        if (!ok) {
            pthread_mutex_lock(&g_lock);
            int fc = g_fail;
            std::string fd = g_fail_detail;
            pthread_mutex_unlock(&g_lock);
            out_fail = map_legacy_fail_code(fc, fd);
            out_detail = fd.empty() ? fail_hint(fc, true) : fd;
            return false;
        }
        std::string why = check_game_files(game_dir);
        if (!why.empty()) {
            out_fail = (why.find("version") != std::string::npos)
                           ? launcher::SetupFailure::WrongVersion
                           : launcher::SetupFailure::CompileFailed;
            out_detail = why;
            return false;
        }
        return true;
    };
    ctrl_hooks.build_hooks.prepare_prompts = [](const std::string &game_dir, const launcher::JobContext &ctx) -> bool {
        if (ctx.is_cancelled()) return false;
        if (prompts_wanted(game_dir)) {
            set_job("Drawing the button icons for your controller...");
            return make_prompts(true, game_dir);
        }
        return true;
    };
    ctrl_hooks.delete_game_files = [](const std::string &game_dir, std::string &out_err) {
        if (!rt_remove_game_files(game_dir.c_str())) {
            out_err = "Could not remove files in " + game_dir;
            return false;
        }
        return true;
    };
    ctrl_hooks.clear_build_cache = [](const std::string &game_dir, std::string &out_err) {
        char why[256] = "";
        if (!build_cache_clear(game_dir.c_str(), why, sizeof why)) {
            out_err = why;
            return false;
        }
        return true;
    };
    ctrl_hooks.save_hooks.resolve_save_root = [](launcher::GameSlot s) {
        return save_root_for_slot(launcher::slot_key(s));
    };
    ctrl_hooks.save_hooks.acquire_edit_lock = [](const std::string &save_root, void **out_handle, bool &out_busy) {
        ensure_save_root(save_root);
        auto *lk = new SaveLock{};
        SaveLockResult r = save_lock_edit(save_root.c_str(), lk);
        if (r == SAVE_LOCK_BUSY) {
            delete lk;
            out_busy = true;
            *out_handle = nullptr;
            return false;
        }
        out_busy = false;
        if (r == SAVE_LOCK_OK) {
            *out_handle = lk;
        } else {
            delete lk;
            *out_handle = nullptr;
        }
        return true;
    };
    ctrl_hooks.save_hooks.release_edit_lock = [](void *handle) {
        if (!handle) return;
        auto *lk = static_cast<SaveLock *>(handle);
        save_lock_release(lk);
        delete lk;
    };
    ctrl_hooks.save_hooks.extract_zip = [](const std::string &zip_path, const std::string &dest_dir,
                                           const std::string &log_path) {
        return run_tar_extract(zip_path, dest_dir, log_path.c_str());
    };
    ctrl_hooks.save_hooks.create_zip = [](const std::string &save_root, const std::string &out_zip,
                                          const std::string &) {
        return launcher::save_write_zip_archive(save_root, out_zip);
    };
    ctrl_hooks.save_hooks.on_finished = [](const launcher::SaveOpResult &res) {
        if (res.ok && res.kind != launcher::SaveOpKind::Export) {
            g_save_scanned.store(false, std::memory_order_release);
            party_mark_dirty();
        }
    };
    ctrl_hooks.reveal_folder = [](const std::string &dir) {
        if (dir == "save" || dir == "save/scarlet") ensure_save_root(dir);
        else if (dir == "logs" || dir == "mods" ||
                 (dir.size() >= 5 && (dir.compare(dir.size() - 5, 5, "/logs") == 0 ||
                                      dir.compare(dir.size() - 5, 5, "\\logs") == 0))) {
            std::error_code ec;
            std::filesystem::create_directories(launcher::utf8_path(dir), ec);
        }
        reveal_folder(dir);
    };
    ctrl_hooks.reveal_file = [](const std::string &file_path) {
        reveal_file(file_path);
    };
    ctrl_hooks.open_folder_picker = [win]() { SDL_ShowOpenFolderDialog(picked, NULL, win, NULL, false); };
    ctrl_hooks.open_change_game_folder_picker = [win](launcher::GameSlot slot, bool copy) {
        uintptr_t action = launcher::slot_index(slot) | (copy ? 2 : 0);
        SDL_ShowOpenFolderDialog(picked_game_folder_shell, reinterpret_cast<void *>(action), win, NULL, false);
    };
    ctrl_hooks.set_custom_game_folder = [](launcher::GameSlot slot, const std::string &path, std::string &msg) -> bool {
        const char *sk = launcher::slot_key(slot);
        const bool scarlet = slot == launcher::GameSlot::Scarlet;
        if (!path.empty()) {
            try {
                const auto p = launcher::utf8_path(path);
                const auto other = launcher::utf8_path(resolve_slot_dir(scarlet ? "violet" : "scarlet"));
                const auto *gid = game_identity_for_dir(path.c_str());
                if (!launcher::location::valid_path(path) || fs::is_symlink(p) || p.extension() == ".partial" ||
                    launcher::location::overlap(p, other) ||
                    (!launcher::location::empty_target(p) &&
                     (!gid || strcmp(gid->slot, sk) || !check_copied_files(path).empty()))) {
                    msg = TR("Choose a separate empty folder or an existing installation of this game.",
                             "Escolha uma pasta vazia separada ou uma instalação existente deste jogo.");
                    return false;
                }
                if (access(path.c_str(), W_OK) != 0) {
                    msg = TR("Folder is not writable.", "Sem permissão para gravar na pasta.");
                    return false;
                }
            } catch (const std::exception &e) { msg = e.what(); return false; }
        }
        char *dst = scarlet ? g_settings.game_dir_scarlet : g_settings.game_dir_violet;
        std::string old = dst;
        const bool active = !strcmp(active_slot_name(), sk);
        snprintf(dst, sizeof g_settings.game_dir_violet, "%s", path.c_str());
        if (!settings_save_checked()) {
            snprintf(dst, sizeof g_settings.game_dir_violet, "%s", old.c_str());
            msg = TR("Could not save settings.", "Não foi possível salvar as configurações.");
            return false;
        }
        if (active) g_root = resolve_slot_dir(sk);
        msg = path;
        return true;
    };
    ctrl_hooks.open_save_import_picker = [win](launcher::GameSlot slot) {
        void *ud = (slot == launcher::GameSlot::Scarlet) ? reinterpret_cast<void *>(1) : nullptr;
        SDL_ShowOpenFolderDialog(picked_save_shell, ud, win, NULL, false);
    };
    ctrl_hooks.open_save_export_picker = [win](launcher::GameSlot slot) {
        static const SDL_DialogFileFilter zip_f[] = {{"ZIP archive (.zip)", "zip"}};
        void *ud = (slot == launcher::GameSlot::Scarlet) ? reinterpret_cast<void *>(1) : nullptr;
        const char *def_name = (slot == launcher::GameSlot::Scarlet)
                                   ? "PokeV-Recomp Scarlet save.zip"
                                   : "PokeV-Recomp Violet save.zip";
        SDL_ShowSaveFileDialog(picked_export_shell, ud, win, zip_f, 1, def_name);
    };
    ctrl_hooks.open_font_picker = [win]() {
        static const SDL_DialogFileFilter font_f[] = {{"Switch font (.bfttf, .ttf)", "bfttf;ttf"}};
        SDL_ShowOpenFileDialog(picked_fonts_shell, NULL, win, font_f, 1, NULL, true);
    };
    ctrl_hooks.open_firmware_picker = [win]() {
        static const SDL_DialogFileFilter fw_f[] = {{"Switch firmware (.zip)", "zip"}};
        SDL_ShowOpenFileDialog(picked_firmware_shell, NULL, win, fw_f, 1, NULL, false);
    };
    ctrl_hooks.open_firmware_keys_picker = [win]() {
        static const SDL_DialogFileFilter keys_f[] = {{"prod.keys", "keys;key;txt"}};
        SDL_ShowOpenFileDialog(picked_firmware_shell, reinterpret_cast<void *>(1), win, keys_f, 1, NULL, false);
    };
    ctrl_hooks.dlc_hooks.find_ryujinx_packages = [](launcher::GameSlot slot) {
        std::vector<std::string> found = ryujinx_dlc(launcher::slot_key(slot));
        static size_t had[launcher::kGameSlotCount];
        size_t &n = had[launcher::slot_index(slot)];
        if (found.size() != n) log_err("[launcher] Ryujinx's DLC packages for %s: %zu\n", launcher::slot_key(slot), n = found.size());
        return found;
    };
    ctrl_hooks.dlc_hooks.import_packages = dlc_import_for_shell;
    ctrl_hooks.import_firmware = firmware_import_for_shell;
    ctrl_hooks.dlc_hooks.open_package_picker = [win](launcher::GameSlot slot) {
        static const SDL_DialogFileFilter dlc_f[] = {{"DLC (.nsp, .xci, .nup)", "nsp;xci;nup"}};
        void *ud = (slot == launcher::GameSlot::Scarlet) ? reinterpret_cast<void *>(1) : nullptr;
        SDL_ShowOpenFileDialog(picked_dlc_shell, ud, win, dlc_f, 1, NULL, true);
    };
    ctrl_hooks.dlc_hooks.open_keys_picker = [win](launcher::GameSlot slot) {
        static const SDL_DialogFileFilter keys_f[] = {{"prod.keys", "keys;key;txt"}};
        void *ud = (slot == launcher::GameSlot::Scarlet) ? reinterpret_cast<void *>(1) : nullptr;
        SDL_ShowOpenFileDialog(picked_dlc_keys_shell, ud, win, keys_f, 1, NULL, false);
    };
    ctrl_hooks.persist_active_game = [](launcher::GameSlot slot) {
        g_settings.active_game = launcher::slot_to_active_game_setting(slot);
        settings_save();
        g_root = resolve_slot_dir(launcher::slot_key(slot));
        g_changing_folder = false;
        g_save_scanned = false;
        party_invalidate();
    };
    ctrl_hooks.firmware_tip_due = []() {
        return !g_settings.firmware_tip_seen &&
               (settings_ui_language() == UI_LANG_ZH || !strncmp(settings_language(), "zh", 2));
    };
    ctrl_hooks.firmware_tip_seen = []() {
        g_settings.firmware_tip_seen = true;
        settings_save();
    };
    ctrl_hooks.persist_ui_language = [](int ui_lang) {
        g_settings.ui_lang = ui_lang;
        settings_save();
        lang_update();
    };
    ctrl_hooks.handle_mod_drop = [](const std::string &path) { mod_install(path); };
    ctrl_hooks.handle_save_drop = [](const std::string &path) {
        pthread_mutex_lock(&g_lock);
        g_save_pick = path;
        pthread_mutex_unlock(&g_lock);
    };
    ctrl_hooks.on_installations_changed = [&status]() {
        status = check_game_files(g_root);
    };
    ctrl_hooks.on_section_changed = []() {
        bind_capture_cancel();
        settings_save();
        g_controller_refresh_needed.store(true, std::memory_order_release);
    };
    ctrl_hooks.probe_diagnostics = [](launcher::GameSlot active_slot) {
        launcher::DiagnosticsSummary d;
        d.app_version = LARECOMP_VERSION;
        PlatSysInfo si{};
        plat_system_info(&si);
        d.os_name = si.os[0] ? si.os : "Unknown OS";
        if (si.cpu[0]) {
            char cbuf[256];
            if (si.cores > 0 && si.threads > 0) {
                std::snprintf(cbuf, sizeof cbuf, "%s (%dC / %dT)", si.cpu, si.cores, si.threads);
            } else {
                std::snprintf(cbuf, sizeof cbuf, "%s", si.cpu);
            }
            d.cpu_info = cbuf;
        }
        d.gpu_name = g_video_rec.gpu[0] ? g_video_rec.gpu : "—";
#ifdef RT_METAL
        d.graphics_backend = "Metal";
#else
        d.graphics_backend = "Vulkan";
#endif
        const auto inst = probe_slot_installation(active_slot);
        d.active_game = std::string(launcher::slot_display_name(active_slot));
        if (!inst.version.empty()) {
            d.active_game += " " + inst.version;
        }
        char gid[96];
        if (gamelib_full_id(inst.install_dir.c_str(), gid, sizeof gid)) {
            d.gamelib_id = gid;
        } else {
            d.gamelib_id = GAMELIB_ID;
        }
        d.data_root = rt_data_root();
        d.has_dlc = inst.has_dlc;
        d.recovery_blocked = updater_is_recovery_blocked();
        const bool is_scarlet = (active_slot == launcher::GameSlot::Scarlet);
        int active_mods = 0;
        for (const auto &m : g_mods) {
            if (m.on && (is_scarlet ? m.scarlet : m.violet)) active_mods++;
        }
        d.active_mods_count = active_mods;
        return d;
    };
    ctrl_hooks.copy_to_clipboard = [](const std::string &text) {
        return SDL_SetClipboardText(text.c_str());
    };
    ctrl_hooks.open_url = [](const std::string &url) {
        if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
            log_err("[launcher] refused non-http(s) URL launch\n");
            return false;
        }
        return SDL_OpenURL(url.c_str());
    };

    // Declared BEFORE controller so ~LauncherController() joins JobRunner worker threads before
    // CheatWorkflow, PokemonWorkflow, or ProcessZaImportClient can ever be destroyed (reverse destruction order).
    launcher::ProcessZaImportClient zaimport_client;
    std::unique_ptr<launcher::CheatWorkflow> cheat_workflow;
    std::unique_ptr<launcher::PokemonWorkflow> pokemon_workflow;

    launcher::LauncherController controller(std::move(ctrl_hooks), &updater_svc);
    const launcher::GameSlot initial_slot = launcher::slot_from_name(active_slot_name());
#ifdef RT_METAL
    const char *backend_label = "Metal";
#else
    const char *backend_label = "Vulkan";
#endif
    controller.initialize(LARECOMP_VERSION, rt_data_root(), backend_label,
                          initial_slot, settings_ui_language(), booted_once);
    for (const auto &d : launcher::built_in_enhancements()) controller.register_enhancement(d);

    {
        launcher::CheatWorkflowDeps cdeps;
        cdeps.is_game_in_play = []() { return game_in_play(); };
        cdeps.is_build_busy = [&controller]() {
            pthread_mutex_lock(&g_lock);
            bool leg_busy = g_busy;
            pthread_mutex_unlock(&g_lock);
            return leg_busy || controller.is_globally_busy();
        };
        cdeps.resolve_save_root = [](launcher::GameSlot s) {
            return save_root_for_slot(launcher::slot_key(s));
        };
        cdeps.file_exists = [](const std::string &p) { return file_exists(p); };
        cdeps.save_fingerprint = [](const std::string &slot_name, const std::string &main_path) {
            struct stat sb;
            std::string key = slot_name + "|";
            if (stat(main_path.c_str(), &sb) == 0) {
                key += std::to_string((long long)sb.st_size) + "|" + std::to_string((long long)sb.st_mtime);
            }
            return key;
        };
        cdeps.with_save_edit_lock = [](const std::string &save_root, bool &out_busy, const std::function<void()> &body) {
            ensure_save_root(save_root);
            return launcher::edit_save_in_place(save_root, out_busy, body);
        };
        cdeps.create_backup = [](launcher::GameSlot s, std::string &out_dir) {
            return cheat_backup_save(launcher::slot_key(s), out_dir);
        };
        cdeps.on_save_mutated = [](launcher::GameSlot) {
            g_save_scanned.store(false, std::memory_order_release);
            party_mark_dirty();
        };
        cheat_workflow = std::make_unique<launcher::CheatWorkflow>(
            controller.jobs(), zaimport_client, controller.notifications(), std::move(cdeps));
    }

    {
        launcher::PokemonWorkflowDeps pdeps;
        pdeps.resolve_save_root = [](launcher::GameSlot s) {
            return save_root_for_slot(launcher::slot_key(s));
        };
        pdeps.save_key = [](launcher::GameSlot s) {
            return pk_save_key(launcher::slot_key(s));
        };
        pdeps.ui_lang_code = []() { return std::string(pk_lang()); };
        pdeps.now_ms = []() { return plat_now_ns() / 1000000ull; };
        pdeps.localized_stat_name = [](int k) { return std::string(pk_stat(k)); };
        pdeps.with_save_edit_lock = [](const std::string &save_root, bool &out_busy, const std::function<void()> &body) {
            ensure_save_root(save_root);
            return launcher::edit_save_in_place(save_root, out_busy, body);
        };
        pdeps.create_backup = [](launcher::GameSlot s, std::string &out_dir) {
            return cheat_backup_save(launcher::slot_key(s), out_dir);
        };
        pdeps.on_catalog_loaded = [](const pk::Catalog &cat) {
            for (const auto *v : {&cat.moves, &cat.items, &cat.abilities, &cat.natures, &cat.types, &cat.balls}) {
                for (const auto &n : *v) cjk_want_name(n.name.c_str());
            }
        };
        pdeps.on_save_mutated = [&cheat_workflow](launcher::GameSlot) {
            g_save_scanned = false;
            g_shiny_state.key.clear();
            if (cheat_workflow) cheat_workflow->invalidate_shiny_cache();
            party_invalidate();
            g_controller_refresh_needed.store(true, std::memory_order_release);
        };
        pokemon_workflow = std::make_unique<launcher::PokemonWorkflow>(
            controller.jobs(), zaimport_client, controller.notifications(), std::move(pdeps));
        pokemon_workflow->select_slot(initial_slot);
    }

    // LARECOMP_LAUNCHER_SHOT=<frame>[:<page>] (test): save build/launcher.png at that frame and exit
    bool test_busy = false;
    bool test_shot_compiling = false;
    bool test_shot_ready = false;
    if (shot_at) {
        const char *spec = getenv("LARECOMP_LAUNCHER_SHOT"), *pg = strchr(spec, ':');
        if (strstr(spec, ":en")) { g_settings.ui_lang = UI_LANG_EN; lang_update(); controller.set_ui_language(UI_LANG_EN); }  // (first: ":enhancements" has it)
        if (strstr(spec, ":pt")) { g_settings.ui_lang = UI_LANG_PT; lang_update(); controller.set_ui_language(UI_LANG_PT); }
        if (strstr(spec, ":es")) { g_settings.ui_lang = UI_LANG_ES; lang_update(); controller.set_ui_language(UI_LANG_ES); }
        if (strstr(spec, ":zh")) { g_settings.ui_lang = UI_LANG_ZH; lang_update(); controller.set_ui_language(UI_LANG_ZH); }
        if (strstr(spec, ":scarlet")) controller.switch_active_game(launcher::GameSlot::Scarlet);
        if (pg && !strncmp(pg + 1, "home", 4)) controller.navigate_to(launcher::NavSection::Home);
        if (pg && !strncmp(pg + 1, "games", 5)) {
            controller.set_games_subtab(launcher::GamesSubTab::Installations);
            controller.navigate_to(launcher::NavSection::Games);
        }
        if (pg && !strncmp(pg + 1, "enhancements", 12)) controller.navigate_to(launcher::NavSection::GameplayEnhancements);
        if (pg && !strncmp(pg + 1, "mods", 4)) {
            g_tab = TAB_MODS;
            controller.set_tools_subtab(launcher::ToolsSubTab::Mods);
            controller.navigate_to(launcher::NavSection::Tools);
        }
        if (pg && !strncmp(pg + 1, "saves", 5)) {
            g_tab = TAB_SAVES;
            controller.set_games_subtab(launcher::GamesSubTab::Saves);
            controller.navigate_to(launcher::NavSection::Games);
        }
        if (pg && !strncmp(pg + 1, "about", 5)) {
            g_tab = TAB_ABOUT;
            controller.set_updates_subtab(launcher::UpdatesSubTab::About);
            controller.navigate_to(launcher::NavSection::UpdatesDiagnostics);
        }
        if (pg && !strncmp(pg + 1, "updates", 7)) {
            g_tab = TAB_ABOUT;
            controller.set_updates_subtab(launcher::UpdatesSubTab::Updates);
            controller.navigate_to(launcher::NavSection::UpdatesDiagnostics);
        }
        if (pg && !strncmp(pg + 1, "diagnostics", 11)) {
            g_tab = TAB_ABOUT;
            controller.set_updates_subtab(launcher::UpdatesSubTab::Diagnostics);
            controller.navigate_to(launcher::NavSection::UpdatesDiagnostics);
        }
        if (pg && !strncmp(pg + 1, "pokemon", 7)) {
            g_tab = TAB_POKEMON;
            controller.navigate_to(launcher::NavSection::Pokemon);
        }
        if (pg && !strncmp(pg + 1, "cheats", 6)) {
            g_tab = TAB_CHEATS, g_cheat_cat = CHEAT_CAT_ITEMS;
            controller.set_tools_subtab(launcher::ToolsSubTab::Cheats);
            controller.navigate_to(launcher::NavSection::Tools);
        }
        if (pg && !strncmp(pg + 1, "tower", 5)) {
            controller.set_tools_subtab(launcher::ToolsSubTab::BattleTower);
            controller.navigate_to(launcher::NavSection::Tools);
        }
        if (pg && !strncmp(pg + 1, "hd", 2) && strncmp(pg + 1, "hdask", 5) != 0) {
            controller.set_tools_subtab(launcher::ToolsSubTab::HdTextures);
            controller.navigate_to(launcher::NavSection::Tools);
        }
        if (pg && !strncmp(pg + 1, "nuzlocke", 8)) {
            controller.set_tools_subtab(launcher::ToolsSubTab::Nuzlocke);
            controller.navigate_to(launcher::NavSection::Tools);
        }
        if (pg && (!strncmp(pg + 1, "files", 5) || !strcmp(pg + 1, "askdelete") || !strncmp(pg + 1, "hdask", 5))) {
            g_tab = TAB_FILES;
            controller.set_games_subtab(launcher::GamesSubTab::SharedAssets);
            controller.navigate_to(launcher::NavSection::Games);
        }
        if (pg && !strncmp(pg + 1, "settings", 8)) {
            g_tab = TAB_SETTINGS, menu_tabs_focus(true);
            controller.navigate_to(launcher::NavSection::Settings);
        }
        if (pg && !strncmp(pg + 1, "settings", 8) && pg[9] == ':' && isdigit((unsigned char)pg[10])) g_tab_request_ext = atoi(pg + 10);
        if (pg && !strncmp(pg + 1, "setup", 5)) { g_changing_folder = true; controller.set_changing_game_folder(true); }
        if (pg && !strncmp(pg + 1, "extracting", 10)) { test_busy = true; test_shot_compiling = true; }
        if (strstr(spec, ":compiling")) test_shot_compiling = true;
        if (strstr(spec, ":ready")) {
            status.clear();
            test_shot_ready = true;
        }
        if (pg && !strncmp(pg + 1, "fail", 4)) g_changing_folder = true, set_failure(atoi(pg + 5));  // (the failure messages)
        if (pg && !strncmp(pg + 1, "tip", 3)) g_settings.menu_tip_seen = false, g_tip_test = true;
        if (pg && !strncmp(pg + 1, "aspect", 6)) g_settings.aspect_asked = g_settings.menu_tip_seen = false, g_tip_test = true;
        if (pg && !strncmp(pg + 1, "units", 5)) g_units_test = true;
        if (pg && !strncmp(pg + 1, "profile", 7)) g_profile_test = true;
    }

    const char *ap = getenv("LARECOMP_LAUNCHER_AUTOPLAY");
    if (ap && status.empty() && !(runs && !strcmp(ap, "once")) &&
        !updater_is_recovery_blocked())
        // (test: PLAY at once, still subject to recovery gate; a mod's code still to be built: the PLAY button's way)
        sv_plugin_ready(active_slot_name()) ? play = true : g_play_pending = true;
    runs++;
    if (const char *t = getenv("LARECOMP_LAUNCHER_EXTRACT")) {  // (test) <folder>: set the game files up, log, exit
        g_src = t;
        g_busy = true;
        extract_thread(NULL);
        log_err("[launcher] setup: %s -> %s\n%s\n", g_job.c_str(),
                check_game_files(g_root).empty() ? "READY" : "NOT READY", g_job_hint.c_str());
        exit(0);
    }
    if (const char *t = getenv("LARECOMP_LAUNCHER_DLC")) {  // (test) <package>: Files > Add DLC with it, log, exit
        std::string err, pkg = t;                           // ("ryujinx": the ones found there)
        std::vector<std::string> ry = ryujinx_dlc(active_slot_name());
        log_err("[launcher] Ryujinx's DLC: %zu\n", ry.size());
        if (pkg == "ryujinx" && !ry.empty()) pkg = ry[0];
        bool ok = dlc_import(g_root, {pkg}, pkg.substr(0, pkg.find_last_of("/\\")), err);
        log_err("[launcher] add DLC: %s %s\n", ok ? "OK" : "FAILED", err.c_str());
        exit(ok ? 0 : 1);
    }
    if (const char *t = getenv("LARECOMP_LAUNCHER_PROBE")) {  // (test) <folder>: what setup would find there, logged
        // (read only: no import, no copy, no compile, nothing written - the checks extract_thread starts with, for a
        // player's folder and keys before anything is set up)
        std::string src = t, exefs, romfs, bad;
        std::vector<std::string> pkgs;
        bool unusable = false;
        int compressed = 0;
        find_game(src, 0, exefs, romfs, unusable);
        find_packages(src, 0, pkgs, compressed);
        for (auto &p : pkgs) log_err("[launcher] probe: package %s\n", p.c_str());
        std::string keys = pkgs.empty() ? "" : find_keys(src, &bad);
        std::string title_keys = keys.empty() ? "" : find_title_keys(src, keys);
        log_err("[launcher] probe: %zu package(s), %d compressed, prod.keys %s, title.keys %s\n", pkgs.size(),
                compressed, keys.empty() ? (bad.empty() ? "-" : ("not a prod.keys: " + bad).c_str()) : keys.c_str(),
                title_keys.empty() ? "-" : title_keys.c_str());
        if (!exefs.empty()) {
            uint8_t id[8];
            char what[128] = "unreadable";
            if (read_build_id(exefs + "/main", id)) game_identity_describe(id, what, sizeof what);
            log_err("[launcher] probe: extracted exefs %s (%s, %s), romfs %s\n", exefs.c_str(), what,
                    build_id_ok(exefs + "/main") ? "supported" : "refused", romfs.empty() ? "-" : romfs.c_str());
        }
        exit(0);
    }
    if (const char *t = getenv("LARECOMP_LAUNCHER_SETUP")) {  // (test) <folder>: setup started on the start screen
        g_src = t;
        g_busy = true;
        pthread_t th;
        pthread_create(&th, NULL, extract_thread, NULL);
        pthread_detach(th);
    }
    if (const char *t = getenv("LARECOMP_LAUNCHER_IMPORT_SAVE")) {  // (test) <folder>: Import save, logged
        g_save_pick = t;
        import_save();
        log_err("[launcher] import save: %s\n", g_save_msg.c_str());
    }
    if (const char *t = getenv("LARECOMP_MOD_INSTALL")) {  // (test) <archive or folder>: install it, log, exit
        mod_install(t);
        while (g_mod_busy) SDL_Delay(50);
        mods_refresh();
        log_err("[launcher] mod install: %s (%s)\n", g_mod_msg.c_str(), g_mod_failed ? "failed" : "ok");
        exit(g_mod_failed);
    }
    if (getenv("LARECOMP_LAUNCHER_DELETE")) {  // (test) what DELETE GAME FILES does, logged; then the start screen
        double gb = rt_game_files_size(g_root.c_str()) / 1e9;
        bool ok = rt_remove_game_files(g_root.c_str());
        status = check_game_files(g_root);
        log_err("[launcher] delete %.1f GB: %s -> %s\n", gb, ok ? "ok" : "refused", status.c_str());
    }
    static bool typed_before;
    bool popup_before = false;
    bool shell_plugin_play = false;
    bool legacy_plugin_play = false;
    while (!play) {
#ifdef RT_METAL
        @autoreleasepool {
#endif
        menu_apply_window_requests(win);  // (the Video tab's Fullscreen)
        party_icons_drain();  // (strictly between frames, never mid-frame)
        if (g_item_icons_proc && plat_proc_wait(g_item_icons_proc, false) >= 0) g_item_icons_proc = 0, item_icons_clear();
        if (g_files_deleted) {  // (Settings > Prelaunch deleted them)
            g_files_deleted = false;
            status = check_game_files(g_root);
            controller.invalidate_size_caches();
            controller.mark_refresh_needed();
            if (!status.empty()) { bind_capture_cancel(); settings_save(); g_tab = TAB_PLAY; }
        }
        party_drain_dirty();
        if (g_controller_refresh_needed.exchange(false, std::memory_order_acq_rel)) {
            controller.mark_refresh_needed();
        }
        if (g_mods_changed.exchange(false)) {  // (an install finished, or a mod was deleted)
            mods_refresh();
            controller.mark_refresh_needed();
        }
        pthread_mutex_lock(&g_lock);
        bool busy = g_busy;
        std::string fresh_pick;
        std::string fresh_save_import;
        launcher::GameSlot fresh_save_import_slot = launcher::GameSlot::Violet;
        std::string fresh_save_export;
        launcher::GameSlot fresh_save_export_slot = launcher::GameSlot::Violet;
        std::vector<std::string> fresh_font_picks;
        std::vector<std::string> fresh_dlc;
        std::string fresh_firmware, fresh_firmware_keys;
        launcher::GameSlot fresh_dlc_slot = launcher::GameSlot::Violet;
        std::string fresh_dlc_keys;
        bool fresh_copy_install = g_shell_copy_install;
        std::string fresh_game_folder;
        launcher::GameSlot fresh_game_folder_slot = launcher::GameSlot::Violet;
        if (!g_shell_game_folder_pick.empty()) {
            fresh_game_folder = std::move(g_shell_game_folder_pick);
            fresh_game_folder_slot = g_shell_game_folder_slot;
            g_shell_game_folder_pick.clear();
        }
        launcher::GameSlot fresh_dlc_keys_slot = launcher::GameSlot::Violet;
        decltype(g_shell_setup_dlc) fresh_setup_dlc;
        if (!use_legacy_shell) {
            fresh_pick.swap(g_picked_dir);
            fresh_save_import.swap(g_shell_save_import_pick);
            fresh_save_import_slot = g_shell_save_import_slot;
            fresh_save_export.swap(g_shell_save_export_pick);
            fresh_save_export_slot = g_shell_save_export_slot;
            fresh_font_picks.swap(g_shell_font_picks);
            fresh_dlc.swap(g_shell_dlc_pick);
            fresh_firmware.swap(g_shell_firmware_pick);
            fresh_firmware_keys.swap(g_shell_firmware_keys_pick);
            fresh_dlc_slot = g_shell_dlc_slot;
            fresh_dlc_keys.swap(g_shell_dlc_keys_pick);
            fresh_dlc_keys_slot = g_shell_dlc_keys_slot;
            std::swap(fresh_setup_dlc, g_shell_setup_dlc);
        }
        std::string cur_job = g_job;
        pthread_mutex_unlock(&g_lock);
        if (!use_legacy_shell && !fresh_pick.empty()) {
            controller.set_setup_source_dir(fresh_pick);
        }
        if (!use_legacy_shell && !fresh_game_folder.empty()) {
            if (fresh_copy_install) controller.copy_game_folder(fresh_game_folder_slot, fresh_game_folder);
            else controller.apply_custom_game_folder(fresh_game_folder_slot, fresh_game_folder);
        }
        if (!use_legacy_shell && !fresh_save_import.empty()) {
            controller.request_import_save(fresh_save_import_slot, fresh_save_import);
        }
        if (!use_legacy_shell && !fresh_save_export.empty()) {
            controller.request_export_save(fresh_save_export_slot, fresh_save_export);
        }
        std::vector<std::string> fresh_cards;
        pthread_mutex_lock(&g_lock);
        fresh_cards.swap(g_shell_card_picks);
        const bool cards_to_party = g_shell_cards_to_party;
        g_shell_cards_to_party = false;  // (dropped files go to the boxes)
        pthread_mutex_unlock(&g_lock);
        if (pokemon_workflow && !fresh_cards.empty()) pokemon_workflow->check_gifts(fresh_cards, cards_to_party);
        if (!use_legacy_shell && !fresh_font_picks.empty()) {
            controller.request_import_fonts(fresh_font_picks);
        }
        if (!use_legacy_shell && !fresh_firmware.empty()) controller.request_import_firmware(fresh_firmware);
        if (!use_legacy_shell && !fresh_firmware_keys.empty()) controller.request_import_firmware_keys(fresh_firmware_keys);
        if (!use_legacy_shell && !fresh_dlc.empty()) {
            controller.request_import_dlc(fresh_dlc_slot, fresh_dlc);
        }
        if (!use_legacy_shell && !fresh_dlc_keys.empty()) {
            controller.request_import_dlc_keys(fresh_dlc_keys_slot, fresh_dlc_keys);
        }
        if (!use_legacy_shell && fresh_setup_dlc.set) {
            controller.report_setup_dlc(fresh_setup_dlc.slot, fresh_setup_dlc.packages, fresh_setup_dlc.result);
        }
        if (!use_legacy_shell && g_mod_refused.exchange(false)) controller.notify_file_refused();
        if (!use_legacy_shell) {
            if (controller.build_workflow().is_busy()) {
                if (controller.build_workflow().snapshot().cancel_requested) g_cancel_build = true;
                float frac = extract_progress();
                bool icons = cur_job.find("button icons") != std::string::npos;
                bool building = g_build_frac >= 0;
                launcher::BuildStep step = icons ? launcher::BuildStep::PreparingPrompts
                                         : building ? launcher::BuildStep::CompilingCode
                                                    : launcher::BuildStep::ReadingFiles;
                controller.build_workflow().update_step(step, frac, g_build_frac, cur_job);
            }
            controller.tick();
            if (test_shot_ready) {
                auto &st = controller.mutable_state_for_tests();
                st.games[0].readiness = launcher::GameReadiness::Ready;
                st.games[0].version = "4.0.0";
                st.games[0].has_dlc = true;
                st.games[0].dlc_count = 2;
                st.games[0].build_cache_present = true;
            }
            if (test_shot_compiling) {
                launcher::BuildStateSnapshot sim;
                sim.busy = true;
                sim.target_slot = (controller.state().active_section == launcher::NavSection::Games)
                                      ? launcher::GameSlot::Scarlet
                                      : controller.state().active_game;
                sim.step = launcher::BuildStep::CompilingCode;
                sim.progress = 0.64f;
                sim.build_frac = 0.55;
                sim.status_line = "Compiling native game code (reusing shared objects)";
                controller.sync_external_build_snapshot(sim);
            }
        }

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            const bool in_settings = use_legacy_shell ? (g_tab == TAB_SETTINGS)
                                                      : (controller.state().active_section == launcher::NavSection::Settings);
            if (in_settings && bind_capture_event(&e)) continue;  // (waiting for a new binding: controls_ui.mm)
            if (e.type == SDL_EVENT_DROP_FILE && e.drop.data) {
                std::string path = e.drop.data;
                if (!use_legacy_shell) {
                    if (controller.state().active_section == launcher::NavSection::Pokemon && is_gift_file(path))
                        add_card_pick(path);
                    else
                        controller.handle_file_drop(path, is_dir(path) || is_nup(path));
                } else {
                    if (g_tab == TAB_MODS) mod_install(path);
                    else if (g_tab == TAB_SAVES) { pthread_mutex_lock(&g_lock); g_save_pick = path; pthread_mutex_unlock(&g_lock); }
                    else if (g_tab == TAB_PLAY && !busy && (!status.empty() || g_changing_folder)) {
                        pthread_mutex_lock(&g_lock);
                        g_src = is_dir(path) || is_nup(path) ? path : path.substr(0, path.find_last_of("/\\"));
                        pthread_mutex_unlock(&g_lock);
                    }
                }
                continue;
            }
            // F11 / Alt+Enter, as in the game (menu.mm menu_handle_event). From what the window is, not from the setting: with
            // Fullscreen on this screen is still a window, and the first press would only have switched the setting off
            if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat &&
                (e.key.scancode == SDL_SCANCODE_F11 ||
                 (e.key.scancode == SDL_SCANCODE_RETURN && (e.key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI))))) {
                if (SDL_Window *w = ui_window()) {
                    g_settings.fullscreen = !(SDL_GetWindowFlags(w) & SDL_WINDOW_FULLSCREEN);
                    SDL_SetWindowFullscreen(w, g_settings.fullscreen);
                    settings_save();
                }
                continue;
            }
            if (!launcher_pad_event(e)) ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) {
                g_cancel_build = true;
                g_plugin_prep.shutdown();
                controller.shutdown();
                g_files_size_cache.stop();
                party_icons_clear();
                item_icons_clear();
                hd_stop(false);
                render_host.shutdown(false);
                updater_shutdown();
                exit(0);
            }
        }
        // setup finished: check again
        static bool was_busy;
        if (was_busy && !busy) {
            g_files_size_cache.invalidate();
            status = check_game_files(g_root);
            if (status.empty()) g_changing_folder = false, g_focus_play = true;
            controller.mark_refresh_needed();
        }
        files_size_cache_sync_busy(busy || controller.is_globally_busy());
        was_busy = busy;
        busy |= test_busy;

        if (use_legacy_shell) {
            if (cjk_changed() || g_fonts_lang != settings_ui_language()) {
                launcher_fonts(io);
#ifdef RT_METAL
                ImGui_ImplMetal_DestroyFontsTexture();
                ImGui_ImplMetal_CreateFontsTexture((__bridge id<MTLDevice>)ui_metal_device());
#else
                vk_imgui_fonts_refresh();
#endif
            }
        } else {
            if (render_host.refresh_fonts_if_needed(settings_ui_language())) {
                sync_legacy_fonts_from_fontset(render_host.fonts());
            }
        }

        bool minimized = false;
        if (!render_host.begin_frame(minimized)) continue;
        {
            // LARECOMP_LAUNCHER_CLICK=<x>,<y>@<frame>[;...] (test, with LARECOMP_LAUNCHER_SHOT)
            if (const char *ck = shot_at ? getenv("LARECOMP_LAUNCHER_CLICK") : NULL) {
                float sc = io.DisplaySize.y > 0 ? io.DisplaySize.y / 720.0f : 1;
                for (const char *p = ck; p && *p;) {
                    float cx = 0, cy = 0;
                    long cf = 0;
                    if (sscanf(p, "%f,%f@%ld", &cx, &cy, &cf) == 3) {
                        if (frame >= cf && frame <= cf + 2) io.AddMousePosEvent(cx * sc, cy * sc);
                        if (frame == cf + 1) io.AddMouseButtonEvent(0, true);
                        if (frame == cf + 2) io.AddMouseButtonEvent(0, false), log_err("[launcher] test click %.0f,%.0f\n", cx, cy);
                    }
                    p = strchr(p, ';');
                    if (p) p++;
                }
            }
            // LARECOMP_LAUNCHER_PAD=<button>@<frame>[;...] (test, likewise)
            if (const char *pd = shot_at ? getenv("LARECOMP_LAUNCHER_PAD") : NULL) {
                static const struct { const char *name; ImGuiKey key; } B[] = {{"south", ImGuiKey_GamepadFaceDown}, {"east", ImGuiKey_GamepadFaceRight},
                    {"north", ImGuiKey_GamepadFaceUp}, {"start", ImGuiKey_GamepadStart}, {"up", ImGuiKey_GamepadDpadUp},
                    {"down", ImGuiKey_GamepadDpadDown}, {"left", ImGuiKey_GamepadDpadLeft}, {"right", ImGuiKey_GamepadDpadRight}};
                io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
                for (const char *p = pd; p && *p;) {
                    char nm[16];
                    long pf = 0;
                    if (sscanf(p, "%15[a-z]@%ld", nm, &pf) == 2 && (frame == pf || frame == pf + 3))
                        for (auto &b : B)
                            if (!strcmp(b.name, nm)) io.AddKeyEvent(b.key, frame == pf);
                    p = strchr(p, ';');
                    if (p) p++;
                }
            }

            ImVec2 ds = io.DisplaySize;
            float s = ds.y / 720.0f;
            bool typing = typed_before || ui_text_busy();
            bool popup = popup_before || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);

            bool shell_input_captured = typing;
            if (!use_legacy_shell) {
                int cap_dev_now = -1;
                bind_capture_active(&cap_dev_now, NULL, NULL);
                shell_input_captured = typing || cap_dev_now >= 0;
                bool shell_play_clicked = false;
                if (controller.state().games[launcher::slot_index(controller.state().active_game)].readiness ==
                    launcher::GameReadiness::Ready) {
                    party_icons_kick();
                    raid_tables_kick();
                    menu_font_kick();
                    zukan_units_kick();
                    battle_tower_kick();
                    opposite_scene_step(controller);
                    hisui_table_step(controller);
                    spawn_data_step(controller);
                    shiny_sparkle_step();
                    spawn_distance_step();
                }

                launcher::views::AppShellCallbacks shell_cb;
                shell_cb.home.lookup_party_icon = [](uint16_t species, uint8_t form, bool shiny, bool egg) -> uint64_t {
                    PartyMon m;
                    m.species = species;
                    m.form = form;
                    m.level = 1;
                    m.shiny = shiny;
                    m.egg = egg;
                    return party_icon(m);
                };
                shell_cb.home.party_icons_note = []() -> launcher::views::PartyIconsNote {
                    switch (g_party_icons_state) {
                    case PARTY_ICONS_MAKING:
                        return {TR("Making the Pokémon pictures from your game files...",
                                   "Criando as imagens dos Pokémon a partir dos arquivos do jogo..."), 0, false};
                    case PARTY_ICONS_NO_FILES:
                        return {TR("No Pokémon pictures: the game's romfs.bin is missing.",
                                   "Sem imagens dos Pokémon: falta o romfs.bin do jogo."), 0, true};
                    case PARTY_ICONS_NO_TOOL:
                        return {TR("No Pokémon pictures: zaprompts is missing from the app's folder. An antivirus may have removed it.",
                                   "Sem imagens dos Pokémon: falta o zaprompts na pasta do app. Um antivírus pode ter removido."), 0, true};
                    case PARTY_ICONS_FAILED:
                        return {TR("The Pokémon pictures couldn't be made from your game files.",
                                   "Não foi possível criar as imagens dos Pokémon a partir dos arquivos do jogo."), g_party_icons_exit, true};
                    default: return {};
                    }
                };
                shell_cb.home.retry_party_icons = party_icons_retry;
                shell_cb.home.on_play_triggered = [&]() { shell_play_clicked = true; };
                shell_cb.games.on_play_slot = [&](launcher::GameSlot) {
                    if (controller.request_play()) shell_play_clicked = true;
                };
                shell_cb.games.lookup_party_icon = shell_cb.home.lookup_party_icon;

                // Stage 3C: Native Pokémon Manager callbacks (PKHeX.Core workflow + 6/frame throttled icons)
                shell_cb.pokemon.workflow = pokemon_workflow.get();
                shell_cb.pokemon.pick_cards = [win](bool to_party) {
                    static const SDL_DialogFileFilter card_f[] = {{"Pokémon / Wonder Card", GIFT_EXTENSIONS}};
                    SDL_ShowOpenFileDialog(picked_cards_shell, to_party ? (void *)1 : NULL, win, card_f, 1, NULL, true);
                };
                // M4-H1: Never call party_icons_clear() mid-frame; pre-frame drain at line 3636 handles finished procs.
                // Shared cache/party_icons/: use the Pokémon view's selected slot when Ready, else any Ready slot.
                shell_cb.pokemon.kick_icons = [&controller, &pokemon_workflow]() {
                    const auto &st = controller.state();
                    const launcher::GameSlot pref = pokemon_workflow ? pokemon_workflow->state().slot : st.active_game;
                    const launcher::GameSlot order[2] = {
                        pref,
                        (pref == launcher::GameSlot::Scarlet) ? launcher::GameSlot::Violet : launcher::GameSlot::Scarlet,
                    };
                    for (launcher::GameSlot s : order) {
                        const auto &inst = st.games[launcher::slot_index(s)];
                        if (inst.readiness == launcher::GameReadiness::Ready && !inst.install_dir.empty()) {
                            party_icons_kick_for(inst.install_dir);
                            return;
                        }
                    }
                };
                // M4-H8: Always serve cache hits from g_party_icons even when budget == 0 (only gate new disk+GPU uploads).
                shell_cb.pokemon.lookup_icon = [](int species, int form, bool shiny, bool egg, int &budget) -> uint64_t {
                    PartyMon pm = {species, form, 0, egg, shiny, ""};
                    int model = 0, mform = 0, region = 0;
                    if (!pm.egg && !party_resolve_icon_model(pm.species, pm.form, &model, &mform, &region)) return 0;
                    char kbuf[64];
                    snprintf(kbuf, sizeof kbuf, "%d/%d/%d/%d/%d", model, mform, region, pm.form, pm.shiny);
                    for (const auto &entry : g_party_icons) {
                        if (entry.first == kbuf) return entry.second;
                    }
                    if (budget <= 0) return 0;
                    const size_t had = g_party_icons.size();
                    const uint64_t tex = party_icon(pm);
                    if (g_party_icons.size() != had) budget--;
                    return tex;
                };

                shell_cb.tools.kick_item_icons = [&controller]() {  // (either game's files: the items are the same)
                    for (launcher::GameSlot s : {launcher::GameSlot::Violet, launcher::GameSlot::Scarlet}) {
                        const auto &inst = controller.state().games[launcher::slot_index(s)];
                        if (inst.readiness == launcher::GameReadiness::Ready && !inst.install_dir.empty()) {
                            item_icons_kick_for(inst.install_dir);
                            return;
                        }
                    }
                };
                shell_cb.tools.lookup_item_icon = item_icon;
                shell_cb.pokemon.kick_item_icons = shell_cb.tools.kick_item_icons;
                shell_cb.pokemon.lookup_item_icon = [](int item, int &budget) -> uint64_t {  // (budget: as lookup_icon's)
                    for (const auto &l : g_item_icons)
                        if (l.first == item) return l.second;
                    if (budget <= 0) return 0;
                    budget--;
                    return item_icon(item);
                };

                // Stage 3D: Native Tools callbacks (Mods, Cheats, HD Textures, Nuzlocke)
                shell_cb.tools.get_mods = []() {
                    std::vector<launcher::ModEntry> out;
                    out.reserve(g_mods.size());
                    for (const auto &m : g_mods) {
                        launcher::ModEntry e;
                        e.name = m.name;
                        e.files = m.files;
                        e.global_on = m.on;
                        e.violet_on = m.violet;
                        e.scarlet_on = m.scarlet;
                        e.has_unrun_code = m.code;
                        out.push_back(std::move(e));
                    }
                    return out;
                };
                shell_cb.tools.is_mod_install_busy = []() { return g_mod_busy.load(); };
                shell_cb.tools.mod_install_status = []() {
                    pthread_mutex_lock(&g_mod_lock);
                    std::string msg = g_mod_msg;
                    pthread_mutex_unlock(&g_mod_lock);
                    return msg;
                };
                shell_cb.tools.update_mod_toggles = [&controller](size_t idx, bool global_on, bool violet_on, bool scarlet_on) {
                    if (g_plugin_prep.is_preparing()) return;
                    if (idx >= g_mods.size()) return;
                    g_mods[idx].on = global_on;
                    g_mods[idx].violet = violet_on;
                    g_mods[idx].scarlet = scarlet_on;
                    mods_store();
                    controller.mark_refresh_needed();
                };
                shell_cb.tools.move_mod = [&controller](size_t idx, int delta) {
                    if (g_plugin_prep.is_preparing()) return;
                    const int dst = static_cast<int>(idx) + delta;
                    if (idx >= g_mods.size() || dst < 0 || dst >= static_cast<int>(g_mods.size())) return;
                    std::swap(g_mods[idx], g_mods[static_cast<size_t>(dst)]);
                    mods_store();
                    controller.mark_refresh_needed();
                };
                shell_cb.tools.delete_mod = [&controller](const std::string &name) {
                    if (g_plugin_prep.is_preparing()) return;
                    if (name.empty() || name == "." || name == ".." ||
                        name.find('/') != std::string::npos || name.find('\\') != std::string::npos ||
                        name.find("..") != std::string::npos) {
                        controller.notifications().push(launcher::ToastKind::Error, "Invalid mod name",
                                                        "Refused to delete an invalid mod path.");
                        return;
                    }
                    if (g_mod_busy.load()) {
                        controller.notifications().push(launcher::ToastKind::Warning, "Mod install in progress",
                                                        "Wait for the current mod installation to finish first.");
                        return;
                    }
                    controller.jobs().start("mod_delete", [&controller, name](const launcher::JobContext &) -> launcher::JobResult {
                        namespace fs = std::filesystem;
                        std::error_code ec_root, ec_tgt, ec_sym;
                        fs::path mods_root = fs::weakly_canonical(launcher::utf8_path("mods"), ec_root);
                        fs::path target = launcher::utf8_path("mods/" + name);
                        fs::path target_can = fs::weakly_canonical(target, ec_tgt);
                        const bool is_sym = fs::is_symlink(target, ec_sym);
                        if (ec_root || ec_tgt || ec_sym || is_sym || target_can.parent_path() != mods_root) {
                            controller.notifications().push(launcher::ToastKind::Error, "Could not delete mod",
                                                            "Refused to delete path outside mods/.");
                            return {false, false, "invalid mod target"};
                        }
                        const bool ok = plat_remove_tree(("mods/" + name).c_str());
                        log_err("[launcher] mod delete %s: %s\n", name.c_str(), ok ? "ok" : "failed");
                        g_mods_changed = true;
                        controller.mark_refresh_needed();
                        if (ok) {
                            controller.notifications().push(launcher::ToastKind::Success, "Mod deleted", name);
                        } else {
                            controller.notifications().push(launcher::ToastKind::Error, "Could not delete mod", name);
                        }
                        return {ok, false, ok ? "" : "delete failed"};
                    });
                };
                shell_cb.tools.open_mod_file_picker = [win]() {
                    if (g_plugin_prep.is_preparing()) return;
                    static const SDL_DialogFileFilter mod_f[] = {{"Mods (.zip, .rar, .7z)", "zip;rar;7z"}};
                    SDL_ShowOpenFileDialog(picked_mod, NULL, win, mod_f, 1, NULL, false);
                };
                shell_cb.tools.open_mod_folder_picker = [win]() {
                    if (g_plugin_prep.is_preparing()) return;
                    SDL_ShowOpenFolderDialog(picked_mod, NULL, win, NULL, false);
                };
                shell_cb.tools.open_mods_folder = []() {
                    std::error_code ec;
                    std::filesystem::create_directories("mods", ec);
                    reveal_folder("mods");
                };
                shell_cb.tools.ptbr_download_url = []() {
                    const char *u = getenv("LARECOMP_PTBR_URL");
                    return std::string(u && *u ? u : PTBR_DOWNLOAD_URL);
                };
                shell_cb.tools.ptbr_site_url = []() { return std::string(PTBR_SITE_URL); };

                shell_cb.tools.cheat_workflow = cheat_workflow.get();
                shell_cb.tools.has_save_for_slot = [](launcher::GameSlot s) {
                    return file_exists(save_root_for_slot(launcher::slot_key(s)) + "/save_0/main");
                };
                shell_cb.tools.get_exp_mult = []() { return g_settings.sv_exp_mult; };
                shell_cb.tools.set_exp_mult = [](int percent) {
                    g_settings.sv_exp_mult = percent;
                    settings_save();  // (on every step of a drag: a small file)
                    log_err("[launcher] XP and EV multiplier: %d%%\n", percent);
                };
                shell_cb.tools.get_runtime_cheat = [](launcher::GameSlot slot, const std::string &id) {
                    if (id == "higher_shiny_rate")
                        return settings_sv_higher_shiny_rate_for(&g_settings, launcher::slot_key(slot));
                    if (id == "tera_raid_shiny") return g_settings.sv_tera_raid_shiny;
                    if (id == "trade_evolution") return g_settings.sv_trade_evo_level;
                    if (id == "exp_share") return g_settings.exp_share;
                    if (id == "shiny_sound") return g_settings.sv_shiny_sound;
                    if (id == "shiny_notice") return g_settings.sv_shiny_notice;
                    if (id == "shiny_sparkle") return g_settings.sv_shiny_sparkle;
                    if (id == "iv_judge") return g_settings.sv_iv_judge;
                    return false;
                };
                shell_cb.tools.set_runtime_cheat = [](launcher::GameSlot slot, const std::string &id, bool on) {
                    if (id == "higher_shiny_rate") {
                        settings_set_sv_higher_shiny_rate_for(&g_settings, launcher::slot_key(slot), on);
                        settings_save();
                        log_err("[launcher] %s (%s): %s\n", id.c_str(), launcher::slot_key(slot), on ? "on" : "off");
                    } else if (id == "tera_raid_shiny") {
                        const bool prev = g_settings.sv_tera_raid_shiny;
                        g_settings.sv_tera_raid_shiny = on;
                        settings_save();
                        if (!prev && on) raid_tables_kick();
                    } else if (id == "trade_evolution") {
                        g_settings.sv_trade_evo_level = on;
                        settings_save();
                    } else if (id == "exp_share") {
                        g_settings.exp_share = on;
                        settings_save();
                    } else if (id == "shiny_sound") {
                        g_settings.sv_shiny_sound = on;
                        settings_save();
                    } else if (id == "shiny_notice") {
                        g_settings.sv_shiny_notice = on;
                        settings_save();
                    } else if (id == "shiny_sparkle") {
                        g_settings.sv_shiny_sparkle = on;
                        settings_save();
                    } else if (id == "iv_judge") {
                        g_settings.sv_iv_judge = on;
                        settings_save();
                    }
                };
                shell_cb.tools.get_shiny_rate = [](launcher::GameSlot slot) -> uint32_t {
                    const char *sk = launcher::slot_key(slot);
                    return rt_sv_shiny_rate_effective(settings_sv_higher_shiny_rate_for(&g_settings, sk),
                                                      settings_sv_shiny_rate_for(&g_settings, sk));
                };
                shell_cb.tools.set_shiny_rate = [](launcher::GameSlot slot, uint32_t rate) {
                    const char *sk = launcher::slot_key(slot);
                    settings_set_sv_shiny_rate_for(&g_settings, sk, (int)rate);
                    settings_save();
                    log_err("[launcher] higher_shiny_rate (%s): %ux\n", sk, (unsigned)rate);
                };

                shell_cb.tools.probe_hd_textures = []() {
                    launcher::views::HdTexturesSnapshot s;
                    char tool[1100];
                    s.have_tool = hd_tool(tool, sizeof tool);
                    s.have_game = file_exists(g_root + "/romfs.bin") ||
                                  file_exists(resolve_slot_dir("violet") + "/romfs.bin") ||
                                  file_exists(resolve_slot_dir("scarlet") + "/romfs.bin");
                    s.running = hd_running();
                    s.has_progress = hd_progress(&s.done, &s.total, &s.left_bytes);
                    char stext[300] = "", why[400] = "";
                    s.status_code = s.running ? -2 : hd_status(stext, sizeof stext);
                    s.status_text = stext;
                    s.dir_exists = is_dir("textures/hd");
                    s.usable = !s.dir_exists ||
                               hd_pack_check("textures/hd", "tex_hash_full", TEX_HASH_PACK_VERSION, why, sizeof why);
                    if (s.status_code == 6) s.usable = false;
                    const int hd_rc = g_hd_exit.load(std::memory_order_acquire);
                    s.hd_exit_code = hd_rc;
                    if (s.status_code == 0 && hd_rc != -2 && hd_rc != 0) {
                        s.status_code = 1;
                        char ebuf[128];
                        std::snprintf(ebuf, sizeof ebuf, "zahd ended with exit code %d (textures/hd.log)", hd_rc);
                        s.status_text = ebuf;
                    }
                    s.alpha_old = !s.running && s.has_progress && s.usable && hd_alpha_old();
                    s.ready = s.has_progress && s.done >= s.total && s.status_code == 0 && s.usable && !s.alpha_old;
                    static double hd_t0 = 0.0;
                    static long hd_d0 = 0, hd_dfirst = -1;
                    if (!s.running) {
                        hd_t0 = 0.0;
                        hd_dfirst = -1;
                    } else if (s.has_progress && hd_dfirst < 0) {
                        hd_dfirst = s.done;
                    } else if (s.has_progress && hd_t0 == 0.0 && s.done != hd_dfirst) {
                        hd_t0 = SDL_GetTicks() / 1000.0;
                        hd_d0 = s.done;
                    }
                    if (s.running && s.has_progress && hd_t0 > 0.0) {
                        double el = SDL_GetTicks() / 1000.0 - hd_t0;
                        double rate = (el > 30.0 && s.done > hd_d0) ? (s.done - hd_d0) / el : 0.0;
                        if (rate > 0.0) s.eta_minutes = static_cast<int>((s.total - s.done) / rate / 60.0);
                    }
                    return s;
                };
                shell_cb.tools.start_hd_textures = []() { hd_start(); };
                shell_cb.tools.pause_hd_textures = []() { hd_stop(true); };
                shell_cb.tools.delete_hd_textures = [&controller]() {
                    if (controller.jobs().is_running("hd_delete")) return;
                    hd_stop(true);
                    controller.jobs().start("hd_delete", [&controller](const launcher::JobContext &) -> launcher::JobResult {
                        bool ok1 = !is_dir("textures/hd") || plat_remove_tree("textures/hd");
                        bool ok2 = !is_dir("textures/hd-work") || plat_remove_tree("textures/hd-work");
                        remove("textures/hd.progress");
                        remove("textures/hd.status");
                        remove("textures/hd.missing");
                        g_hd_exit = -2;
                        if (ok1 && ok2) {
                            controller.notifications().push(launcher::ToastKind::Success, "HD textures deleted",
                                                            "Removed upscaled textures from textures/hd.");
                        } else {
                            controller.notifications().push(launcher::ToastKind::Error, "Could not delete HD textures",
                                                            "Some files in textures/hd could not be removed.");
                        }
                        return {ok1 && ok2, false, ""};
                    });
                };

                shell_cb.tools.probe_nuzlocke = [](launcher::GameSlot s) {
                    const std::string p = save_root_for_slot(launcher::slot_key(s)) + "/save_0/nuzlocke.txt";
                    return launcher::nuzlocke_read_file(p);
                };
                shell_cb.tools.set_nuzlocke_rule = [](launcher::GameSlot s, int rule, bool on) {
                    const std::string p = save_root_for_slot(launcher::slot_key(s)) + "/save_0/nuzlocke.txt";
                    return launcher::nuzlocke_set_rule(p, rule, on);
                };
                shell_cb.tools.get_nuzlocke_rules_off = []() { return (unsigned)g_settings.nuzlocke_rules_off; };
                shell_cb.tools.set_nuzlocke_new_rule = [](int rule, bool on) {
                    if (on) g_settings.nuzlocke_rules_off &= ~(1 << rule);
                    else g_settings.nuzlocke_rules_off |= 1 << rule;
                    settings_save();
                };
                shell_cb.tools.get_nuzlocke_watermark = []() { return g_settings.nuzlocke_watermark; };
                shell_cb.tools.set_nuzlocke_watermark = [](bool on) {
                    g_settings.nuzlocke_watermark = on;
                    settings_save();
                };

                shell_cb.is_input_captured = [&]() { return shell_input_captured; };

                // Keep controller's Compass plugin-preparation state synchronized before rendering.
                {
                    std::string prep_mod;
                    const bool prep_busy = g_plugin_prep.is_preparing(&prep_mod);
                    controller.set_plugin_preparing(prep_busy, prep_mod);
                }

                // Defer toasts until after onboarding modals render (prevents z-order occlusion).
                launcher::views::render_app_shell(controller, render_host.fonts(), shell_cb, false);
                if (controller.state().quit_requested) {
                    SDL_Event qev{};
                    qev.type = SDL_EVENT_QUIT;
                    SDL_PushEvent(&qev);
                }

                // Compass / mod plugin preparation + Onboarding modals on Play (single-lock status, no TOCTOU)
                const bool launch_blocked = updater_is_recovery_blocked();
                if (launch_blocked) {
                    g_play_pending = false;
                    shell_play_clicked = false;
                } else if (g_play_pending) {
                    shell_play_clicked = true;
                    g_play_pending = false;
                }
                if (shell_play_clicked && !launch_blocked) shell_plugin_play = true;
                bool shell_ready_to_launch = false;
                if (shell_plugin_play && !launch_blocked) {
                    const char *play_slot = launcher::slot_key(controller.state().active_game);
                    const launcher::PluginPrepResult prep = plugin_prepare(play_slot);
                    if (prep.status == launcher::PluginPrepStatus::Ready) {
                        controller.set_plugin_preparing(false, {});
                        shell_plugin_play = false;
                        shell_ready_to_launch = true;
                    } else if (prep.status == launcher::PluginPrepStatus::Preparing) {
                        controller.set_plugin_preparing(true, prep.mod_name);
                    } else {
                        // Preparation failed (async build failure or sync spawn failure): on_failed already
                        // disabled the mod, stored mods, logged, and populated g_plugin_msg.
                        controller.set_plugin_preparing(false, {});
                        shell_plugin_play = false;
                        controller.mark_refresh_needed();
                        controller.notifications().push(
                            launcher::ToastKind::Error,
                            UI_TR("Mod code could not be prepared", "Não foi possível preparar o código do mod"),
                            g_plugin_msg.empty() ? prep.error_detail : g_plugin_msg);
                    }
                } else if (launch_blocked) {
                    shell_plugin_play = false;
                }
                {   // (chosen on the page before the first PLAY: answered)
                    static const launcher::GameplayProfileConfig before = controller.state().gameplay_profile;
                    const auto &now = controller.state().gameplay_profile;
                    if (!g_settings.profile_asked && (now.active_profile != before.active_profile || now.custom_enabled_ids != before.custom_enabled_ids))
                        g_settings.profile_asked = true, settings_save();
                }
                if (shell_ready_to_launch && !launch_blocked &&
                    launcher::profile_question_due(g_settings.profile_asked, controller.state().gameplay_profile))
                    ImGui::OpenPopup("##profile"), shell_ready_to_launch = false;
                if (g_profile_test) ImGui::OpenPopup("##profile"), g_profile_test = false;
                if (profile_prompt(s, controller)) shell_ready_to_launch = true;  // (then the others' turn)
                if (shell_ready_to_launch && !launch_blocked) {
                    if (!g_settings.aspect_asked) ImGui::OpenPopup("##aspect");
                    else if (units_question_due()) ImGui::OpenPopup("##units");
                    else if (!g_settings.menu_tip_seen) ImGui::OpenPopup("##menutip");
                    else play = true;
                }
                if (g_tip_test) ImGui::OpenPopup(g_settings.aspect_asked ? "##menutip" : "##aspect"), g_tip_test = false;
                if (g_units_test) ImGui::OpenPopup("##units"), g_units_test = false;
                if (aspect_prompt(s)) {
                    if (units_question_due()) ImGui::OpenPopup("##units");
                    else if (g_settings.menu_tip_seen) { if (!launch_blocked) play = true; }
                    else ImGui::OpenPopup("##menutip");
                }
                if (units_prompt(s)) {
                    if (g_settings.menu_tip_seen) { if (!launch_blocked) play = true; }
                    else ImGui::OpenPopup("##menutip");
                }
                if (menu_tip(s) && !launch_blocked) play = true;
            }

            // Legacy launcher window only when LARECOMP_LEGACY_LAUNCHER=1 is explicitly enabled
            if (use_legacy_shell) {
                g_s = s, g_o = ImVec2(0, 0), W_ = ds.x / s, H_ = 720;
                io.FontGlobalScale = s * 0.5f;  // (the in-game menu's tabs and the questions: fonts built for ~2x)
                ImDrawList *bg = ImGui::GetBackgroundDrawList();
                draw_art(bg, ImVec2(0, 0), ds);
                if (g_tab == TAB_PLAY) {  // the left side darkened under the text, the city open on the right
                    float a = W_ * 0.42f, b = W_ * 0.72f;
                    bg->AddRectFilledMultiColor(P(0, 0), P(a, H_), IM_COL32(4, 10, 19, 235), IM_COL32(4, 10, 19, 150),
                                                IM_COL32(4, 10, 19, 150), IM_COL32(4, 10, 19, 235));
                    bg->AddRectFilledMultiColor(P(a, 0), P(b, H_), IM_COL32(4, 10, 19, 150), IM_COL32(4, 10, 19, 0),
                                                IM_COL32(4, 10, 19, 0), IM_COL32(4, 10, 19, 150));
                } else {
                    bg->AddRectFilled(P(0, 0), P(W_, H_), IM_COL32(4, 10, 19, 150));
                }
                ImGui::SetNextWindowPos(ImVec2(0, 0));
                ImGui::SetNextWindowSize(ds);
                ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
                ImGuiWindowFlags legacy_wf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse |
                                             ImGuiWindowFlags_NoBringToFrontOnFocus;
                ImGui::Begin("##launcher", NULL, legacy_wf);
                ImGui::PopStyleVar(2);
                ImGui::SetScrollX(0), ImGui::SetScrollY(0);
                ImDrawList *dl = ImGui::GetWindowDrawList();

                // ---- top bar (legacy shell only)
                int prev_tab = g_tab;
                if (use_legacy_shell) {
            dl->AddRectFilled(P(0, 0), P(W_, 64), IM_COL32(4, 10, 19, 150));
            dl->AddLine(P(0, 64), P(W_, 64), IM_COL32(255, 255, 255, 18), 1.2f * g_s);
            logo(dl, 26, 17, 30);
            float lx = 64 + text(dl, F_H2, 20, 64, 32 - text_size(F_H2, 20, "POKEV-RECOMP").y / 2, C_TEXT, "POKEV-RECOMP").x;
            text(dl, F_SMALL, 13, lx + 8, 32 - text_size(F_SMALL, 13, "v").y / 2 + 1, C_MUTED, LARECOMP_VERSION);
            const char *tab_names[N_TABS] = {TR("Play", "Jogar"), TR("Mods", "Mods"), TR("Saves", "Saves"),
                                             TR("Pokémon", "Pokémon"), TR("Cheats", "Cheats"), TR("Settings", "Configurações"),
                                             TR("Files", "Arquivos"), TR("About", "Sobre")};
            float tx = lx + 64;
            for (int i = 0; i < N_TABS; i++) {
                float lbl_w = text_size(F_LABEL, 15, tab_names[i]).x;
                float tw = lbl_w + 28;
                bool cur = g_tab == i;
                ImGui::SetCursorScreenPos(P(tx, 12));
                ImGui::PushID(i);
                bool en = !busy || (i != TAB_SETTINGS && i != TAB_FILES && i != TAB_CHEATS && i != TAB_POKEMON);  // (stay put while a game is being set up)
                ImGui::BeginDisabled(!en);
                if (ui_invisible_button("##tab", S(tw, 40), ImGuiButtonFlags_EnableNav)) g_tab = i;
                ImGui::EndDisabled();
                bool hot = item_hot();
                ImGui::PopID();
                if (cur) {
                    dl->AddRectFilled(P(tx, 12), P(tx + tw, 52), IM_COL32(242, 181, 68, 40), 10 * g_s);
                    dl->AddRectFilled(P(tx + 10, 49), P(tx + tw - 10, 52), C_GOLD, 2 * g_s);
                } else if (hot) dl->AddRectFilled(P(tx, 12), P(tx + tw, 52), IM_COL32(255, 255, 255, 18), 10 * g_s);
                float th = text_size(F_LABEL, 15, tab_names[i]).y;
                text(dl, F_LABEL, 15, tx + 14, 32 - th / 2, cur ? C_GOLD_HI : !en ? IM_COL32(159, 179, 194, 110) : C_SOFT,
                     tab_names[i]);
                tx += tw + 4;
            }
            {  // PT | EN | ES | 中文
                static const struct { const char *label; int lang; float w; } LANGS[] = {
                    {"PT", UI_LANG_PT, 36}, {"EN", UI_LANG_EN, 36}, {"ES", UI_LANG_ES, 36}, {"中文", UI_LANG_ZH, 44}};
                float sw = 158, sx = W_ - 24 - sw, sy = 17, sh = 30;
                dl->AddRectFilled(P(sx, sy), P(sx + sw, sy + sh), IM_COL32(255, 255, 255, 18), sh / 2 * g_s);
                float bx = sx + 3;
                for (int i = 0; i < 4; bx += LANGS[i++].w) {
                    bool on = settings_ui_language() == LANGS[i].lang;
                    float bw = LANGS[i].w;
                    ImGui::SetCursorScreenPos(P(bx, sy + 3));
                    ImGui::PushID(100 + i);
                    if (ui_invisible_button("##lang", S(bw, sh - 6), ImGuiButtonFlags_EnableNav)) {
                        g_settings.ui_lang = LANGS[i].lang;
                        settings_save();
                        lang_update();
                    }
                    bool hot = item_hot();
                    ImGui::PopID();
                    if (on) dl->AddRectFilled(P(bx, sy + 3), P(bx + bw, sy + sh - 3), C_TEXT, (sh - 6) / 2 * g_s);
                    else if (hot) dl->AddRectFilled(P(bx, sy + 3), P(bx + bw, sy + sh - 3), IM_COL32(255, 255, 255, 30), (sh - 6) / 2 * g_s);
                    const char *l = LANGS[i].label;
                    ImVec2 ts = text_size(F_LABEL, 13, l);
                    text(dl, F_LABEL, 13, bx + (bw - ts.x) / 2, sy + (sh - ts.y) / 2, on ? IM_COL32(8, 19, 31, 255) : C_SOFT, l);
                }
            }
            // L / R (Q / E) change pages (not while typing, in a question, or setting a binding)
            int cap_dev;
            bind_capture_active(&cap_dev, NULL, NULL);
            if (!typing && !popup && cap_dev < 0 && !(busy && g_tab == TAB_PLAY)) {
                int step = ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || (g_tab != TAB_SETTINGS && ImGui::IsKeyPressed(ImGuiKey_E, false)) ? 1
                         : ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || (g_tab != TAB_SETTINGS && ImGui::IsKeyPressed(ImGuiKey_Q, false)) ? -1 : 0;
                if (g_tab == TAB_SETTINGS) step = 0;  // (L / R are the settings tabs' own there)
                if (step) g_tab = (g_tab + step + N_TABS) % N_TABS;
            }
            if (g_tab != prev_tab) {
                bind_capture_cancel();
    settings_save();
                if (g_tab == TAB_SETTINGS) { static bool opened; menu_tabs_focus(!opened); opened = true; }
                if (g_tab == TAB_SAVES) g_save_scanned = false;
                if (g_tab == TAB_MODS) g_mods_changed = true;
                if (g_tab == TAB_PLAY) g_focus_play = true;
            }
            }  // end if (use_legacy_shell) top bar
            // B / Esc on a page goes back to Play (handled by AppShell when !use_legacy_shell)
            int cap_dev_back = -1;
            bind_capture_active(&cap_dev_back, NULL, NULL);
            bool back_key = use_legacy_shell && !typing && !popup && cap_dev_back < 0 &&
                            (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));

            pthread_mutex_lock(&g_lock);
            std::string src = g_src, job = g_job;
            bool failed = g_job_failed;
            int fail_code = g_fail;
            std::string fail_detail = g_fail_detail;
            pthread_mutex_unlock(&g_lock);
            bool ready = status.empty();
            Status bar = {C_GREEN, TR("All set · game files checked · game code built",
                                      "Tudo pronto · arquivos verificados · código do jogo compilado")};

            // ================= Play (legacy shell only; AppShell renders HomeView + GamesView)
            if (use_legacy_shell && g_tab == TAB_PLAY) {
                float x = 72, w = fminf(640, W_ - 144);
                {   // Game selector: Pokémon Violet | Pokémon Scarlet (disabled while a build/setup is running)
                    const char *cur_slot = active_slot_name();
                    std::string v_dir = resolve_slot_dir("violet"), s_dir = resolve_slot_dir("scarlet");
                    bool v_ready = check_game_files(v_dir).empty(), s_ready = check_game_files(s_dir).empty();
                    float sw = 186, sh = 30, sy = 64;
                    struct { const char *slot, *label; bool ready; } opts[2] = {
                        {"violet",  "Pokémon Violet",  v_ready},
                        {"scarlet", "Pokémon Scarlet", s_ready},
                    };
                    panel(dl, x, sy, sw * 2 + 8, sh + 6, C_PANEL, IM_COL32(255, 255, 255, 34), 10);
                    for (int gi = 0; gi < 2; gi++) {
                        bool on = !strcmp(cur_slot, opts[gi].slot);
                        float bx = x + 3 + gi * (sw + 2);
                        ImGui::SetCursorScreenPos(P(bx, sy + 3));
                        char bid[32];
                        snprintf(bid, sizeof bid, "##game_%s", opts[gi].slot);
                        if (ui_invisible_button(bid, ImVec2(sw * g_s, sh * g_s), ImGuiButtonFlags_EnableNav) && !busy && !on) {
                            g_settings.active_game = gi == 0 ? ACTIVE_GAME_VIOLET : ACTIVE_GAME_SCARLET;
    settings_save();
                            g_root = resolve_slot_dir(opts[gi].slot);
                            status = check_game_files(g_root);
                            ready = status.empty();
                            g_changing_folder = false;
                            g_save_scanned = false;
                            party_invalidate();
                            pthread_mutex_lock(&g_lock);
                            g_src.clear();
                            g_fail = 0;
                            g_fail_detail.clear();
                            g_job_hint.clear();
                            g_job_failed = false;
                            pthread_mutex_unlock(&g_lock);
                            log_err("[launcher] switched active game to %s (%s)\n", opts[gi].slot, g_root.c_str());
                        }
                        bool hov = ImGui::IsItemHovered() && !busy;
                        ImU32 bg = on ? (gi == 0 ? IM_COL32(138, 102, 224, 235) : IM_COL32(218, 86, 72, 235))
                                      : (hov ? IM_COL32(255, 255, 255, 24) : 0);
                        if (bg) dl->AddRectFilled(P(bx, sy + 3), P(bx + sw, sy + 3 + sh), bg, 8 * g_s);
                        ImVec2 ts = text_size(F_LABEL, 13, opts[gi].label);
                        text(dl, F_LABEL, 13, bx + (sw - ts.x) / 2, sy + 3 + (sh - ts.y) / 2,
                             on ? IM_COL32(255, 255, 255, 255) : (busy ? C_MUTED : C_SOFT), opts[gi].label);
                    }
                }
                if (busy && g_dlc_busy) {
                    // ---- the DLC being added (Files > Add DLC): PLAY comes back once it's there
                    char pct[16];
                    snprintf(pct, sizeof pct, "%d%%", (int)(extract_progress() * 100));
                    page_title(dl, x, 104, TR("DLC", "DLC"), TR("Adding the DLC", "Adicionando a DLC"));
                    text(dl, F_H2, 30, x, 196, C_GOLD_HI, pct);
                } else if (busy) {
                    // ---- setting up: the steps, the bar, PLAY greyed out until it's done
                    float f = test_busy ? 0.62f : extract_progress();
                    bool building = g_build_frac >= 0, icons = job.find("button icons") != std::string::npos;
                    int step = icons ? 2 : building ? 1 : 0;
                    page_title(dl, x, 104, TR("FIRST TIME · ONLY ONCE", "PRIMEIRA VEZ · SÓ ACONTECE UMA VEZ"),
                               TR("Getting the game ready", "Preparando o jogo"));
                    text(dl, F_BODY, 16, x, 196, C_SOFT, TR("Your game files are read and the game's code is compiled for "
                                                            "your processor. You can leave this window open and do "
                                                            "something else.", "Os seus arquivos do jogo são lidos e o "
                                                            "código do jogo é compilado para o seu processador. Pode "
                                                            "deixar esta janela aberta e fazer outra coisa."), w);
                    float cy = 262, ch = 230;
                    panel(dl, x, cy, w, ch);
                    char pct[16];
                    snprintf(pct, sizeof pct, "%d%%", (int)(f * 100));
                    ImVec2 ps = text(dl, F_H2, 30, x + 24, cy + 16, C_GOLD_HI, pct);
                    const char *now_t = step == 0 ? TR("Reading your game files", "Lendo os seus arquivos do jogo")
                                      : step == 1 ? TR("Compiling the game's code", "Compilando o código do jogo")
                                                  : TR("Drawing the button icons", "Desenhando os ícones dos botões");
                    text(dl, F_BODY, 15, x + 34 + ps.x, cy + 16 + ps.y - text_size(F_BODY, 15, now_t).y - 4, C_SOFT, now_t);
                    float by = cy + 24 + ps.y;
                    dl->AddRectFilled(P(x + 24, by), P(x + w - 24, by + 12), IM_COL32(255, 255, 255, 22), 6 * g_s);
                    if (f > 0) dl->AddRectFilledMultiColor(P(x + 24, by), P(x + 24 + (w - 48) * f, by + 12), C_TEAL, C_GOLD,
                                                           C_GOLD, C_TEAL);
                    const char *steps[3] = {TR("Read your game files", "Ler os seus arquivos do jogo"),
                                            TR("Compile the game's code (the longest part)", "Compilar o código do jogo (a parte mais demorada)"),
                                            TR("Draw the button icons", "Desenhar os ícones dos botões")};
                    for (int i = 0; i < 3; i++) {
                        float ly = by + 30 + i * 34;
                        ImU32 c = i < step ? C_TEXT : i == step ? C_GOLD_HI : C_MUTED;
                        if (i < step) icon(dl, IC_CHECK, x + 36, ly + 10, 20, C_GREEN);
                        else if (i == step) {
                            float t = (float)ImGui::GetTime() * 5;
                            dl->AddCircle(P(x + 36, ly + 10), 8 * g_s, IM_COL32(255, 215, 122, 70), 24, 2 * g_s);
                            dl->PathArcTo(P(x + 36, ly + 10), 8 * g_s, t, t + 1.8f, 12);
                            dl->PathStroke(C_GOLD_HI, 0, 2.2f * g_s);
                        } else dl->AddCircle(P(x + 36, ly + 10), 8 * g_s, C_MUTED, 24, 1.6f * g_s);
                        text(dl, F_BODY, 15, x + 56, ly, c, steps[i]);
                    }
                    button("##play_wait", TR("PLAY", "JOGAR"), x, cy + ch + 26, 200, 60, BTN_PRIMARY, false, IC_PLAY, F_BTN, 24);
                    if (button("##cancel_build", TR("Cancel", "Cancelar"), x + 214, cy + ch + 34, 0, 44, BTN_SECONDARY,
                               !g_cancel_build.load() && !test_busy)) {
                        g_cancel_build = true;
                    }
                    text(dl, F_BODY, 14, x, cy + ch + 96, C_MUTED,
                         TR("After an update only what changed is compiled again.",
                            "Depois de atualizações, só o que mudou é compilado de novo."));
                    bar = {C_GOLD, TR("Setting up the game...", "Preparando o jogo...")};
                } else if (!ready || g_changing_folder) {
                    // ---- not set up (or choosing another dump): the folder with the dump + keys, then set up
                    bool rebuild = !ready && src.empty() && check_copied_files(g_root).empty();  // (an update: new code)
                    page_title(dl, x, 104, rebuild ? TR("AFTER AN UPDATE", "DEPOIS DE UMA ATUALIZAÇÃO")
                                                   : (!strcmp(active_slot_name(), "scarlet") ? "POKÉMON SCARLET" : "POKÉMON VIOLET"),
                               rebuild ? TR("The game code needs a rebuild", "O código do jogo precisa ser recompilado")
                                       : TR("Set up the game files to play", "Prepare os arquivos do jogo para jogar"));
                    const char *what = rebuild
                        ? TR("This version of PokeV-Recomp builds the game's code a little differently. Your game files "
                             "are already here: only the code is compiled again (a few minutes).",
                             "Esta versão do PokeV-Recomp compila o código do jogo de um jeito um pouco diferente. Os seus "
                             "arquivos do jogo já estão aqui: só o código é compilado de novo (alguns minutos).")
                        : TR("Choose the folder with your own copy of Pokémon Violet or Scarlet, either way:\n"
                             "· a .nup (one file with the game, its update and DLC, made with the NUP tool): no keys "
                             "needed;\n"
                             "· the game extracted (exefs and romfs folders, as an emulator or your Switch extracts them): "
                             "no keys needed (it has no DLC: put its .nsp and your prod.keys next to them, or add it later in "
                             "Files);\n"
                             "· or your dump: the base game (.xci or .nsp), optionally the update and the DLC (.nsp), and "
                             "the prod.keys from your Switch.\n"
                             "You can also drop the folder (or the .nup) on this window. The game isn't included with "
                             "PokeV-Recomp.",
                             "Escolha a pasta com a sua própria cópia de Pokémon Violet ou Scarlet, de um destes jeitos:\n"
                             "· um .nup (um arquivo com o jogo, a atualização e a DLC, feito com a ferramenta NUP): sem "
                             "precisar de keys;\n"
                             "· o jogo extraído (pastas exefs e romfs, como um emulador ou o seu Switch extraem): sem "
                             "precisar de keys (vem sem a DLC: deixe o .nsp dela e o seu prod.keys ao lado, ou adicione depois "
                             "em Arquivos);\n"
                             "· ou o seu dump: o jogo base (.xci ou .nsp), se quiser a atualização e a DLC (.nsp), e o "
                             "prod.keys do seu Switch.\n"
                             "Também dá para arrastar a pasta (ou o .nup) para esta janela. O jogo não vem com o "
                             "PokeV-Recomp.");
                    float ty = 196 + text(dl, F_BODY, 16, x, 196, C_SOFT, what, w).y + 22;
                    if (!rebuild) {
                        panel(dl, x, ty, w, 64, C_PANEL);
                        icon(dl, IC_FOLDER, x + 30, ty + 32, 22, src.empty() ? C_MUTED : C_TEAL);
                        std::string shown = src.empty() ? TR("No folder chosen yet", "Nenhuma pasta escolhida ainda") : src;
                        dl->PushClipRect(P(x + 50, ty), P(x + w - 150, ty + 64), true);
                        text(dl, F_BODY, 15, x + 52, ty + 32 - text_size(F_BODY, 15, "A").y / 2, src.empty() ? C_MUTED : C_TEXT,
                             shown.c_str());
                        dl->PopClipRect();
                        if (button("##pick", TR("Choose...", "Escolher..."), x + w - 138, ty + 12, 124, 40, BTN_SECONDARY))
                            SDL_ShowOpenFolderDialog(picked, NULL, win, NULL, false);
                        ty += 84;
                    }
                    bool can = rebuild || !src.empty();
                    if (button("##setup", rebuild ? TR("Compile now", "Compilar agora") : TR("Set up the game", "Preparar o jogo"),
                               x, ty, 0, 54, BTN_PRIMARY, can, IC_PLAY, F_LABEL, 17, true)) {
                        pthread_mutex_lock(&g_lock);
                        g_busy = true;
                        pthread_mutex_unlock(&g_lock);
                        pthread_t t;
                        pthread_create(&t, NULL, extract_thread, NULL);
                        pthread_detach(t);
                    }
                    if (g_changing_folder && ready) {
                        if (button("##cancel_folder", TR("Cancel", "Cancelar"), x + 260, ty + 7, 0, 40, BTN_GHOST) || back_key)
                            g_changing_folder = false, g_focus_play = true;
                    }
                    ty += 74;
                    if (failed && fail_code) {  // what went wrong, and what to do
                        std::string hint = fail_detail.empty() ? fail_hint(fail_code, true) : fail_detail + "\n" + fail_hint(fail_code, true);
                        float hh = text_size(F_BODY, 14, hint.c_str(), w - 48).y;
                        panel(dl, x, ty, w, hh + 64, IM_COL32(40, 12, 10, 220), IM_COL32(255, 138, 112, 90));
                        text(dl, F_LABEL, 16, x + 24, ty + 14, C_RED, fail_head(fail_code, true));
                        text(dl, F_BODY, 14, x + 24, ty + 42, C_SOFT, hint.c_str(), w - 48);
                    }
                    bar = failed && fail_code ? Status{C_RED, fail_head(fail_code, true)}
                        : Status{C_GOLD, rebuild ? TR("The game code needs a rebuild", "O código do jogo precisa ser recompilado")
                                                 : TR("Set up the game files to play", "Prepare os arquivos do jogo para jogar")};
                } else {
                    // ---- ready
                    const GameIdentity *gid = game_identity_for_dir(g_root.c_str());
                    const char *title = (gid && strstr(gid->game, "Scarlet")) ? "POKÉMON SCARLET" : "POKÉMON VIOLET";
                    page_title(dl, x, 104, title, TR("Ready to play", "Pronto para jogar"));
                    float ty = 196 + text(dl, F_BODY, 17, x, 196, C_SOFT, TR("Your game files are set up and the game's code "
                                                                              "is compiled for this PC.", "Os seus arquivos do "
                                                                              "jogo estão configurados e o código já foi "
                                                                              "compilado para este PC."), w).y + 18;
                    time_t play_save_t = 0;
                    unsigned long long play_save_b = 0;
                    std::string play_s0 = save_slot0_dir();
                    if (is_dir(play_s0.c_str())) tree_stat(play_s0.c_str(), play_save_t, play_save_b);
                    float cx = x;
                    cx += chip(dl, cx, ty, IC_CHECK, std::string(TR("Version ", "Versão ")) + game_version(g_root) +
                                                      (dlc_count(g_root) ? " + DLC" : TR(" · no DLC", " · sem DLC"))) + 8;
                    int on = mods_on_for_active_count();
                    char mods_t[64];
                    snprintf(mods_t, sizeof mods_t, on == 1 ? TR("1 mod on", "1 mod ativo") : TR("%d mods on", "%d mods ativos"), on);
                    cx += chip(dl, cx, ty, IC_LAYERS, mods_t) + 8;
                    if (play_save_t) chip(dl, cx, ty, IC_SAVE, std::string(TR("Save from ", "Save de ")) + fmt_time(play_save_t));
                    ty += 34 + 34;
                    bool rec_blocked = updater_is_recovery_blocked();
                    bool launch_blocked = rec_blocked;
                    if (rec_blocked) {
                        UpdaterSnapshot rs = updater_get_snapshot();
                        float bh = 112;
                        panel(dl, x, ty - 12, w, bh);
                        dl->AddRect(P(x, ty - 12), P(x + w, ty - 12 + bh), IM_COL32(255, 108, 108, 180), 14 * g_s, 0, 1.5f * g_s);
                        text(dl, F_LABEL, 14, x + 20, ty, C_RED,
                             TR("UPDATE RECOVERY REQUIRED · PLAY DISABLED",
                                "RECUPERAÇÃO DE ATUALIZAÇÃO NECESSÁRIA · JOGAR DESATIVADO"));
                        std::string rmsg = !rs.install_error.empty()
                            ? rs.install_error
                            : std::string(TR("An interrupted update left this installation incomplete. Restore .PokeV-Recomp.update.bak or reinstall.",
                                             "Uma atualização interrompida deixou esta instalação incompleta. Restaure .PokeV-Recomp.update.bak ou reinstale."));
                        text(dl, F_BODY, 14, x + 20, ty + 24, C_TEXT, rmsg.c_str(), w - 40);
                        ty += bh + 10;
                    }
                    bool pressed = button("##play", TR("PLAY", "JOGAR"), x, ty, 0, 68, BTN_PRIMARY, !launch_blocked, IC_PLAY, F_BTN, 26);
                    if (g_focus_play && !launch_blocked) ImGui::SetKeyboardFocusHere(-1), g_focus_play = false;
                    float pw = ImGui::GetItemRectSize().x / g_s;
                    if (button("##chg", TR("Change game folder", "Trocar pasta do jogo"), x + pw + 14, ty + 8, 0, 52, BTN_SECONDARY,
                               true, IC_FOLDER)) {
                        g_changing_folder = true;
                        pthread_mutex_lock(&g_lock);
                        g_src.clear();
                        pthread_mutex_unlock(&g_lock);
                    }
                    float chg_w = ImGui::GetItemRectSize().x / g_s;
                    if (button("##rebuild", TR("Recompile game", "Recompilar jogo"), x + pw + 14 + chg_w + 14, ty + 8, 0, 52, BTN_SECONDARY,
                               true)) {
                        std::string lib = g_root + "/" + GAMELIB_NAME;
                        std::string lib_id = lib + ".id";
                        remove(lib.c_str());
                        remove(lib_id.c_str());
                        g_cancel_build = false;
                        pthread_mutex_lock(&g_lock);
                        g_src.clear();  // empty src triggers compile-only fast path in extract_thread
                        g_busy = true;
                        g_job_failed = false;
                        g_fail = 0;
                        g_fail_detail.clear();
                        pthread_mutex_unlock(&g_lock);
                        pthread_t th;
                        pthread_create(&th, NULL, extract_thread, NULL);
                        pthread_detach(th);
                    }
                    party_icons_kick();
                    raid_tables_kick();
                    menu_font_kick();
                    zukan_units_kick();
                    battle_tower_kick();
                    float py = ty + 68 + 34;
                    if (!dlc_count(g_root)) {  // the DLC isn't in this copy: offered here, where a save made with it is
                                               // about to be played without (issue #202)
                        dlc_button("##playdlc", x, ty + 68 + 18, !busy, g_root, active_slot_name(), win);
                        float dx = x + ImGui::GetItemRectSize().x / g_s + 14;
                        pthread_mutex_lock(&g_lock);
                        std::string msg = g_dlc_root == g_root && g_dlc_failed ? g_dlc_msg : "";
                        pthread_mutex_unlock(&g_lock);
                        const char *t = !msg.empty() ? msg.c_str()
                            : !ryujinx_dlc_cached(active_slot_name()).empty()
                                ? TR("Your DLC was found in Ryujinx: one click adds it here too.",
                                     "A sua DLC foi encontrada no Ryujinx: um clique a adiciona aqui também.")
                                : TR("Do you have the DLC? Choose its file (.nsp) to play The Teal Mask and The Indigo Disk.",
                                     "Você tem a DLC? Escolha o arquivo dela (.nsp) para jogar The Teal Mask e The Indigo Disk.");
                        text(dl, F_BODY, 13, dx, ty + 68 + 22, msg.empty() ? C_SOFT : C_RED, t, x + w - dx);
                        py += 60;
                    }
                    party_panel(dl, x, py, w);
                    if (launch_blocked) {
                        pressed = false;
                        g_play_pending = false;
                        legacy_plugin_play = false;
                        bar = Status{C_RED, TR("Update recovery required — Play disabled",
                                               "Recuperação de atualização necessária — Jogar desativado")};
                    }
                    if (!launch_blocked && g_play_pending) pressed = true, g_play_pending = false;
                    if (pressed && !launch_blocked) legacy_plugin_play = true;
                    if (legacy_plugin_play) {
                        const launcher::PluginPrepResult prep = plugin_prepare(active_slot_name());
                        if (prep.status == launcher::PluginPrepStatus::Ready) {
                            pressed = true;
                            legacy_plugin_play = false;
                        } else if (prep.status == launcher::PluginPrepStatus::Preparing) {
                            pressed = false;
                        } else {
                            pressed = false;
                            legacy_plugin_play = false;
                        }
                    }
                    {
                        std::string prep_mod;
                        if (g_plugin_prep.is_preparing(&prep_mod))
                            bar = Status{C_GOLD, TR("Preparing the code of ", "Preparando o código de ") + prep_mod + "..."};
                        else if (!g_plugin_msg.empty())
                            bar = Status{C_RED, g_plugin_msg};
                    }
                    if (pressed && !launch_blocked) {  // first PLAY ever: the aspect ratio question, how to reach our menu
                        if (!g_settings.aspect_asked) ImGui::OpenPopup("##aspect");
                        else if (units_question_due()) ImGui::OpenPopup("##units");
                        else if (!g_settings.menu_tip_seen) ImGui::OpenPopup("##menutip");
                        else play = true;
                    }
                    if (g_tip_test) ImGui::OpenPopup(g_settings.aspect_asked ? "##menutip" : "##aspect"), g_tip_test = false;
                    if (g_units_test) ImGui::OpenPopup("##units"), g_units_test = false;
                    if (aspect_prompt(s)) {
                        if (units_question_due()) ImGui::OpenPopup("##units");
                        else if (g_settings.menu_tip_seen) { if (!launch_blocked) play = true; }
                        else ImGui::OpenPopup("##menutip");
                    }
                    if (units_prompt(s)) {
                        if (g_settings.menu_tip_seen) { if (!launch_blocked) play = true; }
                        else ImGui::OpenPopup("##menutip");
                    }
                    if (menu_tip(s) && !launch_blocked) play = true;
                }
            }

            // ================= Mods
            if (g_tab == TAB_MODS) {
                float x = 56, w = W_ - 112, y = 88;
                ImVec2 ts = text(dl, F_H1, 36, x, y, C_TEXT, TR("Mods", "Mods"));
                char cnt[64];
                snprintf(cnt, sizeof cnt, TR("%d of %d on", "%d de %d ativos"), mods_on_count(), (int)g_mods.size());
                float cw = text_size(F_LABEL, 13, cnt).x + 24;
                dl->AddRectFilled(P(x + ts.x + 14, y + ts.y / 2 - 13), P(x + ts.x + 14 + cw, y + ts.y / 2 + 13),
                                  IM_COL32(63, 208, 201, 40), 13 * g_s);
                text(dl, F_LABEL, 13, x + ts.x + 26, y + ts.y / 2 - text_size(F_LABEL, 13, cnt).y / 2, IM_COL32(127, 230, 224, 255), cnt);
                if (button("##openmods", TR("Open mods folder", "Abrir pasta de mods"), x + w - 220, y + 6, 220, 44, BTN_SECONDARY,
                           true, IC_FOLDER)) {
                    mkdir("mods", 0755);
                    reveal_folder("mods");
                }
                y += ts.y + 10;
                y += text(dl, F_BODY, 15, x, y, C_SOFT, TR("Shared mod library (mods/<name>/romfs): new mods apply to both "
                                                          "Violet and Scarlet by default (not a compatibility guarantee for "
                                                          "title-specific mods). Toggle global or per-game application below.",
                                                          "Biblioteca compartilhada (mods/<nome>/romfs): novos mods são "
                                                          "aplicados a Violet e Scarlet por padrão (sem garantia de "
                                                          "compatibilidade para mods exclusivos de uma versão)."), w).y + 16;
                {   // the PT-BR translation: PKG Traduções' download and their credit (installed: a pointer to its row)
                    bool have = false;
                    for (auto &m : g_mods) have |= mod_is_ptbr(m.name);
                    float ch = 92;
                    dl->AddRectFilled(P(x, y), P(x + w, y + ch), IM_COL32(242, 181, 68, 26), 14 * g_s);
                    dl->AddRect(P(x, y), P(x + w, y + ch), IM_COL32(242, 181, 68, 110), 14 * g_s, 0, 1.2f * g_s);
                    text(dl, F_LABEL, 17, x + 20, y + 14, C_GOLD_HI,
                         TR("Brazilian Portuguese translation - by PKG Traduções", "Tradução para português do Brasil - por PKG Traduções"));
                    text(dl, F_BODY, 13, x + 20, y + 42, C_SOFT,
                         have ? TR("Installed: switch it on or off in the list below. Translation credits: PKG Traduções "
                                   "(pkgtraducoes.com.br).", "Instalada: ligue ou desligue na lista abaixo. Créditos da tradução: "
                                   "PKG Traduções (pkgtraducoes.com.br).")
                              : TR("Download it, then drop the archive on this window (or use Install a mod below). "
                                   "Translation credits: PKG Traduções.", "Baixe e depois arraste o arquivo para esta janela (ou use "
                                   "Instalar um mod, aqui embaixo). Créditos da tradução: PKG Traduções."), w - 470);
                    if (!have && button("##ptbr_dl", TR("Download", "Baixar"), x + w - 432, y + 24, 200, 44, BTN_PRIMARY, true, IC_GLOBE)) {
                        const char *u = getenv("LARECOMP_PTBR_URL");
                        SDL_OpenURL(u && *u ? u : PTBR_DOWNLOAD_URL);
                    }
                    if (button("##ptbr_site", TR("PKG's site", "Site da PKG"), x + w - 220, y + 24, 200, 44, BTN_SECONDARY, true, IC_GLOBE))
                        SDL_OpenURL(PTBR_SITE_URL);
                    y += ch + 14;
                }
                float list_h = H_ - 48 - 24 - 112 - 16 - y;
                ImGui::SetCursorScreenPos(P(x, y));
                ImGui::BeginChild("##modlist", S(w, list_h), 0, ImGuiWindowFlags_NavFlattened);
                ImDrawList *cl = ImGui::GetWindowDrawList();
                int move_from = -1, move_to = -1, remove_at = -1;
                bool changed = false;
                if (g_mods.empty()) {
                    ImVec2 o = ImGui::GetCursorScreenPos();
                    cl->AddText(F_BODY, 15 * g_fb * g_s, ImVec2(o.x, o.y + 10 * g_s), C_MUTED,
                                TR("No mods yet. Install one below, or drop a .zip / folder on this window.",
                                   "Nenhum mod ainda. Instale um aqui embaixo, ou arraste um .zip / pasta para esta janela."));
                }
                for (int i = 0; i < (int)g_mods.size(); i++) {
                    ModEntry &m = g_mods[i];
                    ImVec2 o = ImGui::GetCursorScreenPos();
                    float rw = w - 16, rh = 64;
                    ImVec2 save_o = g_o;
                    g_o = ImVec2(o.x - 0, o.y);  // (row-local coordinates for the helpers)
                    cl->AddRectFilled(P(0, 0), P(rw, rh), m.on ? C_PANEL : IM_COL32(8, 19, 31, 170), 14 * g_s);
                    cl->AddRect(P(0, 0), P(rw, rh), C_LINE, 14 * g_s, 0, 1.2f * g_s);
                    cl->AddRectFilled(P(12, 10), P(56, 54), m.on ? IM_COL32(63, 208, 201, 36) : IM_COL32(255, 255, 255, 16), 10 * g_s);
                    std::string ini = launcher::mod_badge_initials(m.name);
                    ImVec2 is = text_size(F_H2, 16, ini.c_str());
                    text(cl, F_H2, 16, 34 - is.x / 2, 32 - is.y / 2, m.on ? IM_COL32(127, 230, 224, 255) : C_MUTED, ini.c_str());
                    text(cl, F_LABEL, 17, 70, 10, m.on ? C_TEXT : C_SOFT, m.name.c_str());
                    char sub[400];
                    snprintf(sub, sizeof sub,
                             TR("%d files · mods/%s%s · Violet: %s · Scarlet: %s%s",
                                "%d arquivos · mods/%s%s · Violet: %s · Scarlet: %s%s"),
                             m.files, m.name.c_str(),
                             mod_is_ptbr(m.name) ? TR(" · by PKG Traduções", " · por PKG Traduções") : "",
                             (m.on && m.violet) ? TR("on", "sim") : TR("off", "não"),
                             (m.on && m.scarlet) ? TR("on", "sim") : TR("off", "não"),
                             m.on ? "" : TR(" · global off", " · desligado"));
                    // (first in the line: an archive's name is long, and what passes the buttons is cut)
                    std::string line = m.code ? std::string(TR("Its code doesn't run here · ", "O código dele não roda aqui · ")) + sub : sub;
                    float bx = rw - 16 - 54 - 3 * 44 - 164;
                    cl->PushClipRect(P(0, 0), P(bx - 10, rh), true);
                    text(cl, F_BODY, 13, 70, 36, m.code && m.on ? C_GOLD : C_MUTED, line.c_str());
                    cl->PopClipRect();
                    ImGui::PushID(i);
                    if (button("##v", "Violet", bx, 16, 74, 32, (m.on && m.violet) ? BTN_PRIMARY : BTN_SECONDARY, m.on, 0,
                               F_LABEL, 12, false)) {
                        m.violet = !m.violet;
                        changed = true;
                    }
                    if (button("##s", "Scarlet", bx + 80, 16, 74, 32, (m.on && m.scarlet) ? BTN_PRIMARY : BTN_SECONDARY, m.on,
                               0, F_LABEL, 12, false)) {
                        m.scarlet = !m.scarlet;
                        changed = true;
                    }
                    float tx_on = bx + 164;
                    if (toggle("##on", &m.on, tx_on, 17)) changed = true;
                    if (button("##up", "", tx_on + 66, 14, 36, 36, BTN_GHOST, i > 0, IC_CHEV_UP)) move_from = i, move_to = i - 1;
                    if (button("##dn", "", tx_on + 106, 14, 36, 36, BTN_GHOST, i + 1 < (int)g_mods.size(), IC_CHEV_DOWN))
                        move_from = i, move_to = i + 1;
                    if (button("##rm", "", tx_on + 146, 14, 36, 36, BTN_GHOST, true, IC_TRASH)) remove_at = i;
                    ImGui::PopID();
                    g_o = save_o;
                    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + (rh + 10) * g_s));
                    ImGui::Dummy(ImVec2(1, 0));
                }
                ImGui::EndChild();
                if (move_from >= 0) std::swap(g_mods[move_from], g_mods[move_to]), changed = true;
                static std::string confirm_name;
                if (remove_at >= 0) confirm_name = g_mods[remove_at].name, ImGui::OpenPopup("##rmmod");
                if (begin_question("##rmmod", s)) {
                    ImGui::PushTextWrapPos(0);
                    ImGui::Text(TR("Delete the mod \"%s\"?", "Apagar o mod \"%s\"?"), confirm_name.c_str());
                    ImGui::TextDisabled("%s", TR("Its folder in mods/ is deleted. To keep it, just switch it off.",
                                                 "A pasta dele em mods/ é apagada. Para guardar, é só desligar."));
                    ImGui::PopTextWrapPos();
                    ImGui::Dummy(ImVec2(0, 10 * s));
                    if (ImGui::Button(TR("Delete", "Apagar"), ImVec2(220 * s, 44 * s))) {
                        plat_remove_tree(("mods/" + confirm_name).c_str());
                        log_err("[launcher] mod deleted: %s\n", confirm_name.c_str());
                        g_mods_changed = true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    ImGui::SetItemDefaultFocus();
                    if (ImGui::Button(TR("Cancel", "Cancelar"), ImVec2(220 * s, 44 * s)) ||
                        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                        ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                if (changed) { mods_store(); controller.mark_refresh_needed(); }
                // install: a big drop zone (also a button: the file picker)
                float zy = H_ - 48 - 24 - 112;
                bool mbusy = g_mod_busy;
                static const SDL_DialogFileFilter mod_f[] = {{"Mods (.zip, .rar, .7z)", "zip;rar;7z"}};
                if (button("##install", "", x, zy, w - 236, 112, BTN_GHOST, !mbusy))
                    SDL_ShowOpenFileDialog(picked_mod, NULL, win, mod_f, 1, NULL, false);
                ImVec2 a = P(x, zy), b = P(x + w - 236, zy + 112);
                {  // the dashed border
                    float seg = 14 * g_s, gap = 8 * g_s;
                    for (float px = a.x; px < b.x; px += seg + gap) {
                        dl->AddLine(ImVec2(px, a.y), ImVec2(fminf(px + seg, b.x), a.y), IM_COL32(242, 181, 68, 130), 2 * g_s);
                        dl->AddLine(ImVec2(px, b.y), ImVec2(fminf(px + seg, b.x), b.y), IM_COL32(242, 181, 68, 130), 2 * g_s);
                    }
                    for (float py = a.y; py < b.y; py += seg + gap) {
                        dl->AddLine(ImVec2(a.x, py), ImVec2(a.x, fminf(py + seg, b.y)), IM_COL32(242, 181, 68, 130), 2 * g_s);
                        dl->AddLine(ImVec2(b.x, py), ImVec2(b.x, fminf(py + seg, b.y)), IM_COL32(242, 181, 68, 130), 2 * g_s);
                    }
                }
                icon(dl, IC_UP_ARROW, x + 46, zy + 56, 30, C_GOLD);
                text(dl, F_LABEL, 18, x + 78, zy + 26, C_TEXT, mbusy ? TR("Installing...", "Instalando...") : TR("Install a mod", "Instalar um mod"));
                text(dl, F_BODY, 14, x + 78, zy + 56, C_SOFT, TR("Drop a .zip, .rar, .7z or a folder here, or click to choose a file",
                                                                 "Arraste um .zip, .rar, .7z ou uma pasta para cá, ou clique para escolher"),
                     w - 236 - 100);
                if (button("##installdir", TR("Install a folder...", "Instalar pasta..."), x + w - 220, zy + 34, 220, 44,
                           BTN_SECONDARY, !mbusy, IC_FOLDER))
                    SDL_ShowOpenFolderDialog(picked_mod, NULL, win, NULL, false);
                pthread_mutex_lock(&g_mod_lock);
                std::string mm = g_mod_msg;
                bool mf = g_mod_failed;
                pthread_mutex_unlock(&g_mod_lock);
                bar = mbusy ? Status{C_GOLD, TR("Installing a mod...", "Instalando um mod...")}
                    : !mm.empty() ? Status{mf ? C_RED : C_GREEN, mm}
                    : Status{C_TEAL, TR("Changes apply from the next game start", "As mudanças valem a partir do próximo início do jogo")};
                if (back_key) g_tab = TAB_PLAY, g_focus_play = true;
            }

            // ================= Saves
            if (g_tab == TAB_SAVES) {
                import_save();  // (a folder picked or dropped: runs here, on the UI thread)
                save_export();
                static std::string last_msg;
                if (g_save_msg != last_msg) { last_msg = g_save_msg; g_save_scanned = false; controller.mark_refresh_needed(); }
                const char *cur_save_slot = saves_slot_name();
                if (!g_save_scanned) saves_scan();
                float x = 56, gap = 20, cw = (W_ - 112 - gap) / 2, y = 88, h = H_ - 48 - 24 - y;
                panel(dl, x, y, cw, h);
                float ly = y + 20;
                const char *s_title = !strcmp(cur_save_slot, "scarlet") ? TR("Saves · Scarlet", "Saves · Scarlet")
                                                                        : TR("Saves · Violet", "Saves · Violet");
                ly += text(dl, F_H1, 30, x + 26, ly, C_TEXT, s_title).y + 8;
                {   // Independent Violet | Scarlet selector for Saves (does not change Play selection)
                    float sw = (cw - 60) / 2, sh = 30;
                    struct { const char *slot, *label; } sopts[2] = {
                        {"violet", "Pokémon Violet"}, {"scarlet", "Pokémon Scarlet"},
                    };
                    panel(dl, x + 26, ly, cw - 52, sh + 6, IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 34), 10);
                    for (int gi = 0; gi < 2; gi++) {
                        bool on = !strcmp(cur_save_slot, sopts[gi].slot);
                        float sbx = x + 29 + gi * (sw + 2);
                        ImGui::SetCursorScreenPos(P(sbx, ly + 3));
                        char bid[32];
                        snprintf(bid, sizeof bid, "##saves_game_%s", sopts[gi].slot);
                        if (ui_invisible_button(bid, ImVec2(sw * g_s, sh * g_s), ImGuiButtonFlags_EnableNav) && !on) {
                            g_saves_slot = sopts[gi].slot;
                            g_save_scanned = false;
                            g_save_msg.clear();
                            cur_save_slot = saves_slot_name();
                            saves_scan();
                        }
                        bool hov = ImGui::IsItemHovered();
                        ImU32 bg = on ? (gi == 0 ? IM_COL32(138, 102, 224, 235) : IM_COL32(218, 86, 72, 235))
                                      : (hov ? IM_COL32(255, 255, 255, 24) : 0);
                        if (bg) dl->AddRectFilled(P(sbx, ly + 3), P(sbx + sw, ly + 3 + sh), bg, 8 * g_s);
                        ImVec2 ts = text_size(F_LABEL, 13, sopts[gi].label);
                        text(dl, F_LABEL, 13, sbx + (sw - ts.x) / 2, ly + 3 + (sh - ts.y) / 2,
                             on ? IM_COL32(255, 255, 255, 255) : C_SOFT, sopts[gi].label);
                    }
                    ly += sh + 14;
                }
                panel(dl, x + 26, ly, cw - 52, 92, IM_COL32(63, 208, 201, 26), IM_COL32(63, 208, 201, 90), 14);
                text(dl, F_SMALL, 12, x + 44, ly + 12, C_TEAL, TR("CURRENT SAVE", "SAVE ATUAL"));
                std::string cur = g_save_time ? std::string(TR("Saved ", "Salvo em ")) + fmt_time(g_save_time)
                                              : TR("No save yet", "Nenhum save ainda");
                text(dl, F_H2, 20, x + 44, ly + 30, C_TEXT, cur.c_str());
                text(dl, F_BODY, 13, x + 44, ly + 62, C_SOFT,
                     g_save_time ? (fmt_size(g_save_bytes) + " · " + save_slot0_for_slot(cur_save_slot)).c_str()
                                 : save_slot0_for_slot(cur_save_slot).c_str());
                ly += 106;
                float bx = x + 26;
                if (button("##import", TR("Import save...", "Importar save..."), bx, ly, 0, 44, BTN_PRIMARY, true, IC_UP_ARROW,
                           F_LABEL, 15, false))
                    SDL_ShowOpenFolderDialog(picked_save, NULL, win, NULL, false);
                bx += ImGui::GetItemRectSize().x / g_s + 10;
                static const SDL_DialogFileFilter zip_f[] = {{"Zip", "zip"}};
                std::string exp_name = std::string("PokeV-Recomp ") + cur_save_slot + " save.zip";
                if (button("##export", TR("Export (.zip)", "Exportar (.zip)"), bx, ly, 0, 44, BTN_SECONDARY, g_save_time != 0,
                           IC_DOWN_ARROW))
                    SDL_ShowSaveFileDialog(picked_export, NULL, win, zip_f, 1, exp_name.c_str());
                bx += ImGui::GetItemRectSize().x / g_s + 10;
                if (button("##opensave", TR("Open folder", "Abrir pasta"), bx, ly, 0, 44, BTN_SECONDARY, true, IC_FOLDER)) {
                    std::string sr = save_root_for_slot(cur_save_slot);
                    ensure_save_root(sr);
                    reveal_folder(sr);
                }
                ly += 58;
                const char *from = TR("Where from: a JKSV backup (modded Switch: JKSV/Pokémon Violet/...), a save from "
                                      "an emulator or from another copy of PokeV-Recomp. Choose the folder holding the file "
                                      "\"main\", or drop it (or a .zip) on this window. Your current save becomes a backup "
                                      "first, so nothing is lost. The save must be from the same game version or older.",
                                      "De onde: um backup do JKSV (Switch desbloqueado: JKSV/Pokémon Violet/...), um "
                                      "save de emulador ou de outra cópia do PokeV-Recomp. Escolha a pasta com o arquivo "
                                      "\"main\", ou arraste ela (ou um .zip) para esta janela. O save atual vira um backup "
                                      "antes, então nada se perde. O save precisa ser da mesma versão do jogo ou mais antiga.");
                float fh = text_size(F_BODY, 14, from, cw - 92).y;
                panel(dl, x + 26, ly, cw - 52, fh + 32, IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 40), 14);
                text(dl, F_BODY, 14, x + 46, ly + 16, C_SOFT, from, cw - 92);
                ly += fh + 48;
                if (!g_save_msg.empty())
                    text(dl, F_BODY, 14, x + 26, ly, g_save_failed ? C_RED : C_GREEN, g_save_msg.c_str(), cw - 52);

                float rx = x + cw + gap;
                panel(dl, rx, y, cw, h);
                ImVec2 bt = text(dl, F_H2, 24, rx + 26, y + 22, C_TEXT, TR("Backups", "Backups"));
                text(dl, F_BODY, 13, rx + 36 + bt.x, y + 22 + bt.y - text_size(F_BODY, 13, "A").y - 4, C_MUTED,
                     TR("made on their own before an import or a restore", "feitos sozinhos antes de importar ou restaurar"));
                ImGui::SetCursorScreenPos(P(rx + 20, y + 30 + bt.y));
                ImGui::BeginChild("##backups", S(cw - 40, h - 46 - bt.y - 34), 0, ImGuiWindowFlags_NavFlattened);
                ImDrawList *cl = ImGui::GetWindowDrawList();
                static std::string confirm_dir;
                if (g_backups.empty()) {
                    ImVec2 o = ImGui::GetCursorScreenPos();
                    cl->AddText(F_BODY, 14 * g_fb * g_s, ImVec2(o.x + 6 * g_s, o.y + 8 * g_s), C_MUTED,
                                TR("No backups yet.", "Nenhum backup ainda."));
                }
                for (size_t i = 0; i < g_backups.size(); i++) {
                    ImVec2 o = ImGui::GetCursorScreenPos();
                    ImVec2 save_o = g_o;
                    g_o = o;
                    float rw = cw - 56, rh = 58;
                    cl->AddRectFilled(P(0, 0), P(rw, rh), IM_COL32(255, 255, 255, 13), 12 * g_s);
                    icon(cl, IC_RESTORE, 26, 29, 20, C_MUTED);
                    text(cl, F_LABEL, 15, 50, 9, C_TEXT, fmt_time(g_backups[i].when).c_str());
                    text(cl, F_BODY, 12, 50, 32, C_MUTED, g_backups[i].dir.c_str());
                    ImGui::PushID((int)i);
                    if (button("##restore", TR("Restore", "Restaurar"), rw - 128, 11, 116, 36, BTN_SECONDARY))
                        confirm_dir = g_backups[i].dir, ImGui::OpenPopup("##restore_q");
                    if (begin_question("##restore_q", s)) {
                        ImGui::PushTextWrapPos(0);
                        ImGui::TextUnformatted(TR("Restore this backup?", "Restaurar este backup?"));
                        ImGui::TextDisabled("%s", TR("The save you have now becomes a backup too.",
                                                     "O save que você tem agora também vira um backup."));
                        ImGui::PopTextWrapPos();
                        ImGui::Dummy(ImVec2(0, 10 * s));
                        if (ImGui::Button(TR("Restore", "Restaurar"), ImVec2(220 * s, 44 * s))) {
                            save_restore(confirm_dir);
                            controller.mark_refresh_needed();
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::SameLine();
                        ImGui::SetItemDefaultFocus();
                        if (ImGui::Button(TR("Cancel", "Cancelar"), ImVec2(220 * s, 44 * s)) ||
                            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                            ImGui::CloseCurrentPopup();
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                    g_o = save_o;
                    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + (rh + 8) * g_s));
                    ImGui::Dummy(ImVec2(1, 0));
                }
                ImGui::EndChild();
                bar = {C_TEAL, TR("Saves live in the save folder next to PokeV-Recomp", "Os saves ficam na pasta save, ao lado do PokeV-Recomp")};
                if (back_key) g_tab = TAB_PLAY, g_focus_play = true;
            }

            // ================= Cheats: safe save-backed cheats (PKHeX.Core via zaimport --cheat)
            if (g_tab == TAB_POKEMON) {
                pokemon_page(dl, bar);
                if (back_key) g_tab = TAB_PLAY, g_focus_play = true;
            }

            if (g_tab == TAB_CHEATS) {
                float x = 36, y = 84, w = W_ - 72, h = H_ - 134;
                panel(dl, x, y, w, h);
                const char *cur_cheat_slot = cheats_slot_name();
                float ly = y + 22;
                text(dl, F_H1, 30, x + 26, ly, C_TEXT, TR("Cheats", "Cheats"));

                // Independent Violet | Scarlet selector (never changes Play selection)
                {
                    float sw = 180, sh = 30, sx = x + w - 26 - (sw * 2 + 8);
                    struct { const char *slot, *label; } copts[2] = {
                        {"violet", "Pokémon Violet"}, {"scarlet", "Pokémon Scarlet"},
                    };
                    panel(dl, sx - 3, ly, sw * 2 + 8, sh + 6, IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 34), 10);
                    for (int gi = 0; gi < 2; gi++) {
                        bool on = !strcmp(cur_cheat_slot, copts[gi].slot);
                        float sbx = sx + gi * (sw + 2);
                        ImGui::SetCursorScreenPos(P(sbx, ly + 3));
                        char bid[32];
                        snprintf(bid, sizeof bid, "##cheats_game_%s", copts[gi].slot);
                        if (ui_invisible_button(bid, ImVec2(sw * g_s, sh * g_s), ImGuiButtonFlags_EnableNav) && !on) {
                            g_cheats_slot = copts[gi].slot;
                            g_cheat_msg.clear();
                            cur_cheat_slot = cheats_slot_name();
                            for (auto &c : g_cheats) c.applied = false;
                        }
                        bool hov = ImGui::IsItemHovered();
                        ImU32 bg = on ? (gi == 0 ? IM_COL32(138, 102, 224, 235) : IM_COL32(218, 86, 72, 235))
                                      : (hov ? IM_COL32(255, 255, 255, 24) : 0);
                        if (bg) dl->AddRectFilled(P(sbx, ly + 3), P(sbx + sw, ly + 3 + sh), bg, 8 * g_s);
                        ImVec2 ts = text_size(F_LABEL, 13, copts[gi].label);
                        text(dl, F_LABEL, 13, sbx + (sw - ts.x) / 2, ly + 3 + (sh - ts.y) / 2,
                             on ? IM_COL32(255, 255, 255, 255) : C_SOFT, copts[gi].label);
                    }
                }
                ly += 44;

                std::string s0 = save_slot0_for_slot(cur_cheat_slot), main_path = s0 + "/main";
                bool has_save = file_exists(main_path);
                time_t st = 0;
                unsigned long long sb = 0;
                if (has_save) tree_stat(s0.c_str(), st, sb);
                panel(dl, x + 26, ly, w - 52, 52,
                      has_save ? IM_COL32(63, 208, 201, 20) : IM_COL32(242, 181, 68, 20),
                      has_save ? IM_COL32(63, 208, 201, 70) : IM_COL32(242, 181, 68, 70), 12);
                text(dl, F_LABEL, 14, x + 42, ly + 8, has_save ? C_TEAL : C_GOLD_HI,
                     has_save ? TR("Target save ready (automatic backup created before every edit)",
                                   "Save alvo pronto (backup automático criado antes de cada edição)")
                              : TR("No save file found for this game yet", "Nenhum save encontrado para este jogo ainda"));
                text(dl, F_BODY, 12, x + 42, ly + 28, C_SOFT,
                     has_save ? (main_path + " · " + fmt_size(sb) + " · " + fmt_time(st)).c_str() : main_path.c_str());
                ly += 64;

                // Category filter pills + search box + Apply All in Category
                const char *cat_names[N_CHEAT_CATS] = {TR("All", "Todos"), TR("Items", "Itens"), TR("Training", "Treino"), TR("TMs", "TMs"),
                                                       TR("Shiny Cheats", "Cheats de Shiny")};
                float cx = x + 26;
                for (int ci = 0; ci < N_CHEAT_CATS; ci++) {
                    float cw_btn = text_size(F_LABEL, 13, cat_names[ci]).x + 26;
                    bool on = g_cheat_cat == ci;
                    ImGui::SetCursorScreenPos(P(cx, ly));
                    ImGui::PushID(500 + ci);
                    if (ui_invisible_button("##cheat_cat", ImVec2(cw_btn * g_s, 32 * g_s), ImGuiButtonFlags_EnableNav)) g_cheat_cat = ci;
                    bool hov = ImGui::IsItemHovered();
                    ImGui::PopID();
                    dl->AddRectFilled(P(cx, ly), P(cx + cw_btn, ly + 32),
                                      on ? IM_COL32(63, 208, 201, 48) : (hov ? IM_COL32(255, 255, 255, 22) : IM_COL32(255, 255, 255, 10)),
                                      8 * g_s);
                    if (on) dl->AddRect(P(cx, ly), P(cx + cw_btn, ly + 32), C_TEAL, 8 * g_s, 0, 1.2f * g_s);
                    ImVec2 ts = text_size(F_LABEL, 13, cat_names[ci]);
                    text(dl, F_LABEL, 13, cx + (cw_btn - ts.x) / 2, ly + (32 - ts.y) / 2, on ? C_TEAL : C_SOFT, cat_names[ci]);
                    cx += cw_btn + 8;
                }

                float apply_all_w = 220;
                float search_w = (x + w - 26 - apply_all_w - 12) - (cx + 8);
                if (search_w < 160) search_w = 160;
                ImGui::SetCursorScreenPos(P(cx + 8, ly));
                ImGui::PushItemWidth(search_w * g_s);
                ui_input_text("##cheat_search", g_cheat_search, sizeof g_cheat_search, 0,
                              TR("Search cheats...", "Buscar cheats..."), TR("Search cheats...", "Buscar cheats..."));
                ImGui::PopItemWidth();

                std::vector<int> visible;
                std::string needle = lower(g_cheat_search);
                int n_cheats = (int)(sizeof g_cheats / sizeof *g_cheats);
                for (int i = 0; i < n_cheats; i++) {
                    if (g_cheat_cat != CHEAT_CAT_ALL && g_cheats[i].category != g_cheat_cat) continue;
                    if (!needle.empty()) {
                        std::string hay = lower(g_cheats[i].name_en) + " " + lower(g_cheats[i].name_pt) + " " +
                                          lower(g_cheats[i].desc_en) + " " + lower(g_cheats[i].desc_pt) + " " +
                                          lower(TR(g_cheats[i].name_en, "")) + " " + lower(TR(g_cheats[i].desc_en, ""));
                        if (hay.find(needle) == std::string::npos) continue;
                    }
                    visible.push_back(i);
                }

                if (button("##apply_cat", TR("Apply all in category", "Aplicar tudo na categoria"),
                           x + w - 26 - apply_all_w, ly - 2, apply_all_w, 36, BTN_PRIMARY, has_save && !visible.empty(),
                           IC_CHECK, F_LABEL, 13, false)) {
                    std::vector<int> batch;  // (toggles only switch one at a time, from their own row)
                    for (int i : visible)
                        if (!g_cheats[i].toggle && !g_cheats[i].runtime) batch.push_back(i);
                    cheats_apply(cur_cheat_slot, batch);
                }
                ly += 46;

                float msg_h = g_cheat_msg.empty() ? 0 : 30;
                float list_h = (y + h - 18 - msg_h) - ly;
                if (list_h < 120) list_h = 120;
                ImGui::SetCursorScreenPos(P(x + 20, ly));
                ImGui::BeginChild("##cheats_list", S(w - 40, list_h), 0, ImGuiWindowFlags_NavFlattened);
                ImDrawList *cl = ImGui::GetWindowDrawList();
                if (visible.empty()) {
                    ImVec2 o = ImGui::GetCursorScreenPos();
                    cl->AddText(F_BODY, 14 * g_fb * g_s, ImVec2(o.x + 8 * g_s, o.y + 10 * g_s), C_MUTED,
                                TR("No cheats match your filter.", "Nenhum cheat corresponde ao filtro."));
                }
                for (int idx : visible) {
                    CheatEntry &c = g_cheats[idx];
                    ImVec2 o = ImGui::GetCursorScreenPos();
                    ImVec2 save_o = g_o;
                    g_o = o;
                    float rw = w - 56, rh = 68;
                    cl->AddRectFilled(P(0, 0), P(rw, rh), IM_COL32(255, 255, 255, 13), 12 * g_s);
                    const char *cname = TR(c.name_en, c.name_pt);
                    const char *cdesc = TR(c.desc_en, c.desc_pt);
                    const char *ccat = cat_names[c.category >= 1 && c.category < N_CHEAT_CATS ? c.category : 0];

                    ImVec2 nt = text(cl, F_LABEL, 16, 18, 12, C_TEXT, cname);
                    text(cl, F_SMALL, 12, 28 + nt.x, 14, C_TEAL, ccat);
                    if (c.applied) {
                        const char *ok_lbl = TR("Applied", "Aplicado");
                        float bx_ok = 40 + nt.x + text_size(F_SMALL, 12, ccat).x;
                        float bw_ok = text_size(F_SMALL, 12, ok_lbl).x + 16;
                        cl->AddRectFilled(P(bx_ok, 11), P(bx_ok + bw_ok, 31), IM_COL32(78, 203, 138, 42), 6 * g_s);
                        text(cl, F_SMALL, 12, bx_ok + 8, 14, C_GREEN, ok_lbl);
                    }
                    text(cl, F_BODY, 13, 18, 38, C_SOFT, cdesc);

                    ImGui::PushID(idx);
                    float rx = rw - 126;
                    if (c.runtime && !strcmp(c.id, "higher_shiny_rate")) {
                        // The base odds, one tier a press (issue #183), isolated per game slot (Violet vs Scarlet):
                        // 1/4096 is the option off. A multiplier typed in larecomp.ini that is no tier shows as "16x"
                        // and stays until a button is pressed.
                        uint32_t rate = rt_sv_shiny_rate_effective(
                            settings_sv_higher_shiny_rate_for(&g_settings, cur_cheat_slot),
                            settings_sv_shiny_rate_for(&g_settings, cur_cheat_slot));
                        uint32_t less = rt_sv_shiny_tier_step(rate, -1), more = rt_sv_shiny_tier_step(rate, 1), want = rate;
                        float bw = 32, lw = 84, sx = rx + 112 - (bw * 2 + lw + 12);
                        if (button("##odds_less", "-", sx, 16, bw, 36, BTN_SECONDARY, less != rate, IC_NONE, F_LABEL, 15, false)) want = less;
                        if (button("##odds_more", "+", sx + bw + lw + 12, 16, bw, 36, BTN_SECONDARY, more != rate, IC_NONE, F_LABEL, 15, false)) want = more;
                        cl->AddRectFilled(P(sx + bw + 6, 16), P(sx + bw + 6 + lw, 52), IM_COL32(0, 0, 0, 60), 8 * g_s);
                        char odds[24];
                        rt_sv_shiny_tier_label(odds, sizeof odds, rate);
                        ImVec2 ots = text_size(F_LABEL, 14, odds);
                        text(cl, F_LABEL, 14, sx + bw + 6 + (lw - ots.x) / 2, 16 + (36 - ots.y) / 2, rate > 1 ? C_GREEN : C_SOFT, odds);
                        if (want != rate) {
                            settings_set_sv_shiny_rate_for(&g_settings, cur_cheat_slot, (int)want);
                            settings_save();
                            log_err("[launcher] %s (%s): %ux\n", c.id, cur_cheat_slot, want);
                        }
                    } else if (c.runtime) {
                        // A setting (larecomp.ini), not a save edit: no save needed; read by the game at each (wild /
                        // raid) generation, so it applies from the next encounter.
                        bool *flag = cheat_runtime_flag(c);
                        bool on = (flag == &g_settings.sv_higher_shiny_rate)
                                      ? settings_sv_higher_shiny_rate_for(&g_settings, cur_cheat_slot)
                                      : *flag;
                        float sww = 52, swh = 26, swx = rx + 112 - sww, swy = 21;  // (right-aligned where the Turn on/off button was)
                        ImGui::SetCursorScreenPos(P(swx, swy));
                        bool sw_pressed = ui_invisible_button("##runtime_switch", S(sww, swh), ImGuiButtonFlags_EnableNav);
                        bool sw_hot = item_hot();
                        if (sw_hot && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        cl->AddRectFilled(P(swx, swy), P(swx + sww, swy + swh),
                                          on ? IM_COL32(78, 203, 138, sw_hot ? 255 : 220) : IM_COL32(255, 255, 255, sw_hot ? 60 : 36),
                                          swh / 2 * g_s);
                        cl->AddCircleFilled(P(on ? swx + sww - swh / 2 : swx + swh / 2, swy + swh / 2), (swh / 2 - 3) * g_s,
                                            IM_COL32(255, 255, 255, 255));
                        const char *st_lbl = on ? "ON" : "OFF";
                        ImVec2 sts = text_size(F_SMALL, 12, st_lbl);
                        text(cl, F_SMALL, 12, swx - 10 - sts.x, 27, on ? C_GREEN : C_SOFT, st_lbl);
                        // (the switch is the only control: the Turn on / Turn off button beside it did the same thing)
                        if (sw_pressed) {
                            *flag = !on;
                            if (flag == &g_settings.sv_higher_shiny_rate)
                                settings_set_sv_higher_shiny_rate_for(&g_settings, cur_cheat_slot, !on);
                            settings_save();
                            log_err("[launcher] %s: %s\n", c.id, on ? "off" : "on");
                            if (!on && flag == &g_settings.sv_tera_raid_shiny) raid_tables_kick();
                        }
                    } else if (c.toggle) {
                        // State from the save (g_shiny_state); a failed edit leaves it as the save says.
                        cheat_refresh_shiny(cur_cheat_slot, false);
                        const CheatToggleState &ts = g_shiny_state;
                        const char *st_lbl;
                        ImU32 st_col;
                        if (!ts.valid) st_lbl = TR("State unknown", "Estado desconhecido"), st_col = C_GOLD_HI;
                        else if (ts.owned && !ts.can_remove)
                            st_lbl = ts.dex_complete ? TR("ON · locked: Paldea Pokédex complete", "ON · bloqueado: Pokédex de Paldea completa")
                                                     : TR("ON · locked: Pokédex couldn't be verified", "ON · bloqueado: Pokédex não verificada"),
                            st_col = C_TEAL;
                        else if (ts.owned) st_lbl = "ON", st_col = C_GREEN;
                        else st_lbl = "OFF", st_col = C_SOFT;
                        bool turn_off = ts.valid && ts.owned;
                        bool enabled = has_save && c.supported && ts.valid && (!ts.owned || ts.can_remove);
                        // The switch itself is clickable (it was only drawn until 2026-12-01: clicking what looks like
                        // the toggle did nothing, only the button beside it acted), with the button's rules and action;
                        // since 2026-12-10 it is the only control (the redundant Turn on / Turn off button is gone).
                        float sww = 52, swh = 26, swx = rx + 112 - sww, swy = 21;  // (right-aligned where the Turn on/off button was)
                        ImGui::SetCursorScreenPos(P(swx, swy));
                        ImGui::BeginDisabled(!enabled);
                        bool sw_pressed = ui_invisible_button("##toggle_switch", S(sww, swh), ImGuiButtonFlags_EnableNav);
                        bool sw_hot = enabled && item_hot();
                        ImGui::EndDisabled();
                        if (sw_hot && ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        bool on = ts.valid && ts.owned;
                        ImU32 track = !ts.valid ? IM_COL32(255, 255, 255, 18)
                                      : on ? (enabled ? IM_COL32(78, 203, 138, sw_hot ? 255 : 220) : IM_COL32(63, 208, 201, 120))
                                           : IM_COL32(255, 255, 255, sw_hot ? 60 : 36);
                        cl->AddRectFilled(P(swx, swy), P(swx + sww, swy + swh), track, swh / 2 * g_s);
                        float kx = on ? swx + sww - swh / 2 : swx + swh / 2;
                        cl->AddCircleFilled(P(kx, swy + swh / 2), (swh / 2 - 3) * g_s,
                                            enabled ? IM_COL32(255, 255, 255, 255) : IM_COL32(255, 255, 255, 120));
                        ImVec2 sts = text_size(F_SMALL, 12, st_lbl);
                        text(cl, F_SMALL, 12, swx - 10 - sts.x, 27, st_col, st_lbl);
                        // (the switch is the only control: the Turn on / Turn off button beside it did the same thing)
                        if (sw_pressed && enabled) {
                            log_err("[launcher] shiny charm toggle (%s): %s\n", cur_cheat_slot, turn_off ? "off" : "on");
                            if (turn_off) cheats_apply(cur_cheat_slot, {}, c.id);
                            else cheats_apply(cur_cheat_slot, {idx});
                            c.applied = false;
                            cheat_refresh_shiny(cur_cheat_slot, true);
                        }
                        if (!ts.valid && !ts.err.empty()) text(cl, F_SMALL, 11, 18, 56, C_GOLD_HI, ts.err.c_str(), rw - 160);
                    } else if (button("##apply_one", TR("Apply", "Aplicar"), rx, 16, 112, 36, BTN_SECONDARY,
                               has_save && c.supported, IC_CHECK, F_LABEL, 13, false)) {
                        cheats_apply(cur_cheat_slot, {idx});
                    }
                    if (c.has_qty) {
                        static int edit_idx = -1;
                        static char edit_buf[16] = "";
                        static bool edit_focus = false;
                        float qx = rx - 156;
                        if (button("##minus", "-", qx, 16, 32, 36, BTN_SECONDARY, c.qty > 1, IC_NONE, F_LABEL, 15, false)) {
                            c.qty = c.qty > 10 ? c.qty - 10 : 1;
                            if (edit_idx == idx) edit_idx = -1;
                        }
                        if (edit_idx == idx) {
                            cl->AddRectFilled(P(qx + 38, 16), P(qx + 106, 52), IM_COL32(0, 0, 0, 90), 8 * g_s);
                            cl->AddRect(P(qx + 38, 16), P(qx + 106, 52), C_TEAL, 8 * g_s, 0, 1.4f * g_s);
                            ImGui::SetCursorScreenPos(P(qx + 42, 20));
                            ImGui::PushItemWidth(60 * g_s);
                            if (edit_focus) {
                                ImGui::SetKeyboardFocusHere();
                                edit_focus = false;
                            }
                            bool enter = ui_input_text("##qty_in", edit_buf, sizeof edit_buf,
                                                       ImGuiInputTextFlags_CharsDecimal |
                                                       ImGuiInputTextFlags_EnterReturnsTrue |
                                                       ImGuiInputTextFlags_AutoSelectAll);
                            ImGui::PopItemWidth();
                            if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                                edit_idx = -1;
                            } else if (enter || ImGui::IsItemDeactivatedAfterEdit() ||
                                       (!ImGui::IsItemActive() && ImGui::IsMouseClicked(0))) {
                                c.qty = cheat_parse_clamp_qty(edit_buf, c.qty, c.max_qty);
                                edit_idx = -1;
                            }
                        } else {
                            ImGui::SetCursorScreenPos(P(qx + 38, 16));
                            bool clicked = ui_invisible_button("##qty_edit", S(68, 36), ImGuiButtonFlags_EnableNav);
                            bool qhov = item_hot();
                            cl->AddRectFilled(P(qx + 38, 16), P(qx + 106, 52),
                                              qhov ? IM_COL32(255, 255, 255, 24) : IM_COL32(0, 0, 0, 60), 8 * g_s);
                            if (qhov) cl->AddRect(P(qx + 38, 16), P(qx + 106, 52), IM_COL32(255, 255, 255, 65), 8 * g_s, 0, 1.0f * g_s);
                            char qbuf[24];
                            snprintf(qbuf, sizeof qbuf, "x%d", c.qty);
                            ImVec2 qts = text_size(F_LABEL, 14, qbuf);
                            text(cl, F_LABEL, 14, qx + 38 + (68 - qts.x) / 2, 16 + (36 - qts.y) / 2, C_TEXT, qbuf);
                            if (clicked) {
                                edit_idx = idx;
                                snprintf(edit_buf, sizeof edit_buf, "%d", c.qty);
                                edit_focus = true;
                            }
                        }
                        if (button("##plus", "+", qx + 112, 16, 32, 36, BTN_SECONDARY, c.qty < c.max_qty, IC_NONE, F_LABEL, 15, false)) {
                            c.qty = c.qty + 10 <= c.max_qty ? c.qty + 10 : c.max_qty;
                            if (edit_idx == idx) edit_idx = -1;
                        }
                    }
                    ImGui::PopID();
                    g_o = save_o;
                    ImGui::SetCursorScreenPos(ImVec2(o.x, o.y + (rh + 8) * g_s));
                    ImGui::Dummy(ImVec2(1, 0));
                }
                ImGui::EndChild();

                if (!g_cheat_msg.empty())
                    text(dl, F_BODY, 14, x + 26, y + h - 34, g_cheat_failed ? C_RED : C_GREEN, g_cheat_msg.c_str(), w - 52);

                bar = {C_TEAL, TR("Cheats edit your saved game safely via PKHeX.Core with automatic backups",
                                  "Os cheats editam o save com segurança via PKHeX.Core e backup automático")};
                if (back_key) g_tab = TAB_PLAY, g_focus_play = true;
            }

            // ================= Settings: global graphics, audio, controls & performance (shared across Violet & Scarlet)
            if (g_tab == TAB_SETTINGS) {
                float sc = ds.y / 1080.0f;
                ImGui::SetCursorScreenPos(P(40, 80));
                ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.03f, 0.07f, 0.12f, 0.94f));
                ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 18 * g_s);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(28 * sc, 22 * sc));
                ImGui::BeginChild("##settings", S(W_ - 80, H_ - 80 - 64), ImGuiChildFlags_AlwaysUseWindowPadding,
                                  ImGuiWindowFlags_NavFlattened);
                ImGui::PopStyleVar(2);
                ImGui::PopStyleColor();
                ImGui::PushFont(g_font_small);
                menu_tabs_draw(sc, g_font_small, g_font_menu, false, NULL);
                ImGui::PopFont();
                ImGui::EndChild();
                bar = {C_TEAL, TR("Global settings apply to both Violet and Scarlet · in game: F1",
                                  "Configurações globais valem para Violet e Scarlet · no jogo: F1")};
                if (back_key && !controls_ui_took_back() && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
                    bind_capture_cancel();
                    settings_save();
                    g_tab = TAB_PLAY, g_focus_play = true;
                }
            }

            // ================= Files: independent per-game file & DLC inspection/cleanup + shared fonts
            if (g_tab == TAB_FILES) {
                const char *cur_f_slot = files_slot_name();
                std::string f_dir = resolve_slot_dir(cur_f_slot);
                static std::string f_msg;
                static bool f_msg_err;
                float x = 56, gap = 20, cw = (W_ - 112 - gap) / 2, y = 88, h = H_ - 48 - 24 - y;
                panel(dl, x, y, cw, h);
                float ly = y + 20;
                const char *f_title = !strcmp(cur_f_slot, "scarlet") ? TR("Files · Scarlet", "Arquivos · Scarlet")
                                                                     : TR("Files · Violet", "Arquivos · Violet");
                ly += text(dl, F_H1, 30, x + 26, ly, C_TEXT, f_title).y + 8;
                {
                    float sw = (cw - 60) / 2, sh = 30;
                    struct { const char *slot, *label; } fopts[2] = {
                        {"violet", "Pokémon Violet"}, {"scarlet", "Pokémon Scarlet"},
                    };
                    panel(dl, x + 26, ly, cw - 52, sh + 6, IM_COL32(255, 255, 255, 10), IM_COL32(255, 255, 255, 34), 10);
                    for (int gi = 0; gi < 2; gi++) {
                        bool on = !strcmp(cur_f_slot, fopts[gi].slot);
                        float fbx = x + 29 + gi * (sw + 2);
                        ImGui::SetCursorScreenPos(P(fbx, ly + 3));
                        char bid[32];
                        snprintf(bid, sizeof bid, "##files_game_%s", fopts[gi].slot);
                        if (ui_invisible_button(bid, ImVec2(sw * g_s, sh * g_s), ImGuiButtonFlags_EnableNav) && !on) {
                            g_files_slot = fopts[gi].slot;
                            cur_f_slot = files_slot_name();
                            f_dir = resolve_slot_dir(cur_f_slot);
                            f_msg.clear();
                        }
                        bool hov = ImGui::IsItemHovered();
                        ImU32 bg = on ? (gi == 0 ? IM_COL32(138, 102, 224, 235) : IM_COL32(218, 86, 72, 235))
                                      : (hov ? IM_COL32(255, 255, 255, 24) : 0);
                        if (bg) dl->AddRectFilled(P(fbx, ly + 3), P(fbx + sw, ly + 3 + sh), bg, 8 * g_s);
                        ImVec2 ts = text_size(F_LABEL, 13, fopts[gi].label);
                        text(dl, F_LABEL, 13, fbx + (sw - ts.x) / 2, ly + 3 + (sh - ts.y) / 2,
                             on ? IM_COL32(255, 255, 255, 255) : C_SOFT, fopts[gi].label);
                    }
                    ly += sh + 14;
                }
                std::string f_status = check_game_files(f_dir);
                const GameIdentity *fgid = game_identity_for_dir(f_dir.c_str());
                files_size_cache_sync_busy(busy || controller.state().build.busy || controller.state().maintenance_busy);
                bool f_dir_ok = is_dir(f_dir.c_str());
                launcher::FileSizeCache::Value f_sz{};
                if (f_dir_ok) {
                    g_files_size_cache.reset(f_dir);
                    f_sz = g_files_size_cache.get();
                } else {
                    g_files_size_cache.reset("");
                }
                double f_gb = (f_sz.state == launcher::FileSizeCache::State::Ready) ? (double)f_sz.bytes / 1e9 : 0.0;
                panel(dl, x + 26, ly, cw - 52, 118, IM_COL32(63, 208, 201, 20), IM_COL32(63, 208, 201, 75), 14);
                text(dl, F_SMALL, 12, x + 44, ly + 12, C_TEAL, TR("GAME INSTALLATION", "INSTALAÇÃO DO JOGO"));
                text(dl, F_H2, 19, x + 44, ly + 30, C_TEXT,
                     fgid ? (std::string(fgid->game) + " " + fgid->version).c_str()
                          : TR("Not set up yet", "Ainda não configurado"));
                char fmeta[256];
                if (f_dir_ok && f_sz.state == launcher::FileSizeCache::State::Pending) {
                    snprintf(fmeta, sizeof fmeta, "%s · ... · %s", f_dir.c_str(),
                             f_status.empty() ? TR("Ready", "Pronto") : f_status.c_str());
                } else {
                    snprintf(fmeta, sizeof fmeta, "%s · %.2f GB · %s", f_dir.c_str(), f_gb,
                             f_status.empty() ? TR("Ready", "Pronto") : f_status.c_str());
                }
                text(dl, F_BODY, 13, x + 44, ly + 60, C_SOFT, fmeta);
                int dlc_cnt = dlc_count(f_dir);
                char dmeta[128];
                snprintf(dmeta, sizeof dmeta, TR("DLC packages: %d · Shared cache: cache/objects",
                                                 "Pacotes DLC: %d · Cache compartilhado: cache/objects"), dlc_cnt);
                text(dl, F_BODY, 13, x + 44, ly + 84, C_MUTED, dmeta);
                ly += 132;
                float bx = x + 26;
                if (button("##openfiles", TR("Open folder", "Abrir pasta"), bx, ly, 0, 44, BTN_SECONDARY,
                           is_dir(f_dir.c_str()), IC_FOLDER))
                    reveal_folder(f_dir);
                bx += ImGui::GetItemRectSize().x / g_s + 10;
                if (button("##clearcache", TR("Clear build cache", "Limpar cache"), bx, ly, 0, 44, BTN_SECONDARY,
                           is_dir((f_dir + "/.gamebuild").c_str()) && !busy, 0)) {
                    char cwhy[256] = "";
                    f_msg_err = !build_cache_clear(f_dir.c_str(), cwhy, sizeof cwhy);
                    if (!f_msg_err) {
                        g_files_size_cache.invalidate();
                        controller.invalidate_size_caches();
                        controller.mark_refresh_needed();
                    }
                    f_msg = f_msg_err ? cwhy : TR("Build cache cleared.", "Cache de build limpo.");
                }
                bx += ImGui::GetItemRectSize().x / g_s + 10;
                static bool shot_del = getenv("LARECOMP_LAUNCHER_SHOT") && strstr(getenv("LARECOMP_LAUNCHER_SHOT"), ":askdelete");
                if (button("##delfiles", TR("Delete files", "Apagar arquivos"), bx, ly, 0, 44, BTN_SECONDARY,
                           is_dir(f_dir.c_str()) && !busy, IC_TRASH) || shot_del) {
                    shot_del = false;
                    ImGui::OpenPopup("##delfiles_tab");
                }
                if (begin_question("##delfiles_tab", s)) {
                    ImGui::PushTextWrapPos(0);
                    ImGui::Text(TR("Delete %s game files (%.2f GB)?", "Apagar arquivos de %s (%.2f GB)?"),
                                !strcmp(cur_f_slot, "scarlet") ? "Pokémon Scarlet" : "Pokémon Violet", f_gb);
                    ImGui::TextDisabled("%s", TR("Saves, shared mods and global settings are kept.",
                                                 "Saves, mods compartilhados e configurações globais ficam."));
                    ImGui::PopTextWrapPos();
                    ImGui::Dummy(ImVec2(0, 10 * s));
                    if (ImGui::Button(TR("Delete", "Apagar"), ImVec2(220 * s, 44 * s))) {
                        bool ok = rt_remove_game_files(f_dir.c_str());
                        if (ok) {
                            g_files_size_cache.invalidate();
                            controller.invalidate_size_caches();
                            controller.mark_refresh_needed();
                        }
                        f_msg_err = !ok;
                        f_msg = ok ? TR("Game files deleted.", "Arquivos do jogo apagados.")
                                   : TR("Could not delete the game files.", "Não foi possível apagar os arquivos.");
                        if (ok && f_dir == g_root) status = check_game_files(g_root), ready = status.empty();
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine();
                    ImGui::SetItemDefaultFocus();
                    if (ImGui::Button(TR("Cancel", "Cancelar"), ImVec2(220 * s, 44 * s)) ||
                        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                        ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
                ly += 54;
                if (dlc_button("##adddlc", x + 26, ly, !busy && fgid && check_copied_files(f_dir).empty(), f_dir, cur_f_slot, win))
                    f_msg.clear();
                float dtx = x + 26 + ImGui::GetItemRectSize().x / g_s + 14;
                text(dl, F_BODY, 13, dtx, ly + 4, C_MUTED,
                     TR("Your own DLC: .nsp or .xci with your prod.keys next to it, or .nup (no keys).",
                        "A sua própria DLC: .nsp ou .xci com o seu prod.keys ao lado, ou .nup (sem keys)."), x + cw - 26 - dtx);
                ly += 58;
                pthread_mutex_lock(&g_lock);
                std::string dlc_msg = g_dlc_root == f_dir ? g_dlc_msg : "";
                bool dlc_err = g_dlc_failed;
                pthread_mutex_unlock(&g_lock);
                if (busy && g_dlc_busy) {
                    char t[96];
                    snprintf(t, sizeof t, TR("Adding the DLC... %d%%", "Adicionando a DLC... %d%%"), (int)(extract_progress() * 100));
                    text(dl, F_BODY, 14, x + 26, ly, C_SOFT, t);
                } else if (!f_msg.empty()) {
                    text(dl, F_BODY, 14, x + 26, ly, f_msg_err ? C_RED : C_GREEN, f_msg.c_str(), cw - 52);
                } else if (!dlc_msg.empty()) {
                    text(dl, F_BODY, 14, x + 26, ly, dlc_err ? C_RED : C_GREEN, dlc_msg.c_str(), cw - 52);
                }

                float rx = x + cw + gap;
                panel(dl, rx, y, cw, h);
                float ry = y + 22;
                ry += text(dl, F_H2, 24, rx + 26, ry, C_TEXT, TR("Shared Game Font", "Fonte do Jogo (Compartilhada)")).y + 12;
                import_fonts();
                bool f_std = have_font(FONT_STD, 4), f_ext = have_font(FONT_EXT, 2);
                char ftxt[160];
                snprintf(ftxt, sizeof ftxt, TR("Text: %s · Button icons: %s", "Texto: %s · Ícones dos botões: %s"),
                         f_std ? TR("Nintendo font (imported)", "fonte da Nintendo (importada)") : TR("substitute", "substituta"),
                         f_ext ? TR("imported", "importados") : TR("substitute", "substitutos"));
                ry += text(dl, F_LABEL, 15, rx + 26, ry, C_TEXT, ftxt).y + 10;
                const char *fdesc = TR("Fonts aren't included. Import your own copies of nintendo_udsg-r_std_003.bfttf "
                                       "and nintendo_ext_003.bfttf (.ttf versions with the same names work too).",
                                       "As fontes não vêm junto. Importe suas próprias cópias de nintendo_udsg-r_std_003.bfttf "
                                       "e nintendo_ext_003.bfttf (versões .ttf com os mesmos nomes também servem).");
                ry += text(dl, F_BODY, 14, rx + 26, ry, C_SOFT, fdesc, cw - 52).y + 18;
                static const SDL_DialogFileFilter font_f[] = {{"Switch fonts", "bfttf;ttf"}};
                float fbx = rx + 26;
                if (button("##impfonts", TR("Import fonts", "Importar fontes"), fbx, ry, 0, 44, BTN_PRIMARY, true, IC_UP_ARROW,
                           F_LABEL, 15, false))
                    SDL_ShowOpenFileDialog(picked_fonts, NULL, win, font_f, 1, NULL, true);
                fbx += ImGui::GetItemRectSize().x / g_s + 10;
                if ((f_std || f_ext) && button("##rmfonts", TR("Use substitute font", "Usar fonte substituta"), fbx, ry, 0, 44,
                                               BTN_SECONDARY))
                    remove_fonts();
                if (!g_font_msg.empty())
                    text(dl, F_BODY, 14, rx + 26, ry + 58, C_SOFT, g_font_msg.c_str(), cw - 52);

                {   // HD textures (hd_start above: zahd scaling the game's textures on the GPU into textures/hd)
                    float hy = ry + 58 + 34;
                    hy += text(dl, F_H2, 24, rx + 26, hy, C_TEXT, TR("HD Textures", "Texturas HD")).y + 10;
                    char tool[1100];
                    bool have_tool = hd_tool(tool, sizeof tool), have_game = file_exists(g_root + "/romfs.bin");
                    bool run = hd_running();
                    long done = 0, total = 0;
                    double left_bytes = -1;
                    bool prog = hd_progress(&done, &total, &left_bytes);
                    char stext[300], why[400] = "";
                    int scode = run ? -2 : hd_status(stext, sizeof stext);
                    // (a finished pack this build can't use: made for another texture hash)
                    bool usable = !is_dir("textures/hd") ||
                                  hd_pack_check("textures/hd", "tex_hash_full", TEX_HASH_PACK_VERSION, why, sizeof why);
                    if (scode == 6) usable = false;  // (zahd found a pack of another hash: Continue would only stop again)
                    // (zahd's exit code this session, when it ended: a failure is one whatever the status file says)
                    const int hd_rc = g_hd_exit.load(std::memory_order_acquire);
                    if (scode == 0 && hd_rc != -2 && hd_rc != 0)
                        scode = 1, snprintf(stext, sizeof stext, "zahd ended with exit code %d (textures/hd.log)", hd_rc);
                    bool alpha_old = !run && prog && usable && hd_alpha_old();
                    bool ready = prog && done >= total && scode == 0 && usable && !alpha_old;
                    // (this run's rate, for the time left: from its first finished batch - not from its start, which
                    // first counts the game's textures for a minute or two with the last run's numbers in the file)
                    static double t0;
                    static long d0, dfirst = -1;
                    if (!run) t0 = 0, dfirst = -1;
                    else if (prog && dfirst < 0) dfirst = done;
                    else if (prog && t0 == 0 && done != dfirst) t0 = SDL_GetTicks() / 1000.0, d0 = done;
                    char st[200];
                    ImU32 sc_col = C_SOFT;
                    if (!have_tool)  // (only the Windows release ships zahd)
#ifdef _WIN32
                        snprintf(st, sizeof st, "%s", TR("Not in this build (zahd missing)", "Não incluído nesta versão (falta o zahd)"));
#else
                        snprintf(st, sizeof st, "%s", TR("Creating HD textures is only available in the Windows version",
                                                         "Criar texturas HD só está disponível na versão para Windows"));
#endif
                    else if (run && !prog)
                        snprintf(st, sizeof st, "%s", TR("Starting: counting the game's textures...",
                                                         "Começando: contando as texturas do jogo..."));
                    else if (run) {
                        double el = t0 > 0 ? SDL_GetTicks() / 1000.0 - t0 : 0, rate = el > 30 && done > d0 ? (done - d0) / el : 0;
                        int left = rate > 0 ? (int)((total - done) / rate / 60) : -1;
                        if (left >= 0)
                            snprintf(st, sizeof st, TR("Creating: %ld / %ld (%d%%) · about %d h %02d min left",
                                                       "Criando: %ld / %ld (%d%%) · cerca de %d h %02d min restantes"),
                                     done, total, (int)(100 * done / total), left / 60, left % 60);
                        else
                            snprintf(st, sizeof st, TR("Creating: %ld / %ld (%d%%)", "Criando: %ld / %ld (%d%%)"), done,
                                     total, (int)(100 * done / total));
                        sc_col = C_TEAL;
                    } else if (!usable)
                        snprintf(st, sizeof st, "%s", TR("Made for another version: delete them and create them again",
                                                         "Feitas para outra versão: apague e crie de novo")), sc_col = C_RED;
                    else if (alpha_old && scode <= 0)
                        snprintf(st, sizeof st, "%s", TR("Made by an earlier version: Continue makes again the textures "
                                                         "it got wrong (white eyes on some Pokémon, black boxes on the "
                                                         "DLC titles)",
                                                         "Feitas por uma versão anterior: Continuar refaz as texturas que "
                                                         "ela errou (olhos brancos em alguns Pokémon, caixas pretas nos "
                                                         "títulos das DLCs)")), sc_col = C_RED;
                    else if (ready)
                        snprintf(st, sizeof st, TR("Ready: %ld textures, all checked", "Prontas: %ld texturas, todas conferidas"),
                                 total), sc_col = C_GREEN;
                    else if (scode == 3)
                        snprintf(st, sizeof st, TR("Incomplete: %ld textures couldn't be made (textures/hd.missing). Continue "
                                                   "tries them again.",
                                                   "Incompletas: %ld texturas não puderam ser feitas (textures/hd.missing). "
                                                   "Continuar tenta de novo."), total - done), sc_col = C_RED;
                    else if (scode == 4)
                        snprintf(st, sizeof st, "%s", TR("Stopped: Real-ESRGAN or texconv made nothing (a Vulkan graphics card it "
                                                         "can use? an antivirus?). See textures/hd.log.",
                                                         "Parou: o Real-ESRGAN ou o texconv não fez nada (uma placa com Vulkan "
                                                         "que ele possa usar? um antivírus?). Veja textures/hd.log.")), sc_col = C_RED;
                    else if (scode == 5)
                        snprintf(st, sizeof st, TR("Stopped: not enough disk space (%s)", "Parou: falta espaço em disco (%s)"),
                                 stext), sc_col = C_RED;
                    else if (scode == 6)
                        snprintf(st, sizeof st, "%s", TR("Made for another version: delete them and create them again",
                                                         "Feitas para outra versão: apague e crie de novo")), sc_col = C_RED;
                    else if (scode > 0 || g_hd_exit > 0)
                        snprintf(st, sizeof st, TR("Stopped by an error at %ld / %ld (see textures/hd.log)",
                                                   "Parou por um erro em %ld / %ld (veja textures/hd.log)"),
                                 done, total), sc_col = C_RED;
                    else if (prog && done >= total)  // (no status: made before the check - Continue checks them)
                        snprintf(st, sizeof st, "%s", TR("Made, not checked yet: Continue checks every texture",
                                                         "Feitas, ainda não conferidas: Continuar confere cada textura"));
                    else if (prog)
                        snprintf(st, sizeof st, TR("Paused at %ld / %ld", "Pausado em %ld / %ld"), done, total);
                    else
                        snprintf(st, sizeof st, "%s", TR("Not created", "Não criadas"));
                    hy += text(dl, F_LABEL, 15, rx + 26, hy, sc_col, st, cw - 52).y + 8;  // (wrapped: the errors are long)
                    if (prog) {  // (the bar)
                        float bw = cw - 52, f = total > 0 ? (float)done / total : 0;
                        dl->AddRectFilled(P(rx + 26, hy), P(rx + 26 + bw, hy + 8), IM_COL32(255, 255, 255, 30), 4 * g_s);
                        if (f > 0) dl->AddRectFilled(P(rx + 26, hy), P(rx + 26 + bw * fminf(f, 1), hy + 8), C_TEAL, 4 * g_s);
                        hy += 18;
                    }
                    const char *hdesc = TR("Scales the game's textures to twice their size with Real-ESRGAN on your graphics card, "
                                           "from your own game files. The whole game takes hours and ~30 GB (Violet on an RTX 4060: "
                                           "~12 h); small textures go first. It pauses while you play and goes on when this screen "
                                           "opens. Textures already made are used at the next start. Switch them in Settings > "
                                           "Textures (F1 in game).",
                                           "Amplia as texturas do jogo para o dobro do tamanho com o Real-ESRGAN na sua placa de "
                                           "vídeo, a partir dos seus arquivos do jogo. O jogo inteiro leva horas e ~30 GB (Violet numa "
                                           "RTX 4060: ~12 h); as texturas pequenas vêm primeiro. Pausa enquanto você joga e continua "
                                           "quando esta tela abre. As texturas já feitas valem no próximo início. Troque em "
                                           "Configurações > Texturas (F1 no jogo).");
                    hy += text(dl, F_BODY, 14, rx + 26, hy, C_SOFT, hdesc, cw - 52).y + 14;
                    float hbx = rx + 26;
                    static bool shot_hd = getenv("LARECOMP_LAUNCHER_SHOT") && strstr(getenv("LARECOMP_LAUNCHER_SHOT"), ":hdask");
                    if (!run) {
                        const char *lbl = prog && (done < total || alpha_old) ? TR("Continue", "Continuar") : TR("Create HD textures", "Criar texturas HD");
                        if (button("##hdmake", lbl, hbx, hy, 0, 44, BTN_PRIMARY, have_tool && have_game && !busy && !ready && usable,
                                   IC_PLAY, F_LABEL, 15, false) || shot_hd)
                            shot_hd = false, ImGui::OpenPopup("##hdmake_q");
                    } else if (button("##hdstop", TR("Pause", "Pausar"), hbx, hy, 0, 44, BTN_SECONDARY))
                        hd_stop(true);
                    hbx += ImGui::GetItemRectSize().x / g_s + 10;
                    if (button("##hddel", TR("Delete HD textures", "Apagar texturas HD"), hbx, hy, 0, 44, BTN_SECONDARY,
                               (prog || is_dir("textures/hd")) && !busy, IC_TRASH))
                        ImGui::OpenPopup("##hddel_q");
                    if (begin_question("##hdmake_q", s)) {  // (before hours of work: what it takes, and what it changes)
                        // (the disk: zahd's own figure once it has counted the game - the files still to write -, else
                        // the whole game's as measured; its work files on top)
                        double need = (left_bytes >= 0 ? left_bytes : 30e9) + 5e9, have = -1;
                        std::error_code ec;  // (std::filesystem: every platform - fs is Windows-only above)
                        std::filesystem::space_info sp = std::filesystem::space(std::filesystem::current_path(ec), ec);
                        if (!ec) have = (double)sp.available;
                        char q[700];
                        snprintf(q, sizeof q,
                                 TR("This takes hours: Violet took ~12 h on an RTX 4060 (slower cards take longer). It needs about "
                                    "%.0f GB free on this drive%s. Small textures are made first; you can pause at any time.\n\n"
                                    "It also turns on HD textures (Settings > Textures, F1 in game).",
                                    "Isto leva horas: o Violet levou ~12 h numa RTX 4060 (placas mais lentas levam mais). Precisa "
                                    "de cerca de %.0f GB livres neste disco%s. As texturas pequenas vêm primeiro; dá para pausar "
                                    "a qualquer momento.\n\nTambém liga as texturas HD (Configurações > Texturas, F1 no jogo)."),
                                 need / 1e9, have >= 0 ? (std::string(TR(" (now: ", " (agora: ")) +
                                                          std::to_string((long)(have / 1e9)) + " GB)").c_str() : "");
                        ImGui::PushTextWrapPos(0);
                        ImGui::TextUnformatted(q);
                        bool room = have < 0 || have >= need;
                        if (!room) {
                            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(C_RED));
                            ImGui::TextUnformatted(TR("Not enough free space on this drive.", "Não há espaço livre suficiente neste disco."));
                            ImGui::PopStyleColor();
                        }
                        ImGui::PopTextWrapPos();
                        ImGui::Dummy(ImVec2(0, 10 * s));
                        ImGui::BeginDisabled(!room);
                        if (ImGui::Button(TR("Start", "Começar"), ImVec2(220 * s, 44 * s))) {
                            hd_start();
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::EndDisabled();
                        ImGui::SameLine();
                        ImGui::SetItemDefaultFocus();
                        if (ImGui::Button(TR("Cancel", "Cancelar"), ImVec2(220 * s, 44 * s)) ||
                            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                            ImGui::CloseCurrentPopup();
                        ImGui::EndPopup();
                    }
                    if (begin_question("##hddel_q", s)) {
                        ImGui::PushTextWrapPos(0);
                        ImGui::TextUnformatted(TR("Delete the HD textures? Making them again takes hours.",
                                                  "Apagar as texturas HD? Fazê-las de novo leva horas."));
                        ImGui::PopTextWrapPos();
                        ImGui::Dummy(ImVec2(0, 10 * s));
                        if (ImGui::Button(TR("Delete", "Apagar"), ImVec2(220 * s, 44 * s))) {
                            hd_stop(true);
                            plat_remove_tree("textures/hd");
                            plat_remove_tree("textures/hd-work");
                            remove("textures/hd.progress");
                            remove("textures/hd.status");
                            remove("textures/hd.missing");
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::SameLine();
                        ImGui::SetItemDefaultFocus();
                        if (ImGui::Button(TR("Cancel", "Cancelar"), ImVec2(220 * s, 44 * s)) ||
                            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                            ImGui::CloseCurrentPopup();
                        ImGui::EndPopup();
                    }
                }

                bar = {C_TEAL, TR("Game files and DLC are managed independently per title",
                                  "Arquivos do jogo e DLC são gerenciados de forma independente por título")};
                if (back_key) g_tab = TAB_PLAY, g_focus_play = true;
            }

            // ================= About
            if (g_tab == TAB_ABOUT) {
                float x = 72, w = fminf(760, W_ - 144), y = 100;
                y += text(dl, F_H1, 40, x, y, C_TEXT, "PokeV-Recomp").y + 4;
                y += text(dl, F_LABEL, 16, x, y, C_GOLD_HI,
                          (std::string(TR("Version ", "Versão ")) + tag_label(LARECOMP_VERSION, false)).c_str()).y + 18;
                const char *about = TR("A PC port of Pokémon Scarlet & Violet made by static recompilation: the game's code is "
                                       "turned into native code for your PC, and the Switch's system and graphics are "
                                       "rebuilt around it. Built on LAS Recomp by Peiikai and its contributors, with "
                                       "Ryujinx as a reference.\n\nNo part of the game is included: you bring your own "
                                       "dump and keys. Pokémon and Nintendo Switch are trademarks of their owners; this "
                                       "project isn't affiliated with them.",
                                       "Um port para PC de Pokémon Violet e Scarlet feito por recompilação estática: o código "
                                       "do jogo vira código nativo para o seu PC, e o sistema e os gráficos do Switch são "
                                       "refeitos em volta dele. Feito sobre o LAS Recomp, do Peiikai e colaboradores, com "
                                       "o Ryujinx como referência.\n\nNenhuma parte do jogo vem junto: você usa o seu "
                                       "próprio dump e as suas chaves. Pokémon e Nintendo Switch são marcas dos seus donos; "
                                       "este projeto não tem ligação com eles.");
                y += text(dl, F_BODY, 16, x, y, C_SOFT, about, w).y + 26;
                if (button("##gh", TR("Project page (GitHub)", "Página do projeto (GitHub)"), x, y, 0, 48, BTN_SECONDARY))
                    SDL_OpenURL("https://github.com/didslima/PokeV-Recomp");
                float bx2 = x + ImGui::GetItemRectSize().x / g_s + 12;
                if (button("##issues", TR("Report a problem", "Relatar um problema"), bx2, y, 0, 48, BTN_SECONDARY))
                    SDL_OpenURL("https://github.com/didslima/PokeV-Recomp/issues");
                bx2 += ImGui::GetItemRectSize().x / g_s + 12;
                if (button("##logs", TR("Open the logs folder", "Abrir a pasta de logs"), bx2, y, 0, 48, BTN_SECONDARY, true, IC_FOLDER))
                    reveal_folder("logs");
                bar = {C_TEAL, TR("Thank you for playing!", "Obrigado por jogar!")};
                if (back_key) g_tab = TAB_PLAY, g_focus_play = true;
            }

            // ---- bottom bar (legacy shell only; AppShell renders its own 36 px status bar)
            dl = ImGui::GetWindowDrawList();
            auto draw_alert_triangle = [](ImDrawList *draw, ImVec2 center, float r, ImU32 fill_col, ImU32 excl_col) {
                ImVec2 p0(center.x, center.y - r * 0.92f);
                ImVec2 p1(center.x - r * 0.96f, center.y + r * 0.78f);
                ImVec2 p2(center.x + r * 0.96f, center.y + r * 0.78f);
                draw->AddTriangleFilled(p0, p1, p2, fill_col);
                draw->AddTriangle(p0, p1, p2, fill_col, std::max(1.2f, r * 0.14f));
                float bar_w = std::max(1.5f, r * 0.18f);
                draw->AddLine(ImVec2(center.x, center.y - r * 0.34f),
                              ImVec2(center.x, center.y + r * 0.22f), excl_col, bar_w);
                draw->AddCircleFilled(ImVec2(center.x, center.y + r * 0.48f),
                                      std::max(1.1f, r * 0.12f), excl_col);
            };
            {
            if (use_legacy_shell) {
            dl->AddRectFilled(P(0, H_ - 48), P(W_, H_), IM_COL32(4, 10, 19, 185));
            dl->AddLine(P(0, H_ - 48), P(W_, H_ - 48), IM_COL32(255, 255, 255, 18), 1.2f * g_s);
            dl->AddCircleFilled(P(32, H_ - 24), 4.5f * g_s, bar.dot);
            text(dl, F_BODY, 14, 46, H_ - 24 - text_size(F_BODY, 14, "A").y / 2, C_SOFT, bar.text.c_str());
                pthread_mutex_lock(&g_update_lock);
                std::string upd = g_update_tag, upd_url = g_update_url, upd_err = g_upd_error;
                long long upd_size = g_update_size;
                pthread_mutex_unlock(&g_update_lock);
                int ust = g_upd_state.load();
#ifdef _WIN32
                if (ust == UPD_DONE) {  // the new program, same command line; this one ends
                    log_err("[update] starting the new version\n");
                    g_plugin_prep.shutdown();
                    if (plat_relaunch()) exit(0);
                    rt_paths_restart();  // (could not start it detached: the old way, waited for)
                }
                static bool auto_upd = getenv("LARECOMP_UPDATE_AUTO") != NULL;  // (test) no click
                if (!upd.empty() && !upd_url.empty() && ust == UPD_IDLE && (auto_upd || g_update_go)) {
                    g_update_go = false;
                    g_upd_state = UPD_DOWNLOAD;
                    pthread_t t;
                    if (pthread_create(&t, NULL, upd_thread, NULL) == 0) pthread_detach(t);
                    else g_upd_state = UPD_IDLE;
                    ust = g_upd_state.load();
                }
#else
                (void)upd_url, (void)upd_size;
#endif
                if (ust != UPD_IDLE && ust != UPD_DONE) {  // (updating: its progress instead of the link)
                    std::string msg;
                    float frac = -1;  // the bar: done part, or -1 (unknown: a moving segment)
                    if (ust == UPD_DOWNLOAD) {
                        long long got = 0;
                        if (FILE *f = fopen(g_upd_zip.c_str(), "rb")) { fseek(f, 0, SEEK_END); got = ftell(f); fclose(f); }
                        int pc = upd_size > 0 ? (int)(got * 100 / upd_size) : -1;
                        if (pc >= 0) frac = (pc > 100 ? 100 : pc) / 100.0f;
                        msg = std::string(TR("Downloading ", "Baixando a versão ")) + tag_label(upd, false) +
                              (pc >= 0 ? " — " + std::to_string(pc > 100 ? 100 : pc) + "%" : std::string("…"));
                    } else if (ust == UPD_UNPACK) msg = TR("Unpacking the update…", "Descompactando a atualização…");
                    else if (ust == UPD_INSTALL) msg = TR("Installing the update…", "Instalando a atualização…");
                    else msg = std::string(TR("Update failed (", "A atualização falhou (")) + upd_err +
                               TR(") — download it from the releases page", ") — baixe pela página de versões");
                    ImVec2 ms = text_size(F_LABEL, 14, msg.c_str());
                    float mx = W_ - 28 - ms.x, my = H_ - 24 - ms.y / 2;
                    if (ust != UPD_FAILED) {
                        float bw = 180, bx0 = mx - 16 - bw, by0 = H_ - 24 - 3;
                        dl->AddRectFilled(P(bx0, by0), P(bx0 + bw, by0 + 6), IM_COL32(255, 255, 255, 30), 3 * g_s);
                        if (frac >= 0) dl->AddRectFilled(P(bx0, by0), P(bx0 + bw * frac, by0 + 6), C_TEAL, 3 * g_s);
                        else {
                            float t = (float)fmod(SDL_GetTicks() / 1000.0, 1.4) / 1.4f, seg = bw * 0.3f, a = bx0 + (bw + seg) * t - seg;
                            float lo = a < bx0 ? bx0 : a, hi = a + seg > bx0 + bw ? bx0 + bw : a + seg;
                            if (hi > lo) dl->AddRectFilled(P(lo, by0), P(hi, by0 + 6), C_TEAL, 3 * g_s);
                        }
                    }
                    if (ust == UPD_FAILED) {
                        ImGui::SetCursorScreenPos(P(mx, my));
                        if (ui_invisible_button("##updfail", S(ms.x, ms.y), ImGuiButtonFlags_EnableNav)) SDL_OpenURL((RELEASE_PAGE + upd).c_str());
                        if (item_hot()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    }
                    text(dl, F_LABEL, 14, mx, my, ust == UPD_FAILED ? C_GOLD : C_SOFT, msg.c_str());
                    upd.clear();  // (no link meanwhile)
                }
                pthread_mutex_lock(&g_update_lock);
                std::string updated = g_updated_tag;
                pthread_mutex_unlock(&g_update_lock);
                float right_x = W_ - 28;
                UpdaterSnapshot us = updater_get_snapshot();
                if (!(us.suppressed_by_launcher && !us.has_checked) && ust == UPD_IDLE) {
                    std::string link;
                    ImU32 col = C_MUTED;
                    ImU32 col_hi = C_TEXT;
                    bool open_notes_modal = false;
                    bool retry_click = false;

                    if (us.install_state == UPD_INST_DOWNLOADING) {
                        int pct = us.total_bytes > 0 ? (int)((us.downloaded_bytes * 100) / us.total_bytes) : -1;
                        link = std::string(TR("Downloading update", "Baixando atualização")) +
                               (pct >= 0 ? " (" + std::to_string(pct > 100 ? 100 : pct) + "%)" : "...") +
                               TR(" — details", " — detalhes");
                        col = C_TEAL;
                        col_hi = C_GOLD_HI;
                        open_notes_modal = true;
                    } else if (us.install_state == UPD_INST_VERIFYING) {
                        link = TR("Verifying SHA-256 checksum...", "Verificando checksum SHA-256...");
                        col = C_TEAL;
                        open_notes_modal = true;
                    } else if (us.install_state == UPD_INST_STAGED) {
                        link = TR("Update ready — Install & Restart", "Atualização pronta — Instalar e reiniciar");
                        col = C_GOLD;
                        col_hi = C_GOLD_HI;
                        open_notes_modal = true;
                    } else if (us.state == UPD_CHK_CHECKING) {
                        link = TR("Checking for updates...", "Verificando atualizações...");
                    } else if (us.state == UPD_CHK_AVAILABLE) {
                        link = std::string(TR("New version ", "Nova versão ")) +
                               updater_tag_label(us.latest_tag, false) +
                               TR(" available — release notes", " disponível — ver notas");
                        col = C_GOLD;
                        col_hi = C_GOLD_HI;
                        open_notes_modal = true;
                    } else if (us.state == UPD_CHK_UP_TO_DATE) {
                        link = TR("Up to date — Check for updates", "Atualizado — Verificar atualizações");
                        open_notes_modal = true;
                    } else if (us.state == UPD_CHK_RATE_LIMITED) {
                        link = TR("Update check rate-limited — Retry", "Limite da API atingido — Tentar de novo");
                        retry_click = true;
                    } else if (us.state == UPD_CHK_OFFLINE || us.state == UPD_CHK_HTTP_ERROR) {
                        link = TR("Update check offline/failed — Retry", "Sem conexão / erro — Tentar de novo");
                        retry_click = true;
                    } else if (!us.suppressed_by_launcher) {
                        link = TR("Check for updates", "Verificar atualizações");
                        retry_click = true;
                    }

                    if (!link.empty()) {
                        ImVec2 ls = text_size(F_LABEL, 14, link.c_str());
                        float lx2 = right_x - ls.x, ly2 = H_ - 24 - ls.y / 2;
                        ImGui::SetCursorScreenPos(P(lx2, ly2));
                        bool click = ui_invisible_button("##update", S(ls.x, ls.y), ImGuiButtonFlags_EnableNav);
                        bool hover = item_hot();
                        if (us.state == UPD_CHK_AVAILABLE) {
                            draw_alert_triangle(dl, P(lx2 - 14.0f, H_ - 24.0f), 7.5f * g_s,
                                                hover ? col_hi : col, IM_COL32(20, 22, 28, 255));
                        }
                        text(dl, F_LABEL, 14, lx2, ly2, hover ? col_hi : col, link.c_str());
                        if (hover) {
                            dl->AddLine(P(lx2, ly2 + ls.y), P(lx2 + ls.x, ly2 + ls.y), col_hi, 1.2f * g_s);
                            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        }
                        if (click) {
                            if (retry_click) updater_start_check(true);
                            else if (open_notes_modal) ImGui::OpenPopup("##updnotes");
                        }
                        right_x = lx2 - (us.state == UPD_CHK_AVAILABLE ? 36 : 24);
                    }
                }
                std::string done_tag = !updated.empty() ? updated : us.updated_from_tag;
                if (!done_tag.empty() && upd.empty() && ust == UPD_IDLE) {  // (just updated: left of checker status)
                    std::string m = std::string(TR("Updated to version ", "Atualizado para a versão ")) + tag_label(done_tag, false);
                    ImVec2 ms = text_size(F_LABEL, 14, m.c_str());
                    float mx = right_x - ms.x, my = H_ - 24 - ms.y / 2;
                    dl->AddCircleFilled(P(mx - 12, H_ - 24), 4.5f * g_s, C_TEAL);
                    text(dl, F_LABEL, 14, mx, my, C_TEAL, m.c_str());
                } else if (!us.update_notice.empty() && upd.empty() && ust == UPD_IDLE) {
                    const char *nm = TR("Update interrupted — previous version restored",
                                        "Atualização interrompida — versão anterior restaurada");
                    ImVec2 ms = text_size(F_LABEL, 14, nm);
                    float mx = right_x - ms.x, my = H_ - 24 - ms.y / 2;
                    dl->AddCircleFilled(P(mx - 12, H_ - 24), 4.5f * g_s, C_TEAL);
                    text(dl, F_LABEL, 14, mx, my, C_TEAL, nm);
                }
            }  // end if (use_legacy_shell) bottom bar

                float modal_w = std::min(760.0f, std::max(360.0f, ds.x - 60.0f));
                float modal_h = std::min(540.0f, std::max(300.0f, ds.y - 60.0f));
                ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, ds.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
                ImGui::SetNextWindowSize(ImVec2(modal_w, modal_h), ImGuiCond_Always);
                if (ImGui::BeginPopupModal("##updnotes", NULL, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize)) {
                    UpdaterSnapshot ms = updater_get_snapshot();
                    ImGui::PushFont(g_font_menu);
                    if (ms.state == UPD_CHK_AVAILABLE) {
                        float tri_r = 9.5f * g_s;
                        ImVec2 cur = ImGui::GetCursorScreenPos();
                        float line_h = ImGui::GetTextLineHeight();
                        draw_alert_triangle(ImGui::GetWindowDrawList(),
                                            ImVec2(cur.x + tri_r, cur.y + line_h * 0.5f),
                                            tri_r, IM_COL32(255, 194, 82, 255), IM_COL32(24, 26, 32, 255));
                        ImGui::Dummy(ImVec2(tri_r * 2.2f, line_h));
                        ImGui::SameLine(0.0f, 8.0f * g_s);
                        ImGui::TextColored(ImVec4(1.0f, 0.78f, 0.36f, 1.0f), "%s",
                                           (std::string(TR("Update Available: ", "Atualização disponível: ")) +
                                            updater_tag_label(ms.latest_tag, true)).c_str());
                    } else {
                        ImGui::Text("%s", TR("PokeV-Recomp Updates", "Atualizações do PokeV-Recomp"));
                    }
                    ImGui::PopFont();
                    if (ms.is_prerelease_channel) {
                        ImGui::Text(TR("Installed: %s   |   Latest pre-release: %s",
                                       "Instalada: %s   |   Último pré-lançamento: %s"),
                                    ms.current_version.c_str(),
                                    ms.latest_tag.empty() ? "-" : ms.latest_tag.c_str());
                    } else {
                        ImGui::Text(TR("Installed: %s   |   Latest stable: %s",
                                       "Instalada: %s   |   Última estável: %s"),
                                    ms.current_version.c_str(),
                                    ms.latest_tag.empty() ? "-" : ms.latest_tag.c_str());
                    }
                    if (!ms.error.empty())
                        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", ms.error.c_str());
                    if (!ms.install_error.empty())
                        ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", ms.install_error.c_str());
                    ImGui::Spacing();
                    float body_h = std::max(140.0f * g_s,
                                            ImGui::GetContentRegionAvail().y - ImGui::GetFrameHeightWithSpacing() * 2.7f);
                    ImGui::BeginChild("##upd_body", ImVec2(0.0f, body_h), true);
                    if (!ms.notes.empty()) {
                        std::vector<UpdaterMdBlock> blocks = updater_parse_markdown(ms.notes);
                        int link_id = 0;
                        auto render_spans = [&](const std::vector<UpdaterMdSpan> &spans, float indent_px, ImVec4 base_col) {
                            float start_x = ImGui::GetCursorPosX() + indent_px;
                            float max_x = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 8.0f * g_s;
                            ImGui::SetCursorPosX(start_x);
                            bool first_on_line = true;
                            for (const UpdaterMdSpan &sp : spans) {
                                ImVec4 col_sp = base_col;
                                if (sp.kind == UPD_SPAN_BOLD) col_sp = ImVec4(1.0f, 0.95f, 0.78f, 1.0f);
                                else if (sp.kind == UPD_SPAN_CODE) col_sp = ImVec4(0.62f, 0.94f, 0.86f, 1.0f);
                                else if (sp.kind == UPD_SPAN_LINK) col_sp = ImVec4(0.45f, 0.82f, 1.0f, 1.0f);

                                const std::string &txt = sp.text;
                                size_t i = 0, n = txt.size();
                                while (i < n) {
                                    size_t j = i;
                                    while (j < n && txt[j] != ' ') ++j;
                                    while (j < n && txt[j] == ' ') ++j;
                                    std::string tok = txt.substr(i, j - i);
                                    i = j;
                                    if (tok.empty()) continue;

                                    float tok_w = ImGui::CalcTextSize(tok.c_str()).x;
                                    float cur_x = ImGui::GetCursorPosX();
                                    if (!first_on_line && cur_x + tok_w > max_x) {
                                        ImGui::NewLine();
                                        ImGui::SetCursorPosX(start_x);
                                        size_t lead = tok.find_first_not_of(' ');
                                        if (lead != std::string::npos) tok = tok.substr(lead);
                                        else continue;
                                        tok_w = ImGui::CalcTextSize(tok.c_str()).x;
                                        first_on_line = true;
                                    }

                                    if (sp.kind == UPD_SPAN_CODE) {
                                        ImVec2 p = ImGui::GetCursorScreenPos();
                                        float lh = ImGui::GetTextLineHeight();
                                        ImGui::GetWindowDrawList()->AddRectFilled(
                                            ImVec2(p.x - 2.0f, p.y),
                                            ImVec2(p.x + tok_w + 2.0f, p.y + lh),
                                            IM_COL32(36, 48, 56, 210), 3.0f);
                                    }

                                    if (sp.kind == UPD_SPAN_LINK) {
                                        ImVec2 p = ImGui::GetCursorScreenPos();
                                        float lh = ImGui::GetTextLineHeight();
                                        ImGui::PushID(link_id++);
                                        bool clicked = ui_invisible_button("##mdlnk", ImVec2(std::max(4.0f, tok_w), lh),
                                                                           ImGuiButtonFlags_EnableNav);
                                        bool hovered = ImGui::IsItemHovered();
                                        ImGui::PopID();
                                        ImU32 ucol = ImGui::GetColorU32(hovered ? ImVec4(0.68f, 0.92f, 1.0f, 1.0f) : col_sp);
                                        ImGui::GetWindowDrawList()->AddText(p, ucol, tok.c_str());
                                        ImGui::GetWindowDrawList()->AddLine(
                                            ImVec2(p.x, p.y + lh - 1.0f),
                                            ImVec2(p.x + tok_w, p.y + lh - 1.0f), ucol, 1.0f);
                                        if (hovered) {
                                            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                                            ImGui::SetTooltip("%s", sp.url.c_str());
                                        }
                                        if (clicked) SDL_OpenURL(sp.url.c_str());
                                    } else {
                                        ImGui::TextColored(col_sp, "%s", tok.c_str());
                                    }
                                    ImGui::SameLine(0.0f, 0.0f);
                                    first_on_line = false;
                                }
                            }
                            ImGui::NewLine();
                        };

                        for (size_t bi = 0; bi < blocks.size(); ++bi) {
                            const UpdaterMdBlock &b = blocks[bi];
                            if (b.kind == UPD_MD_HEADING1) {
                                if (bi > 0) ImGui::Spacing();
                                ImGui::PushFont(g_font_menu);
                                render_spans(b.spans, 0.0f, ImVec4(1.0f, 0.85f, 0.45f, 1.0f));
                                ImGui::PopFont();
                                ImGui::Separator();
                                ImGui::Spacing();
                            } else if (b.kind == UPD_MD_HEADING2) {
                                if (bi > 0) ImGui::Spacing();
                                ImGui::PushFont(g_font_menu);
                                render_spans(b.spans, 0.0f, ImVec4(0.45f, 0.92f, 0.88f, 1.0f));
                                ImGui::PopFont();
                            } else if (b.kind == UPD_MD_HEADING3) {
                                if (bi > 0) ImGui::Spacing();
                                render_spans(b.spans, 0.0f, ImVec4(0.95f, 0.95f, 1.0f, 1.0f));
                            } else if (b.kind == UPD_MD_BULLET) {
                                ImGui::TextColored(ImVec4(0.45f, 0.92f, 0.88f, 1.0f), "•");
                                ImGui::SameLine(0.0f, 6.0f * g_s);
                                render_spans(b.spans, 4.0f * g_s, ImVec4(0.90f, 0.92f, 0.95f, 1.0f));
                            } else if (b.kind == UPD_MD_QUOTE) {
                                ImVec2 qp = ImGui::GetCursorScreenPos();
                                float qy0 = qp.y + 2.0f;
                                ImGui::BeginGroup();
                                render_spans(b.spans, 14.0f * g_s, ImVec4(0.76f, 0.84f, 0.90f, 1.0f));
                                ImGui::EndGroup();
                                float qy1 = ImGui::GetItemRectMax().y - 2.0f;
                                ImGui::GetWindowDrawList()->AddRectFilled(
                                    ImVec2(qp.x + 2.0f, qy0),
                                    ImVec2(qp.x + 5.0f * g_s, std::max(qy0 + 6.0f, qy1)),
                                    IM_COL32(90, 210, 195, 220), 2.0f);
                                ImGui::Spacing();
                            } else if (b.kind == UPD_MD_CODE) {
                                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.68f, 0.92f, 0.85f, 1.0f));
                                if (!b.spans.empty())
                                    ImGui::TextWrapped("%s", b.spans[0].text.c_str());
                                ImGui::PopStyleColor();
                                ImGui::Spacing();
                            } else {
                                render_spans(b.spans, 0.0f, ImVec4(0.90f, 0.92f, 0.95f, 1.0f));
                            }
                        }
                    } else {
                        ImGui::TextDisabled("%s", TR("No release notes available.", "Nenhuma nota de lançamento disponível."));
                    }
                    ImGui::EndChild();
                    ImGui::Spacing();

                    if (ms.state == UPD_CHK_AVAILABLE) {
                        bool is_win_zip = (ms.install_kind == UPD_INSTALL_WINDOWS_ZIP);
                        bool is_lin_app = (ms.install_kind == UPD_INSTALL_LINUX_APPIMAGE);
                        if (is_lin_app || is_win_zip) {
                            const std::string &asset_url = is_win_zip ? ms.windows_asset_url : ms.linux_asset_url;
                            if (ms.install_state == UPD_INST_DOWNLOADING) {
                                float frac = ms.total_bytes > 0 ? (float)ms.downloaded_bytes / (float)ms.total_bytes : 0.0f;
                                if (frac > 1.0f) frac = 1.0f;
                                char pbuf[96];
                                if (ms.total_bytes > 0)
                                    snprintf(pbuf, sizeof pbuf, "%.1f / %.1f MB", ms.downloaded_bytes / 1e6, ms.total_bytes / 1e6);
                                else
                                    snprintf(pbuf, sizeof pbuf, "%.1f MB", ms.downloaded_bytes / 1e6);
                                ImGui::ProgressBar(frac, ImVec2(420 * g_s, 0), pbuf);
                                ImGui::SameLine();
                                if (ImGui::Button(TR("Cancel Download", "Cancelar download"), ImVec2(170 * g_s, 0)))
                                    updater_cancel_install();
                            } else if (ms.install_state == UPD_INST_VERIFYING) {
                                ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.85f, 1), "%s",
                                                   TR("Verifying SHA-256 checksum...", "Verificando checksum SHA-256..."));
                            } else if (ms.install_state == UPD_INST_STAGED) {
                                ImGui::TextColored(ImVec4(0.4f, 0.9f, 0.85f, 1), "%s",
                                                   is_win_zip
                                                       ? TR("Verified (SHA-256 OK). Ready to install update and restart.",
                                                            "Verificado (SHA-256 OK). Pronto para instalar a atualização e reiniciar.")
                                                       : TR("Verified (SHA-256 OK). Ready to replace AppImage and restart.",
                                                            "Verificado (SHA-256 OK). Pronto para substituir o AppImage e reiniciar."));
                                if (ImGui::Button(TR("Install & Restart", "Instalar e reiniciar"), ImVec2(220 * g_s, 0))) {
                                    if (updater_launch_external_apply_and_exit_ready()) {
                                        g_plugin_prep.shutdown();
                                        updater_shutdown();
                                        exit(0);
                                    }
                                }
                                ImGui::SameLine();
                            } else if (!asset_url.empty() && !ms.sha256sums_url.empty()) {
                                if (ImGui::Button(TR("Download & Update", "Baixar e atualizar"), ImVec2(200 * g_s, 0)))
                                    ImGui::OpenPopup("##updconfirm_install");
                                ImGui::SameLine();
                            }
                        } else if (!ms.install_reason.empty()) {
                            ImGui::TextDisabled("%s", ms.install_reason.c_str());
                        }
                    }

                    ImGui::SetNextWindowPos(P(W_ / 2, H_ / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
                    if (ImGui::BeginPopupModal("##updconfirm_install", NULL, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar)) {
                        bool is_win_zip = (ms.install_kind == UPD_INSTALL_WINDOWS_ZIP);
                        uint64_t asset_sz = is_win_zip ? ms.windows_asset_size : ms.linux_asset_size;
                        ImGui::PushFont(g_font_menu);
                        ImGui::TextColored(ImVec4(1, 0.72f, 0.4f, 1), "%s",
                                           (std::string(is_win_zip
                                                            ? TR("Update PokeV-Recomp to ", "Atualizar PokeV-Recomp para ")
                                                            : TR("Update AppImage to ", "Atualizar AppImage para ")) +
                                            updater_tag_label(ms.latest_tag, false) + "?").c_str());
                        ImGui::PopFont();
                        if (asset_sz > 0) {
                            ImGui::Text(is_win_zip
                                            ? TR("Downloads %.1f MB from GitHub, verifies SHA-256, backs up current app files and restarts.",
                                                 "Baixa %.1f MB do GitHub, verifica o SHA-256, faz backup dos arquivos atuais e reinicia.")
                                            : TR("Downloads %.1f MB from GitHub, verifies SHA-256, backs up your current AppImage and restarts.",
                                                 "Baixa %.1f MB do GitHub, verifica o SHA-256, faz backup do AppImage atual e reinicia."),
                                        asset_sz / 1e6);
                        } else {
                            ImGui::Text("%s", is_win_zip
                                                  ? TR("Downloads the update ZIP from GitHub, verifies SHA-256, backs up current app files and restarts.",
                                                       "Baixa o ZIP de atualização do GitHub, verifica o SHA-256, faz backup dos arquivos atuais e reinicia.")
                                                  : TR("Downloads the new AppImage from GitHub, verifies SHA-256, backs up the current one and restarts.",
                                                       "Baixa o novo AppImage do GitHub, verifica o SHA-256, faz backup do atual e reinicia."));
                        }
                        ImGui::TextDisabled("%s", TR("Saves, settings, mods and compiled game data are never modified.",
                                                     "Saves, configurações, mods e dados do jogo nunca são alterados."));
                        ImGui::Spacing();
                        if (ImGui::Button(TR("Confirm", "Confirmar"), ImVec2(180 * g_s, 0))) {
                            updater_start_install();
                            ImGui::CloseCurrentPopup();
                        }
                        ImGui::SameLine();
                        ImGui::SetItemDefaultFocus();
                        if (ImGui::Button(TR("Cancel", "Cancelar"), ImVec2(180 * g_s, 0)) ||
                            ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) ||
                            ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                            ImGui::CloseCurrentPopup();
                        ImGui::EndPopup();
                    }

                    if (!ms.html_url.empty()) {
                        if (ImGui::Button(TR("Open GitHub Release", "Abrir no GitHub"), ImVec2(200 * g_s, 0)))
                            SDL_OpenURL(ms.html_url.c_str());
                        ImGui::SameLine();
                    }
                    if (ms.install_state != UPD_INST_DOWNLOADING && ms.install_state != UPD_INST_VERIFYING) {
                        if (ImGui::Button(ms.state == UPD_CHK_CHECKING ? TR("Checking...", "Verificando...") : TR("Check again", "Verificar novamente"),
                                          ImVec2(180 * g_s, 0)) && ms.state != UPD_CHK_CHECKING) {
                            updater_start_check(true);
                        }
                        ImGui::SameLine();
                    }
                    ImGui::SetItemDefaultFocus();
                    if (ImGui::Button(TR("Close", "Fechar"), ImVec2(140 * g_s, 0)) ||
                        ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                        ImGui::CloseCurrentPopup();
                    ImGui::EndPopup();
                }
            }
            if (const char *f = getenv("LARECOMP_LAUNCHER_FONT")) {  // (test) which typeface this window shows
                const char *b = strrchr(f, '/');
                dl->AddText(P(8, 70), IM_COL32(255, 255, 255, 255), b ? b + 1 : f);
            }
            ImGui::End();
            ImGui::PopStyleColor();
            }  // end if (use_legacy_shell)

            osk_draw(g_font_menu, s * 0.7f);  // (a text field activated with the controller)
            typed_before = ui_text_busy();
            if (!use_legacy_shell) {
                // Process Esc / Gamepad B back-to-Home AFTER hosted legacy views so Settings -> Controls
                // subpages can consume Back first, and draw toasts last so ##launcher never occludes them.
                launcher::views::handle_shell_back_shortcut(
                    controller, shell_input_captured || typed_before || controls_ui_took_back(), popup);
                launcher::views::render_app_shell_toasts(controller);
            }
            popup_before = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
            // Final launch gate: no indirect path (popups, g_play_pending, autoplay) can exit launcher_run() in an
            // update recovery.
            if (play && updater_is_recovery_blocked())
                play = false;

            bool shot = shot_at && ++frame == shot_at;
            const char *shot_path = getenv("LARECOMP_SHOT_PATH") ? getenv("LARECOMP_SHOT_PATH") : "build/launcher.png";
            render_host.end_frame(shot ? shot_path : nullptr);
            if (controller.consume_exit_for_updater_request()) {
                g_plugin_prep.shutdown();
                controller.shutdown();
                g_files_size_cache.stop();
                party_icons_clear();
                item_icons_clear();
                hd_stop(false);
                render_host.shutdown(false);
                updater_shutdown();
                exit(0);
            }
            if (controller.consume_restart_request()) {
                g_plugin_prep.shutdown();
                controller.shutdown();
                g_files_size_cache.stop();
                party_icons_clear();
                item_icons_clear();
                hd_stop(false);
                settings_save();
                render_host.shutdown(false);
                updater_shutdown();
#ifdef _WIN32
                if (plat_relaunch()) exit(0);
#endif
                rt_paths_restart();
            }
            if (shot) {
                g_plugin_prep.shutdown();
                controller.shutdown();
                g_files_size_cache.stop();
                party_icons_clear();
                item_icons_clear();
                render_host.shutdown(false);
                updater_shutdown();
                exit(0);
            }
        }
#ifdef RT_METAL
        }  // @autoreleasepool
#endif
    }
    // play: hand the window to the game - fullscreen now, if that is the setting (the start screen always opens in a
    // window: ui_window_init and menu_apply_window_requests leave it windowed while g_start_screen is set)
    g_plugin_prep.shutdown();
    // (chosen a moment ago, then Play: the game reads these files as it starts, so they have to be there. 15 s each at most)
    for (int n = 0; n < 150 && opposite_scene_step(controller) == launcher::LauncherAppState::ScenePrep::Making; n++) usleep(100000);
    for (int n = 0; n < 150 && hisui_table_step(controller) == launcher::LauncherAppState::ScenePrep::Making; n++) usleep(100000);
    for (int n = 0; n < 180 && spawn_data_step(controller) == launcher::LauncherAppState::ScenePrep::Making; n++) usleep(100000);
    controller.shutdown();
    g_files_size_cache.stop();
    g_files_size_cache_suspended = false;
    party_icons_clear();
    item_icons_clear();
    updater_shutdown();
    hd_stop(false);  // (the HD textures' scaling would take the GPU from the game: on again when this screen opens)
    if (!use_legacy_shell) {
        g_root = resolve_slot_dir(launcher::slot_key(controller.state().active_game));
    }
    if (root && root_cap) snprintf(root, root_cap, "%s", g_root.c_str());
    settings_save();
    xbox_layout_before_play();
    render_host.shutdown(true);
    g_start_screen = 0;
}

// ------------------------------------------------------------------ windowless --prepare (RecompLauncher setup step)
static std::string parent_dir_or_dot(const std::string &p) {
    size_t slash = p.find_last_of("/\\");
    return slash != std::string::npos ? p.substr(0, slash) : ".";
}

static bool resolve_prep_keys(const std::string &search_dir, const char *keys_path, const char *title_keys_path,
                              std::string &keys, std::string &tkeys) {
    std::string bad;
    keys = (keys_path && *keys_path) ? keys_path : find_keys(search_dir, &bad);
    if (keys.empty()) {
        log_err("%s\n",
                bad.empty() ? "prod.keys not found. Select your Switch prod.keys in Easy Setup or pass --keys=<path>."
                            : ("\"" + bad + "\" is not a valid prod.keys (missing header_key).").c_str());
        return false;
    }
    tkeys = (title_keys_path && *title_keys_path) ? title_keys_path : find_title_keys(search_dir, keys);
    return true;
}

static std::string dlc_stamp_for(const std::vector<std::string> &dlcs) {
    std::vector<std::string> sorted = dlcs;
    std::sort(sorted.begin(), sorted.end());
    std::string out;
    for (const auto &p : sorted) {
        struct stat sb;
        char line[1280];
        if (!stat(p.c_str(), &sb))
            snprintf(line, sizeof line, "%s|%llu|%llu\n", p.c_str(), (unsigned long long)sb.st_size,
                     (unsigned long long)sb.st_mtime);
        else
            snprintf(line, sizeof line, "%s|?|?\n", p.c_str());
        out += line;
    }
    return out;
}

static bool aoc_has_bins(const std::string &root) {
    DIR *d = opendir((root + "/aoc").c_str());
    if (!d) return false;
    bool found = false;
    while (struct dirent *e = readdir(d)) {
        size_t n = strlen(e->d_name);
        if (n > 4 && !strcmp(e->d_name + n - 4, ".bin")) {
            found = true;
            break;
        }
    }
    closedir(d);
    return found;
}

static bool dlc_stamp_matches(const std::string &root, const std::vector<std::string> &dlcs) {
    if (dlcs.empty()) return true;
    if (!aoc_has_bins(root)) return false;
    FILE *f = fopen((root + "/aoc/.dlc_stamp").c_str(), "rb");
    if (!f) return false;
    std::string have;
    char buf[1024];
    size_t k;
    while ((k = fread(buf, 1, sizeof buf, f)) > 0) have.append(buf, k);
    fclose(f);
    return have == dlc_stamp_for(dlcs);
}

static void write_dlc_stamp(const std::string &root, const std::vector<std::string> &dlcs) {
    if (dlcs.empty()) return;
    mkdir((root + "/aoc").c_str(), 0755);
    FILE *f = fopen((root + "/aoc/.dlc_stamp").c_str(), "wb");
    if (!f) return;
    std::string stamp = dlc_stamp_for(dlcs);
    fwrite(stamp.data(), 1, stamp.size(), f);
    fclose(f);
}

static bool import_aoc_packages(const std::vector<std::string> &dlcs, const char *keys_path, const char *title_keys_path,
                                const char *game_path) {
    std::string search_dir = !dlcs.empty() ? parent_dir_or_dot(dlcs[0])
                                           : (game_path && *game_path ? parent_dir_or_dot(game_path) : ".");
    std::vector<std::string> nups = only_nups(dlcs), rest = only_nups(dlcs, false);  // (.nup DLC: no keys)
    std::string keys, tkeys, err;
    if (!rest.empty() && !resolve_prep_keys(search_dir, keys_path, title_keys_path, keys, tkeys)) return false;
    ensure_dir_for_root(g_root);
    for (auto *set : {&nups, &rest}) {
        if (!set->empty() && !import_packages(*set, keys, tkeys, err, true)) {
            log_err("%s\n", err.empty() ? "Failed to import DLC packages." : err.c_str());
            return false;
        }
    }
    write_dlc_stamp(g_root, dlcs);
    return true;
}

// A .nup game: the base game, its update and its DLC read from it by zaimport --nup, without keys, plus an update or
// DLC picked apart as a .nup. An .nsp / .xci update can't go over it (zaimport applies those to the base game's
// encrypted NCA, which a .nup doesn't have); DLC picked as .nsp / .xci are imported after it, with the keys.
static bool prepare_from_nup(const std::vector<std::string> &nups, const char *update_path,
                             const std::vector<std::string> &dlcs, const char *keys_path, const char *title_keys_path) {
    std::vector<std::string> pkgs = nups, other_dlcs = only_nups(dlcs, false);
    if (update_path && *update_path) {
        if (!is_nup(update_path)) {
            printf("wrong-input update An .nsp / .xci update can't be applied to a .nup game. Put the update in your "
                   ".nup (the NUP tool packs the base game, its update and DLC into one file), or choose the update as "
                   "a .nup.\n");
            fflush(stdout);
            return false;
        }
        pkgs.push_back(update_path);
    }
    for (const auto &d : only_nups(dlcs))
        if (std::find(pkgs.begin(), pkgs.end(), d) == pkgs.end()) pkgs.push_back(d);
    rt_remove_game_files(g_root.c_str());
    ensure_dir_for_root(g_root);
    printf("progress 0.05 Reading your .nup...\n");
    fflush(stdout);
    std::string err;
    if (!import_packages(pkgs, "", "", err)) {
        log_err("%s\n", err.empty() ? "Failed to read the .nup." : err.c_str());
        return false;
    }
    if (!other_dlcs.empty()) {
        printf("progress 0.15 Importing DLC packages...\n");
        fflush(stdout);
        if (!import_aoc_packages(other_dlcs, keys_path, title_keys_path, NULL)) return false;
    }
    write_dlc_stamp(g_root, dlcs);
    return true;
}

extern "C" int launcher_prepare(const char *root, const char *game_path, const char *update_path,
                                const char *const *dlc_paths, int dlc_count,
                                const char *keys_path, const char *title_keys_path) {
    g_root = root ? root : "extracted";
    settings_load();
    char foreign[160] = "";
    if (rt_game_files_foreign(g_root.c_str(), foreign, sizeof foreign)) {
        log_err("The data folder holds %s's files from another app; refusing to overwrite them.\n", foreign);
        return 1;
    }
    std::vector<std::string> dlcs;
    for (int i = 0; i < dlc_count; i++) {
        if (dlc_paths && dlc_paths[i] && *dlc_paths[i]) {
            std::string p = dlc_paths[i];
            if (std::find(dlcs.begin(), dlcs.end(), p) == dlcs.end()) dlcs.push_back(p);
        }
    }
    bool dlc_needed = !dlcs.empty() && !dlc_stamp_matches(g_root, dlcs);
    if (check_game_files(g_root).empty()) {
        if (dlc_needed) {
            printf("progress 0.05 Importing DLC packages...\n");
            fflush(stdout);
            if (!import_aoc_packages(dlcs, keys_path, title_keys_path, game_path)) return 1;
            if (prompts_wanted()) {
                printf("progress 0.94 Drawing controller button icons...\n");
                fflush(stdout);
                make_prompts(true);
            }
            printf("progress 1 Ready\n");
            fflush(stdout);
            return 0;
        }
        if (prompts_wanted()) {
            printf("progress 0.94 Drawing controller button icons...\n");
            fflush(stdout);
            make_prompts(true);
        }
        printf("progress 1 Already built\n");
        fflush(stdout);
        return 0;
    }
    bool copied_ready = check_copied_files(g_root).empty();
    g_prep_base = copied_ready ? 0.0 : 0.25;
    if (copied_ready) {
        if (dlc_needed) {
            printf("progress 0.05 Importing DLC packages...\n");
            fflush(stdout);
            if (!import_aoc_packages(dlcs, keys_path, title_keys_path, game_path)) return 1;
        }
    } else {
        if (!game_path || !*game_path) {
            log_err("No game path provided. Select your Pokémon Violet 4.0.0 copy or pass --game=<path>.\n");
            return 1;
        }
        printf("progress 0.01 Checking game files...\n");
        fflush(stdout);
        bool from_nup = false;
        if (is_dir(game_path)) {
            std::string exefs, romfs;
            bool unusable = false;
            find_game(game_path, 0, exefs, romfs, unusable);
            if (!exefs.empty() && !romfs.empty()) {
                if (!build_id_ok(exefs + "/main")) {
                    log_err("%s\n", build_id_detail(exefs + "/main").c_str());
                    return 1;
                }
                if (path_overlaps_dest(game_path, g_root.c_str()) || path_overlaps_dest(exefs.c_str(), g_root.c_str()) ||
                    path_overlaps_dest(romfs.c_str(), g_root.c_str())) {
                    log_err("Refusing to prepare: the source folder overlaps the data folder (%s).\n",
                            g_root.c_str());
                    return 1;
                }
                rt_remove_game_files(g_root.c_str());
                ensure_dir_for_root(g_root);
                printf("progress 0.05 Copying game files...\n");
                fflush(stdout);
                if (!romfs_copy_tree(exefs.c_str(), (g_root + "/exefs").c_str(), NULL) ||
                    !romfs_copy_tree(romfs.c_str(), (g_root + "/romfs").c_str(), NULL)) {
                    log_err("Failed to copy exefs/romfs into the data folder.\n");
                    return 1;
                }
                if (!dlcs.empty()) {
                    printf("progress 0.15 Importing DLC packages...\n");
                    fflush(stdout);
                    if (!import_aoc_packages(dlcs, keys_path, title_keys_path, game_path)) return 1;
                }
            } else {
                std::vector<std::string> pkgs;
                int compressed = 0;
                find_packages(game_path, 0, pkgs, compressed);
                if (pkgs.empty()) {
                    log_err("%s\n",
                            compressed ? "Your dump is compressed (.nsz / .xcz): decompress it to .nsp / .xci first."
                                       : "No Pokémon Violet or Scarlet game files (.nup, .nsp, .xci, or exefs+romfs) found in that folder.");
                    return 1;
                }
                std::vector<std::string> nups = only_nups(pkgs);
                if (path_overlaps_dest(game_path, g_root.c_str())) {
                    log_err("Refusing to prepare: the source folder overlaps the data folder (%s).\n",
                            g_root.c_str());
                    return 1;
                }
                if (!nups.empty()) {  // (a .nup there: the game from it, no keys; an .xci / .nsp beside it isn't used)
                    if (!prepare_from_nup(nups, update_path, dlcs, keys_path, title_keys_path)) return 1;
                    from_nup = true;
                } else {
                    for (const auto &d : dlcs) {
                        if (std::find(pkgs.begin(), pkgs.end(), d) == pkgs.end()) pkgs.push_back(d);
                    }
                    std::string keys, tkeys, err;
                    if (!resolve_prep_keys(game_path, keys_path, title_keys_path, keys, tkeys)) return 1;
                    rt_remove_game_files(g_root.c_str());
                    ensure_dir_for_root(g_root);
                    printf("progress 0.05 Importing game packages...\n");
                    fflush(stdout);
                    if (!import_packages(pkgs, keys, tkeys, err)) {
                        log_err("%s\n", err.empty() ? "Failed to import game packages." : err.c_str());
                        return 1;
                    }
                    write_dlc_stamp(g_root, dlcs);
                }
            }
        } else if (is_nup(game_path)) {  // (a .nup: unencrypted, so --keys / --title-keys aren't needed or read)
            if (!prepare_from_nup({game_path}, update_path, dlcs, keys_path, title_keys_path)) return 1;
            from_nup = true;
        } else {
            std::vector<std::string> pkgs = {game_path};
            if (update_path && *update_path) pkgs.push_back(update_path);
            for (const auto &d : dlcs) {
                if (std::find(pkgs.begin(), pkgs.end(), d) == pkgs.end()) pkgs.push_back(d);
            }
            std::string dir = parent_dir_or_dot(game_path);
            std::string keys, tkeys, err;
            if (!resolve_prep_keys(dir, keys_path, title_keys_path, keys, tkeys)) return 1;
            rt_remove_game_files(g_root.c_str());
            ensure_dir_for_root(g_root);
            printf("progress 0.05 Importing game packages...\n");
            fflush(stdout);
            if (!import_packages(pkgs, keys, tkeys, err)) {
                log_err("%s\n", err.empty() ? "Failed to import game packages." : err.c_str());
                return 1;
            }
            write_dlc_stamp(g_root, dlcs);
        }
        if (!build_id_ok(g_root + "/exefs/main")) {
            log_err("%s\n", build_id_detail(g_root + "/exefs/main").c_str());
            if (from_nup)  // (the launcher leaves --update out when the .nup holds one: the 4.0.0 one wasn't there)
                log_err("PokeV-Recomp needs the game updated to 4.0.0: put the 4.0.0 update in your .nup (the NUP "
                                "tool packs the base game, its update and DLC into one file), or choose the update as a "
                                ".nup.\n");
            return 1;
        }
    }
    printf("progress %.2f Building game code...\n", g_prep_base);
    fflush(stdout);
    g_prep_stdout_progress = true;
    bool built = build_game_code();
    g_prep_stdout_progress = false;
    if (!built) {
        log_err("%s\n", !g_fail_detail.empty() ? g_fail_detail.c_str() : "Failed to build game code.");
        return 1;
    }
    if (prompts_wanted()) {
        printf("progress 0.94 Drawing controller button icons...\n");
        fflush(stdout);
        make_prompts(true);
    }
    printf("progress 1 Ready\n");
    fflush(stdout);
    return 0;
}
