// The log files: see session_log.h. Plain C and the C library only (tools/test_session_log.c builds it alone).
#include "session_log.h"

#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define make_dir(p) _mkdir(p)
#define seek64 _lseeki64
#define cut64(fd, n) (_chsize_s(fd, n) == 0)
#define lock_err() _lock_file(stderr)
#define unlock_err() _unlock_file(stderr)
#define local_time(t, tm) (localtime_s(tm, t) == 0)
#else
#include <unistd.h>
#define make_dir(p) mkdir(p, 0755)
#define seek64 lseek
#define cut64(fd, n) (ftruncate(fd, n) == 0)
#define lock_err() flockfile(stderr)
#define unlock_err() funlockfile(stderr)
#define local_time(t, tm) (localtime_r(t, tm) != NULL)
#endif

#define GAME_MARK "[session] game started"
#define END_MARK "[session] ended"

static char last_kept[160], last_end[96];  // the session before this one: its file, how it ended
static bool watching;
static time_t t_begin;

// What a log says about its session: did the game start (near its beginning), and how it ended (its last 64 KB)
static bool looks_at(const char *path, const char **end) {
    FILE *f = fopen(path, "rb");
    *end = "unknown";
    if (!f) return true;  // (unreadable: counted as a game, the kind kept longer)
    size_t cap = 1 << 20;
    char *b = malloc(cap + 1);
    bool game = true;
    if (b) {
        size_t n = fread(b, 1, cap, f);
        for (size_t i = 0; i < n; i++) if (!b[i]) b[i] = ' ';
        b[n] = 0;
        game = strstr(b, GAME_MARK) || strstr(b, "(DT_INIT ");  // (the second: logs from before the mark)
        if (n == cap && fseek(f, -65536, SEEK_END) == 0) {
            n = fread(b, 1, 65536, f);
            for (size_t i = 0; i < n; i++) if (!b[i]) b[i] = ' ';
            b[n] = 0;
        }
        *end = strstr(b, "FATAL") || strstr(b, "[crash]") ? "in an error"
             : strstr(b, END_MARK) || strstr(b, "window closed") ? "normally" : "without a word (closed by force, or a crash nothing recorded)";
        free(b);
    }
    fclose(f);
    return game;
}

bool slog_keep(const char *live, const char *dir) {
    char sub[1200], to[1400], when[40];
    struct stat st;
    make_dir(dir);
    snprintf(sub, sizeof sub, "%s/sessions", dir);
    make_dir(sub);
    if (stat(live, &st) != 0 || !S_ISREG(st.st_mode) || !st.st_size) return false;
    const char *end;
    bool game = looks_at(live, &end);
    struct tm tm;
    time_t t = st.st_mtime;
    if (!local_time(&t, &tm)) return false;
    strftime(when, sizeof when, "%Y-%m-%d_%H-%M-%S", &tm);
    struct stat other;
    snprintf(to, sizeof to, "%s/%s-%s.log", sub, game ? "play" : "start", when);
    for (int i = 2; stat(to, &other) == 0; i++) {  // (never over another session's)
        if (i > 99) return false;
        snprintf(to, sizeof to, "%s/%s-%s_%d.log", sub, game ? "play" : "start", when, i);
    }
    if (rename(live, to) != 0) return false;  // (Windows: another copy of the game still writes to it)
    snprintf(last_kept, sizeof last_kept, "%s", strrchr(to, '/') + 1);
    snprintf(last_end, sizeof last_end, "%s", end);
    const char *e = getenv("LARECOMP_LOG_SESSIONS");
    int games = e ? atoi(e) : SLOG_GAMES;
    slog_prune(dir, games > 0 ? games : 0, games > 0 ? SLOG_STARTS : 0, SLOG_TOTAL);
    return true;
}

typedef struct { char name[120]; time_t t; int64_t size; bool game; } Kept;
static int newest_first(const void *a, const void *b) {
    const Kept *x = a, *y = b;
    if (x->t != y->t) return x->t < y->t ? 1 : -1;
    return strcmp(y->name, x->name);
}
void slog_prune(const char *dir, int games, int starts, int64_t total) {
    char sub[1200], path[1500], to[1500];
    snprintf(sub, sizeof sub, "%s/sessions", dir);
    DIR *d = opendir(sub);
    if (!d) return;
    Kept *k = NULL;
    size_t n = 0, cap = 0;
    for (struct dirent *e; (e = readdir(d));) {
        size_t len = strlen(e->d_name);
        bool game = !strncmp(e->d_name, "play-", 5);
        if ((!game && strncmp(e->d_name, "start-", 6)) || len < 10 || len >= sizeof k->name || strcmp(e->d_name + len - 4, ".log")) continue;
        struct stat st;
        snprintf(path, sizeof path, "%s/%s", sub, e->d_name);
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        if (n == cap) {
            Kept *more = realloc(k, (cap = cap ? cap * 2 : 32) * sizeof *k);
            if (!more) break;
            k = more;
        }
        memcpy(k[n].name, e->d_name, len + 1);
        k[n].t = st.st_mtime;
        k[n].size = st.st_size;
        k[n++].game = game;
    }
    closedir(d);
    for (size_t i = 0; i < n; i++) {  // (versions before this one named every session play-)
        const char *end;
        snprintf(path, sizeof path, "%s/%s", sub, k[i].name);
        if (!k[i].game || k[i].size > 16384 || looks_at(path, &end)) continue;
        k[i].game = false;
        snprintf(to, sizeof to, "%s/start-%s", sub, k[i].name + 5);
        struct stat st;
        if (stat(to, &st) == 0 || rename(path, to) != 0) continue;
        char was[sizeof k->name];
        memcpy(was, k[i].name, sizeof was);
        snprintf(k[i].name, sizeof k[i].name, "start-%.*s", (int)sizeof k[i].name - 7, was + 5);
    }
    if (n) qsort(k, n, sizeof *k, newest_first);
    int ng = 0, ns = 0;
    int64_t sum = 0;
    for (size_t i = 0; i < n; i++) {
        bool over = k[i].game ? ++ng > games : ++ns > starts;
        if (!over && (!sum || sum + k[i].size <= total)) { sum += k[i].size; continue; }
        snprintf(path, sizeof path, "%s/%s", sub, k[i].name);
        remove(path);
    }
    free(k);
}

