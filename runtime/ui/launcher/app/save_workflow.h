// Asynchronous Save & Backup workflow (import folder/zip, export .zip, restore backup, scan).
// Pure C++17 (no ImGui / SDL deps): executes filesystem & tar operations on JobRunner worker
// threads under exclusive save_lock_edit(), strictly preserving Scarlet/Violet save isolation.
#pragma once

#include "../domain/game_slot.h"
#include "../domain/saves_model.h"
#include "../infra/job_runner.h"

#include <functional>
#include <mutex>
#include <string>

namespace launcher {

enum class SaveOpKind {
    None = 0,
    Import,
    Restore,
    Export,
    NewGame,
};

struct SaveOpResult {
    SaveOpKind kind = SaveOpKind::None;
    GameSlot slot = GameSlot::Violet;
    bool ok = false;
    bool lock_busy = false;
    std::string message;
    std::string backup_path;
    std::string output_path;
};

struct SaveBackendHooks {
    // Resolves the save root directory for a game slot (e.g. "save" or "save/scarlet").
    std::function<std::string(GameSlot)> resolve_save_root;

    // Acquires an exclusive advisory edit lock on `save_root` (mirrors SaveEditGuard).
    // Returns false with `out_busy = true` when the game is currently running on this save.
    // Returns true (with optional opaque handle) when editing may proceed.
    std::function<bool(const std::string &save_root, void **out_handle, bool &out_busy)> acquire_edit_lock;
    std::function<void(void *handle)> release_edit_lock;

    // Archive helpers (invoked on worker thread). A .zip import never reaches extract_zip: it is read in-process
    // (save_extract_zip), as GNU tar can't open one; the hook gets every other archive (old TAR exports, .7z, .rar).
    std::function<bool(const std::string &zip_path, const std::string &dest_dir, const std::string &log_path)> extract_zip;
    std::function<bool(const std::string &save_root, const std::string &out_zip, const std::string &log_path)> create_zip;

    // Completion notification (invoked on worker thread when a save job finishes).
    std::function<void(const SaveOpResult &)> on_finished;
};

// Pure filesystem probe of a slot's current save (`save_0`) and sorted backup directories.
// Read-only: never modifies or creates any files on disk.
SaveSummary scan_save_summary(GameSlot slot, const std::string &save_root);

// Cross-platform in-process PKZIP 2.0 writer (Store + CRC-32 + UTF-8 flag) that archives
// `save_root/save_0` into `out_zip` with forward-slash `save_0/...` entries, skipping symlinks.
// Independent of external `tar` tools and filename extension inference.
bool save_write_zip_archive(const std::string &save_root, const std::string &out_zip);

// A save's .zip (this launcher's export, JKSV's, Explorer's...) into `dest_dir`, by the content and not the name:
// needs no external tool. Unsafe paths, links and damaged archives are refused and leave nothing behind.
enum class SaveZipResult { NotZip, Extracted, Refused };
SaveZipResult save_extract_zip(const std::string &archive, const std::string &dest_dir);

class SaveWorkflow {
public:
    static constexpr const char *kJobKey = "save_op";

    SaveWorkflow(JobRunner &jobs, SaveBackendHooks hooks);

    // Imports a save folder or .zip into `slot`'s isolated save_root/save_0.
    // Automatically backs up any existing save_0 with a collision-safe timestamped directory.
    bool start_import(GameSlot slot, const std::string &source_path);

    // Restores a backup directory into `slot`'s isolated save_root/save_0.
    // Automatically moves the current save_0 aside as a backup first.
    bool start_restore(GameSlot slot, const std::string &backup_dir);

    // Moves `slot`'s save_0 aside as a backup, never deleting it: without a save the game starts from the beginning.
    // (Scarlet and Violet's own menu has no new game while there is a save.) runtime/main.c save_set_aside does the same.
    bool start_new_game(GameSlot slot);

    // Exports `slot`'s save_0 into `out_zip_path` (appending ".zip" if missing).
    bool start_export(GameSlot slot, const std::string &out_zip_path);

    bool is_busy() const;
    SaveOpKind active_op() const;
    SaveOpResult last_result() const;

private:
    bool finish_result(SaveOpResult res);
    // `task`, with an exception turned into a failed result: busy_ is always released (the launcher refuses to delete
    // game files, build or play while it is set).
    JobRunner::TaskFn guarded(SaveOpKind kind, GameSlot slot, JobRunner::TaskFn task);

    JobRunner &jobs_;
    SaveBackendHooks hooks_;

    mutable std::mutex mu_;
    bool busy_ = false;
    SaveOpKind active_op_ = SaveOpKind::None;
    SaveOpResult last_result_;
};

}  // namespace launcher
