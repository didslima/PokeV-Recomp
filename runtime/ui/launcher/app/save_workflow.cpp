#include "save_workflow.h"
#include "../infra/utf8_path.h"
#include "../../win_zip.h"

extern "C" {
#include "log_private.h"
}

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace launcher {

namespace {

fs::path path_from_utf8(const std::string &s) {
    return utf8_path(s);
}

std::string path_to_utf8(const fs::path &p) {
    return utf8_from_path(p);
}

std::time_t file_time_to_time_t(fs::file_time_type ft) {
    using namespace std::chrono;
    auto sctp = time_point_cast<system_clock::duration>(ft - fs::file_time_type::clock::now() + system_clock::now());
    return system_clock::to_time_t(sctp);
}

void measure_tree(const fs::path &dir, std::time_t &newest_mtime, uint64_t &total_bytes) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    for (auto it = fs::recursive_directory_iterator(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        std::error_code entry_ec;
        if (it->is_symlink(entry_ec) || !it->is_regular_file(entry_ec)) continue;
        auto sz = it->file_size(entry_ec);
        if (!entry_ec) total_bytes += static_cast<uint64_t>(sz);
        auto wt = it->last_write_time(entry_ec);
        if (!entry_ec) {
            std::time_t mt = file_time_to_time_t(wt);
            if (mt > newest_mtime) newest_mtime = mt;
        }
    }
}

bool copy_file_bytes(const fs::path &src, const fs::path &dst) {
    std::ifstream in(src, std::ios::binary);
    if (!in.is_open()) return false;
    std::ofstream out(dst, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    char buf[65536];
    while (in.good()) {
        in.read(buf, sizeof buf);
        std::streamsize got = in.gcount();
        if (got > 0) {
            out.write(buf, got);
            if (!out.good()) return false;
        }
    }
    out.flush();
    return out.good() && !in.bad();
}

// Plain byte-for-byte recursive copy (never hardlinks, never follows symlinks).
bool copy_save_tree_bytes(const fs::path &src_dir, const fs::path &dst_dir) {
    std::error_code ec;
    fs::create_directories(dst_dir, ec);
    if (ec) return false;
    for (auto it = fs::directory_iterator(src_dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code eec;
        if (it->is_symlink(eec)) continue;
        fs::path target = dst_dir / it->path().filename();
        if (it->is_directory(eec)) {
            if (!copy_save_tree_bytes(it->path(), target)) return false;
        } else if (it->is_regular_file(eec)) {
            if (!copy_file_bytes(it->path(), target)) return false;
        }
    }
    return !ec;
}

// Recursively locates the newest directory (depth <= 3) containing a regular file named "main".
void find_save_folder(const fs::path &dir, int depth, fs::path &best_dir, std::time_t &best_mtime) {
    if (depth > 3) return;
    std::error_code ec;
    fs::path main_file = dir / "main";
    if (fs::is_regular_file(main_file, ec) && !fs::is_symlink(main_file, ec)) {
        auto wt = fs::last_write_time(main_file, ec);
        std::time_t mt = ec ? 0 : file_time_to_time_t(wt);
        if (best_dir.empty() || mt > best_mtime) {
            best_dir = dir;
            best_mtime = mt;
        }
        return;
    }
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        std::error_code eec;
        if (it->is_symlink(eec) || !it->is_directory(eec)) continue;
        const std::string name = path_to_utf8(it->path().filename());
        if (!name.empty() && name[0] == '.') continue;  // Never descend into hidden/staging dirs (.import, .git, ...)
        find_save_folder(it->path(), depth + 1, best_dir, best_mtime);
    }
}

bool has_zip_suffix(const std::string &p) {
    if (p.size() < 4) return false;
    std::string tail = p.substr(p.size() - 4);
    for (char &c : tail) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return tail == ".zip";
}

uint32_t zip_crc32_update(uint32_t crc, const uint8_t *data, size_t len) {
    uint32_t c = ~crc;
    for (size_t i = 0; i < len; i++) {
        c ^= data[i];
        for (int b = 0; b < 8; b++) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return ~c;
}

bool write_u16_le(std::ofstream &f, uint16_t v) {
    char b[2] = {static_cast<char>(v & 0xFFu), static_cast<char>((v >> 8) & 0xFFu)};
    f.write(b, 2);
    return f.good();
}

bool write_u32_le(std::ofstream &f, uint32_t v) {
    char b[4] = {
        static_cast<char>(v & 0xFFu),
        static_cast<char>((v >> 8) & 0xFFu),
        static_cast<char>((v >> 16) & 0xFFu),
        static_cast<char>((v >> 24) & 0xFFu),
    };
    f.write(b, 4);
    return f.good();
}

void dos_time_date(std::time_t t, uint16_t &dos_time, uint16_t &dos_date) {
    std::tm tm_val{};
#ifdef _WIN32
    if (localtime_s(&tm_val, &t) != 0) tm_val = {};
#else
    if (!localtime_r(&t, &tm_val)) tm_val = {};
#endif
    int year = tm_val.tm_year + 1900;
    if (year < 1980) {
        dos_time = 0;
        dos_date = static_cast<uint16_t>(((2026 - 1980) << 9) | (1 << 5) | 1);
        return;
    }
    dos_time = static_cast<uint16_t>(((tm_val.tm_hour & 0x1F) << 11) |
                                     ((tm_val.tm_min & 0x3F) << 5) |
                                     ((tm_val.tm_sec / 2) & 0x1F));
    dos_date = static_cast<uint16_t>((((year - 1980) & 0x7F) << 9) |
                                     (((tm_val.tm_mon + 1) & 0x0F) << 5) |
                                     (tm_val.tm_mday & 0x1F));
}

bool collect_zip_entries(const fs::path &dir, const std::string &prefix, int depth,
                         std::vector<std::pair<std::string, fs::path>> &out) {
    if (depth > 32) return false;  // (a loop of mounts; never a save. Left out, the archive would look complete)
    std::error_code ec;
    fs::directory_iterator it(dir, ec);
    if (ec) return false;
    std::vector<fs::path> entries;
    for (const auto &ent : it) {
        entries.push_back(ent.path());
    }
    std::sort(entries.begin(), entries.end());
    for (const auto &p : entries) {
        std::error_code sym_ec;
        if (fs::is_symlink(p, sym_ec) || sym_ec) continue;
        std::string name = path_to_utf8(p.filename());
        if (name.empty() || name == "." || name == "..") continue;
        std::string rel = prefix + "/" + name;
        std::error_code dir_ec;
        if (fs::is_directory(p, dir_ec) && !dir_ec) {
            if (!collect_zip_entries(p, rel, depth + 1, out)) return false;
            continue;
        }
        std::error_code reg_ec;
        if (fs::is_regular_file(p, reg_ec) && !reg_ec) {
            out.emplace_back(std::move(rel), p);
        }
    }
    return true;
}

std::string make_staging_zip_path(const std::string &final_zip) {
    fs::path fin_p = path_from_utf8(final_zip);
    std::string stem = path_to_utf8(fin_p.stem());
    if (stem.empty()) stem = "save_export";
    fs::path tmp_p = fin_p.parent_path() / ("." + stem + ".tmp.zip");
    return path_to_utf8(tmp_p);
}

struct ScopedEditLock {
    const SaveBackendHooks &hooks;
    void *handle = nullptr;
    bool acquired = false;
    bool busy = false;

    ScopedEditLock(const SaveBackendHooks &h, const std::string &save_root) : hooks(h) {
        if (!hooks.acquire_edit_lock) {
            acquired = true;
            return;
        }
        acquired = hooks.acquire_edit_lock(save_root, &handle, busy);
    }

    ~ScopedEditLock() {
        if (acquired && handle && hooks.release_edit_lock) {
            hooks.release_edit_lock(handle);
        }
    }

    ScopedEditLock(const ScopedEditLock &) = delete;
    ScopedEditLock &operator=(const ScopedEditLock &) = delete;
};

// A temporary folder of an import, gone however the import ends (an exception included).
struct ScopedTempTree {
    fs::path path;
    ScopedTempTree() = default;
    ~ScopedTempTree() {
        std::error_code ec;
        if (!path.empty()) fs::remove_all(path, ec);
    }
    ScopedTempTree(const ScopedTempTree &) = delete;
    ScopedTempTree &operator=(const ScopedTempTree &) = delete;
};

}  // namespace

bool save_write_zip_archive(const std::string &save_root, const std::string &out_zip) {
    if (save_root.empty() || out_zip.empty()) return false;
    fs::path s0_p = path_from_utf8(save_root) / "save_0";
    std::error_code dir_ec, sym_ec;
    if (!fs::is_directory(s0_p, dir_ec) || dir_ec || fs::is_symlink(s0_p, sym_ec) || sym_ec) return false;

    std::vector<std::pair<std::string, fs::path>> files;
    if (!collect_zip_entries(s0_p, "save_0", 0, files) || files.empty()) return false;

    fs::path out_p = path_from_utf8(out_zip);
    if (!out_p.parent_path().empty()) {
        std::error_code mk_ec;
        fs::create_directories(out_p.parent_path(), mk_ec);
    }

    std::ofstream zf(out_p, std::ios::binary | std::ios::trunc);
    if (!zf.is_open()) return false;

    struct CentralEntry {
        std::string name;
        uint32_t crc = 0;
        uint32_t size = 0;
        uint32_t offset = 0;
        uint16_t dos_time = 0;
        uint16_t dos_date = 0;
    };
    std::vector<CentralEntry> central;
    central.reserve(files.size());

    bool ok = true;
    uint64_t cursor = 0;
    std::vector<uint8_t> buf(65536);

    for (const auto &item : files) {
        const std::string &rel = item.first;
        const fs::path &src_p = item.second;
        if (rel.size() > 0xFFFFu || cursor > 0xFFFFFFFFull) {
            ok = false;
            break;
        }
        std::ifstream in(src_p, std::ios::binary);
        if (!in.is_open()) {
            ok = false;
            break;
        }

        uint32_t crc = 0;
        uint64_t read_total = 0;
        while (in.good()) {
            in.read(reinterpret_cast<char *>(buf.data()), static_cast<std::streamsize>(buf.size()));
            std::streamsize got = in.gcount();
            if (got > 0) {
                crc = zip_crc32_update(crc, buf.data(), static_cast<size_t>(got));
                read_total += static_cast<uint64_t>(got);
            }
        }
        if (in.bad() || read_total > 0xFFFFFFFFull) {
            ok = false;
            break;
        }

        std::error_code wt_ec;
        auto wt = fs::last_write_time(src_p, wt_ec);
        std::time_t mt = wt_ec ? std::time(nullptr) : file_time_to_time_t(wt);
        uint16_t dt = 0, dd = 0;
        dos_time_date(mt, dt, dd);

        CentralEntry ce;
        ce.name = rel;
        ce.crc = crc;
        ce.size = static_cast<uint32_t>(read_total);
        ce.offset = static_cast<uint32_t>(cursor);
        ce.dos_time = dt;
        ce.dos_date = dd;

        // Local File Header (PK\x03\x04, version 2.0, UTF-8 GP flag 0x0800, Store method 0)
        ok = ok && write_u32_le(zf, 0x04034B50u);
        ok = ok && write_u16_le(zf, 20u);
        ok = ok && write_u16_le(zf, 0x0800u);
        ok = ok && write_u16_le(zf, 0u);
        ok = ok && write_u16_le(zf, ce.dos_time);
        ok = ok && write_u16_le(zf, ce.dos_date);
        ok = ok && write_u32_le(zf, ce.crc);
        ok = ok && write_u32_le(zf, ce.size);
        ok = ok && write_u32_le(zf, ce.size);
        ok = ok && write_u16_le(zf, static_cast<uint16_t>(rel.size()));
        ok = ok && write_u16_le(zf, 0u);
        if (ok) {
            zf.write(rel.data(), static_cast<std::streamsize>(rel.size()));
            ok = zf.good();
        }
        cursor += 30u + rel.size();

        in.clear();
        in.seekg(0, std::ios::beg);
        uint64_t written = 0;
        while (ok && written < read_total) {
            const size_t want = static_cast<size_t>(std::min<uint64_t>(buf.size(), read_total - written));
            in.read(reinterpret_cast<char *>(buf.data()), static_cast<std::streamsize>(want));
            std::streamsize got = in.gcount();
            if (got <= 0) {
                ok = false;
                break;
            }
            zf.write(reinterpret_cast<const char *>(buf.data()), got);
            if (!zf.good()) {
                ok = false;
                break;
            }
            written += static_cast<uint64_t>(got);
        }
        if (written != read_total) ok = false;
        cursor += written;
        if (!ok) break;
        central.push_back(std::move(ce));
    }

    if (ok && cursor <= 0xFFFFFFFFull && central.size() <= 0xFFFFu) {
        const uint32_t cd_offset = static_cast<uint32_t>(cursor);
        uint64_t cd_size = 0;
        for (const auto &ce : central) {
            // Central Directory File Header (PK\x01\x02)
            ok = ok && write_u32_le(zf, 0x02014B50u);
            ok = ok && write_u16_le(zf, 20u);
            ok = ok && write_u16_le(zf, 20u);
            ok = ok && write_u16_le(zf, 0x0800u);
            ok = ok && write_u16_le(zf, 0u);
            ok = ok && write_u16_le(zf, ce.dos_time);
            ok = ok && write_u16_le(zf, ce.dos_date);
            ok = ok && write_u32_le(zf, ce.crc);
            ok = ok && write_u32_le(zf, ce.size);
            ok = ok && write_u32_le(zf, ce.size);
            ok = ok && write_u16_le(zf, static_cast<uint16_t>(ce.name.size()));
            ok = ok && write_u16_le(zf, 0u);
            ok = ok && write_u16_le(zf, 0u);
            ok = ok && write_u16_le(zf, 0u);
            ok = ok && write_u16_le(zf, 0u);
            ok = ok && write_u32_le(zf, 0u);
            ok = ok && write_u32_le(zf, ce.offset);
            if (ok) {
                zf.write(ce.name.data(), static_cast<std::streamsize>(ce.name.size()));
                ok = zf.good();
            }
            cd_size += 46u + ce.name.size();
        }
        if (ok && cd_size <= 0xFFFFFFFFull) {
            // End of Central Directory Record (PK\x05\x06)
            ok = ok && write_u32_le(zf, 0x06054B50u);
            ok = ok && write_u16_le(zf, 0u);
            ok = ok && write_u16_le(zf, 0u);
            ok = ok && write_u16_le(zf, static_cast<uint16_t>(central.size()));
            ok = ok && write_u16_le(zf, static_cast<uint16_t>(central.size()));
            ok = ok && write_u32_le(zf, static_cast<uint32_t>(cd_size));
            ok = ok && write_u32_le(zf, cd_offset);
            ok = ok && write_u16_le(zf, 0u);
        } else {
            ok = false;
        }
    } else {
        ok = false;
    }

    zf.flush();
    if (!zf.good()) ok = false;
    zf.close();
    if (!ok) {
        std::error_code rm_ec;
        fs::remove(out_p, rm_ec);
    }
    return ok;
}

SaveZipResult save_extract_zip(const std::string &archive, const std::string &dest_dir) {
    if (!zip_has_signature(archive)) return SaveZipResult::NotZip;
    std::string why;
    try {
        WinZipExtractResult r = zip_extract_user_archive(archive, dest_dir);
        if (r.ok) return SaveZipResult::Extracted;
        why = r.error;
    } catch (const std::exception &ex) {
        why = ex.what();
    }
    std::error_code ec;
    fs::remove_all(path_from_utf8(dest_dir), ec);
    log_err("[launcher] save .zip refused: %s\n", why.c_str());
    return SaveZipResult::Refused;
}

SaveSummary scan_save_summary(GameSlot slot, const std::string &save_root) {
    SaveSummary sum;
    sum.slot = slot;
    sum.save_root = save_root;
    if (save_root.empty()) return sum;

    fs::path sr = path_from_utf8(save_root);
    fs::path s0 = sr / "save_0";
    sum.slot0_path = path_to_utf8(s0);

    auto read_cached_preview = [](const fs::path &main_file, std::time_t mtime, uint64_t sz,
                                  std::vector<PartyMon> &party_out, AdventureInfo &info_out) {
        struct Entry {
            std::time_t mtime = 0;
            uint64_t size = 0;
            std::vector<PartyMon> party;
            AdventureInfo info;
        };
        static std::mutex cache_mu;
        static std::unordered_map<std::string, Entry> cache;
        const std::string key = path_to_utf8(main_file);
        {
            std::lock_guard<std::mutex> lk(cache_mu);
            auto it = cache.find(key);
            if (it != cache.end() && it->second.mtime == mtime && it->second.size == sz) {
                party_out = it->second.party;
                info_out = it->second.info;
                return;
            }
        }
        std::vector<PartyMon> p;
        AdventureInfo info;
        if (save_read_party_and_info(key, p, info)) {
            std::lock_guard<std::mutex> lk(cache_mu);
            cache[key] = Entry{mtime, sz, p, info};
            party_out = std::move(p);
            info_out = info;
        }
    };

    std::error_code ec;
    if (fs::is_directory(s0, ec)) {
        sum.exists = true;
        sum.has_main = fs::is_regular_file(s0 / "main", ec);
        sum.has_nuzlocke = fs::is_regular_file(s0 / "nuzlocke.txt", ec);
        measure_tree(s0, sum.mtime, sum.bytes);
        if (sum.has_main) {
            std::vector<PartyMon> unused_party;
            read_cached_preview(s0 / "main", sum.mtime, sum.bytes, unused_party, sum.adventure);
        }
    }

    if (fs::is_directory(sr, ec)) {
        for (auto it = fs::directory_iterator(sr, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
            std::error_code eec;
            if (!it->is_directory(eec) || it->is_symlink(eec)) continue;
            const std::string name = path_to_utf8(it->path().filename());
            int Y = 0, M = 0, D = 0, h = 0, m = 0, sec = 0;
            if (std::sscanf(name.c_str(), "backup-%4d%2d%2d-%2d%2d%2d", &Y, &M, &D, &h, &m, &sec) != 6) {
                continue;
            }
            struct tm tm_val{};
            tm_val.tm_year = Y - 1900;
            tm_val.tm_mon = M - 1;
            tm_val.tm_mday = D;
            tm_val.tm_hour = h;
            tm_val.tm_min = m;
            tm_val.tm_sec = sec;
            tm_val.tm_isdst = -1;

            BackupEntry be;
            be.name = name;
            be.path = path_to_utf8(it->path());
            be.mtime = std::mktime(&tm_val);
            std::time_t tree_mt = 0;
            measure_tree(it->path(), tree_mt, be.bytes);
            if (be.mtime <= 0) be.mtime = tree_mt;
            fs::path bak_main = it->path() / "main";
            if (!fs::is_regular_file(bak_main, eec)) {
                bak_main = it->path() / "save_0" / "main";
            }
            if (fs::is_regular_file(bak_main, eec)) {
                read_cached_preview(bak_main, tree_mt ? tree_mt : be.mtime, be.bytes, be.party, be.adventure);
            }
            sum.backups.push_back(std::move(be));
        }
    }
    saves_sort_backups(sum.backups);
    return sum;
}

SaveWorkflow::SaveWorkflow(JobRunner &jobs, SaveBackendHooks hooks)
    : jobs_(jobs), hooks_(std::move(hooks)) {}

bool SaveWorkflow::finish_result(SaveOpResult res) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        busy_ = false;
        active_op_ = SaveOpKind::None;
        last_result_ = res;
    }
    if (hooks_.on_finished) hooks_.on_finished(res);
    return res.ok;
}

JobRunner::TaskFn SaveWorkflow::guarded(SaveOpKind kind, GameSlot slot, JobRunner::TaskFn task) {
    return [this, kind, slot, task = std::move(task)](const JobContext &ctx) -> JobResult {
        std::string why;
        try {
            return task(ctx);
        } catch (const std::exception &ex) {
            why = ex.what();
        } catch (...) {
            why = "unknown error";
        }
        log_err("[launcher] save operation failed: %s\n", why.c_str());
        SaveOpResult res;
        res.kind = kind;
        res.slot = slot;
        res.message = "The save operation couldn't be completed.";
        if (is_busy()) finish_result(res);  // (not when it was on_finished that threw: the result is already out)
        return {false, false, res.message};
    };
}

bool SaveWorkflow::start_import(GameSlot slot, const std::string &source_path) {
    if (source_path.empty() || !hooks_.resolve_save_root) return false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (busy_) return false;
        busy_ = true;
        active_op_ = SaveOpKind::Import;
    }

    auto task = [this, slot, source_path](const JobContext &) -> JobResult {
        SaveOpResult res;
        res.kind = SaveOpKind::Import;
        res.slot = slot;

        const std::string sr = hooks_.resolve_save_root(slot);
        if (sr.empty()) {
            res.message = "Save directory could not be resolved.";
            finish_result(res);
            return {false, false, res.message};
        }

        std::error_code ec;
        fs::path sr_p = path_from_utf8(sr);
        fs::create_directories(sr_p, ec);

        ScopedEditLock lock(hooks_, sr);
        if (!lock.acquired) {
            res.lock_busy = lock.busy;
            res.message = "The game is open on this save: close it first. Nothing was changed.";
            finish_result(res);
            return {false, false, res.message};
        }

        fs::path src_p = path_from_utf8(source_path);
        fs::path tmp_p;
        ScopedTempTree tmp_guard, stage_guard;
        if (!fs::is_directory(src_p, ec)) {
            tmp_p = sr_p / ".import";
            tmp_guard.path = tmp_p;
            fs::remove_all(tmp_p, ec);
            fs::create_directories(tmp_p, ec);
            const SaveZipResult zip = save_extract_zip(source_path, path_to_utf8(tmp_p));
            if (zip == SaveZipResult::Refused) {
                res.message = "That .zip is damaged or isn't safe to open. Nothing was changed.";
                finish_result(res);
                return {false, false, res.message};
            }
            if (zip == SaveZipResult::NotZip && !hooks_.extract_zip) {
                res.message = "Archive extractor is not available.";
                finish_result(res);
                return {false, false, res.message};
            }
            std::string log_path = path_to_utf8(sr_p / ".import.log");
            if (zip == SaveZipResult::NotZip && !hooks_.extract_zip(source_path, path_to_utf8(tmp_p), log_path)) {
                std::error_code rm_ec;
                fs::remove_all(tmp_p, rm_ec);
                fs::remove(path_from_utf8(log_path), rm_ec);
                res.message = "That file couldn't be opened: choose the save's folder, or a .zip of it.";
                finish_result(res);
                return {false, false, res.message};
            }
            fs::remove(path_from_utf8(log_path), ec);
        }

        fs::path from_dir;
        std::time_t best_mt = 0;
        find_save_folder(tmp_p.empty() ? src_p : tmp_p, 0, from_dir, best_mt);
        if (from_dir.empty()) {
            if (!tmp_p.empty()) fs::remove_all(tmp_p, ec);
            res.message = "No save found there (a folder with the file \"main\").";
            finish_result(res);
            return {false, false, res.message};
        }

        fs::path s0_p = sr_p / "save_0";
        if (fs::exists(s0_p, ec) && fs::equivalent(from_dir, s0_p, ec) && !ec) {
            if (!tmp_p.empty()) fs::remove_all(tmp_p, ec);
            res.message = "That folder is already this game's active save: nothing was changed.";
            finish_result(res);
            return {false, false, res.message};
        }

        // Stage into a sibling temporary directory first so a mid-copy failure never leaves save_0 half-written.
        fs::path stage_p = sr_p / ".staging_save_0";
        stage_guard.path = stage_p;
        fs::remove_all(stage_p, ec);
        bool staged = copy_save_tree_bytes(from_dir, stage_p);
        if (!tmp_p.empty()) fs::remove_all(tmp_p, ec);
        if (!staged || !fs::is_regular_file(stage_p / "main", ec)) {
            fs::remove_all(stage_p, ec);
            res.message = "The save couldn't be copied. Your current save was not modified.";
            finish_result(res);
            return {false, false, res.message};
        }

        std::string backup;
        if (fs::is_directory(s0_p, ec)) {
            backup = saves_next_backup_path(sr, std::time(nullptr), [](const std::string &cand) {
                std::error_code e;
                return fs::exists(path_from_utf8(cand), e);
            });
            if (backup.empty()) {
                fs::remove_all(stage_p, ec);
                res.message = "Could not allocate a unique backup folder: nothing changed.";
                finish_result(res);
                return {false, false, res.message};
            }
            fs::rename(s0_p, path_from_utf8(backup), ec);
            if (ec) {
                fs::remove_all(stage_p, ec);
                res.message = "The current save couldn't be moved aside: nothing changed.";
                finish_result(res);
                return {false, false, res.message};
            }
        }

        fs::rename(stage_p, s0_p, ec);
        if (ec) {
            fs::remove_all(stage_p, ec);
            if (!backup.empty()) {
                std::error_code rb_ec;
                fs::rename(path_from_utf8(backup), s0_p, rb_ec);
                if (!rb_ec) backup.clear();
            }
            res.backup_path = backup;
            res.message = backup.empty()
                              ? "The save couldn't be installed. Your previous save was restored."
                              : ("The save couldn't be installed. Your previous save is in " + backup + ".");
            finish_result(res);
            return {false, false, res.message};
        }

        res.ok = true;
        res.backup_path = backup;
        res.message = backup.empty()
                          ? "Save imported."
                          : "Save imported. Your previous save was kept as a backup.";
        finish_result(res);
        return {true, false, res.message};
    };

    if (!jobs_.start(kJobKey, guarded(SaveOpKind::Import, slot, std::move(task)))) {
        std::lock_guard<std::mutex> lk(mu_);
        busy_ = false;
        active_op_ = SaveOpKind::None;
        return false;
    }
    return true;
}

bool SaveWorkflow::start_restore(GameSlot slot, const std::string &backup_dir) {
    if (backup_dir.empty() || !hooks_.resolve_save_root) return false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (busy_) return false;
        busy_ = true;
        active_op_ = SaveOpKind::Restore;
    }

    auto task = [this, slot, backup_dir](const JobContext &) -> JobResult {
        SaveOpResult res;
        res.kind = SaveOpKind::Restore;
        res.slot = slot;

        const std::string sr = hooks_.resolve_save_root(slot);
        if (sr.empty()) {
            res.message = "Save directory could not be resolved.";
            finish_result(res);
            return {false, false, res.message};
        }

        std::error_code ec;
        fs::path sr_p = path_from_utf8(sr);
        fs::path bak_p = path_from_utf8(backup_dir);
        fs::path s0_p = sr_p / "save_0";
        fs::create_directories(sr_p, ec);

        // Acquire exclusive edit lock BEFORE containment checks so backup/save_0 cannot race with another process.
        ScopedEditLock lock(hooks_, sr);
        if (!lock.acquired) {
            res.lock_busy = lock.busy;
            res.message = "The game is open on this save: close it first. Nothing was changed.";
            finish_result(res);
            return {false, false, res.message};
        }

        std::error_code bak_dir_ec, bak_sym_ec;
        if (!fs::is_directory(bak_p, bak_dir_ec) || bak_dir_ec ||
            fs::is_symlink(bak_p, bak_sym_ec) || bak_sym_ec) {
            res.message = "Selected backup folder no longer exists.";
            finish_result(res);
            return {false, false, res.message};
        }
        // Validate backup containment inside save_root, not equal to save_0, and contains a regular "main" file.
        std::error_code sr_can_ec, bak_can_ec, s0_can_ec;
        fs::path sr_can = fs::weakly_canonical(sr_p, sr_can_ec);
        fs::path bak_can = fs::weakly_canonical(bak_p, bak_can_ec);
        fs::path s0_can = fs::weakly_canonical(s0_p, s0_can_ec);
        if (sr_can_ec || bak_can_ec || s0_can_ec || bak_can.parent_path() != sr_can || bak_can == s0_can) {
            res.message = "Selected backup path is outside this game's save folder.";
            finish_result(res);
            return {false, false, res.message};
        }
        std::error_code main_reg_ec, main_sym_ec;
        if (!fs::is_regular_file(bak_p / "main", main_reg_ec) || main_reg_ec ||
            fs::is_symlink(bak_p / "main", main_sym_ec) || main_sym_ec) {
            res.message = "Selected backup does not contain a valid save file (\"main\").";
            finish_result(res);
            return {false, false, res.message};
        }

        // Stage backup copy first so a mid-copy I/O failure never leaves save_0 corrupted.
        fs::path stage_p = sr_p / ".staging_save_0";
        fs::remove_all(stage_p, ec);
        if (!copy_save_tree_bytes(bak_p, stage_p) || !fs::is_regular_file(stage_p / "main", ec)) {
            fs::remove_all(stage_p, ec);
            res.message = "The backup couldn't be copied. Your current save was not modified.";
            finish_result(res);
            return {false, false, res.message};
        }

        std::string moved_backup;
        if (fs::is_directory(s0_p, ec)) {
            moved_backup = saves_next_backup_path(sr, std::time(nullptr), [](const std::string &cand) {
                std::error_code e;
                return fs::exists(path_from_utf8(cand), e);
            });
            if (moved_backup.empty()) {
                fs::remove_all(stage_p, ec);
                res.message = "Could not allocate a unique backup folder: nothing changed.";
                finish_result(res);
                return {false, false, res.message};
            }
            fs::rename(s0_p, path_from_utf8(moved_backup), ec);
            if (ec) {
                fs::remove_all(stage_p, ec);
                res.message = "The current save couldn't be moved aside: nothing changed.";
                finish_result(res);
                return {false, false, res.message};
            }
        }

        fs::rename(stage_p, s0_p, ec);
        if (ec) {
            fs::remove_all(stage_p, ec);
            if (!moved_backup.empty()) {
                std::error_code rb_ec;
                fs::rename(path_from_utf8(moved_backup), s0_p, rb_ec);
                if (!rb_ec) moved_backup.clear();
            }
            res.backup_path = moved_backup;
            res.message = moved_backup.empty()
                              ? "The backup couldn't be installed. Your current save was preserved."
                              : ("The backup couldn't be installed. Your previous save is in " + moved_backup + ".");
            finish_result(res);
            return {false, false, res.message};
        }

        res.ok = true;
        res.backup_path = moved_backup;
        res.message = "Backup restored. The save it replaced is now a backup too.";
        finish_result(res);
        return {true, false, res.message};
    };

    if (!jobs_.start(kJobKey, guarded(SaveOpKind::Restore, slot, std::move(task)))) {
        std::lock_guard<std::mutex> lk(mu_);
        busy_ = false;
        active_op_ = SaveOpKind::None;
        return false;
    }
    return true;
}

