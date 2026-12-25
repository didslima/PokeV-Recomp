#include "file_size_cache.h"

#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cwchar>
#include <windows.h>
#include <winioctl.h>
#else
#include <cerrno>
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace launcher {

namespace {

#ifdef _WIN32
std::wstring utf8_to_wide(const std::string &s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), (int)s.size(), out.data(), n);
    return out;
}

std::wstring normalize_win_extended(const std::wstring &path) {
    if (path.empty()) return {};
    std::wstring p = path;
    for (wchar_t &c : p) {
        if (c == L'/') c = L'\\';
    }
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    DWORD need = GetFullPathNameW(p.c_str(), 0, nullptr, nullptr);
    if (need > 0) {
        std::wstring full(need, L'\0');
        DWORD got = GetFullPathNameW(p.c_str(), need, full.data(), nullptr);
        if (got > 0 && got < need) {
            full.resize(got);
            p = std::move(full);
        }
    }
    if (p.rfind(L"\\\\?\\", 0) == 0) return p;
    if (p.rfind(L"\\\\", 0) == 0) return L"\\\\?\\UNC\\" + p.substr(2);
    return L"\\\\?\\" + p;
}
#endif

}  // namespace

FileSizeCache::FileSizeCache() : scanner_(scan_directory_bytes) {}

FileSizeCache::FileSizeCache(ScanFn custom_scanner)
    : scanner_(custom_scanner ? std::move(custom_scanner) : ScanFn(scan_directory_bytes)) {}

FileSizeCache::~FileSizeCache() {
    stop();
}

void FileSizeCache::invalidate_locked() {
    generation_.fetch_add(1, std::memory_order_acq_rel);
    value_ = {State::Idle, 0};
    queued_ = false;
}

void FileSizeCache::reset(const std::string &root) {
    std::lock_guard<std::mutex> lk(mu_);
    // Allow re-use after stop() (e.g. in-place "Quit to Start Screen" reboot).
    if (stopping_ && !started_) stopping_ = false;
    if (root_ == root && value_.state != State::Idle) return;
    root_ = root;
    wanted_ = false;
    invalidate_locked();
    cv_.notify_one();
}

void FileSizeCache::invalidate() {
    std::lock_guard<std::mutex> lk(mu_);
    if (stopping_ && !started_) stopping_ = false;
    wanted_ = false;
    invalidate_locked();
    cv_.notify_one();
}

void FileSizeCache::set_suspended(bool suspended) {
    std::lock_guard<std::mutex> lk(mu_);
    if (suspended_ == suspended) return;
    suspended_ = suspended;
    if (suspended_) {
        wanted_ = false;
        invalidate_locked();
    }
    cv_.notify_one();
}

FileSizeCache::Value FileSizeCache::get() {
    std::lock_guard<std::mutex> lk(mu_);
    if (root_.empty() || stopping_) return {State::Idle, 0};
    if (suspended_) return {State::Pending, 0};
    if (value_.state == State::Ready || value_.state == State::Unavailable) return value_;

    wanted_ = true;
    value_ = {State::Pending, 0};
    if (!started_) {
        try {
            worker_ = std::thread(&FileSizeCache::worker_loop, this);
            started_ = true;
        } catch (...) {
            value_ = {State::Unavailable, 0};
            return value_;
        }
    }
    if (!queued_) {
        queued_ = true;
        cv_.notify_one();
    }
    return value_;
}

void FileSizeCache::stop() {
    std::thread to_join;
    {
        std::lock_guard<std::mutex> lk(mu_);
        stopping_ = true;
        wanted_ = false;
        invalidate_locked();
        cv_.notify_all();
        if (started_ && worker_.joinable()) {
            to_join = std::move(worker_);
        }
        started_ = false;
    }
    if (to_join.joinable()) to_join.join();
}

void FileSizeCache::worker_loop() {
    for (;;) {
        std::string target_root;
        uint64_t my_gen = 0;
        {
            std::unique_lock<std::mutex> lk(mu_);
            cv_.wait(lk, [&] {
                return stopping_ || (queued_ && wanted_ && !suspended_ && !root_.empty());
            });
            if (stopping_) return;
            target_root = root_;
            my_gen = generation_.load(std::memory_order_acquire);
            queued_ = false;
        }

        uint64_t bytes = 0;
        auto is_cancelled = [this, my_gen]() -> bool {
            return generation_.load(std::memory_order_acquire) != my_gen;
        };
        bool ok = false;
        try {
            ok = scanner_(target_root, is_cancelled, bytes);
        } catch (...) {
            ok = false;
        }

        std::lock_guard<std::mutex> lk(mu_);
        if (stopping_) return;
        if (generation_.load(std::memory_order_acquire) != my_gen || suspended_) {
            // Stale result from before reset/invalidate/suspend: discard silently.
            continue;
        }
        value_ = ok ? Value{State::Ready, bytes} : Value{State::Unavailable, 0};
    }
}

