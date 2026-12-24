// The game's pack file (arc/data.trpfs) checked for damage at boot (issue #176). A game imported from a damaged dump, or
// from an update over a base game it wasn't made for, has other data where the packs' file tables should be: the game
// takes a "file size" out of it, asks for exabytes and stops at one of its own checks, which reads as a bug of ours.
// zaimport checks the packages' hashes since then; this is for the games set up before it (and for copied folders).
// The layout (as tools/za/trinity.py reads it): "ONEPACK\0", the offset of a flatbuffer {pack name hashes, pack offsets};
// each pack a flatbuffer {file hashes, files}, a file {?, compression, ?, size, data}. Every offset in it is untrusted.
// Only a sample of the packs is looked at (a few reads each): all 23,589 would be minutes of seeking on a hard disk.
#include "pack_check.h"

#include <stdio.h>
#include <string.h>

typedef struct { PackRead rd; void *user; uint64_t size; } Pk;

// (one compressed or unpacked file: the largest in 4.0.0 is far below this)
#define FILE_MAX (1ull << 31)

static bool get(const Pk *p, uint64_t off, void *to, uint64_t n) {
    return off <= p->size && n <= p->size - off && p->rd(p->user, to, n, off);
}
// field `i` of the flatbuffers table at t: its place (0: not there). false: not a table
static bool field(const Pk *p, uint64_t t, int i, uint64_t *at) {
    int32_t back;
    uint16_t len, o = 0;
    *at = 0;
    if (!get(p, t, &back, 4)) return false;
    int64_t vt = (int64_t)t - back;
    if (vt < 0 || !get(p, (uint64_t)vt, &len, 2) || len < 4 || len > 256 || (len & 1)) return false;
    if (4 + 2 * i + 2 > len) return true;
    if (!get(p, (uint64_t)vt + 4 + 2 * (uint64_t)i, &o, 2)) return false;
    if (o) *at = t + o;
    return true;
}
// the vector field `i` of the table at t: its element count and first element
static bool vec(const Pk *p, uint64_t t, int i, uint32_t width, uint32_t *n, uint64_t *at) {
    uint64_t f;
    uint32_t o;
    if (!field(p, t, i, &f) || !f || !get(p, f, &o, 4) || !get(p, f + o, n, 4)) return false;
    *at = f + o + 4;
    return *at <= p->size && (uint64_t)*n * width <= p->size - *at;
}
static bool table_at(const Pk *p, uint64_t at, uint64_t *t) {
    uint32_t o;
    if (!get(p, at, &o, 4)) return false;
    *t = at + o;
    return true;
}

static bool pack_ok(const Pk *p, uint64_t off) {
    uint64_t t, hashes, files;
    uint32_t nh, nf;
    if (!table_at(p, off, &t) || !vec(p, t, 0, 8, &nh, &hashes) || !vec(p, t, 1, 4, &nf, &files) || nh != nf) return false;
    uint64_t last = 0;
    for (uint32_t i = 0; i < nf && i < 8; i++) {  // (the hashes are sorted: the game searches them by halves)
        uint64_t h, e, f, data, size = 0;
        uint32_t n;
        if (!get(p, hashes + 8ull * i, &h, 8) || (i && h <= last)) return false;
        last = h;
        if (!table_at(p, files + 4ull * i, &e) || !field(p, e, 3, &f) || (f && !get(p, f, &size, 8)) || size > FILE_MAX ||
            !vec(p, e, 4, 1, &n, &data) || n > FILE_MAX) return false;
    }
    return true;
}

bool pack_check(PackRead rd, void *user, uint64_t size, uint32_t max, uint32_t *checked, char *why, size_t nwhy) {
    Pk p = {rd, user, size};
    char magic[8];
    uint64_t root, t, names, offs;
    uint32_t nn, n;
    *checked = 0;
    if (!get(&p, 0, magic, 8) || memcmp(magic, "ONEPACK", 8) || !get(&p, 8, &root, 8) || root >= size ||
        !table_at(&p, root, &t) || !vec(&p, t, 0, 8, &nn, &names) || !vec(&p, t, 1, 8, &n, &offs) || nn != n || !n) {
        snprintf(why, nwhy, "its list of packs can't be read");
        return false;
    }
    uint32_t k = max && max < n ? max : n;
    for (uint32_t i = 0; i < k; i++) {
        uint32_t at = (uint32_t)((uint64_t)i * n / k);
        uint64_t off = 0;
        if (!get(&p, offs + 8ull * at, &off, 8) || !pack_ok(&p, off)) {
            snprintf(why, nwhy, "pack %u of %u, at %#llx, has no valid file table", at, n, (unsigned long long)off);
            return false;
        }
        ++*checked;
    }
    return true;
}
