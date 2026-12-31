// Executable Phase A diagnostic for Android ARM64 feasibility (also runs on Linux host).
// Probes: VA bits & /proc/self/maps, fixed 64 GiB guest window [0x7000000000, 0x8000000000),
// dynamic 4 GiB-aligned <2^39 fallback, HEAP_MAX (4088 MiB) reservation/touch, page size,
// userfaultfd/PAGEMAP_SCAN, process_vm_readv self-read, clock_nanosleep, sched_getaffinity,
// pthread TLS, and Vulkan 1.2/1.3 device features/extensions/limits/heaps.
//
// Build (host Linux):
//   cc -O2 -Wall tools/android/diag_guest_mem.c -ldl -lpthread -o build/diag_guest_mem
// Build (Android NDK arm64-v8a):
//   $NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android30-clang -O2 -Wall -Wl,-z,max-page-size=16384 tools/android/diag_guest_mem.c -ldl -o build/diag_guest_mem_arm64
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/sysinfo.h>
#include <sys/uio.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#ifdef __has_include
#if __has_include(<vulkan/vulkan.h>)
#define HAVE_VULKAN_H 1
#define VK_NO_PROTOTYPES 1
#include <vulkan/vulkan.h>
#endif
#endif

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

#ifndef UFFD_USER_MODE_ONLY
#define UFFD_USER_MODE_ONLY 1
#endif

#define GUEST_LO   0x7000000000ull
#define GUEST_HI   0x8000000000ull
#define GUEST_SIZE (GUEST_HI - GUEST_LO) // 64 GiB
#define HEAP_BASE  0x7240000000ull
#define HEAP_MAX   0x00FF800000ull       // 4088 MiB
#define ALIAS_SIZE 0x0C00000000ull       // 48 GiB
#define VA_39_HI   (1ull << 39)

static _Thread_local uint64_t g_tls_probe = 0x123456789ABCDEF0ull;

static void print_sys_info(void) {
    struct utsname u;
    uname(&u);
    struct sysinfo si;
    memset(&si, 0, sizeof si);
    sysinfo(&si);
    long pg = sysconf(_SC_PAGESIZE);
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    printf("=== SYSTEM ===\n");
    printf("os: %s %s (%s)\n", u.sysname, u.release, u.machine);
    printf("page_size: %ld bytes\n", pg);
    printf("cpus_online: %ld\n", ncpu);
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof set, &set) == 0)
        printf("sched_getaffinity_cpus: %d\n", CPU_COUNT(&set));
    else
        printf("sched_getaffinity: FAIL (%s)\n", strerror(errno));
    printf("ram_total_mib: %.1f\n", (double)si.totalram * si.mem_unit / (1024.0 * 1024.0));
    printf("ram_free_mib: %.1f\n", (double)si.freeram * si.mem_unit / (1024.0 * 1024.0));
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) == 0)
        printf("rlimit_nofile: cur=%llu max=%llu\n", (unsigned long long)rl.rlim_cur, (unsigned long long)rl.rlim_max);
    if (getrlimit(RLIMIT_AS, &rl) == 0)
        printf("rlimit_as: cur=%llu max=%llu\n", (unsigned long long)rl.rlim_cur, (unsigned long long)rl.rlim_max);
}