static bool io_all(int fd, char *b, int64_t n, bool out) {
    for (int64_t at = 0; at < n;) {
        long k = (long)(out ? write(fd, b + at, (unsigned)(n - at)) : read(fd, b + at, (unsigned)(n - at)));
        if (k <= 0) return false;
        at += k;
    }
    return true;
}
bool slog_trim(int fd, int64_t head, int64_t tail) {
    int64_t size = seek64(fd, 0, SEEK_END);
    if (size <= head + tail) return false;
    char *b = malloc((size_t)tail), note[96];
    bool done = false;
#ifdef _WIN32
    int mode = _setmode(fd, _O_BINARY);  // (the bytes as they are)
#endif
    if (b && seek64(fd, size - tail, SEEK_SET) >= 0 && io_all(fd, b, tail, false)) {
        char *nl = memchr(b, '\n', (size_t)tail);
        int64_t skip = nl ? nl + 1 - b : 0;
        int64_t gone = size - head - tail + skip;
        int m = snprintf(note, sizeof note, "\n[session] %lld KB left out here: the log reached its size limit\n", (long long)(gone >> 10));
        if (cut64(fd, head)) {
            seek64(fd, 0, SEEK_END);
            done = io_all(fd, note, m, true) && io_all(fd, b + skip, tail - skip, true);
        }
    }
    seek64(fd, 0, SEEK_END);
#ifdef _WIN32
    if (mode != -1) _setmode(fd, mode);
#endif
    free(b);
    return done;
}

// Every 2 s: the size limit, and a line with the time at most every 10 s, only after something was logged - so any line
// can be placed in time without a time on each. Its own thread: nothing that draws or runs the game waits for a disk
static void *watch(void *arg) {
    (void)arg;
    const char *e = getenv("LARECOMP_LOG_MAX_MB");
    int64_t max = e ? (int64_t)atoi(e) << 20 : SLOG_MAX, seen = 0;
    if (max > 0 && max < 2 * (SLOG_HEAD + SLOG_TAIL)) max = 2 * (SLOG_HEAD + SLOG_TAIL);
    time_t marked = t_begin;
    int fd = fileno(stderr);
    for (;;) {
        struct timespec ts = {2, 0};
        nanosleep(&ts, NULL);
        struct stat st;
        if (fstat(fd, &st) != 0) continue;
        if (max > 0 && st.st_size > max) {
            lock_err();
            slog_trim(fd, SLOG_HEAD, SLOG_TAIL);
            unlock_err();
            seen = 0;
        }
        time_t now = time(NULL);
        struct tm tm;
        if (st.st_size == seen || now - marked < 10 || !local_time(&now, &tm)) continue;
        marked = now;
        char w[16], line[64];
        strftime(w, sizeof w, "%H:%M:%S", &tm);
        int n = snprintf(line, sizeof line, "[clock] %s, %lld s\n", w, (long long)(now - t_begin));
        fwrite(line, 1, (size_t)n, stderr);
        seen = fstat(fd, &st) == 0 ? (int64_t)st.st_size : 0;
    }
    return NULL;
}

void slog_watch(void) { watching = true; }
static void at_exit(void) { slog_end("the program closed"); }
void slog_begin(void) {
    t_begin = time(NULL);
    struct tm tm;
    char when[40] = "?";
    if (local_time(&t_begin, &tm)) strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", &tm);
    fprintf(stderr, "[session] started %s\n", when);
    if (last_kept[0]) fprintf(stderr, "[session] the one before is logs/sessions/%s; it ended %s\n", last_kept, last_end);
    atexit(at_exit);
    if (!watching) return;  // (a terminal, a pipe: not ours to cut)
    pthread_t th;
    if (!pthread_create(&th, NULL, watch, NULL)) pthread_detach(th);
}
void slog_game(void) { fputs(GAME_MARK "\n", stderr); }
void slog_end(const char *why) {
    static _Atomic bool said;
    if (!t_begin || atomic_exchange(&said, true)) return;
    fprintf(stderr, END_MARK ": %s, after %lld s\n", why, (long long)(time(NULL) - t_begin));
}
