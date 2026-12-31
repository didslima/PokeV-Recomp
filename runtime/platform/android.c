// Android host layer extensions (runtime/platform.h).
// Shared POSIX/Linux logic stays in runtime/platform/linux.c; this file implements only
// the parts that differ on Bionic / Android app processes (logcat pipe, _Unwind backtrace,
// system properties, resource path, activity restart, SAF JNI bridge, startup diagnostics).
// Adapted from peiikai/LASRecomp (MIT).
#ifdef __ANDROID__
#define _GNU_SOURCE
#include <SDL3/SDL.h>
#include <android/log.h>
#include <dlfcn.h>
#include <errno.h>
#include <jni.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <unistd.h>
#include <unwind.h>
#include <sys/system_properties.h>

#include "../paths.h"
#include "../platform.h"
#include "../rt.h"
#include "android_storage.h"
#include "posix_log.h"

#define LOG_TAG "PokeVRecomp"

extern void rt_crash_explain(char *out, size_t n, const char *log_path);
extern const char *rt_host_fn_name(uint64_t pc, uint64_t *offset);

static char g_android_log_path[1024];
static int g_android_log_fd = -1;

// Pipe stdout/stderr so every line reaches both Android logcat and lasrecomp.log in the data folder.
static void *android_log_pump(void *arg) {
    int fd = (int)(intptr_t)arg;
    char buf[4096], line[4096];
    size_t len = 0;
    for (;;) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        if (g_android_log_fd >= 0) {
            ssize_t off = 0;
            while (off < n) {
                ssize_t w = write(g_android_log_fd, buf + off, (size_t)(n - off));
                if (w <= 0) break;
                off += w;
            }
        }
        for (ssize_t i = 0; i < n; i++) {
            char ch = buf[i];
            if (ch == '\n' || len + 1 >= sizeof line) {
                line[len] = 0;
                if (len) __android_log_write(ANDROID_LOG_INFO, LOG_TAG, line);
                len = 0;
                if (ch == '\n') continue;
            }
            line[len++] = ch;
        }
    }
    if (len) {
        line[len] = 0;
        __android_log_write(ANDROID_LOG_INFO, LOG_TAG, line);
    }
    close(fd);
    return NULL;
}

static void android_start_log_pipe(void) {
    char dir[900];
    if (rt_data_root_early(dir, sizeof dir)) {
        for (char *c = dir + 1; *c; c++)
            if (*c == '/') { *c = 0; mkdir(dir, 0755); *c = '/'; }
        mkdir(dir, 0755);
        session_log_open(dir, g_android_log_path, sizeof g_android_log_path);
        if (g_android_log_path[0]) g_android_log_fd = dup(STDERR_FILENO);
    }
    int pfd[2];
    if (pipe(pfd) == 0) {
        dup2(pfd[1], STDERR_FILENO);
        dup2(pfd[1], STDOUT_FILENO);
        close(pfd[1]);
        setvbuf(stderr, NULL, _IONBF, 0);
        setvbuf(stdout, NULL, _IOLBF, 0);
        pthread_t t;
        if (pthread_create(&t, NULL, android_log_pump, (void *)(intptr_t)pfd[0]) == 0)
            pthread_detach(t);
        else
            close(pfd[0]);
    }
}

void plat_init(void) {
    android_start_log_pipe();
    raise_open_file_limit();
}

void plat_system_info(PlatSysInfo *si) {
    memset(si, 0, sizeof *si);
    char model[PROP_VALUE_MAX] = "", maker[PROP_VALUE_MAX] = "";
    char rel[PROP_VALUE_MAX] = "", sdk[PROP_VALUE_MAX] = "", soc[PROP_VALUE_MAX] = "";
    __system_property_get("ro.product.model", model);
    __system_property_get("ro.product.manufacturer", maker);
    __system_property_get("ro.build.version.release", rel);
    __system_property_get("ro.build.version.sdk", sdk);
    __system_property_get("ro.soc.model", soc);
    if (!soc[0]) __system_property_get("ro.hardware", soc);
    struct utsname u;
    if (uname(&u) == 0)
        snprintf(si->os, sizeof si->os, "Android %s (API %s, %s, kernel %.32s)", rel, sdk, u.machine, u.release);
    else
        snprintf(si->os, sizeof si->os, "Android %s (API %s)", rel, sdk);
    if (maker[0] || model[0] || soc[0])
        snprintf(si->cpu, sizeof si->cpu, "%s %s (%s)", maker, model, soc[0] ? soc : "arm64");
    else
        snprintf(si->cpu, sizeof si->cpu, "ARM64 Android device");
    si->threads = (int)sysconf(_SC_NPROCESSORS_ONLN);
    si->cores = si->threads;
    struct sysinfo s;
    if (sysinfo(&s) == 0) si->ram = (uint64_t)s.totalram * s.mem_unit;
    si->package = "APK";
}

