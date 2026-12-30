"""Milestone 1 architectural foundation tests (headless C++17, zero GPU/SDL/ImGui required).

Exercises and validates:
- Domain models: game_slot, cheats_model, party_reader, mods_model, saves_model,
  nuzlocke_reader, diagnostics_model
- Infrastructure: font_store (incl. Windows backslash & Unicode paths), file_size_cache
  (async worker, symlinks, cancellation, stale-generation rejection, suspension),
  job_runner (single-flight, progress, cancel, exceptions, shutdown), texture_store lifecycle
- Application workflows: notifications, build_workflow (setup, fixed recompile, cancel),
  cheat_workflow (fixed post-setup lockout, async query/apply, SaveEditGuard, backup-first,
  runtime cheat guard, Scarlet/Violet save isolation, no false success toasts)

Runs both standard (-O2 -Wall -Wextra -Werror) and sanitizer builds (ASan+UBSan and TSan on Linux/clang++).
"""
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parent.parent

HARNESS_CPP = r'''
#include <assert.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "runtime/ui/launcher/domain/game_slot.h"
#include "runtime/ui/launcher/domain/cheats_model.h"
#include "runtime/ui/launcher/domain/party_reader.h"
#include "runtime/ui/launcher/domain/mods_model.h"
#include "runtime/ui/launcher/domain/saves_model.h"
#include "runtime/ui/launcher/domain/nuzlocke_reader.h"
#include "runtime/ui/launcher/domain/diagnostics_model.h"
#include "runtime/ui/launcher/infra/file_size_cache.h"
#include "runtime/ui/launcher/infra/font_store.h"
#include "runtime/ui/launcher/infra/job_runner.h"
#include "runtime/ui/launcher/infra/texture_store.h"
#include "runtime/ui/launcher/app/notifications.h"
#include "runtime/ui/launcher/app/build_workflow.h"
#include "runtime/ui/launcher/app/cheat_workflow.h"

namespace fs = std::filesystem;

// Mock backend texture create/destroy for TextureStore lifecycle verification
static std::atomic<uint64_t> g_next_tex_id{100};
static std::atomic<int> g_live_tex_count{0};
static std::atomic<int> g_total_created{0};
static std::atomic<int> g_total_destroyed{0};

namespace launcher {
uint64_t backend_ui_texture_create_rgba(const void *rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return 0;
    g_total_created.fetch_add(1);
    g_live_tex_count.fetch_add(1);
    return g_next_tex_id.fetch_add(1);
}
void backend_ui_texture_destroy(uint64_t tex_id) {
    if (tex_id == 0) return;
    g_total_destroyed.fetch_add(1);
    g_live_tex_count.fetch_sub(1);
}
TextureStore::~TextureStore() { clear(); }
bool TextureStore::lookup(const std::string &key, uint64_t &out_tex_id) const {
    auto it = entries_.find(key);
    if (it == entries_.end()) return false;
    out_tex_id = it->second;
    return true;
}
uint64_t TextureStore::upload_rgba(const std::string &key, const void *rgba, int width, int height) {
    auto it = entries_.find(key);
    if (it != entries_.end()) {
        if (it->second != 0) backend_ui_texture_destroy(it->second);
        entries_.erase(it);
    }
    uint64_t id = backend_ui_texture_create_rgba(rgba, width, height);
    entries_[key] = id;
    return id;
}
void TextureStore::mark_missing(const std::string &key) {
    auto it = entries_.find(key);
    if (it != entries_.end() && it->second != 0) backend_ui_texture_destroy(it->second);
    entries_[key] = 0;
}
void TextureStore::destroy(const std::string &key) {
    auto it = entries_.find(key);
    if (it == entries_.end()) return;
    if (it->second != 0) backend_ui_texture_destroy(it->second);
    entries_.erase(it);
}
void TextureStore::clear() {
    for (auto &kv : entries_) {
        if (kv.second != 0) backend_ui_texture_destroy(kv.second);
    }
    entries_.clear();
}
size_t TextureStore::live_gpu_count() const {
    size_t n = 0;
    for (const auto &kv : entries_) if (kv.second != 0) n++;
    return n;
}
}  // namespace launcher

using namespace launcher;

static void write_file(const fs::path &p, const std::string &data) {
    fs::create_directories(p.parent_path());
    std::ofstream f(p, std::ios::binary);
    assert(f.good());
    f.write(data.data(), (std::streamsize)data.size());
}

static uint32_t fnv1a_32_test(const std::string &s) {
    uint32_t h = 0x811c9dc5u;
    for (unsigned char c : s) { h ^= c; h *= 0x01000193u; }
    return h;
}

static void test_domain_game_slot() {
    assert(slot_index(GameSlot::Violet) == 0);
    assert(slot_index(GameSlot::Scarlet) == 1);
    assert(slot_from_name("scarlet") == GameSlot::Scarlet);
    assert(slot_from_name("violet") == GameSlot::Violet);
    assert(slot_from_name(nullptr) == GameSlot::Violet);
    assert(std::string(slot_key(GameSlot::Violet)) == "violet");
    assert(std::string(slot_key(GameSlot::Scarlet)) == "scarlet");
    assert(slot_default_save_root(GameSlot::Violet) == "save");
    assert(slot_default_save_root(GameSlot::Scarlet) == "save/scarlet");
}

static void test_domain_cheats() {
    auto cat = default_cheat_catalog();
    assert(cat.size() == 17);
    auto batch_all = cheat_batch_indices(cat, CHEAT_CAT_ALL, "");
    // 17 total - 1 shiny_charm toggle - 5 runtime cheats = 11 quantity cheats
    assert(batch_all.size() == 11);
    for (int idx : batch_all) {
        assert(!cat[(size_t)idx].toggle && !cat[(size_t)idx].runtime);
    }
    auto batch_shiny = cheat_batch_indices(cat, CHEAT_CAT_SHINY, "");
    assert(batch_shiny.empty());

    assert(cheat_parse_clamp_qty("42", 99, 999) == 42);
    assert(cheat_parse_clamp_qty("99999", 10, 999) == 999);
    assert(cheat_parse_clamp_qty("0", 10, 999) == 10);
    assert(cheat_parse_clamp_qty("-3", 10, 999) == 10);
    assert(cheat_parse_clamp_qty("abc", 10, 999) == 10);

    CheatToggleState st{};
    assert(cheat_parse_state("state: owned=1 pokedex_known=1 pokedex_complete=0 can_remove=1 caught=10/400", st));
    st.valid = true;
    assert(cheat_shiny_charm_enabled(true, true, st));
    assert(!cheat_shiny_charm_enabled(false, true, st));

    st = {};
    assert(cheat_parse_state("state: owned=1 pokedex_known=1 pokedex_complete=1 can_remove=0", st));
    st.valid = true;
    assert(!cheat_shiny_charm_enabled(true, true, st));
    // Unsupported can_remove must be rejected
    assert(!cheat_parse_state("state: owned=1 pokedex_known=1 pokedex_complete=1 can_remove=1", st));
}

static void test_domain_party_reader(const fs::path &tmp) {
    assert(party_national(917) == 982);
    assert(party_national(25) == 25);
    assert(party_model(25) == 25);
    assert(party_model(650) == 720);

    fs::path sm = tmp / "species_map.txt";
    write_file(sm, "917 0 1050 0 0\n25 0 25 0 0\n25 1 25 11 51\n");
    std::vector<PartySpeciesEntry> entries;
    assert(party_load_species_map(sm.string(), entries));
    assert(entries.size() == 3);
    int model = 0, mform = 0, region = 0;
    assert(party_resolve_icon_model(entries, 982, 0, &model, &mform, &region));
    assert(model == 1050 && mform == 0 && region == 0);

    auto cands = party_icon_candidates(entries, 25, 1, true);
    assert(!cands.empty());
    assert(cands[0] == "pm0025_11_51_00_1.png");

    // Truncated/invalid buffer returns empty cleanly without crash
    std::vector<uint8_t> junk = {1, 2, 3, 4};
    assert(party_parse_buffer(junk).empty());
}

static void test_domain_mods() {
    auto dec = mods_decode_list("a|b||c");
    assert(dec.size() == 3 && dec[0] == "a" && dec[1] == "b" && dec[2] == "c");
    assert(mods_encode_list(dec) == "a|b|c");

    std::vector<ModEntry> mods = {{"Beta", 5}, {"Alpha", 2}, {"Traducao_PTBR", 10}};
    mods_apply_preferences(mods, "Traducao_PTBR|Alpha", "Beta", "", "Alpha");
    assert(mods[0].name == "Traducao_PTBR" && mods[1].name == "Alpha" && mods[2].name == "Beta");
    assert(mods[0].enabled_for(GameSlot::Violet) && mods[0].enabled_for(GameSlot::Scarlet));
    assert(mods[1].enabled_for(GameSlot::Violet) && !mods[1].enabled_for(GameSlot::Scarlet));
    assert(!mods[2].enabled_for(GameSlot::Violet) && !mods[2].enabled_for(GameSlot::Scarlet));
    assert(mods_count_enabled(mods, GameSlot::Violet) == 2);
    assert(mods_count_enabled(mods, GameSlot::Scarlet) == 1);
    assert(mods_has_ptbr_translation(mods));

    assert(mods_move(mods, 1, -1));
    assert(mods[0].name == "Alpha");
    assert(mods_move_to_front(mods, "Beta"));
    assert(mods[0].name == "Beta");

    // UTF-8 safe 2-codepoint badge initials (fixes multi-byte slicing bug!)
    assert(mod_badge_initials("abc") == "AB");
    assert(mod_badge_initials("\xc3\xa9""clair") == "\xc3\xa9""C");
    assert(mod_badge_initials("\xe4\xb8\xad\xe6\x96\x87\xe6\xa8\xa1\xe7\xbb\x84") == "\xe4\xb8\xad\xe6\x96\x87");
    assert(mod_badge_initials("") == "?");
    assert(mod_badge_initials(std::string("\xe4\xb8")) == "?");  // truncated UTF-8
}

static void test_domain_saves() {
    std::vector<BackupEntry> b = {
        {"backup-20260101-100000", "save/backup-20260101-100000", 100, 10},
        {"backup-20260102-100000", "save/backup-20260102-100000", 200, 10},
        {"backup-20260102-100001", "save/backup-20260102-100001", 200, 10},
    };
    saves_sort_backups(b);
    assert(b[0].name == "backup-20260102-100001");
    assert(b[1].name == "backup-20260102-100000");
    assert(b[2].name == "backup-20260101-100000");

    int calls = 0;
    std::string next = saves_next_backup_path("save/scarlet/", 1700000000, [&](const std::string &) {
        return (calls++) < 2;
    });
    assert(next.rfind("save/scarlet/backup-", 0) == 0);
    assert(next.size() > 3 && next.substr(next.size() - 2) == "-3");

    assert(format_bytes(512, false) == "512 B");
    assert(format_bytes(1536, false) == "1.5 KB");
    assert(format_bytes(1536, true) == "1,5 KB");
}

static void test_domain_nuzlocke_and_diagnostics(const fs::path &tmp) {
    std::string body =
        "nuzlocke 2\n"
        "started\n"
        "1234ABCD Lv.18 Fuecoco\n"
        "area Poco Path\n"
        "family 909 Fuecoco\n"
        "event 2026-12-23 death Fuecoco fainted\n";
    char chk[64];
    std::snprintf(chk, sizeof chk, "check %08x\n", (unsigned)fnv1a_32_test(body));
    auto sum = nuzlocke_parse_text(body + chk);
    assert(sum.state == NuzlockeState::Active);
    assert(sum.format_version == 2);
    assert(sum.checksum_present && sum.checksum_valid);
    assert(sum.dead.size() == 1 && sum.dead[0].level == 18 && sum.dead[0].name == "Fuecoco");
    assert(sum.areas.size() == 1 && sum.areas[0] == "Poco Path");
    assert(sum.families.size() == 1);
    assert(sum.recent_events.size() == 1 && sum.recent_events[0].kind == "death");

    auto tampered = nuzlocke_parse_text(body + "check 00000000\n");
    assert(tampered.checksum_present && !tampered.checksum_valid);

    auto over = nuzlocke_parse_text("nuzlocke 2\nstarted\nover\n");
    assert(over.state == NuzlockeState::GameOver);

    // the one thing written: rules turned off, with the check line the game reads
    const std::string rec = (tmp / "nuzlocke.txt").string();
    const auto put = [&](const std::string &text) { std::ofstream(rec, std::ios::binary) << text; };
    put(body + chk);
    assert(nuzlocke_set_rule(rec, 4, false) && nuzlocke_set_rule(rec, 3, false) && nuzlocke_set_rule(rec, 3, false));
    auto off = nuzlocke_read_file(rec);
    assert(off.checksum_valid && off.rules_off == (1u << 3 | 1u << 4) && off.dead.size() == 1 && off.areas.size() == 1);
    assert(nuzlocke_set_rule(rec, 3, true) && nuzlocke_set_rule(rec, 4, true));
    std::ostringstream whole;
    whole << std::ifstream(rec, std::ios::binary).rdbuf();
    assert(whole.str() == body + chk);  // as it was
    put(body + "check 00000000\n");  // damaged: left for the game
    assert(!nuzlocke_set_rule(rec, 4, false) && nuzlocke_read_file(rec).rules_off == 0);
    assert(!nuzlocke_set_rule((tmp / "none.txt").string(), 4, false) && !nuzlocke_set_rule(rec, 99, false));

    DiagnosticsSummary d;
    d.app_version = "v0.25.0";
    d.os_name = "Linux";
    d.cpu_info = "x86_64";
    d.gpu_name = "TestGPU";
    d.graphics_backend = "Vulkan 1.3";
    d.active_game = "Pokemon Violet 4.0.0";
    d.gamelib_id = "2b2d471f795e5475";
    d.data_root = "/home/secret/pokev";
    std::string redacted = diagnostics_format_report(d, true);
    assert(redacted.find("/home/secret") == std::string::npos);
    assert(redacted.find("2b2d471f795e5475") != std::string::npos);

    fs::path logf = tmp / "play.log";
    std::string log_data;
    for (int i = 0; i < 50; i++) log_data += "line-" + std::to_string(i) + "\n";
    write_file(logf, log_data);
    auto tail = diagnostics_read_log_tail(logf.string(), 5, 4096);
    assert(tail.size() == 5 && tail.front() == "line-45" && tail.back() == "line-49");
}

static void test_infra_font_store(const fs::path &tmp) {
    // Windows backslash path parsing fix!
    assert(font_basename_lower("C:\\Users\\Joao\\Fonts\\Nintendo_UDSG-R_Std_003.BFTTF") ==
           "nintendo_udsg-r_std_003.bfttf");
    assert(font_basename_lower("/home/user/fonts/Nintendo_Ext_003.ttf") ==
           "nintendo_ext_003.ttf");
    assert(font_is_recognized_name("nintendo_udsg-r_std_003.bfttf"));
    assert(font_is_recognized_name("nintendo_ext_003.ttf"));
    assert(!font_is_recognized_name("arial.ttf"));

    fs::path src_dir = tmp / fs::u8path("src_fonts_\xc3\xa9");
    fs::path dst_dir = tmp / "dst_fonts";
    write_file(src_dir / "Nintendo_UDSG-R_Std_003.bfttf", "STD_DATA");
    write_file(src_dir / "Nintendo_Ext_003.ttf", "EXT_DATA");
    write_file(src_dir / "random.ttf", "SKIP_ME");

    auto res = font_store_import({
        (src_dir / "Nintendo_UDSG-R_Std_003.bfttf").u8string(),
        (src_dir / "Nintendo_Ext_003.ttf").u8string(),
        (src_dir / "random.ttf").u8string(),
    }, dst_dir.u8string());
    assert(res.imported == 2 && res.skipped == 1 && res.failed == 0);
    auto st = font_store_status(dst_dir.u8string());
    assert(st.has_standard && st.has_extended);

    int removed = font_store_remove_all(dst_dir.u8string());
    assert(removed == 2);
    st = font_store_status(dst_dir.u8string());
    assert(!st.has_standard && !st.has_extended);
}

static void test_infra_file_size_cache(const fs::path &tmp) {
    fs::path dir = tmp / "size_tree";
    write_file(dir / "a.bin", std::string(1000, 'a'));
    write_file(dir / "sub" / fs::u8path("b_\xc3\xa9.bin"), std::string(2345, 'b'));
    auto wait_size = [](FileSizeCache &c) {
        FileSizeCache::Value r{};
        for (int i = 0; i < 200; i++) {
            r = c.get();
            if (r.state == FileSizeCache::State::Ready || r.state == FileSizeCache::State::Unavailable) break;
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return r;
    };

    // 1. Regular directory (with descendant symlink loop skipped)
    std::error_code ec;
    fs::create_directory_symlink(dir, dir / "loop", ec);
    const bool can_create_symlinks = !ec;
#ifdef _WIN32
    if (!can_create_symlinks) {
        std::printf("[SKIP] Windows symlink privilege unavailable (%d): falling back to junction + regular file/dir checks\n",
                    ec.value());
    }
#else
    assert(can_create_symlinks);
#endif

    FileSizeCache cache;
    cache.reset(dir.u8string());
    FileSizeCache::Value v = wait_size(cache);
    assert(v.state == FileSizeCache::State::Ready);
    assert(v.bytes == 3345);

    // 2. Regular file
    {
        fs::path reg_file = tmp / "regular_single.bin";
        write_file(reg_file, std::string(1234, 'r'));
        FileSizeCache fc;
        fc.reset(reg_file.u8string());
        FileSizeCache::Value fv = wait_size(fc);
        assert(fv.state == FileSizeCache::State::Ready && fv.bytes == 1234);

        // 3. Valid top-level file symlink (MUST return target size 1234, never 0!)
        fs::path file_link = tmp / "file_symlink.bin";
        std::error_code fec;
        fs::create_symlink(reg_file, file_link, fec);
        if (!fec) {
            FileSizeCache flc;
            flc.reset(file_link.u8string());
            FileSizeCache::Value flv = wait_size(flc);
            assert(flv.state == FileSizeCache::State::Ready && flv.bytes == 1234);
        } else {
            std::printf("[SKIP] top-level file symlink creation unavailable (%d)\n", fec.value());
#ifndef _WIN32
            assert(false);
#endif
        }

        // 4. Broken top-level file symlink (MUST return Unavailable, never Ready 0 B!)
        fs::path broken_file_link = tmp / "broken_file_symlink.bin";
        std::error_code bfec;
        fs::create_symlink(tmp / "missing_file_target.bin", broken_file_link, bfec);
        if (!bfec) {
            FileSizeCache bflc;
            bflc.reset(broken_file_link.u8string());
            FileSizeCache::Value bflv = wait_size(bflc);
            assert(bflv.state == FileSizeCache::State::Unavailable);
        } else {
            std::printf("[SKIP] broken file symlink creation unavailable (%d)\n", bfec.value());
#ifndef _WIN32
            assert(false);
#endif
        }
    }

    // 5. Top-level symlinked directory (e.g. Violet's extracted -> external folder) MUST resolve size
    // while still skipping internal symlink loops inside the target directory.
    fs::path link_dir = tmp / "extracted_symlink";
    fs::create_directory_symlink(dir, link_dir, ec);
    if (!ec) {
        FileSizeCache sym_cache;
        sym_cache.reset(link_dir.u8string());
        FileSizeCache::Value sv = wait_size(sym_cache);
        assert(sv.state == FileSizeCache::State::Ready);
        assert(sv.bytes == 3345);
    } else {
        std::printf("[SKIP] top-level directory symlink creation unavailable (%d)\n", ec.value());
#ifndef _WIN32
        assert(false);
#endif
    }

    // 6. Broken top-level directory symlink must fail cleanly as Unavailable
    fs::path broken_link = tmp / "broken_symlink";
    fs::create_directory_symlink(tmp / "does_not_exist_target", broken_link, ec);
    if (!ec) {
        FileSizeCache broken_cache;
        broken_cache.reset(broken_link.u8string());
        FileSizeCache::Value bv = wait_size(broken_cache);
        assert(bv.state == FileSizeCache::State::Unavailable);
    } else {
        std::printf("[SKIP] broken directory symlink creation unavailable (%d)\n", ec.value());
#ifndef _WIN32
        assert(false);
#endif
    }

#ifdef _WIN32
    // 7. Windows NTFS directory junction (works without admin/Developer Mode privileges!)
    // Tests both top-level junction traversal and descendant junction loop skipping.
    {
        fs::path junc_dir = tmp / "extracted_junction";
        fs::path loop_junc = dir / "junc_loop";
        std::string cmd1 = "cmd /c mklink /J \"" + junc_dir.string() + "\" \"" + dir.string() + "\" >nul 2>&1";
        std::string cmd2 = "cmd /c mklink /J \"" + loop_junc.string() + "\" \"" + dir.string() + "\" >nul 2>&1";
        assert(std::system(cmd1.c_str()) == 0);
        assert(std::system(cmd2.c_str()) == 0);
        FileSizeCache jc;
        jc.reset(junc_dir.u8string());
        FileSizeCache::Value jv = wait_size(jc);
        assert(jv.state == FileSizeCache::State::Ready && jv.bytes == 3345);
        // Broken junction (target removed) must return Unavailable
        fs::path dead_target = tmp / "dead_junc_target";
        fs::create_directories(dead_target);
        fs::path dead_junc = tmp / "dead_junction";
        std::string cmd3 = "cmd /c mklink /J \"" + dead_junc.string() + "\" \"" + dead_target.string() + "\" >nul 2>&1";
        assert(std::system(cmd3.c_str()) == 0);
        fs::remove_all(dead_target);
        FileSizeCache djc;
        djc.reset(dead_junc.u8string());
        FileSizeCache::Value djv = wait_size(djc);
        assert(djv.state == FileSizeCache::State::Unavailable);
        std::error_code rme;
        fs::remove(loop_junc, rme);
        fs::remove(junc_dir, rme);
        fs::remove(dead_junc, rme);
    }
#endif

    // Suspension clears & withholds results until resumed
    cache.set_suspended(true);
    assert(cache.get().state == FileSizeCache::State::Pending);
    cache.set_suspended(false);
    for (int i = 0; i < 200; i++) {
        v = cache.get();
        if (v.state == FileSizeCache::State::Ready) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(v.state == FileSizeCache::State::Ready && v.bytes == 3345);

    // Stale generation rejection with controlled blocking scanner
    std::mutex m;
    std::condition_variable cv;
    bool scan_entered = false;
    bool allow_finish = false;
    FileSizeCache controlled([&](const std::string &root, const std::function<bool()> &cancelled, uint64_t &out) {
        if (root == "slow") {
            {
                std::lock_guard<std::mutex> lk(m);
                scan_entered = true;
            }
            cv.notify_all();
            std::unique_lock<std::mutex> lk(m);
            cv.wait(lk, [&] { return allow_finish || cancelled(); });
            if (cancelled()) return false;
            out = 999;
            return true;
        }
        out = 42;
        return true;
    });
    controlled.reset("slow");
    assert(controlled.get().state == FileSizeCache::State::Pending);
    {
        std::unique_lock<std::mutex> lk(m);
        cv.wait(lk, [&] { return scan_entered; });
    }
    controlled.reset("fast");
    {
        std::lock_guard<std::mutex> lk(m);
        allow_finish = true;
    }
    cv.notify_all();
    for (int i = 0; i < 200; i++) {
        v = controlled.get();
        if (v.state == FileSizeCache::State::Ready) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    assert(v.state == FileSizeCache::State::Ready && v.bytes == 42);
    cache.stop();
    controlled.stop();
}

static void test_infra_job_runner() {
    JobRunner runner;
    std::mutex m;
    std::condition_variable cv;
    bool started = false;
    bool release = false;

    assert(runner.start("k1", [&](const JobContext &ctx) -> JobResult {
        ctx.report_progress(0.5f, "half");
        {
            std::lock_guard<std::mutex> lk(m);
            started = true;
        }
        cv.notify_all();
        std::unique_lock<std::mutex> lk(m);
        cv.wait(lk, [&] { return release || ctx.is_cancelled(); });
        if (ctx.is_cancelled()) return {false, true, "cancelled"};
        return {true, false, "done"};
    }));

    // Single-flight: second start on same key is rejected while running
    assert(!runner.start("k1", [](const JobContext &) { return JobResult{true, false, ""}; }));

    {
        std::unique_lock<std::mutex> lk(m);
        cv.wait(lk, [&] { return started; });
    }
    auto s = runner.snapshot("k1");
    assert(s.status == JobStatus::Running && s.step == "half");
    runner.cancel("k1");
    {
        std::lock_guard<std::mutex> lk(m);
        release = true;
    }
    cv.notify_all();
    runner.wait("k1");
    assert(runner.snapshot("k1").status == JobStatus::Cancelled);

    // Reuse key after completion & verify exception containment
    assert(runner.start("k1", [](const JobContext &) -> JobResult {
        throw std::runtime_error("boom");
    }));
    runner.wait("k1");
    s = runner.snapshot("k1");
    assert(s.status == JobStatus::Failed && s.message == "boom");

    runner.shutdown();
}

static void test_infra_texture_store() {
    g_live_tex_count = 0;
    g_total_created = 0;
    g_total_destroyed = 0;
    const uint32_t px[4] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
    {
        TextureStore store;
        uint64_t t1 = store.upload_rgba("mon_1", px, 2, 2);
        assert(t1 != 0 && store.live_gpu_count() == 1 && g_live_tex_count == 1);
        // Replacing key destroys prior GPU texture
        uint64_t t2 = store.upload_rgba("mon_1", px, 2, 2);
        assert(t2 != t1 && store.live_gpu_count() == 1 && g_live_tex_count == 1 && g_total_destroyed == 1);
        store.mark_missing("mon_missing");
        uint64_t out = 123;
        assert(store.lookup("mon_missing", out) && out == 0);
        store.upload_rgba("mon_2", px, 2, 2);
        assert(store.live_gpu_count() == 2 && g_live_tex_count == 2);
        store.destroy("mon_1");
        assert(store.live_gpu_count() == 1 && g_live_tex_count == 1);
    }
    // Destructor must destroy remaining GPU textures (zero leak!)
    assert(g_live_tex_count == 0 && g_total_created == g_total_destroyed);
}

static void test_app_notifications() {
    NotificationCenter nc;
    auto id1 = nc.push(ToastKind::Info, "1", "", 2.0);
    nc.push(ToastKind::Success, "2", "", 2.0);
    nc.push(ToastKind::Warning, "3", "", 2.0);
    nc.push(ToastKind::Error, "4", "", 2.0);
    auto snap = nc.snapshot();
    assert(snap.size() == NotificationCenter::kMaxVisible);
    assert(snap[0].title == "2" && snap[2].title == "4");

    // Paused tick does not expire
    nc.tick(5.0, true);
    assert(nc.snapshot().size() == 3);
    // Unpaused tick expires
    nc.tick(3.0, false);
    assert(nc.snapshot().empty());

    auto id = nc.push(ToastKind::Info, "keep", "", 10.0);
    nc.dismiss(id);
    assert(nc.snapshot().empty());
    (void)id1;
}

static void test_app_build_workflow() {
    JobRunner jobs;
    std::atomic<int> import_calls{0};
    std::atomic<int> compile_calls{0};
    std::atomic<int> remove_calls{0};

    std::mutex cancel_mu;
    std::condition_variable cancel_cv;
    bool hold_compile = false;
    bool compile_entered = false;
    bool cancel_issued = false;

    BuildBackendHooks hooks;
    hooks.import_files = [&](const std::string &, const std::string &, const JobContext &, SetupFailure &, std::string &) {
        import_calls.fetch_add(1);
        return true;
    };
    hooks.compile_code = [&](const std::string &, const JobContext &ctx, SetupFailure &, std::string &) {
        compile_calls.fetch_add(1);
        std::unique_lock<std::mutex> lk(cancel_mu);
        if (!hold_compile) return true;
        compile_entered = true;
        cancel_cv.notify_all();
        cancel_cv.wait(lk, [&] { return cancel_issued || ctx.is_cancelled(); });
        return !ctx.is_cancelled();
    };
    hooks.remove_gamelib = [&](const std::string &, std::string &) {
        remove_calls.fetch_add(1);
        return true;
    };

    BuildWorkflow wf(jobs, hooks);

    // 1. Recompile MUST remove old gamelib, skip import_files, and compile directly!
    //    (held in its compile step while is_busy() is looked at: an instant job may be over by then)
    hold_compile = true;
    assert(wf.start_recompile(GameSlot::Scarlet, "games/scarlet"));
    {
        std::unique_lock<std::mutex> lk(cancel_mu);
        cancel_cv.wait(lk, [&] { return compile_entered; });
        assert(wf.is_busy());
        cancel_issued = true;
    }
    cancel_cv.notify_all();
    jobs.wait(BuildWorkflow::kJobKey);
    auto snap = wf.snapshot();
    assert(!snap.busy && !snap.failed && !snap.cancelled);
    assert(remove_calls == 1 && import_calls == 0 && compile_calls == 1);

    // 2. Deterministic cooperative cancellation during compile (synchronized via CV, no sleep race)
    {
        std::lock_guard<std::mutex> lk(cancel_mu);
        hold_compile = true;
        compile_entered = false;
        cancel_issued = false;
    }
    assert(wf.start_compile_only(GameSlot::Violet, "extracted"));
    {
        std::unique_lock<std::mutex> lk(cancel_mu);
        cancel_cv.wait(lk, [&] { return compile_entered; });
        wf.request_cancel();
        cancel_issued = true;
    }
    cancel_cv.notify_all();
    jobs.wait(BuildWorkflow::kJobKey);
    snap = wf.snapshot();
    assert(!snap.busy && snap.cancelled && !snap.failed);

    jobs.shutdown();
}

class MockZaImportClient final : public IZaImportClient {
public:
    bool is_available = true;
    int query_exit = 0;
    std::string query_line = "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=10/400";
    int mutate_exit = 0;
    std::string mutate_line = "ok: applied";
    std::string last_slot;
    std::string last_main;
    std::vector<std::pair<std::string, int>> last_items;
    std::string last_remove;
    int mutate_calls = 0;

    bool available() const override { return is_available; }
    ZaImportCallResult query_cheat(const std::string &m, const std::string &slot,
                                   const std::string &, const std::string &) override {
        last_main = m;
        last_slot = slot;
        return {query_exit, query_line, ""};
    }
    ZaImportCallResult mutate_cheats(const std::string &m, const std::string &slot,
                                     const std::vector<std::pair<std::string, int>> &items,
                                     const std::string &rem, const std::string &) override {
        mutate_calls++;
        last_main = m;
        last_slot = slot;
        last_items = items;
        last_remove = rem;
        return {mutate_exit, mutate_line, ""};
    }
    ZaImportCallResult run_pokemon(const std::vector<std::string> &, const std::string &) override {
        return {0, "", "{}"};
    }
};

static void test_app_cheat_workflow() {
    JobRunner jobs;
    MockZaImportClient mock;
    NotificationCenter toasts;

    std::atomic<bool> build_busy{true};
    std::atomic<bool> lock_busy{false};
    std::atomic<bool> backup_ok{true};
    std::atomic<int> backup_calls{0};
    std::atomic<int> mutated_calls{0};

    CheatWorkflowDeps deps;
    deps.is_game_in_play = [] { return false; };
    deps.is_build_busy = [&] { return build_busy.load(); };
    deps.resolve_save_root = [](GameSlot s) { return slot_default_save_root(s); };
    deps.file_exists = [](const std::string &) { return true; };
    deps.save_fingerprint = [](const std::string &slot, const std::string &) { return slot + "|100|1"; };
    deps.with_save_edit_lock = [&](const std::string &, bool &out_busy, const std::function<void()> &body) {
        if (lock_busy.load()) { out_busy = true; return false; }
        out_busy = false;
        body();
        return true;
    };
    deps.create_backup = [&](GameSlot, std::string &out) {
        backup_calls.fetch_add(1);
        if (!backup_ok.load()) return false;
        out = "backup-test";
        return true;
    };
    deps.on_save_mutated = [&](GameSlot) { mutated_calls.fetch_add(1); };

    CheatWorkflow wf(jobs, mock, toasts, deps);

    // 1. Blocked while build_busy == true (no mutation, error toast)
    assert(!wf.apply_cheats(GameSlot::Violet, {{"master_ball", 99}}));
    assert(mock.mutate_calls == 0);
    assert(!toasts.snapshot().empty() && toasts.snapshot().back().kind == ToastKind::Error);

    // 2. Post-setup regression: once build_busy becomes false, Cheats MUST unlock immediately!
    build_busy = false;
    toasts.clear();
    assert(wf.refresh_shiny_charm(GameSlot::Scarlet, true));
    jobs.wait(CheatWorkflow::kQueryJobKey);
    assert(wf.snapshot().shiny_charm.valid && !wf.snapshot().shiny_charm.owned);
    assert(mock.last_slot == "scarlet" && mock.last_main == "save/scarlet/save_0/main");

    // 3. Runtime-only cheats must NEVER reach zaimport
    assert(!wf.apply_cheats(GameSlot::Scarlet, {{"higher_shiny_rate", 1}, {"tera_raid_shiny", 1}, {"trade_evolution", 1}}));
    assert(mock.mutate_calls == 0);

    // 4. Backup failure blocks mutation (zaimport never invoked)
    backup_ok = false;
    assert(wf.apply_cheats(GameSlot::Scarlet, {{"rare_candy", 50}}));
    jobs.wait(CheatWorkflow::kApplyJobKey);
    assert(wf.snapshot().last_failed[1] && mock.mutate_calls == 0 && mutated_calls == 0);

    // 5. SaveEditGuard busy blocks backup & mutation
    backup_ok = true;
    lock_busy = true;
    int prev_backups = backup_calls.load();
    assert(wf.apply_cheats(GameSlot::Scarlet, {{"rare_candy", 50}}));
    jobs.wait(CheatWorkflow::kApplyJobKey);
    assert(wf.snapshot().last_failed[1] && backup_calls == prev_backups && mock.mutate_calls == 0);

    // 6. zaimport failure (exit 1) emits Error toast, never Success toast
    lock_busy = false;
    mock.mutate_exit = 1;
    mock.mutate_line = "error: corrupt checksum";
    toasts.clear();
    assert(wf.apply_cheats(GameSlot::Violet, {{"master_ball", 99}}));
    jobs.wait(CheatWorkflow::kApplyJobKey);
    assert(wf.snapshot().last_failed[0] && mutated_calls == 0);
    assert(!toasts.snapshot().empty() && toasts.snapshot().back().kind == ToastKind::Error);

    // 7. Verified success (exit 0) on Scarlet targets isolated save/scarlet/save_0/main,
    // clamps quantities against catalog, and keeps Violet applied_ids completely isolated.
    mock.mutate_exit = 0;
    mock.mutate_line = "ok: applied";
    toasts.clear();
    assert(wf.apply_cheats(GameSlot::Scarlet, {{"master_ball", 9999}, {"higher_shiny_rate", 1}}));
    jobs.wait(CheatWorkflow::kApplyJobKey);
    assert(!wf.snapshot().last_failed[1] && mutated_calls == 1);
    assert(wf.snapshot().applied_ids[1].size() == 1 && wf.snapshot().applied_ids[0].empty());
    assert(mock.last_slot == "scarlet" && mock.last_main == "save/scarlet/save_0/main");
    assert(mock.last_items.size() == 1 && mock.last_items[0].first == "master_ball" && mock.last_items[0].second == 999);
    assert(!toasts.snapshot().empty() && toasts.snapshot().back().kind == ToastKind::Success);

    // 8. Per-slot Shiny Charm isolation: Violet owned=1 vs Scarlet owned=0 stay independent on switch
    mock.query_line = "state: owned=1 pokedex_known=1 pokedex_complete=1 can_remove=0 caught=400/400";
    assert(wf.refresh_shiny_charm(GameSlot::Violet, true));
    jobs.wait(CheatWorkflow::kQueryJobKey);
    mock.query_line = "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=12/400";
    assert(wf.refresh_shiny_charm(GameSlot::Scarlet, true));
    jobs.wait(CheatWorkflow::kQueryJobKey);
    {
        auto snap = wf.snapshot();
        assert(snap.shiny_charm_for(GameSlot::Violet).valid && snap.shiny_charm_for(GameSlot::Violet).owned);
        assert(snap.shiny_charm_for(GameSlot::Scarlet).valid && !snap.shiny_charm_for(GameSlot::Scarlet).owned);
    }
    // Switching back to Violet uses cached per-slot state without clobbering Scarlet
    assert(!wf.refresh_shiny_charm(GameSlot::Violet, false));
    assert(wf.snapshot().shiny_charm_for(GameSlot::Violet).owned);
    assert(!wf.snapshot().shiny_charm_for(GameSlot::Scarlet).owned);

    // 9. Slot-specific invalidation: applying cheats to Violet clears ONLY Violet's key, keeping Scarlet cached!
    assert(wf.apply_cheats(GameSlot::Violet, {{"rare_candy", 10}}));
    jobs.wait(CheatWorkflow::kApplyJobKey);
    assert(wf.snapshot().shiny_charm_for(GameSlot::Violet).key.empty());
    assert(!wf.snapshot().shiny_charm_for(GameSlot::Scarlet).key.empty());
    assert(!wf.refresh_shiny_charm(GameSlot::Scarlet, false));  // Scarlet still cached

    // 10. invalidate_shiny_cache() clears BOTH slots
    wf.invalidate_shiny_cache();
    assert(wf.snapshot().shiny_charm_for(GameSlot::Violet).key.empty());
    assert(wf.snapshot().shiny_charm_for(GameSlot::Scarlet).key.empty());

    // 11. M3 Concurrency & Race Guard:
    //  a) Query starts -> blocked at barrier; query_running_for(Violet) is true, query_running_for(Scarlet) is false.
    //  b) Apply starts while query is in flight -> bumps mutation_gen_; refresh_shiny_charm() MUST NOT launch a second query while apply runs.
    //  c) Stale query unblocks and completes after apply invalidation -> stale result MUST be discarded (not committed).
    //  d) Apply finishes -> fresh query runs cleanly.
    //  e) Slot switches + forced refresh while another query is in flight -> NOT permanently lost; runs on next poll.
    {
        class BarrierZaClient final : public IZaImportClient {
        public:
            std::mutex m;
            std::condition_variable cv;
            bool block_query = false;
            bool query_entered = false;
            bool release_query = false;
            bool block_apply = false;
            bool apply_entered = false;
            bool release_apply = false;
            std::atomic<int> query_calls{0};
            std::string query_line = "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=1/400";

            bool available() const override { return true; }
            ZaImportCallResult query_cheat(const std::string &, const std::string &,
                                           const std::string &, const std::string &) override {
                query_calls++;
                std::string line;
                {
                    std::unique_lock<std::mutex> lk(m);
                    if (block_query) {
                        query_entered = true;
                        cv.notify_all();
                        cv.wait(lk, [&] { return release_query; });
                    }
                    line = query_line;
                }
                return {0, line, ""};
            }
            ZaImportCallResult mutate_cheats(const std::string &, const std::string &,
                                             const std::vector<std::pair<std::string, int>> &,
                                             const std::string &, const std::string &) override {
                std::unique_lock<std::mutex> lk(m);
                if (block_apply) {
                    apply_entered = true;
                    cv.notify_all();
                    cv.wait(lk, [&] { return release_apply; });
                }
                return {0, "ok: applied", ""};
            }
            ZaImportCallResult run_pokemon(const std::vector<std::string> &, const std::string &) override {
                return {0, "", "{}"};
            }
        };

        BarrierZaClient bm;
        bm.block_query = true;
        bm.block_apply = true;
        std::atomic<int> fp_ver{1};
        CheatWorkflowDeps bdeps = deps;
        bdeps.save_fingerprint = [&](const std::string &s, const std::string &p) {
            return s + "|" + p + "|v" + std::to_string(fp_ver.load());
        };
        CheatWorkflow bwf(jobs, bm, toasts, bdeps);

        // Start Violet query and wait until inside query_cheat()
        assert(bwf.refresh_shiny_charm(GameSlot::Violet, true));
        {
            std::unique_lock<std::mutex> lk(bm.m);
            bm.cv.wait(lk, [&] { return bm.query_entered; });
        }
        assert(bwf.snapshot().query_running_for(GameSlot::Violet));
        assert(!bwf.snapshot().query_running_for(GameSlot::Scarlet));

        // Start apply on Violet while query is still in flight
        assert(bwf.apply_cheats(GameSlot::Violet, {{"shiny_charm", 1}}));
        {
            std::unique_lock<std::mutex> lk(bm.m);
            bm.cv.wait(lk, [&] { return bm.apply_entered; });
        }

        // Release stale query while apply is still running: stale owned=0 result MUST be discarded!
        {
            std::lock_guard<std::mutex> lk(bm.m);
            bm.release_query = true;
        }
        bm.cv.notify_all();
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(!bwf.snapshot().query_running);
        assert(!bwf.snapshot().shiny_charm_for(GameSlot::Violet).valid);

        // While apply_running == true, polling refresh_shiny_charm() MUST NOT launch a query (even if fingerprint changed!)
        fp_ver = 2;
        const int calls_before = bm.query_calls.load();
        assert(!bwf.refresh_shiny_charm(GameSlot::Violet, false));
        assert(!bwf.refresh_shiny_charm(GameSlot::Violet, true));
        assert(bm.query_calls.load() == calls_before);

        // Finish apply -> fresh query now runs and commits owned=1
        {
            std::lock_guard<std::mutex> lk(bm.m);
            bm.block_query = false;
            bm.query_line = "state: owned=1 pokedex_known=1 pokedex_complete=0 can_remove=1 caught=10/400";
            bm.release_apply = true;
        }
        bm.cv.notify_all();
        jobs.wait(CheatWorkflow::kApplyJobKey);
        assert(bwf.refresh_shiny_charm(GameSlot::Violet, false));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(bwf.snapshot().shiny_charm_for(GameSlot::Violet).valid);
        assert(bwf.snapshot().shiny_charm_for(GameSlot::Violet).owned);

        // Cache Scarlet first, then start a blocked Violet query and request a forced Scarlet refresh mid-flight
        {
            std::lock_guard<std::mutex> lk(bm.m);
            bm.query_line = "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=5/400";
        }
        assert(bwf.refresh_shiny_charm(GameSlot::Scarlet, true));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(bwf.snapshot().shiny_charm_for(GameSlot::Scarlet).valid);
        assert(!bwf.snapshot().shiny_charm_for(GameSlot::Scarlet).owned);

        {
            std::lock_guard<std::mutex> lk(bm.m);
            bm.block_query = true;
            bm.query_entered = false;
            bm.release_query = false;
        }
        assert(bwf.refresh_shiny_charm(GameSlot::Violet, true));
        {
            std::unique_lock<std::mutex> lk(bm.m);
            bm.cv.wait(lk, [&] { return bm.query_entered; });
        }
        // Switch to Scarlet & request forced refresh while Violet is in flight -> queued, not lost!
        assert(!bwf.refresh_shiny_charm(GameSlot::Scarlet, true));
        {
            std::lock_guard<std::mutex> lk(bm.m);
            bm.block_query = false;
            bm.release_query = true;
            bm.query_line = "state: owned=1 pokedex_known=1 pokedex_complete=0 can_remove=1 caught=5/400";
        }
        bm.cv.notify_all();
        jobs.wait(CheatWorkflow::kQueryJobKey);
        // Next normal (force=false) poll for Scarlet MUST execute the queued forced refresh even though key didn't change!
        assert(bwf.refresh_shiny_charm(GameSlot::Scarlet, false));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(bwf.snapshot().shiny_charm_for(GameSlot::Scarlet).valid);
        assert(bwf.snapshot().shiny_charm_for(GameSlot::Scarlet).owned);
    }

    // 12. A poll between "the query task cleared query_running" and "JobRunner marked its job finished" is refused by
    // start(): the workflow must not stay busy forever. A stand-in job held on a barrier under the query's key keeps
    // that exact state (query_running == false, is_running(key) == true) for as long as the test needs it.
    {
        CheatWorkflow rwf(jobs, mock, toasts, deps);
        mock.query_line = "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=1/400";
        assert(rwf.refresh_shiny_charm(GameSlot::Violet, false));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(rwf.snapshot().shiny_charm_for(GameSlot::Violet).valid);

        std::mutex m;
        std::condition_variable cv;
        bool release = false;
        auto hold_query_key = [&]() {
            release = false;
            assert(jobs.start(CheatWorkflow::kQueryJobKey, [&](const JobContext &) -> JobResult {
                std::unique_lock<std::mutex> lk(m);
                cv.wait(lk, [&] { return release; });
                return {true, false, ""};
            }));
            assert(!rwf.snapshot().query_running && jobs.is_running(CheatWorkflow::kQueryJobKey));
        };
        auto finish_previous_job = [&]() {
            {
                std::lock_guard<std::mutex> lk(m);
                release = true;
            }
            cv.notify_all();
            jobs.wait(CheatWorkflow::kQueryJobKey);
        };

        // a) Ordinary poll after switching to a slot not read yet: refused, not wedged, then runs on the next poll
        hold_query_key();
        assert(!rwf.refresh_shiny_charm(GameSlot::Scarlet, false));
        const bool wedged = rwf.snapshot().query_running;
        finish_previous_job();  // (before the assert: a failure must not leave the held job behind)
        assert(!wedged && "a refused start() left query_running set");
        assert(rwf.refresh_shiny_charm(GameSlot::Scarlet, false));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(!rwf.snapshot().query_running);
        assert(rwf.snapshot().shiny_charm_for(GameSlot::Scarlet).valid);

        // b) Forced refresh of a cached slot: refused, but still owed - the next ordinary poll runs it, once
        mock.query_line = "state: owned=1 pokedex_known=1 pokedex_complete=0 can_remove=1 caught=2/400";
        hold_query_key();
        assert(!rwf.refresh_shiny_charm(GameSlot::Scarlet, true));
        assert(!rwf.snapshot().query_running);
        finish_previous_job();
        assert(rwf.refresh_shiny_charm(GameSlot::Scarlet, false));
        jobs.wait(CheatWorkflow::kQueryJobKey);
        assert(rwf.snapshot().shiny_charm_for(GameSlot::Scarlet).owned);
        assert(!rwf.snapshot().shiny_charm_for(GameSlot::Violet).owned);  // (the other slot's cache is untouched)
        assert(!rwf.refresh_shiny_charm(GameSlot::Scarlet, false));
    }

    jobs.shutdown();
}

int main(int argc, char **argv) {
    assert(argc >= 2);
    fs::path tmp = argv[1];
    test_domain_game_slot();
    test_domain_cheats();
    test_domain_party_reader(tmp);
    test_domain_mods();
    test_domain_saves();
    test_domain_nuzlocke_and_diagnostics(tmp);
    test_infra_font_store(tmp);
    test_infra_file_size_cache(tmp);
    test_infra_job_runner();
    test_infra_texture_store();
    test_app_notifications();
    test_app_build_workflow();
    test_app_cheat_workflow();
    std::puts("PASS: all Milestone 1 foundation tests");
    return 0;
}
'''