bool SaveWorkflow::start_new_game(GameSlot slot) {
    if (!hooks_.resolve_save_root) return false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (busy_) return false;
        busy_ = true;
        active_op_ = SaveOpKind::NewGame;
    }

    auto task = [this, slot](const JobContext &) -> JobResult {
        SaveOpResult res;
        res.kind = SaveOpKind::NewGame;
        res.slot = slot;
        auto fail = [&](const char *why) -> JobResult {
            res.message = why;
            finish_result(res);
            return {false, false, res.message};
        };

        const std::string sr = hooks_.resolve_save_root(slot);
        if (sr.empty()) return fail("Save directory could not be resolved.");
        ScopedEditLock lock(hooks_, sr);
        if (!lock.acquired) {
            res.lock_busy = lock.busy;
            return fail("The game is open on this save: close it first. Nothing was changed.");
        }
        std::error_code ec, sym_ec;
        const fs::path s0_p = path_from_utf8(sr) / "save_0";
        if (!fs::is_directory(s0_p, ec) || fs::is_symlink(s0_p, sym_ec)) return fail("There is no save to set aside.");
        const std::string backup = saves_next_backup_path(sr, std::time(nullptr), [](const std::string &cand) {
            std::error_code e;
            return fs::exists(path_from_utf8(cand), e);
        });
        if (backup.empty()) return fail("Could not allocate a unique backup folder: nothing changed.");
        fs::rename(s0_p, path_from_utf8(backup), ec);
        if (ec) return fail("The current save couldn't be moved aside: nothing changed.");

        res.ok = true;
        res.backup_path = backup;
        res.message = "Your save is now a backup. Press Play to start from the beginning.";
        finish_result(res);
        return {true, false, res.message};
    };

    if (!jobs_.start(kJobKey, guarded(SaveOpKind::NewGame, slot, std::move(task)))) {
        std::lock_guard<std::mutex> lk(mu_);
        busy_ = false;
        active_op_ = SaveOpKind::None;
        return false;
    }
    return true;
}

