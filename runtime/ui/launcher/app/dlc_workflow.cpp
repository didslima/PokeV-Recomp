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
    return start_import({DlcTarget{slot, game_dir, packages}}, keys_file);
}

bool DlcWorkflow::start_import(const std::vector<DlcTarget> &targets, const std::string &keys_file) {
    if (targets.empty() || !hooks_.import_packages) return false;
    for (const DlcTarget &t : targets)
        if (t.game_dir.empty() || t.packages.empty()) return false;
    DlcSlotState before[kGameSlotCount];
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.busy) return false;
        for (int i = 0; i < kGameSlotCount; i++) before[i] = state_.slots[i];
        for (const DlcTarget &t : targets) {
            DlcSlotState &s = state_.slots[slot_index(t.slot)];
            s = DlcSlotState{};
            s.packages = t.packages;
        }
        state_.busy = true;
        state_.target_slot = targets[0].slot;
    }

    auto task = [this, targets, keys_file](const JobContext &ctx) -> JobResult {
        std::vector<DlcImportResult> results;
        bool any = false;
        for (const DlcTarget &t : targets) {
            if (!results.empty() && ctx.is_cancelled()) break;
            {
                std::lock_guard<std::mutex> lk(mu_);
                state_.target_slot = t.slot;
            }
            if (!results.empty()) ctx.report_progress(0.0f, "");  // (the bar is this game's)
            results.push_back(import_one(t, keys_file, ctx));
            any |= results.back().ok;
        }
        // What is told: every game that got its DLC, and each different reason of those that didn't, once
        std::vector<std::pair<GameSlot, DlcImportResult>> told;
        for (size_t i = 0; i < targets.size(); i++) {
            DlcImportResult skipped;  // (cancelled before its turn)
            skipped.cancelled = true;
            const DlcImportResult &res = i < results.size() ? results[i] : skipped;
            if (res.not_its_dlc && (any || i > 0)) {
                std::lock_guard<std::mutex> lk(mu_);
                state_.slots[slot_index(targets[i].slot)] = DlcSlotState{};
                continue;
            }
            record_result(targets[i].slot, targets[i].packages, res);
            bool said = i >= results.size();
            for (const auto &o : told) said |= !res.ok && !o.second.ok && o.second.cancelled == res.cancelled && o.second.message == res.message;
            if (!said) told.push_back({targets[i].slot, res});
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            state_.busy = false;
        }
        if (hooks_.on_finished)
            for (const auto &o : told) hooks_.on_finished(o.first, o.second);
        const DlcImportResult &last = results.back();
        return {any, last.cancelled, last.message};
    };

    if (!jobs_.start(kJobKey, std::move(task))) {
        std::lock_guard<std::mutex> lk(mu_);
        state_.busy = false;
        for (int i = 0; i < kGameSlotCount; i++) state_.slots[i] = std::move(before[i]);
        return false;
    }
    return true;
}

DlcImportResult DlcWorkflow::import_one(const DlcTarget &t, const std::string &keys_file, const JobContext &ctx) {
    DlcImportResult res;
    try {
        res = hooks_.import_packages(t.slot, t.game_dir, t.packages, keys_file, ctx);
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
    return res;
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
