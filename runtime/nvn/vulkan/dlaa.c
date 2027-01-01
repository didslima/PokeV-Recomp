// NVIDIA DLAA for the temporal anti-aliasing (exec.c fsr2_copy, F1 > Video > Temporal anti-aliasing): DLSS at the scene's
// own size, fed what FSR 2 is fed - the jittered picture, the scene depth (reversed), the camera's motion vectors.
//
// No NVIDIA SDK code or header is compiled in. NGX is loaded at run time from the driver's NGX core (_nvngx.dll, found
// through HKLM\SOFTWARE\NVIDIA Corporation\Global\NGXCore); the DLSS model (nvngx_dlss.dll) is loaded by NGX from the
// folder of PokeV-Recomp.exe. The few NGX types used are declared here from the SDK's documented ABI. This follows
// totk-pc-recomp's runtime/vk_dlaa.c (valentderah, MIT licence), adapted to this backend; brought over from ZA Recomp
// (github.com/Hexveil404/PokeZ-ARecomp runtime/nvn/vulkan/dlaa.c), whose temporal anti-aliasing this one is.
//
// NGX parameters use MSVC's vtable order on Windows and Itanium's on Linux.
// Check each layout with a parameter round trip before querying the driver.
#include "vk_dlaa.h"
#include "../../rt.h"
#include "../../settings.h"

#if defined(_WIN32) || (defined(__linux__) && defined(__x86_64__))
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#include <dirent.h>
#include <limits.h>
#include "../../paths.h"
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef int NgxResult;  // NVSDK_NGX_Result: 1 success, 0xBAD00000 | n failures
#define NGX_OK(r) (((unsigned)(r) & 0xFFF00000u) != 0xBAD00000u)
#define NGX_VERSION_API 0x15
#define NGX_FEATURE_SUPERSAMPLING 1
#define NGX_FEATURE_FRAME_GENERATION 11
#define NGX_APP 231313132ull
#define NGX_PERFQ_MAXQUALITY 2
#define NGX_PERFQ_DLAA 5
// NVSDK_NGX_DLSS_Feature_Flags: motion vectors at the render size, reversed depth. The game's picture is tone-mapped
// already: no IsHDR, no auto exposure; the scene's light before its post-processing (VkFsr2Frame.hdr) is HDR, its
// exposure the game's own after it: DLSS measures one itself
#define NGX_FLAG_IS_HDR (1 << 0)
#define NGX_FLAG_AUTO_EXPOSURE (1 << 6)
#define NGX_FLAG_MV_LOWRES (1 << 1)
#define NGX_FLAG_DEPTH_INVERTED (1 << 3)

typedef struct NgxParam NgxParam;
typedef struct NgxHandle NgxHandle;
typedef struct { void *slot[17]; } NgxParamVtbl;
struct NgxParam { const NgxParamVtbl *vt; };
typedef struct {  // NVSDK_NGX_ImageViewInfo_VK
    VkImageView view;
    VkImage image;
    VkImageSubresourceRange range;
    VkFormat format;
    unsigned width, height;
} NgxImageView;
typedef struct {  // NVSDK_NGX_Resource_VK
    union { NgxImageView img; struct { VkBuffer buffer; unsigned bytes; } buf; } r;
    int type;  // 0 image view, 1 buffer
    _Bool rw;
} NgxResourceVK;

typedef NgxResult (*PFN_Init)(unsigned long long app, const wchar_t *path, VkInstance, VkPhysicalDevice, VkDevice,
                              PFN_vkGetInstanceProcAddr, PFN_vkGetDeviceProcAddr, int version, const void *info);
// NVSDK_NGX_FeatureCommonInfo: the folders the DLSS model is looked for in, and NGX's log
typedef struct {
    struct { const wchar_t *const *path; unsigned n; } paths;  // NVSDK_NGX_PathListInfo
    void *internal;
    struct { void (*callback)(const char *msg, int level, int feature); int min_level; _Bool other_sinks_off; } log;
} NgxCommonInfo;
// NVSDK_NGX_FeatureDiscoveryInfo with an application id, and the two calls that take it: what one feature needs
typedef struct {
    int sdk, feature;
    struct { int type; union { struct { const char *id; int engine; const char *version; } project; unsigned long long app; } v; } id;
    const wchar_t *path;
    const void *info;
} NgxDiscovery;
typedef NgxResult (*PFN_FeatInstExt)(const NgxDiscovery *, uint32_t *, VkExtensionProperties **);
typedef NgxResult (*PFN_FeatDevExt)(VkInstance, VkPhysicalDevice, const NgxDiscovery *, uint32_t *, VkExtensionProperties **);
typedef NgxResult (*PFN_ReqExt)(unsigned *ni, const char ***ie, unsigned *nd, const char ***de);
typedef NgxResult (*PFN_Params)(NgxParam **);
typedef NgxResult (*PFN_DestroyParams)(NgxParam *);
typedef NgxResult (*PFN_Create)(VkCommandBuffer, int feature, NgxParam *, NgxHandle **);
typedef NgxResult (*PFN_Evaluate)(VkCommandBuffer, const NgxHandle *, const NgxParam *, void *callback);
typedef NgxResult (*PFN_Release)(NgxHandle *);

static struct {
    void *core;
    PFN_FeatInstExt inst_ext;
    PFN_FeatDevExt dev_ext;
    PFN_Init init;
    PFN_ReqExt req_ext;
    PFN_Params caps, alloc_params;
    PFN_DestroyParams destroy_params;
    PFN_Create create;
    PFN_Evaluate evaluate;
    PFN_Release release;
    bool tried, loaded, available, failed;
    NgxParam *params;
    // DLSS features, each with its own history and size (made again when that changes): [0] the scene's, [1] / [2]
    // the clothing screen's character - its colour and its alpha (exec.c pv_resolve)
    NgxHandle *feat[3];
    uint32_t fw[3], fh[3];
    bool fhdr[3];
    // [1] / [2]: that feature couldn't be made - not tried again this run (the menu asked for it every frame: two
    // creation calls and a log line each time). The scene's own failure is N.failed (DLAA off).
    bool sfail[3];
    bool rr_available, nr_available;
    NgxParam *rr_params;
    NgxHandle *rr;
    uint32_t rw, rh;
    NgxHandle *nr;
    NgxParam *nr_params;
    uint32_t nr_w, nr_h;
    bool hdr_failed;  // the scene's-light (HDR) feature failed: that resolve is off for the run, the picture's goes on
} N;

typedef void (*SetI)(NgxParam *, const char *, int);
typedef void (*SetU)(NgxParam *, const char *, unsigned);
typedef void (*SetF)(NgxParam *, const char *, float);
static struct {
    bool available;
    NgxParam *params;
    NgxHandle *feat;
    uint32_t w, h;
    uint64_t at;
} G;