bool SaveWorkflow::start_export(GameSlot slot, const std::string &out_zip_path) {
    if (out_zip_path.empty() || !hooks_.resolve_save_root) return false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (busy_) return false;
        busy_ = true;
        active_op_ = SaveOpKind::Export;
    }

    auto task = [this, slot, out_zip_path](const JobContext &) -> JobResult {
        SaveOpResult res;
        res.kind = SaveOpKind::Export;
        res.slot = slot;

        const std::string sr = hooks_.resolve_save_root(slot);
        fs::path sr_p = path_from_utf8(sr);
        std::error_code dir_ec;
        if (sr.empty() || !fs::is_directory(sr_p / "save_0", dir_ec) || dir_ec) {
            res.message = "No save file found to export.";
            finish_result(res);
            return {false, false, res.message};
        }

        ScopedEditLock lock(hooks_, sr);
        if (!lock.acquired) {
            res.lock_busy = lock.busy;
            res.message = "The game is open on this save: close it first before exporting.";
            finish_result(res);
            return {false, false, res.message};
        }

        std::string final_zip = has_zip_suffix(out_zip_path) ? out_zip_path : (out_zip_path + ".zip");
        // Stage with a .zip extension so neither in-process nor custom tar hooks ever infer a non-ZIP format.
        std::string tmp_zip = make_staging_zip_path(final_zip);
        {
            std::error_code rm_ec;
            fs::remove(path_from_utf8(tmp_zip), rm_ec);
        }

        std::string log_path = path_to_utf8(sr_p / ".export.log");
        bool ok = hooks_.create_zip ? hooks_.create_zip(sr, tmp_zip, log_path)
                                    : save_write_zip_archive(sr, tmp_zip);
        if (ok) {
            // Atomically replace any pre-existing archive only AFTER zip creation succeeded.
            fs::path tmp_p = path_from_utf8(tmp_zip);
            fs::path fin_p = path_from_utf8(final_zip);
            std::error_code ren_ec;
            fs::rename(tmp_p, fin_p, ren_ec);
            if (ren_ec) {
                // On Windows, fs::rename may fail when target exists: remove target only after tmp exists.
                std::error_code rm_ec;
                fs::remove(fin_p, rm_ec);
                ren_ec.clear();
                fs::rename(tmp_p, fin_p, ren_ec);
                if (ren_ec) {
                    ok = false;
                    fs::remove(tmp_p, rm_ec);
                }
            }
        } else {
            std::error_code rm_ec;
            fs::remove(path_from_utf8(tmp_zip), rm_ec);
        }
        if (ok) {
            std::error_code rm_ec;
            fs::remove(path_from_utf8(log_path), rm_ec);
        }

        res.ok = ok;
        res.output_path = final_zip;
        res.message = ok ? ("Save exported to " + final_zip)
                         : "The save couldn't be exported. Check that there is free space and that the folder can be written to.";
        finish_result(res);
        return {ok, false, res.message};
    };

    if (!jobs_.start(kJobKey, guarded(SaveOpKind::Export, slot, std::move(task)))) {
        std::lock_guard<std::mutex> lk(mu_);
        busy_ = false;
        active_op_ = SaveOpKind::None;
        return false;
    }
    return true;
}

bool SaveWorkflow::is_busy() const {
    std::lock_guard<std::mutex> lk(mu_);
    return busy_;
}

SaveOpKind SaveWorkflow::active_op() const {
    std::lock_guard<std::mutex> lk(mu_);
    return active_op_;
}

SaveOpResult SaveWorkflow::last_result() const {
    std::lock_guard<std::mutex> lk(mu_);
    return last_result_;
}

}  // namespace launcher
