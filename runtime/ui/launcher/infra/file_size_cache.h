// Lazy asynchronous directory size cache with atomic generation counter & cancellation.
// Inspired by SavageWindRecomp's FileSizeCache (MIT), cleanly written in standard C++17 with
// Windows UTF-16 extended-length path support and POSIX non-following lstat traversal.
// Eliminates per-frame recursive disk walks on the UI thread.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

namespace launcher {

class FileSizeCache {
public:
    enum class State {
        Idle = 0,
        Pending,
        Ready,
        Unavailable,
    };

    struct Value {
        State state = State::Idle;
        uint64_t bytes = 0;
    };

    // Optional custom scanner hook (primarily for deterministic unit testing).
    // Signature: bool scan(const std::string &root, const std::function<bool()> &is_cancelled, uint64_t &out_bytes)
    using ScanFn = std::function<bool(const std::string &, const std::function<bool()> &, uint64_t &)>;

    FileSizeCache();
    explicit FileSizeCache(ScanFn custom_scanner);
    ~FileSizeCache();

    FileSizeCache(const FileSizeCache &) = delete;
    FileSizeCache &operator=(const FileSizeCache &) = delete;

    // Sets or switches the directory root being measured; cancels any in-flight scan for the old root.
    void reset(const std::string &root);

    // Invalidates any cached result and cancels any in-flight scan (next get() triggers a fresh scan).
    void invalidate();

    // Suspends scanning (e.g. while setup/recompilation is mutating the directory) and clears results.
    void set_suspended(bool suspended);

    // Non-blocking poll from UI thread. Starts the lazy background scan if idle & not suspended.
    Value get();

    // Cancels any in-flight scan and joins the background worker cleanly. Safe to call multiple times.
    void stop();

    // Default cross-platform recursive logical file-size scanner (skips symlinks/reparse points,
    // supports Windows UTF-16 paths and >4 GiB totals). Returns false if cancelled or root unreadable.
    static bool scan_directory_bytes(const std::string &root,
                                     const std::function<bool()> &is_cancelled,
                                     uint64_t &out_bytes);

private:
    void worker_loop();
    void invalidate_locked();

    ScanFn scanner_;
    mutable std::mutex mu_;
    std::condition_variable cv_;
    std::thread worker_;
    std::atomic<uint64_t> generation_{0};

    std::string root_;
    Value value_{};
    bool started_ = false;
    bool stopping_ = false;
    bool suspended_ = false;
    bool wanted_ = false;
    bool queued_ = false;
};

}  // namespace launcher