typedef void (*SetU64)(NgxParam *, const char *, unsigned long long);
typedef void (*SetP)(NgxParam *, const char *, void *);
typedef NgxResult (*GetI)(const NgxParam *, const char *, int *);
typedef NgxResult (*GetU)(const NgxParam *, const char *, unsigned *);
typedef NgxResult (*GetF)(const NgxParam *, const char *, float *);
typedef NgxResult (*GetP)(const NgxParam *, const char *, void **);
#ifdef _WIN32
enum { S_P = 0, S_D12, S_D11, S_I, S_U32, S_D, S_F, S_U64, G_P, G_D12, G_D11, G_I, G_U32, G_D, G_F, G_U64 };
#else
enum { S_U64 = 0, S_F, S_D, S_U32, S_I, S_D11, S_D12, S_P, G_U64, G_F, G_D, G_U32, G_I, G_D11, G_D12, G_P };
#endif
static void p_seti(NgxParam *p, const char *n, int v) { ((SetI)p->vt->slot[S_I])(p, n, v); }
static void p_setu(NgxParam *p, const char *n, unsigned v) { ((SetU)p->vt->slot[S_U32])(p, n, v); }
static void p_setf(NgxParam *p, const char *n, float v) { ((SetF)p->vt->slot[S_F])(p, n, v); }
static void p_setull(NgxParam *p, const char *n, unsigned long long v) { ((SetU64)p->vt->slot[S_U64])(p, n, v); }
static void p_setp(NgxParam *p, const char *n, void *v) { ((SetP)p->vt->slot[S_P])(p, n, v); }
static bool p_geti(const NgxParam *p, const char *n, int *v) { return NGX_OK(((GetI)p->vt->slot[G_I])(p, n, v)); }
static bool p_getu(const NgxParam *p, const char *n, unsigned *v) { return NGX_OK(((GetU)p->vt->slot[G_U32])(p, n, v)); }
static bool p_getf(const NgxParam *p, const char *n, float *v) { return NGX_OK(((GetF)p->vt->slot[G_F])(p, n, v)); }
static bool p_getp(const NgxParam *p, const char *n, void **v) { return NGX_OK(((GetP)p->vt->slot[G_P])(p, n, v)); }

bool vk_dlaa_wanted(void) {
#ifndef _WIN32
    return false;  // Linux uses the shared NGX loader for FG only.
#else
    static int wanted = -1;
    if (wanted < 0) {
        const char *e = getenv("LARECOMP_DLAA");
        wanted = e && *e ? atoi(e) != 0 : g_settings.taa == TAA_DLAA;
        const char *rr=getenv("LARECOMP_WORLD_RR");
        if (rr && atoi(rr)) wanted=1;
    }
    return wanted;
#endif
}

#ifndef _WIN32
static const char *fg_model_dir(void) {
    const char *override = getenv("LARECOMP_DLSS_PATH");
    return override && *override ? override : rt_data_root();
}
static NgxCommonInfo model_info(void) {
    static wchar_t path[PATH_MAX];
    static const wchar_t *paths[] = {path};
    NgxCommonInfo info = {0};
    size_t n = mbstowcs(path, fg_model_dir(), PATH_MAX);
    if (n != (size_t)-1 && n < PATH_MAX) {
        info.paths.path = paths;
        info.paths.n = 1;
    }
    info.log.other_sinks_off = true;
    return info;
}
#endif

bool vk_dlssg_wanted(void) {
    static int wanted = -1;
    if (wanted >= 0) return wanted;
    const char *override = getenv("LARECOMP_FG");
    wanted = 0;
    if (override ? strcmp(override, "dlss") != 0 : g_settings.frame_generation != FG_DLSS)
        return false;
#ifdef _WIN32
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (n && n < MAX_PATH) {
        while (n && path[n - 1] != L'\\') n--;
        const wchar_t model[] = L"nvngx_dlssg.dll";
        if (n + sizeof model / sizeof *model <= MAX_PATH) {
            wcscpy(path + n, model);
            DWORD attr = GetFileAttributesW(path);
            wanted = attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
        }
    }
#else
    DIR *dir = opendir(fg_model_dir());
    if (dir) {
        static const char prefix[] = "libnvidia-ngx-dlssg.so";
        for (struct dirent *file; (file = readdir(dir));)
            if (!strncmp(file->d_name, prefix, sizeof prefix - 1) &&
                (!file->d_name[sizeof prefix - 1] || file->d_name[sizeof prefix - 1] == '.')) {
                wanted = 1;
                break;
            }
        closedir(dir);
    }
#endif
    if (!wanted) LOG("[dlssg] model library missing at startup\n");
    return wanted;
}

static bool ngx_wanted(void) { return vk_dlssg_wanted() || vk_dlaa_wanted(); }

static bool core_load(void) {
    if (N.tried) return N.loaded;
    N.tried = true;
#ifdef _WIN32
    char dir[MAX_PATH] = {0}, path[MAX_PATH + 32];
    DWORD n = sizeof dir;
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\NVIDIA Corporation\\Global\\NGXCore", "FullPath", RRF_RT_REG_SZ, NULL,
                     dir, &n) != ERROR_SUCCESS) {
        LOG("[dlaa] the driver has no NGX core (no NVIDIA RTX driver): DLAA off\n");
        return false;
    }
    snprintf(path, sizeof path, "%s\\_nvngx.dll", dir);
    N.core = LoadLibraryA(path);
    if (!N.core) {
        LOG("[dlaa] cannot load %s (error %lu): DLAA off\n", path, GetLastError());
        return false;
    }
#define FN(f, name) N.f = (void *)GetProcAddress((HMODULE)N.core, name)
#else
    const char *path = "libnvidia-ngx.so.1";
    N.core = dlopen(path, RTLD_NOW | RTLD_GLOBAL);
    if (!N.core) {
        LOG("[dlssg] cannot load %s: %s\n", path, dlerror());
        return false;
    }
#define FN(f, name) N.f = (void *)dlsym(N.core, name)
#endif
    FN(init, "NVSDK_NGX_VULKAN_Init_Ext2");
    FN(req_ext, "NVSDK_NGX_VULKAN_RequiredExtensions");
    FN(caps, "NVSDK_NGX_VULKAN_GetCapabilityParameters");
    FN(alloc_params, "NVSDK_NGX_VULKAN_AllocateParameters");
    FN(destroy_params, "NVSDK_NGX_VULKAN_DestroyParameters");
    FN(create, "NVSDK_NGX_VULKAN_CreateFeature");
    FN(evaluate, "NVSDK_NGX_VULKAN_EvaluateFeature");
    FN(release, "NVSDK_NGX_VULKAN_ReleaseFeature");
    FN(inst_ext, "NVSDK_NGX_VULKAN_GetFeatureInstanceExtensionRequirements");
    FN(dev_ext, "NVSDK_NGX_VULKAN_GetFeatureDeviceExtensionRequirements");
