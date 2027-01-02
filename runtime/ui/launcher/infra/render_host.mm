#include "render_host.h"
#include "texture_store.h"
#include "utf8_path.h"
#include "window_fit.h"

#include "../../design/theme.h"
#include "../../design/tokens.h"

#include "imgui_internal.h"  // (SetKeyOwner)
#include "imgui_impl_sdl3.h"
#ifdef RT_METAL
#import <ImageIO/ImageIO.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>
#include "imgui_impl_metal.h"
#else
#include "imgui_impl_vulkan.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/stat.h>
#include <vector>

extern "C" {
#include "platform.h"
#include "settings.h"
void input_mouse_release(SDL_Window *win);
void ui_window_init(void);
SDL_Window *ui_window(void);
#ifdef RT_METAL
void *ui_metal_layer(void);
void *ui_metal_device(void);
#else
bool vk_frame_begin(const float clear[4]);
void vk_frame_end(const char *shot_path);
void *vk_frame_cmd(void);
bool vk_imgui_backend_init(void);
void vk_imgui_backend_shutdown(void);
void vk_imgui_fonts_refresh(void);
void vk_imgui_textures_flush_retired(void);
#endif
}

namespace launcher {

namespace {

#ifdef RT_METAL
void save_metal_png(id<MTLTexture> tex, const char *path) {
    if (!tex || !path || !*path) return;
    @autoreleasepool {
        size_t w = tex.width, h = tex.height;
        if (w == 0 || h == 0) return;
        std::vector<uint8_t> px(w * h * 4);
        [tex getBytes:px.data() bytesPerRow:w * 4 fromRegion:MTLRegionMake2D(0, 0, w, h) mipmapLevel:0];
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        if (!cs) return;
        CGContextRef gc = CGBitmapContextCreate(px.data(), w, h, 8, w * 4, cs,
                                                kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
        CGImageRef im = gc ? CGBitmapContextCreateImage(gc) : NULL;
        CFURLRef url = CFURLCreateFromFileSystemRepresentation(
            NULL, reinterpret_cast<const UInt8 *>(path), static_cast<CFIndex>(std::strlen(path)), false);
        if (im && url) {
            CGImageDestinationRef dst = CGImageDestinationCreateWithURL(
                url, (__bridge CFStringRef)UTTypePNG.identifier, 1, NULL);
            if (dst) {
                CGImageDestinationAddImage(dst, im, NULL);
                CGImageDestinationFinalize(dst);
                CFRelease(dst);
            }
        }
        if (url) CFRelease(url);
        if (im) CGImageRelease(im);
        if (gc) CGContextRelease(gc);
        CGColorSpaceRelease(cs);
    }
}
#endif

}  // namespace

RenderHost::~RenderHost() {
    shutdown(false);
}

void RenderHost::compute_scales(float &out_raster, float &out_fb, float &out_ui) const {
    out_raster = raster_scale_;
    out_fb = fb_scale_;
    out_ui = ui_scale_;
    if (!win_) return;
    if (SDL_GetWindowFlags(win_) & SDL_WINDOW_MINIMIZED) return;
    int lw = 0, lh = 0, pw = 0, ph = 0;
    SDL_GetWindowSize(win_, &lw, &lh);
    SDL_GetWindowSizeInPixels(win_, &pw, &ph);
    if (lw <= 0 || lh <= 0 || pw <= 0 || ph <= 0) return;
    const float fb = std::clamp(static_cast<float>(pw) / static_cast<float>(lw), 1.0f, 3.0f);
    float disp = SDL_GetWindowDisplayScale(win_);
    if (disp < 1.0f) disp = 1.0f;
    // M4-H3: On macOS Retina / Wayland fractional scaling, fb == disp and ImGui's DisplayFramebufferScale
    // handles logical->physical scaling (ui_scale = 1.0). On Windows HiDPI where pw == lw (fb == 1.0)
    // and disp > 1.0, apply disp as ui_scale so fonts & chrome scale UP instead of downsampling!
    const float ui = (fb <= 1.01f && disp > 1.01f) ? std::clamp(disp, 1.0f, 2.5f) : 1.0f;
    out_fb = fb;
    out_ui = ui;
    out_raster = std::clamp(fb * ui, 1.0f, 3.0f);
}

// The window as large as the design at this scale, and no smaller than the layout is made for (window_fit.h). Its size is
// only set when the start screen first opens and nobody chose one: not a maximized or resized window, not
// LARECOMP_WINDOW's, not on a return from the game.
void RenderHost::fit_window(bool opening) {
    if (!win_) return;
    SDL_Rect r{};
    if (!SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(win_), &r)) r = SDL_Rect{};
    const WindowFit f = launcher_window_fit(ui_scale_, r.w, r.h);
    if (std::getenv("LARECOMP_WINDOW")) return;
    static bool opened = false;
    int w = 0, h = 0;
    SDL_GetWindowSize(win_, &w, &h);
    const bool free_size = !(SDL_GetWindowFlags(win_) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN));
    if (opening && !opened && free_size && w == 1280 && h == 720 && (f.w != w || f.h != h)) {
        SDL_SetWindowSize(win_, f.w, f.h);
        SDL_SetWindowPosition(win_, SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(win_)),
                              SDL_WINDOWPOS_CENTERED_DISPLAY(SDL_GetDisplayForWindow(win_)));
    }
    opened = true;
    SDL_SetWindowMinimumSize(win_, f.min_w, f.min_h);
}

