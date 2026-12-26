#include "dlc_workflow.h"

extern "C" {
#include "log_private.h"
}

#include <exception>
#include <utility>

namespace launcher {

DlcWorkflow::DlcWorkflow(JobRunner &jobs, DlcBackendHooks hooks) : jobs_(jobs), hooks_(std::move(hooks)) {}

bool DlcWorkflow::start_import(GameSlot slot, const std::string &game_dir, const std::vector<std::string> &packages,
                               const std::string &keys_file) {
    if (game_dir.empty() || packages.empty() || !hooks_.import_packages) return false;
    DlcSlotState before;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.busy) return false;
        DlcSlotState &s = state_.slots[slot_index(slot)];
        before = s;
        s = DlcSlotState{};
        s.packages = packages;
        state_.busy = true;
        state_.target_slot = slot;
    }

    auto task = [this, slot, game_dir, packages, keys_file](const JobContext &ctx) -> JobResult {
        DlcImportResult res;
        try {
            res = hooks_.import_packages(slot, game_dir, packages, keys_file, ctx);
        } catch (const std::exception &ex) {
            log_err("[launcher] DLC import failed: %s\n", ex.what());
            res = DlcImportResult{};
            res.message = "The DLC couldn't be added.";
        } catch (...) {
            log_err("[launcher] DLC import failed: unknown error\n");
            res = DlcImportResult{};
            res.message = "The DLC couldn't be added.";
        }
        if (!res.ok && ctx.is_cancelled()) res.cancelled = true;
        finish(slot, res);
        return {res.ok, res.cancelled, res.message};
    };

    if (!jobs_.start(kJobKey, std::move(task))) {
        std::lock_guard<std::mutex> lk(mu_);
        state_.busy = false;
        state_.slots[slot_index(slot)] = std::move(before);
        return false;
    }
    return true;
}

void DlcWorkflow::record_result(GameSlot slot, const std::vector<std::string> &packages, const DlcImportResult &res) {
    std::lock_guard<std::mutex> lk(mu_);
    DlcSlotState &s = state_.slots[slot_index(slot)];
    s = DlcSlotState{};
    if (res.ok || res.cancelled) return;
    s.failed = true;
    s.needs_keys = res.needs_keys;
    s.message = res.message.empty() ? "The DLC couldn't be added." : res.message;
    s.packages = packages;
}

void DlcWorkflow::clear_result(GameSlot slot) {
    std::lock_guard<std::mutex> lk(mu_);
    if (!state_.busy) state_.slots[slot_index(slot)] = DlcSlotState{};
}

void DlcWorkflow::finish(GameSlot slot, const DlcImportResult &res) {
    std::vector<std::string> packages = snapshot().slots[slot_index(slot)].packages;
    record_result(slot, packages, res);
    {
        std::lock_guard<std::mutex> lk(mu_);
        state_.busy = false;
    }
    if (hooks_.on_finished) hooks_.on_finished(slot, res);
}

void DlcWorkflow::request_cancel() {
    jobs_.cancel(kJobKey);
}

bool DlcWorkflow::is_busy() const {
    std::lock_guard<std::mutex> lk(mu_);
    return state_.busy;
}

DlcSnapshot DlcWorkflow::snapshot() const {
    DlcSnapshot s;
    {
        std::lock_guard<std::mutex> lk(mu_);
        s = state_;
    }
    if (s.busy) {
        const JobSnapshot j = jobs_.snapshot(kJobKey);
        s.cancel_requested = j.cancel_requested;
        s.progress = j.progress;
    }
    return s;
}

}  // namespace launcher
