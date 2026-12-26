// Thread-safe non-blocking notification / toast queue for the launcher UI.
// Rule: Success toasts may only be pushed after the underlying backend operation returns verified success.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace launcher {

enum class ToastKind {
    Info = 0,
    Success,
    Warning,
    Error,
};

struct ToastItem {
    uint64_t id = 0;
    ToastKind kind = ToastKind::Info;
    std::string title;
    std::string detail;
    double remaining_sec = 5.0;
    double duration_sec = 5.0;
};

class NotificationCenter {
public:
    static constexpr size_t kMaxVisible = 3;

    // Enqueues a toast from any thread. Returns its unique ID.
    uint64_t push(ToastKind kind, std::string title, std::string detail = "", double duration_sec = 5.0);

    // Advances timers by `dt_sec` (skipped while `paused` is true, e.g. mouse hovering toast stack).
    void tick(double dt_sec, bool paused = false);

    // Dismisses a single toast by ID.
    void dismiss(uint64_t id);

    // Clears all active toasts.
    void clear();

    // Thread-safe snapshot of currently active toasts (oldest-to-newest, capped to kMaxVisible).
    std::vector<ToastItem> snapshot() const;

private:
    mutable std::mutex mu_;
    std::vector<ToastItem> items_;
    uint64_t next_id_ = 1;
};

}  // namespace launcher