static void probe_maps_and_va(void) {
    printf("\n=== VIRTUAL ADDRESS SPACE ===\n");
    FILE *f = fopen("/proc/self/maps", "r");
    if (!f) { printf("fopen /proc/self/maps failed: %s\n", strerror(errno)); return; }
    char line[512];
    uint64_t max_hi = 0;
    uint64_t prev_end = 0x100000000ull;
    uint64_t best_gap_lo = 0, best_gap_sz = 0;
    bool fixed_range_clear = true;
    int entries = 0;
    while (fgets(line, sizeof line, f)) {
        unsigned long long lo = 0, hi = 0;
        if (sscanf(line, "%llx-%llx", &lo, &hi) != 2) continue;
        entries++;
        if (hi > max_hi) max_hi = hi;
        if (lo < GUEST_HI && hi > GUEST_LO) {
            printf("OVERLAP with canonical guest window: %s", line);
            fixed_range_clear = false;
        }
        // Track largest 4 GiB-aligned gap inside [4 GiB, 2^39)
        if (lo > prev_end && prev_end < VA_39_HI) {
            uint64_t gap_end = lo < VA_39_HI ? lo : VA_39_HI;
            uint64_t a = (prev_end + 0xFFFFFFFFull) & ~0xFFFFFFFFull;
            if (gap_end > a && (gap_end - a) > best_gap_sz) {
                best_gap_lo = a;
                best_gap_sz = gap_end - a;
            }
        }
        if (hi > prev_end) prev_end = hi;
    }
    fclose(f);
    if (prev_end < VA_39_HI) {
        uint64_t a = (prev_end + 0xFFFFFFFFull) & ~0xFFFFFFFFull;
        if (VA_39_HI > a && (VA_39_HI - a) > best_gap_sz) {
            best_gap_lo = a;
            best_gap_sz = VA_39_HI - a;
        }
    }
    int va_bits = 0;
    for (uint64_t x = max_hi; x; x >>= 1) va_bits++;
    printf("maps_entries: %d\n", entries);
    printf("max_mapped_addr: 0x%llx (~%d-bit VA observed)\n", (unsigned long long)max_hi, va_bits);
    printf("canonical_64g_clear_in_maps: %s\n", fixed_range_clear ? "YES" : "NO");
    printf("largest_4g_aligned_gap_below_39b: 0x%llx (%.1f GiB)\n",
           (unsigned long long)best_gap_lo, (double)best_gap_sz / (1024.0 * 1024.0 * 1024.0));
}

static void probe_mmap(const char *label, uint64_t addr, uint64_t size, int flags) {
    errno = 0;
    void *p = mmap((void *)(uintptr_t)addr, size, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | flags, -1, 0);
    if (p == MAP_FAILED) {
        printf("mmap %-28s 0x%010llx + %5.1f GiB: FAIL (%s)\n",
               label, (unsigned long long)addr, (double)size / (1024.0 * 1024.0 * 1024.0), strerror(errno));
        return;
    }
    bool exact = !addr || (uintptr_t)p == (uintptr_t)addr;
    // Touch one page near start and one near end (verify fault-in & write)
    volatile uint64_t *first = (volatile uint64_t *)p;
    volatile uint64_t *last = (volatile uint64_t *)((uint8_t *)p + size - 4096);
    *first = 0xDEADBEEFCAFEBABEull;
    *last = 0x0123456789ABCDEFull;
    bool rw_ok = (*first == 0xDEADBEEFCAFEBABEull && *last == 0x0123456789ABCDEFull);
    munmap(p, size);
    printf("mmap %-28s 0x%010llx + %5.1f GiB: OK got=0x%010llx exact=%s rw=%s\n",
           label, (unsigned long long)addr, (double)size / (1024.0 * 1024.0 * 1024.0),
           (unsigned long long)(uintptr_t)p, exact ? "YES" : "NO", rw_ok ? "YES" : "NO");
}

