// tools/test_pack_check.py: runtime/pack_check.c on a file. <file> <offset> <size (0: the rest)> <max> -> "ok <n>" / "bad <why>"
#include <stdio.h>
#include <stdlib.h>

#include "pack_check.h"

static FILE *g_f;
static bool rd(void *user, void *dst, uint64_t n, uint64_t off) {
    off += *(uint64_t *)user;
#ifdef _WIN32
    return !_fseeki64(g_f, (long long)off, SEEK_SET) && fread(dst, 1, n, g_f) == n;
#else
    return !fseeko(g_f, (off_t)off, SEEK_SET) && fread(dst, 1, n, g_f) == n;
#endif
}
int main(int argc, char **argv) {
    if (argc != 5 || !(g_f = fopen(argv[1], "rb"))) return 2;
    uint64_t off = strtoull(argv[2], NULL, 0), size = strtoull(argv[3], NULL, 0);
    char why[160] = "";
    uint32_t n;
    if (pack_check(rd, &off, size, (uint32_t)atoi(argv[4]), &n, why, sizeof why)) printf("ok %u\n", n);
    else printf("bad %s\n", why);
    return 0;
}