#undef FN
    if (!N.init || !N.req_ext || !N.caps || !N.alloc_params || !N.destroy_params || !N.create || !N.evaluate || !N.release) {
        LOG("[dlaa] the NGX core %s lacks Vulkan entry points: DLAA off\n", path);
        return false;
    }
    N.loaded = true;
    LOG("[dlaa] NGX core %s\n", path);
    return true;
}

static bool listed(const char *const *list, uint32_t n, const char *s) {
    for (uint32_t i = 0; i < n; i++)
        if (!strcmp(list[i], s)) return true;
    return false;
}

// What frame generation needs besides (without its list, no more than DLSS's own): the instance's extensions, or with phys
// the device's. (After mkw-recomp's vk_temporal.c, see the section on it below.) Returns how many are in out
static unsigned dlssg_exts(VkInstance inst, VkPhysicalDevice phys, VkExtensionProperties out[16]) {
    if (!vk_dlssg_wanted() || !(phys ? (void *)N.dev_ext : (void *)N.inst_ext)) return 0;
    static wchar_t dir[1024];
#ifdef _WIN32
    DWORD len = GetModuleFileNameW(NULL, dir, 1024);
    while (len && dir[len - 1] != L'\\') len--;
    dir[len] = 0;
#else
    size_t len = mbstowcs(dir, rt_data_root(), 1024);
    if (len == (size_t)-1 || len >= 1024) return 0;
#endif
    NgxDiscovery d;
    memset(&d, 0, sizeof d);
#ifndef _WIN32
    NgxCommonInfo info = model_info();  // (or NGX looks for the library beside the program alone)
    d.info = &info;
#endif
    d.sdk = NGX_VERSION_API, d.feature = NGX_FEATURE_FRAME_GENERATION, d.id.v.app = NGX_APP, d.path = dir;
    uint32_t n = 0;
    VkExtensionProperties *p = NULL;
    NgxResult r = phys ? N.dev_ext(inst, phys, &d, &n, &p) : N.inst_ext(&d, &n, &p);
    if (!NGX_OK(r) || !p) {
        if (!NGX_OK(r)) LOG("[dlssg] NGX doesn't say which %s extensions it needs (%08x)\n", phys ? "device" : "instance", (unsigned)r);
        return 0;
    }
    if (n > 16) n = 16;
    memcpy(out, p, n * sizeof *out);
    return n;
}

static bool dlssg_lacks;  // an extension frame generation asks for isn't there: it stays off (dlssg_init)

// (one the loader doesn't have would fail vkCreateInstance, so the game wouldn't start, with frame generation off as well)
void vk_dlaa_instance_exts(const char **ext, uint32_t *n, uint32_t max) {
    unsigned ni = 0, nd = 0;
    const char **ie = NULL, **de = NULL;
    if (!ngx_wanted() || !core_load() || !NGX_OK(N.req_ext(&ni, &ie, &nd, &de))) return;
    static VkExtensionProperties kept[16];  // (NGX's list may not outlive the call)
    unsigned k = dlssg_exts(VK_NULL_HANDLE, VK_NULL_HANDLE, kept);
    uint32_t nhave = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &nhave, NULL);
    VkExtensionProperties *have = calloc(nhave ? nhave : 1, sizeof *have);
    if (!have || vkEnumerateInstanceExtensionProperties(NULL, &nhave, have) < 0) nhave = 0;
    for (unsigned i = 0; i < ni + k; i++) {
        const char *e = i < ni ? ie[i] : kept[i - ni].extensionName;
        if (listed(ext, *n, e)) continue;
        bool ok = false;
        for (uint32_t h = 0; h < nhave && !ok; h++) ok = !strcmp(have[h].extensionName, e);
        if (ok && *n < max) { ext[(*n)++] = e; continue; }
        LOG("[%s] the Vulkan loader lacks %s, which NGX asks for\n", i < ni ? "dlaa" : "dlssg", e);
        if (i >= ni) dlssg_lacks = true;
    }
    free(have);
}

void vk_dlaa_device_exts(VkInstance inst, VkPhysicalDevice phys, const VkExtensionProperties *have, uint32_t nhave, const char **ext,
                         uint32_t *n, uint32_t max) {
    unsigned ni = 0, nd = 0;
    const char **ie = NULL, **de = NULL;
    if (!ngx_wanted() || !core_load() || !NGX_OK(N.req_ext(&ni, &ie, &nd, &de))) return;
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(phys, &props);
    bool fg = props.vendorID == 0x10de && vk_dlssg_wanted();
    static VkExtensionProperties kept[16];
    unsigned nk = fg ? dlssg_exts(inst, phys, kept) : 0;
    // Some driver cores decline discovery outside the SDK. In that case the
    // Vulkan DLSS-G backend needs the KHR spelling of buffer device address.
    if (fg && !nk) {
        kept[0] = (VkExtensionProperties){VK_KHR_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME, 1};
        nk = 1;
    }
    for (unsigned i = 0; i < nd + nk; i++) {
        const char *e = i < nd ? de[i] : kept[i - nd].extensionName;
        if (fg && !strcmp(e, VK_EXT_BUFFER_DEVICE_ADDRESS_EXTENSION_NAME)) continue;
        bool ok = false;
        for (uint32_t k = 0; k < nhave && !ok; k++) ok = !strcmp(have[k].extensionName, e);
        if (i >= nd) LOG("[dlssg] device extension %s\n", e);
        if (!ok) LOG("[dlaa] the device lacks %s, which NGX asks for\n", e);
        else if (!listed(ext, *n, e) && *n < max) ext[(*n)++] = e;
        if (i >= nd && !listed(ext, *n, e)) dlssg_lacks = true;
    }
}

static bool vtable_ok(void) {
    NgxParam *p = NULL;
    if (!NGX_OK(N.alloc_params(&p)) || !p) return false;
    int i = 0;
    unsigned u = 0;
    float f = 0;
    void *v = NULL;
    p_seti(p, "PV.Test.I", -12345);
    p_setu(p, "PV.Test.U", 4000000000u);
    p_setf(p, "PV.Test.F", 1.25f);
    p_setp(p, "PV.Test.P", (void *)p);
    bool ok = p_geti(p, "PV.Test.I", &i) && i == -12345 && p_getu(p, "PV.Test.U", &u) && u == 4000000000u &&
              p_getf(p, "PV.Test.F", &f) && f == 1.25f && p_getp(p, "PV.Test.P", &v) && v == (void *)p;
    if (N.destroy_params) N.destroy_params(p);
    if (!ok) LOG("[dlaa] NGX parameter layout check failed (i=%d u=%u f=%g p=%p): DLAA off\n", i, u, f, v);
    return ok;
}