static void probe_linux_features(void) {
    printf("\n=== GUEST MEMORY & OS FEATURES ===\n");
    probe_mmap("canon_64g_noreplace", GUEST_LO, GUEST_SIZE, MAP_FIXED_NOREPLACE);
    probe_mmap("dyn_64g_0x1000000000", 0x1000000000ull, GUEST_SIZE, MAP_FIXED_NOREPLACE);
    probe_mmap("dyn_64g_0x2000000000", 0x2000000000ull, GUEST_SIZE, MAP_FIXED_NOREPLACE);
    probe_mmap("dyn_16g_0x1000000000", 0x1000000000ull, 16ull << 30, MAP_FIXED_NOREPLACE);
    probe_mmap("dyn_8g_0x1000000000", 0x1000000000ull, 8ull << 30, MAP_FIXED_NOREPLACE);
    probe_mmap("heap_max_4088m_hint", HEAP_BASE, HEAP_MAX, MAP_FIXED_NOREPLACE);

    // Reserve canonical 64 GiB and touch 64 MiB inside HEAP_BASE + 16 MiB alias
    void *w = mmap((void *)(uintptr_t)GUEST_LO, GUEST_SIZE, PROT_READ | PROT_WRITE,
                   MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED_NOREPLACE, -1, 0);
    if (w != MAP_FAILED && (uintptr_t)w == GUEST_LO) {
        int mprot_rc = mprotect((void *)(uintptr_t)(GUEST_LO + 0x10000000ull), 65536, PROT_READ);
        int mprot_rc2 = mprotect((void *)(uintptr_t)(GUEST_LO + 0x10000000ull), 65536, PROT_READ | PROT_WRITE);
        printf("mprotect_in_guest_window: ro=%d rw=%d\n", mprot_rc, mprot_rc2);
        // Reset test with MAP_FIXED
        void *r = mmap((void *)(uintptr_t)GUEST_LO, GUEST_SIZE, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE | MAP_FIXED, -1, 0);
        printf("reset_guest_map_fixed: %s\n", r == (void *)(uintptr_t)GUEST_LO ? "OK" : strerror(errno));
        // Touch 64 MiB sparsely
        uint64_t t0 = 0, t1 = 0;
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        t0 = (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
        for (uint64_t off = 0; off < (64ull << 20); off += 4096)
            *(volatile uint8_t *)(HEAP_BASE + off) = (uint8_t)off;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        t1 = (uint64_t)ts.tv_sec * 1000000000ull + ts.tv_nsec;
        printf("touch_64m_in_heap: %.2f ms\n", (double)(t1 - t0) / 1e6);
        munmap(w, GUEST_SIZE);
    }

    // userfaultfd
#ifdef SYS_userfaultfd
    errno = 0;
    int uffd = (int)syscall(SYS_userfaultfd, O_CLOEXEC | O_NONBLOCK | UFFD_USER_MODE_ONLY);
    if (uffd >= 0) {
        printf("userfaultfd(USER_MODE_ONLY): OK (fd=%d)\n", uffd);
        close(uffd);
    } else {
        printf("userfaultfd(USER_MODE_ONLY): FAIL (%s)\n", strerror(errno));
    }
#else
    printf("userfaultfd: SYS_userfaultfd undefined\n");
#endif

    // process_vm_readv self-read
    uint64_t magic = 0xCAFEBABE11223344ull, out = 0;
    struct iovec loc = {&out, sizeof out}, rem = {&magic, sizeof magic};
    errno = 0;
    ssize_t rv = process_vm_readv(getpid(), &loc, 1, &rem, 1, 0);
    printf("process_vm_readv_self: %s (got=%zd match=%s)\n",
           rv == (ssize_t)sizeof out ? "OK" : strerror(errno), rv, out == magic ? "YES" : "NO");

    // clock_nanosleep precision (1 ms target)
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    uint64_t target = (uint64_t)a.tv_sec * 1000000000ull + a.tv_nsec + 1000000ull;
    struct timespec tgt = {(time_t)(target / 1000000000ull), (long)(target % 1000000000ull)};
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &tgt, NULL);
    clock_gettime(CLOCK_MONOTONIC, &b);
    uint64_t dt_us = ((uint64_t)b.tv_sec * 1000000000ull + b.tv_nsec - (target - 1000000ull)) / 1000;
    printf("clock_nanosleep_1ms: actual=%llu us\n", (unsigned long long)dt_us);

    // TLS
    printf("thread_local_tls: %s\n", g_tls_probe == 0x123456789ABCDEF0ull ? "OK" : "FAIL");
    // 16-byte atomic check (LDXP/STXP)
    __uint128_t a128 = 0x0123456789ABCDEFull;
    __uint128_t old = __sync_val_compare_and_swap(&a128, a128, ((__uint128_t)1 << 64) | 2);
    printf("atomic_128_cas: %s\n", (old == 0x0123456789ABCDEFull && (uint64_t)(a128 >> 64) == 1) ? "OK" : "FAIL");
}

#ifdef HAVE_VULKAN_H
static bool has_ext(const VkExtensionProperties *e, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; i++) if (!strcmp(e[i].extensionName, name)) return true;
    return false;
}
#endif

