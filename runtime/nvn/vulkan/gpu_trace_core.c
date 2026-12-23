// The GPU trace's decisions and text, without Vulkan or threads: see gpu_trace.h (tools/test_gpu_trace.c builds it alone).
#include "gpu_trace.h"

#include <stdio.h>

int gt_window(const GtEntry *ring, uint64_t count, uint64_t cb, uint64_t lo, uint64_t hi, int before, int after,
              uint64_t *out, int max) {
    uint64_t oldest = count > GT_N ? count - GT_N + 1 : 1;
    if (!lo || lo > count || hi < lo) return 0;
    if (hi > count) hi = count;
#define E(k) (&ring[((k) - 1) & (GT_N - 1)])
    uint64_t from = lo < oldest ? oldest : lo;
    for (int left = before; from > oldest && left > 0;) {
        from--;
        if (E(from)->seq != E(lo)->seq) { from++; break; }  // (the buffer's earlier use)
        if (E(from)->name && E(from)->cb == cb) left--;
    }
    uint64_t to = hi;
    for (int left = after; to < count && left > 0;) {
        to++;
        if (E(to)->name && E(to)->cb == cb) left--;
    }
    // (the ends first: labels of the texture uploads between two commands filled the report before it got to them, #157)
    uint64_t skip = to - from + 1 > (uint64_t)max ? to - from + 1 - (uint64_t)max : 0;
    int n = 0;
    for (uint64_t k = from + skip; k <= to; k++) if (!E(k)->name || E(k)->cb == cb) out[n++] = k;
    return n;
#undef E
}

int gt_format(char *out, unsigned long n, uint64_t number, const GtEntry *e) {
    if (!e->name) return snprintf(out, n, "      -- %s", e->u.text);
    int len = snprintf(out, n, "#%llu [%04llx] %s", (unsigned long long)number, (unsigned long long)(e->cb >> 4 & 0xffff), e->name);
    int last = GT_ARGS;
    while (last && !e->u.a[last - 1]) last--;
    for (int i = 0; i < last && len > 0 && (unsigned long)len < n; i++)
        len += snprintf(out + len, n - (unsigned long)len, e->u.a[i] > 0xffffff ? " %#llx" : " %llu", (unsigned long long)e->u.a[i]);
    return len;
}

bool gt_watch_poll(GtWatch *w, uint64_t done, uint64_t submitted, uint64_t now, uint64_t limit) {
    if (done >= submitted || done != w->done || !w->since) {  // idle, or it moved on
        w->done = done;
        w->since = now;
        return false;
    }
    if (now - w->since < limit || w->told == done + 1) return false;
    w->told = done + 1;
    return true;
}
