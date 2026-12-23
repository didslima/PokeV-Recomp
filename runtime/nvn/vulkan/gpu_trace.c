// The GPU trace: see gpu_trace.h.
#include "gpu_trace.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "vk.h"
#include "../../platform.h"

#define LOST_FILE "cache/gpu_lost"  // how many runs lost the GPU: the next one traces

bool gt_on;
static GtEntry *ring;
static _Atomic uint64_t count;                   // entries noted
static _Atomic uint64_t sub_begun, sub_returned; // the last submission handed to vkQueueSubmit2 / it returned from
static _Atomic uint64_t sub_t0;                  // when it was handed over
static _Atomic uint64_t seen_done;               // the timeline's value, as the watch thread last read it
static _Atomic bool stopping;
static pthread_mutex_t report_mu = PTHREAD_MUTEX_INITIALIZER;
static bool reported_lost;

// A test version changes one suspect after each run that lost the GPU, so a player who only opens the game again tells
// which of them matters; it stays with the first that works. Players' own LARECOMP_ variables win.
static const struct { const char *var, *val, *what; } tries[] = {
    {NULL, NULL, "nothing changed"},
    {"LARECOMP_VK_RING_SYSMEM", "1", "per-draw data in system memory instead of the GPU's window"},
    {"LARECOMP_CHUNK_PASSES", "1", "a submission for every render pass"},
    {"LARECOMP_VK_COMPAT", "1", "only Vulkan 1.2 features"},
};
#define NTRIES (int)(sizeof tries / sizeof *tries)
static int losses;  // (LOST_FILE) runs that lost the GPU so far

static void note_loss(void) {
    static _Atomic bool noted;
    if (atomic_exchange(&noted, true)) return;
    FILE *f = fopen(LOST_FILE, "wb");
    extern const char *rt_version(void);
    if (f) fprintf(f, "%d %s\n", losses + 1, rt_version()), fclose(f);
}

bool gt_notes(void) {
    const char *e = getenv("LARECOMP_VK_DEVLOST_TRACE");
    return !e || atoi(e) != 0;
}

bool gt_wanted(void) {
    static int want = -1;
    if (want >= 0) return want;
    extern const char *rt_version(void);
    const char *e = getenv("LARECOMP_VK_DEVLOST_TRACE");
    bool test = strchr(rt_version(), '-') != NULL;
    FILE *f = fopen(LOST_FILE, "rb");
    if (f) {
        char ver[64] = "";
        if (fscanf(f, "%d %63s", &losses, ver) < 1 || losses < 1) losses = 1;
        fclose(f);
        if (test && strncmp(ver, rt_version(), sizeof ver - 1)) losses = 0;  // (another version's: its tries start over)
        if (!test) remove(LOST_FILE);  // (one traced run, then back to normal)
    }
    want = e ? atoi(e) != 0 : test || losses;
    if (want) LOG("[gputrace] checkpoints wanted: %s\n", e ? "LARECOMP_VK_DEVLOST_TRACE" : test ? "a test version" : "the GPU stopped in the last run");
    if (want && test) {
        int t = losses % NTRIES;
        if (tries[t].var) setenv(tries[t].var, tries[t].val, 0);
        LOG("[gputrace] %d earlier runs lost the GPU; try %d of %d: %s\n", losses, t + 1, NTRIES, tries[t].what);
    }
    return want;
}

uint64_t gt_cmd(uint64_t cb, const char *name, int n, const uint64_t *a) {
    uint64_t k = atomic_load_explicit(&count, memory_order_relaxed);
    GtEntry *e = &ring[k & (GT_N - 1)];
    memset(&e->u, 0, sizeof e->u);
    e->name = name;
    e->cb = cb;
    e->seq = atomic_load_explicit(&sub_begun, memory_order_relaxed) + 1;
    for (int i = 0; i < n && i < GT_ARGS; i++) e->u.a[i] = a[i];
    atomic_store_explicit(&count, k + 1, memory_order_release);
    return k + 1;
}

void gt_label(const char *text) {
    uint64_t k = atomic_load_explicit(&count, memory_order_relaxed);
    GtEntry *e = &ring[k & (GT_N - 1)];
    e->name = NULL;
    e->cb = 0;
    e->seq = atomic_load_explicit(&sub_begun, memory_order_relaxed) + 1;
    snprintf(e->u.text, sizeof e->u.text, "%s", text);
    atomic_store_explicit(&count, k + 1, memory_order_release);
}

void gt_submit(uint64_t seq, bool returned) {
    if (returned) { atomic_store(&sub_returned, seq); return; }
    atomic_store(&sub_t0, plat_now_ns());
    atomic_store(&sub_begun, seq);
}

static void show(uint64_t k) {
    char line[320];
    gt_format(line, sizeof line, k, &ring[(k - 1) & (GT_N - 1)]);
    LOG("[gputrace]   %s\n", line);
}