static void probe_vulkan(void) {
    printf("\n=== VULKAN ===\n");
#ifndef HAVE_VULKAN_H
    printf("built without vulkan.h\n");
#else
    const char *libname =
#ifdef __ANDROID__
        "libvulkan.so";
#else
        "libvulkan.so.1";
#endif
    void *lib = dlopen(libname, RTLD_NOW | RTLD_LOCAL);
    if (!lib) { printf("dlopen(%s) FAIL: %s\n", libname, dlerror()); return; }
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    if (!gipa) { printf("dlsym vkGetInstanceProcAddr FAIL\n"); return; }
    PFN_vkCreateInstance create_inst = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    PFN_vkEnumerateInstanceVersion enum_ver = (PFN_vkEnumerateInstanceVersion)gipa(NULL, "vkEnumerateInstanceVersion");
    uint32_t iver = VK_API_VERSION_1_0;
    if (enum_ver) enum_ver(&iver);
    printf("loader_api: %u.%u.%u\n", VK_API_VERSION_MAJOR(iver), VK_API_VERSION_MINOR(iver), VK_API_VERSION_PATCH(iver));
    uint32_t req_api = iver >= VK_API_VERSION_1_3 ? VK_API_VERSION_1_3 : iver >= VK_API_VERSION_1_2 ? VK_API_VERSION_1_2 : VK_API_VERSION_1_1;
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "PokeV-Diag", .apiVersion = req_api};
    VkInstanceCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app};
    VkInstance inst = VK_NULL_HANDLE;
    VkResult r = create_inst(&ci, NULL, &inst);
    if (r != VK_SUCCESS) { printf("vkCreateInstance FAIL: %d\n", r); return; }

    PFN_vkEnumeratePhysicalDevices enum_pd = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties props_fn = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkGetPhysicalDeviceProperties2 props2_fn = (PFN_vkGetPhysicalDeviceProperties2)gipa(inst, "vkGetPhysicalDeviceProperties2");
    PFN_vkGetPhysicalDeviceFeatures2 feat2_fn = (PFN_vkGetPhysicalDeviceFeatures2)gipa(inst, "vkGetPhysicalDeviceFeatures2");
    PFN_vkGetPhysicalDeviceMemoryProperties mem_fn = (PFN_vkGetPhysicalDeviceMemoryProperties)gipa(inst, "vkGetPhysicalDeviceMemoryProperties");
    PFN_vkEnumerateDeviceExtensionProperties dext_fn = (PFN_vkEnumerateDeviceExtensionProperties)gipa(inst, "vkEnumerateDeviceExtensionProperties");
    PFN_vkDestroyInstance destroy_inst = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");

    uint32_t npd = 0;
    enum_pd(inst, &npd, NULL);
    printf("gpu_count: %u\n", npd);
    if (!npd) { destroy_inst(inst, NULL); return; }
    VkPhysicalDevice *pds = calloc(npd, sizeof *pds);
    enum_pd(inst, &npd, pds);

    for (uint32_t i = 0; i < npd; i++) {
        VkPhysicalDeviceProperties p;
        props_fn(pds[i], &p);
        printf("gpu[%u]: %s | vendor=0x%04x device=0x%04x type=%u api=%u.%u.%u\n",
               i, p.deviceName, p.vendorID, p.deviceID, p.deviceType,
               VK_API_VERSION_MAJOR(p.apiVersion), VK_API_VERSION_MINOR(p.apiVersion), VK_API_VERSION_PATCH(p.apiVersion));
        printf("  limits: maxStorageBufferRange=%u maxBoundDescriptorSets=%u maxPerStageSampledImages=%u maxPerStageStorageBuffers=%u\n",
               p.limits.maxStorageBufferRange, p.limits.maxBoundDescriptorSets,
               p.limits.maxPerStageDescriptorSampledImages, p.limits.maxPerStageDescriptorStorageBuffers);
        if (props2_fn) {
            VkPhysicalDeviceDriverProperties dp = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
            VkPhysicalDeviceProperties2 p2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &dp};
            props2_fn(pds[i], &p2);
            printf("  driver: %s | %s (id=%u)\n", dp.driverName, dp.driverInfo, dp.driverID);
        }
        VkPhysicalDeviceMemoryProperties mp;
        mem_fn(pds[i], &mp);
        for (uint32_t h = 0; h < mp.memoryHeapCount; h++)
            printf("  heap[%u]: %.1f MiB flags=0x%x\n", h, (double)mp.memoryHeaps[h].size / (1024.0 * 1024.0), mp.memoryHeaps[h].flags);

        uint32_t ne = 0;
        dext_fn(pds[i], NULL, &ne, NULL);
        VkExtensionProperties *ep = calloc(ne ? ne : 1, sizeof *ep);
        dext_fn(pds[i], NULL, &ne, ep);
        const char *check_exts[] = {
            "VK_EXT_external_memory_host",
            "VK_EXT_map_memory_placed",
            "VK_KHR_map_memory2",
            "VK_KHR_external_memory_fd",
            "VK_EXT_external_memory_dma_buf",
            "VK_EXT_vertex_input_dynamic_state",
            "VK_EXT_robustness2",
            "VK_EXT_custom_border_color",
            "VK_EXT_vertex_attribute_divisor",
            "VK_KHR_dynamic_rendering",
            "VK_KHR_synchronization2",
            "VK_KHR_maintenance7",
            "VK_EXT_extended_dynamic_state",
            "VK_EXT_extended_dynamic_state2",
            "VK_EXT_extended_dynamic_state3",
            "VK_EXT_graphics_pipeline_library",
            "VK_EXT_memory_budget",
            "VK_KHR_present_id",
            "VK_KHR_present_wait",
            "VK_EXT_device_fault",
        };
        printf("  extensions (%u total):\n", ne);
        for (size_t k = 0; k < sizeof check_exts / sizeof *check_exts; k++)
            printf("    %-38s %s\n", check_exts[k], has_ext(ep, ne, check_exts[k]) ? "YES" : "NO");
        free(ep);

        if (feat2_fn) {
            VkPhysicalDeviceVulkan13Features f13 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
            VkPhysicalDeviceVulkan12Features f12 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, .pNext = &f13};
            VkPhysicalDeviceVulkan11Features f11 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, .pNext = &f12};
            VkPhysicalDeviceFeatures2 f2 = {.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &f11};
            feat2_fn(pds[i], &f2);
            printf("  features:\n");
            printf("    geometryShader=%d samplerAnisotropy=%d robustBufferAccess=%d\n",
                   f2.features.geometryShader, f2.features.samplerAnisotropy, f2.features.robustBufferAccess);
            printf("    textureCompressionBC=%d textureCompressionASTC_LDR=%d textureCompressionETC2=%d\n",
                   f2.features.textureCompressionBC, f2.features.textureCompressionASTC_LDR, f2.features.textureCompressionETC2);
            printf("    storageBuffer16BitAccess=%d\n", f11.storageBuffer16BitAccess);
            printf("    timelineSemaphore=%d bufferDeviceAddress=%d shaderInt8=%d scalarBlockLayout=%d\n",
                   f12.timelineSemaphore, f12.bufferDeviceAddress, f12.shaderInt8, f12.scalarBlockLayout);
            printf("    uniformAndStorageBuffer8BitAccess=%d storageBuffer8BitAccess=%d\n",
                   f12.uniformAndStorageBuffer8BitAccess, f12.storageBuffer8BitAccess);
            printf("    samplerMirrorClampToEdge=%d samplerFilterMinmax=%d shaderOutputLayer=%d shaderOutputViewportIndex=%d\n",
                   f12.samplerMirrorClampToEdge, f12.samplerFilterMinmax, f12.shaderOutputLayer, f12.shaderOutputViewportIndex);
            printf("    dynamicRendering=%d synchronization2=%d subgroupSizeControl=%d\n",
                   f13.dynamicRendering, f13.synchronization2, f13.subgroupSizeControl);
            printf("    shaderDemoteToHelperInvocation=%d shaderTerminateInvocation=%d maintenance4=%d\n",
                   f13.shaderDemoteToHelperInvocation, f13.shaderTerminateInvocation, f13.maintenance4);
        }
    }
    free(pds);
    destroy_inst(inst, NULL);
#endif
}

int main(void) {
    print_sys_info();
    probe_maps_and_va();
    probe_linux_features();
    probe_vulkan();
    return 0;
}