void plat_os_name(char *buf, size_t size) {
    char rel[PROP_VALUE_MAX] = "", sdk[PROP_VALUE_MAX] = "";
    __system_property_get("ro.build.version.release", rel);
    __system_property_get("ro.build.version.sdk", sdk);
    struct utsname u;
    if (uname(&u) == 0)
        snprintf(buf, size, "Android %s (API %s, %s)", rel, sdk, u.release);
    else
        snprintf(buf, size, "Android %s (API %s)", rel, sdk);
}

// App process executable is /system/bin/app_process64; point rt_resource() at internal files/res/
// where PokeVActivity unpacks shipped fonts, icons, and notices.
bool plat_exe_path(char *buf, size_t size) {
    const char *files = SDL_GetAndroidInternalStoragePath();
    if (!files || !*files) return false;
    return (size_t)snprintf(buf, size, "%s/res/pokev-recomp", files) < size;
}

void plat_exec(char *const argv[]) {
    (void)argv;
    if (android_call("restartApp")) sleep(10);
}

void plat_fatal_notice(void) {
    char text[1600];
    rt_crash_explain(text, sizeof text, g_android_log_path);
    fflush(stderr);
    __android_log_write(ANDROID_LOG_FATAL, LOG_TAG, text);
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "PokeV-Recomp", text, NULL);
}

typedef struct { void **pcs; int n, max; } AndroidTrace;
static _Unwind_Reason_Code trace_step(struct _Unwind_Context *ctx, void *arg) {
    AndroidTrace *t = (AndroidTrace *)arg;
    uintptr_t pc = _Unwind_GetIP(ctx);
    if (pc && t->n < t->max) t->pcs[t->n++] = (void *)pc;
    return t->n < t->max ? _URC_NO_REASON : _URC_END_OF_STACK;
}

void plat_print_backtrace(void) {
    void *bt[48];
    AndroidTrace t = {bt, 0, 48};
    _Unwind_Backtrace(trace_step, &t);
    Dl_info self = {0};
    dladdr((void *)plat_print_backtrace, &self);
    for (int i = 0; i < t.n; i++) {
        uint64_t pc = (uint64_t)(uintptr_t)bt[i], off = 0;
        Dl_info di = {0};
        if (!dladdr(bt[i], &di)) di.dli_fname = NULL;
        bool ours = di.dli_fbase && di.dli_fbase == self.dli_fbase;
        const char *s = plat_symbol(pc, &off);
        if (!s && ours) s = rt_host_fn_name(pc, &off);
        const char *mod = di.dli_fname ? (strrchr(di.dli_fname, '/') ? strrchr(di.dli_fname, '/') + 1 : di.dli_fname) : "?";
        uint64_t moff = pc - (uint64_t)(uintptr_t)di.dli_fbase;
        fprintf(stderr, "  #%-2d %016llx %s+%llx (%s+%llx)\n", i,
                (unsigned long long)pc, s ? s : mod, (unsigned long long)(s ? off : moff),
                mod, (unsigned long long)moff);
    }
}

// ------------------------------------------------------------------ JNI bridge
static void (*g_folder_done)(const char *);
static void (*g_import_progress)(uint64_t, uint64_t);
static bool (*g_import_cancelled)(void);

static jmethodID act_method(JNIEnv *env, jobject act, const char *name, const char *sig) {
    jclass c = (*env)->GetObjectClass(env, act);
    jmethodID m = c ? (*env)->GetMethodID(env, c, name, sig) : NULL;
    if (c) (*env)->DeleteLocalRef(env, c);
    if (!m) (*env)->ExceptionClear(env);
    return m;
}