void vk_dlaa_init(VkInstance inst, VkPhysicalDevice phys, VkDevice dev) {
    if (!ngx_wanted()) return;
    // (DirectX 12: Dozen's device isn't NVIDIA's Vulkan one, NGX can't run on it - #169; the F1 row says so)
    VkPhysicalDeviceProperties pp;
    vkGetPhysicalDeviceProperties(phys, &pp);
    if (!strncmp(pp.deviceName, "Microsoft Direct3D12", 20)) {
        LOG("[dlaa] Graphics API DirectX 12 (%s): DLAA needs Vulkan, off\n", pp.deviceName);
        return;
    }
    if (pp.vendorID != 0x10de || !core_load()) return;
#ifdef _WIN32
    wchar_t wdir[MAX_PATH];
    DWORD len = GetModuleFileNameW(NULL, wdir, MAX_PATH);
    while (len && wdir[len - 1] != L'\\') len--;
    wdir[len] = 0;
    // 231313132: the application id NVIDIA's DLSS samples use for builds without an NVIDIA-issued id
    NgxResult r = N.init(231313132ull, wdir, inst, phys, dev, vkGetInstanceProcAddr, vkGetDeviceProcAddr, NGX_VERSION_API, NULL);
#else
    static wchar_t wdir[PATH_MAX];
    size_t len = mbstowcs(wdir, rt_data_root(), PATH_MAX);
    if (len == (size_t)-1 || len >= PATH_MAX) return;
    NgxCommonInfo info = model_info();
    NgxResult r = N.init(NGX_APP, wdir, inst, phys, dev, vkGetInstanceProcAddr, vkGetDeviceProcAddr, NGX_VERSION_API, &info);
#endif
    if (!NGX_OK(r)) {
        LOG("[dlaa] NGX init failed (%08x): DLAA off\n", (unsigned)r);
        return;
    }
    if (!vtable_ok()) return;
    NgxParam *caps = NULL;
    int avail = 0, driver = 0;
    if (NGX_OK(N.caps(&caps)) && caps) {
        int fg = 0;
        G.available = vk_dlssg_wanted() && !dlssg_lacks && p_geti(caps, "FrameGeneration.Available", &fg) && fg == 1;
        if (vk_dlssg_wanted()) LOG("[dlssg] %s\n", G.available ? "available" : "unavailable on this GPU or driver");
        p_geti(caps, "SuperSampling.Available", &avail);
        const char *rr=getenv("LARECOMP_WORLD_RR");
        if (vk_dlaa_wanted() && rr && atoi(rr)) {
            int supported=0, init=0, update=0;
            p_geti(caps,"SuperSamplingDenoising.FeatureInitResult",&init);
            p_geti(caps,"SuperSamplingDenoising.NeedsUpdatedDriver",&update);
            N.rr_available=p_geti(caps,"SuperSamplingDenoising.Available",&supported) && supported && !update;
            LOG("[rr] feature 13 available=%d init=%08x update=%d\n",N.rr_available,(unsigned)init,update);
        }
        const char *nr = getenv("LARECOMP_DLSSNR");
        if (nr && atoi(nr)) {
            int supported = 0, init = 0, update = 0;
            p_geti(caps, "DLSSNR.FeatureInitResult", &init);
            p_geti(caps, "DLSSNR.NeedsUpdatedDriver", &update);
            N.nr_available = p_geti(caps, "DLSSNR.Available", &supported) && supported && !update;
            LOG("[nr] feature 18 available=%d init=%08x update=%d\n", N.nr_available, (unsigned)init, update);
        }
        p_geti(caps, "SuperSampling.NeedsUpdatedDriver", &driver);
    }
    N.available = avail != 0;
    if (caps && N.destroy_params) N.destroy_params(caps);
    if (vk_dlaa_wanted()) LOG("[dlaa] NGX up; DLSS %s%s\n", avail ? "available" : "NOT available (is nvngx_dlss.dll next to PokeV-Recomp.exe?)",
        driver ? "; the driver needs an update" : "");
}

bool vk_dlaa_available(void) { return vk_dlaa_wanted() && N.available && !N.failed; }
bool vk_dlaa_slot_usable(int slot) { return vk_dlaa_available() && !(slot > 0 && slot < 3 && N.sfail[slot]); }
// DLAA can resolve the scene's light before the game's post-processing (exec.c fsr2_scene_on): not once that failed
bool vk_dlaa_scene_available(void) { return vk_dlaa_available() && !N.hdr_failed; }

static NgxResourceVK res_image(VkImageView v, VkImage img, VkFormat f, uint32_t w, uint32_t h, VkImageAspectFlags a, bool rw) {
    NgxResourceVK r;
    memset(&r, 0, sizeof r);
    r.r.img = (NgxImageView){v, img, {a, 0, 1, 0, 1}, f, w, h};
    r.type = 0;
    r.rw = rw;
    return r;
}

static bool fail(const char *what, NgxResult r) {
    LOG("[dlaa] %s failed (%08x): DLAA off for this run\n", what, (unsigned)r);
    N.failed = true;
    return false;
}

// A failure of the HDR feature alone (flags, output format, evaluation): only the early resolve of the scene's light
// goes, for the run - not tried again every frame - and the picture's own resolve (the SDR feature, as before this
// path) takes over. Whatever else fails still switches DLAA off (fail)
static bool hdr_fail(const char *what, NgxResult r) {
    LOG("[dlaa] %s failed (%08x) for the scene's light: resolved at the picture, as before\n", what, (unsigned)r);
    N.hdr_failed = true;
    return false;
}

static int fail_hdr(void) {
    static int v = -1;
    if (v < 0) v = getenv("LARECOMP_DLAA_FAIL_HDR") ? atoi(getenv("LARECOMP_DLAA_FAIL_HDR")) : 0;
    return v;
}

// Vulkan NGX feature 18. Parameter names checked against Longshot's
// gpu/vk/vk_dlss.cpp. Only use the installed driver's capability path.
bool vk_nr_available(void) { return N.nr_available && vk_dlaa_available(); }

