// SDL3 + Vulkan / Metal ImGui frame host for the PokeV-Recomp launcher.
// Isolates windowing, HiDPI DejaVu Sans font atlas management, frame pacing, and screenshot capture
// cleanly inside Infrastructure so Views and Controllers never touch Vulkan/Metal APIs directly.
#pragma once

#include "../../design/typography.h"

#include "imgui.h"
#include <SDL3/SDL.h>

namespace launcher {

class RenderHost {
public:
    RenderHost() = default;
    ~RenderHost();

    RenderHost(const RenderHost &) = delete;
    RenderHost &operator=(const RenderHost &) = delete;

    // Initializes SDL3 window hook, dedicated ImGui context, DejaVu Sans FontSet, and Vulkan/Metal backend.
    bool init(int initial_ui_lang, bool enable_screenshot_readback = false);

    // Rebuilds the font atlas and GPU font texture whenever UI language, CJK glyphs, or scale change.
    bool refresh_fonts_if_needed(int ui_lang);

    // Begins a single ImGui frame (handles minimized sleep, refresh pacing, and NewFrame).
    // Returns false if the frame should be skipped (e.g. minimized or swapchain busy).
    bool begin_frame(bool &out_minimized);

    // Renders ImGui draw data and presents (optionally saving a screenshot PNG to `screenshot_path`).
    // Returns true if a screenshot was written and waited to completion.
    bool end_frame(const char *screenshot_path = nullptr);

    // Tears down ImGui backends and restores any previous in-game ImGui context.
    void shutdown(bool apply_fullscreen_on_play = false);

    SDL_Window *window() const { return win_; }
    ImGuiContext *context() const { return ctx_; }
    const ui_design::FontSet &fonts() const { return fonts_; }
    float raster_scale() const { return raster_scale_; }
    float ui_scale() const { return ui_scale_; }
    bool is_initialized() const { return initialized_; }

private:
    void fit_window(bool opening);
    void compute_scales(float &out_raster, float &out_fb, float &out_ui) const;
    void upload_fonts_to_gpu();

    SDL_Window *win_ = nullptr;
    ImGuiContext *prev_ctx_ = nullptr;
    ImGuiContext *ctx_ = nullptr;
    ui_design::FontSet fonts_;
    float raster_scale_ = 1.0f;
    float fb_scale_ = 1.0f;
    float ui_scale_ = 1.0f;
    bool initialized_ = false;
    bool frame_active_ = false;
    uint64_t next_frame_ns_ = 0;

#ifdef __APPLE__
    void *metal_layer_ = nullptr;
    void *metal_device_ = nullptr;
    void *metal_queue_ = nullptr;
    void *metal_drawable_ = nullptr;
    void *metal_cb_ = nullptr;
    void *metal_enc_ = nullptr;
    void *metal_last_cb_ = nullptr;
#endif
};

}  // namespace launcher
