// Dear ImGui's Vulkan backend on our device (start screen and in-game menu; both draw inside the window image's
// dynamic rendering begun by vk_frame_begin).
#include "imgui.h"
#include "imgui_impl_vulkan.h"

#include <mutex>
#include <unordered_map>
#include <vector>

extern "C" {
#include "vk.h"
#include "record.h"
}

namespace {

struct VkImGuiTexRecord {
    VkImage image = VK_NULL_HANDLE;
    VmaAllocation alloc = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet desc = VK_NULL_HANDLE;
    ImGuiContext *owner = nullptr;  // ImGui context whose Vulkan descriptor pool owns `desc`
};

std::mutex g_vk_imgui_tex_mu;
std::unordered_map<uint64_t, VkImGuiTexRecord> g_vk_imgui_tex_map;
// Deferred retire list: textures destroyed mid-frame wait until after vk_frame_end() so neither the
// unsubmitted vk_upload_cmd() nor the current frame's ImGui draw list references freed GPU resources.
std::vector<VkImGuiTexRecord> g_vk_imgui_retire;

void destroy_tex_record_idle(const VkImGuiTexRecord &rec) {
    if (rec.desc != VK_NULL_HANDLE && ImGui::GetCurrentContext() &&
        ImGui::GetCurrentContext() == rec.owner && ImGui::GetIO().BackendRendererUserData) {
        ImGui_ImplVulkan_RemoveTexture(rec.desc);
    }
    if (rec.view != VK_NULL_HANDLE) vkDestroyImageView(g_vk.dev, rec.view, NULL);
    if (rec.image != VK_NULL_HANDLE) vmaDestroyImage(g_vk.vma, rec.image, rec.alloc);
}

// Extracts all retired records belonging to `ctx` (or with no owner) into `out`.
void take_retired_for_context(ImGuiContext *ctx, std::vector<VkImGuiTexRecord> &out) {
    std::lock_guard<std::mutex> lk(g_vk_imgui_tex_mu);
    if (g_vk_imgui_retire.empty()) return;
    auto it = g_vk_imgui_retire.begin();
    while (it != g_vk_imgui_retire.end()) {
        if (it->owner == ctx || it->owner == nullptr) {
            out.push_back(*it);
            it = g_vk_imgui_retire.erase(it);
        } else {
            ++it;
        }
    }
}

}  // namespace

// imgui_impl_vulkan.cpp: fixed vertex input draws nothing on this driver while dynamic vertex input is enabled.
extern "C" {
int las_imgui_dyn_vertex = 0;
}

