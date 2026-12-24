"""The transient memory ring (exec.c vk_transient) used by several threads at once. No GPU is needed.

The render thread and the shadow workers each allocate from a chunk of their own without a lock, while another of them
may be making a chunk. The chunk list was realloc'ed then: a thread that had just read its chunk's place went on in the
freed list, whose first words the allocator had overwritten - a uniform buffer at a CPU address, and the GPU stopped
(NVIDIA Xid 69). Extracts the ring from runtime/nvn/vulkan/exec.c, compiles it with stubs, and checks that chunks never
move, that spans from several threads are inside live chunks and never overlap, and that a full table waits instead of
writing past its end.
"""
import os
from pathlib import Path
import shlex
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'runtime/nvn/vulkan/exec.c').read_text(encoding='utf-8')
ring = source[source.index('#define CHUNK_SIZE'):source.index('// GPU -> CPU copies: the ring is write-combined')]

harness = r'''
#undef NDEBUG
#include <assert.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// ---- what the ring uses of Vulkan, VMA and exec.c
typedef struct FakeBuf { uint64_t magic; uint8_t *mem; uint64_t size; } *VkBuffer;
typedef void *VmaAllocation;
typedef int VkResult;
typedef uint32_t VkMemoryPropertyFlags;
enum { VK_SUCCESS = 0, VK_ERROR_OUT_OF_HOST_MEMORY = -1, VK_ERROR_OUT_OF_DEVICE_MEMORY = -2, VK_MAX_MEMORY_HEAPS = 16,
       VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO = 1, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT = 1, VK_BUFFER_USAGE_INDEX_BUFFER_BIT = 2,
       VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT = 4, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT = 8, VK_BUFFER_USAGE_TRANSFER_SRC_BIT = 16,
       VK_BUFFER_USAGE_TRANSFER_DST_BIT = 32, VMA_MEMORY_USAGE_AUTO = 1, VMA_MEMORY_USAGE_AUTO_PREFER_HOST = 2,
       VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT = 1, VMA_ALLOCATION_CREATE_MAPPED_BIT = 2,
       VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT = 1, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT = 2, VK_MEMORY_PROPERTY_HOST_CACHED_BIT = 4 };
typedef struct { int sType; uint64_t size; uint32_t usage; } VkBufferCreateInfo;
typedef struct { int usage; uint32_t flags; } VmaAllocationCreateInfo;
typedef struct { void *pMappedData; uint32_t memoryType; } VmaAllocationInfo;
typedef struct { struct { uint32_t heapIndex; VkMemoryPropertyFlags propertyFlags; } memoryTypes[1]; } VkPhysicalDeviceMemoryProperties;
typedef struct { uint64_t usage, budget; } VmaBudget;
typedef struct { VkBuffer buf; uint64_t off; uint8_t *ptr; } VkSpan;
static struct { int vma; } g_vk;
#define MAGIC 0x52494E4743484E4Bull
static _Atomic int made;
static VkResult vmaCreateBuffer(int a, const VkBufferCreateInfo *b, const VmaAllocationCreateInfo *c, VkBuffer *buf, VmaAllocation *m, VmaAllocationInfo *i) {
    (void)a; (void)c;
    VkBuffer f = malloc(sizeof *f);
    f->magic = MAGIC; f->size = b->size;
    f->mem = calloc(1, b->size < REAL_BYTES ? b->size : REAL_BYTES);
    *buf = f; *m = f; i->pMappedData = f->mem; i->memoryType = 0;
    atomic_fetch_add(&made, 1);
    return VK_SUCCESS;
}
static VkResult vmaFindMemoryTypeIndexForBufferInfo(int a, const VkBufferCreateInfo *b, const VmaAllocationCreateInfo *c, uint32_t *t) { (void)a; (void)b; (void)c; *t = 0; return VK_SUCCESS; }
static void vmaGetMemoryProperties(int a, const VkPhysicalDeviceMemoryProperties **p) { static VkPhysicalDeviceMemoryProperties m; (void)a; *p = &m; }
static void vmaGetHeapBudgets(int a, VmaBudget *b) { (void)a; b[0].usage = 0; b[0].budget = ~0ull; }
static void vmaGetMemoryTypeProperties(int a, uint32_t t, VkMemoryPropertyFlags *f) { (void)a; (void)t; *f = 0; }
#define LOG(...) ((void)0)
#define FATAL(...) do { fprintf(stderr, __VA_ARGS__); abort(); } while (0)
static void vk_log_memory(const char *w) { (void)w; }
#define NCTX 9
static __thread int ctx;
static int sw_ctx(void) { return ctx; }
static _Atomic uint64_t submit_seq, completed;
static uint64_t vk_pending_seq(void) { return submit_seq + 1; }
static uint64_t vk_completed_seq(void) { return completed; }
static _Atomic int waits;
static void vk_wait_seq(uint64_t s) { atomic_fetch_add(&waits, 1); completed = s; }
static _Atomic uint64_t stat_upload_bytes;
''' + ring + r'''
// ---- several threads allocate, each fills its spans with its own pattern; all of one submission is checked after it
#define THREADS 4
#define SPANS 600
static VkSpan got[THREADS][SPANS];
static uint32_t got_n[THREADS][SPANS];
// (macOS has no pthread_barrier_t)
typedef struct { pthread_mutex_t mu; pthread_cond_t cv; int n, turn; } Gate;
static Gate go = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, 0}, end = {PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, 0, 0};
static void gate(Gate *g) {  // until all the threads and main are here
    pthread_mutex_lock(&g->mu);
    int turn = g->turn;
    if (++g->n == THREADS + 1) { g->n = 0; g->turn++; pthread_cond_broadcast(&g->cv); }
    else while (g->turn == turn) pthread_cond_wait(&g->cv, &g->mu);
    pthread_mutex_unlock(&g->mu);
}
static int rounds;
static void *worker(void *a) {
    int t = (int)(intptr_t)a;
    ctx = t + 1;
    uint32_t rnd = 12345u + 77u * (uint32_t)t;
    for (int r = 0; r < rounds; r++) {
        gate(&go);
        for (int i = 0; i < SPANS; i++) {
            rnd = rnd * 1664525u + 1013904223u;
            uint32_t n = 16 + (rnd >> 16) % 2000;
            VkSpan s = vk_transient(n, 256);
            assert(s.buf && s.buf->magic == MAGIC && s.off + n <= s.buf->size && s.ptr == s.buf->mem + s.off && !(s.off & 255));
            memset(s.ptr, t * 50 + i % 50, n);
            got[t][i] = s; got_n[t][i] = n;
        }
        gate(&end);
    }
    return NULL;
}
int main(void) {
    // chunks stay where they are as the list grows
    VkSpan first = vk_transient(64, 16);
    const Chunk *at = &chunks[0];
    for (int i = 0; i < 40; i++) {
        active_t[0] = -1;  // (its chunk is still in use: another one)
        submit_seq++;
        vk_transient(64, 16);
        assert(&chunks[0] == at && at->buf == first.buf);
    }
    assert(nchunks == 41);
    rounds = 60;
    pthread_t th[THREADS];
    for (int t = 0; t < THREADS; t++) pthread_create(&th[t], NULL, worker, (void *)(intptr_t)t);
    for (int r = 0; r < rounds; r++) {
        gate(&go);
        gate(&end);
        for (int t = 0; t < THREADS; t++)  // (an overlap: another span's pattern in this one)
            for (int i = 0; i < SPANS; i++)
                for (uint32_t k = 0; k < got_n[t][i]; k++) assert(got[t][i].ptr[k] == (uint8_t)(t * 50 + i % 50));
        submit_seq++;
        if (r % 8 == 7) completed = submit_seq - 2;  // (the GPU behind: the list grows most rounds)
    }
    for (int t = 0; t < THREADS; t++) pthread_join(th[t], NULL);
    assert(nchunks > 60 && nchunks < MAX_CHUNKS && nchunks == atomic_load(&made));
    // a full table: a wait for the GPU, then a chunk that came free - nothing past the end
    while (nchunks < MAX_CHUNKS) { active_t[0] = -1; submit_seq++; vk_transient(64, 16); if (completed) completed = 0; }
    active_t[0] = -1; submit_seq++; completed = 0;
    int w = waits;
    VkSpan s = vk_transient(64, 16);
    assert(waits == w + 1 && nchunks == MAX_CHUNKS && s.buf->magic == MAGIC);
    printf("PASS: transient ring - chunks never move, %d threads' spans never overlap, a full table (%d) waits\n", THREADS, MAX_CHUNKS);
}
'''
# (small chunks, so the list grows all the time, and a table small enough to fill)
assert '#define MAX_CHUNKS 4096' in ring, 'the chunk list is a fixed table: it never moves'
harness = harness.replace('#define CHUNK_SIZE (64ull << 20)', '#define CHUNK_SIZE (256ull << 10)').replace(
    '#define MAX_CHUNKS 4096', '#define MAX_CHUNKS 512').replace('REAL_BYTES', '(256u << 10)')
assert '#define CHUNK_SIZE (256ull << 10)' in harness

with tempfile.TemporaryDirectory() as d:
    c = Path(d) / 'ring.c'
    exe = Path(d) / ('ring.exe' if os.name == 'nt' else 'ring')
    c.write_text(harness, encoding='utf-8')
    cc = shlex.split(os.environ.get('CC', 'cc'))
    subprocess.run([*cc, '-std=gnu11', '-O2', '-UNDEBUG', '-Wall', '-Wno-unused-function', str(c), '-o', str(exe), '-lpthread'], check=True)
    subprocess.run([str(exe)], check=True)