bool vk_nr_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f) {
    if (!vk_nr_available() || f->hdr || f->slot || f->w != f->ow || f->h != f->oh) return false;
    bool reset = f->reset;
    if (N.nr && (f->w != N.nr_w || f->h != N.nr_h)) {
        vkDeviceWaitIdle(dev);
        N.release(N.nr);
        N.nr = NULL;
        if (N.destroy_params) N.destroy_params(N.nr_params);
        N.nr_params = NULL;
    }
    NgxResult result;
    if (!N.nr) {
        result = N.alloc_params(&N.nr_params);
        NgxParam *p = N.nr_params;
        if (!NGX_OK(result) || !p) goto failed;
        p_setu(p, "CreationNodeMask", 1);
        p_setu(p, "VisibilityNodeMask", 1);
        p_setu(p, "DLSSNR.Enabled", 1);
        p_setu(p, "DLSSNR.Width", f->w);
        p_setu(p, "DLSSNR.Height", f->h);
        p_setu(p, "DLSSNR.Hint.Render.Preset", 0);
        p_setu(p, "DLSSNR.Style", 0);
        p_setu(p, "DLSSNR.UseAutoMask", 1);
        p_setu(p, "DLSSNR.UICorrection", 0);
        result = N.create(cmd, 18, p, &N.nr);
        if (!NGX_OK(result) || !N.nr) goto failed;
        N.nr_w = f->w;
        N.nr_h = f->h;
        reset = true;
        LOG("[nr] created %ux%u\n", f->w, f->h);
    }
    NgxParam *p = N.nr_params;
    NgxResourceVK resources[] = {
        res_image(f->color_view, f->color, f->color_format, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false),
        res_image(f->depth_view, f->depth, f->depth_format, f->w, f->h, VK_IMAGE_ASPECT_DEPTH_BIT, false),
        res_image(f->mv_view, f->mv, VK_FORMAT_R16G16_SFLOAT, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false),
        res_image(f->out_view, f->out, f->out_format, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, true)
    };
    static const char *names[] = {"DLSSNR.Color", "DLSSNR.Depth", "DLSSNR.MVec", "DLSSNR.Output"};
    for (int i = 0; i < 4; ++i) {
        char key[64];
        p_setp(p, names[i], &resources[i]);
        snprintf(key, sizeof key, "%sSubrectBaseX", names[i]); p_setu(p, key, 0);
        snprintf(key, sizeof key, "%sSubrectBaseY", names[i]); p_setu(p, key, 0);
        snprintf(key, sizeof key, "%sSubrectWidth", names[i]); p_setu(p, key, f->w);
        snprintf(key, sizeof key, "%sSubrectHeight", names[i]); p_setu(p, key, f->h);
    }
    p_setu(p, "DLSSNR.DepthInverted", 1);
    p_setu(p, "DLSSNR.Reset", reset);
    p_setf(p, "DLSSNR.MVecScaleX", 1);
    p_setf(p, "DLSSNR.MVecScaleY", 1);
    result = N.evaluate(cmd, N.nr, p, NULL);
    if (!NGX_OK(result)) goto failed;
    static bool logged;
    if (!logged) { LOG("[nr] evaluated neural rendering before HUD\n"); logged = true; }
    return true;
failed:
    LOG("[nr] NGX failed %08x, keeping DLAA\n", (unsigned)result);
    N.nr_available = false;
    return false;
}

