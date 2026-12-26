#include "job_runner.h"

#include <vector>

namespace launcher {

JobRunner::~JobRunner() {
    shutdown();
}

bool JobRunner::start(const std::string &key, TaskFn task, CompletionFn on_complete) {
    if (key.empty() || !task) return false;

    std::thread old_thread;
    std::shared_ptr<std::atomic<bool>> cancel_flag;
    uint64_t job_id = 0;

    {
        std::lock_guard<std::mutex> lk(mu_);
        if (shutting_down_) return false;

        auto &slot_ptr = slots_[key];
        if (!slot_ptr) {
            slot_ptr = std::make_unique<Slot>();
        }
        if (!slot_ptr->finished) {
            return false;  // Single-flight: already running for this key
        }
        if (slot_ptr->thread.joinable()) {
            old_thread = std::move(slot_ptr->thread);
        }

        job_id = next_id_++;
        cancel_flag = std::make_shared<std::atomic<bool>>(false);
        slot_ptr->cancel_flag = cancel_flag;
        slot_ptr->finished = false;
        slot_ptr->snap = JobSnapshot{};
        slot_ptr->snap.id = job_id;
        slot_ptr->snap.key = key;
        slot_ptr->snap.status = JobStatus::Running;
        slot_ptr->snap.progress = -1.0f;
        ++spawning_count_;
    }

    if (old_thread.joinable()) old_thread.join();

    // Re-check shutting_down_ after releasing mu_ to join old_thread so a concurrent
    // shutdown() cannot miss a freshly-spawned worker or race on slot->thread.
    auto abort_spawn = [&](const char *reason) {
        {
            std::lock_guard<std::mutex> lk(mu_);
            auto it = slots_.find(key);
            if (it != slots_.end() && it->second->snap.id == job_id) {
                it->second->snap.status = JobStatus::Cancelled;
                if (reason) it->second->snap.message = reason;
                it->second->finished = true;
            }
            if (spawning_count_ > 0) --spawning_count_;
        }
        cv_.notify_all();
    };

    {
        std::lock_guard<std::mutex> lk(mu_);
        if (shutting_down_) {
            auto it = slots_.find(key);
            if (it != slots_.end() && it->second->snap.id == job_id) {
                it->second->snap.status = JobStatus::Cancelled;
                it->second->finished = true;
            }
            if (spawning_count_ > 0) --spawning_count_;
            cv_.notify_all();
            return false;
        }
    }

    std::thread worker;
    try {
        worker = std::thread([this, key, job_id, cancel_flag, task = std::move(task),
                              on_complete = std::move(on_complete)]() mutable {
            auto on_progress = [this, key, job_id](float frac, const std::string &step) {
                std::lock_guard<std::mutex> lk(mu_);
                auto it = slots_.find(key);
                if (it == slots_.end() || it->second->snap.id != job_id) return;
                it->second->snap.progress = frac;
                it->second->snap.step = step;
            };

            JobContext ctx(job_id, key, cancel_flag, on_progress);
            JobResult res{};
            try {
                res = task(ctx);
            } catch (const std::exception &ex) {
                res.ok = false;
                res.cancelled = ctx.is_cancelled();
                res.message = ex.what();
            } catch (...) {
                res.ok = false;
                res.cancelled = ctx.is_cancelled();
                res.message = "Unexpected error in background task";
            }

            JobSnapshot final_snap;
            {
                std::lock_guard<std::mutex> lk(mu_);
                auto it = slots_.find(key);
                if (it != slots_.end() && it->second->snap.id == job_id) {
                    Slot &s = *it->second;
                    if (res.cancelled || (cancel_flag->load(std::memory_order_acquire) && !res.ok)) {
                        s.snap.status = JobStatus::Cancelled;
                    } else if (res.ok) {
                        s.snap.status = JobStatus::Succeeded;
                        if (s.snap.progress >= 0.0f) s.snap.progress = 1.0f;
                    } else {
                        s.snap.status = JobStatus::Failed;
                    }
                    s.snap.message = res.message;
                    s.snap.cancel_requested = cancel_flag->load(std::memory_order_acquire);
                    s.finished = true;
                    final_snap = s.snap;
                }
            }
            cv_.notify_all();
            if (on_complete) on_complete(final_snap);
        });
    } catch (...) {
        abort_spawn("Could not start background thread");
        return false;
    }

    bool need_join = false;
    {
        std::lock_guard<std::mutex> lk(mu_);
        auto it = slots_.find(key);
        if (it != slots_.end() && it->second->snap.id == job_id) {
            it->second->thread = std::move(worker);
            if (shutting_down_ && it->second->cancel_flag) {
                it->second->cancel_flag->store(true, std::memory_order_release);
                it->second->snap.cancel_requested = true;
            }
        } else {
            need_join = true;
        }
        if (spawning_count_ > 0) --spawning_count_;
    }
    cv_.notify_all();
    if (need_join) {
        if (worker.joinable()) worker.join();
        return false;
    }
    return true;
}

void JobRunner::cancel(const std::string &key) {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = slots_.find(key);
    if (it == slots_.end() || it->second->finished) return;
    if (it->second->cancel_flag) it->second->cancel_flag->store(true, std::memory_order_release);
    it->second->snap.cancel_requested = true;
}

void JobRunner::cancel_all() {
    std::lock_guard<std::mutex> lk(mu_);
    for (auto &kv : slots_) {
        if (!kv.second->finished && kv.second->cancel_flag) {
            kv.second->cancel_flag->store(true, std::memory_order_release);
            kv.second->snap.cancel_requested = true;
        }
    }
}

bool JobRunner::is_running(const std::string &key) const {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = slots_.find(key);
    return it != slots_.end() && !it->second->finished;
}

bool JobRunner::any_running() const {
    std::lock_guard<std::mutex> lk(mu_);
    for (const auto &kv : slots_) {
        if (!kv.second->finished) return true;
    }
    return false;
}

JobSnapshot JobRunner::snapshot(const std::string &key) const {
    std::lock_guard<std::mutex> lk(mu_);
    auto it = slots_.find(key);
    if (it == slots_.end()) return {};
    return it->second->snap;
}

void JobRunner::wait(const std::string &key) {
    std::thread to_join;
    {
        std::unique_lock<std::mutex> lk(mu_);
        cv_.wait(lk, [&] {
            if (spawning_count_ > 0) return false;
            auto it = slots_.find(key);
            return it == slots_.end() || it->second->finished;
        });
        auto it = slots_.find(key);
        if (it != slots_.end() && it->second->thread.joinable()) {
            to_join = std::move(it->second->thread);
        }
    }
    if (to_join.joinable()) to_join.join();
}

void JobRunner::shutdown() {
    std::vector<std::thread> threads;
    {
        std::unique_lock<std::mutex> lk(mu_);
        shutting_down_ = true;
        for (auto &kv : slots_) {
            if (!kv.second->finished && kv.second->cancel_flag) {
                kv.second->cancel_flag->store(true, std::memory_order_release);
                kv.second->snap.cancel_requested = true;
            }
        }
        cv_.wait(lk, [&] {
            if (spawning_count_ > 0) return false;
            for (const auto &kv : slots_) {
                if (!kv.second->finished) return false;
            }
            return true;
        });
        for (auto &kv : slots_) {
            if (kv.second->thread.joinable()) threads.push_back(std::move(kv.second->thread));
        }
    }
    for (auto &t : threads) {
        if (t.joinable()) t.join();
    }
}

}  // namespace launcher