// Every submission the GPU may not have finished, and the commands of the first of them
static void show_submissions(uint64_t done, uint64_t n) {
    uint64_t begun = atomic_load(&sub_begun), ret = atomic_load(&sub_returned), oldest = n > GT_N ? n - GT_N + 1 : 1;
    LOG("[gputrace] the GPU finished submission %llu; the driver was given up to %llu%s\n", (unsigned long long)done,
        (unsigned long long)begun, ret < begun ? " (that vkQueueSubmit2 has not returned)" : "");
    for (uint64_t s = done + 1; s <= begun && s < done + 9; s++) {
        uint64_t first = 0, last = 0, cmds = 0;
        for (uint64_t k = oldest; k <= n; k++) {
            const GtEntry *e = &ring[(k - 1) & (GT_N - 1)];
            if (e->seq != s) continue;
            if (!first) first = k;
            last = k;
            cmds += e->name != NULL;
        }
        LOG("[gputrace] submission %llu: %llu commands, #%llu to #%llu\n", (unsigned long long)s, (unsigned long long)cmds,
            (unsigned long long)first, (unsigned long long)last);
    }
    uint64_t mine = 0, at = 0;
    for (uint64_t k = oldest; k <= n; k++) mine += ring[(k - 1) & (GT_N - 1)].seq == done + 1;
    for (uint64_t k = oldest; k <= n; k++) {  // (its first and last 700)
        if (ring[(k - 1) & (GT_N - 1)].seq != done + 1) continue;
        at++;
        if (at == 701 && mine > 1400) LOG("[gputrace]   ... %llu more ...\n", (unsigned long long)(mine - 1400));
        if (at <= 700 || at + 700 > mine) show(k);
    }
}

void gt_report(bool lost) {
    if (!gt_on) return;
    pthread_mutex_lock(&report_mu);
    if (reported_lost) { pthread_mutex_unlock(&report_mu); return; }
    reported_lost = lost;
    uint64_t n = atomic_load_explicit(&count, memory_order_acquire), done = atomic_load(&seen_done);
    LOG("[gputrace] ===== %s; %llu commands and labels so far =====\n", lost ? "the GPU was lost" : "the GPU is stuck", (unsigned long long)n);
    if (lost) {
        note_loss();
        uint64_t mark[16];
        uint32_t stage[16], nc = vk_checkpoints(mark, stage, 16);
        uint64_t lo = 0, hi = 0;
        if (!nc) LOG("[gputrace] no checkpoints from the driver\n");
        for (uint32_t i = 0; i < nc; i++) {
            LOG("[gputrace] checkpoint: stage %#x reached #%llu\n", stage[i], (unsigned long long)mark[i]);
            if (!mark[i] || mark[i] > n) continue;
            if (!lo || mark[i] < lo) lo = mark[i];
            if (mark[i] > hi) hi = mark[i];
        }
        uint64_t oldest = n > GT_N ? n - GT_N + 1 : 1;
        static uint64_t w[400];
        for (int pass = 0; pass < 2 && lo; pass++) {  // (the two ends can be in different command buffers)
            uint64_t end = pass ? hi : lo;
            if (end < oldest) continue;
            uint64_t cb = ring[(end - 1) & (GT_N - 1)].cb;
            bool same = lo >= oldest && ring[(lo - 1) & (GT_N - 1)].cb == ring[(hi - 1) & (GT_N - 1)].cb;
            if (pass && same) break;
            int m = gt_window(ring, n, cb, end, same ? hi : end, 24, 12, w, 400);
            LOG("[gputrace] the commands around %s#%llu:\n", same ? "the checkpoints, from " : "", (unsigned long long)end);
            for (int i = 0; i < m; i++) show(w[i]);
        }
    }
    show_submissions(done, n);
    vk_log_memory(lost ? "GPU lost" : "GPU stuck");
    LOG("[gputrace] ===== end =====\n");
    pthread_mutex_unlock(&report_mu);
}

// Each half second: how far the GPU got. Its own thread, since a driver stuck in a submission can hold every other
// call back as well - the time in vkQueueSubmit2 is looked at first, which needs no call
static void *watch(void *arg) {
    (void)arg;
    plat_thread_name("gpu trace");
    GtWatch w = {0};
    uint64_t told = 0;
    int reports = 0;
    while (!atomic_load(&stopping) && reports < 3) {
        struct timespec ts = {0, 500000000};
        nanosleep(&ts, NULL);
        uint64_t begun = atomic_load(&sub_begun), now = plat_now_ns();
        if (!begun || atomic_load(&stopping)) continue;
        if (atomic_load(&sub_returned) < begun && now - atomic_load(&sub_t0) > 2000000000ull) {
            if (told != begun) { told = begun; reports++; gt_report(false); }
            continue;
        }
        uint64_t done = 0;
        if (vkGetSemaphoreCounterValue(g_vk.dev, g_vk.timeline, &done) != VK_SUCCESS || done > begun) continue;
        atomic_store(&seen_done, done);
        if (gt_watch_poll(&w, done, atomic_load(&sub_returned), now, 2000000000ull)) { reports++; gt_report(false); }
    }
    return NULL;
}

void gt_start(void) {
    gt_wanted();  // (what it logs, and the options it sets)
    if (gt_on || !gt_notes()) return;
    ring = calloc(GT_N, sizeof *ring);
    if (!ring) return;
    gt_on = true;
    pthread_t th;
    if (!pthread_create(&th, NULL, watch, NULL)) pthread_detach(th);
    LOG("[gputrace] the last %d commands are kept; checkpoints %s\n", GT_N, vk_checkpoints_on() ? "on" : gt_wanted() ? "not offered by this driver" : "off");
}

void gt_gave_up(void) {
    if (!gt_on) return;
    note_loss();
    gt_report(false);
}

void gt_stop(void) { atomic_store(&stopping, true); }