// Per ImGui context (the start screen and the in-game menu each have one, and the start screen comes back after an
// in-place reboot while the menu's context lives on): the backend keeps its data in the current context.
extern "C" bool vk_imgui_backend_init(void) {
    if (ImGui::GetIO().BackendRendererUserData) return true;
    las_imgui_dyn_vertex = g_vk.vids;
    ImGui_ImplVulkan_InitInfo ii = {};
    ii.ApiVersion = g_vkc.api;
    ii.Instance = g_vk.inst;
    ii.PhysicalDevice = g_vk.phys;
    ii.Device = g_vk.dev;
    ii.QueueFamily = g_vk.qfam;
    ii.Queue = g_vk.queue;
    ii.DescriptorPoolSize = 2048;  // (one per texture: the start screen's Pokémon page may show every species' icon)
    ii.MinImageCount = 2;
    ii.ImageCount = (g_vk.sc_count > 3 ? g_vk.sc_count : 3) + 1;  // vertex buffers rotate per image: cover frames in flight
    ii.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    ii.PipelineCache = g_vk.pcache;
    ii.UseDynamicRendering = !g_vkc.render_pass;  // (else a render pass like vk_frame_begin's: compat_rp.c)
    if (g_vkc.render_pass)
        ii.RenderPass = vkc_render_pass_for(1, &g_vk.sc_format, VK_FORMAT_UNDEFINED, VK_FORMAT_UNDEFINED, VK_SAMPLE_COUNT_1_BIT,
                                            VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    ii.PipelineRenderingCreateInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO_KHR;
    ii.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    ii.PipelineRenderingCreateInfo.pColorAttachmentFormats = &g_vk.sc_format;
    bool ok = ImGui_ImplVulkan_Init(&ii);
    if (!ok) LOG("[vk] ImGui Vulkan backend init failed\n");
    // The font texture now (the fonts were added before this): ImGui uploads it with a submission and a queue wait of
    // its own, which its NewFrame would otherwise make at the first frame, while the recorder thread (record.c) may
    // be submitting. Here the recorder is drained first, so the queue is idle.
    if (ok) {
        rec_drain();
        ImGui_ImplVulkan_CreateFontsTexture();
    }
    return ok;
}

// The current context's fonts were loaded again (another language, new characters): their texture too. Between frames.
extern "C" void vk_imgui_fonts_refresh(void) {
    if (!ImGui::GetIO().BackendRendererUserData) return;
    rec_drain();  // (as above: the queue is the recorder's)
    ImGui_ImplVulkan_CreateFontsTexture();  // (waits for the queue, then drops the old one)
}

// Flushes deferred UI texture destructions owned by the current ImGui context. Must be called BETWEEN frames
// (after vk_frame_end() has submitted vk_upload_cmd() and the ImGui draw command buffer).
extern "C" void vk_imgui_textures_flush_retired(void) {
    ImGuiContext *ctx = ImGui::GetCurrentContext();
    std::vector<VkImGuiTexRecord> doomed;
    take_retired_for_context(ctx, doomed);
    if (doomed.empty()) return;
    rec_drain();
    vkDeviceWaitIdle(g_vk.dev);
    for (const auto &rec : doomed) destroy_tex_record_idle(rec);
}

// Retires all UI textures owned by the current ImGui context (never touches textures owned by other contexts,
// such as menu.mm's persistent F1 context during an in-place Title Screen reboot).
extern "C" void vk_imgui_textures_destroy_all(void) {
    ImGuiContext *ctx = ImGui::GetCurrentContext();
    std::lock_guard<std::mutex> lk(g_vk_imgui_tex_mu);
    for (auto it = g_vk_imgui_tex_map.begin(); it != g_vk_imgui_tex_map.end();) {
        if (it->second.owner == ctx) {
            g_vk_imgui_retire.push_back(it->second);
            it = g_vk_imgui_tex_map.erase(it);
        } else {
            ++it;
        }
    }
}

// Retires a single UI texture safely for between-frame destruction (avoids mid-frame GPU UAF and N*vkDeviceWaitIdle).
extern "C" void vk_imgui_texture_destroy(uint64_t tex_id) {
    if (tex_id == 0) return;
    std::lock_guard<std::mutex> lk(g_vk_imgui_tex_mu);
    auto it = g_vk_imgui_tex_map.find(tex_id);
    if (it == g_vk_imgui_tex_map.end()) return;
    g_vk_imgui_retire.push_back(it->second);
    g_vk_imgui_tex_map.erase(it);
}

extern "C" void vk_imgui_backend_shutdown(void) {
    if (!ImGui::GetIO().BackendRendererUserData) return;
    ImGuiContext *ctx = ImGui::GetCurrentContext();
    rec_drain();  // (the queue is the recorder's: idle for the wait below)
    vkDeviceWaitIdle(g_vk.dev);
    {
        std::vector<VkImGuiTexRecord> doomed;
        {
            std::lock_guard<std::mutex> lk(g_vk_imgui_tex_mu);
            for (auto it = g_vk_imgui_tex_map.begin(); it != g_vk_imgui_tex_map.end();) {
                if (it->second.owner == ctx) {
                    doomed.push_back(it->second);
                    it = g_vk_imgui_tex_map.erase(it);
                } else {
                    ++it;
                }
            }
            for (auto it = g_vk_imgui_retire.begin(); it != g_vk_imgui_retire.end();) {
                if (it->owner == ctx || it->owner == nullptr) {
                    doomed.push_back(*it);
                    it = g_vk_imgui_retire.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (const auto &rec : doomed) destroy_tex_record_idle(rec);
    }
    ImGui_ImplVulkan_Shutdown();
}

// A static RGBA8 image for ImGui (start screen sprites/background). Returns the ImTextureID.
// Tracked in g_vk_imgui_tex_map with owning ImGuiContext so shutdown and deferred retirement never cross contexts.
extern "C" uint64_t vk_imgui_texture_rgba(const void *rgba, int w, int h) {
    if (!rgba || w <= 0 || h <= 0) return 0;
    ImGuiContext *owner = ImGui::GetCurrentContext();
    VkImageCreateInfo ci = {};
    ci.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = VK_FORMAT_R8G8B8A8_UNORM;
    ci.extent = {(uint32_t)w, (uint32_t)h, 1};
    ci.mipLevels = 1;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo ai = {};
    ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    VkImage img;
    VmaAllocation mem;
    if (vmaCreateImage(g_vk.vma, &ci, &ai, &img, &mem, NULL) != VK_SUCCESS) return 0;
    VkCommandBuffer cb = vk_upload_cmd();
    vk_image_init_layout(cb, img, VK_IMAGE_ASPECT_COLOR_BIT);
    VkSpan s = vk_transient_copy(rgba, (uint64_t)w * h * 4, 16);
    VkBufferImageCopy rg = {};
    rg.bufferOffset = s.off;
    rg.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    rg.imageExtent = {(uint32_t)w, (uint32_t)h, 1};
    rec_CmdCopyBufferToImage(cb, s.buf, img, VK_IMAGE_LAYOUT_GENERAL, 1, &rg);
    VkImageViewCreateInfo vi = {};
    vi.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    vi.image = img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = VK_FORMAT_R8G8B8A8_UNORM;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view;
    if (vkCreateImageView(g_vk.dev, &vi, NULL, &view) != VK_SUCCESS) {
        // Defer image destruction until after vk_frame_end() submits vk_upload_cmd().
        std::lock_guard<std::mutex> lk(g_vk_imgui_tex_mu);
        g_vk_imgui_retire.push_back({img, mem, VK_NULL_HANDLE, VK_NULL_HANDLE, owner});
        return 0;
    }
    VkDescriptorSet desc = ImGui_ImplVulkan_AddTexture(vk_default_sampler(true), view, VK_IMAGE_LAYOUT_GENERAL);
    if (desc == VK_NULL_HANDLE) {
        std::lock_guard<std::mutex> lk(g_vk_imgui_tex_mu);
        g_vk_imgui_retire.push_back({img, mem, view, VK_NULL_HANDLE, owner});
        return 0;
    }
    uint64_t id = (uint64_t)desc;
    {
        std::lock_guard<std::mutex> lk(g_vk_imgui_tex_mu);
        g_vk_imgui_tex_map[id] = {img, mem, view, desc, owner};
    }
    return id;
}