bool android_call(const char *method) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!env || !act) return false;
    jmethodID m = act_method(env, act, method, "()V");
    bool ok = m != NULL;
    if (ok) {
        (*env)->CallVoidMethod(env, act, m);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), ok = false;
    }
    (*env)->DeleteLocalRef(env, act);
    return ok;
}

bool android_pick_folder(void (*done)(const char *uri)) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!env || !act) return false;
    jmethodID m = act_method(env, act, "pickGameFolder", "()V");
    bool ok = m != NULL;
    if (ok) {
        g_folder_done = done;
        (*env)->CallVoidMethod(env, act, m);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), ok = false;
    }
    (*env)->DeleteLocalRef(env, act);
    return ok;
}

int android_import_game(const char *uri, const char *dst,
                        void (*progress)(uint64_t, uint64_t),
                        bool (*cancelled)(void)) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!env || !act) return 3;
    jmethodID m = act_method(env, act, "importGameFiles", "(Ljava/lang/String;Ljava/lang/String;)I");
    int r = 3;
    if (m) {
        g_import_progress = progress;
        g_import_cancelled = cancelled;
        jstring ju = (*env)->NewStringUTF(env, uri);
        jstring jd = (*env)->NewStringUTF(env, dst);
        r = (*env)->CallIntMethod(env, act, m, ju, jd);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), r = 3;
        (*env)->DeleteLocalRef(env, ju);
        (*env)->DeleteLocalRef(env, jd);
        g_import_progress = NULL;
        g_import_cancelled = NULL;
    }
    (*env)->DeleteLocalRef(env, act);
    return r;
}

bool android_open_url(const char *url) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!env || !act) return false;
    jmethodID m = act_method(env, act, "openUrl", "(Ljava/lang/String;)V");
    bool ok = m != NULL;
    if (ok) {
        jstring ju = (*env)->NewStringUTF(env, url);
        (*env)->CallVoidMethod(env, act, m, ju);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), ok = false;
        (*env)->DeleteLocalRef(env, ju);
    }
    (*env)->DeleteLocalRef(env, act);
    return ok;
}

bool android_driver_error_dialog(const char *text) {
    JNIEnv *env = (JNIEnv *)SDL_GetAndroidJNIEnv();
    jobject act = (jobject)SDL_GetAndroidActivity();
    if (!env || !act) return false;
    jmethodID m = act_method(env, act, "showDriverError", "(Ljava/lang/String;)V");
    bool ok = m != NULL;
    if (ok) {
        jstring jt = (*env)->NewStringUTF(env, text);
        (*env)->CallVoidMethod(env, act, m, jt);
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env), ok = false;
        (*env)->DeleteLocalRef(env, jt);
    }
    (*env)->DeleteLocalRef(env, act);
    return ok;
}

JNIEXPORT void JNICALL Java_com_pokevrecomp_PokeVActivity_nativeFolderPicked(JNIEnv *env, jclass cls, jstring uri) {
    (void)cls;
    void (*done)(const char *) = g_folder_done;
    g_folder_done = NULL;
    if (!done) return;
    if (!uri) { done(NULL); return; }
    const char *s = (*env)->GetStringUTFChars(env, uri, NULL);
    done(s);
    (*env)->ReleaseStringUTFChars(env, uri, s);
}

JNIEXPORT void JNICALL Java_com_pokevrecomp_PokeVActivity_nativeImportProgress(JNIEnv *env, jclass cls, jlong done, jlong total) {
    (void)env; (void)cls;
    if (g_import_progress) g_import_progress((uint64_t)done, (uint64_t)total);
}

JNIEXPORT jboolean JNICALL Java_com_pokevrecomp_PokeVActivity_nativeImportCancelled(JNIEnv *env, jclass cls) {
    (void)env; (void)cls;
    return g_import_cancelled && g_import_cancelled() ? JNI_TRUE : JNI_FALSE;
}

