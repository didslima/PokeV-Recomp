// Explicit GPU texture lifecycle manager for Launcher UI textures (Pokémon sprites, icons, previews).
// Fixes the GPU image / Vulkan descriptor pool leak when clearing or exiting the launcher.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

namespace launcher {

class TextureStore {
public:
    TextureStore() = default;
    ~TextureStore();

    TextureStore(const TextureStore &) = delete;
    TextureStore &operator=(const TextureStore &) = delete;

    // Look up an already-uploaded texture by key. Returns 0 if not cached (or cached as missing).
    bool lookup(const std::string &key, uint64_t &out_tex_id) const;

    // Uploads RGBA8 pixel data to the active graphics backend (Metal on macOS, Vulkan on Linux/Windows)
    // and caches it under `key`. Replaces any prior texture for `key`, destroying the old GPU resource.
    // Returns the ImTextureID (0 on failure).
    uint64_t upload_rgba(const std::string &key, const void *rgba, int width, int height);

    // Records a negative cache entry (key known to have no sprite) without allocating GPU memory.
    void mark_missing(const std::string &key);

    // Destroys a single cached texture (if present) and frees its GPU image & descriptor.
    void destroy(const std::string &key);

    // Destroys all cached GPU textures and clears the cache. Must be called before shutting down
    // the ImGui renderer backend (or between frames).
    void clear();

    size_t cached_count() const { return entries_.size(); }
    size_t live_gpu_count() const;

private:
    std::unordered_map<std::string, uint64_t> entries_;
};

// Low-level backend primitives (implemented in texture_store.mm using Metal or vk_imgui_texture_*).
uint64_t backend_ui_texture_create_rgba(const void *rgba, int width, int height);
void backend_ui_texture_destroy(uint64_t tex_id);
// Flushes any deferred GPU texture retirements cleanly between frames (after command submission).
// When `drain_all` is true (shutdown / after GPU idle), releases all queued textures immediately.
void backend_ui_textures_flush_retired(bool drain_all = false);

}  // namespace launcher
