// macOS / Linux session log (included by macos.c and linux.c): lasrecomp.log in the data folder is always the latest
// run, and logs/play.log the same file under the name every system has. A new start moves the previous one into
// logs/sessions/ (session_log.h). Moving instead of truncating also means a copy still running or quitting keeps
// writing to its own (moved) file. Processes started by this one (the start screen re-executing itself for the game)
// get LASRECOMP_LOG_APPEND and append to the same log.
#pragma once
#include <dirent.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../session_log.h"

// (up to v0.22.1 the older runs were lasrecomp-backup-*.log beside it: into the same folder, once)
static void session_log_old_backups(const char *dir, const char *logs) {
    DIR *d = opendir(dir);
    if (!d) return;
    char path[1400];
    for (struct dirent *e; (e = readdir(d));) {
        size_t len = strlen(e->d_name);
        if (strncmp(e->d_name, "lasrecomp-backup-", 17) || strcmp(e->d_name + len - 4, ".log")) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        slog_keep(path, logs);
    }
    closedir(d);
}

// stdout / stderr -> <dir>/lasrecomp.log (path_out: its path, emptied on failure).
static void session_log_open(const char *dir, char *path_out, size_t n) {
    snprintf(path_out, n, "%s/lasrecomp.log", dir);
    bool append = getenv("LASRECOMP_LOG_APPEND") != NULL;
    if (!append) {
        char logs[1100], play[1200];
        snprintf(logs, sizeof logs, "%s/logs", dir);
        snprintf(play, sizeof play, "%s/play.log", logs);
        session_log_old_backups(dir, logs);
        slog_keep(path_out, logs);
        unlink(play);  // (its other name: the file itself is in sessions/ now)
        FILE *f = fopen(path_out, "a");
        if (f) fclose(f);
        if (link(path_out, play) != 0) symlink("../lasrecomp.log", play);  // (a disk without hard links)
    }
    if (!freopen(path_out, "a+", stderr)) { path_out[0] = 0; return; }  // (readable: slog_trim)
    slog_watch();
    setvbuf(stderr, NULL, _IONBF, 0);
    dup2(STDERR_FILENO, STDOUT_FILENO);
    setenv("LASRECOMP_LOG_APPEND", "1", 1);
    // (a first line: an empty log then means writing failed - e.g. a full disk - not another start; its pid names
    // the backup later)
    time_t now = time(NULL);
    char when[64];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&now));
    fprintf(stderr, "[log] %s, pid %d%s\n", when, (int)getpid(), append ? " (restarted)" : "");
}

// The open-file limit: a macOS app starts with 256 (Linux usually 1024). Raised toward the hard limit (at most
// 10240, macOS's OPEN_MAX) so a long session never runs out - running out fails saves ("could not be saved") and
// game file reads. Called first thing (plat_init), after the log is set up.
#include <errno.h>
#include <sys/resource.h>
static void raise_open_file_limit(void) {
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl)) {
        fprintf(stderr, "[fd] open-file limit unknown (%s)\n", strerror(errno));
        return;
    }
    rlim_t before = rl.rlim_cur, want = 10240;
    if (rl.rlim_max != RLIM_INFINITY && rl.rlim_max < want) want = rl.rlim_max;
    if (before != RLIM_INFINITY && before < want) {
        rl.rlim_cur = want;
        if (setrlimit(RLIMIT_NOFILE, &rl)) {
            fprintf(stderr, "[fd] open-file limit %llu, could not raise it to %llu (%s)\n", (unsigned long long)before,
                    (unsigned long long)want, strerror(errno));
            return;
        }
    }
    getrlimit(RLIMIT_NOFILE, &rl);
    char hard[32] = "unlimited";
    if (rl.rlim_max != RLIM_INFINITY) snprintf(hard, sizeof hard, "%llu", (unsigned long long)rl.rlim_max);
    fprintf(stderr, "[fd] open-file limit %llu (was %llu, hard limit %s)\n", (unsigned long long)rl.rlim_cur,
            (unsigned long long)before, hard);
}
