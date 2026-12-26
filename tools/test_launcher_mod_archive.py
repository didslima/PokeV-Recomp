#!/usr/bin/env python3
"""Installing a mod from the archive the player picked, with the real mod_install_thread of runtime/ui/launcher.mm.

Most Linux systems have no bsdtar, and GNU tar can't open a .zip: every mod's .zip was refused there. Checked here:
1. "archive": infra/mod_archive.h alone (which reader opens what; a mod's loose files for Trinity). Everywhere.
2. "install": the code cut from launcher.mm, from the archive to mods/<name>/, with the system's own GNU tar and no
   bsdtar. Linux only (the other systems' tar is bsdtar); said to be NOT RUN elsewhere."""
import os
import subprocess
import sys
import tempfile
import zipfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import test_launcher_dlc as dlc  # noqa: E402  (COMMON)
import test_launcher_ui as ui  # noqa: E402  (find_cxx, find_sanitizer_cxx)

ARCHIVE = dlc.COMMON + r'''
#include "launcher/infra/mod_archive.h"
using namespace launcher;

int main(int, char **argv) {
    const fs::path in = fs::u8path(argv[1]), out = fs::u8path(argv[2]);
    std::string why;
    int ran = 0;
    auto tar = [&](bool ok) { return [&ran, ok] { ran++; return ok; }; };
    auto open_it = [&](const char *name, bool bsdtar, bool tar_ok) {
        fs::remove_all(out);
        fs::create_directories(out);
        ran = 0;
        return extract_mod_archive((in / name).u8string(), out.u8string(), bsdtar, tar(tar_ok), why);
    };
    auto empty = [&] { return !fs::exists(out) || fs::is_empty(out); };
    // GNU tar's system: a .zip never reaches it, whatever its name
    for (const char *n : {"good.zip", "named.rar"}) {
        assert(open_it(n, false, false) == ModArchiveResult::Extracted && ran == 0);
        assert(get(out / "My Mod/romfs/arc/a.bin") == "abc");
    }
    // bsdtar's: as before, tar opens everything
    assert(open_it("good.zip", true, true) == ModArchiveResult::Extracted && ran == 1 && fs::is_empty(out));
    assert(open_it("good.zip", true, false) == ModArchiveResult::Failed && ran == 1);
    assert(open_it("mod.7z", true, false) == ModArchiveResult::Failed);
    // refused, and nothing left behind
    assert(open_it("cut.zip", false, true) == ModArchiveResult::Failed && ran == 0 && !why.empty() && empty());
    assert(open_it("escape.zip", false, true) == ModArchiveResult::Failed && ran == 0 && empty());
    assert(!fs::exists(out.parent_path() / "evil.txt"));
    // not a .zip: tar's
    assert(open_it("tar.zip", false, true) == ModArchiveResult::Extracted && ran == 1 && why.empty());
    assert(open_it("MOD.RAR", false, false) == ModArchiveResult::NeedsTool);
    assert(open_it("mod.7z", false, false) == ModArchiveResult::NeedsTool);
    assert(open_it("junk.zip", false, false) == ModArchiveResult::Failed);

    const fs::path t = out / "trinity";
    fs::remove_all(t);
    assert(!is_trinity_loose_files(t.u8string()));  // (no such folder)
    fs::create_directories(t / "audio");
    assert(!is_trinity_loose_files(t.u8string()));
    fs::create_directories(t / "World");
    assert(is_trinity_loose_files(t.u8string()));
    fs::create_directories(out / "wrap/one/appli");
    fs::create_directories(out / "wrap/one/script");
    assert(is_trinity_loose_files((out / "wrap").u8string()));       // (inside the one folder of the archive)
    fs::create_directories(out / "wrap/other");
    assert(!is_trinity_loose_files((out / "wrap").u8string()));
    std::printf("ok: archive\n");
}
'''

