// Issue #191: far too bright flares on RADV's Radeon RX 7000 and 9000 (seen on an RX 7800 XT and an RX 9070 XT, Mesa
// 26.3.2). The fragment shader of Scarlet / Violet's local lights discards the pixels out of a light's reach first
// and works out the light's strength after, with branches. For those GPUs the driver's compiler puts back, after such a
// branch, the mask of running pixels it saved before the discard: the discarded ones run on with whatever their
// registers hold, and are drawn. Of 819 of the game's shaders with a discard, compiled for GFX1201, NAVI31 and RAPHAEL
// with that Mesa, this is the only one the first two get and the last doesn't. So its discard is kept in a flag and done
// at the end of main, where no mask is put back: right for all three (and the same picture: it writes no memory).
// Included by exec.c, and by tools/test_late_discard.py. LARECOMP_LATE_DISCARD=0: off; 1: with any driver.
#define LIGHT_FS_HASH 0x495e27f1801a04c3ull  // (FNV-1a of 0x200 bytes from the program header: as F9's draw lists)

static bool late_discard_is_light(const uint8_t *code, size_t size) {  // code: with the 0x30-byte NVN header
    if (!code || size < 0x230) return false;
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < 0x200; i++) h = (h ^ code[0x30 + i]) * 0x100000001B3ull;
    return h == LIGHT_FS_HASH;
}

// The GLSL with its one discard moved to the end of main (malloc'd), or NULL: not of the expected form, or it writes memory
static char *late_discard(const char *s) {
    static const char mn[] = "void main() {\n", dc[] = "discard;", decl[] = "  bool killed = false;  // (late_discard.h)\n",
                      set[] = "killed = true;", tail[] = "  if (killed) discard;\n";
    const char *m = strstr(s, mn), *d = m ? strstr(m, dc) : NULL, *e = strrchr(s, '}');
    if (!d || !e || e < d || strstr(d + 1, dc) || strstr(s, "imageStore") || strstr(s, "imageAtomic") || strstr(s, "atomicAdd")) return NULL;
    const char *b = m + sizeof mn - 1, *d2 = d + sizeof dc - 1;
    size_t n = strlen(s) + sizeof decl + sizeof set + sizeof tail;
    char *o = (char *)malloc(n);
    if (o) snprintf(o, n, "%.*s%s%.*s%s%.*s%s%s", (int)(b - s), s, decl, (int)(d - b), b, set, (int)(e - d2), d2, tail, e);
    return o;
}
