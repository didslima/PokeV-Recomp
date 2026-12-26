// Safe asynchronous job runner with keyed single-flight slots, cancellation tokens,
// mutex-protected progress snapshots, and deterministic thread joining on shutdown.
// Replaces ad-hoc detached pthread_create calls across the launcher.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace launcher {

enum class JobStatus {
    Idle = 0,
    Running,
    Succeeded,
    Failed,
    Cancelled,
};

struct JobSnapshot {
    uint64_t id = 0;
    std::string key;
    JobStatus status = JobStatus::Idle;
    float progress = -1.0f;  // < 0: indeterminate; 0..1: determinate
    std::string step;
    std::string message;
    bool cancel_requested = false;
};

struct JobResult {
    bool ok = false;
    bool cancelled = false;
    std::string message;
};

class JobContext {
public:
    JobContext(uint64_t id, std::string key, std::shared_ptr<std::atomic<bool>> cancel_flag,
               std::function<void(float, const std::string &)> on_progress)
        : id_(id), key_(std::move(key)), cancel_flag_(std::move(cancel_flag)),
          on_progress_(std::move(on_progress)) {}

    uint64_t id() const { return id_; }
    const std::string &key() const { return key_; }
    bool is_cancelled() const { return cancel_flag_ && cancel_flag_->load(std::memory_order_acquire); }

    void report_progress(float fraction, const std::string &step) const {
        if (on_progress_) on_progress_(fraction, step);
    }

private:
    uint64_t id_;
    std::string key_;
    std::shared_ptr<std::atomic<bool>> cancel_flag_;
    std::function<void(float, const std::string &)> on_progress_;
};

class JobRunner {
public:
    using TaskFn = std::function<JobResult(const JobContext &)>;
    using CompletionFn = std::function<void(const JobSnapshot &)>;

    JobRunner() = default;
    ~JobRunner();

    JobRunner(const JobRunner &) = delete;
    JobRunner &operator=(const JobRunner &) = delete;

    // Launches `task` under `key`. Returns false if a job with the same `key` is already running
    // or if shutdown has begun. Completed threads for `key` are cleanly joined before reuse.
    bool start(const std::string &key, TaskFn task, CompletionFn on_complete = nullptr);

    // Signals cancellation to the active job under `key` (cooperative via JobContext::is_cancelled()).
    void cancel(const std::string &key);

    // Signals cancellation to every active job.
    void cancel_all();

    // True if a job under `key` is currently Running.
    bool is_running(const std::string &key) const;

    // True if any job is currently Running.
    bool any_running() const;

    // Thread-safe copy of the latest snapshot for `key` (status == Idle if never run).
    JobSnapshot snapshot(const std::string &key) const;

    // Blocks until the job under `key` finishes (if running) and joins its thread.
    void wait(const std::string &key);

    // Cancels all running jobs and joins every tracked thread cleanly. Safe to call multiple times.
    void shutdown();

private:
    struct Slot {
        JobSnapshot snap;
        std::shared_ptr<std::atomic<bool>> cancel_flag;
        std::thread thread;
        bool finished = true;
    };

    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::unordered_map<std::string, std::unique_ptr<Slot>> slots_;
    uint64_t next_id_ = 1;
    size_t spawning_count_ = 0;
    bool shutting_down_ = false;
};

}  // namespace launcher