void android_run_diagnostics(bool guest_reserved) {
    long pg = sysconf(_SC_PAGESIZE);
    uint64_t max_hi = 0;
    FILE *f = fopen("/proc/self/maps", "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            unsigned long long lo = 0, hi = 0;
            if (sscanf(line, "%llx-%llx", &lo, &hi) != 2) continue;
            if (hi > max_hi) max_hi = hi;
        }
        fclose(f);
    }
    LOG("[android-diag] page_size=%ld max_mapped=0x%llx guest_64g_reserved=%s [0x%llx-0x%llx)\n",
        pg, (unsigned long long)max_hi, guest_reserved ? "YES" : "NO",
        (unsigned long long)GUEST_LO, (unsigned long long)GUEST_HI);
}

// Keep frame-critical threads (game main, render, vsync) off LITTLE cores on big.LITTLE SoCs and raise their
// scheduling priority above the game's worker threads. LARECOMP_PCORE=0: affinity off; LARECOMP_THREAD_PRIO=0: nice off.
static pthread_once_t g_pcore_once = PTHREAD_ONCE_INIT;
static bool g_pcore_has_big;
static bool g_pcore_off;
static cpu_set_t g_pcore_big;
static char g_pcore_desc[64];

static void pcore_init(void) {
    const char *e = getenv("LARECOMP_PCORE");
    if (e && atoi(e) == 0) { g_pcore_off = true; return; }
    long ncpu = sysconf(_SC_NPROCESSORS_CONF);
    if (ncpu <= 1) return;
    if (ncpu > CPU_SETSIZE) ncpu = CPU_SETSIZE;
    unsigned long freqs[CPU_SETSIZE];
    unsigned long min_f = ~0ul, max_f = 0;
    int seen = 0;
    for (int i = 0; i < (int)ncpu; i++) {
        freqs[i] = 0;
        char path[96];
        snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i);
        FILE *f = fopen(path, "r");
        if (!f) continue;
        unsigned long khz = 0;
        if (fscanf(f, "%lu", &khz) == 1 && khz > 0) {
            freqs[i] = khz;
            if (khz < min_f) min_f = khz;
            if (khz > max_f) max_f = khz;
            seen++;
        }
        fclose(f);
    }
    if (seen < 2 || max_f <= min_f) return;
    CPU_ZERO(&g_pcore_big);
    int nbig = 0;
    size_t pos = 0;
    pos += (size_t)snprintf(g_pcore_desc + pos, sizeof g_pcore_desc - pos, "big cpus:");
    for (int i = 0; i < (int)ncpu; i++) {
        if (freqs[i] > min_f) {
            CPU_SET(i, &g_pcore_big);
            nbig++;
            if (pos + 6 < sizeof g_pcore_desc)
                pos += (size_t)snprintf(g_pcore_desc + pos, sizeof g_pcore_desc - pos, " %d", i);
        }
    }
    if (nbig > 0) g_pcore_has_big = true;
}

void plat_thread_perf_core(int role) {
    static int prio = -1;
    if (prio < 0) prio = !getenv("LARECOMP_THREAD_PRIO") || atoi(getenv("LARECOMP_THREAD_PRIO")) != 0;
    int nice_rc = -1;
    if (prio) {
        errno = 0;
        nice_rc = setpriority(PRIO_PROCESS, 0, role == PLAT_PERF_VSYNC ? -8 : -4);
    }
    pthread_once(&g_pcore_once, pcore_init);
    int aff_rc = -1;
    if (!g_pcore_off && g_pcore_has_big)
        aff_rc = sched_setaffinity(0, sizeof g_pcore_big, &g_pcore_big);
    static int logged;
    static const char *const names[] = {"game", "render", "vsync"};
    if (role < 0 || role > 2 || (__atomic_fetch_or(&logged, 1 << role, __ATOMIC_RELAXED) & (1 << role))) return;
    LOG("[pcore] %s thread: %s (aff=%s), nice=%s\n", names[role],
        g_pcore_off ? "off" : (g_pcore_has_big ? g_pcore_desc : "homogeneous"),
        aff_rc == 0 ? "ok" : (g_pcore_has_big && !g_pcore_off ? strerror(errno) : "skip"),
        prio ? (nice_rc == 0 ? "ok" : strerror(errno)) : "off");
}

#endif
