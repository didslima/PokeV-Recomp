// Platform GPU texture creation & destruction for Launcher UI (Metal on macOS, Vulkan on Linux/Windows).
// Note: compiled as Objective-C++ (-fobjc-arc) on macOS and plain C++17 (-x c++) on Linux/Windows.
#include "texture_store.h"

#include <vector>

#ifdef __APPLE__
#import <Metal/Metal.h>
extern "C" void *ui_metal_device(void);
#else
extern "C" {
uint64_t vk_imgui_texture_rgba(const void *rgba, int w, int h);
void vk_imgui_texture_destroy(uint64_t tex_id);
void vk_imgui_textures_flush_retired(void);
}
#endif

namespace launcher {

#ifdef __APPLE__
namespace {
// Double-buffered retirement: textures destroyed during frame N move to `g_metal_inflight` at
// end_frame(N) and are released at end_frame(N+1) after frame N's command buffer completes.
std::vector<uint64_t> g_metal_retired_textures;
std::vector<uint64_t> g_metal_inflight_textures;
}
#endif

uint64_t backend_ui_texture_create_rgba(const void *rgba, int width, int height) {
    if (!rgba || width <= 0 || height <= 0) return 0;
#ifdef __APPLE__
    @autoreleasepool {
        id<MTLDevice> dev = (__bridge id<MTLDevice>)ui_metal_device();
        if (!dev) return 0;
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                      width:(NSUInteger)width
                                                                                     height:(NSUInteger)height
                                                                                  mipmapped:NO];
        td.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> tex = [dev newTextureWithDescriptor:td];
        if (!tex) return 0;
        [tex replaceRegion:MTLRegionMake2D(0, 0, (NSUInteger)width, (NSUInteger)height)
               mipmapLevel:0
                 withBytes:rgba
               bytesPerRow:(NSUInteger)width * 4];
        return (uint64_t)(__bridge_retained void *)tex;
    }
#else
    return vk_imgui_texture_rgba(rgba, width, height);
#endif
}

void backend_ui_texture_destroy(uint64_t tex_id) {
    if (tex_id == 0) return;
#ifdef __APPLE__
    // Defer release until RenderHost::end_frame() commits/completes the command buffer so
    // mid-frame clear/replace calls can never drop an MTLTexture still referenced by draw data.
    g_metal_retired_textures.push_back(tex_id);
#else
    vk_imgui_texture_destroy(tex_id);
#endif
}

void backend_ui_textures_flush_retired(bool drain_all) {
#ifdef __APPLE__
    if (g_metal_inflight_textures.empty() && g_metal_retired_textures.empty()) return;
    @autoreleasepool {
        for (uint64_t tex_id : g_metal_inflight_textures) {
            id<MTLTexture> tex = (__bridge_transfer id<MTLTexture>)(void *)tex_id;
            (void)tex;
        }
        g_metal_inflight_textures.clear();
        if (drain_all) {
            for (uint64_t tex_id : g_metal_retired_textures) {
                id<MTLTexture> tex = (__bridge_transfer id<MTLTexture>)(void *)tex_id;
                (void)tex;
            }
            g_metal_retired_textures.clear();
        } else {
            g_metal_inflight_textures.swap(g_metal_retired_textures);
        }
    }
#else
    (void)drain_all;
    vk_imgui_textures_flush_retired();
#endif
}

TextureStore::~TextureStore() {
    clear();
}

bool TextureStore::lookup(const std::string &key, uint64_t &out_tex_id) const {
    auto it = entries_.find(key);
    if (it == entries_.end()) return false;
    out_tex_id = it->second;
    return true;
}

uint64_t TextureStore::upload_rgba(const std::string &key, const void *rgba, int width, int height) {
    auto it = entries_.find(key);
    if (it != entries_.end()) {
        if (it->second != 0) backend_ui_texture_destroy(it->second);
        entries_.erase(it);
    }
    uint64_t id = backend_ui_texture_create_rgba(rgba, width, height);
    entries_[key] = id;
    return id;
}

void TextureStore::mark_missing(const std::string &key) {
    auto it = entries_.find(key);
    if (it != entries_.end() && it->second != 0) {
        backend_ui_texture_destroy(it->second);
    }
    entries_[key] = 0;
}

void TextureStore::destroy(const std::string &key) {
    auto it = entries_.find(key);
    if (it == entries_.end()) return;
    if (it->second != 0) backend_ui_texture_destroy(it->second);
    entries_.erase(it);
}

void TextureStore::clear() {
    for (auto &kv : entries_) {
        if (kv.second != 0) backend_ui_texture_destroy(kv.second);
    }
    entries_.clear();
}

size_t TextureStore::live_gpu_count() const {
    size_t n = 0;
    for (const auto &kv : entries_) {
        if (kv.second != 0) n++;
    }
    return n;
}

}  // namespace launcher