INSTALL_HEAD = dlc.COMMON + r'''
#include "launcher/infra/mod_archive.h"
#include <algorithm>
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#define TR(en, pt) (en)
#define SV_PLUGIN_FILE "exefs/subsdk9"
typedef int PlatProc;
static std::string g_log;
static void log_err(const char *f, ...) { g_log += f; }
static const char *rt_data_root(void) { static std::string d = fs::current_path().string(); return d.c_str(); }
static bool is_dir(const std::string &p) { return fs::is_directory(p); }
// (as on a system without bsdtar, even if this one has it)
static bool file_exists(const std::string &p) { return p != "/usr/bin/bsdtar" && fs::exists(p); }
static void plat_remove_tree(const char *p) { fs::remove_all(p); }
static PlatProc plat_spawn(const char *const *av, const char *log, bool) {
    PlatProc p = fork();
    if (p) return p;
    if (!freopen(log, "w", stderr)) _exit(126);
    execv(av[0], (char *const *)av);
    _exit(127);
}
static int plat_proc_wait(PlatProc p, bool) { int st = 0; waitpid(p, &st, 0); return WIFEXITED(st) ? WEXITSTATUS(st) : 255; }
static bool sv_plugin_known(const char *) { return true; }
static bool copy_save_tree(const std::string &a, const std::string &b) {
    std::error_code ec;
    fs::copy(a, b, fs::copy_options::recursive, ec);
    return !ec;
}
static pthread_mutex_t g_mod_lock = PTHREAD_MUTEX_INITIALIZER;
static std::string g_mod_pick, g_mod_msg, g_mod_installed;
static bool g_mod_failed, g_mod_installed_off;
static std::atomic<bool> g_mods_changed{false}, g_mod_busy{false};
'''

INSTALL_TESTS = r'''
static std::string install(const fs::path &p, bool ok) {
    g_mod_pick = p.string(), g_mod_msg.clear(), g_mod_installed.clear(), g_mod_busy = true;
    mod_install_thread(nullptr);
    if (g_mod_failed == ok) std::fprintf(stderr, "%s: %s\n%s\n", p.c_str(), g_mod_msg.c_str(), g_log.c_str());
    assert(g_mod_failed != ok && !g_mod_busy && g_mod_installed.empty() == !ok);
    assert(!fs::exists("mods/.install") && !fs::exists("mods/.install.log"));
    return ok ? g_mod_installed : g_mod_msg;
}
static bool says(const std::string &msg, const char *what) { return msg.find(what) != std::string::npos; }

int main(int, char **argv) {
    const fs::path in = fs::absolute(argv[1]), work = argv[2];
    fs::create_directories(work);
    fs::current_path(work);
    assert(!system_tar_is_bsdtar());
    assert(install(in / "good.zip", true) == "My Mod" && get("mods/My Mod/romfs/arc/a.bin") == "abc");
    assert(install(in / "good.zip", true) == "My Mod (2)");               // (never over another)
    const std::string c = install(in / "compass.zip", true);              // romfs/ and exefs/ at the top, no arc/
    assert(c == "compass" && get("mods/compass/romfs/world/w.bin") == "w" && get("mods/compass/exefs/subsdk9") == "code");
    assert(install(in / "mod.tar", true) == "Tar Mod" && get("mods/Tar Mod/romfs/arc/t.bin") == "t");
    size_t n = 0;
    for (auto &e : fs::directory_iterator("mods")) (void)e, n++;
    assert(says(install(in / "trinity.zip", false), "Trinity"));
    assert(says(install(in / "other.zip", false), "No romfs folder"));
    assert(says(install(in / "code.zip", false), "game's code"));
    assert(says(install(in / "cut.zip", false), "couldn't be opened"));
    assert(says(install(in / "junk.zip", false), "couldn't be opened"));
    assert(says(install(in / "mod.7z", false), "Install folder"));
    for (auto &e : fs::directory_iterator("mods")) (void)e, n--;
    assert(n == 0);                                                       // (a refused one leaves nothing)
    std::printf("ok: install (launcher.mm)\n");
}
'''


def install_harness():
    s = (ROOT / "runtime/ui/launcher.mm").read_text(encoding="utf-8")

    def cut(a, b="\n}\n"):
        i = s.index(a)
        return s[i:s.index(b, i)] + b
    return (INSTALL_HEAD + cut("static std::string system_tar(void) {") + cut("static bool system_tar_is_bsdtar(") +
            cut("static bool run_tool(const std::vector<const char *> &args, const char *log) {") + cut("static bool run_tar_extract(const std::string &archive_path, const std::string &dest_dir, const char *log_path) {") +
            cut("static std::string lower(") + cut("static std::string base_name(") + cut("static std::string strip_archive_ext(") +
            cut("static std::string safe_name(") + cut("static bool exefs_has_code(") + cut("static std::string mod_code_beside(") +
            cut("static std::string find_mod_romfs(") + cut("static void *mod_install_thread(") + INSTALL_TESTS)