SOURCES = [
    'runtime/ui/launcher/domain/cheats_model.cpp',
    'runtime/ui/launcher/domain/party_reader.cpp',
    'runtime/ui/launcher/domain/mods_model.cpp',
    'runtime/ui/launcher/domain/saves_model.cpp',
    'runtime/ui/launcher/domain/nuzlocke_reader.cpp',
    'runtime/ui/launcher/domain/diagnostics_model.cpp',
    'runtime/ui/launcher/infra/file_size_cache.cpp',
    'runtime/ui/launcher/infra/font_store.cpp',
    'runtime/ui/launcher/infra/job_runner.cpp',
    'runtime/ui/launcher/app/notifications.cpp',
    'runtime/ui/launcher/app/build_workflow.cpp',
    'runtime/ui/launcher/app/cheat_workflow.cpp',
]

# Also provide sanitize_zaimport_error without requiring plat_spawn/rt_resource in the mock test
HELPER_CPP = r'''
#include "runtime/ui/launcher/infra/zaimport_client.h"
namespace launcher {
std::string sanitize_zaimport_error(const std::string &line) {
    if (line.rfind("error: ", 0) == 0) return line.substr(7);
    return line.empty() ? std::string("unknown error") : line;
}
}
'''


def run_build(cxx, extra_flags, label):
    with tempfile.TemporaryDirectory(prefix='m1-foundation-') as td:
        tmp = Path(td)
        harness = tmp / 'harness.cpp'
        helper = tmp / 'helper.cpp'
        exe = tmp / ('m1_test.exe' if os.name == 'nt' else 'm1_test')
        scratch = tmp / 'scratch'
        scratch.mkdir()
        harness.write_text(HARNESS_CPP, encoding='utf-8')
        helper.write_text(HELPER_CPP, encoding='utf-8')
        cmd = cxx + [
            '-std=c++17', '-O2', '-g', '-Wall', '-Wextra', '-Werror',
            '-I', str(ROOT), '-I', str(ROOT / 'runtime'),
            *extra_flags,
            str(harness), str(helper),
            *[str(ROOT / s) for s in SOURCES],
            '-lpthread', '-o', str(exe),
        ]
        subprocess.run(cmd, cwd=ROOT, check=True)
        subprocess.run([str(exe), str(scratch)], check=True)
        print(f'ok   {label}')


