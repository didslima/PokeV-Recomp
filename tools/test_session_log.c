// runtime/session_log.c on real files in a temporary folder (argv[1]). Run by tools/test_session_log.py.
#include "session_log.h"
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>
#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define mkdir(p, m) _mkdir(p)
#else
#define O_BINARY 0
#endif
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); fails++; } } while (0)
static void put(const char *p, const char *text, size_t pad, time_t t) {
    FILE *f = fopen(p, "wb");
    if (!f) { printf("FAIL cannot write %s\n", p); exit(1); }
    fputs(text, f);
    for (size_t i = 0; i < pad; i++) fputc(i % 64 ? 'x' : '\n', f);
    fclose(f);
    struct utimbuf u = {t, t};
    utime(p, &u);
}
static int count(const char *prefix, int64_t *bytes) {
    DIR *d = opendir("logs/sessions");
    int n = 0;
    if (bytes) *bytes = 0;
    for (struct dirent *e; d && (e = readdir(d));) {
        if (strncmp(e->d_name, prefix, strlen(prefix))) continue;
        char p[400];
        struct stat st;
        snprintf(p, sizeof p, "logs/sessions/%s", e->d_name);
        if (bytes && stat(p, &st) == 0) *bytes += st.st_size;
        n++;
    }
    if (d) closedir(d);
    return n;
}
int main(int argc, char **argv) {
    if (argc != 2 || chdir(argv[1])) return 2;
    CHECK(!slog_keep("logs/play.log", "logs"));  // nothing yet: only the folders
    time_t t = 1800000000;
    for (int i = 0; i < 40; i++) {  // 20 games, 20 starts, in turn
        put("logs/play.log", i & 1 ? "a\n[session] game started\nb\n" : "only the start screen\n", 0, t + i * 60);
        CHECK(slog_keep("logs/play.log", "logs"));
        CHECK(access("logs/play.log", F_OK) != 0);  // moved
    }
    CHECK(count("play-", NULL) == SLOG_GAMES && count("start-", NULL) == SLOG_STARTS);
    put("logs/play.log", "x\n[session] game started\n", 0, t + 39 * 60);  // the same second as another: both stay
    CHECK(slog_keep("logs/play.log", "logs"));
    CHECK(count("play-", NULL) == SLOG_GAMES);
    put("logs/sessions/notes.txt", "mine", 0, 1);  // not ours: never touched
    put("logs/sessions/play-old.log", "a start from an older version\n", 0, t + 9999);
    put("logs/sessions/play-olg.log", "init main (DT_INIT 0, 1 init_array entries)\n", 0, t + 9999);
    slog_prune("logs", 100, 100, SLOG_TOTAL);
    CHECK(access("logs/sessions/start-old.log", F_OK) == 0 && access("logs/sessions/play-olg.log", F_OK) == 0);
    for (int i = 0; i < 5; i++) {
        char p[64];
        snprintf(p, sizeof p, "logs/sessions/play-big%d.log", i);
        put(p, "[session] game started\n", 100000, t + 20000 + i);
    }
    int64_t sum;
    slog_prune("logs", 100, 0, 250000);
    CHECK(count("start-", NULL) == 0);
    count("play-", &sum);
    CHECK(sum <= 250000 && access("logs/sessions/play-big4.log", F_OK) == 0 && access("logs/sessions/play-big3.log", F_OK) == 0);
    slog_prune("logs", 100, 0, 10);
    CHECK(count("play-", NULL) == 1);  // the newest always stays
    CHECK(access("logs/sessions/notes.txt", F_OK) == 0);

    // the size limit: the start and the latest part, whole lines, and lines after it still go to the end
    FILE *f = fopen("big.log", "wb");
    for (int i = 0; i < 20000; i++) fprintf(f, "line %06d\n", i);
    fclose(f);
    int fd = open("big.log", O_RDWR | O_APPEND | O_BINARY);
    CHECK(!slog_trim(fd, 200000, 100000));  // small enough: as it was
    CHECK(slog_trim(fd, 1200, 2405));
    CHECK(write(fd, "after\n", 6) == 6);
    close(fd);
    static char b[8192];
    f = fopen("big.log", "rb");
    size_t n = fread(b, 1, sizeof b - 1, f);
    fclose(f);
    CHECK(n < 3800 && !strncmp(b, "line 000000\n", 12) && strstr(b, "line 000099\n\n[session] "));
    CHECK(strstr(b, "size limit\nline 019800\n") && strstr(b, "line 019999\nafter\n") && !strstr(b, "line 010000"));
    return fails != 0;
}