void RenderHost::upload_fonts_to_gpu() {
#ifdef RT_METAL
    @autoreleasepool {
        id<MTLDevice> dev = (__bridge id<MTLDevice>)metal_device_;
        ImGui_ImplMetal_DestroyFontsTexture();
        ImGui_ImplMetal_CreateFontsTexture(dev);
    }
#else
    vk_imgui_fonts_refresh();
#endif
}

bool RenderHost::init(int initial_ui_lang, bool enable_screenshot_readback) {
    if (initialized_) return true;

    ui_window_init();
    win_ = ui_window();
    if (!win_) return false;
    input_mouse_release(win_);
    // Back from the game: its window is this one, and in full screen it stayed so with no way out but Alt+F4. The start
    // screen is a window (runtime/nvn/vulkan/device.c ui_window_init); the setting is kept, Play applies it again. Waited
    // for (SDL_SyncWindow has a timeout): the sizes just below are read from it.
    if (SDL_GetWindowFlags(win_) & SDL_WINDOW_FULLSCREEN) {
        SDL_SetWindowFullscreen(win_, false);
        SDL_SyncWindow(win_);
    }

#ifdef RT_METAL
    @autoreleasepool {
        CAMetalLayer *layer = (__bridge CAMetalLayer *)ui_metal_layer();
        id<MTLDevice> dev = (__bridge id<MTLDevice>)ui_metal_device();
        id<MTLCommandQueue> queue = dev ? [dev newCommandQueue] : nil;
        if (!layer || !dev || !queue) return false;
        if (enable_screenshot_readback) layer.framebufferOnly = NO;
        metal_layer_ = (__bridge void *)layer;
        metal_device_ = (__bridge void *)dev;
        metal_queue_ = (__bridge_retained void *)queue;
    }
#else
    (void)enable_screenshot_readback;
#endif

    IMGUI_CHECKVERSION();
    prev_ctx_ = ImGui::GetCurrentContext();
    ctx_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx_);

    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.IniFilename = nullptr;

    compute_scales(raster_scale_, fb_scale_, ui_scale_);
    fit_window(true);
    ui_design::build_font_set(io, raster_scale_, fb_scale_, initial_ui_lang, fonts_);
    ui_design::apply_imgui_style(ImGui::GetStyle(), ui_scale_);

#ifdef RT_METAL
    @autoreleasepool {
        ImGui_ImplSDL3_InitForMetal(win_);
        if (!ImGui_ImplMetal_Init((__bridge id<MTLDevice>)metal_device_)) {
            ImGui_ImplSDL3_Shutdown();
            ImGui::DestroyContext(ctx_);
            ctx_ = nullptr;
            ImGui::SetCurrentContext(prev_ctx_);
            prev_ctx_ = nullptr;
            id<MTLCommandQueue> q = (__bridge_transfer id<MTLCommandQueue>)metal_queue_;
            (void)q;
            metal_queue_ = metal_layer_ = metal_device_ = nullptr;
            win_ = nullptr;
            return false;
        }
    }
#else
    ImGui_ImplSDL3_InitForVulkan(win_);
    if (!vk_imgui_backend_init()) {
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext(ctx_);
        ctx_ = nullptr;
        ImGui::SetCurrentContext(prev_ctx_);
        prev_ctx_ = nullptr;
        win_ = nullptr;
        return false;
    }
#endif

    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0);
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;

    initialized_ = true;
    return true;
}

