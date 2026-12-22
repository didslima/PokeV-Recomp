#include "save_lock.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

static SaveLock g_game_lock;
static bool g_game_held;
static char g_game_root[1024];

static SaveLockResult lock_open(const char *root, bool exclusive, SaveLock *out) {
    char path[1100];
    if ((size_t)snprintf(path, sizeof path, "%s/.lock", root) >= sizeof path) return SAVE_LOCK_NONE;
#ifdef _WIN32
    // (not inheritable: a helper program started meanwhile doesn't keep it)
    HANDLE h = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN, NULL);
    if (h == INVALID_HANDLE_VALUE) return SAVE_LOCK_NONE;
    OVERLAPPED at = {0};
    if (!LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY | (exclusive ? LOCKFILE_EXCLUSIVE_LOCK : 0), 0, 1, 0, &at)) {
        DWORD e = GetLastError();
        CloseHandle(h);
        return e == ERROR_LOCK_VIOLATION || e == ERROR_IO_PENDING ? SAVE_LOCK_BUSY : SAVE_LOCK_NONE;
    }
    out->h = (long long)(intptr_t)h;
#else
    int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return SAVE_LOCK_NONE;
    int r;
    do r = flock(fd, (exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB);
    while (r != 0 && errno == EINTR);
    if (r != 0) {
        int e = errno;
        close(fd);
        return e == EWOULDBLOCK || e == EAGAIN ? SAVE_LOCK_BUSY : SAVE_LOCK_NONE;
    }
    out->h = fd;
#endif
    return SAVE_LOCK_OK;
}

SaveLockResult save_lock_edit(const char *save_root, SaveLock *out) { return lock_open(save_root, true, out); }

void save_lock_release(SaveLock *l) {
#ifdef _WIN32
    HANDLE h = (HANDLE)(intptr_t)l->h;
    OVERLAPPED at = {0};
    UnlockFileEx(h, 0, 1, 0, &at);
    CloseHandle(h);
#else
    flock((int)l->h, LOCK_UN);
    close((int)l->h);
#endif
    l->h = 0;
}

SaveLockResult save_lock_game(const char *save_root, int wait_ms) {
    if (g_game_held) {
        if (!strcmp(g_game_root, save_root)) return SAVE_LOCK_OK;
        save_lock_release(&g_game_lock);
        g_game_held = false;
    }
    SaveLockResult r;
    for (int waited = 0;; waited += 50) {
        r = lock_open(save_root, false, &g_game_lock);
        if (r != SAVE_LOCK_BUSY || waited >= wait_ms) break;
#ifdef _WIN32
        Sleep(50);
#else
        usleep(50 * 1000);
#endif
    }
    if (r == SAVE_LOCK_OK) {
        g_game_held = true;
        snprintf(g_game_root, sizeof g_game_root, "%s", save_root);
    }
    return r;
}