def find_sanitizer_cxx(primary_cxx, san_flag):
    candidates = [primary_cxx]
    for alt in ('clang++', 'g++'):
        p = shutil.which(alt)
        if p and [p] != primary_cxx:
            candidates.append([p])
    with tempfile.TemporaryDirectory(prefix='m1-san-probe-') as td:
        probe = Path(td) / 'p.cpp'
        out = Path(td) / 'p'
        probe.write_text('int main() { return 0; }\n', encoding='utf-8')
        for cand in candidates:
            r = subprocess.run(cand + ['-std=c++17', san_flag, str(probe), '-o', str(out)],
                               capture_output=True)
            if r.returncode == 0:
                return cand
    return None


def main():
    cxx = shlex.split(os.environ.get('CXX', '')) or [shutil.which('clang++') or shutil.which('g++') or 'c++']
    run_build(cxx, [], 'Milestone 1 foundation (standard -O2 -Wall -Wextra -Werror)')
    if os.name != 'nt' and os.environ.get('SKIP_SANITIZERS') != '1':
        require_san = os.environ.get('REQUIRE_SANITIZERS') == '1'
        asan_cxx = find_sanitizer_cxx(cxx, '-fsanitize=address,undefined')
        if asan_cxx:
            run_build(asan_cxx, ['-fsanitize=address,undefined', '-fno-omit-frame-pointer'],
                      f'Milestone 1 foundation (ASan + UBSan via {Path(asan_cxx[0]).name})')
        elif require_san:
            raise SystemExit('ERROR: ASan+UBSan runtime required but unavailable')
        else:
            print('SKIP: ASan+UBSan runtime unavailable')

        tsan_cxx = find_sanitizer_cxx(cxx, '-fsanitize=thread')
        if tsan_cxx:
            run_build(tsan_cxx, ['-fsanitize=thread', '-fno-omit-frame-pointer'],
                      f'Milestone 1 foundation (ThreadSanitizer via {Path(tsan_cxx[0]).name})')
        elif require_san:
            raise SystemExit('ERROR: TSan runtime required but unavailable')
        else:
            print('SKIP: TSan runtime unavailable')


if __name__ == '__main__':
    main()