bool vk_dlaa_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f) {
    if (!vk_dlaa_available()) return false;
    if (f->hdr && N.hdr_failed) return false;  // (the caller asks vk_dlaa_scene_available first: a late one)
    if (!N.params && !NGX_OK(N.alloc_params(&N.params))) return fail("parameter allocation", 0);
    NgxParam *p = N.params;
    bool reset = f->reset;
    int sl = f->slot > 0 && f->slot < 3 ? f->slot : 0;
    if (N.sfail[sl]) return false;
    if (N.feat[sl] && (N.fw[sl] != f->w || N.fh[sl] != f->h || N.fhdr[sl] != f->hdr)) {  // (another size or kind of input: a new feature)
        vkDeviceWaitIdle(dev);
        N.release(N.feat[sl]);
        N.feat[sl] = NULL;
    }
    if (!N.feat[sl]) {
        p_setu(p, "CreationNodeMask", 1);
        p_setu(p, "VisibilityNodeMask", 1);
        p_setu(p, "Width", f->w);
        p_setu(p, "Height", f->h);
        p_setu(p, "OutWidth", f->ow);
        p_setu(p, "OutHeight", f->oh);
        p_seti(p, "DLSS.Feature.Create.Flags", NGX_FLAG_MV_LOWRES | NGX_FLAG_DEPTH_INVERTED | (f->hdr ? NGX_FLAG_IS_HDR | NGX_FLAG_AUTO_EXPOSURE : 0));
        p_seti(p, "DLSS.Enable.Output.Subrects", 0);
        // the model: LARECOMP_DLAA_PRESET=<n> (NVSDK_NGX_DLSS_Hint_Render_Preset: 0 the DLL's default, 6 F, 10 J, 11 K
        // transformer...), as a hint for every quality value; unset: K (an older DLSS ignores what it doesn't know)
        {
            const char *e = getenv("LARECOMP_DLAA_PRESET");
            unsigned pr = e ? (unsigned)atoi(e) : 11u;
            static const char *const q[] = {"DLAA", "Quality", "Balanced", "Performance", "UltraPerformance", "UltraQuality"};
            char k[64];
            for (int i = 0; i < 6; i++) snprintf(k, sizeof k, "DLSS.Hint.Render.Preset.%s", q[i]), p_setu(p, k, pr);
        }
        // DLAA's quality value; an older DLSS (before it had one) gets Max Quality at the same size
        p_seti(p, "PerfQualityValue", NGX_PERFQ_DLAA);
        // LARECOMP_DLAA_FAIL_SLOT=<n> (test, 1 or 2): feature n's creation taken as failed, as NGX's own failure;
        // LARECOMP_DLAA_FAIL_HDR=1 (test): the scene's-light (HDR) feature's, =2 its evaluation (below)
        static int fail_slot = -1;
        if (fail_slot < 0) fail_slot = getenv("LARECOMP_DLAA_FAIL_SLOT") ? atoi(getenv("LARECOMP_DLAA_FAIL_SLOT")) : 0;
        bool fake = sl ? sl == fail_slot : f->hdr && fail_hdr() == 1;
        NgxResult r = fake ? (NgxResult)0xBAD00005u : N.create(cmd, NGX_FEATURE_SUPERSAMPLING, p, &N.feat[sl]);
        if (!NGX_OK(r) || !N.feat[sl]) {
            N.feat[sl] = NULL;
            p_seti(p, "PerfQualityValue", NGX_PERFQ_MAXQUALITY);
            r = fake ? (NgxResult)0xBAD00005u : N.create(cmd, NGX_FEATURE_SUPERSAMPLING, p, &N.feat[sl]);
            if (!NGX_OK(r) || !N.feat[sl]) {
                N.feat[sl] = NULL;
                if (sl) {  // (the clothing screen's character: only that one goes without - the scene's DLAA stays)
                    N.sfail[sl] = true;  // (sticky: logged once, never asked for again - vk_dlaa_slot_usable)
                    LOG("[dlaa] DLSS feature %d creation failed (%08x): the clothing screen's character without DLAA for "
                        "this run\n", sl, (unsigned)r);
                    return false;
                }
                return f->hdr ? hdr_fail("DLSS feature creation", r) : fail("DLSS feature creation", r);
            }
            LOG("[dlaa] this DLSS has no DLAA quality value: Max Quality at the scene's size\n");
        }
        N.fw[sl] = f->w, N.fh[sl] = f->h, N.fhdr[sl] = f->hdr;
        reset = true;
        if (sl) LOG("[dlaa] DLSS feature %d (clothing screen's character) created at %ux%u\n", sl, f->w, f->h);
        else LOG("[dlaa] DLSS feature created at %ux%u -> %ux%u%s\n", f->w, f->h, f->ow, f->oh, f->hdr ? " (HDR, auto exposure)" : "");
    }
    NgxResourceVK rc = res_image(f->color_view, f->color, f->color_format, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    NgxResourceVK ro = res_image(f->out_view, f->out, f->out_format, f->ow, f->oh, VK_IMAGE_ASPECT_COLOR_BIT, true);
    NgxResourceVK rz = res_image(f->depth_view, f->depth, f->depth_format, f->w, f->h, VK_IMAGE_ASPECT_DEPTH_BIT, false);
    NgxResourceVK rm = res_image(f->mv_view, f->mv, VK_FORMAT_R16G16_SFLOAT, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    // LARECOMP_DLAA_JX / _JY = -1: the jitter handed over the other way on that axis (test)
    static float sx = 0, sy = 0;
    if (!sx) {
        const char *e = getenv("LARECOMP_DLAA_JX"), *g = getenv("LARECOMP_DLAA_JY");
        sx = e ? (float)atof(e) : 1, sy = g ? (float)atof(g) : 1;
    }
    p_setp(p, "Color", &rc);
    p_setp(p, "Output", &ro);
    p_setp(p, "Depth", &rz);
    p_setp(p, "MotionVectors", &rm);
    p_setf(p, "Jitter.Offset.X", f->jx * sx);
    p_setf(p, "Jitter.Offset.Y", f->jy * sy);
    p_setf(p, "Sharpness", 0.0f);
    p_seti(p, "Reset", reset);
    p_setf(p, "MV.Scale.X", 1.0f);  // (pixels, current -> previous, as FSR 2's)
    p_setf(p, "MV.Scale.Y", 1.0f);
    p_setu(p, "DLSS.Render.Subrect.Dimensions.Width", f->w);
    p_setu(p, "DLSS.Render.Subrect.Dimensions.Height", f->h);
    p_setf(p, "DLSS.Pre.Exposure", 1.0f);
    p_setf(p, "DLSS.Exposure.Scale", 1.0f);
    p_setf(p, "FrameTimeDeltaInMsec", f->dt_ms);
    NgxResult r = !sl && f->hdr && fail_hdr() == 2 ? (NgxResult)0xBAD00005u : N.evaluate(cmd, N.feat[sl], p, NULL);
    if (!NGX_OK(r)) {
        if (sl) {
            static int nl;
            if (nl++ < 5) LOG("[dlaa] DLSS feature %d evaluation failed (%08x)\n", sl, (unsigned)r);
            return false;
        }
        return f->hdr ? hdr_fail("DLSS evaluation", r) : fail("DLSS evaluation", r);
    }
    return true;
}

bool vk_rr_available(void) { return N.rr_available; }

static bool rr_fail(const char *where, NgxResult result) {
    N.rr_available=false;
    LOG("[rr] %s failed (%08x), preserving Vulkan result\n",where,(unsigned)result);
    return false;
}

bool vk_rr_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f, VkRrGuides *g) {
    if (!N.rr_available || !f->hdr || f->w!=f->ow || f->h!=f->oh) return false;
    NgxResult r;
    if (!N.rr_params) {
        r=N.alloc_params(&N.rr_params);
        if (!NGX_OK(r) || !N.rr_params) return rr_fail("parameter allocation",r);
    }
    NgxParam *p=N.rr_params;
    if (N.rr && (f->w!=N.rw || f->h!=N.rh)) {
        vkDeviceWaitIdle(dev);
        N.release(N.rr);
        N.rr=NULL;
    }
    bool fresh=!N.rr;
    if (fresh) {
        p_setu(p,"CreationNodeMask",1);
        p_setu(p,"VisibilityNodeMask",1);
        p_setu(p,"Width",f->w);
        p_setu(p,"Height",f->h);
        p_setu(p,"OutWidth",f->ow);
        p_setu(p,"OutHeight",f->oh);
        p_seti(p,"PerfQualityValue",NGX_PERFQ_DLAA);
        p_seti(p,"DLSS.Feature.Create.Flags",NGX_FLAG_MV_LOWRES|NGX_FLAG_DEPTH_INVERTED|NGX_FLAG_IS_HDR|NGX_FLAG_AUTO_EXPOSURE);
        p_seti(p,"DLSS.Enable.Output.Subrects",0);
        p_seti(p,"DLSS.Denoise.Mode",1);
        p_setu(p,"DLSS.Roughness.Mode",1);
        p_setu(p,"DLSS.Use.HW.Depth",1);
        r=N.create(cmd,13,p,&N.rr);
        if (!NGX_OK(r) || !N.rr) return rr_fail("creation",r);
        N.rw=f->w; N.rh=f->h;
    }
    NgxResourceVK in=res_image(f->color_view,f->color,f->color_format,f->w,f->h,VK_IMAGE_ASPECT_COLOR_BIT,false);
    NgxResourceVK out=res_image(f->out_view,f->out,f->out_format,f->w,f->h,VK_IMAGE_ASPECT_COLOR_BIT,true);
    NgxResourceVK depth=res_image(f->depth_view,f->depth,f->depth_format,f->w,f->h,VK_IMAGE_ASPECT_DEPTH_BIT,false);
    NgxResourceVK mv=res_image(f->mv_view,f->mv,VK_FORMAT_R16G16_SFLOAT,f->w,f->h,VK_IMAGE_ASPECT_COLOR_BIT,false);
    NgxResourceVK guide[3];
    for (int i=0;i<3;i++)
        guide[i]=res_image(g->view[i],g->image[i],VK_FORMAT_R16G16B16A16_SFLOAT,f->w,f->h,VK_IMAGE_ASPECT_COLOR_BIT,false);
    p_setp(p,"Color",&in);
    p_setp(p,"Output",&out);
    p_setp(p,"Depth",&depth);
    p_setp(p,"MotionVectors",&mv);
    NgxResourceVK hit;
    if (g->hit)
        hit=res_image(g->hit_view,g->hit,VK_FORMAT_R16_SFLOAT,f->w,f->h,VK_IMAGE_ASPECT_COLOR_BIT,false);
    p_setp(p,"DLSSD.SpecularHitDistance",g->hit?&hit:NULL);
    p_setp(p,"GBuffer.Normals",guide);
    p_setp(p,"DLSS.Input.DiffuseAlbedo",guide+1);
    p_setp(p,"DLSS.Input.SpecularAlbedo",guide+2);
    p_setp(p,"WorldToViewMatrix",g->world_to_view);
    p_setp(p,"ViewToClipMatrix",g->view_to_clip);
    p_setf(p,"Jitter.Offset.X",f->jx);
    p_setf(p,"Jitter.Offset.Y",f->jy);
    p_setf(p,"MV.Scale.X",1);
    p_setf(p,"MV.Scale.Y",1);
    p_seti(p,"Reset",fresh || f->reset);
    p_setu(p,"DLSS.Render.Subrect.Dimensions.Width",f->w);
    p_setu(p,"DLSS.Render.Subrect.Dimensions.Height",f->h);
    p_setf(p,"DLSS.Pre.Exposure",1);
    p_setf(p,"DLSS.Exposure.Scale",1);
    p_setf(p,"FrameTimeDeltaInMsec",f->dt_ms);
    r=N.evaluate(cmd,N.rr,p,NULL);
    if (!NGX_OK(r)) return rr_fail("evaluation",r);
    static unsigned count;
    if (fresh || count==1 || (count%60)==0)
        LOG("[rr] evaluated HDR %ux%u result=%08x count=%u reset=%d hit=%d\n",f->w,f->h,(unsigned)r,count+1,fresh||f->reset,g->hit!=VK_NULL_HANDLE);
    ++count;
    return true;
}

// Adapted from PokeZ-ARecomp and mkw-recomp. See DLSSG-NOTICES.txt.
bool vk_dlssg_available(void) { return G.available; }

// The caller waits for the last submission using this feature before dropping or resizing it.
void vk_dlssg_drop(void) {
    if (G.feat) N.release(G.feat);
    if (G.params && N.destroy_params) N.destroy_params(G.params);
    G.feat = NULL;
    G.params = NULL;
}
static int dlssg_fail(const char *what, NgxResult result) {
    LOG("[dlssg] %s failed (%08x): disabled for this session\n", what, (unsigned)result);
    G.available = false;
    return -1;
}

int vk_dlssg_record(VkCommandBuffer cmd, const VkDlssgFrame *f) {
    if (!G.available) return -1;
    // the camera out of its view x projection, whose clip x, y and w are the view's axes (x and y times the projection's
    // scales) and whose z is a + b / w: the view looks along +z
    const float *m = f->vp;
    float ax[3][3], len[3], t[3], a = 0, pos[3];
    static const int clip[3] = {0, 1, 3};
    for (int k = 0; k < 3; k++) {
        const float *c = m + clip[k];
        len[k] = sqrtf(c[0] * c[0] + c[4] * c[4] + c[8] * c[8]);
        if (!(len[k] > 0) || !isfinite(len[k])) return 0;
        for (int i = 0; i < 3; i++) ax[k][i] = c[i * 4] / len[k];
        t[k] = c[12] / len[k];
    }
    for (int i = 0; i < 3; i++) {
        a += m[i * 4 + 2] * ax[2][i];
        pos[i] = -(t[0] * ax[0][i] + t[1] * ax[1][i] + t[2] * ax[2][i]);
    }
    float sx = len[0] / len[2], sy = len[1] / len[2], b;
    a /= len[2], b = m[14] / len[2] - a * t[2];
    if (!(b > 0) || !isfinite(b)) return 0;
    float near_z = a < 1 && b > 0 ? b / (1 - a) : 0.1f, far_z = a < -1e-7f ? -b / a : 100000;
    // (static: NGX is handed their addresses)
    static float v2c[16], c2v[16], c2p[16], p2c[16];
    static const float same[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    memset(v2c, 0, sizeof v2c), memset(c2v, 0, sizeof c2v);
    v2c[0] = sx, v2c[5] = sy, v2c[10] = a, v2c[11] = 1, v2c[14] = b;
    c2v[0] = 1 / sx, c2v[5] = 1 / sy, c2v[11] = 1 / b, c2v[14] = 1, c2v[15] = -a / b;
    memcpy(c2p, f->to_prev, sizeof c2p), memcpy(p2c, f->to_cur, sizeof p2c);
    if (G.feat && (G.w != f->w || G.h != f->h)) vk_dlssg_drop();
    bool first = !G.feat || f->reset || G.at + 1 != f->frame;
    if (!G.params && (!NGX_OK(N.alloc_params(&G.params)) || !G.params))
        return dlssg_fail("parameter allocation", 0);
    NgxParam *p = G.params;
    if (!G.feat) {
        p_setu(p, "CreationNodeMask", 1);
        p_setu(p, "VisibilityNodeMask", 1);
        p_setu(p, "Width", f->w);
        p_setu(p, "Height", f->h);
        p_setu(p, "DLSSG.Width", f->w);
        p_setu(p, "DLSSG.Height", f->h);
        p_setu(p, "DLSSG.BackbufferFormat", (unsigned)VK_FORMAT_R8G8B8A8_UNORM);
        p_setu(p, "DLSSG.InternalWidth", f->w);  // (the depth's and the motion's)
        p_setu(p, "DLSSG.InternalHeight", f->h);
        p_setu(p, "DLSSG.DynamicResolution", 0);
        NgxResult r = N.create(cmd, NGX_FEATURE_FRAME_GENERATION, p, &G.feat);
        if (!NGX_OK(r) || !G.feat) {
            G.feat = NULL;
            return dlssg_fail("creation", r);
        }
        G.w = f->w, G.h = f->h;
        LOG("[dlssg] DLSS Frame Generation at %ux%u, depth and motion %ux%u\n", f->w, f->h, f->w, f->h);
    }
    NgxResourceVK shown = res_image(f->shown.view, f->shown.image, VK_FORMAT_R8G8B8A8_UNORM, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    NgxResourceVK hudless = res_image(f->hudless.view, f->hudless.image, VK_FORMAT_R8G8B8A8_UNORM, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    NgxResourceVK depth = res_image(f->depth.view, f->depth.image, VK_FORMAT_R32_SFLOAT, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    NgxResourceVK mv = res_image(f->mv.view, f->mv.image, VK_FORMAT_R16G16_SFLOAT, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, false);
    p_setp(p, "DLSSG.Backbuffer", &shown);
    p_setp(p, "DLSSG.HUDLess", f->hudless.image ? &hudless : NULL);
    p_setp(p, "DLSSG.Depth", &depth);
    p_setp(p, "DLSSG.MVecs", &mv);
    static const char *const none[] = {"DLSSG.UI", "DLSSG.UIAlpha", "DLSSG.BidirectionalDistortionField", "DLSSG.OutputReal", "DLSSG.OutputDisableInterpolation"};
    for (int i = 0; i < 5; i++) p_setp(p, none[i], NULL);
    p_setp(p, "DLSSG.CameraViewToClip", v2c);
    p_setp(p, "DLSSG.ClipToCameraView", c2v);
    p_setp(p, "DLSSG.ClipToLensClip", (void *)same);
    p_setp(p, "DLSSG.ClipToPrevClip", c2p);
    p_setp(p, "DLSSG.PrevClipToClip", p2c);
    p_setf(p, "DLSSG.JitterOffsetX", f->jx);
    p_setf(p, "DLSSG.JitterOffsetY", f->jy);
    // (the vectors are in the depth's pixels, and NGX wants pixels. Streamline's guide asks for 1 / width, which Streamline
    // turns into this: handed to NGX as it is, DLSS saw a motion of nothing and bent the picture by guesswork. Against the
    // game's real frame in between, a camera turn at 1080p: an average error of 11.6 with it, 5 to 7 with this)
    p_setf(p, "DLSSG.MvecScaleX", 1);
    p_setf(p, "DLSSG.MvecScaleY", 1);
    p_setf(p, "DLSSG.CameraPinholeOffsetX", 0);
    p_setf(p, "DLSSG.CameraPinholeOffsetY", 0);
    for (int i = 0; i < 3; i++) {
        char k[40];
        snprintf(k, sizeof k, "DLSSG.CameraPos%c", 'X' + i), p_setf(p, k, pos[i]);
        snprintf(k, sizeof k, "DLSSG.CameraRight%c", 'X' + i), p_setf(p, k, ax[0][i]);
        snprintf(k, sizeof k, "DLSSG.CameraUp%c", 'X' + i), p_setf(p, k, ax[1][i]);
        snprintf(k, sizeof k, "DLSSG.CameraFwd%c", 'X' + i), p_setf(p, k, ax[2][i]);
    }
    p_setf(p, "DLSSG.CameraNear", near_z);
    p_setf(p, "DLSSG.CameraFar", far_z);
    p_setf(p, "DLSSG.CameraFOV", 2 * atanf(1 / sy));
    p_setf(p, "DLSSG.CameraAspectRatio", sy / sx);
    p_setu(p, "DLSSG.ColorBuffersHDR", 0);  // (the game's picture is made for a normal display; HDR comes when it is shown)
    p_setu(p, "DLSSG.DepthInverted", 1);
    p_setu(p, "DLSSG.CameraMotionIncluded", 1);
    p_setu(p, "DLSSG.Reset", first);
    static const char *const off[] = {"DLSSG.AutomodeOverrideReset", "DLSSG.NotRenderingGameFrames", "DLSSG.OrthoProjection", "DLSSG.MvecDilated",
                                      "DLSSG.MvecJittered", "DLSSG.MenuDetectionEnabled"};
    for (int i = 0; i < 6; i++) p_setu(p, off[i], 0);
    p_setf(p, "DLSSG.MvecInvalidValue", 65504.0f);  // (the largest a half float holds: never one of ours)
    static const char *const part[] = {"MVecs", "Depth", "Backbuffer", "InputBackbuffer", "HUDLess", "OutputInterpolated", "OutputReal"};
    for (int i = 0; i < 7; i++) {
        char k[64];
        snprintf(k, sizeof k, "DLSSG.%sSubrectBaseX", part[i]), p_setu(p, k, 0);
        snprintf(k, sizeof k, "DLSSG.%sSubrectBaseY", part[i]), p_setu(p, k, 0);
        snprintf(k, sizeof k, "DLSSG.%sSubrectWidth", part[i]), p_setu(p, k, i < 2 ? f->w : f->w);
        snprintf(k, sizeof k, "DLSSG.%sSubrectHeight", part[i]), p_setu(p, k, i < 2 ? f->h : f->h);
    }
    p_setull(p, "DLSSG.BackbufferFrameID", f->frame);
    p_setu(p, "DLSSG.MultiFrameCount", (unsigned)1);
    G.at = f->frame;
    {
        NgxResourceVK out = res_image(f->out.view, f->out.image, VK_FORMAT_R8G8B8A8_UNORM, f->w, f->h, VK_IMAGE_ASPECT_COLOR_BIT, true);
        p_setp(p, "DLSSG.OutputInterpolated", &out);
        p_setu(p, "DLSSG.MultiFrameIndex", 1);
        NgxResult r = N.evaluate(cmd, G.feat, p, NULL);
        if (!NGX_OK(r)) return dlssg_fail("evaluation", r);
    }
    static int said;
    if (said < 1) {
        said++;
        LOG("[dlssg] frame %llu: camera at %.2f %.2f %.2f, near %.4f, far %.0f, view %.1f degrees, %.3f wide to high%s\n", (unsigned long long)f->frame,
            pos[0], pos[1], pos[2], near_z, far_z, 2 * atanf(1 / sy) * 57.29578f, sy / sx, first ? ", first" : "");
    }
    return first ? 0 : 1;
}

#else  // NGX unsupported on this platform
bool vk_rr_available(void) { return false; }
bool vk_rr_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f, VkRrGuides *g) {
    (void)dev; (void)cmd; (void)f; (void)g;
    return false;
}
bool vk_nr_available(void) { return false; }
bool vk_nr_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f) { (void)dev; (void)cmd; (void)f; return false; }
bool vk_dlaa_wanted(void) { return false; }
void vk_dlaa_instance_exts(const char **ext, uint32_t *n, uint32_t max) { (void)ext, (void)n, (void)max; }
void vk_dlaa_device_exts(VkInstance inst, VkPhysicalDevice phys, const VkExtensionProperties *have, uint32_t nhave, const char **ext, uint32_t *n, uint32_t max) {
    (void)have, (void)nhave, (void)ext, (void)n, (void)max;
}
void vk_dlaa_init(VkInstance inst, VkPhysicalDevice phys, VkDevice dev) { (void)inst, (void)phys, (void)dev; }
bool vk_dlaa_available(void) { return false; }
bool vk_dlaa_slot_usable(int slot) { (void)slot; return false; }
bool vk_dlaa_scene_available(void) { return false; }
bool vk_dlaa_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f) { (void)dev, (void)cmd, (void)f; return false; }

bool vk_dlssg_wanted(void) { return false; }
bool vk_dlssg_available(void) { return false; }
void vk_dlssg_drop(void) {}
int vk_dlssg_record(VkCommandBuffer cmd, const VkDlssgFrame *frame) { (void)cmd; (void)frame; return -1; }

#endif
