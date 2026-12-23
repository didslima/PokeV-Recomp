// runtime/nvn/vulkan/gpu_trace_core.c: which commands a report shows around the checkpoints, their text, and when the
// watch calls a submission stuck. Run by tools/test_gpu_trace.py.
#include "nvn/vulkan/gpu_trace.h"
#include <stdio.h>
#include <string.h>
static int fails;
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); fails++; } } while (0)
static GtEntry ring[GT_N];
static void put(uint64_t k, const char *name, uint64_t cb) { ring[(k - 1) & (GT_N - 1)] = (GtEntry){.name = name, .cb = cb}; }
int main(void) {
    uint64_t out[64];
    for (uint64_t k = 1; k <= 100; k++) put(k, "draw", k & 1 ? 0x10 : 0x20);  // two buffers, interleaved
    int n = gt_window(ring, 100, 0x10, 51, 51, 2, 1, out, 64);
    CHECK(n == 4 && out[0] == 47 && out[1] == 49 && out[2] == 51 && out[3] == 53);
    put(48, NULL, 0);
    n = gt_window(ring, 100, 0x10, 51, 51, 2, 0, out, 64);
    CHECK(n == 4 && out[1] == 48);  // a label among them
    n = gt_window(ring, 100, 0x10, 51, 99, 0, 0, out, 5);  // never past max, and the end is kept
    CHECK(n && n <= 5 && out[n - 1] == 99);
    ring[48].seq = 9;  // (#49: another submission of the same buffer)
    CHECK(gt_window(ring, 100, 0x10, 51, 51, 5, 0, out, 64) == 1);
    ring[48].seq = 0;
    CHECK(!gt_window(ring, 100, 0x10, 0, 0, 2, 2, out, 64) && !gt_window(ring, 100, 0x10, 101, 101, 2, 2, out, 64));
    for (uint64_t k = 1; k <= GT_N + 10; k++) put(k, "draw", 0x10);  // wrapped: nothing older than the ring
    n = gt_window(ring, GT_N + 10, 0x10, 12, 12, 5, 0, out, 64);
    CHECK(n == 2 && out[0] == 11 && out[1] == 12);
    CHECK(gt_window(ring, GT_N + 10, 0x10, GT_N + 10, GT_N + 10, 0, 5, out, 64) == 1);

    char t[320];
    GtEntry e = {.name = "draw", .cb = 0x12340, .u.a = {3, 1, 0, 0x1000000}};
    gt_format(t, sizeof t, 7, &e);
    CHECK(!strcmp(t, "#7 [1234] draw 3 1 0 0x1000000"));
    CHECK(gt_format(t, 8, 7, &e) > 0 && strlen(t) == 7);
    GtEntry l = {.u.text = "pass 8"};
    gt_format(t, sizeof t, 8, &l);
    CHECK(!strcmp(t, "      -- pass 8"));

    GtWatch w = {0};
    CHECK(!gt_watch_poll(&w, 0, 1, 100, 2000));
    CHECK(!gt_watch_poll(&w, 0, 1, 2099, 2000) && gt_watch_poll(&w, 0, 1, 2100, 2000));
    CHECK(!gt_watch_poll(&w, 0, 1, 9000, 2000));  // told once
    CHECK(!gt_watch_poll(&w, 1, 2, 9100, 2000));  // it moved on
    CHECK(gt_watch_poll(&w, 1, 2, 11100, 2000));
    CHECK(!gt_watch_poll(&w, 2, 2, 11200, 2000) && !gt_watch_poll(&w, 2, 2, 99999, 2000));  // idle is not stuck
    CHECK(!gt_watch_poll(&w, 2, 3, 100000, 2000));  // work after a long idle starts the clock then
    return fails != 0;
}
