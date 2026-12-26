#include "notifications.h"

#include <algorithm>

namespace launcher {

uint64_t NotificationCenter::push(ToastKind kind, std::string title, std::string detail, double duration_sec) {
    std::lock_guard<std::mutex> lk(mu_);
    const double dur = std::max(1.5, duration_sec);
    ToastItem item;
    item.id = next_id_++;
    item.kind = kind;
    item.title = std::move(title);
    item.detail = std::move(detail);
    item.remaining_sec = dur;
    item.duration_sec = dur;
    items_.push_back(std::move(item));
    while (items_.size() > kMaxVisible * 2) {
        items_.erase(items_.begin());
    }
    return items_.back().id;
}

void NotificationCenter::tick(double dt_sec, bool paused) {
    if (paused || dt_sec <= 0.0) return;
    std::lock_guard<std::mutex> lk(mu_);
    for (auto &it : items_) it.remaining_sec -= dt_sec;
    items_.erase(std::remove_if(items_.begin(), items_.end(),
                                [](const ToastItem &it) { return it.remaining_sec <= 0.0; }),
                 items_.end());
}

void NotificationCenter::dismiss(uint64_t id) {
    std::lock_guard<std::mutex> lk(mu_);
    items_.erase(std::remove_if(items_.begin(), items_.end(),
                                [id](const ToastItem &it) { return it.id == id; }),
                 items_.end());
}

void NotificationCenter::clear() {
    std::lock_guard<std::mutex> lk(mu_);
    items_.clear();
}

std::vector<ToastItem> NotificationCenter::snapshot() const {
    std::lock_guard<std::mutex> lk(mu_);
    if (items_.size() <= kMaxVisible) return items_;
    return std::vector<ToastItem>(items_.end() - (std::ptrdiff_t)kMaxVisible, items_.end());
}

}  // namespace launcher
