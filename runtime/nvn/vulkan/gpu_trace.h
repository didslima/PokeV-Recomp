// The GPU trace: what the GPU was given, in the order it was given, for a report when it stops (issue #157: a GeForce
// 940MX hung on the game's first frame and the log only said "device lost").
//
// The recorder thread (record.c) notes each command that makes the GPU work just before recording it, with the render
// thread's own labels ("pass 8 color 960x540") queued between them, so labels and commands are in one order. On NVIDIA
// each command also gets a checkpoint (VK_NV_device_diagnostic_checkpoints): after a device loss the driver says which
// one each pipeline stage had reached. A thread of its own reports a submission the GPU hasn't finished for 2 s while
// it hangs, which needs neither the extension nor a device loss.
//
// Always on: noting costs the recorder thread under 0.1 ms a frame. The checkpoints, which are commands of their own, only
// in test versions (a "-" in the version), after a run that lost the GPU, and with LARECOMP_VK_DEVLOST_TRACE=1 (=0: neither). It needs the recorder thread: with LARECOMP_VK_RECORDER=0 nothing is noted.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define GT_N 16384    // entries kept (a power of two): two busy frames
#define GT_ARGS 9
#define GT_TEXT 104

typedef struct {
    const char *name;   // the command; NULL: a label (text)
    uint64_t cb;        // its command buffer
    uint64_t seq;       // the submission it goes into
    union { uint64_t a[GT_ARGS]; char text[GT_TEXT]; } u;
} GtEntry;

bool gt_wanted(void);                 // the checkpoints (device.c, before the device exists): decided once
bool gt_notes(void);                  // the trace itself
void gt_start(void);                  // (rec_init, the recorder runs) the trace and its watch thread
extern bool gt_on;                    // set by gt_start, before the recorder's first packet
void gt_stop(void);                   // quitting: the watch thread makes no more Vulkan calls

// The recorder thread only. gt_cmd returns the entry's number (from 1): the checkpoint's marker
uint64_t gt_cmd(uint64_t cb, const char *name, int n, const uint64_t *a);
void gt_label(const char *text);
void gt_submit(uint64_t seq, bool returned);  // around vkQueueSubmit2

// The report, into the log. lost: the device is lost (checkpoints can be read); made once - a second thread that sees
// the loss waits for the first one's report to be complete, so the process doesn't end in the middle of it.
void gt_report(bool lost);
void gt_gave_up(void);  // the process is about to stop because the GPU never finished: gt_report(false), as a lost run

// ---- pure (tools/test_gpu_trace.c)
// The entries of command buffer cb worth showing around checkpoints lo..hi (numbers): from `before` commands ahead of
// lo to `after` past hi. Returns how many numbers it wrote to out (at most max).
int gt_window(const GtEntry *ring, uint64_t count, uint64_t cb, uint64_t lo, uint64_t hi, int before, int after,
              uint64_t *out, int max);
int gt_format(char *out, unsigned long n, uint64_t number, const GtEntry *e);
// The watch: is the GPU stuck? done / submitted: timeline values; now in ns. True once per stuck submission.
typedef struct { uint64_t done, since, told; } GtWatch;
bool gt_watch_poll(GtWatch *w, uint64_t done, uint64_t submitted, uint64_t now, uint64_t limit);
