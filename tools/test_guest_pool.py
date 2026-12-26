"""The game's pool as driver memory (runtime/nvn/vulkan/exec.c backend_guest_pool, issue #182), on the real GPU driver:
the functions are cut out of exec.c and run with a 256 MB pool. Checked: when it applies, the CPU and the GPU see each
other's writes through the mapping, and a reboot gives ordinary zeroed memory and can make the pool again.
LARECOMP_GPU=<index> picks the device; skipped where there is none with VK_EXT_map_memory_placed. --bench: also the
time of a submission that uses the pool, against the same memory as a host-pointer import."""
import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parent.parent
if sys.platform != 'linux':
    print('SKIP: Linux only')
    sys.exit(0)
SRC = (ROOT / 'runtime/nvn/vulkan/exec.c').read_text(encoding='utf-8')


def cut(start, end, after=0):
    a = SRC.index(start, after)
    return SRC[a:SRC.index(end, a)]


CODE = (cut('static const char *heap_map_placed(', '\n// The driver memory heap at a reboot') +
        cut('static void unmap_placed(', 'static void heap_unmap_placed') +
        cut('static VkBuffer pool_buf;', '#else\nstatic bool pool_window'))
HARNESS = r'''
#define _GNU_SOURCE
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <vulkan/vulkan.h>
#ifndef VK_EXT_map_memory_placed
int main(void) { puts("SKIP: Vulkan headers without VK_EXT_map_memory_placed"); return 0; }
#else
#define LOG(...) printf(__VA_ARGS__)
#define FATAL(...) (printf(__VA_ARGS__), exit(1))
#define ENV getenv
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); exit(1); } } while (0)
#define VKC(c) CHECK((c) == VK_SUCCESS)
#define HEAP_MAX 0xFF800000ull
#define GWIN_RING (16ull << 20)
#define POOL (POOL_MB << 20)
#define AT 0x7677b00000ull
static struct { VkDevice dev; VkPhysicalDevice phys; VkPhysicalDeviceProperties props; bool map_placed, unmap_reserve, gmem_addr; } g_vk;
typedef struct { uint64_t base, max; bool phys; } GWin;
static GWin gw = {AT, POOL_MB_ + GWIN_RING, true};
static const GWin *gwin(void) { return &gw; }
#define gwin_base (gwin()->base)
#define gwin_max (gwin()->max)
static VkBuffer gmem_buf; static VkDeviceMemory gmem_mem; static uint64_t gmem_size, gmem_lo;
static _Atomic uint32_t gmem_seq; static bool gmem_userptr, gmem_dmabuf, gc_lazy;
uint64_t g_gmem_va, g_gmem_guest, g_gmem_va_size;
bool kernel_range_free(uint64_t a, uint64_t n) { (void)a, (void)n; return true; }
static void plat_write_tracking_off(const char *w) { (void)w; }
static bool plat_reset_guest(uint64_t lo, uint64_t hi) {
    return mmap((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0) == (void *)(uintptr_t)lo;
}
/*CODE*/
static VkQueue q; static VkCommandPool cp; static VkFence fence;
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static double submit(VkBuffer src, VkDeviceSize off, VkBuffer dst, VkDeviceSize doff, VkDeviceSize n) {  // a copy (n 0: 0x5A5A5A5A filled at doff); the submit call's ms
    VkCommandBuffer cb;
    VkCommandBufferAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = cp, .commandBufferCount = 1};
    VKC(vkAllocateCommandBuffers(g_vk.dev, &ai, &cb));
    VkCommandBufferBeginInfo bi = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VKC(vkBeginCommandBuffer(cb, &bi));
    if (n) { VkBufferCopy c = {off, doff, n}; vkCmdCopyBuffer(cb, src, dst, 1, &c); }
    else vkCmdFillBuffer(cb, dst, doff, 4096, 0x5A5A5A5A);
    VkMemoryBarrier mb = {.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
    VKC(vkEndCommandBuffer(cb));
    VkSubmitInfo si = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
    double t = now();
    VKC(vkQueueSubmit(q, 1, &si, fence));
    t = now() - t;
    VKC(vkWaitForFences(g_vk.dev, 1, &fence, VK_TRUE, 10000000000ull));
    VKC(vkResetFences(g_vk.dev, 1, &fence));
    vkFreeCommandBuffers(g_vk.dev, cp, 1, &cb);
    return t;
}
static int cmp(const void *a, const void *b) { double x = *(double *)a, y = *(double *)b; return (x > y) - (x < y); }
static double bench(VkBuffer b, VkBuffer dst) {
    double t[60];
    for (int i = 0; i < 60; i++) t[i] = submit(b, 0, dst, 0, 4096);
    qsort(t, 60, sizeof *t, cmp);
    return t[30];
}
int main(int argc, char **argv) {
    (void)argv;
    setvbuf(stdout, NULL, _IONBF, 0);
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .apiVersion = VK_API_VERSION_1_3};
    VkInstanceCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    VkInstance inst;
    if (vkCreateInstance(&ii, NULL, &inst) != VK_SUCCESS) { puts("SKIP: no Vulkan"); return 0; }
    VkPhysicalDevice pd[16]; uint32_t n = 16, pick = 99;
    vkEnumeratePhysicalDevices(inst, &n, pd);
    for (uint32_t i = 0; i < n && pick == 99; i++) {
        if (getenv("LARECOMP_GPU") && (uint32_t)atoi(getenv("LARECOMP_GPU")) != i) continue;
        VkExtensionProperties e[512]; uint32_t ne = 512; int have = 0;
        vkEnumerateDeviceExtensionProperties(pd[i], NULL, &ne, e);
        for (uint32_t k = 0; k < ne; k++) have += !strcmp(e[k].extensionName, "VK_EXT_map_memory_placed") || !strcmp(e[k].extensionName, "VK_EXT_external_memory_host");
        if (have == 2) pick = i;
    }
    if (pick == 99) { puts("SKIP: no GPU with VK_EXT_map_memory_placed"); return 0; }
    g_vk.phys = pd[pick];
    vkGetPhysicalDeviceProperties(g_vk.phys, &g_vk.props);
    printf("%s\n", g_vk.props.deviceName);
    VkPhysicalDeviceMapMemoryPlacedFeaturesEXT pf = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAP_MEMORY_PLACED_FEATURES_EXT};
    VkPhysicalDeviceFeatures2 f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &pf};
    vkGetPhysicalDeviceFeatures2(g_vk.phys, &f2);
    g_vk.unmap_reserve = pf.memoryUnmapReserve;
    pf.memoryMapRangePlaced = VK_FALSE;
    const char *ext[] = {"VK_KHR_map_memory2", "VK_EXT_map_memory_placed", "VK_EXT_external_memory_host"};
    float prio = 1;
    VkDeviceQueueCreateInfo qi = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueCount = 1, .pQueuePriorities = &prio};
    VkDeviceCreateInfo di = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .pNext = &pf, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi, .enabledExtensionCount = 3, .ppEnabledExtensionNames = ext};
    VKC(vkCreateDevice(g_vk.phys, &di, NULL, &g_vk.dev));
    vkGetDeviceQueue(g_vk.dev, 0, 0, &q);
    VkCommandPoolCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    VKC(vkCreateCommandPool(g_vk.dev, &ci, NULL, &cp));
    VkFenceCreateInfo fi = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VKC(vkCreateFence(g_vk.dev, &fi, NULL, &fence));
    uint64_t size = POOL_MB_, mapped = 0;
    CHECK(plat_reset_guest(AT, AT + size + GWIN_RING));
    // when it applies
    CHECK(!backend_guest_pool(AT, size, &mapped));  // (no placed maps)
    g_vk.map_placed = true;
    setenv("LARECOMP_VK_HEAP_DMABUF", "0", 1);
    CHECK(!backend_guest_pool(AT, size, &mapped));
    unsetenv("LARECOMP_VK_HEAP_DMABUF");
    if (g_vk.props.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) CHECK(!backend_guest_pool(AT, size, &mapped));
    setenv("LARECOMP_VK_HEAP_DMABUF", "1", 1);
    CHECK(!backend_guest_pool(AT + 4096, size, &mapped));  // (not aligned)
    CHECK(!backend_guest_pool(AT, 1ull << 45, &mapped) && !pool_buf);  // (no heap that large: the guest memory stays)
    *(volatile int *)(uintptr_t)AT = 0;
    for (int boot = 0; boot < 2; boot++) {
        uint64_t lo = 1, len = 0;
        CHECK(!pool_window(&lo, &len));
        gmem_userptr = true;
        CHECK(backend_guest_pool(AT, size, &mapped) && mapped == size + GWIN_RING && !gmem_userptr && gmem_dmabuf);
        CHECK(pool_window(&lo, &len) && lo == 0 && len == gw.max);
        gw.base -= 1 << 20, gw.max += 1 << 20;  // (a window that starts below the pool)
        CHECK(pool_window(&lo, &len) && lo == 1 << 20 && len == mapped);
        gw.base += 1 << 20, gw.max -= 1 << 20;
        CHECK(pool_adopt() && gmem_buf == pool_buf && gmem_size == mapped && gmem_lo == 0 && !(gmem_seq & 1) && !pool_adopt());
        volatile uint32_t *p = (volatile uint32_t *)(uintptr_t)AT, *z = (volatile uint32_t *)(uintptr_t)(AT + mapped - 4096);
        for (uint64_t o = 0; o < mapped / 4; o += 1024) CHECK(!p[o]);  // (every page zero, the second boot's too)
        for (int i = 0; i < 1024; i++) p[i] = 0xC0DE0000u + (uint32_t)i;
        submit(gmem_buf, 0, gmem_buf, size / 2 & ~4095ull, 4096);  // (the CPU's writes, read and written by the GPU)
        submit(VK_NULL_HANDLE, 0, gmem_buf, mapped - 4096, 0);
        for (int i = 0; i < 1024; i++) CHECK(p[(size / 2 & ~4095ull) / 4 + (uint64_t)i] == 0xC0DE0000u + (uint32_t)i && z[i] == 0x5A5A5A5A);
        if (argc > 1 && !boot) {
            VkBuffer mine = gmem_buf, imp;
            printf("submission using %llu MB of driver memory: %.3f ms\n", (unsigned long long)(mapped >> 20), bench(mine, mine));
            void *h = mmap(NULL, mapped, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            CHECK(h != MAP_FAILED);
            madvise(h, mapped, MADV_NOHUGEPAGE);
            memset(h, 1, mapped);
            VkExternalMemoryBufferCreateInfo eb = {.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_BUFFER_CREATE_INFO, .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT};
            VkBufferCreateInfo bi = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .pNext = &eb, .size = mapped, .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT};
            VKC(vkCreateBuffer(g_vk.dev, &bi, NULL, &imp));
            PFN_vkGetMemoryHostPointerPropertiesEXT hp = (PFN_vkGetMemoryHostPointerPropertiesEXT)vkGetDeviceProcAddr(g_vk.dev, "vkGetMemoryHostPointerPropertiesEXT");
            VkMemoryHostPointerPropertiesEXT mp = {.sType = VK_STRUCTURE_TYPE_MEMORY_HOST_POINTER_PROPERTIES_EXT};
            VKC(hp(g_vk.dev, VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, h, &mp));
            VkImportMemoryHostPointerInfoEXT im = {.sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_HOST_POINTER_INFO_EXT, .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_HOST_ALLOCATION_BIT_EXT, .pHostPointer = h};
            VkMemoryAllocateInfo ai = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .pNext = &im, .allocationSize = mapped, .memoryTypeIndex = (uint32_t)__builtin_ctz(mp.memoryTypeBits)};
            VkDeviceMemory m;
            VKC(vkAllocateMemory(g_vk.dev, &ai, NULL, &m));
            VKC(vkBindBufferMemory(g_vk.dev, imp, m, 0));
            printf("submission using %llu MB imported: %.3f ms\n", (unsigned long long)(mapped >> 20), bench(imp, imp));
            printf("driver memory with the import alive: %.3f ms\n", bench(mine, mine));
            vkDestroyBuffer(g_vk.dev, imp, NULL), vkFreeMemory(g_vk.dev, m, NULL), munmap(h, mapped);
        }
        pool_reset();
        CHECK(!pool_buf && !gmem_buf && !p[0] && !z[0]);
        p[0] = z[0] = 7;  // (ordinary memory again, writable)
    }
    puts("PASS: the pool as driver memory - when it applies, shared both ways, given back and made again");
    return 0;
}
#endif
'''
size_mb = os.environ.get('POOL_TEST_MB', '256')
with tempfile.TemporaryDirectory() as directory:
    c = Path(directory) / 'pool.c'
    c.write_text(HARNESS.replace('POOL_MB_', f'({size_mb}ull << 20)').replace('/*CODE*/', CODE))
    deps = os.environ.get('DEPS')
    cmd = shlex.split(os.environ.get('CC', 'clang')) + ['-std=gnu11', '-O1', '-Wall', str(c), '-o', str(c.with_suffix(''))]
    cmd += [f'-I{deps}/include', f'-L{deps}/lib'] if deps else []
    subprocess.run(cmd + shlex.split(os.environ.get('VULKAN_LIBS', '-lvulkan')), check=True)
    sys.exit(subprocess.run([str(c.with_suffix(''))] + (['bench'] if '--bench' in sys.argv else []), timeout=100).returncode)