bool RenderHost::refresh_fonts_if_needed(int ui_lang) {
    if (!initialized_ || !win_) return false;
    if (SDL_GetWindowFlags(win_) & SDL_WINDOW_MINIMIZED) return false;
    float rs = raster_scale_, fb = fb_scale_, ui = ui_scale_;
    compute_scales(rs, fb, ui);
    if (!ui_design::font_set_needs_rebuild(fonts_, rs, fb, ui_lang)) return false;

    const bool ui_changed = (std::fabs(ui - ui_scale_) > 0.05f);
    raster_scale_ = rs;
    fb_scale_ = fb;
    ui_scale_ = ui;
    ui_design::build_font_set(ImGui::GetIO(), raster_scale_, fb_scale_, ui_lang, fonts_);
    if (ui_changed) {
        ui_design::apply_imgui_style(ImGui::GetStyle(), ui_scale_);
        fit_window(false);  // (moved to a display of another scale: another minimum)
    }
    upload_fonts_to_gpu();
    return true;
}

bool RenderHost::begin_frame(bool &out_minimized) {
    out_minimized = false;
    if (!initialized_ || !win_) return false;

    if (SDL_GetWindowFlags(win_) & SDL_WINDOW_MINIMIZED) {
        out_minimized = true;
        SDL_Delay(50);
        return false;
    }

    const auto &bg = ui_design::tokens().bg_canvas;

#ifdef RT_METAL
    bool metal_ok = false;
    @autoreleasepool {
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(win_, &w, &h);
        if (w <= 0 || h <= 0) {
            SDL_Delay(16);
            return false;
        }
        CAMetalLayer *layer = (__bridge CAMetalLayer *)metal_layer_;
        layer.drawableSize = CGSizeMake(w, h);
        id<CAMetalDrawable> drawable = [layer nextDrawable];
        if (!drawable) {
            SDL_Delay(16);
            return false;
        }
        MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture = drawable.texture;
        rp.colorAttachments[0].loadAction = MTLLoadActionClear;
        rp.colorAttachments[0].clearColor = MTLClearColorMake(bg.x, bg.y, bg.z, 1.0);
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)metal_queue_;
        id<MTLCommandBuffer> cb = [queue commandBuffer];
        id<MTLRenderCommandEncoder> enc = cb ? [cb renderCommandEncoderWithDescriptor:rp] : nil;
        if (!cb || !enc) {
            SDL_Delay(16);
            return false;
        }
        ImGui_ImplMetal_NewFrame(rp);
        metal_drawable_ = (__bridge_retained void *)drawable;
        metal_cb_ = (__bridge_retained void *)cb;
        metal_enc_ = (__bridge_retained void *)enc;
        metal_ok = true;
    }
    if (!metal_ok) return false;
#else
    const SDL_DisplayMode *dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win_));
    const uint64_t period =
        static_cast<uint64_t>(1e9 / (dm && dm->refresh_rate > 1.0f ? dm->refresh_rate : 60.0f));
    const uint64_t now = plat_now_ns();
    const bool on_time = next_frame_ns_ > now && (next_frame_ns_ - now) <= period;
    if (on_time) plat_sleep_until_ns(next_frame_ns_);
    next_frame_ns_ = (on_time ? next_frame_ns_ : now) + period;

    const float clear_col[4] = {bg.x, bg.y, bg.z, 1.0f};
    if (!vk_frame_begin(clear_col)) {
        SDL_Delay(16);
        return false;
    }
    ImGui_ImplVulkan_NewFrame();
#endif

    ImGui_ImplSDL3_NewFrame();
    if (SDL_HasGamepad()) {
        ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_HasGamepad;
    }
    ImGui::NewFrame();
    // (holding X - Nintendo's Y, Square - is ImGui's own window switcher, a list of "(Untitled)" over the page: the button
    // is claimed every frame, ahead of the press. A row's "?" takes it from here, option_rows.mm tip_key)
    ImGui::SetKeyOwner(ImGuiKey_GamepadFaceLeft, ImHashStr("##no-window-switcher"), ImGuiInputFlags_LockUntilRelease);
    frame_active_ = true;
    return true;
}

