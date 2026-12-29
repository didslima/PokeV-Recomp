// macOS, an even frame rate (steady.c): each image stays up at least its share of time. In fullscreen macOS shows an
// image as soon as the GPU is done with it, so a frame a few ms sooner or later was a vsync sooner or later on the
// screen, however even the pacer. Metal's own way against it is a least time on screen (presentAfterMinimumDuration:):
// images that are early wait for their turn. Vulkan has no call for it here, so the drawable's present, which the
// driver ends in, is made that call while an even rate is on. LARECOMP_STEADY_MIN=0: not.
#if defined(__APPLE__) && !defined(RT_METAL)
#include <objc/message.h>
#include <objc/runtime.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>

#include "../hle.h"

_Atomic uint64_t g_steady_min_ns;  // (objects.c steady_pace; 0: present as it is)
_Atomic bool g_steady_min_on;      // (in place: device.c steers the wait in the queue, not the phase)
static id (*next_drawable)(id, SEL);
static void (*present_now)(id, SEL);

static void present_least(id self, SEL cmd) {
    uint64_t ns = atomic_load_explicit(&g_steady_min_ns, memory_order_relaxed);
    if (ns) ((void (*)(id, SEL, double))objc_msgSend)(self, sel_registerName("presentAfterMinimumDuration:"), ns / 1e9);
    else present_now(self, cmd);
}
static pthread_once_t once = PTHREAD_ONCE_INIT;
static Class drawable_class;
static void hook_present(void) {
    SEL p = sel_registerName("present");
    Method m = class_getInstanceMethod(drawable_class, p);
    if (!m || !class_getInstanceMethod(drawable_class, sel_registerName("presentAfterMinimumDuration:"))) return;
    present_now = (void (*)(id, SEL))method_getImplementation(m);
    // (added to the drawable's own class: a method it inherits stays as it is for others)
    if (!class_addMethod(drawable_class, p, (IMP)present_least, method_getTypeEncoding(m))) method_setImplementation(m, (IMP)present_least);
    atomic_store(&g_steady_min_on, true);
    LOG("[pace] even frame rate: images kept up a least time (%s)\n", class_getName(drawable_class));
}
static id next_hooked(id self, SEL cmd) {
    id d = next_drawable(self, cmd);
    if (d) drawable_class = object_getClass(d), pthread_once(&once, hook_present);
    return d;
}
void steady_macos_init(void) {  // (before the first swapchain: device.c)
    const char *e = getenv("LARECOMP_STEADY_MIN"), *s = getenv("LARECOMP_STEADY");
    Class c = objc_getClass("CAMetalLayer");
    if (next_drawable || (e && !atoi(e)) || (s && !atoi(s)) || !c) return;
    Method m = class_getInstanceMethod(c, sel_registerName("nextDrawable"));
    if (!m) return;
    next_drawable = (id (*)(id, SEL))method_getImplementation(m);
    method_setImplementation(m, (IMP)next_hooked);
}
#endif
