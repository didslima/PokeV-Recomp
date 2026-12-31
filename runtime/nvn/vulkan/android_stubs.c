// Android stubs for desktop-only GPU enhancements (FSR 3 Frame Generation, FSR 2, XeSS).
// Keeps desktop builds untouched while avoiding expensive/unsupported FidelityFX & XeSS dependencies on mobile.
#ifdef __ANDROID__
#include "framegen.h"
#include "vk_fsr2.h"
#include "vk_xess.h"

FgVk g_fg_vk;

bool fg_dispatch(VkCommandBuffer cb, const FgConfig *c, const FgFrame *f) {
    (void)cb; (void)c; (void)f;
    return false;
}
void fg_destroy(void) {}

bool vk_fsr2_record(VkPhysicalDevice phys, VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f) {
    (void)phys; (void)dev; (void)cmd; (void)f;
    return false;
}
void vk_fsr2_jitter(uint32_t index, uint32_t render_w, uint32_t out_w, float *jx, float *jy) {
    (void)index; (void)render_w; (void)out_w;
    if (jx) *jx = 0.0f;
    if (jy) *jy = 0.0f;
}
void vk_fsr2_destroy(VkDevice dev) { (void)dev; }

bool vk_xess_available(void) { return false; }
bool vk_xess_record(VkPhysicalDevice phys, VkDevice dev, VkCommandBuffer cmd, const VkXeSSFrame *f, VkXeSSQuality quality) {
    (void)phys; (void)dev; (void)cmd; (void)f; (void)quality;
    return false;
}
void vk_xess_destroy(VkDevice dev) { (void)dev; }
#endif
