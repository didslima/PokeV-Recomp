// NVIDIA DLAA (DLSS at the scene's own size) for exec.c's temporal anti-aliasing (dlaa.c). Windows with an NVIDIA RTX
// GPU, and nvngx_dlss.dll next to PokeV-Recomp.exe; anywhere else it is simply unavailable.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <vulkan/vulkan.h>
#include "vk_fsr2.h"  // (VkFsr2Frame: the same inputs)

// F1 > Video > Temporal anti-aliasing DLAA, as it was when the game started (NGX needs its extensions at device
// creation, so a change applies after a restart); LARECOMP_DLAA=0 / 1 overrides it
bool vk_dlaa_wanted(void);

// Native-resolution HDR Ray Reconstruction. Keep DLAA history independent.
typedef struct {
    VkImage image[3]; // world normal + roughness, diffuse albedo, specular albedo
    VkImageView view[3];
    VkImage hit;
    VkImageView hit_view;
    float world_to_view[16], view_to_clip[16];
} VkRrGuides;
bool vk_rr_available(void);
bool vk_rr_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f, VkRrGuides *guides);
// The instance / device extensions NGX asks for, added to ext (n of them so far, room for max)
void vk_dlaa_instance_exts(const char **ext, uint32_t *n, uint32_t max);
void vk_dlaa_device_exts(VkInstance inst, VkPhysicalDevice phys, const VkExtensionProperties *have, uint32_t nhave, const char **ext, uint32_t *n, uint32_t max);
// After the device is made: NGX brought up on it (logged)
void vk_dlaa_init(VkInstance inst, VkPhysicalDevice phys, VkDevice dev);
// NGX is up and DLSS can run on this GPU
bool vk_dlaa_available(void);
bool vk_nr_available(void);
bool vk_nr_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *frame);
// ... and DLSS feature `slot` (1, 2: exec.c pv_resolve's) didn't fail to be made this run (false: it's not tried again)
bool vk_dlaa_slot_usable(int slot);
// DLAA can also resolve the scene's light before the game's post-processing (false once its HDR feature failed: the
// picture's own resolve goes on)
bool vk_dlaa_scene_available(void);
// Records DLAA into cmd (a command buffer the caller records itself): f->color resolved with its history into f->out
// (f->reactive unused); false: not done (logged)
bool vk_dlaa_record(VkDevice dev, VkCommandBuffer cmd, const VkFsr2Frame *f);
typedef struct { VkImage image; VkImageView view; } VkNgxPic;
typedef struct {
    VkNgxPic shown, hudless, depth, mv, out;
    uint32_t w, h;
    uint64_t frame;
    float vp[16], to_prev[16], to_cur[16], jx, jy;
    bool reset;
} VkDlssgFrame;
bool vk_dlssg_wanted(void);
bool vk_dlssg_available(void);
// With the previous use idle: -1 = failure, 0 = warmup, 1 = interpolated output.
int vk_dlssg_record(VkCommandBuffer cmd, const VkDlssgFrame *frame);
void vk_dlssg_drop(void);
