#include "build_workflow.h"

#include <algorithm>

namespace launcher {

BuildWorkflow::BuildWorkflow(JobRunner &jobs, BuildBackendHooks hooks)
    : jobs_(jobs), hooks_(std::move(hooks)) {}

bool BuildWorkflow::start_setup(GameSlot slot, const std::string &source_dir, const std::string &game_dir) {
    if (source_dir.empty() || game_dir.empty()) return false;
    return launch_job(slot, source_dir, game_dir, true, false);
}

bool BuildWorkflow::start_compile_only(GameSlot slot, const std::string &game_dir) {
    if (game_dir.empty()) return false;
    return launch_job(slot, "", game_dir, false, false);
}

bool BuildWorkflow::start_recompile(GameSlot slot, const std::string &game_dir) {
    if (game_dir.empty()) return false;
    return launch_job(slot, "", game_dir, false, true);
}

bool BuildWorkflow::launch_job(GameSlot slot, const std::string &source_dir, const std::string &game_dir,
                               bool do_import, bool remove_old_lib) {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.busy) return false;
        state_ = BuildStateSnapshot{};
        state_.busy = true;
        state_.target_slot = slot;
        state_.step = do_import ? BuildStep::ReadingFiles : BuildStep::CompilingCode;
        state_.copy_skipped = !do_import;
        state_.progress = 0.0f;
        state_.build_frac = do_import ? -1.0 : 0.0;
        state_.status_line = do_import ? "Reading your game files" : "Compiling the game's code";
    }

    auto task = [this, source_dir, game_dir, do_import, remove_old_lib](const JobContext &ctx) -> JobResult {
        auto finish_fail = [&](SetupFailure code, const std::string &detail) -> JobResult {
            BuildStateSnapshot snap;
            {
                std::lock_guard<std::mutex> lk(mu_);
                state_.busy = false;
                state_.failed = true;
                state_.cancelled = false;
                state_.failure_code = code;
                state_.failure_detail = detail;
                state_.status_line = detail.empty() ? "Setup failed" : detail;
                snap = state_;
            }
            if (hooks_.on_finished) hooks_.on_finished(snap);
            return {false, false, detail};
        };

        auto finish_cancelled = [&]() -> JobResult {
            BuildStateSnapshot snap;
            {
                std::lock_guard<std::mutex> lk(mu_);
                state_.busy = false;
                state_.failed = false;
                state_.cancelled = true;
                state_.cancel_requested = true;
                state_.failure_code = SetupFailure::None;
                state_.status_line = "Compilation cancelled.";
                snap = state_;
            }
            if (hooks_.on_finished) hooks_.on_finished(snap);
            return {false, true, "Compilation cancelled."};
        };

        if (remove_old_lib && hooks_.remove_gamelib) {
            std::string rm_err;
            if (!hooks_.remove_gamelib(game_dir, rm_err)) {
                return finish_fail(SetupFailure::CompileFailed, rm_err);
            }
        }

        if (do_import) {
            if (ctx.is_cancelled()) return finish_cancelled();
            if (!hooks_.import_files) {
                return finish_fail(SetupFailure::ImportFailed, "Import handler not configured");
            }
            SetupFailure fail = SetupFailure::None;
            std::string detail;
            if (!hooks_.import_files(source_dir, game_dir, ctx, fail, detail)) {
                if (ctx.is_cancelled()) return finish_cancelled();
                return finish_fail(fail == SetupFailure::None ? SetupFailure::ImportFailed : fail, detail);
            }
        }

        if (ctx.is_cancelled()) return finish_cancelled();

        update_step(BuildStep::CompilingCode, do_import ? 0.20f : 0.0f, 0.0, "Compiling the game's code");
        if (!hooks_.compile_code) {
            return finish_fail(SetupFailure::CompileFailed, "Compile handler not configured");
        }
        {
            SetupFailure fail = SetupFailure::None;
            std::string detail;
            if (!hooks_.compile_code(game_dir, ctx, fail, detail)) {
                if (ctx.is_cancelled()) return finish_cancelled();
                return finish_fail(fail == SetupFailure::None ? SetupFailure::CompileFailed : fail, detail);
            }
        }

        if (ctx.is_cancelled()) return finish_cancelled();

        if (hooks_.prepare_prompts) {
            update_step(BuildStep::PreparingPrompts, 0.96f, 1.0, "Drawing the button icons");
            hooks_.prepare_prompts(game_dir, ctx);
        }

        BuildStateSnapshot snap;
        {
            std::lock_guard<std::mutex> lk(mu_);
            state_.busy = false;
            state_.failed = false;
            state_.cancelled = false;
            state_.step = BuildStep::Idle;
            state_.progress = 1.0f;
            state_.build_frac = 1.0;
            state_.status_line = "Game files ready.";
            snap = state_;
        }
        if (hooks_.on_finished) hooks_.on_finished(snap);
        return {true, false, "Game files ready."};
    };

    if (!jobs_.start(kJobKey, std::move(task))) {
        std::lock_guard<std::mutex> lk(mu_);
        state_.busy = false;
        return false;
    }
    return true;
}

void BuildWorkflow::request_cancel() {
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (!state_.busy) return;
        state_.cancel_requested = true;
    }
    jobs_.cancel(kJobKey);
}

void BuildWorkflow::clear_error() {
    std::lock_guard<std::mutex> lk(mu_);
    state_.failed = false;
    state_.cancelled = false;
    state_.failure_code = SetupFailure::None;
    state_.failure_detail.clear();
}

void BuildWorkflow::update_step(BuildStep step, float overall_progress, double build_frac,
                                const std::string &status_line, const std::string &hint_line) {
    std::lock_guard<std::mutex> lk(mu_);
    // Guard against UI-thread polling overwriting a terminal Idle/Failed/Cancelled snapshot
    // if the worker finished between is_busy() and update_step().
    if (!state_.busy) return;
    state_.step = step;
    state_.progress = std::clamp(overall_progress, 0.0f, 1.0f);
    state_.build_frac = build_frac;
    state_.status_line = status_line;
    if (!hint_line.empty()) state_.hint_line = hint_line;
}

void BuildWorkflow::set_import_flags(bool import_mode, bool copy_skipped) {
    std::lock_guard<std::mutex> lk(mu_);
    state_.import_mode = import_mode;
    state_.copy_skipped = copy_skipped;
}

bool BuildWorkflow::is_busy() const {
    std::lock_guard<std::mutex> lk(mu_);
    return state_.busy;
}

BuildStateSnapshot BuildWorkflow::snapshot() const {
    std::lock_guard<std::mutex> lk(mu_);
    return state_;
}

}  // namespace launcher