def make_archives(d):
    def z(name, files):
        with zipfile.ZipFile(d / name, "w", zipfile.ZIP_DEFLATED) as f:
            for n, data in files.items():
                f.writestr(n, data)
    good = {"My Mod/romfs/arc/a.bin": "abc", "My Mod/readme.txt": "x"}
    z("good.zip", good)
    z("named.rar", good)
    z("compass.zip", {"romfs/world/w.bin": "w", "exefs/subsdk9": "code"})
    z("trinity.zip", {"appli/a": "1", "message/m": "2", "world/w": "3"})
    z("other.zip", {"notes/a.txt": "1"})
    z("code.zip", {"exefs/main.npdm": "1"})
    z("escape.zip", {"ok.txt": "1", "../evil.txt": "2"})
    z("big.zip", {"romfs/arc/b.bin": os.urandom(4000)})
    (d / "cut.zip").write_bytes((d / "big.zip").read_bytes()[:3000])
    (d / "junk.zip").write_bytes(b"not an archive at all")
    (d / "mod.7z").write_bytes(b"7z\xbc\xaf\x27\x1c" + bytes(40))
    (d / "MOD.RAR").write_bytes(b"Rar!\x1a\x07" + bytes(40))
    import io
    import tarfile
    for n in ("tar.zip", "mod.tar"):
        with tarfile.open(d / n, "w") as t:
            i = tarfile.TarInfo("Tar Mod/romfs/arc/t.bin")
            i.size = 1
            t.addfile(i, io.BytesIO(b"t"))


def run(suite, harness, cxx, flags, label, td):
    src = Path(td) / f"{suite}_{label}.cpp"
    src.write_text(harness, encoding="utf-8")
    exe = Path(td) / f"{suite}_{label}{'.exe' if os.name == 'nt' else ''}"
    R = ROOT / "runtime"
    r = subprocess.run([*cxx, "-std=c++17", "-g", "-Wall", "-Wextra", "-Wno-unused-function", "-pthread", *flags,
                        f"-I{R / 'ui'}", f"-I{R}", str(src), str(R / "ui/win_zip.cpp"), "-o", str(exe)],
                       capture_output=True, text=True, encoding="utf-8", errors="replace")
    if r.returncode:
        return f"FAIL compile {suite} ({label}):\n{r.stdout}\n{r.stderr}"
    r = subprocess.run([str(exe), str(Path(td) / "in"), str(Path(td) / f"out_{suite}_{label}" / "x")], capture_output=True,
                       text=True, encoding="utf-8", errors="replace", timeout=300)
    if r.returncode or not r.stdout.startswith("ok"):
        return f"FAIL {suite} ({label}), exit {r.returncode}:\n{r.stdout[-2000:]}\n{r.stderr[-6000:]}"
    print(f"PASS {suite} [{label}]: {r.stdout.strip()}", flush=True)
    return None


def main():
    skip_san = os.environ.get("SKIP_SANITIZERS", "0") == "1" or os.name == "nt"
    kinds = [("standard", ui.find_cxx(), ["-O1"])]
    if not skip_san:
        cxx = ui.find_sanitizer_cxx(kinds[0][1], "-fsanitize=address,undefined")
        if cxx:
            kinds.append(("asan_ubsan", cxx, ["-O1", "-fsanitize=address,undefined"]))
        elif os.environ.get("REQUIRE_SANITIZERS", "0") == "1":
            sys.exit("FAIL: no compiler with the address sanitizer")
        else:
            print("NOT RUN: asan_ubsan (no compiler with it)")
    suites = [("archive", ARCHIVE)]
    if sys.platform.startswith("linux"):
        suites.append(("install", install_harness()))
    else:
        print("NOT RUN: install (this system's tar is bsdtar)")
    with tempfile.TemporaryDirectory(prefix="pokev-modzip-") as td:
        (Path(td) / "in").mkdir()
        make_archives(Path(td) / "in")
        with ThreadPoolExecutor(4) as ex:
            jobs = [ex.submit(run, s, h, c, f, lbl, td) for s, h in suites for lbl, c, f in kinds]
            bad = [e for e in (j.result() for j in jobs) if e]
    if bad:
        sys.exit("\n".join(bad))
    print("All mod archive tests passed.")


if __name__ == "__main__":
    main()
