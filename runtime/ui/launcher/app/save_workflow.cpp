#include "save_workflow.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace launcher {

namespace {

fs::path path_from_utf8(const std::string &s) {
    return fs::u8path(s);
}

std::string path_to_utf8(const fs::path &p) {
    return p.u8string();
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

}  // namespace

SaveSummary scan_save_summary(GameSlot slot, const std::string &save_root) {
    SaveSummary sum;
    sum.slot = slot;
    sum.save_root = save_root;
    if (save_root.empty()) return sum;

    fs::path sr = path_from_utf8(save_root);
    fs::path s0 = sr / "save_0";
    sum.slot0_path = path_to_utf8(s0);

    std::error_code ec;
    if (fs::is_directory(s0, ec)) {
        sum.exists = true;
        sum.has_main = fs::is_regular_file(s0 / "main", ec);
        sum.has_nuzlocke = fs::is_regular_file(s0 / "nuzlocke.txt", ec);
        measure_tree(s0, sum.mtime, sum.bytes);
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
        if (!fs::is_directory(src_p, ec)) {
            if (!hooks_.extract_zip) {
                res.message = "Archive extractor is not available.";
                finish_result(res);
                return {false, false, res.message};
            }
            tmp_p = sr_p / ".import";
            fs::remove_all(tmp_p, ec);
            fs::create_directories(tmp_p, ec);
            std::string log_path = path_to_utf8(sr_p / ".import.log");
            if (!hooks_.extract_zip(source_path, path_to_utf8(tmp_p), log_path)) {
                fs::remove_all(tmp_p, ec);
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

    if (!jobs_.start(kJobKey, std::move(task))) {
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
        if (!fs::is_directory(bak_p, ec) || fs::is_symlink(bak_p, ec)) {
            res.message = "Selected backup folder no longer exists.";
            finish_result(res);
            return {false, false, res.message};
        }
        // Validate backup containment inside save_root, not equal to save_0, and contains a regular "main" file.
        std::error_code can_ec;
        fs::path sr_can = fs::weakly_canonical(sr_p, can_ec);
        fs::path bak_can = fs::weakly_canonical(bak_p, can_ec);
        if (can_ec || bak_can.parent_path() != sr_can || bak_can == fs::weakly_canonical(s0_p, can_ec)) {
            res.message = "Selected backup path is outside this game's save folder.";
            finish_result(res);
            return {false, false, res.message};
        }
        if (!fs::is_regular_file(bak_p / "main", ec) || fs::is_symlink(bak_p / "main", ec)) {
            res.message = "Selected backup does not contain a valid save file (\"main\").";
            finish_result(res);
            return {false, false, res.message};
        }

        fs::create_directories(sr_p, ec);
        ScopedEditLock lock(hooks_, sr);
        if (!lock.acquired) {
            res.lock_busy = lock.busy;
            res.message = "The game is open on this save: close it first. Nothing was changed.";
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

    if (!jobs_.start(kJobKey, std::move(task))) {
        std::lock_guard<std::mutex> lk(mu_);
        busy_ = false;
        active_op_ = SaveOpKind::None;
        return false;
    }
    return true;
}

bool SaveWorkflow::start_export(GameSlot slot, const std::string &out_zip_path) {
    if (out_zip_path.empty() || !hooks_.resolve_save_root || !hooks_.create_zip) return false;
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
        std::error_code ec;
        if (sr.empty() || !fs::is_directory(sr_p / "save_0", ec)) {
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
        std::string tmp_zip = final_zip + ".tmp";
        fs::remove(path_from_utf8(tmp_zip), ec);

        std::string log_path = path_to_utf8(sr_p / ".export.log");
        bool ok = hooks_.create_zip(sr, tmp_zip, log_path);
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
            fs::remove(path_from_utf8(tmp_zip), ec);
        }
        if (ok) fs::remove(path_from_utf8(log_path), ec);

        res.ok = ok;
        res.output_path = final_zip;
        res.message = ok ? ("Save exported to " + final_zip)
                         : "The save couldn't be exported (check .export.log).";
        finish_result(res);
        return {ok, false, res.message};
    };

    if (!jobs_.start(kJobKey, std::move(task))) {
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