bool RenderHost::end_frame(const char *screenshot_path) {
    if (!initialized_ || !frame_active_) return false;
    frame_active_ = false;

    ImGui::Render();

    bool wrote_shot = false;
#ifdef RT_METAL
    @autoreleasepool {
        id<CAMetalDrawable> drawable = (__bridge_transfer id<CAMetalDrawable>)metal_drawable_;
        id<MTLCommandBuffer> cb = (__bridge_transfer id<MTLCommandBuffer>)metal_cb_;
        id<MTLRenderCommandEncoder> enc = (__bridge_transfer id<MTLRenderCommandEncoder>)metal_enc_;
        metal_drawable_ = metal_cb_ = metal_enc_ = nullptr;

        ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cb, enc);
        [enc endEncoding];
        id<MTLTexture> shot = nil;
        if (screenshot_path && *screenshot_path) {
            id<MTLDevice> dev = (__bridge id<MTLDevice>)metal_device_;
            MTLTextureDescriptor *td = [MTLTextureDescriptor
                texture2DDescriptorWithPixelFormat:drawable.texture.pixelFormat
                                             width:drawable.texture.width
                                            height:drawable.texture.height
                                         mipmapped:NO];
            td.storageMode = MTLStorageModeShared;
            shot = [dev newTextureWithDescriptor:td];
            id<MTLBlitCommandEncoder> bl = [cb blitCommandEncoder];
            [bl copyFromTexture:drawable.texture toTexture:shot];
            [bl endEncoding];
        }
        [cb presentDrawable:drawable];
        [cb commit];
        if (metal_last_cb_) {
            id<MTLCommandBuffer> prev_cb = (__bridge_transfer id<MTLCommandBuffer>)metal_last_cb_;
            [prev_cb waitUntilCompleted];
            metal_last_cb_ = nullptr;
        }
        if (shot && screenshot_path) {
            [cb waitUntilCompleted];
            save_metal_png(shot, screenshot_path);
            wrote_shot = true;
            backend_ui_textures_flush_retired(true);
        } else {
            // Keep a retained handle to the committed command buffer so shutdown() can drain it
            // cleanly, and step the double-buffered Metal retirement queue after prev_cb completed.
            metal_last_cb_ = (__bridge_retained void *)cb;
            backend_ui_textures_flush_retired(false);
        }
    }
#else
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), static_cast<VkCommandBuffer>(vk_frame_cmd()));
    const bool want_shot = (screenshot_path && *screenshot_path);
    if (want_shot) utf8_remove_file(screenshot_path);
    vk_frame_end(want_shot ? screenshot_path : nullptr);
    // Safe between-frame flush of any UI textures retired during this frame (after upload + draw submission).
    backend_ui_textures_flush_retired();
    if (want_shot) {
        long last = -1;
        for (int i = 0; i < 100; i++) {
            SDL_Delay(50);
            std::error_code ec;
            auto sz = std::filesystem::file_size(utf8_path(screenshot_path), ec);
            long size = (!ec && sz > 0) ? static_cast<long>(sz) : -1;
            if (size > 0 && size == last) {
                wrote_shot = true;
                break;
            }
            last = size;
        }
    }
#endif
    return wrote_shot;
}

void RenderHost::shutdown(bool apply_fullscreen_on_play) {
    if (!initialized_) return;

    if (apply_fullscreen_on_play && win_ && g_settings.fullscreen &&
        !std::getenv("LARECOMP_WINDOW") && !std::getenv("LARECOMP_HIDDEN")) {
        SDL_SetWindowFullscreen(win_, true);
    }
    if (win_) SDL_SetWindowMinimumSize(win_, 0, 0);  // (the start screen's: the game's window may be any size)

#ifdef RT_METAL
    @autoreleasepool {
        if (frame_active_) {
            frame_active_ = false;
            ImGui::EndFrame();
            id<MTLRenderCommandEncoder> enc = (__bridge_transfer id<MTLRenderCommandEncoder>)metal_enc_;
            id<MTLCommandBuffer> cb = (__bridge_transfer id<MTLCommandBuffer>)metal_cb_;
            id<CAMetalDrawable> drawable = (__bridge_transfer id<CAMetalDrawable>)metal_drawable_;
            metal_enc_ = metal_cb_ = metal_drawable_ = nullptr;
            if (enc) [enc endEncoding];
            (void)cb;
            (void)drawable;
        }
        if (metal_last_cb_) {
            id<MTLCommandBuffer> prev_cb = (__bridge_transfer id<MTLCommandBuffer>)metal_last_cb_;
            [prev_cb waitUntilCompleted];
            metal_last_cb_ = nullptr;
        }
        backend_ui_textures_flush_retired(true);
        ImGui_ImplMetal_Shutdown();
        if (metal_queue_) {
            id<MTLCommandQueue> q = (__bridge_transfer id<MTLCommandQueue>)metal_queue_;
            (void)q;
            metal_queue_ = nullptr;
        }
        metal_layer_ = metal_device_ = nullptr;
    }
#else
    if (frame_active_) {
        frame_active_ = false;
        ImGui::EndFrame();
        vk_frame_end(nullptr);
    }
    backend_ui_textures_flush_retired();
    vk_imgui_backend_shutdown();
#endif
    ImGui_ImplSDL3_Shutdown();
    if (ctx_) {
        ImGui::DestroyContext(ctx_);
        ctx_ = nullptr;
    }
    ImGui::SetCurrentContext(prev_ctx_);
    prev_ctx_ = nullptr;
    win_ = nullptr;
    initialized_ = false;
}

}  // namespace launcher
