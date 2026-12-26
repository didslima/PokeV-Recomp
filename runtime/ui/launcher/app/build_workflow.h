// Synchronized Setup / Compile / Recompile / Cancel workflow coordinator.
// Fixes:
//  1) Cross-thread data races on failure code, failure detail, copy_skipped, import_mode, progress.
//  2) Broken "Recompile game" button (sets busy=true, removes only lasgame.* + .id, skips find_game).
//  3) Unreachable build cancellation (explicit cancel token wired into JobRunner & gamebuild_run).
#pragma once

#include "launcher_state.h"
#include "../infra/job_runner.h"

#include <functional>
#include <mutex>
#include <string>

namespace launcher {

struct BuildBackendHooks {
    // Performs full setup/import from `source_dir` into `game_dir`.
    // Must periodically check `ctx.is_cancelled()` and call `report(step, frac, status)`.
    std::function<bool(const std::string &source_dir, const std::string &game_dir,
                       const JobContext &ctx, SetupFailure &out_fail, std::string &out_detail)>
        import_files;

    // Compiles native game code for `game_dir` (e.g. gamebuild_run).
    std::function<bool(const std::string &game_dir, const JobContext &ctx,
                       SetupFailure &out_fail, std::string &out_detail)>
        compile_code;

    // Prepares controller button prompts (optional; returns true on success or non-fatal skip).
    std::function<bool(const std::string &game_dir, const JobContext &ctx)>
        prepare_prompts;

    // Removes old compiled library files (<game_dir>/<GAMELIB_NAME> and .id) for Recompile.
    std::function<bool(const std::string &game_dir, std::string &out_err)>
        remove_gamelib;

    // Optional callback invoked on worker thread after completion/cancellation/failure.
    std::function<void(const BuildStateSnapshot &)> on_finished;
};

class BuildWorkflow {
public:
    static constexpr const char *kJobKey = "game_build";

    BuildWorkflow(JobRunner &jobs, BuildBackendHooks hooks);

    // Starts full setup (import from `source_dir` -> compile -> prompts). Returns false if already busy.
    bool start_setup(GameSlot slot, const std::string &source_dir, const std::string &game_dir);

    // Starts compile-only rebuild (e.g. after app update; skips import_files). Returns false if busy.
    bool start_compile_only(GameSlot slot, const std::string &game_dir);

    // Starts clean Recompile: removes only compiled lasgame.* + .id and runs compile_code directly
    // (never re-runs find_game/import_files and always transitions busy=true atomically).
    bool start_recompile(GameSlot slot, const std::string &game_dir);

    // Requests cooperative cancellation of the active build (completed .o files remain reusable).
    void request_cancel();

    // Clears previous failure banner (e.g. when user picks a new folder).
    void clear_error();

    // Thread-safe progress/step updaters called by backend hooks.
    void update_step(BuildStep step, float overall_progress, double build_frac,
                     const std::string &status_line, const std::string &hint_line = "");
    void set_import_flags(bool import_mode, bool copy_skipped);

    bool is_busy() const;
    BuildStateSnapshot snapshot() const;

private:
    bool launch_job(GameSlot slot, const std::string &source_dir, const std::string &game_dir,
                    bool do_import, bool remove_old_lib);

    JobRunner &jobs_;
    BuildBackendHooks hooks_;
    mutable std::mutex mu_;
    BuildStateSnapshot state_;
};

}  // namespace launcher