bool FileSizeCache::scan_directory_bytes(const std::string &root,
                                         const std::function<bool()> &is_cancelled,
                                         uint64_t &out_bytes) {
    out_bytes = 0;
    if (root.empty()) return false;
    if (is_cancelled && is_cancelled()) return false;

#ifdef _WIN32
    std::wstring wroot = normalize_win_extended(utf8_to_wide(root));
    if (wroot.empty()) return false;
    // Dereference a top-level file/directory symlink or junction via CreateFileW without
    // FILE_FLAG_OPEN_REPARSE_POINT (matching POSIX stat(): broken symlinks fail cleanly,
    // valid file symlinks report target size, and valid dir symlinks/junctions are traversed
    // while all descendant name-surrogate reparse points are still skipped below).
    HANDLE rh = CreateFileW(wroot.c_str(), FILE_READ_ATTRIBUTES,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (rh == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION info{};
    const BOOL got_info = GetFileInformationByHandle(rh, &info);
    CloseHandle(rh);
    if (!got_info) return false;
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
        out_bytes = ((uint64_t)info.nFileSizeHigh << 32) | (uint64_t)info.nFileSizeLow;
        return true;
    }

    const std::wstring top_root = wroot;
    std::vector<std::wstring> stack;
    stack.push_back(std::move(wroot));
    while (!stack.empty()) {
        if (is_cancelled && is_cancelled()) return false;
        std::wstring dir = std::move(stack.back());
        stack.pop_back();

        std::wstring pattern = dir;
        if (!pattern.empty() && pattern.back() != L'\\') pattern.push_back(L'\\');
        pattern.push_back(L'*');

        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
        if (h == INVALID_HANDLE_VALUE) {
            DWORD err = GetLastError();
            if (err == ERROR_FILE_NOT_FOUND) continue;
            if (dir != top_root &&
                (err == ERROR_PATH_NOT_FOUND || err == ERROR_ACCESS_DENIED)) {
                continue;
            }
            return false;
        }
        do {
            if (is_cancelled && is_cancelled()) {
                FindClose(h);
                return false;
            }
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
                IsReparseTagNameSurrogate(fd.dwReserved0)) {
                continue;
            }
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                std::wstring child = dir;
                if (!child.empty() && child.back() != L'\\') child.push_back(L'\\');
                child += fd.cFileName;
                stack.push_back(std::move(child));
            } else {
                out_bytes += ((uint64_t)fd.nFileSizeHigh << 32) | (uint64_t)fd.nFileSizeLow;
            }
        } while (FindNextFileW(h, &fd));
        DWORD last = GetLastError();
        FindClose(h);
        if (last != ERROR_NO_MORE_FILES) return false;
    }
    return true;
#else
    // Resolve a top-level symlinked root (e.g. Violet's extracted/ symlinked to a shared folder),
    // while keeping lstat() + S_ISLNK() skip on every descendant entry to prevent symlink loops.
    struct stat root_st{};
    if (stat(root.c_str(), &root_st) != 0) return false;
    if (!S_ISDIR(root_st.st_mode)) {
        if (S_ISREG(root_st.st_mode)) out_bytes = (uint64_t)root_st.st_size;
        return true;
    }

    std::vector<std::string> stack;
    stack.push_back(root);
    while (!stack.empty()) {
        if (is_cancelled && is_cancelled()) return false;
        std::string dir = std::move(stack.back());
        stack.pop_back();

        DIR *d = opendir(dir.c_str());
        if (!d) {
            if (dir != root && (errno == ENOENT || errno == EACCES || errno == EPERM)) {
                continue;
            }
            return false;
        }
        while (struct dirent *e = readdir(d)) {
            if (is_cancelled && is_cancelled()) {
                closedir(d);
                return false;
            }
            if (e->d_name[0] == '.' && (e->d_name[1] == '\0' || (e->d_name[1] == '.' && e->d_name[2] == '\0'))) {
                continue;
            }
            std::string child = dir;
            if (!child.empty() && child.back() != '/') child.push_back('/');
            child += e->d_name;

            struct stat st{};
            if (lstat(child.c_str(), &st) != 0) {
                // Skip transient vanished or permission-denied child entries instead of aborting the whole scan.
                if (errno == ENOENT || errno == EACCES || errno == EPERM) continue;
                closedir(d);
                return false;
            }
            if (S_ISLNK(st.st_mode)) continue;  // Never follow symlinks
            if (S_ISDIR(st.st_mode)) {
                stack.push_back(std::move(child));
            } else if (S_ISREG(st.st_mode)) {
                out_bytes += (uint64_t)st.st_size;
            }
        }
        closedir(d);
    }
    return true;
#endif
}

}  // namespace launcher
