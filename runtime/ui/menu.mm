// In-game overlay menu built with Dear ImGui (Metal renderer on macOS, Vulkan elsewhere; input fed from SDL events).
//
// Threads: SDL events arrive on the main thread and are queued; the menu is laid out and drawn on the
// render thread inside backend_present, after the game image, into the same drawable.
#ifdef RT_METAL
#import <Metal/Metal.h>
#endif
#include <algorithm>
#include <SDL3/SDL.h>
#include <math.h>
#include <pthread.h>
#include <atomic>
#include <string>
#include <vector>

#include "imgui.h"
#include "cjk_font.h"
#include "option_rows.h"
#include "imgui_internal.h"  // (NavCursorVisible)
#include "osk.h"
#include "pad_nav.h"
#ifdef RT_METAL
#include "imgui_impl_metal.h"
extern "C" void *ui_metal_device(void);  // runtime/nvn/metal.m
#else
#include "imgui_impl_vulkan.h"
extern "C" bool vk_imgui_backend_init(void);  // runtime/nvn/vulkan/imgui_glue.cpp
extern "C" void vk_imgui_fonts_refresh(void);
// runtime/nvn/vulkan/device.c: the command buffer ImGui records into (a secondary one the recorder thread executes in
// the window image's commands, or that buffer itself after the recorder caught up), then handed back
extern "C" void *vk_overlay_begin(void *window_cmd);
extern "C" void vk_overlay_end(void *window_cmd, void *cmd);
extern "C" uint64_t vk_imgui_texture_rgba(const void *rgba, int w, int h);  // imgui_glue.cpp
extern "C" int vk_hdr_state(void);  // device.c: 0 the display isn't in HDR mode, 1 it is, 2 HDR output on
#endif

extern "C" {
#include "../hle.h"
#include "../settings.h"
#include "../perfmon.h"
extern int g_game_is_la;  // runtime/kernel.c: Link's Awakening (its own tabs: randomizer, warp, cheats...)
#include "menu.h"
#include "../services/linkplay_settings.h"
void input_reset(void);
void save_editor_draw(float scale);  // save_editor.mm
extern "C" int game_in_play(void);  // hle/warp.c
void save_editor_on_open(void);
void rando_tab_draw(float scale);
bool warp_tab_draw(float scale);  // warp_tab.mm: true when a warp started
extern "C" void cheats_draw(float scale);  // cheats.mm
extern "C" int settings_on_steam_deck(void);  // settings.c
extern "C" void difficulty_draw(float scale);  // difficulty.mm
void controls_tab_draw(float scale);  // controls_ui.mm
bool controls_ui_took_back(void);
bool rando_tab_took_back(void);  // rando_tab.mm: B went back from the Triforce hunt's count
#include "../fast_forward.h"
#include "../hle/sv_battle_tower.h"
#include "../hle/sv_items.h"
#include "../hle/sv_nuzlocke.h"
#include "../hle/sv_nuzlocke_mark.h"
#include "../hle/sv_tera_raid_shiny.h"
#include "nuzlocke_mark_image.h"
#include "nuzlocke_rules_text.h"
#include "../input_bind.h"
#include "../paths.h"
extern "C" bool vk_dlaa_wanted(void);  // (runtime/nvn/vulkan/dlaa.c: F1 > Temporal anti-aliasing DLAA)
extern "C" bool vk_dlaa_available(void);
extern "C" bool vk_dlssg_available(void);
extern "C" const char *rt_version(void);  // (runtime/ui/launcher.mm: LARECOMP_VERSION)
}

#define TR(en, pt) UI_TR(en, pt)  // (runtime/settings.h: English, or Portuguese as the start screen's PT | EN)
extern "C" int rt_sv_world_detail_boot(void);  // (hle/npc_detail.c: the World detail level the game started with)

// ------------------------------------------------------------------ state shared with the main thread
static std::atomic<bool> g_open{false};
static std::atomic<bool> g_text_busy{false};  // a text field / the on-screen keyboard has the keys (render thread: ui_text_busy)
static std::atomic<bool> g_want_fullscreen_apply{false};

struct QEvent {
    enum { KEY, ANALOG, MOUSE_POS, MOUSE_BUTTON, WHEEL, TEXT } kind;
    ImGuiKey key;
    bool down;
    float value, x, y;
    int button;
    char text[32];
};
static pthread_mutex_t q_lock = PTHREAD_MUTEX_INITIALIZER;
static std::vector<QEvent> q_events;
static float g_pixel_density = 1;

static void push(const QEvent &e) {
    pthread_mutex_lock(&q_lock);
    q_events.push_back(e);
    pthread_mutex_unlock(&q_lock);
}

// A line at the bottom of the screen for a few seconds, from any thread (runtime/hle/framepace.c: 60 fps turned off)
static char g_notice_text[256];
static std::atomic<uint64_t> g_notice_until{0};
extern "C" void menu_notice(const char *text, int seconds) {
    pthread_mutex_lock(&q_lock);
    snprintf(g_notice_text, sizeof g_notice_text, "%s", text);
    pthread_mutex_unlock(&q_lock);
    g_notice_until = SDL_GetTicks() + (uint64_t)seconds * 1000;
}

// The Shiny Alert's notice (runtime/hle/sv_shiny_alert.c): our own panel in the top right corner, where the game puts its
// notices (the game's own can't say it: its lines are all in its message files)
static char g_shiny_text[160];
static std::atomic<uint64_t> g_shiny_from{0}, g_shiny_until{0};
extern "C" void menu_shiny_notice(const char *text, int seconds) {
    pthread_mutex_lock(&q_lock);
    snprintf(g_shiny_text, sizeof g_shiny_text, "%s", text);
    pthread_mutex_unlock(&q_lock);
    uint64_t now = SDL_GetTicks();
    if (now >= g_shiny_until.load()) g_shiny_from = now;  // (one still up stays where it is)
    g_shiny_until = now + (uint64_t)seconds * 1000;
}

bool menu_is_open(void) { return g_open.load(); }
static void set_open(bool open);
extern "C" void menu_test_open(void) {
    set_open(true);
    if (getenv("LARECOMP_MENU_TAB")) { extern int g_tab_request_ext; g_tab_request_ext = atoi(getenv("LARECOMP_MENU_TAB")); }
}

void menu_tabs_focus(bool first_tab);
static void set_open(bool open) {
    if (open == g_open.load()) return;
    g_open.store(open);
    input_reset();  // nothing held while the menu had focus leaks into the game
    bind_capture_cancel();
    if (open) {
        save_editor_on_open();
        static bool opened;  // the controller's cursor: the first tab (Controls) the first time this session, later the
        menu_tabs_focus(!opened);  // selected one
        opened = true;
    }
    else { settings_save(); osk_cancel(); g_text_busy = false; }
}

static ImGuiKey key_from_scancode(SDL_Scancode sc) {
    switch (sc) {
    case SDL_SCANCODE_UP: return ImGuiKey_UpArrow;
    case SDL_SCANCODE_DOWN: return ImGuiKey_DownArrow;
    case SDL_SCANCODE_LEFT: return ImGuiKey_LeftArrow;
    case SDL_SCANCODE_RIGHT: return ImGuiKey_RightArrow;
    case SDL_SCANCODE_RETURN: return ImGuiKey_Enter;
    case SDL_SCANCODE_KP_ENTER: return ImGuiKey_KeypadEnter;
    case SDL_SCANCODE_SPACE: return ImGuiKey_Space;
    case SDL_SCANCODE_TAB: return ImGuiKey_Tab;
    case SDL_SCANCODE_BACKSPACE: return ImGuiKey_Backspace;
    case SDL_SCANCODE_DELETE: return ImGuiKey_Delete;
    case SDL_SCANCODE_HOME: return ImGuiKey_Home;
    case SDL_SCANCODE_END: return ImGuiKey_End;
    case SDL_SCANCODE_PAGEUP: return ImGuiKey_PageUp;
    case SDL_SCANCODE_PAGEDOWN: return ImGuiKey_PageDown;
    case SDL_SCANCODE_LSHIFT: return ImGuiKey_LeftShift;
    case SDL_SCANCODE_RSHIFT: return ImGuiKey_RightShift;
    case SDL_SCANCODE_LCTRL: return ImGuiKey_LeftCtrl;
    case SDL_SCANCODE_RCTRL: return ImGuiKey_RightCtrl;
    case SDL_SCANCODE_LGUI: return ImGuiKey_LeftSuper;
    case SDL_SCANCODE_RGUI: return ImGuiKey_RightSuper;
    case SDL_SCANCODE_A: return ImGuiKey_A;
    case SDL_SCANCODE_C: return ImGuiKey_C;
    case SDL_SCANCODE_V: return ImGuiKey_V;
    case SDL_SCANCODE_X: return ImGuiKey_X;
    case SDL_SCANCODE_Z: return ImGuiKey_Z;
    case SDL_SCANCODE_Q: return ImGuiKey_Q;  // previous tab
    case SDL_SCANCODE_E: return ImGuiKey_E;  // next tab
    default: return ImGuiKey_None;
    }
}


// ---- software keyboard (runtime/hle/swkbd.c: the game's name entry etc.) --------------------------------------
// The game thread waits in menu_keyboard_run (re-presenting the last frame); this dialog takes the text: typed
// directly when the player last used a keyboard, an on-screen keyboard (d-pad + confirm, back deletes, Start / + OK; buttons as in pad_nav.h) when
// they last used a controller.
static std::atomic<int> g_kbd{0};  // 1 open, 2 confirmed, 3 cancelled
static std::atomic<bool> g_last_pad{false};
static char g_kbd_text[96];
static int g_kbd_max = 8;
// (rt_sv_nuzlocke_screen, sv_nuzlocke.h: the Nuzlocke mode's game over screen is up)
extern "C" bool rt_sv_prologue_screen(void);  // runtime/hle/sv_prologue.c: asking whether to skip the prologue
extern "C" bool rt_sv_prologue_busy(void);     // skipping: waiting for the save
extern "C" int rt_sv_prologue_question(void);  // 1: normal or Nuzlocke, 2: skip the prologue
extern "C" void rt_sv_prologue_choose(bool nuzlocke);
extern "C" void rt_sv_prologue_answer(bool skip);
static bool capturing() { return g_open.load() || g_kbd.load() == 1 || rt_sv_nuzlocke_screen() || rt_sv_prologue_screen(); }
// The game's name limit counts characters as the console's keyboard does, in UTF-16 units (a character past U+FFFF
// takes two); the text is UTF-8. Cuts s after max_units of them, only between characters (a character left incomplete
// - a cut inside it, or bytes that are no character - goes too, with the rest), and returns how many units are left.
static int kbd_cut(char *s, int max_units) {
    int units = 0;
    for (unsigned char *p = (unsigned char *)s; *p;) {
        int n = *p < 0x80 ? 1 : *p >= 0xc2 && *p <= 0xdf ? 2 : *p >= 0xe0 && *p <= 0xef ? 3 : *p >= 0xf0 && *p <= 0xf4 ? 4 : 0;
        int i = 1;
        while (i < n && (p[i] & 0xc0) == 0x80) i++;
        if (i == n && n > 2 && ((*p == 0xe0 && p[1] < 0xa0) || (*p == 0xed && p[1] > 0x9f) || (*p == 0xf0 && p[1] < 0x90) ||
                                (*p == 0xf4 && p[1] > 0x8f)))
            n = 0;  // (overlong, a surrogate or past U+10FFFF: the game's UTF-8 conversion refuses those too)
        int u = n == 4 ? 2 : 1;
        if (!n || i < n || units + u > max_units) { *p = 0; break; }
        units += u, p += n;
    }
    return units;
}
// The game gets no input while this is true (runtime/hle/input.c): menu or name entry up.
extern "C" bool menu_input_captured(void) { return capturing(); }

bool menu_handle_event(const SDL_Event *e) {
    static bool back_down, start_down;
    if (g_open.load() && bind_capture_event(e)) return true;  // Controls tab waiting for a new binding: it takes the press
    if (e->type == SDL_EVENT_KEY_DOWN) g_last_pad = false;
    if (e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) g_last_pad = true;
    if (g_kbd.load() == 1 && e->type == SDL_EVENT_KEY_DOWN && !e->key.repeat) {  // Enter confirms, Esc cancels
        if (e->key.scancode == SDL_SCANCODE_RETURN || e->key.scancode == SDL_SCANCODE_KP_ENTER) { g_kbd = 2; return true; }
        if (e->key.scancode == SDL_SCANCODE_ESCAPE) { g_kbd = 3; return true; }
    }
    if (g_kbd.load() == 1 && e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && e->gbutton.button == SDL_GAMEPAD_BUTTON_START) {
        g_kbd = 2;
        return true;
    }
    // typing (a text field, the on-screen keyboard, the name entry): keys are text, not menu shortcuts
    bool typing = g_kbd.load() == 1 || (g_open.load() && g_text_busy.load()) ||
                  ((rt_sv_nuzlocke_screen() || rt_sv_prologue_screen()) && !g_open.load());  // (the game over screen: the menu doesn't open over it)
    switch (e->type) {
    case SDL_EVENT_KEY_DOWN:
        if (!e->key.repeat && (e->key.scancode == SDL_SCANCODE_F1 ||
                               (e->key.scancode == SDL_SCANCODE_ESCAPE && !g_open.load()))) {
            if (!typing) set_open(!g_open.load());  // (Esc with the menu open goes to ImGui below: it cancels a field)
            return true;
        }
        if (!e->key.repeat && (e->key.scancode == SDL_SCANCODE_F11 ||
                               (e->key.scancode == SDL_SCANCODE_RETURN && (e->key.mod & (SDL_KMOD_ALT | SDL_KMOD_GUI))) ||
                               (e->key.scancode == SDL_SCANCODE_F && (e->key.mod & SDL_KMOD_GUI) && (e->key.mod & SDL_KMOD_CTRL)))) {
            g_settings.fullscreen = !g_settings.fullscreen;
            g_want_fullscreen_apply.store(true);
            settings_save();
            return true;
        }
        /* fallthrough */
    case SDL_EVENT_KEY_UP: {
        if (!capturing()) return false;
        bool down = e->type == SDL_EVENT_KEY_DOWN;
        if (down && e->key.scancode == SDL_SCANCODE_ESCAPE) {  // Esc: back out of popups, else close
            QEvent q = {};
            q.kind = QEvent::KEY; q.key = ImGuiKey_Escape; q.down = true; push(q);
            q.down = false; push(q);
            return true;
        }
        ImGuiKey k = key_from_scancode(e->key.scancode);
        if (k != ImGuiKey_None) { QEvent q = {}; q.kind = QEvent::KEY; q.key = k; q.down = down; push(q); }
        return true;
    }
    case SDL_EVENT_TEXT_INPUT:
        if (!capturing()) return false;
        { QEvent q = {}; q.kind = QEvent::TEXT; strlcpy(q.text, e->text.text, sizeof q.text); push(q); }
        return true;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        bool down = e->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        if (e->gbutton.button == SDL_GAMEPAD_BUTTON_BACK) back_down = down;
        if (e->gbutton.button == SDL_GAMEPAD_BUTTON_START) start_down = down;
        if (down && !typing && ((back_down && start_down) || e->gbutton.button == SDL_GAMEPAD_BUTTON_GUIDE)) {
            set_open(!g_open.load());
            return true;
        }
        if (!capturing()) return false;
        ImGuiKey k = ui_pad_key(e->gbutton.which, e->gbutton.button, down);  // (confirm / back: pad_nav.h)
        if (k != ImGuiKey_None) { QEvent q = {}; q.kind = QEvent::KEY; q.key = k; q.down = down; push(q); }
        return true;
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        if (!capturing()) return false;
        float v = e->gaxis.value / 32767.0f;
        QEvent q = {};
        q.kind = QEvent::ANALOG;
        switch (e->gaxis.axis) {
        case SDL_GAMEPAD_AXIS_LEFTX:
            q.key = ImGuiKey_GamepadLStickLeft; q.value = v < -0.3f ? -v : 0; push(q);
            q.key = ImGuiKey_GamepadLStickRight; q.value = v > 0.3f ? v : 0; push(q);
            break;
        case SDL_GAMEPAD_AXIS_LEFTY:
            q.key = ImGuiKey_GamepadLStickUp; q.value = v < -0.3f ? -v : 0; push(q);
            q.key = ImGuiKey_GamepadLStickDown; q.value = v > 0.3f ? v : 0; push(q);
            break;
        case SDL_GAMEPAD_AXIS_LEFT_TRIGGER: q.key = ImGuiKey_GamepadL2; q.value = v; push(q); break;
        case SDL_GAMEPAD_AXIS_RIGHT_TRIGGER: q.key = ImGuiKey_GamepadR2; q.value = v; push(q); break;
        default: break;
        }
        return true;
    }
    case SDL_EVENT_MOUSE_MOTION:
        if (!capturing()) return false;
        { QEvent q = {}; q.kind = QEvent::MOUSE_POS; q.x = e->motion.x * g_pixel_density; q.y = e->motion.y * g_pixel_density; push(q); }
        return true;
    case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
        if (!capturing()) return false;
        {
            QEvent q = {};
            q.kind = QEvent::MOUSE_BUTTON;
            q.button = e->button.button == SDL_BUTTON_LEFT ? 0 : e->button.button == SDL_BUTTON_RIGHT ? 1 : 2;
            q.down = e->type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            push(q);
        }
        return true;
    case SDL_EVENT_MOUSE_WHEEL:
        if (!capturing()) return false;
        { QEvent q = {}; q.kind = QEvent::WHEEL; q.x = e->wheel.x; q.y = e->wheel.y; push(q); }
        return true;
    default:
        return false;
    }
}

extern "C" uint32_t g_window_resize_request;  // (test scripts: runtime/hle/input.c "resize")
extern "C" int g_start_screen;  // runtime/hle/warp.c: the start screen is up (a linkage spec is namespace scope only)
void menu_apply_window_requests(void *win) {
    SDL_Window *w = (SDL_Window *)win;
    g_pixel_density = SDL_GetWindowPixelDensity(w);
    static bool text_input;
    bool want_text = capturing();
    if (want_text != text_input) {
        if (want_text) SDL_StartTextInput(w);
        else SDL_StopTextInput(w);
        text_input = want_text;
    }
    // On the start screen the window stays as it opened (a window) unless the menu asks; in game the setting applies
    // at the first frame and on each change
    static bool first_game = true;
    bool asked = g_want_fullscreen_apply.exchange(false);
    if (g_start_screen ? asked : (first_game || asked)) {
        if (!g_start_screen) first_game = false;
        SDL_SetWindowFullscreen(w, g_settings.fullscreen);
    }
    if (uint32_t r = __atomic_exchange_n(&g_window_resize_request, 0u, __ATOMIC_RELAXED))
        SDL_SetWindowSize(w, (int)(r >> 16), (int)(r & 0xffff));
}

// ------------------------------------------------------------------ render thread
static bool g_inited;
static ImGuiContext *g_ctx;  // ours: the start screen (back to it after a reboot) has its own context
static ImFont *g_font, *g_font_big;
static ImFont *g_menu_font, *g_menu_font_big;  // the menu window (Baloo 2); everything else keeps g_font
static int g_tab, g_tab_request = -2;  // (-2: no request; -1 is the Prelaunch tab)
static int g_focus_tab = -99;  // put the nav cursor on this tab next frame (-100: the selected one; -99: none)
static int g_focus_frames;

// The start screen's Settings opening: the controller's cursor starts on the first tab the first time in a session,
// later on the tab that's selected
static bool g_page_fresh_seen;  // (focus_check: the menu opened)
static bool g_page_fresh;  // the page shown hasn't been entered yet: the first Down goes to its first enabled row
static bool g_page_focus_next;  // (that page has no option rows: its first control takes the cursor next frame)
static int g_shown_tab = -1000;  // the page drawn last (its id)
void menu_tabs_focus(bool first_tab) {
    g_focus_tab = first_tab ? -1 : -100, g_focus_frames = 0, g_page_fresh = g_page_fresh_seen = true;
}
int g_tab_request_ext = -1;

// PokeV-Recomp's look, as its start screen: night blue panels, gold for what's selected, teal for headings
static void style_init(void) {
    ImGuiStyle &s = ImGui::GetStyle();
    ImGui::StyleColorsDark();
    s.WindowRounding = 18; s.FrameRounding = 10; s.GrabRounding = 10; s.TabRounding = 10; s.ChildRounding = 14;
    s.PopupRounding = 14;
    s.WindowPadding = ImVec2(28, 24); s.FramePadding = ImVec2(14, 8); s.ItemSpacing = ImVec2(14, 12);
    s.WindowBorderSize = 1; s.PopupBorderSize = 1; s.ScrollbarSize = 16; s.TabBarBorderSize = 1;
    ImVec4 *c = s.Colors;
    ImVec4 gold(0.95f, 0.71f, 0.27f, 1), gold_dim(0.62f, 0.47f, 0.18f, 1), glass(1, 1, 1, 0.07f), glass_hi(1, 1, 1, 0.13f);
    c[ImGuiCol_WindowBg] = ImVec4(0.03f, 0.07f, 0.12f, 0.95f);
    c[ImGuiCol_ChildBg] = ImVec4(0.05f, 0.10f, 0.16f, 0.80f);
    c[ImGuiCol_PopupBg] = ImVec4(0.04f, 0.09f, 0.15f, 0.98f);
    c[ImGuiCol_Border] = ImVec4(1, 1, 1, 0.10f);
    c[ImGuiCol_Text] = ImVec4(0.93f, 0.95f, 0.96f, 1);
    c[ImGuiCol_TextDisabled] = ImVec4(0.62f, 0.70f, 0.76f, 1);
    c[ImGuiCol_FrameBg] = glass;
    c[ImGuiCol_FrameBgHovered] = glass_hi;
    c[ImGuiCol_FrameBgActive] = ImVec4(0.95f, 0.71f, 0.27f, 0.25f);
    c[ImGuiCol_Button] = glass;
    c[ImGuiCol_ButtonHovered] = ImVec4(0.95f, 0.71f, 0.27f, 0.30f);
    c[ImGuiCol_ButtonActive] = ImVec4(0.95f, 0.71f, 0.27f, 0.50f);
    c[ImGuiCol_Header] = glass_hi;
    c[ImGuiCol_HeaderHovered] = ImVec4(0.95f, 0.71f, 0.27f, 0.22f);
    c[ImGuiCol_HeaderActive] = ImVec4(0.95f, 0.71f, 0.27f, 0.38f);
    c[ImGuiCol_Tab] = ImVec4(1, 1, 1, 0.04f);
    c[ImGuiCol_TabHovered] = ImVec4(1, 1, 1, 0.12f);
    c[ImGuiCol_TabSelected] = ImVec4(0.95f, 0.71f, 0.27f, 0.20f);
    c[ImGuiCol_TabSelectedOverline] = gold;
    c[ImGuiCol_TabDimmed] = c[ImGuiCol_Tab];
    c[ImGuiCol_TabDimmedSelected] = c[ImGuiCol_TabSelected];
    c[ImGuiCol_CheckMark] = gold;
    c[ImGuiCol_SliderGrab] = gold_dim;
    c[ImGuiCol_SliderGrabActive] = gold;
    c[ImGuiCol_NavCursor] = gold;
    c[ImGuiCol_Separator] = ImVec4(1, 1, 1, 0.10f);
    c[ImGuiCol_TableHeaderBg] = ImVec4(1, 1, 1, 0.06f);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.03f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.14f);
    c[ImGuiCol_TitleBg] = c[ImGuiCol_TitleBgActive] = c[ImGuiCol_WindowBg];
}


static int g_fonts_lang;  // the language they were loaded for
static bool g_fonts_game;  // the menu's font is the game's own (cache/menu_font)
static bool game_font_there(void) {
    FILE *a = fopen("cache/menu_font/text.otf", "rb"), *b = fopen("cache/menu_font/title.otf", "rb");
    const bool there = a && b;
    if (a) fclose(a);
    if (b) fclose(b);
    return there;
}
static void fonts_load(void) {
    ImGuiIO &io = ImGui::GetIO();
    static std::vector<ImVector<ImWchar>> keep;  // (the Chinese glyph lists: until the atlas is built)
    keep.clear();
    keep.reserve(8);
    io.Fonts->Clear();
    g_font = g_font_big = g_menu_font = g_menu_font_big = NULL;
    g_fonts_lang = settings_ui_language();
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    char dejavu[1024];  // none of the system's: the bundled DejaVu Sans (third_party/fonts/DejaVu, in every release)
    const char *bundled = rt_resource("DejaVuSans.ttf", "third_party/fonts/DejaVu/DejaVuSans.ttf", dejavu, sizeof dejavu) ? dejavu : NULL;
    const char *paths[] = {"/System/Library/Fonts/Avenir Next.ttc", "/System/Library/Fonts/Helvetica.ttc",
                           "C:/Windows/Fonts/segoeui.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
                           "/usr/share/fonts/TTF/DejaVuSans.ttf", "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf", bundled};
    for (const char *p : paths) {
        if (!p) continue;
        if (FILE *f = fopen(p, "rb")) fclose(f);  // a missing file is an assertion in ImGui, not a NULL return
        else continue;
        if (!g_font && (g_font = io.Fonts->AddFontFromFileTTF(p, 34, &cfg))) cjk_merge(io.Fonts, 34, CJK_ALL, keep);
        if (g_font && !g_font_big) {
            ImFontConfig b = cfg;
            b.FontNo = 0;
            if ((g_font_big = io.Fonts->AddFontFromFileTTF(p, 56, &b))) cjk_merge(io.Fonts, 56, CJK_SHORT, keep);
        }
    }
    // the menu window itself: the game's own text font (FOT-RodinNTLG Pro, taken from the player's files by the start
    // screen: launcher.mm menu_font_kick), else Baloo 2 SemiBold, as on the start screen (shipped, OFL), at its Settings
    // window's sizes; the FPS counter, overlays and on-screen keyboard keep the fonts above
    char baloo[1024];
    g_fonts_game = !getenv("LARECOMP_MENU_FONT") && game_font_there();
    if (g_fonts_game) {
        // The layout is drawn around Baloo's line box, whose letters are half of it; Rodin's fill theirs. So: rasterized
        // at the height that gives Baloo's letters, moved down to the middle of the box, and the box's size told after
        // the atlas is built (FontSize).
        ImFontConfig c = cfg;
        c.GlyphOffset.y = 9;
        if ((g_menu_font = io.Fonts->AddFontFromFileTTF("cache/menu_font/text.otf", 21, &c)))
            cjk_merge(io.Fonts, 27, CJK_ALL, keep, "", 9.0f / 27);  // (Noto's letters are smaller for their size)
        c.GlyphOffset.y = 17;
        if ((g_menu_font_big = io.Fonts->AddFontFromFileTTF("cache/menu_font/title.otf", 39, &c)))
            cjk_merge(io.Fonts, 50, CJK_SHORT, keep, "", 17.0f / 50);
    } else {
        if (const char *f = getenv("LARECOMP_MENU_FONT")) strlcpy(baloo, f, sizeof baloo);  // (test) another weight / face
        if (getenv("LARECOMP_MENU_FONT") || rt_resource("Baloo2-SemiBold.ttf", "third_party/fonts/Baloo2/Baloo2-SemiBold.ttf", baloo, sizeof baloo)) {
            if ((g_menu_font = io.Fonts->AddFontFromFileTTF(baloo, 39, &cfg))) cjk_merge(io.Fonts, 39, CJK_ALL, keep);
            if ((g_menu_font_big = io.Fonts->AddFontFromFileTTF(baloo, 72, &cfg))) cjk_merge(io.Fonts, 72, CJK_SHORT, keep);
        }
    }
    if (!g_font) g_font = io.Fonts->AddFontDefault();
    if (!g_font_big) g_font_big = g_font;
    if (!g_menu_font || !g_menu_font_big) g_menu_font = g_font, g_menu_font_big = g_font_big, g_fonts_game = false;
    if (g_fonts_game) {  // (the size it is drawn at is the line box's, not the height it was rasterized at)
        io.Fonts->Build();
        g_menu_font->FontSize = 39, g_menu_font_big->FontSize = 72;
    }
}

#ifdef RT_METAL
static void init(id<MTLDevice> dev) {
#else
static void init(void) {
#endif
    IMGUI_CHECKVERSION();
    g_ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(g_ctx);
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasMouseCursors;  // (the menu is sized by its edges too; the shape stays an arrow)
    io.IniFilename = NULL;
    fonts_load();
    style_init();
#ifdef RT_METAL
    ImGui_ImplMetal_Init(dev);
#else
    vk_imgui_backend_init();
#endif
    g_inited = true;
}

static void drain_events(ImGuiIO &io) {
    pthread_mutex_lock(&q_lock);
    std::vector<QEvent> ev;
    ev.swap(q_events);
    pthread_mutex_unlock(&q_lock);
    for (const QEvent &q : ev) {
        switch (q.kind) {
        case QEvent::KEY: io.AddKeyEvent(q.key, q.down); break;
        case QEvent::ANALOG: io.AddKeyAnalogEvent(q.key, q.value > 0.1f, q.value); break;
        case QEvent::MOUSE_POS: io.AddMousePosEvent(q.x, q.y); break;
        case QEvent::MOUSE_BUTTON: io.AddMouseButtonEvent(q.button, q.down); break;
        case QEvent::WHEEL: io.AddMouseWheelEvent(q.x, q.y); break;
        case QEvent::TEXT: io.AddInputCharactersUTF8(q.text); break;
        }
    }
}

static bool g_tabs_one;  // the small window: only the tab that is shown is in the bar
static bool menu_la_tabs = true;  // tabs_body: Link's Awakening's tabs and rows are shown (false: PokeV-Recomp's own set)
extern "C" bool menu_la_rows(void) { return menu_la_tabs; }  // (runtime/ui/controls_ui.mm)
extern "C" void renderer_get_scale(float *sx, float *sy);
extern "C" int input_pad_family(void);  // runtime/hle/input.c
extern "C" double output_scale_dynamic_factor(void);

// The Display page's rows: the window, how smooth it runs, the mode the game is told it is in, HDR
static void screen_rows(bool in_game) {
    bool la = g_game_is_la && menu_la_tabs;
    (void)la;
    opt_section(TR("Window", "Janela"));
    const char *aspects[] = {TR("Unlocked", "Livre"), TR("Original 16:9", "16:9 original")};
    opt_hint(TR("Fill a wide screen, or keep the game's 16:9.", "Ocupar a tela larga ou manter o 16:9 do jogo."));
    opt_cost(2, 0, 0);
    opt_choice(TR("Aspect ratio", "Proporção"), &g_settings.aspect, aspects, 2, ASPECT_UNLOCKED,
               TR("Unlocked: the view fills the window, so wider (or taller) windows show more of the world - up to "
                  "ultrawide. Original 16:9: the game's own framing, with bars.",
                  "Livre: a imagem ocupa a janela toda, então janelas mais largas (ou mais altas) mostram mais do mundo "
                  "- até ultrawide. 16:9 original: o enquadramento do próprio jogo, com barras."));
    bool fs = g_settings.fullscreen;
    opt_cost(0, 0, 0);
    if (opt_toggle(TR("Fullscreen", "Tela cheia"), &fs, false,
                   TR("Fills the screen. Also: F11, Alt+Enter or Cmd+Ctrl+F.", "Ocupa a tela toda. Também: F11, Alt+Enter ou Cmd+Ctrl+F."))) {
        g_settings.fullscreen = fs;
        g_want_fullscreen_apply.store(true);
    }
    {   // (the performance overlay's four modes: perfmon_draw follows the setting, F10 goes through them)
        const char *shown[] = {TR("Off", "Desligado"), TR("On", "Ligado"), TR("Detailed", "Detalhado"), TR("Advanced", "Avançado")};
        opt_hint(TR("F10 switches it while playing.", "F10 troca durante o jogo."));
        opt_cost(0, 0, 0);
        opt_choice(TR("Show FPS", "Mostrar FPS"), &g_settings.show_fps, shown, 4, 0,
                   TR("On: the frame rate in the top right corner. Detailed: also frame times, GPU, CPU, memory and "
                      "resolution. Advanced: the full monitor. F10 goes through them in this order, then off.",
                      "Ligado: a taxa de quadros no canto superior direito. Detalhado: também tempos de quadro, GPU, CPU, "
                      "memória e resolução. Avançado: o monitor completo. F10 passa por eles nesta ordem e desliga."));
    }
    opt_section(TR("Smoothness", "Fluidez"));
    {   // The game's frame mode (runtime/hle/framepace.c rt_za_frame_cfg): applies from the next frame. Two rows: the
        // rate, and whether 60 falls back to 30 by itself (fps60_lock off) - that fallback is the player's own choice,
        // the recommended settings (settings.c) set 60 without it. Shown on the start screen too (saved for the next
        // start); in game only with the frame hook (a supported game version).
        extern bool g_za_frame_hook, g_fps60_fell_back, g_fps60_uses_fallback;
        if (!in_game || g_za_frame_hook) {  // (g_game_is_la stays 1 until the boot: no help on the start screen)
            int fr = g_settings.fps60 ? 1 : 0;
            const char *rates[] = {TR("30 fps (Switch)", "30 fps (Switch)"), "60 fps"};
            const char *fr_desc = g_fps60_uses_fallback
                ? TR("30 fps: as on the Switch. 60 fps: the game presents every refresh and steps its world 1/60 s "
                     "a frame - smoother, but it needs a fast CPU and GPU: the game counts frames, not time, so "
                     "below 60 fps everything moves in slow motion (see the next option).",
                     "30 fps: como no Switch. 60 fps: o jogo mostra um quadro a cada atualização da tela e avança o "
                     "mundo 1/60 s por quadro - mais fluido, mas pede CPU e GPU rápidas: o jogo conta quadros, não "
                     "tempo, então abaixo de 60 fps tudo fica em câmera lenta (veja a próxima opção).")
                : TR("30 fps: as on the Switch. 60 fps: smoother, and Scarlet / Violet step by real frame time below "
                     "60 fps (so 45-50 fps still runs at normal speed, without slow motion).",
                     "30 fps: como no Switch. 60 fps: mais fluido, e Scarlet / Violet avançam pelo tempo real abaixo "
                     "de 60 fps (então 45-50 fps ainda rodam em velocidade normal, sem câmera lenta).");
            opt_hint(TR("60 is smoother and needs a faster PC.", "60 é mais fluido e pede um PC mais forte."));
            opt_cost(3, 3, 0);
            if (opt_choice(TR("Frame rate", "Taxa de quadros"), &fr, rates, 2, 0, fr_desc))
                g_settings.fps60 = fr == 1;
            // In Z-A (g_fps60_uses_fallback), fps60_lock off falls back to 30 fps to prevent slow motion.
            // In SV, fps60_lock off enables steady.c even-vsync pacing (default on macOS, or LARECOMP_STEADY=1).
            bool show_fall = g_fps60_uses_fallback;
#if defined(__APPLE__) && !defined(RT_METAL)
            if (!show_fall) { const char *se = getenv("LARECOMP_STEADY"); show_fall = !se || atoi(se) != 0; }
#else
            if (!show_fall) { const char *se = getenv("LARECOMP_STEADY"); show_fall = se && atoi(se) != 0; }
#endif
            if (show_fall) {
                bool fall = !g_settings.fps60_lock;
                const char *fall_desc = g_fps60_uses_fallback
                    ? TR("With 60 fps: when this PC doesn't keep 60 for a few seconds, the game goes back to 30 fps by "
                         "itself instead of running in slow motion (choose 60 fps again to retry). Off: it stays at "
                         "60 - smoother when the PC keeps up, slow motion whenever it doesn't.",
                         "Com 60 fps: quando este PC não segura 60 por alguns segundos, o jogo volta para 30 fps sozinho "
                         "em vez de rodar em câmera lenta (escolha 60 fps de novo para tentar outra vez). Desligado: "
                         "fica em 60 - mais fluido quando o PC acompanha, câmera lenta quando não acompanha.")
                    : TR("With 60 fps: when this PC doesn't hold 60, paces frames at an even divisor of the display "
                         "refresh (e.g. 40 or 30 fps on 120 Hz, 30 fps on 60 Hz) to avoid micro-stutter.",
                         "Com 60 fps: quando este PC não segura 60, mantém um ritmo constante múltiplo da taxa da tela "
                         "(ex.: 40 ou 30 fps em 120 Hz, 30 fps em 60 Hz) para evitar micro-engasgos.");
                opt_hint(TR("When this PC can't hold 60.", "Quando o PC não segura 60."));
                if (!g_settings.fps60) opt_disable_next();
                opt_cost(-1, 0, 0);
                if (opt_toggle(TR("Drop to 30 fps when needed", "Cair para 30 fps quando preciso"), &fall, false, fall_desc))
                    g_settings.fps60_lock = !fall;
                if (in_game && g_settings.fps60 && g_fps60_fell_back)
                    opt_note(TR("Running at 30 fps: this PC didn't keep 60 fps.", "Rodando a 30 fps: este PC não segurou 60 fps."), true);
            }
        }
    }
#ifndef RT_METAL
    {   // Frame pacing (runtime/nvn/vulkan/device.c present_mode): a new swapchain at once
        int fp = g_settings.present_fifo ? 1 : 0;
        const char *fps_[] = {TR("Standard", "Padrão"), TR("Smooth", "Suave")};
        opt_hint(TR("Try Smooth if the game stutters.", "Tente Suave se o jogo engasgar."));
        opt_cost(0, 0, 0);
        if (opt_choice(TR("Frame pacing", "Ritmo dos quadros"), &fp, fps_, 2, 0,
                       TR("Smooth: every frame waits for its own refresh of the display (FIFO). Try it if the game "
                          "sometimes stutters for a few seconds while the counter still shows 60 fps. Standard: the "
                          "newest frame is shown at each refresh (mailbox) - keeps the game at full speed when Windows "
                          "is slow to show the window (screen recording, a busy desktop).",
                          "Suave: cada quadro espera a sua própria atualização da tela (FIFO). Experimente se o jogo às "
                          "vezes engasga por alguns segundos enquanto o contador ainda mostra 60 fps. Padrão: o quadro mais "
                          "novo aparece a cada atualização (mailbox) - mantém o jogo na velocidade total quando o Windows "
                          "demora para mostrar a janela (gravação de tela, área de trabalho ocupada).")))
            g_settings.present_fifo = fp == 1;
    }
#endif
#ifndef RT_METAL
    if (!la) {  // (runtime/nvn/vulkan/exec.c fsr2_copy: applies at once)
        const char *fg[] = {TR("Off", "Desativado"), "AMD FSR 3 (2x)", "NVIDIA DLSS (2x)"};
        opt_hint(TR("Extra frames in between. Experimental.", "Quadros extras entre os reais. Experimental."));
        opt_cost(2, 0, 1);
        opt_choice(TR("Frame Generation", "Geração de quadros"), &g_settings.frame_generation, fg, 3, FG_OFF,
                   TR("Experimental. Inserts one frame between rendered frames. Adds latency and GPU work. Requires Vulkan 1.3, SDR and fixed resolution. Paused in this menu.",
                      "Experimental. Insere um quadro entre dois quadros reais. Aumenta a latência e o uso da GPU. Exige Vulkan 1.3, SDR e resolução fixa. Pausa neste menu."));
        if (g_settings.frame_generation == FG_DLSS && !vk_dlssg_available())
            opt_note(TR("DLSS Frame Generation needs a compatible RTX GPU, the NVIDIA model library, and a restart after selecting it.",
                        "A geração de quadros DLSS exige uma GPU RTX compatível, a biblioteca de modelo da NVIDIA e reinício após a seleção."), true);
    }
#endif
    opt_section(TR("Console mode", "Modo do console"));
    {   // the mode the game is told it runs in (runtime/services/am.c): read when the game starts
        extern bool g_za_frame_hook;
        if (!in_game || g_za_frame_hook) {
            int hh = g_settings.opmode;
            const char *modes[] = {TR("Auto (handheld on a Steam Deck)", "Auto (portátil no Steam Deck)"),
                                   TR("Docked (1080p)", "Na base (1080p)"), TR("Handheld (720p)", "Portátil (720p)")};
            opt_hint(TR("Handheld draws less: lighter for the GPU.", "Portátil desenha menos: mais leve para a GPU."));
            opt_cost(2, 0, 0);
            if (opt_choice(TR("Game mode", "Modo do jogo"), &hh, modes, 3, 0,
                           TR("The mode the game believes it runs in, from the next start. Handheld: the game draws 720p and lighter "
                              "effects, like on the Switch's own screen - far less for the GPU (a Steam Deck: ~25 fps instead of ~12). "
                              "Docked: 1080p. Auto picks handheld on a Steam Deck.",
                              "O modo em que o jogo acha que está, a partir do próximo início. Portátil: o jogo desenha em 720p "
                              "com efeitos mais leves, como na tela do Switch - bem menos trabalho para a GPU (no Steam Deck: "
                              "~25 fps em vez de ~12). Na base: 1080p. Auto escolhe portátil no Steam Deck.")))
                g_settings.opmode = hh;
        }
    }
#ifndef RT_METAL
    opt_section(TR("HDR", "HDR"));
    {   // HDR output (runtime/nvn/vulkan/device.c create_swapchain, exec.c vk_hdr_encode): applies at once
        bool avail = vk_hdr_state() > 0;
        opt_hint(TR("Brighter highlights on an HDR display.", "Pontos de luz mais fortes numa tela HDR."));
        opt_cost(1, 0, 0);
        opt_toggle(TR("HDR", "HDR"), &g_settings.hdr, false,
                   avail ? TR("For HDR displays: the game's bright highlights - sky, sun, lights, neon - get brighter than "
                              "white, up to the peak brightness below. The HUD and menus stay at the UI brightness.",
                              "Para telas HDR: os pontos mais claros do jogo - céu, sol, luzes, neon - ficam mais claros que o "
                              "branco, até o brilho máximo abaixo. O HUD e os menus ficam no brilho da interface.")
                         : TR("Needs an HDR display with HDR turned on in Windows (Settings > System > Display > Use HDR).",
                              "Precisa de uma tela HDR com o HDR ligado no Windows (Configurações > Sistema > Tela > Usar HDR)."));
        if (g_settings.hdr) {
            static const int peaks[] = {400, 600, 800, 1000, 1500}, papers[] = {100, 150, 200, 250, 300};
            static const char *const peak_names[] = {"400 nits", "600 nits", "800 nits", "1000 nits", "1500 nits"};
            static const char *const paper_names[] = {"100 nits", "150 nits", "200 nits", "250 nits", "300 nits"};
            int pk = 0, pw = 0;
            for (int i = 0; i < 5; i++) {
                if (abs(peaks[i] - g_settings.hdr_peak) < abs(peaks[pk] - g_settings.hdr_peak)) pk = i;
                if (abs(papers[i] - g_settings.hdr_paper) < abs(papers[pw] - g_settings.hdr_paper)) pw = i;
            }
            opt_cost(0, 0, 0);
            if (opt_choice(TR("HDR peak brightness", "Brilho máximo do HDR"), &pk, peak_names, 5, 1,
                           TR("The brightest highlights. Set it to your display's peak (its HDR rating: DisplayHDR 600 = 600 "
                              "nits) or a little below.",
                              "Os pontos mais claros. Use o pico da sua tela (a classificação HDR: DisplayHDR 600 = 600 nits) "
                              "ou um pouco menos.")))
                g_settings.hdr_peak = peaks[pk];
            opt_cost(0, 0, 0);
            if (opt_choice(TR("HDR UI brightness", "Brilho da interface no HDR"), &pw, paper_names, 5, 2,
                           TR("White in the HUD and menus, and the rest of the picture below its highlights (\"paper white\").",
                              "O branco do HUD e dos menus, e o resto da imagem abaixo dos pontos mais claros (\"branco de papel\").")))
                g_settings.hdr_paper = papers[pw];
        }
    }
#endif
}

// The quality presets (settings.c k_gpresets) as five cards: none is lit when the settings match none
static void preset_tiles(bool in_game) {
    static int s_boot_shadow = 0, s_boot_opmode = -1;
    static bool s_restart_note = false;
    if (in_game && s_boot_shadow == 0) {
        s_boot_shadow = g_settings.shadow_res;
        s_boot_opmode = g_settings.opmode;
    }
    const char *names[GPRESET_N];
    for (int i = 0; i < GPRESET_N; i++)
        names[i] = ui_tr(graphics_preset_name(i, false), graphics_preset_name(i, true));
    const char *lines[GPRESET_N] = {TR("Modest PCs and integrated graphics. 30 fps.", "PCs modestos e vídeo integrado. 30 fps."),
                                    TR("Better picture, still light. 30 fps.", "Imagem melhor e ainda leve. 30 fps."),
                                    TR("For a dedicated graphics card. 60 fps.", "Para placa de vídeo dedicada. 60 fps."),
                                    TR("Everything up. A strong card. 60 fps.", "Tudo no alto. Placa forte. 60 fps."),
                                    TR("Steam Deck and similar handhelds.", "Steam Deck e portáteis parecidos.")};
    const char *tips[GPRESET_N] = {TR("50% resolution, dynamic resolution, handheld mode, extras off.", "Resolução 50%, resolução dinâmica, modo portátil, extras desligados."),
                                    TR("1x, shadows 2x, ambient occlusion and indirect light low, water depth and caustics.", "1x, sombras 2x, oclusão ambiente e luz indireta baixas, profundidade e cáusticas na água."),
                                    TR("1x, SMAA, water reflections, world detail 2x and trees 3x.", "1x, SMAA, reflexos na água, detalhe do mundo 2x e árvores 3x."),
                                    TR("1.5x, shadows 4x, ambient occlusion and indirect light high, world detail 3x and trees 4x.", "1,5x, sombras 4x, oclusão ambiente e luz indireta altas, detalhe do mundo 3x e árvores 4x."),
                                    TR("Dynamic resolution matched to the screen, handheld mode, light extras, up to 60 fps.", "Resolução ajustada à tela e dinâmica, modo portátil, extras leves, até 60 fps.")};
    // (shown with Steam Deck second, beside the other modest one; the presets' own order is settings.c's)
    static const int order[GPRESET_N] = {GPRESET_LOW, GPRESET_STEAMDECK, GPRESET_MEDIUM, GPRESET_HIGH, GPRESET_ULTRA};
    const char *snames[GPRESET_N], *slines[GPRESET_N], *stips[GPRESET_N];
    const int cur = graphics_preset_current();
    int pick = -1;
    for (int i = 0; i < GPRESET_N; i++) {
        snames[i] = names[order[i]], slines[i] = lines[order[i]], stips[i] = tips[order[i]];
        if (order[i] == cur) pick = i;
    }
    const char *title = TR("Graphics preset", "Predefinição de gráficos"), *none = TR("Custom", "Personalizado");
    const char *desc = TR("Sets resolution, operation mode, frame rate, shadows, lighting, water and world detail at once. "
                          "Custom appears when any of them differs from the presets.\n"
                          "Performance: weak PCs / integrated GPUs (50%, 30 fps, DRS).\n"
                          "Steam Deck: 60 fps with dynamic resolution for handhelds and similar PCs.\n"
                          "Balanced: 1x, 30 fps with low-cost extras (shadows 2x, GTAO Low, SSGI Low, water depth/caustics, sharper distance).\n"
                          "Quality: 1x, 60 fps (SMAA, water reflections, world detail 2x / trees 3x).\n"
                          "Ultra: 1.5x, 60 fps (shadows 4x, GTAO/SSGI High, world detail 3x / trees 4x).",
                          "Ajusta resolução, modo de operação, taxa de quadros, sombras, iluminação, água e detalhe do mundo de uma vez. "
                          "Personalizado aparece quando algum ajuste difere das predefinições.\n"
                          "Desempenho: PCs fracos / GPUs integradas (50%, 30 fps, DRS).\n"
                          "Steam Deck: 60 fps com resolução dinâmica para portáteis e PCs similares.\n"
                          "Equilibrado: 1x, 30 fps com extras leves (sombras 2x, GTAO baixo, SSGI baixo, profundidade/cáusticas na água, distância nítida).\n"
                          "Qualidade: 1x, 60 fps (SMAA, reflexos na água, detalhe do mundo 2x / árvores 3x).\n"
                          "Ultra: 1,5x, 60 fps (sombras 4x, GTAO/SSGI altos, detalhe do mundo 3x / árvores 4x).");
    opt_section(title);
    bool changed;
    if (in_game) {  // (a list: five cards took too much of the screen over the game)
        opt_hint(TR("Picking one replaces the settings below.", "Escolher uma substitui os ajustes abaixo."));
        changed = opt_dropdown(title, &pick, snames, slines, GPRESET_N, none, desc);
    } else {
        changed = opt_tiles(title, &pick, snames, slines, stips, GPRESET_N, none, desc);
    }
    if (changed) {
        graphics_preset_apply(order[pick]);
        if (in_game) {
            bool world_raised = false;
            for (int i = 0; i < 5; i++)
                if (g_settings.world_parts[i] > rt_sv_world_detail_boot()) world_raised = true;
            s_restart_note = g_settings.shadow_res != s_boot_shadow || g_settings.opmode != s_boot_opmode || world_raised;
        }
    }
    if (cur < 0 && !in_game)
        opt_note(TR("Custom: your settings don't match any preset. Picking one replaces them.", "Personalizado: seus ajustes não batem com nenhuma predefinição. Escolher uma substitui tudo."), false);
    if (in_game && s_restart_note)
        opt_note(TR("Restart the game to fully apply shadow resolution, operation mode, or higher world detail.",
                    "Reinicie o jogo para aplicar totalmente a resolução das sombras, o modo de operação ou o detalhe do mundo mais alto."), true);
}

// The Graphics page's rows: what the picture costs, by what it changes
static void graphics_rows(bool in_game) {
    bool la = g_game_is_la && menu_la_tabs;
    (void)la;
    (void)in_game;
    opt_section(TR("Image", "Imagem"));
    // display order -> RES_* (the ini / enum order predates the menu order)
    // (up to 4x: 7680 x 4320, 8K - more only ran out of GPU memory, and sat next to 75% in the list)
    // (Match display in the middle: left from it 75% / 50% / 25%, right Dynamic then 1x-4x; user 2026-10-11)
    const char *res[] = {"25%", "35%", "40%", "50%", "75%", TR("Match display", "Igual à tela"), TR("Dynamic", "Dinâmica"), "1x",
                         TR("1.5x (experimental)", "1.5x (experimental)"), "2x", "3x", "4x"};
    static const int res_mode[] = {RES_Q25, RES_Q35, RES_Q40, RES_Q50, RES_Q75, RES_MATCH, RES_DYNAMIC, 1, RES_X15, 2, 3, 4};
    enum { RES_MATCH_AT = 5 };
    enum { NRES = sizeof res_mode / sizeof res_mode[0] };
    {
        int ri = RES_MATCH_AT, rdef = RES_MATCH_AT;  // (rdef: the GPU's default - Dynamic on an integrated GPU)
        for (int i = 0; i < NRES; i++) {
            if (res_mode[i] == g_settings.res_mode) ri = i;
            if (res_mode[i] == g_default_res_mode) rdef = i;
        }
        float sx, sy;
        renderer_get_scale(&sx, &sy);
        char d[1024];
        int n = snprintf(d, sizeof d, TR("How sharp the 3D image is. Match display: your screen's own resolution. Dynamic: "
                                         "as sharp as your GPU keeps at full speed. 1x-4x: the Switch's 1080p times that%s. "
                                         "75%% / 50%% / 40%% / 35%% / 25%%: a share of the display, for slower machines. Only 1x-4x are "
                                         "exact: at the other sizes (1.5x, Match display, Dynamic, the shares) some objects "
                                         "can vanish for a moment - being fixed.\n\nRendering at %.0f x %.0f.",
                                         "O quão nítida é a imagem 3D. Igual à tela: a resolução da sua própria tela. "
                                         "Dinâmica: o mais nítido que a sua GPU aguenta a toda velocidade. 1x-4x: o 1080p do "
                                         "Switch vezes isso%s. 75%% / 50%% / 40%% / 35%% / 25%%: uma parte da tela, para máquinas mais "
                                         "fracas. Só 1x-4x são exatas: nos outros tamanhos (1.5x, Igual à tela, Dinâmica, "
                                         "as partes) alguns objetos podem sumir por um instante - sendo corrigido.\n\n"
                                         "Renderizando em %.0f x %.0f."),
                         g_gpu_integrated ? TR(" (1x: 720p on this GPU)", " (1x: 720p nesta GPU)") : "", 1920.0 * sx, 1080.0 * sy);
        if (g_settings.res_mode == RES_DYNAMIC && n >= 0 && n < (int)sizeof d)
            n += snprintf(d + n, sizeof d - n, TR(" Dynamic: %.0f%% of the display right now.", " Dinâmica: %.0f%% da tela agora."),
                          output_scale_dynamic_factor() * 100);
        if (g_gpu_integrated && g_settings.res_mode >= 2 && g_settings.res_mode <= 8 && n >= 0 && n < (int)sizeof d)
            snprintf(d + n, sizeof d - n, TR("\n\nWarning: 2x-4x can hang or crash the graphics driver on integrated GPUs. "
                                             "Use 50%%, 25%% or Dynamic instead.",
                                             "\n\nAviso: 2x-4x pode travar ou derrubar o driver de vídeo em GPUs integradas. "
                                             "Prefira 50%%, 25%% ou Dinâmica."));
        opt_hint(TR("3D sharpness. The heaviest on the GPU.", "Nitidez do 3D. O que mais pesa na GPU."));
        opt_cost(3, 0, 0);
        if (opt_choice(TR("Internal resolution", "Resolução interna"), &ri, res, NRES, rdef, d, false))
            g_settings.res_mode = res_mode[ri], g_settings.res_auto = false;
    }
    {   // each OS's own upscaler next to bilinear (UPSCALE_SHARP: MetalFX on macOS, AMD FSR 1 / Intel XeSS on Windows)
#ifdef RT_METAL
        const char *ups[] = {TR("Bilinear", "Bilinear"), "MetalFX"};
        const char *ud = TR("How the image is scaled up to the window when it renders at a lower resolution. MetalFX: Apple's "
                            "upscaler, sharper. Bilinear: plain and soft.",
                            "Como a imagem é ampliada para a janela quando renderiza numa resolução menor. MetalFX: o "
                            "upscaler da Apple, mais nítido. Bilinear: simples e suave.");
        int ui = g_settings.upscaler == UPSCALE_BILINEAR ? 0 : 1;
        char udm[700];
        if (g_settings.res_mode == RES_MATCH) {
            snprintf(udm, sizeof udm, "%s\n\n%s", ud,
                     TR("Not used at Match display: the game already renders at your display's resolution.",
                        "Não é usado em Igual à tela: o jogo já renderiza na resolução da sua tela."));
            ud = udm;
            opt_disable_next();
        }
        opt_hint(TR("How a smaller picture is enlarged.", "Como a imagem menor é ampliada."));
        opt_cost(1, 0, 0);
        if (opt_choice(TR("Upscaler", "Upscaler"), &ui, ups, 2, g_default_upscaler == UPSCALE_BILINEAR ? 0 : 1, ud))
            g_settings.upscaler = ui ? UPSCALE_SHARP : UPSCALE_BILINEAR, g_settings.upscaler_auto = false;
#else
        const char *ups[] = {TR("Bilinear", "Bilinear"), "AMD FSR 1", "Intel XeSS"};
        const char *ud = TR("How the image is scaled up to the window when it renders at a lower resolution. Intel XeSS: "
                            "AI-accelerated upscaling (XMX on Intel Arc, DP4a on other GPUs). AMD FSR 1: edge-aware "
                            "upscaling and sharpening. Bilinear: plain and soft.",
                            "Como a imagem é ampliada para a janela quando renderiza numa resolução menor. Intel XeSS: "
                            "ampliação acelerada por IA (XMX nas placas Intel Arc, DP4a nas demais). AMD FSR 1: "
                            "ampliação que respeita as bordas, com nitidez. Bilinear: simples e suave.");
        int ui = g_settings.upscaler == UPSCALE_BILINEAR ? 0 : g_settings.upscaler == UPSCALE_XESS ? 2 : 1;
        char udm[700];
        if (g_settings.res_mode == RES_MATCH) {  // (renders at the window's size: nothing to scale up)
            snprintf(udm, sizeof udm, "%s\n\n%s", ud,
                     TR("Not used at Match display: the game already renders at your display's resolution.",
                        "Não é usado em Igual à tela: o jogo já renderiza na resolução da sua tela."));
            ud = udm;
            opt_disable_next();
        }
        opt_hint(TR("How a smaller picture is enlarged.", "Como a imagem menor é ampliada."));
        opt_cost(1, 0, 0);
        if (opt_choice(TR("Upscaler", "Upscaler"), &ui, ups, 3, g_default_upscaler == UPSCALE_BILINEAR ? 0 : 1, ud)) {
            g_settings.upscaler = ui == 0 ? UPSCALE_BILINEAR : ui == 2 ? UPSCALE_XESS : UPSCALE_FSR1;
            g_settings.upscaler_auto = false;
        }
        if (g_settings.upscaler == UPSCALE_XESS) {
            const char *xq[] = {TR("Ultra Performance", "Ultra Desempenho"), TR("Performance", "Desempenho"),
                                TR("Balanced", "Equilibrado"), TR("Quality", "Qualidade"),
                                TR("Ultra Quality", "Ultra Qualidade"), TR("Native AA", "AA Nativo")};
            int qi = g_settings.xess_quality >= 0 && g_settings.xess_quality <= 5 ? g_settings.xess_quality : 3;
            opt_cost(1, 0, 0);
            if (opt_choice(TR("XeSS quality", "Qualidade do XeSS"), &qi, xq, 6, 3,
                           TR("Intel XeSS 3.0.2 quality preset (XMX hardware accelerated on Intel Arc GPUs).",
                              "Perfil de qualidade do Intel XeSS 3.0.2 (acelerado via hardware XMX nas placas Intel Arc).")))
                g_settings.xess_quality = qi;
        }
#endif
    }
#ifndef RT_METAL
    {   // (runtime/nvn/vulkan/exec.c post_process)
        const char *sh[] = {TR("Auto", "Auto"), TR("Off", "Desligada"), TR("Low", "Baixa"), TR("Medium", "Média"), TR("High", "Alta")};
        opt_hint(TR("Makes the picture crisper.", "Deixa a imagem mais definida."));
        opt_cost(1, 0, 0);
        opt_choice(TR("Sharpening", "Nitidez"), &g_settings.sharpen, sh, SHARPEN_N, SHARPEN_AUTO,
                   TR("Sharpens the image in the window (AMD FSR 1's contrast-adaptive sharpening), at any internal "
                      "resolution. Auto: only after the upscaler's own upscale, as before. Off: never. Low / Medium / High: "
                      "always, stronger each step.",
                      "Deixa a imagem na janela mais nítida (a nitidez adaptativa do AMD FSR 1), em qualquer resolução "
                      "interna. Auto: só depois da ampliação do upscaler, como antes. Desligada: nunca. Baixa / Média / "
                      "Alta: sempre, mais forte a cada passo."));
    }
#endif
    {   // The game's dynamic resolution (runtime/nvn/vulkan/exec.c vk_counter_mode)
        extern bool g_za_frame_hook;
        if (!in_game || g_za_frame_hook) {
            int dr = g_settings.game_drs ? 1 : 0;
            const char *drs[] = {TR("Off (full)", "Desligada (cheia)"), TR("Game's", "Do jogo")};
            opt_hint(TR("The game lowers resolution when busy.", "O jogo baixa a resolução quando aperta."));
            opt_cost(-1, 0, 0);
            if (opt_choice(TR("Dynamic resolution", "Resolução dinâmica"), &dr, drs, 2, 0,
                           TR("Off: the game always renders at its full resolution - sharp. Game's: as on the Switch, it "
                              "lowers the resolution (to about 55%) whenever it thinks the GPU is busy.",
                              "Desligada: o jogo sempre renderiza na resolução cheia - nítido. Do jogo: como no Switch, ele "
                              "baixa a resolução (para uns 55%) quando acha que a GPU está ocupada.")))
                g_settings.game_drs = dr == 1;
        }
    }
    const char *aa[] = {TR("Off", "Desligado"), "SMAA"};
    opt_hint(TR("Smooths stair-step edges.", "Alisa as bordas em escadinha."));
    opt_cost(1, 0, 0);
    opt_choice(TR("Anti-aliasing", "Anti-aliasing"), &g_settings.antialias, aa, 2, AA_OFF,
               TR("Smooths jagged edges of the game image before it is scaled to the window. SMAA: finds the edges and "
                  "blends only along them, so textures stay sharp. Most useful at a lower internal resolution.",
                  "Suaviza as bordas serrilhadas da imagem antes de ela ser ampliada para a janela. SMAA: acha as bordas "
                  "e mistura só ao longo delas, então as texturas continuam nítidas. Ajuda mais numa resolução interna menor."));
#ifndef RT_METAL
    if (!la) {
        int t = g_settings.taa >= TAA_GAME && g_settings.taa <= TAA_DLAA ? g_settings.taa : TAA_GAME;
        const char *taa[] = {TR("Game's", "Do jogo"), "AMD FSR 2", "NVIDIA DLAA"};
        opt_hint(TR("Stops thin lines from flickering.", "Faz linhas finas pararem de tremer."));
        opt_cost(2, 0, 0);
        if (opt_choice(TR("Temporal anti-aliasing", "Anti-aliasing temporal"), &t, taa, 3, 0,
                       TR("AMD FSR 2 or NVIDIA DLAA in place of the game's own edge smoothing: they combine several frames, "
                          "so fences, railings, leaves and thin lines stay smooth and stop flickering as you move. Uses a "
                          "little GPU time. With either on, Anti-aliasing (SMAA) above isn't needed. DLAA: NVIDIA RTX GPUs, "
                          "with nvngx_dlss.dll next to PokeV-Recomp.exe; it applies from the next start.",
                          "AMD FSR 2 ou NVIDIA DLAA no lugar da suavização de bordas do próprio jogo: eles combinam vários "
                          "quadros, então grades, corrimões, folhas e linhas finas ficam lisos e param de tremular quando "
                          "você anda. Usa um pouco da GPU. Com um deles ligado, o Anti-aliasing (SMAA) acima não é "
                          "necessário. DLAA: GPUs NVIDIA RTX, com o nvngx_dlss.dll ao lado do PokeV-Recomp.exe; vale a "
                          "partir do próximo início.")))
            g_settings.taa = t;
        if (g_settings.taa == TAA_DLAA && !vk_dlaa_available())
            opt_note(vk_dlaa_wanted() ? TR("DLAA isn't available: an NVIDIA RTX GPU and nvngx_dlss.dll are needed.",
                                           "O DLAA não está disponível: são necessários uma GPU NVIDIA RTX e o nvngx_dlss.dll.")
                                      : TR("DLAA starts with the next start of the game.",
                                           "O DLAA começa no próximo início do jogo."), true);
    }
#endif
    {   // (runtime/nvn/vulkan/textures.c vk_sampler_settings: every sampler made again, at once)
        int tf = g_settings.aniso16 ? 1 : 0;
        const char *tfs[] = {TR("Game's", "Do jogo"), TR("High", "Alta")};
        opt_hint(TR("Sharper ground and walls at a distance.", "Chão e paredes nítidos ao longe."));
        opt_cost(1, 0, 0);
        if (opt_choice(TR("Texture filtering", "Filtragem de texturas"), &tf, tfs, 2, 0,
                       TR("High: 16x anisotropic and trilinear filtering - the ground and walls stay sharp at a distance and "
                          "at grazing angles, with no visible bands where their detail steps down. Game's: as on the Switch.",
                          "Alta: filtragem anisotrópica 16x e trilinear - o chão e as paredes ficam nítidos de longe e em "
                          "ângulos rasos, sem faixas visíveis onde o detalhe diminui. Do jogo: como no Switch.")))
            g_settings.aniso16 = tf == 1;
    }
    {   // HD texture pack (textures/hd: runtime/nvn/vulkan/textures.c hd_switch, tools/za/hd_pack.py): switches at once
        int tx = g_settings.tex_hd ? 1 : 0;
        const char *tex[] = {TR("Original", "Originais"), TR("HD", "HD")};
        opt_hint(TR("The HD pack, if you made it.", "O pacote HD, se você o criou."));
        opt_cost(0, 0, 3);
        if (opt_choice(TR("Textures", "Texturas"), &tx, tex, 2, 1,
                       TR("Original: the game's own. HD: the HD texture pack (textures/hd), where it has a texture - "
                          "sharper, more GPU memory. Create it on the start screen: Files > HD Textures.",
                          "Originais: as do próprio jogo. HD: o pacote de texturas HD (textures/hd), onde ele tiver a "
                          "textura - mais nítido, usa mais memória da GPU. Crie na tela inicial: Arquivos > Texturas HD.")))
            g_settings.tex_hd = tx == 1;
    }
    opt_section(TR("Light and shadow", "Luz e sombra"));
    {   // shadow map size (vulkan/textures.c tex_shadow_scale: taken at start) and filter width (vulkan/exec.c texture_info)
        const char *sz[] = {TR("Game's", "Do jogo"), "2x", "3x", "4x"};
        int si = g_settings.shadow_res - 1;
        opt_hint(TR("Higher: smooth shadow edges. Next start.", "Maior: bordas lisas. No próximo início."));
        opt_cost(2, 0, 2);
        if (opt_choice(TR("Shadow resolution", "Resolução das sombras"), &si, sz, 4, 0,
                       TR("The size of the map the sun's shadows are drawn from (the game's: 1024 x 1024). Higher: smoother "
                          "shadow edges, without the stair steps, at a little GPU time and more GPU memory (4x: about 240 MB, "
                          "2x: 60 MB). From the next start.",
                          "O tamanho do mapa de onde saem as sombras do sol (o do jogo: 1024 x 1024). Maior: bordas das "
                          "sombras mais lisas, sem os degraus, por um pouco de tempo da GPU e mais memória da GPU (4x: uns "
                          "240 MB, 2x: 60 MB). A partir do próximo início.")))
            g_settings.shadow_res = si + 1;
        int sh = g_settings.shadow_sharp - 1;
        const char *shd = TR("How soft the edges of the sun's shadows are: the game's own blur, or 2-4 times narrower - "
                             "sharper shadows. At most the shadow resolution (its blur is measured in the map's texels). "
                             "Changes at once.",
                             "O quanto as bordas das sombras do sol são suaves: o desfoque do próprio jogo, ou 2-4 vezes "
                             "mais estreito - sombras mais nítidas. No máximo a resolução das sombras (o desfoque é medido "
                             "nos texels do mapa). Muda na hora.");
        if (g_settings.shadow_res == 1) opt_disable_next();  // (nothing to narrow at the game's size)
        opt_hint(TR("Soft or crisp shadow edges.", "Bordas de sombra suaves ou definidas."));
        opt_cost(0, 0, 0);
        if (opt_choice(TR("Shadow sharpness", "Nitidez das sombras"), &sh, sz, 4, 0, shd))
            g_settings.shadow_sharp = sh + 1;
    }
    {   // GTAO (vulkan/exec.c gtao_*): The game has no ambient occlusion of its own
        const char *ao[] = {TR("Off", "Desligado"), TR("Low", "Baixa"), TR("Medium", "Média"), TR("High", "Alta")};
        opt_hint(TR("Soft shadows in corners and under things.", "Sombra suave nos cantos e sob os objetos."));
        opt_cost(2, 0, 0);
        opt_choice(TR("Ambient occlusion", "Oclusão ambiente"), &g_settings.gtao, ao, 4, 0,
                   TR("Soft shadows where things meet: the base of walls and lamp posts, under bushes and characters, in "
                      "corners (GTAO). Higher: smoother, at more GPU time (about 1-2 ms at 1.5x). Changes at once.",
                      "Sombras suaves onde as coisas se encontram: a base de paredes e postes, sob arbustos e personagens, "
                      "nos cantos (GTAO). Maior: mais suave, por mais tempo da GPU (cerca de 1-2 ms em 1.5x). Muda na hora."));
        static const int pct[] = {25, 50, 75, 100};
        const char *ps[] = {"25%", "50%", "75%", "100%"};
        int pi = 3;
        for (int i = 0; i < 4; i++) if (pct[i] == g_settings.gtao_strength) pi = i;
        if (g_settings.gtao == 0) opt_disable_next();
        opt_cost(0, 0, 0);
        if (opt_choice(TR("Ambient occlusion strength", "Intensidade da oclusão ambiente"), &pi, ps, 4, 3,
                       TR("How dark those soft shadows get: 100% the default, lower for a subtler look. The same GPU time "
                          "at any strength. Changes at once.",
                          "O quão escuras essas sombras suaves ficam: 100% o padrão, menos para um visual mais sutil. O "
                          "mesmo tempo da GPU em qualquer intensidade. Muda na hora.")))
            g_settings.gtao_strength = pct[pi];
    }
    {   // indirect light (vulkan/exec.c ssgi_apply): one bounce of the game's light from what is on screen
        const char *gi[] = {TR("Off", "Desligada"), TR("Low", "Baixa"), TR("Medium", "Média"), TR("High", "Alta")};
        opt_hint(TR("Sunlit surfaces light up the shade.", "O que está ao sol ilumina a sombra."));
        opt_cost(1, 0, 0);
        opt_choice(TR("Indirect light", "Luz indireta"), &g_settings.ssgi, gi, 4, 0,
                   TR("Light bouncing off what is on screen (screen-space global illumination): sunlit ground and walls "
                      "light up shaded corners, characters and walls nearby in their own colour. Strongest in shade and "
                      "near colourful walls. Higher: smoother, at more GPU time (about 0.5 ms). Changes at once.",
                      "Luz refletida pelo que está na tela (iluminação global em espaço de tela): chão e paredes ao sol "
                      "iluminam cantos na sombra, personagens e paredes próximas com a sua cor. Mais forte na sombra e "
                      "perto de paredes coloridas. Maior: mais suave, por mais tempo da GPU (cerca de 0,5 ms). Muda na hora."));
        static const int gp[] = {50, 100, 150, 200, 300};
        const char *gps[] = {"50%", "100%", "150%", "200%", "300%"};
        int gpi = 1;
        for (int i = 0; i < 5; i++) if (gp[i] == g_settings.ssgi_strength) gpi = i;
        if (g_settings.ssgi == 0) opt_disable_next();
        opt_cost(0, 0, 0);
        if (opt_choice(TR("Indirect light strength", "Intensidade da luz indireta"), &gpi, gps, 5, 1,
                       TR("How much light bounces: 100% one physical bounce, more for a brighter, more colourful look. "
                          "The same GPU time at any strength. Changes at once.",
                          "Quanta luz é refletida: 100% um reflexo físico, mais para um visual mais claro e colorido. O "
                          "mesmo tempo da GPU em qualquer intensidade. Muda na hora.")))
            g_settings.ssgi_strength = gp[gpi];
    }
    {   // the game's bloom strength (vulkan/exec.c bloom_patch / far_blur_copy: its glow, times the percent; -1 off)
        static const int mv[] = {100, 75, 50, 25, -1};
        const char *ms[] = {TR("Game's", "Do jogo"), "75%", "50%", "25%", TR("Off", "Desligado")};
        int cur = g_settings.bloom == 0 ? 100 : g_settings.bloom, mi = 0;
        for (int i = 0; i < 5; i++) if (mv[i] == cur) mi = i;
        opt_hint(TR("The glow around bright things.", "O brilho em volta das coisas claras."));
        opt_cost(0, 0, 0);
        if (opt_choice(TR("Bloom", "Brilho (bloom)"), &mi, ms, 5, 0,
                       TR("How strongly bright things glow over what is around them. The game's glow is strong on "
                          "white floors and walls in the sun, washing out the picture around them. Lower: a clearer "
                          "picture; Off: no glow at all. No cost. Changes at once.",
                          "Com que força as coisas claras brilham sobre o que está ao redor. O brilho do jogo é forte em "
                          "pisos e paredes brancos ao sol, deixando a imagem ao redor lavada. Mais baixo: uma imagem mais "
                          "nítida; Desligado: sem brilho nenhum. Sem custo. Muda na hora.")))
            g_settings.bloom = mv[mi];
    }
    {   // how far the field's distance blur reaches (vulkan/exec.c far_blur_copy: its ramp, 0 to 5 km, times n; -1 off).
        // Battle and cutscene depth of field (a short ramp) are left as they are.
        static const int bv[] = {1, 2, 4, 8, -1};
        const char *bs[] = {TR("Game's (full at 5 km)", "Do jogo (total a 5 km)"), TR("Full at 10 km", "Total a 10 km"),
                            TR("Full at 20 km", "Total a 20 km"), TR("Full at 40 km", "Total a 40 km"), TR("Off", "Desligado")};
        int bi = 0;
        for (int i = 0; i < 5; i++) if (bv[i] == (g_settings.far_blur < 0 ? -1 : g_settings.far_blur < 1 ? 1 : g_settings.far_blur)) bi = i;
        opt_hint(TR("How blurry faraway hills look.", "O quanto o horizonte fica borrado."));
        opt_cost(0, 0, 0);
        if (opt_choice(TR("Distance blur", "Desfoque à distância"), &bi, bs, 5, 0,
                       TR("How much the game blurs the far field. It blurs everything outdoors more the farther it is, "
                          "fully at 5 km, so hills a few km away look soft and smeared. Farther: sharper far hills, trees "
                          "and buildings; Off: as sharp as they are drawn (the fog stays). Battle and cutscene depth of "
                          "field stay as they are. No cost. Changes at once.",
                          "Quanto o jogo desfoca o campo distante. Ele desfoca tudo ao ar livre mais quanto mais longe, "
                          "totalmente a 5 km, então colinas a alguns km parecem suaves e borradas. Mais longe: colinas, "
                          "árvores e prédios distantes mais nítidos; Desligado: tão nítidos quanto são desenhados (a "
                          "névoa continua). O desfoque das batalhas e cenas continua igual. Sem custo. Muda na hora.")))
            g_settings.far_blur = bv[bi];
    }
    opt_section(TR("Water", "Água"));
    opt_hint(TR("Lakes and sea mirror what is around.", "Lagos e mar refletem o que há em volta."));
    opt_cost(2, 0, 0);
    opt_toggle(TR("Water reflections", "Reflexos na água"), &g_settings.water_ssr, false,  // (vulkan/exec.c water_apply)
               TR("Fountains, ponds and the sea mirror the buildings, characters and sky around them, with gentle "
                  "moving ripples; where the picture has nothing to mirror, the game's own sky reflection. Most visible "
                  "at low angles. Changes at once.",
                  "Fontes, lagos e o mar refletem os prédios, personagens e o céu ao redor, com ondulações suaves; onde "
                  "a imagem não tem o que refletir, o reflexo do céu do próprio jogo. Mais visível em ângulos baixos. "
                  "Muda na hora."));
    if (g_settings.water_ssr) {  // (vulkan/exec.c water_mode)
        const char *wms[3] = {TR("Screen search", "Busca na tela"), TR("Mirrored picture", "Imagem espelhada"),
                              TR("Mirrored scene", "Cena espelhada")};
        opt_hint(TR("Mirrored scene is the heaviest.", "Cena espelhada é a mais pesada."));
        opt_cost(2, 2, 0);
        opt_choice(TR("Reflection method", "Método de reflexo"), &g_settings.water_mode, wms, 3, 0,
                   TR("Screen search: follows each ray through the picture. Mirrored picture: flips the picture in the "
                      "water, sharper and steadier, showing only what is on screen. Mirrored scene: draws the scene "
                      "again from below the water, so it also shows the undersides of bridges and the backs of things; "
                      "costs the most, and lamps light it less. Changes at once.",
                      "Busca na tela: segue cada raio pela imagem. Imagem espelhada: inverte a imagem na água, mais "
                      "nítida e estável, mostrando só o que está na tela. Cena espelhada: desenha a cena de novo por "
                      "baixo da água, mostrando também a parte de baixo das pontes e o lado de trás das coisas; é a "
                      "mais pesada, e os postes a iluminam menos. Muda na hora."));
    }
    // (the same pass as the reflections: vulkan/exec.c water_apply_pending, shaders.c water_ssr.frag)
    opt_hint(TR("Deep water looks darker.", "Água funda fica mais escura."));
    opt_cost(1, 0, 0);
    opt_toggle(TR("Water depth", "Profundidade da água"), &g_settings.water_depth, false,
               TR("Deeper water looks darker and bluer, from how deep it really is at each point: clear at the edges, "
                  "murkier in the middle of a pool or river. Changes at once.",
                  "Água mais funda fica mais escura e azulada, conforme a profundidade real em cada ponto: clara nas "
                  "bordas, mais turva no meio de uma fonte ou rio. Muda na hora."));
    opt_hint(TR("Moving light on the bottom.", "Luz ondulando no fundo."));
    opt_cost(1, 0, 0);
    opt_toggle(TR("Water caustics", "Cáusticas na água"), &g_settings.water_caustics, false,
               TR("Moving patterns of light on the floor under the water, as sunlight is bent by the ripples. Brightest "
                  "in shallow, well-lit water. Changes at once.",
                  "Padrões de luz em movimento no fundo, sob a água, como a luz do sol desviada pelas ondulações. Mais "
                  "fortes em água rasa e bem iluminada. Muda na hora."));
    opt_hint(TR("A brighter, more turquoise water.", "Água mais turquesa e viva."));
    opt_cost(0, 0, 0);
    opt_toggle(TR("Vivid water", "Água vívida"), &g_settings.water_vivid, false,
               TR("A stylized look: water a little more turquoise and slightly glowing, so it stays bright and easy to "
                  "read in dark places. Off: the game's own colours. Changes at once.",
                  "Um visual estilizado: a água um pouco mais turquesa e levemente brilhante, para continuar clara e "
                  "fácil de ver em lugares escuros. Desligado: as cores do próprio jogo. Muda na hora."));
    opt_section(TR("World", "Mundo"));
    {   // town people with a model at once (hle/npc_shown.c: the character manager's limit, the game's 12)
        static const int nv[] = {4, 6, 0, 24, 48, 64};
        const char *ns[] = {"4", "6", TR("Game's (12)", "Do jogo (12)"), "24", "48", "64"};
        int ni = 2;
        for (int i = 0; i < 6; i++) if (nv[i] == g_settings.npc_shown) ni = i;
        opt_hint(TR("Townspeople visible at once.", "Pessoas da cidade visíveis de uma vez."));
        opt_cost(1, 1, 0);
        if (opt_choice(TR("People shown", "Pessoas visíveis"), &ni, ns, 6, 2,
                       TR("How many of a town's people are shown at once. The game shows the 12 nearest and hides the "
                          "rest, so a plaza's people pop in a few at a time as you walk up, and swap in and out in a "
                          "crowd. 4 or 6: lighter for slower PCs. More: the whole plaza from afar, at a little CPU and "
                          "GPU time in big towns. Changes at once.",
                          "Quantas pessoas de uma cidade aparecem de uma vez. O jogo mostra as 12 mais próximas e esconde "
                          "o resto, então as pessoas de uma praça surgem aos poucos conforme você se aproxima, e trocam "
                          "de lugar numa multidão. 4 ou 6: mais leve para PCs mais fracos. Mais: a praça inteira de "
                          "longe, por um pouco de tempo da CPU e da GPU em cidades grandes. Muda na hora.")))
            g_settings.npc_shown = nv[ni];
    }
    {   // how far town people keep their detailed models (hle/npc_detail.c: "chara_model" LOD distances, 8 / 15 / 30 m)
        static const int dv[] = {1, 2, 4, 6};
        const char *ds[] = {TR("Game's (8 m)", "Do jogo (8 m)"), "16 m", "32 m", "48 m"};
        int di = 0;
        for (int i = 0; i < 4; i++) if (dv[i] == g_settings.npc_detail) di = i;
        opt_hint(TR("How far people stay detailed.", "Até onde as pessoas têm detalhe."));
        opt_cost(1, 0, 0);
        if (opt_choice(TR("People detail", "Detalhe das pessoas"), &di, ds, 4, 0,
                       TR("How far away people keep their full-detail model. The game swaps them to simpler models "
                          "past 8 m (and again past 15 and 30 m), so a person changes model twice as you walk up. "
                          "Farther: faces, hair and clothes stay sharp across a plaza, at a little GPU time in crowded "
                          "towns. Changes at once.",
                          "A que distância as pessoas mantêm o modelo com todos os detalhes. O jogo troca para modelos "
                          "mais simples a partir de 8 m (e de novo a 15 e 30 m), então uma pessoa muda de modelo duas "
                          "vezes conforme você se aproxima. Mais longe: rostos, cabelos e roupas nítidos por toda a "
                          "praça, por um pouco de tempo da GPU em cidades cheias. Muda na hora.")))
            g_settings.npc_detail = dv[di];
    }
    {   // how far Pokémon keep their detailed models (hle/npc_detail.c: "pokemon" LOD distances, 10 / 20 / 30 m)
        static const int pv[] = {1, 2, 4, 6};
        const char *ps[] = {TR("Game's (10 m)", "Do jogo (10 m)"), "20 m", "40 m", "60 m"};
        int pi = 0;
        for (int i = 0; i < 4; i++) if (pv[i] == g_settings.pokemon_detail) pi = i;
        opt_hint(TR("How far Pokémon stay detailed.", "Até onde os Pokémon têm detalhe."));
        opt_cost(1, 0, 0);
        if (opt_choice(TR("Pokémon detail", "Detalhe dos Pokémon"), &pi, ps, 4, 0,
                       TR("How far away Pokémon keep their full-detail model. The game swaps them to simpler models "
                          "past 10 m (and again past 20 and 30 m), so a Pokémon changes model as you walk up. Farther: "
                          "they stay sharp across a field, at a little GPU time where many are around. Changes at once.",
                          "A que distância os Pokémon mantêm o modelo com todos os detalhes. O jogo troca para modelos "
                          "mais simples a partir de 10 m (e de novo a 20 e 30 m), então um Pokémon muda de modelo "
                          "conforme você se aproxima. Mais longe: nítidos por todo o campo, por um pouco de tempo da "
                          "GPU onde há muitos. Muda na hora.")))
            g_settings.pokemon_detail = pv[pi];
    }
    {   // how far moving scenery animates at full rate (hle/npc_detail.c anim_pick: the game's level step, 50 m, times n)
        static const int av[] = {1, 2, 4, 8, 16};
        const char *as[] = {TR("Game's (50 m)", "Do jogo (50 m)"), "100 m", "200 m", "400 m", "800 m"};
        int ai = 0;
        for (int i = 0; i < 5; i++) if (av[i] == g_settings.anim_distance) ai = i;
        opt_hint(TR("Windmills and flags move smoothly afar.", "Moinhos e bandeiras fluidos ao longe."));
        opt_cost(0, 1, 0);
        if (opt_choice(TR("Far animation", "Animação distante"), &ai, as, 5, 0,
                       TR("How far away moving scenery (windmills, flags...) animates at full speed. The game updates "
                          "it less often every 50 m farther, so a windmill across a town turns in jumps. Farther: "
                          "smooth at a distance, at some CPU time where many are in view (about 1 ms a frame looking "
                          "over a town at 400 m). Changes at once.",
                          "A que distância os objetos com movimento do cenário (moinhos, bandeiras...) se animam em "
                          "velocidade total. O jogo os atualiza com menos frequência a cada 50 m de distância, então um "
                          "moinho do outro lado da cidade gira aos saltos. Mais longe: suaves à distância, por um pouco "
                          "de tempo da CPU onde há muitos à vista (cerca de 1 ms por quadro olhando uma cidade a "
                          "400 m). Muda na hora.")))
            g_settings.anim_distance = av[ai];
    }
    {   // how far people animate at full rate (hle/npc_detail.c people_anim: the game's CharaAnimationInterval distances and
        // its quota of people at full rate a frame, times n)
        static const int pv[] = {1, 2, 4, 8, 16};
        const char *ps[] = {TR("Game's (24 m, 4 people)", "Do jogo (24 m, 4 pessoas)"), TR("48 m, 8 people", "48 m, 8 pessoas"),
                            TR("96 m, 16 people", "96 m, 16 pessoas"), TR("192 m, 32 people", "192 m, 32 pessoas"),
                            TR("384 m, 64 people", "384 m, 64 pessoas")};
        int pi = 0;
        for (int i = 0; i < 5; i++) if (pv[i] == g_settings.people_anim_distance) pi = i;
        opt_hint(TR("Distant people move without jerks.", "Pessoas distantes sem movimento travado."));
        opt_cost(0, 1, 0);
        if (opt_choice(TR("Far people animation", "Animação distante de pessoas"), &pi, ps, 5, 0,
                       TR("How far away people (and the Pokémon walking with them) animate at full speed, and how many at "
                          "once. The game updates them every 2nd to 6th frame from 24 m on, the farther the slower, and "
                          "only 4 at a time at full speed, so someone waving across a square moves in jerks. Higher: "
                          "smooth at a distance, at some CPU time in crowded places (about 1 ms a frame in a busy square "
                          "at 192 m). Changes at once.",
                          "A que distância as pessoas (e os Pokémon que andam com elas) se animam em velocidade total, e "
                          "quantas ao mesmo tempo. O jogo as atualiza a cada 2 a 6 quadros a partir de 24 m, mais devagar "
                          "quanto mais longe, e só 4 por vez em velocidade total, então alguém acenando do outro lado de "
                          "uma praça se move aos trancos. Mais alto: suaves à distância, por um pouco de tempo da CPU em "
                          "lugares cheios (cerca de 1 ms por quadro numa praça cheia a 192 m). Muda na hora.")))
            g_settings.people_anim_distance = pv[pi];
    }
    {   // how far wild Pokémon appear (hle/sv_spawn_distance.c): the game reads its table once, at boot
        const char *ss[] = {TR("40 m (Game)", "40 m (do jogo)"), "60 m", "80 m"};
        static const int sv[] = {0, 60, 80};
        static int boot = -1;
        if (boot < 0) boot = g_settings.spawn_distance;
        int si = 0;
        for (int i = 0; i < 3; i++) if (sv[i] == g_settings.spawn_distance) si = i;
        opt_hint(TR("Wild Pokémon appear from farther away.", "Pokémon selvagens surgem de mais longe."));
        opt_cost(2, 2, 0);
        if (opt_choice(TR("Pokémon spawn distance", "Distância de surgimento dos Pokémon"), &si, ss, 3, 0,
                       TR("How far away wild Pokémon appear. Farther also means more of them at once (the game's 15, then 30 "
                          "or 48), so the field isn't left emptier. It costs GPU and CPU time where many are around. A change "
                          "applies from the next start.",
                          "A que distância os Pokémon selvagens surgem. Mais longe também significa mais deles ao mesmo tempo "
                          "(15 no jogo, depois 30 ou 48), para o campo não ficar mais vazio. Custa tempo da GPU e da CPU onde "
                          "há muitos. Uma mudança vale a partir do próximo início.")))
            g_settings.spawn_distance = sv[si];
        if (g_settings.spawn_distance != boot)
            opt_note(TR("Restart the game to apply the spawn distance.", "Reinicie o jogo para aplicar a distância de surgimento."), true);
    }
    {   // World detail, as four settings (hle/npc_detail.c rt_sv_world_part; settings.c settings_world_sync): each part's
        // level. The game's memory is sized at start for the highest of them: one raised past that applies from the
        // next start (said under the rows), one lowered at once.
        const char *ps[] = {TR("Game's", "Do jogo"), "2x", "3x", "4x"};
        static const int pv[] = {1, 2, 3, 4};
        const char *note = TR(" A level higher than the highest one at start applies from the next start (the game gets "
                              "the memory for it when it starts); a lower one at once.",
                              " Um nível acima do maior no início vale a partir do próximo início (o jogo recebe a memória "
                              "para ele ao iniciar); um menor, na hora.");
        struct { const char *name, *tip; int part; } rows[5] = {
            {TR("World detail: far objects", "Detalhe do mundo: objetos distantes"),
             TR("How far away rocks, cliffs, plants, the ruins out in the wild and the land's other objects are drawn "
                "from their real pieces instead of their simplified stand-ins (the towns' and cities' buildings: the next "
                "row). The field's groups and scenes, which hold both, load as far as the higher of the two rows. With the "
                "far buildings, the costliest part: at a lookout over a city at 4x each takes the game's own threads about "
                "4-5 ms of each frame; either alone held 59-60 fps there, both together 53-59.",
                "A que distância pedras, penhascos, plantas, as ruínas no campo e os outros objetos do terreno são "
                "desenhados com as peças reais em vez dos substitutos simplificados (os prédios das vilas e cidades: a "
                "próxima linha). Os grupos e cenas do campo, que têm os dois, são carregados até o maior nível das duas "
                "linhas. Com os prédios distantes, a parte mais cara: num mirante sobre uma cidade em 4x cada uma toma uns "
                "4-5 ms de cada quadro das threads do próprio jogo; qualquer uma sozinha manteve 59-60 fps ali, as duas "
                "juntas 53-59."), 0},
            {TR("World detail: far buildings", "Detalhe do mundo: prédios distantes"),
             TR("How far away towns' and cities' buildings and structures (houses, towers, the academy, shops, gyms, "
                "fences, their lit windows) are drawn from their real pieces instead of their simplified stand-ins (the "
                "ruins out in the wild: the row above). At a lookout over a city at 4x about 4 ms of the game's own threads "
                "a frame.",
                "A que distância os prédios e estruturas das vilas e cidades (casas, torres, a academia, lojas, ginásios, "
                "cercas, as janelas acesas) são desenhados com as peças reais em vez dos substitutos simplificados (as "
                "ruínas no campo: a linha acima). Num mirante sobre uma cidade em 4x, uns 4 ms das threads do próprio jogo "
                "por quadro."), 4},
            {TR("World detail: detailed land", "Detalhe do mundo: terreno detalhado"),
             TR("How far the land's detailed pieces stream in (the game's: 800 m): hills and cliffs keep their real shape "
                "farther before turning into their simplified stand-ins. In a town at 3x about 2.5 ms of the game's threads "
                "a frame; applies to the land streamed in from then on.",
                "Até onde as peças detalhadas do terreno são carregadas (a do jogo: 800 m): colinas e penhascos mantêm a "
                "forma real mais longe antes de virarem substitutos simplificados. Numa cidade em 3x, uns 2,5 ms das threads "
                "do jogo por quadro; vale para o terreno carregado dali em diante."), 1},
            {TR("World detail: models", "Detalhe do mundo: modelos"),
             TR("How far every model but people and Pokémon (their own rows above) - buildings, props, the land - keeps "
                "its detailed version before swapping to a simpler one. In a town at 3x about 1 ms of the game's threads "
                "a frame.",
                "Até onde todo modelo exceto pessoas e Pokémon (as linhas próprias acima) - prédios, objetos, o terreno - "
                "mantém a versão detalhada antes de trocar para uma mais simples. Numa cidade em 3x, uns 1 ms das threads "
                "do jogo por quadro."), 2},
            {TR("World detail: trees, bushes, rocks", "Detalhe do mundo: árvores, arbustos, pedras"),
             TR("How far the trees, bushes and rocks drawn in batches keep their detailed models. Next to no CPU time; some "
                "GPU time. A change applies from the next start.",
                "Até onde as árvores, arbustos e pedras desenhados em lote mantêm os modelos detalhados. Quase nada de "
                "tempo da CPU; um pouco da GPU. Uma mudança vale a partir do próximo início."), 3},
        };
        bool later = false;
        for (int r = 0; r < 5; r++) {
            int *v = &g_settings.world_parts[rows[r].part], pi = 0;
            for (int i = 0; i < 4; i++) if (pv[i] == *v) pi = i;
            char tip[1400];
            snprintf(tip, sizeof tip, "%s%s", rows[r].tip, rows[r].part != 3 ? note : "");
            static const int cpu[5] = {3, 2, 1, 0, 3}, gpu[5] = {1, 1, 1, 1, 1};  // (by part, as their text says)
            opt_cost(gpu[rows[r].part], cpu[rows[r].part], 0);
            if (opt_choice(rows[r].name, &pi, ps, 4, 0, tip)) {
                *v = pv[pi];
                settings_world_sync();
            }
            later |= *v > rt_sv_world_detail_boot();
        }
        if (later)
            opt_note(TR("A World detail level above the one the game started with applies from the next start.",
                        "Um nível de Detalhe do mundo acima do que o jogo usou ao iniciar vale a partir do próximo início."), true);
    }
}

// GPU features some drivers fail with (settings.h GPU_*), from the next start
static void compat_rows(void) {
#ifndef RT_METAL
    const char *aoo[] = {TR("Auto", "Auto"), TR("On", "Ligado"), TR("Off", "Desligado")};
    static const char *const what[GPU_COMPAT_N][2] = {
        {"Dynamic vertex input", "Vertex input dinâmico"},
        {"CPU / GPU overlap", "Sobreposição CPU / GPU"},
        {"Straight-line shaders", "Shaders em linha reta"},
        {"Skinning mirror", "Espelho do skinning"},
        {"Robust GPU access", "Acesso robusto da GPU"},
        {"Early texture uploads", "Envio antecipado de texturas"},
        {"Prepare shaders at start", "Preparar shaders no início"},
        {"Page tracking outside the window", "Rastreio de páginas fora da janela"}};
    for (int i = 0; i < GPU_COMPAT_N; i++)
        opt_choice(TR(what[i][0], what[i][1]), &g_settings.gpu_compat[i], aoo, 3, GPU_AUTO,
                   TR("For crashes with a graphics driver error (\"Your graphics driver crashed\", a GPU page fault): "
                      "turn these off one at a time. Auto: what works on your GPU (some are off on AMD GPUs). Applies from the next start.",
                      "Para travamentos com erro do driver de vídeo (\"Your graphics driver crashed\", falha de página "
                      "da GPU): desligue um de cada vez. Auto: o que funciona na sua GPU (alguns ficam desligados em GPUs AMD). "
                      "Vale a partir do próximo início."));

#endif
}

static void tab_screen(bool in_game) {
    opt_cards_next();
    opt_begin("##screen", ImGui::GetFontSize() / 34);
    screen_rows(in_game);
    opt_end();
}

static void tab_display(bool in_game) {
    float scale = ImGui::GetFontSize() / 34;
    if (g_game_is_la && menu_la_tabs) {  // (Link's Awakening: its one Video page, as it was: rows and a description pane)
        opt_begin("##video", scale);
        screen_rows(in_game);
        graphics_rows(in_game);
        opt_section("Game");
        opt_toggle("Remove blur", &g_settings.blur_removal, false,
                   "Turns off the tilt-shift blur at the top and bottom of the screen.");
        opt_toggle("Hide Hero Mode icon", &g_settings.hide_hero_icon, false,
                   "Hides the Hero Mode emblem in the corner of the screen while playing a Hero Mode file.");
        opt_end();
        return;
    }
    opt_cards_next();
    {
        char more[160];  // (the button as the device in hand calls it)
        snprintf(more, sizeof more, TR("Press %s for more info", "Aperte %s para mais informações"), opt_tip_button());
        opt_footnote(more);
    }
    opt_begin("##graphics", scale);
    preset_tiles(in_game);
    graphics_rows(in_game);
#ifndef RT_METAL
    opt_collapsed_next();
    opt_section(TR("Advanced", "Avançado"));
    opt_note(TR("For crashes with a graphics driver error. Leave them on Auto unless the game crashes.",
                "Para travamentos com erro do driver de vídeo. Deixe em Auto, a não ser que o jogo trave."), false);
    compat_rows();
#endif
    opt_end();
}

extern "C" bool cosmetics_seed_on(void);  // runtime/cosmetics_seed.c

// Cosmetics: tunic / heart colours, live (runtime/nvn/texpatch.c), and recolours by draw (runtime/nvn/recolour*.c);
// a seed made with "Random cosmetics" fills the rows left on Default (shown as "Seed: <colour>")
static void tab_cosmetics(void) {
    opt_begin("##cosmetics", ImGui::GetFontSize() / 34);
    CosColour *rows[] = {&g_settings.tunic, &g_settings.hearts, &g_settings.hair, &g_settings.skin, &g_settings.shield,
                         &g_settings.leaves, &g_settings.grass, &g_settings.sand};
    if (opt_button("Randomize all", "Every color below gets a random color."))
        for (CosColour *c : rows) c->pick = 1 + rand() % (COL_RANDOM - 1);  // (a named colour: shown as what it is)
    if (opt_button("Default all", "Everything on this page back to the game's own look.")) {
        for (CosColour *c : rows) c->pick = COL_DEFAULT;
        g_settings.enemy_colours = 0;
        g_settings.screen_filter = 0;
    }
    opt_section("Colors");
    opt_colour("Tunic color", &g_settings.tunic, COL_SLOT_TUNIC,
               "Link's tunic color. Default: the game's own (or the randomizer seed's).");
    opt_colour("Heart color", &g_settings.hearts, COL_SLOT_HEARTS, "The color of the hearts on the HUD.");
    opt_colour("Hair color", &g_settings.hair, COL_SLOT_HAIR, "Link's hair color.");
    opt_colour("Body color", &g_settings.skin, COL_SLOT_SKIN, "Link's body color.");  // (larecomp.ini: skin)
    opt_colour("Shield color", &g_settings.shield, COL_SLOT_SHIELD, "The color of Link's shield.");
    opt_section("Overworld");
    {   // Season: fills Leaves, Grass and Sand at once (palette: Orange 2, Gold 3, Pink 9, White 10); "Mixed" when
        // they match none
        static const char *const names[] = {"Spring", "Autumn", "Winter", "Cherry blossom", "Mixed"};
        static const int preset[4][3] = {{COL_DEFAULT, COL_DEFAULT, COL_DEFAULT}, {2, 3, 3}, {10, 10, 10},
                                         {9, COL_DEFAULT, COL_DEFAULT}};
        int cur = 4;  // (as shown: a row on Default shows the seed's colour, if it has its own)
        for (int i = 0; i < 4; i++)
            if (col_pick(&g_settings.leaves, COL_SLOT_LEAVES) == preset[i][0] &&
                col_pick(&g_settings.grass, COL_SLOT_GRASS) == preset[i][1] &&
                col_pick(&g_settings.sand, COL_SLOT_SAND) == preset[i][2])
                cur = i;
        int v = cur;
        if (opt_choice("Season", &v, names, 5, 0, "Sets the leaves, grass and sand colors below.") && v != cur) {
            if (v == 4) v = cur == 0 ? 3 : 0;  // (Mixed is never chosen: past the ends, back round)
            g_settings.leaves.pick = preset[v][0];
            g_settings.grass.pick = preset[v][1];
            g_settings.sand.pick = preset[v][2];
        }
    }
    opt_colour("Leaves color", &g_settings.leaves, COL_SLOT_LEAVES, "The overworld's tree leaves and bushes.");
    opt_colour("Grass color", &g_settings.grass, COL_SLOT_GRASS, "The overworld's grass.");
    opt_colour("Sand color", &g_settings.sand, COL_SLOT_SAND, "The beaches, the desert and the sandy south.");
    opt_section("Enemies");
    {   // (Off in a seed with its own cosmetics: "Seed", its enemies are per seed)
        const char *modes[N_ENEMY_COLOUR_MODES];
        for (int i = 0; i < N_ENEMY_COLOUR_MODES; i++) modes[i] = g_enemy_colour_modes[i];
        if (cosmetics_seed_on()) modes[0] = "Seed";
        opt_choice("Enemy colors", &g_settings.enemy_colours, modes, N_ENEMY_COLOUR_MODES, 0,
                   "Each kind of enemy in another color. Enemies whose color shows their strength or type keep theirs.");
    }
    opt_section("Screen");
    opt_choice("Screen filter", &g_settings.screen_filter, g_screen_filters, N_SCREEN_FILTERS, 0,
               "A filter over the whole picture, the HUD included.");
    opt_end();
}

static void tab_audio(void) {
    opt_cards_next();
    opt_begin("##audio", ImGui::GetFontSize() / 34);
    opt_card();
    float pct = roundf(g_settings.volume * 100);
    if (opt_slider(TR("Volume", "Volume"), &pct, 0, 200, 5, 100, "%g%%",
                   TR("The game's volume. 100% is the game's own level; above it, louder.",
                      "O volume do jogo. 100% é o nível do próprio jogo; acima disso, mais alto.")))
        g_settings.volume = pct / 100.0f;
    opt_hint(TR("Echo in caves and big rooms.", "Eco em cavernas e salas grandes."));
    opt_toggle(TR("Room reverb", "Eco dos ambientes"), &g_settings.reverb, true,
               TR("The game's echo in caves, buildings and big rooms.", "O eco do jogo em cavernas, prédios e salas grandes."));
    opt_toggle(TR("Movie audio", "Som dos vídeos"), &g_settings.movie_audio, true,
               TR("Sound in the game's movies. Applies the next time a movie starts.",
                  "O som dos vídeos do jogo. Vale a partir do próximo vídeo."));
    opt_end();
}

// Quit: back to the start screen (in game: the game reboots to it) or out to the desktop. Each asks first (progress
// since the last save is lost); B / Esc or Cancel backs out.
extern "C" void rt_request_reboot(int kind);  // runtime/main.c (RT_REBOOT_TITLE = 2: the start screen)
static void tab_quit(float scale, bool in_game) {
    static int ask;  // 0: the two choices; 1: start screen?; 2: desktop?
    if (ask && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
        ask = 0;
    const char *lost = in_game ? TR("\n\nProgress since your last save is lost.", "\n\nO progresso desde o último save se perde.") : "";
    char d1[300], d2[300];
    snprintf(d1, sizeof d1, "%s%s", TR("Leaves the game and goes back to the PokeL-ARecomp start screen.",
                                       "Sai do jogo e volta para a tela inicial do PokeL-ARecomp."), lost);
    snprintf(d2, sizeof d2, "%s%s", TR("Closes PokeL-ARecomp.", "Fecha o PokeL-ARecomp."), lost);
    opt_cards_next();
    opt_begin("##quit", scale);
    opt_card();
    if (!ask) {
        if (!in_game) opt_disable_next();  // (already on it)
        if (opt_action(TR("Quit to Start Screen", "Sair para a tela inicial"), "",
                       in_game ? d1 : TR("You're on the start screen.", "Você já está na tela inicial."))) ask = 1;
        if (opt_action(TR("Quit to Desktop", "Sair para a área de trabalho"), "", d2)) ask = 2;
    } else {
        if (opt_action(ask == 1 ? TR("Yes, quit to Start Screen", "Sim, sair para a tela inicial")
                                : TR("Yes, quit to Desktop", "Sim, sair para a área de trabalho"), "", ask == 1 ? d1 : d2)) {
            settings_save();
            if (ask == 1) {
                rt_request_reboot(2);
                set_open(false);
            } else {
                SDL_Event q = {};
                q.type = SDL_EVENT_QUIT;
                SDL_PushEvent(&q);
            }
            ask = 0;
        }
        if (opt_action(TR("Cancel", "Cancelar"), "", TR("Stays where you are.", "Continua onde está."))) ask = 0;
    }
    opt_end();
}

// The clipboard (Link Play invites): SDL's, on the main thread (SDL wants it there; the menu is drawn on the render
// thread). The in-game ImGui context has no platform backend, so ImGui's own clipboard calls do nothing there.
static void clip_set_main(void *text) {
    SDL_SetClipboardText((const char *)text);
    free(text);
}
static void clip_set(const char *text) {
    char *copy = strdup(text);
    if (copy && !SDL_RunOnMainThread(clip_set_main, copy, false)) free(copy);
}
// A paste: asked here, read on the main thread, picked up by a later frame (no waiting: the main thread may be
// waiting for this one)
static char g_clip_buf[256];
static std::atomic<int> g_clip_state{0};  // 0 none, 1 asked, 2 ready in g_clip_buf
static void clip_get_main(void *) {
    char *t = SDL_GetClipboardText();
    snprintf(g_clip_buf, sizeof g_clip_buf, "%s", t ? t : "");
    SDL_free(t);
    g_clip_state.store(2);
}
static void clip_get_ask(void) {
    if (g_clip_state.load() == 1) return;
    g_clip_state.store(1);
    if (!SDL_RunOnMainThread(clip_get_main, NULL, false)) g_clip_state.store(0);
}
static bool clip_get_take(char *out, size_t n) {  // true once the asked text is there
    if (g_clip_state.load() != 2) return false;
    snprintf(out, n, "%s", g_clip_buf);
    g_clip_state.store(0);
    return true;
}

// Link Play (beta): the game's local connection (Union Circle, trades, battles) between PokeV-Recomp copies, on the
// network or over the internet (runtime/services/linkplay.h). Saved to linkplay.ini at once; the game reads it when it
// starts, so a change in game waits for the next Play. No relay server: over the internet the host's router must let
// friends in (UPnP opens the port while a room is open, or the player forwards it by hand).
static void tab_link_play(bool in_game) {
    opt_cards_next();
    opt_begin("##linkplay", ImGui::GetFontSize() / 34);
    static LinkplaySettings st;
    static bool loaded;
    static char typed_ip[64];  // (the Public address row's text: st.public_ip only when it is one)
    if (!loaded) linkplay_settings_load(&st), snprintf(typed_ip, sizeof typed_ip, "%s", st.public_ip), loaded = true;
    bool changed = false;
    opt_section(TR("Link Play (beta)", "Link Play (beta)"));
    // On: by invite (internet play, which also finds a host behind the same router: the invite carries its LAN address).
    // linkplay.ini's internet = false (no row: LAN only, no invites, Windows finds hosts by itself) still shows as on.
    bool on = st.kind != LINKPLAY_OFF;
    if (opt_toggle(TR("Link Play", "Link Play"), &on, false,
                   TR("Union Circle, Link Trade and Link Battle with friends on other PokeV-Recomp copies, on your network "
                      "or over the internet, by invite: the host copies an invite and the friend pastes it. Beta: tell us "
                      "how it goes. Applies from the next Play.",
                      "Union Circle, troca e batalha com amigos em outras cópias do PokeV-Recomp, na sua rede ou pela "
                      "internet, por convite: quem hospeda copia um convite e o amigo cola. Beta: conte como foi. Vale a "
                      "partir do próximo Jogar."))) {
        st.kind = on ? LINKPLAY_INTERNET : LINKPLAY_OFF;
        changed = true;
    }
    if (st.kind == LINKPLAY_LAN) {
        opt_indent(1);
        changed |= opt_text(TR("Host's address", "Endereço de quem hospeda"), st.join, sizeof st.join,
                            TR("none: found by itself", "nenhum: acha sozinho"),
                            TR("Only to join a room on Linux or macOS, which don't find rooms by themselves: the host's "
                               "address on your network (e.g. 192.168.0.20). Empty: host your own room, or find rooms "
                               "(Windows).",
                               "Só para entrar numa sala no Linux ou no macOS, que não acham salas sozinhos: o endereço de "
                               "quem hospeda na sua rede (ex.: 192.168.0.20). Vazio: hospedar a própria sala, ou achar salas "
                               "(Windows)."));
        opt_indent(-1);
    } else if (st.kind == LINKPLAY_INTERNET) {
        static double copied_at = -10, pasted_at = -10;
        static bool paste_bad;
        double now = ImGui::GetTime();
        bool joining = st.join[0] && st.friend_room[0];
        if (!joining) {  // hosting: the invite to send
            opt_section(TR("Host", "Hospedar"));
            if (!st.host_room[0]) linkplay_new_room(st.host_room), changed = true;
            linkplay_public_ip_lookup();  // (once a session, in the background)
            LinkplayStatus ls;
            linkplay_status(&ls);
            char invite[64];
            static char lan[48];  // (this PC's address on the network: looked up once, not every frame)
            if (ls.local_ip[0]) snprintf(lan, sizeof lan, "%s", ls.local_ip);
            else if (!lan[0]) linkplay_local_ip(lan, sizeof lan);
            // The address in the invite: the router's, else the one typed below (no UPnP, or a router that is itself behind
            // another one). A private router address with none typed still makes one: it works behind the same router.
            char router_ip[16];
            const bool router_knows = linkplay_public_ip_parse(ls.public_ip, router_ip);
            const bool by_hand = !router_knows && st.public_ip[0];
            bool have = linkplay_invite_make(by_hand ? st.public_ip : ls.public_ip, lan, ls.port ? ls.port : 47600, st.host_room, invite, sizeof invite);
            bool no_router = ls.upnp == LINKPLAY_UPNP_NO_ROUTER || ls.upnp == LINKPLAY_UPNP_REFUSED;
            // (the router search is over without a public address: local_ip comes with the router's answer)
            const bool ask_ip = !router_knows && (no_router || ls.public_ip[0] || ls.local_ip[0]);
            const bool pending = linkplay_room_pending(st.host_room);
            if (!have) opt_disable_next();
            if (opt_action(TR("Copy my invite", "Copiar meu convite"),
                           !have ? (ask_ip ? TR("needs your address", "falta o endereço") : TR("finding...", "buscando..."))
                                 : now - copied_at < 3 ? TR("copied!", "copiado!") : TR("copy", "copiar"),
                           TR("Copies your invite: paste it to the friends you play with (a chat, a message). Then host a "
                              "room in the game (Union Circle: invite others). Share it with friends only: it lets them "
                              "reach your PC.",
                              "Copia o seu convite: cole para os amigos com quem vai jogar (num chat, numa mensagem). Depois "
                              "hospede uma sala no jogo (Union Circle: convidar outros). Mande só para amigos: ele permite "
                              "chegar ao seu PC.")) && have) {
                clip_set(invite);
                copied_at = now;
            }
            const bool forwarded = by_hand && ls.upnp == LINKPLAY_UPNP_NO_ROUTER;
            if (no_router && !forwarded) opt_warn_next();
            const char *state, *desc;
            switch (ls.upnp) {
            case LINKPLAY_UPNP_OPEN:
                state = TR("room open", "sala aberta");
                desc = TR("Your room is open and the router lets friends in.", "A sua sala está aberta e o roteador deixa os amigos entrarem.");
                break;
            case LINKPLAY_UPNP_NO_ROUTER:
                if (forwarded) {
                    state = TR("by hand", "à mão");
                    desc = TR("Your invites use the public address below. Friends get in if port 47600 TCP and UDP is "
                              "forwarded to this PC in the router.",
                              "Os seus convites usam o endereço público abaixo. Os amigos entram se a porta 47600 TCP e UDP "
                              "estiver encaminhada para este PC no roteador.");
                    break;
                }
                state = TR("no UPnP", "sem UPnP");
                desc = TR("The router did not answer UPnP: turn UPnP on in the router's settings (often under Advanced) "
                          "and restart the game, or forward port 47600 TCP and UDP to this PC by hand and fill in Public "
                          "address below.",
                          "O roteador não respondeu ao UPnP: ligue o UPnP nas configurações do roteador (muitas vezes em "
                          "Avançado) e reinicie o jogo, ou encaminhe a porta 47600 TCP e UDP para este PC à mão e preencha "
                          "Endereço público abaixo.");
                break;
            case LINKPLAY_UPNP_REFUSED:
                state = TR("refused", "recusado");
                desc = TR("The router refused to open the port: forward port 47600 TCP and UDP to this PC by hand.",
                          "O roteador recusou abrir a porta: encaminhe a porta 47600 TCP e UDP para este PC à mão.");
                break;
            default:
                state = have ? TR("ready", "pronto") : TR("finding...", "buscando...");
                desc = TR("The router opens the port by itself (UPnP) while you host a room, and closes it after.",
                          "O roteador abre a porta sozinho (UPnP) enquanto você hospeda uma sala, e fecha depois.");
            }
            opt_action(TR("Router", "Roteador"), state, desc);
            if (ask_ip) {
                const char *label = TR("Public address", "Endereço público");
                // Taken when the row stops being edited, not only on Enter: a click elsewhere keeps the text on the row,
                // and it must be what the invite has. Not an address: shown in red, and no invite with an old one.
                if (!opt_text_editing(label)) {
                    char ip[16];
                    bool ok = linkplay_public_ip_parse(typed_ip, ip);
                    if (strcmp(ip, st.public_ip)) snprintf(st.public_ip, sizeof st.public_ip, "%s", ip), changed = true;
                    if (typed_ip[0] && !ok) opt_warn_next();
                }
                opt_text(label, typed_ip, sizeof typed_ip, TR("none", "nenhum"),
                         TR("Your router didn't tell the game its public address, and the invite needs it. On this PC, "
                            "search the web for \"what is my IP\" and type the IPv4 address here (four numbers, like "
                            "203.0.113.7). In red: not a public IPv4 address. Internet providers may change it: if friends "
                            "stop getting in, check it and send a new copy of the invite.",
                            "O roteador não informou ao jogo o endereço público, e o convite precisa dele. Neste PC, "
                            "procure na web por \"qual é o meu IP\" e digite o endereço IPv4 aqui (quatro números, como "
                            "203.0.113.7). Em vermelho: não é um endereço IPv4 público. O provedor pode mudá-lo: se os amigos "
                            "deixarem de conseguir entrar, confira e mande o convite copiado de novo."));
            }
            if (pending) opt_warn_next();
            if (opt_action(TR("New invite", "Novo convite"), pending ? TR("restart the game", "reinicie o jogo") : "",
                           TR("A new room code: invites sent before stop working. If the game already used Link Play since "
                              "it started, restart it: until then only the earlier invites work.",
                              "Um novo código de sala: convites mandados antes deixam de funcionar. Se o jogo já usou o Link "
                              "Play desde que abriu, reinicie-o: até lá só os convites anteriores funcionam.")))
                linkplay_new_room(st.host_room), changed = true;
        }
        // joining: the friend's invite from the clipboard
        opt_section(TR("Join a friend", "Entrar na sala de um amigo"));
        if (!joining && now - pasted_at < 3 && paste_bad) opt_warn_next();
        if (opt_action(joining ? TR("Friend's invite", "Convite do amigo") : TR("Paste a friend's invite", "Colar convite de amigo"),
                       joining ? TR("set", "definido") : now - pasted_at < 3 && paste_bad ? TR("not an invite", "não é convite") : TR("paste", "colar"),
                       TR("Copy the invite your friend sent, then press here: the game joins their room when you search "
                          "for one (Union Circle). Applies from the next Play.",
                          "Copie o convite que o amigo mandou e aperte aqui: o jogo entra na sala dele quando você procurar "
                          "uma (Union Circle). Vale a partir do próximo Jogar.")) && !joining) {
            clip_get_ask();
        }
        {
            char clip[256];
            if (clip_get_take(clip, sizeof clip)) {
                paste_bad = !linkplay_invite_parse(clip, &st);
                pasted_at = now;
                if (!paste_bad) changed = true;
            }
        }
        if (joining && opt_action(TR("Host instead", "Hospedar em vez disso"), "",
                                  TR("Forgets the friend's invite: you host your own room again.",
                                     "Esquece o convite do amigo: você volta a hospedar a sua sala.")))
            st.join[0] = 0, st.friend_room[0] = 0, st.join_lan[0] = 0, changed = true;
    }
    if (changed) linkplay_settings_save(&st);
    opt_end();
}

// The Game page: its text language, and how to reach this menu
static void tab_game(bool in_game) {
    opt_cards_next();
    opt_begin("##game", ImGui::GetFontSize() / 34);
    opt_section(TR("Game", "Jogo"));  // (its button icons: the Controls tab, with the rest of the controller)
    {   // what the game is told the console's language is: its text follows this (runtime/settings.c)
        char autol[64];
        snprintf(autol, sizeof autol, TR("Auto (%s)", "Auto (%s)"), settings_language_name());
        const char *names[N_LANGUAGES];
        names[0] = autol;
        for (int i = 1; i < N_LANGUAGES; i++) names[i] = g_language_names[i];
        opt_choice(TR("Game language", "Idioma do jogo"), &g_settings.language, names, N_LANGUAGES, LANG_AUTO,
                   TR("The game's text language, as its own system setting. Applies when the game restarts: Quit > "
                      "Start Screen, then Play. (A translation mod, like a PT-BR one, goes in Mods on the start screen.)",
                      "O idioma dos textos do jogo, como a configuração do próprio sistema. Vale quando o jogo reinicia: "
                      "Sair > Tela inicial, depois Jogar. (Um mod de tradução, como o PT-BR, vai em Mods na tela inicial.)"));
    }
    // the Pokédex's heights / weights: each text language's own strings (runtime/settings.h units, services/fs.c).
    // Start screen only (its Settings > Game): read when the game mounts its files, so a change in game would do
    // nothing until the next start.
    if (!in_game) {
        const char *names[N_UNITS] = {TR("Auto", "Automático"), TR("Imperial (ft, lbs.)", "Imperial (pés, libras)"),
                                      TR("Metric (m, kg)", "Métrico (m, kg)")};
        if (opt_choice(TR("Pokédex units", "Unidades da Pokédex"), &g_settings.units, names, N_UNITS, UNITS_AUTO,
                   TR("Heights and weights in the Pokédex. Auto: as the game's language has them (English in feet and "
                      "pounds, the others in metres and kilograms). Applies from the next Play.",
                      "Altura e peso na Pokédex. Automático: como o idioma do jogo traz (inglês em pés e libras, os "
                      "outros em metros e quilos). Vale a partir do próximo Jogar.")))
            g_settings.units_asked = true;  // (chosen here: the start screen's one-time question has its answer)
    }
    if (!in_game) {  // (the start screen's card, and the way back from its "Never show")
        const char *onoff[2] = {TR("Off", "Desligado"), TR("On", "Ligado")};
        int on = g_settings.battle_poll;
        if (opt_choice(TR("Daily Poll", "Enquete do dia"), &on, onoff, 2, 1,
                       TR("A daily poll on the start screen: two Pokémon, vote for your favourite and see what everyone "
                          "chose. Just for fun.",
                          "Uma enquete diária na tela inicial: dois Pokémon, vote no seu favorito e veja o que todos "
                          "escolheram. Só por diversão.")))
            g_settings.battle_poll = on != 0;
    }
    extern bool g_za_frame_hook;
    if (!in_game || g_za_frame_hook) {  // (runtime/hle/fast_forward.c)
        opt_section(TR("Fast forward", "Avanço rápido"));
        int ff = g_settings.ff_speed > 1 ? g_settings.ff_speed - 1 : 0;
        const char *speeds[] = {TR("Off", "Desligado"), "2x", "3x"};
        const bool pad = g_bind_ff[BIND_DEV_PAD] >= 0,
                   key = g_bind_ff[BIND_DEV_KEY] > 0;
        const char *kn = key ? bind_key_label(g_bind_ff[BIND_DEV_KEY]) : TR("(no key)", "(nenhuma tecla)"),
                   *pn = pad ? bind_pad_label(g_bind_ff[BIND_DEV_PAD], bind_label_family()) : TR("(no button)", "(nenhum botão)");
        const char *how[2] = {TR("hold", "segure"), TR("press to turn on / off", "aperte para ligar / desligar")};
        static char desc[900];  // (what to press, as bound now)
        snprintf(desc, sizeof desc,
                 TR("Controller: %s (%s)\nKeyboard: %s (%s)\n\nTo change the button: Controls > Configure inputs > "
                    "PokeV-Recomp.\n\nIt needs a PC that reaches 60 fps: at 30 fps it gets to about 1.5x. Music and "
                    "voices keep their speed. Off while playing with others.",
                    "Controle: %s (%s)\nTeclado: %s (%s)\n\nPara mudar o botão: Controles > Configurar comandos > "
                    "PokeV-Recomp.\n\nPrecisa de um PC que alcance 60 fps: a 30 fps chega a cerca de 1,5x. A música e as "
                    "vozes mantêm a velocidade. Desligado ao jogar com outras pessoas."),
                 pn, how[g_settings.ff_toggle[BIND_DEV_PAD]], kn, how[g_settings.ff_toggle[BIND_DEV_KEY]]);
        const char *modes[] = {TR("Hold", "Segurar"), TR("On / off", "Ligar / desligar")};
        if (opt_choice(TR("Speed", "Velocidade"), &ff, speeds, 3, 1, desc))
            g_settings.ff_speed = ff ? ff + 1 : 0;
        for (int d = 0; d < 2 && ff; d++) {
            int m = g_settings.ff_toggle[d];
            if (opt_choice(d == BIND_DEV_PAD ? TR("On the controller", "No controle") : TR("On the keyboard", "No teclado"), &m, modes,
                           2, d == BIND_DEV_PAD, desc))
                g_settings.ff_toggle[d] = m != 0;
        }
    }
    opt_end();
}

extern "C" const char *fs_game_slot(void);  // runtime/services/fs.c
extern "C" uint32_t rt_sv_shiny_rate_effective(int enabled, long multiplier);  // runtime/hle/sv_shiny_rate.c
extern "C" int rt_sv_shiny_tier_label(char *out, size_t n, uint32_t rate);

// The two shiny odds cheats, as on the start screen (Cheats > Shiny): both read at each generation, so they apply from the
// next spawn / raid. The base odds are kept per game (the running one's).
static void sv_shiny_odds_rows(void) {
    static const uint32_t tiers[] = {1, 2, 4, 8, 64};  // (sv_shiny_rate.c k_tiers: 1 is the game's own, off)
    const char *slot = fs_game_slot();
    uint32_t rate = rt_sv_shiny_rate_effective(settings_sv_higher_shiny_rate_for(&g_settings, slot),
                                               settings_sv_shiny_rate_for(&g_settings, slot));
    char labels[6][24];
    const char *names[6];
    int n = 0, cur = -1;
    for (uint32_t t : tiers) {
        if (t == rate) cur = n;
        rt_sv_shiny_tier_label(labels[n], sizeof labels[n], t), names[n] = labels[n], n++;
    }
    if (cur < 0) rt_sv_shiny_tier_label(labels[n], sizeof labels[n], rate), names[n] = labels[n], cur = n++;  // (the ini's own)
    opt_hint(TR("Wild Pokémon are shiny more often.", "Pokémon selvagens aparecem shiny com mais frequência."));
    if (opt_choice(TR("Higher Shiny Rate", "Higher Shiny Rate"), &cur, names, n, 0,
                   TR("Wild Pokémon only: the base shiny odds; the Shiny Charm still triples them. Not raids, eggs or fixed encounters.",
                      "Só Pokémon selvagens: a chance base de shiny; o Shiny Charm ainda a triplica. Não vale para raids, ovos ou encontros fixos."))) {
        settings_set_sv_shiny_rate_for(&g_settings, slot, (int)(cur < 5 ? tiers[cur] : rate));
        settings_save();
    }
    opt_hint(TR("The Pokémon in Tera Raids are shiny.", "Os Pokémon das Tera Raids são shiny."));
    const bool online = g_settings.net_enabled;  // (sv_tera_raid_shiny.c: never with the network on)
    if (online) opt_disable_next();
    if (opt_toggle(TR("Tera Raid Shiny Cheat", "Tera Raid Shiny Cheat"), &g_settings.sv_tera_raid_shiny, false,
                   online ? TR("Only works offline. Turn Online off to use it.", "Só funciona offline. Desligue o Online para usar.")
                          : TR("Normal Paldea Tera Raids, offline: the raid Pokémon is shiny. Same species, stars and Tera Type; its IVs, nature, ability and size are those of the shiny version. Not event or black raids, except the enhancement's Walking Wake and Iron Leaves (from the next start).",
                               "Tera Raids normais de Paldea, offline: o Pokémon da raid é shiny. Mesma espécie, estrelas e Tera Type; IVs, natureza, habilidade e tamanho são os da versão shiny. Não vale para raids de evento ou pretas, exceto o Walking Wake e o Iron Leaves do aprimoramento (a partir da próxima abertura do jogo).")))
        settings_save();
    // (the raids' list is made by the start screen at Play, in the background: a game started without it may not have one)
    static bool have_tables;
    static double looked = -1;
    if (g_settings.sv_tera_raid_shiny && !online && !have_tables && ImGui::GetTime() - looked >= 1) {
        looked = ImGui::GetTime();
        if (FILE *f = fopen(SV_RAID_TABLES_FILE, "rb")) have_tables = true, fclose(f);
    }
    if (g_settings.sv_tera_raid_shiny && !online && !have_tables)
        opt_note(TR("The list of raids isn't ready yet. Raids stay as they are until it is: start the game from the start screen.",
                    "A lista de raids ainda não está pronta. Até lá as raids ficam como são: abra o jogo pela tela inicial."), true);
}

// The start screen's item cheats, on the running game (hle/sv_items.c): they top the bag up, never take any away.
static void sv_items_rows(void) {
    static int qty = 99;  // (this run's only)
    const char *names[SV_ITEMS] = {
        TR("Master Balls", "Master Balls"),           TR("Rare Candies", "Rare Candies"),
        TR("Exp. Candies XS", "Exp. Candies XS"),     TR("Exp. Candies S", "Exp. Candies S"),
        TR("Exp. Candies M", "Exp. Candies M"),       TR("Exp. Candies L", "Exp. Candies L"),
        TR("Exp. Candies XL", "Exp. Candies XL"),     TR("Golden Bottle Caps", "Tampas Douradas"),
        TR("Ability Capsules", "C\xc3\xa1psulas de Habilidade"), TR("Ability Patches", "Patches de Habilidade"),
    };
    int counts[SV_ITEMS] = {};
    const bool ready = rt_sv_items_counts(counts);
    opt_hint(TR("How many each item below is topped up to.", "Até quanto cada item abaixo é completado."));
    opt_int(TR("Quantity", "Quantidade"), &qty, 1, SV_ITEM_MAX, 1, 99, "%d",
            TR("Choose an item below to have this many of it. None is ever taken away. It stays when you save the game.",
               "Escolha um item abaixo para ficar com essa quantidade. Nada é retirado. Fica no save quando você salvar o jogo."));
    for (int i = 0; i < SV_ITEMS; i++) {
        char have[16] = "-";
        if (ready) snprintf(have, sizeof have, "x%d", counts[i]);
        else opt_disable_next();
        if (opt_action(names[i], have,
                       ready ? TR("Choose an item below to have this many of it. None is ever taken away. It stays when you save the game.",
                                  "Escolha um item abaixo para ficar com essa quantidade. Nada é retirado. Fica no save quando você salvar o jogo.")
                             : TR("Load your game first.", "Carregue o seu jogo primeiro.")))
            rt_sv_items_give(i, qty);
    }
}

// Scarlet / Violet: the cheats that work at once while playing, all kept in larecomp.ini (runtime/hle/sv_cheats.c,
// runtime/hle/sv_iv_judge.c, runtime/sv_plugin.c...).
static void sv_cheats_draw(float scale) {
    opt_cards_next();
    opt_begin("##sv_cheats", scale);
    opt_open_next();  // (two rows: folded by default otherwise, and neither is seen)
    opt_section(TR("Training", "Treino"));
    const bool nuz_on = rt_sv_nuzlocke_rule(NUZ_EXP);
    opt_hint(TR("The whole party earns experience.", "O time inteiro ganha experiência."));
    if (nuz_on) {
        bool forced_off = false;
        opt_disable_next();
        opt_toggle(TR("Exp. Share", "Exp. Share"), &forced_off, true,
                   TR("Forced off by the Nuzlocke run. Turn its rule off in the Nuzlocke tab to choose here.",
                      "Forçado desligado pela jornada Nuzlocke. Desligue a regra na aba Nuzlocke para escolher aqui."));
    } else {
        opt_toggle(TR("Exp. Share", "Exp. Share"), &g_settings.exp_share, true,
                   TR("Share battle experience with the whole party (vanilla behavior). Turn off so only Pokémon that enter battle earn experience.",
                      "Divide a experiência da batalha com o time inteiro (comportamento original). Desligue para que só os Pokémon que entram em batalha ganhem experiência."));
    }
    {
        float mult = std::clamp(g_settings.sv_exp_mult, 50, 200) / 100.0f;
        opt_hint(TR("More or less XP and EVs.", "Mais ou menos XP e EVs."));
        if (opt_slider(TR("XP and EV multiplier", "Multiplicador de XP e EVs"), &mult, 0.5f, 2.0f, 0.05f, 1.0f, "%.2fx",  // (runtime/hle/sv_exp_mult.c)
                       TR("Experience and effort values (EVs) from battles, from 0.5x to 2x; 1x is the game's own. A fraction of an EV is a chance of one more, and EVs given never drop to 0. Candies and vitamins are unchanged; a Nuzlocke level cap still holds.",
                          "Experiência e effort values (EVs) das batalhas, de 0,5x a 2x; 1x é o do jogo. Uma fração de EV vira chance de ganhar mais um, e o EV que seria dado nunca cai para 0. Doces e vitaminas não mudam; o limite de nível do Nuzlocke continua valendo.")))
            g_settings.sv_exp_mult = (int)(mult * 100 + 0.5f);
    }
    opt_section(TR("Evolution", "Evolução"));
    opt_hint(TR("No trade needed to evolve.", "Evoluem sem precisar de troca."));
    opt_toggle(TR("Trade evolutions by level", "Evoluções por troca por nível"), &g_settings.sv_trade_evo_level, false,
               TR("Pokémon that evolve by trade (Haunter, Scyther, Slowpoke, Porygon...) evolve on level up instead. "
                  "Those that need an item must still be holding it. Inkay and Finizen evolve on level up too.",
                  "Pokémon que evoluem por troca (Haunter, Scyther, Slowpoke, Porygon...) passam a evoluir ao subir de nível. "
                  "Os que precisam de um item ainda têm que estar segurando ele. Inkay e Finizen também evoluem ao subir de nível."));
    opt_section(TR("Boxes", "Caixas"));
    opt_hint(TR("IVs as numbers in the Boxes.", "IVs em números nas Caixas."));
    opt_toggle(TR("Judge with numbers", "Avaliação com números"), &g_settings.sv_iv_judge, false,  // (runtime/hle/sv_iv_judge.c)
               TR("The Boxes' Judge from the start of the game, with each individual value (IV) as a number, 0 to 31, "
                  "instead of words; 31 and 0 stand out. Stats raised with a Bottle Cap still say so. Your save isn't changed.",
                  "A avaliação das Caixas desde o começo do jogo, com cada valor individual (IV) em número, de 0 a 31, em vez "
                  "de palavras; 31 e 0 ficam em destaque. Atributos treinados com Bottle Cap continuam indicados. O seu save não é alterado."));
    opt_section(TR("Items", "Itens"));
    sv_items_rows();
    opt_section(TR("Shiny", "Shiny"));
    sv_shiny_odds_rows();
    opt_hint(TR("A chime when a wild shiny appears.", "Um som quando surge um shiny selvagem."));
    opt_toggle(TR("Shiny sound", "Som de shiny"), &g_settings.sv_shiny_sound, false,  // (runtime/hle/sv_shiny_alert.c)
               TR("A soft chime when a wild Pokémon appears shiny, at most one every 4 seconds. It may still be out of sight. Not raids, eggs or fixed encounters.",
                  "Um som suave quando um Pokémon selvagem aparece shiny, no máximo um a cada 4 segundos. Ele ainda pode estar fora de vista. Não vale para raids, ovos nem encontros fixos."));
    opt_hint(TR("A notice on screen for a wild shiny.", "Um aviso na tela para um shiny selvagem."));
    opt_toggle(TR("Shiny message", "Aviso de shiny na tela"), &g_settings.sv_shiny_notice, false,
               TR("A notice in the top right corner when a wild Pokémon appears shiny, at most one every 4 seconds. Leave it off if you play with a high shiny rate.",
                  "Um aviso no canto superior direito quando um Pokémon selvagem aparece shiny, no máximo um a cada 4 segundos. Deixe desligado se joga com a chance de shiny alta."));
    opt_hint(TR("A sparkle over a wild shiny.", "Um brilho sobre o shiny selvagem."));
    opt_toggle(TR("Shiny sparkle", "Brilho no shiny"), &g_settings.sv_shiny_sparkle, false,  // (runtime/hle/sv_shiny_sparkle.c)
               TR("A sparkle over a wild Pokémon that is shiny, for as long as it is there (in battle too). Pokémon that appear after this is turned on.",
                  "Um brilho sobre o Pokémon selvagem que é shiny, enquanto ele estiver lá (na batalha também). Vale para os que aparecerem depois de ligar."));
    opt_end();
}

extern "C" bool inventory_overlay_wanted(void);
extern "C" bool tracker_overlay_wanted(void);
extern "C" bool tracker_dungeon_wanted(void);
extern "C" void tracker_dungeon_draw(ImVec2 display, ImFont *font);
extern "C" void tracker_overlay_draw(ImVec2 display, ImFont *font);
extern "C" bool chaos_overlay_wanted(void);
extern "C" void chaos_overlay_draw(ImVec2 display, ImFont *font);
extern "C" void inventory_overlay_draw(ImVec2 display, ImFont *font);
extern "C" bool race_overlay_wanted(void);
extern "C" void race_overlay_draw(ImVec2 display, ImFont *font, float scale);
extern "C" bool pickup_flyin_wanted(void);  // (silent pickups: pickup_flyin.mm)
extern "C" void pickup_flyin_draw(ImVec2 display, ImFont *font, float scale);
extern "C" bool race_overlay_key(char *out, size_t cap);

// ---- reusing the overlay's last drawing (LARECOMP_OVERLAY_CACHE=0: off, a new ImGui frame every present as before)
// While only the FPS counter and / or the run timer are up (no menu, no input, nothing interactive or animated), the
// overlay draws the same thing frame after frame: ImGui's NewFrame + layout + Render then run for nothing on the
// render thread. Their drawing is described by a key (the text shown, the window size); while it stays the same, the
// last frame's draw data (ImGui keeps it until the next NewFrame) is drawn again. Only after three frames in a row
// built with that key: an auto-sized window (the FPS counter) settles over the frames after its text changes.
static int g_ov_cache = -1;
static char g_ov_key[160];
static int g_ov_same;  // frames built in a row with g_ov_key
// The FPS pill's text (perfmon_draw), also the overlay cache's key: the cache must key on the very text it shows.
// (It used to key on its own 60-frame average while the pill drew perfmon's 1-second one: when the key settled on
// "30" while perfmon still read 29.4 after a loading hitch, the cached "29 FPS" was reused for the rest of the run.)
// The text is refreshed twice a second (as the old counter was), so the cache is still reused between refreshes.
#ifndef RT_METAL
extern "C" unsigned vk_present_fps(unsigned *generated);
#else
static unsigned vk_present_fps(unsigned *generated) { *generated = 0; return 0; }
#endif
static void fps_pill_text(char *buf, size_t n) {
    static char shown[64];
    static double at;
    double now = SDL_GetTicks() / 1000.0;
    if (shown[0] && now >= at && now - at < 0.5) { snprintf(buf, n, "%s", shown); return; }
    at = now;
    // Both the cache key and the draw path ask for this text. Take the lock only on a refresh.
    PerfStats s;
    perfmon_snapshot(&s);
    float cur_fps = s.fps > 0 ? s.fps : ImGui::GetIO().Framerate;
    unsigned generated;
    unsigned presented = vk_present_fps(&generated);
    if (generated) snprintf(shown, sizeof shown, "%u/%.0f FPS", presented, cur_fps);
    else snprintf(shown, sizeof shown, "%.0f FPS", cur_fps);
    snprintf(buf, n, "%s", shown);
}

// Reboot (runtime/main.c): the game is gone - menu and name dialog close; the ImGui context stays.
RT_ON_RESET(menu_reset) {
    set_open(false);
    g_kbd = 0;
    osk_cancel();
    pthread_mutex_lock(&q_lock);
    q_events.clear();
    pthread_mutex_unlock(&q_lock);
}

// ---- Nuzlocke mode (runtime/hle/sv_nuzlocke.c)
extern "C" void rt_request_new_game(void);  // runtime/main.c
extern "C" void menu_nuzlocke_died(const char *name, int level) {
    char t[160];
    snprintf(t, sizeof t, TR("%s (Lv. %d) has died.", "%s (Nv. %d) morreu."), name[0] ? name : "Pokémon", level);
    menu_notice(t, 6);
}
extern "C" void menu_nuzlocke_started(void) {
    menu_notice(TR("Nuzlocke: from now on, a Pokémon that faints is dead.", "Nuzlocke: a partir de agora, o Pokémon que desmaiar morre."), 8);
}
extern "C" void menu_nuzlocke_area(int what) {
    menu_notice(what == 2   ? TR("Nuzlocke: a shiny Pokémon! It may be caught, and doesn't use up the area.",
                                 "Nuzlocke: um Pokémon shiny! Pode ser capturado e não gasta a área.")
                : what == 3 ? TR("Nuzlocke: you already caught one of this Pokémon's family. No Poké Balls; the area stays free.",
                                 "Nuzlocke: você já capturou um Pokémon desta família. Sem Poké Bolas; a área continua livre.")
                : what == 1 ? TR("Nuzlocke: you already caught a Pokémon in this area. No Poké Balls.",
                                 "Nuzlocke: você já capturou um Pokémon nesta área. Sem Poké Bolas.")
                            : TR("Nuzlocke: you can catch one Pokémon in this area.", "Nuzlocke: você pode capturar um Pokémon nesta área."), 5);
}
extern "C" void menu_nuzlocke_cap(int level) {
    char t[160];
    snprintf(t, sizeof t, level > 0 ? TR("Nuzlocke: the level cap is now %d.", "Nuzlocke: o limite de nível agora é %d.")
                                    : TR("Nuzlocke: level cap %d reached. No more experience until the next boss is beaten.",
                                         "Nuzlocke: limite de nível %d atingido. Sem mais experiência até vencer o próximo chefe."), level > 0 ? level : -level);
    menu_notice(t, 6);
}
extern "C" void menu_nuzlocke_alone(void) {
    menu_notice(TR("Nuzlocke: Link Play is off during the run.", "Nuzlocke: o Link Play fica bloqueado durante a jornada."), 6);
}
// The whole party died: the run's dead, and what now. It stays up until one of the two is picked.
static void nuzlocke_draw(ImGuiIO &io, float scale) {
    static int ask, was_ask;  // what is being confirmed: 0 nothing, 1 giving up, 2 a new game
    static int last_frame = -2, up;
    bool fresh = ImGui::GetFrameCount() != last_frame + 1;  // (just up)
    up = fresh ? 0 : up + 1;
    if (up == 2) ImGui::SetNavCursorVisible(true);  // (the button in focus shows, and a press works, from the start)
    last_frame = ImGui::GetFrameCount();
    if (fresh) ask = 0;
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(12, 2, 4, 235));
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fminf(io.DisplaySize.x * 0.9f, 1000 * scale), 0), ImGuiCond_Always);
    if (fresh) ImGui::SetNextWindowFocus();
    ImGui::Begin("##nuzlocke", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                         ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushFont(g_font_big);
    const char *title = "GAME OVER";
    ImGui::SetCursorPosX((ImGui::GetWindowWidth() - ImGui::CalcTextSize(title).x) / 2);
    ImGui::TextColored(ImVec4(0.90f, 0.22f, 0.20f, 1), "%s", title);
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(TR("Your whole party has died. This Nuzlocke run is over.", "Seu time inteiro morreu. Esta jornada Nuzlocke acabou."));
    ImGui::Spacing();
    char name[48];
    int level = 0, n = rt_sv_nuzlocke_dead(-1, name, sizeof name, &level), first = n > 12 ? n - 12 : 0;
    ImGui::TextDisabled(TR("Lost on the way: %d", "Perdidos no caminho: %d"), n);
    if (ImGui::BeginTable("##dead", 2, ImGuiTableFlags_SizingStretchSame)) {  // (the latest 12)
        for (int i = first; i < n; i++) {
            rt_sv_nuzlocke_dead(i, name, sizeof name, &level);
            ImGui::TableNextColumn();
            ImGui::Text(TR("%s  Lv. %d", "%s  Nv. %d"), name, level);
        }
        ImGui::EndTable();
    }
    ImGui::Spacing();
    const ImVec2 wide(-FLT_MIN, 0);
    if (ask && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))) ask = 0;
    bool turned = ask != was_ask;
    was_ask = ask;
    if (!ask) {
        if (ImGui::Button(TR("New game", "Novo jogo"), wide)) ask = 2;
        if (fresh || turned) ImGui::SetKeyboardFocusHere(-1);
        if (ImGui::Button(TR("Back to the start screen", "Voltar para a tela inicial"), wide)) rt_request_reboot(2);
        if (ImGui::Button(TR("Give up the Nuzlocke and keep playing", "Desistir do Nuzlocke e continuar jogando"), wide)) ask = 1;
    } else {
        ImGui::TextUnformatted(ask == 2 ? TR("A new adventure starts from the beginning. This save becomes a backup: the start screen's "
                                             "Saves tab can bring it back.",
                                             "Uma nova aventura começa do zero. Este save vira um backup: a aba Saves da tela inicial "
                                             "pode trazê-lo de volta.")
                                        : TR("The adventure goes on as a normal game and the dead can be healed. This can't be undone.",
                                             "A aventura continua como um jogo normal e os mortos podem ser curados. Não dá para desfazer."));
        int what = ask;
        if (ImGui::Button(TR("Cancel", "Cancelar"), wide)) ask = 0;
        if (turned) ImGui::SetKeyboardFocusHere(-1);
        if (ImGui::Button(what == 2 ? TR("Yes, start a new game", "Sim, começar um novo jogo") : TR("Yes, give up", "Sim, desistir"), wide)) {
            if (what == 2) rt_request_new_game();
            else rt_sv_nuzlocke_give_up(), input_reset();
        }
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
}

// A new adventure, the player enrolled (or its first save): normal or Nuzlocke? And then: skip the prologue?
static void prologue_draw(ImGuiIO &io, float scale) {
    static int last_frame = -2, up;
    static uint64_t since;
    static int was;
    const int question = rt_sv_prologue_question();
    bool fresh = ImGui::GetFrameCount() != last_frame + 1 || question != was;
    was = question;
    up = fresh ? 0 : up + 1;
    if (fresh) since = SDL_GetTicks();
    if (up == 2) ImGui::SetNavCursorVisible(true);  // (as nuzlocke_draw)
    last_frame = ImGui::GetFrameCount();
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 140));
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(fminf(io.DisplaySize.x * 0.9f, 900 * scale), 0), ImGuiCond_Always);
    if (fresh) ImGui::SetNextWindowFocus();
    ImGui::Begin("##prologue", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                         ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushFont(g_font_big);
    bool busy = rt_sv_prologue_busy();
    ImGui::TextColored(ImVec4(0.95f, 0.71f, 0.27f, 1), "%s", busy ? TR("Skipping the prologue...", "Pulando o prólogo...")
                                                                  : question == 1 ? TR("How do you want to play?", "Como você quer jogar?")
                                                                                  : TR("Skip the prologue?", "Pular o prólogo?"));
    ImGui::PopFont();
    if (busy) { ImGui::End(); return; }
    if (question == 1) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(TR("Nuzlocke: from your first Poké Balls on, a Pokémon that faints is dead for good, and nothing "
                                  "revives it. If the whole party dies, it's game over. One catch per area, a level cap up to the "
                                  "next boss, no items in battle and no Link Play. The choice is for this whole adventure; most rules can be "
                                  "turned off later (F1 > Nuzlocke).",
                                  "Nuzlocke: a partir das primeiras Poké Balls, o Pokémon que desmaiar morre de vez, e nada o "
                                  "revive. Se o time inteiro morrer, é game over. Uma captura por área, limite de nível até o "
                                  "próximo chefe, sem itens em batalha e sem Link Play. A escolha vale para esta aventura toda; a maioria das "
                                  "regras pode ser desligada depois (F1 > Nuzlocke)."));
        ImGui::Spacing();
        int mode = -1;
        if (ImGui::Button("Normal", ImVec2(-FLT_MIN, 0))) mode = 0;
        if (fresh) ImGui::SetKeyboardFocusHere(-1);
        if (ImGui::Button("Nuzlocke", ImVec2(-FLT_MIN, 0))) mode = 1;
        if (mode >= 0 && SDL_GetTicks() - since > 700) {  // (as below)
            rt_sv_prologue_choose(mode == 1);  // (the skip is asked next)
        }
        ImGui::PopTextWrapPos();
        ImGui::End();
        return;
    }
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(TR("The adventure continues at Nemona's house, just before you choose your first Pokémon. The game restarts: "
                              "continue from its title screen.",
                              "A aventura continua na casa da Nemona, logo antes de escolher o primeiro Pokémon. O jogo reinicia: "
                              "continue pela tela de título."));
    ImGui::Spacing();
    const ImVec2 wide(-FLT_MIN, 0);
    int answer = -1;
    if (ImGui::Button(TR("Skip", "Pular"), wide)) answer = 1;
    if (fresh) ImGui::SetKeyboardFocusHere(-1);
    if (ImGui::Button(TR("Play the prologue", "Jogar o prólogo"), wide)) answer = 0;
    // (a press meant for the game, just as this comes up, answers nothing. By the clock: ImGui's frames stop while nothing
    // changes on the screen)
    if (answer >= 0 && SDL_GetTicks() - since > 700) rt_sv_prologue_answer(answer == 1), input_reset();
    ImGui::PopTextWrapPos();
    ImGui::End();
}

static void keyboard_draw(ImGuiIO &io, float scale) {
    ImGui::GetBackgroundDrawList()->AddRectFilled(ImVec2(0, 0), io.DisplaySize, IM_COL32(0, 0, 0, 120));
    float w = fminf(io.DisplaySize.x * 0.9f, 1100 * scale);
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(w, 0), ImGuiCond_Always);
    ImGui::Begin("##kbd", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                    ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::PushFont(g_font_big);
    ImGui::TextColored(ImVec4(0.95f, 0.71f, 0.27f, 1), "%s", TR("Enter your name", "Digite seu nome"));
    ImGui::PopFont();
    static bool was_open, was_pad;
    bool pad = g_last_pad.load(), appearing = !was_open || pad != was_pad;  // (switching device: focus the new one)
    was_open = true, was_pad = pad;
    if (!pad) {  // keyboard: type straight into the field
        if (appearing) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1);
        ImGui::PushFont(g_font_big);
        ImGui::InputText("##name", g_kbd_text, (size_t)(g_kbd_max * 4 + 1 < (int)sizeof g_kbd_text ? g_kbd_max * 4 + 1 : sizeof g_kbd_text),
                         ImGuiInputTextFlags_CallbackCharFilter,
                         [](ImGuiInputTextCallbackData *d) -> int { return d->EventChar < 0x20 ? 1 : 0; });
        ImGui::PopFont();
        int units = kbd_cut(g_kbd_text, g_kbd_max);
        ImGui::TextDisabled(TR("Enter  confirm      Esc  cancel      (%d / %d)", "Enter  confirma      Esc  cancela      (%d / %d)"),
                            units, g_kbd_max);
    } else {  // controller: on-screen keyboard (osk.mm, shared with our menus' text fields)
        int r = osk_keys(g_kbd_text, sizeof g_kbd_text, g_kbd_max, appearing, scale, g_font_big);
        if (r) g_kbd = r > 0 ? 2 : 3;  // (Start / + confirms in menu_handle_event too)
    }
    ImGui::End();
    if (g_kbd.load() != 1) was_open = false;
}

// Game thread (runtime/hle/swkbd.c): show the dialog, re-present the last frame until it's answered.
// Returns 1 confirmed (out = text, UTF-8), 0 cancelled.
extern "C" int menu_keyboard_run(const char *initial, int max_len, char *out, int cap) {
    extern void backend_represent(void);
    snprintf(g_kbd_text, sizeof g_kbd_text, "%s", initial ? initial : "");
    g_kbd_max = max_len > 0 && max_len < (int)sizeof g_kbd_text / 4 ? max_len : 8;
    input_reset();
    g_kbd = 1;
    // (test) LARECOMP_KBD_AUTO=<text>: answer at once
    if (getenv("LARECOMP_KBD_AUTO")) { snprintf(g_kbd_text, sizeof g_kbd_text, "%s", getenv("LARECOMP_KBD_AUTO")); g_kbd = 2; }
    // Re-present only while the game itself doesn't: a game with its own render thread (the game) keeps presenting
    // (its menu_render draws this dialog), and two threads in the backend at once break it (ImGui, Vulkan)
    extern uint64_t renderer_present_count(void);
    uint64_t seen = renderer_present_count(), quiet_since = SDL_GetTicks();
    while (g_kbd.load() == 1 && !g_rt_unwind) {  // ~60 Hz (a reboot cancels)
        uint64_t t0 = SDL_GetTicks();
        if (renderer_present_count() != seen) {
            seen = renderer_present_count();
            quiet_since = t0;
        } else if (t0 - quiet_since >= 250) {
            backend_represent();
            seen = renderer_present_count();
        }
        uint64_t dt = SDL_GetTicks() - t0;
        if (dt < 16) SDL_Delay((uint32_t)(16 - dt));
    }
    kbd_cut(g_kbd_text, g_kbd_max);  // (whatever entered it: typed, on-screen keys, the test hook)
    bool ok = g_kbd.load() == 2 && g_kbd_text[0];
    if (ok) snprintf(out, cap, "%s", g_kbd_text);
    g_kbd = 0;
    input_reset();
    return ok;
}

// LARECOMP_MENU_FOCUS_LOG=1 (test; tools/menu_focus_sweep.sh): every Down / Up on a page of option rows is checked a
// few frames later against the rows' order and logged "[menu] focus check ... OK / FAIL": the first Down after a tab
// switch (however it came) or the menu opening, and Down from the tab bar, land on the page's first enabled row; Down
// goes to the next row (the last one stays), Up to the row before, and Up from the top row onto the selected tab.
static void focus_check(bool down, bool up, bool any_down, int focused_tab, int tab, const char *tab_name) {
    static int on = -1;
    if (on < 0) on = getenv("LARECOMP_MENU_FOCUS_LOG") != NULL;
    if (!on) return;
    static int shown = -1000, due_in, want, from, prev_focus = -1;  // (want: a row index, -1: the selected tab)
    static bool first_down_due;
    static const char *what;
    if (tab != shown || g_page_fresh_seen) shown = tab, first_down_due = true, g_page_fresh_seen = false, prev_focus = -1;
    int n = opt_row_count(), first = opt_first_row(), focus = opt_focused_row();
    if (any_down && !down) first_down_due = false;  // (a held Down's repeat: the first Down was checked or skipped)
    if ((down || up) && !due_in && n > 0) {
        from = prev_focus, due_in = 4;
        if (down && (first_down_due || from < 0)) want = first, what = first_down_due ? "first Down" : "Down from the tab bar";
        else if (down) want = from + 1 < n ? from + 1 : from, what = "Down";
        else if (from > 0) want = from - 1, what = "Up";
        else if (from == 0) want = -1, what = "Up from the top row";
        else due_in = 0;  // (Up on the tab bar: not a page move)
        if (down) first_down_due = false;
    } else if (down && n == 0 && first_down_due) {
        first_down_due = false;
        LOG("[menu] focus check: first Down on %s SKIP (no option rows)\n", tab_name);
    }
    prev_focus = focus;
    if (!due_in || --due_in) return;
    bool ok = want >= 0 ? focus == want : focused_tab == tab;
    char got[160];
    if (focus >= 0) snprintf(got, sizeof got, "\"%s\"", opt_row_label(focus));
    else snprintf(got, sizeof got, "tab %d", focused_tab);
    char exp[160];
    if (want >= 0) snprintf(exp, sizeof exp, "\"%s\"", opt_row_label(want));
    else snprintf(exp, sizeof exp, "tab %d", tab);
    LOG("[menu] focus check: %s on %s from %s -> %s (want %s) %s\n", what, tab_name,
        from >= 0 ? opt_row_label(from) : "the tab bar", got, exp, ok ? "OK" : "FAIL");
}

// Battle Tower (runtime/hle/sv_battle_tower.c): the academy's tournament against level 100 teams of a tier, with its
// streaks and statistics. The option is read when the game starts, the tier when a tournament begins.
static void tower_team(const char *title, const TowerMon *m, const char *desc) {
    opt_section(title);
    if (!m[0].name[0]) opt_action("-", "", desc, false);
    for (int i = 0; i < 6 && m[i].name[0]; i++) {
        char lv[24] = "";
        if (m[i].level) snprintf(lv, sizeof lv, TR("Lv. %d", "Nv. %d"), m[i].level);
        opt_action(m[i].name, lv, desc, false);
    }
}

static void tab_tower(bool in_game) {
    static const char *const TIER[] = {"UU", "OU", "Ubers", "AG"};
    static TowerStats st;
    static double read_at = -10, reset_at = -10;
    double now = ImGui::GetTime();
    if (now - read_at > 0.5 || now < read_at) sv_tower_stats(&st), read_at = now;
    opt_cards_next();
    opt_begin("##tower", ImGui::GetFontSize() / 34);
    opt_section(TR("Battle Tower", "Battle Tower"));
    if (opt_toggle(TR("Battle Tower", "Battle Tower"), &g_settings.battle_tower, false,
                   TR("The Academy Ace Tournament (after the story) becomes a challenge in the style of the old Battle "
                      "Towers: every opponent has a drawn team of six level 100 Pokémon. Only the tournament changes: "
                      "all other trainers stay as they are. In it the game doesn't ask whether to switch when an opponent's "
                      "Pokémon faints, and the bag can't be used. Your Pokémon keep their levels, so bring a level 100 team. "
                      "Applies from the next start.",
                      "O Torneio da Academia (depois da história) vira um desafio no estilo das antigas Battle Towers: cada "
                      "adversário tem um time sorteado de seis Pokémon no nível 100. Só o torneio muda: todos os outros "
                      "treinadores ficam como são. Nele o jogo não pergunta se você quer trocar quando um Pokémon do "
                      "adversário é derrotado, e a mochila não pode ser usada. Os seus Pokémon mantêm o nível, então leve um time no nível 100. Vale "
                      "a partir da próxima vez que abrir o jogo.")))
        settings_save();
    const char *modes[] = {TR("Climb", "Escalada"), "UU", "OU", "Ubers", "AG"};
    if (opt_choice(TR("Difficulty", "Dificuldade"), &g_settings.battle_tower_mode, modes, TOWER_MODES, 0,
                   TR("Climb: starts at UU; each tournament won in a row moves up, to OU, Ubers and then AG, and a loss goes "
                      "back to UU. Or always the same tier: UU (strong), OU (the strongest usual ones), Ubers "
                      "(legendaries), AG (Anything Goes: the strongest of all). Each has its own streak. Applies from the next tournament.",
                      "Escalada: começa em UU; cada torneio vencido em sequência sobe para OU, Ubers e depois AG, e uma derrota "
                      "volta para UU. Ou sempre o mesmo tier: UU (fortes), OU (os mais fortes entre os comuns), Ubers "
                      "(lendários), AG (Anything Goes: os mais fortes de todos). Cada um tem a própria série. Vale a partir do próximo torneio.")))
        settings_save();
    if (in_game) {
        int s = sv_tower_state();
        if (s == TOWER_NOT_MADE || s == TOWER_OTHER_MOD) opt_warn_next();
        opt_action(TR("Status", "Situação"),
                   s == TOWER_RUNNING ? TR("tournament under way", "torneio em andamento")
                   : s == TOWER_READY ? g_settings.battle_tower ? TR("ready", "pronta") : TR("off", "desligada")
                   : s == TOWER_WAITING ? TR("loading", "carregando")
                   : s == TOWER_NOT_MADE ? TR("files not made", "arquivos não criados")
                   : s == TOWER_OTHER_MOD ? TR("blocked by a mod", "bloqueada por um mod")
                   : g_settings.battle_tower ? TR("from the next start", "na próxima vez que abrir") : TR("off", "desligada"),
                   TR("Files not made: open the start screen once and wait a few seconds; cache/battle_tower has the log. "
                      "Blocked by a mod: another mod replaces the game's trainers.",
                      "Arquivos não criados: abra a tela inicial uma vez e espere alguns segundos; o log fica em "
                      "cache/battle_tower. Bloqueada por um mod: outro mod troca os treinadores do jogo."), false);
    }
    char b[96];
    opt_section(TR("Record", "Recorde"));
    int m = g_settings.battle_tower_mode < 0 || g_settings.battle_tower_mode >= TOWER_MODES ? 0 : g_settings.battle_tower_mode;
    snprintf(b, sizeof b, TR("%d (best %d)", "%d (recorde %d)"), st.mode[m].streak, st.mode[m].best);
    opt_action(TR("Win streak", "Vitórias seguidas"), b,
               TR("Of the chosen difficulty: wins in a row, from one tournament to the next. A loss ends it.",
                  "Da dificuldade escolhida: vitórias em sequência, de um torneio para o outro. Uma derrota encerra."), false);
    snprintf(b, sizeof b, "%d", st.tournaments);
    opt_action(TR("Tournaments won", "Torneios vencidos"), b, TR("All four battles won.", "As quatro lutas vencidas."), false);
    int w = 0, l = 0;
    for (int i = 0; i <= TOWER_TIERS; i++) {
        int a = i < TOWER_TIERS ? st.tier[i].wins : w, c = i < TOWER_TIERS ? st.tier[i].losses : l;
        w += i < TOWER_TIERS ? a : 0, l += i < TOWER_TIERS ? c : 0;
        if (a + c) snprintf(b, sizeof b, TR("%d W / %d L (%d%%)", "%d V / %d D (%d%%)"), a, c, (int)(100.0 * a / (a + c) + 0.5));
        else snprintf(b, sizeof b, "-");
        opt_action(i < TOWER_TIERS ? TIER[i] : TR("Total", "Total"), b, TR("Wins, losses and win rate.", "Vitórias, derrotas e aproveitamento."), false);
    }
    if (st.when[0]) {
        opt_section(TR("Last loss", "Última derrota"));
        char streak[32];
        snprintf(streak, sizeof streak, "%d", st.lost_streak);
        opt_action(TR("When", "Quando"), (std::string(st.when) + "  " + TIER[st.lost_tier]).c_str(),
                   TR("The day and the tier.", "O dia e o tier."), false);
        opt_action(TR("Streak it ended", "Série encerrada"), streak, TR("Wins in a row before it.", "Vitórias seguidas até ela."), false);
        tower_team(TR("Lost with", "Perdeu com"), st.yours,
                   TR("The Pokémon you lost with, and their levels.", "Os Pokémon com que você perdeu, e os níveis deles."));
        tower_team(TR("Beaten by", "Perdeu para"), st.theirs, TR("The team that beat you.", "O time que venceu você."));
    }
    opt_section(TR("Data", "Dados"));
    bool sure = now - reset_at < 4;
    if (opt_action(TR("Reset statistics", "Zerar estatísticas"),
                   sure ? TR("press again", "aperte de novo") : TR("reset", "zerar"),
                   TR("Clears the streaks, records, wins, losses and the last loss. Your save isn't touched.",
                      "Apaga séries, recordes, vitórias, derrotas e a última derrota. O seu save não é tocado."))) {
        if (sure) sv_tower_stats_reset(), read_at = reset_at = -10;
        else reset_at = now;
    }
    opt_end();
}

// The Nuzlocke run of this save (runtime/hle/sv_nuzlocke.c): only shown while it has one. Of the run, only which rules it
// plays by can be changed here (NuzlockeRule: all but permanent death and no Link Play), and only while it is still on.
static void nuzlocke_rule(int rule, bool locked) {
    const NuzlockeText text = nuzlocke_rule_text(rule);
    bool on = rt_sv_nuzlocke_rule_on(rule);
    if (locked) opt_disable_next();
    if (opt_toggle(text.label, &on, true, text.desc)) rt_sv_nuzlocke_set_rule(rule, on);
}
static void tab_nuzlocke(void) {
    static NuzlockeStatus st;
    static double read_at = -10;
    double now = ImGui::GetTime();
    if (now - read_at > 0.5 || now < read_at) rt_sv_nuzlocke_status(&st), read_at = now;
    char b[96];
    opt_cards_next();
    opt_begin("##nuzlocke_tab", ImGui::GetFontSize() / 34);
    opt_section(TR("Run", "Jornada"));
    if (st.over && !st.given_up) opt_warn_next();
    opt_action(TR("Status", "Situação"),
               st.given_up ? TR("given up", "desistiu") : st.over ? TR("game over", "fim de jogo")
               : !st.started ? TR("before the first Poké Balls", "antes das primeiras Poké Balls")
               : st.tower ? TR("paused: Battle Tower", "em pausa: Battle Tower") : TR("under way", "em andamento"),
               TR("The rules begin with your first Poké Balls. In the Battle Tower no faint counts as a death.",
                  "As regras começam com as primeiras Poké Balls. Na Battle Tower nenhum desmaio conta como morte."), false);
    snprintf(b, sizeof b, TR("%d of %d", "%d de %d"), st.alive, st.party);
    opt_action(TR("Party alive", "Time vivo"), b,
               TR("When the whole party is dead the run is over, whatever is in your Boxes. Eggs don't count.",
                  "Quando o time inteiro morre, a jornada acaba, não importa o que há nas Boxes. Ovos não contam."), false);
    snprintf(b, sizeof b, "%d", st.dead);
    opt_action(TR("Dead", "Mortos"), b, TR("Pokémon lost since the run began.", "Pokémon perdidos desde o começo da jornada."), false);
    snprintf(b, sizeof b, "%d", st.areas);
    opt_action(TR("Areas used", "Áreas usadas"), b,
               TR("Areas where you caught your one Pokémon. Fleeing, winning or missing doesn't use one up.",
                  "Áreas onde você já capturou o seu único Pokémon. Fugir, vencer ou errar a bola não gasta a área."), false);
    snprintf(b, sizeof b, "%d", st.families);
    opt_action(TR("Families caught", "Famílias capturadas"), b,
               TR("Evolutionary families you have caught a Pokémon of, Tera Raids and shiny ones too. They count even if it died or left.",
                  "Famílias evolutivas de que você já capturou um Pokémon, inclusive em Tera Raids e shiny. Contam mesmo se ele morreu ou saiu."), false);
    if (!rt_sv_nuzlocke_rule_on(NUZ_CAP)) snprintf(b, sizeof b, "%s", TR("off", "desligado"));
    else if (st.cap && st.boss) snprintf(b, sizeof b, TR("Lv. %d (%s)", "Nv. %d (%s)"), st.cap, st.boss);
    else if (st.cap) snprintf(b, sizeof b, TR("Lv. %d", "Nv. %d"), st.cap);
    else snprintf(b, sizeof b, "-");
    opt_action(TR("Level cap", "Limite de nível"), b,
               TR("The strongest Pokémon of the lowest-level Gym, Titan or Team Star boss you haven't beaten. No experience past it, and candies are spent all the same.",
                  "O Pokémon mais forte do chefe de menor nível (Ginásio, Titã ou Equipe Estrela) que você ainda não venceu. Acima dele não se ganha experiência, e os doces são gastos mesmo assim."), false);
    opt_section(TR("Display", "Exibição"));
    if (opt_toggle(TR("Nuzlocke Watermark", "Marca d'água Nuzlocke"), &g_settings.nuzlocke_watermark, true,
                   TR("A small mark in the bottom left corner while you play. Only to be seen: the rules are the same without it.",
                      "Uma pequena marca no canto inferior esquerdo enquanto você joga. É só visual: sem ela as regras são as mesmas.")))
        settings_save();
    const bool locked = st.over || st.given_up;  // (no run left for a rule to apply to)
    opt_section(TR("Rules", "Regras"));
    const NuzlockeText death = nuzlocke_death_text();
    opt_action(death.label, TR("always", "sempre"), death.desc, false);
    for (int r = 0; r < NUZ_RULES; r++) nuzlocke_rule(r, locked);
    const NuzlockeText solo = nuzlocke_solo_text();
    opt_action(solo.label, TR("always", "sempre"), solo.desc, false);
    opt_section(TR("How the rules work", "Como as regras funcionam"));
    for (int i = 0; i < NUZLOCKE_HOW; i++) {
        const NuzlockeText how = nuzlocke_how_text(i);
        opt_action(how.label, "", how.desc, false);
    }
    if (st.events) opt_section(TR("Recent events", "Últimos acontecimentos"));
    NuzlockeEvent e;
    for (int i = 0; i < 10 && rt_sv_nuzlocke_event(i, &e); i++) {
        const char *what = !strcmp(e.kind, "dead")     ? TR("Died", "Morreu")
                           : !strcmp(e.kind, "caught") ? TR("Caught", "Capturado")
                           : !strcmp(e.kind, "shiny")  ? TR("Caught (shiny)", "Capturado (shiny)")
                           : !strcmp(e.kind, "over")   ? TR("Game over", "Fim de jogo")
                                                       : TR("Gave up", "Desistiu");
        time_t t = (time_t)e.when;
        char when[32] = "";
        if (const struct tm *tm = localtime(&t)) strftime(when, sizeof when, "%Y-%m-%d %H:%M", tm);
        opt_action(what, e.text[0] ? e.text : "-", when, false);
    }
    opt_end();
}

// The tab bar and its pages, into the current window: the in-game menu, and the start screen's Settings (in_game
// false: nothing of the game is loaded yet - the tabs that need it are greyed out; prelaunch: the start screen's own
// first tab, game files and fonts, drawn by launcher.mm).
static void tabs_body(float scale, bool in_game, void (*prelaunch)(float)) {
    // (id: the page; -1 = Prelaunch)
    struct Tab { const char *name; int id; bool on; };
    Tab tabs[12];
    int ntabs = 0;
    // PokeV-Recomp (its start screen, or the game loaded): Controls, Video, Audio, Game, Quit. Link's Awakening
    // keeps its own set (randomizer, cheats, warp, save editor...). (ids stay: test hooks)
    menu_la_tabs = in_game && g_game_is_la;
    if (prelaunch) tabs[ntabs++] = {TR("Files", "Arquivos"), -1, true};
    if (!menu_la_tabs) {
        const char *names[] = {TR("Graphics", "Gráficos"), TR("Display", "Tela"), TR("Audio", "Áudio"), TR("Controls", "Controles"),
                               TR("Game", "Jogo"), TR("Link Play", "Link Play"), TR("Battle Tower", "Battle Tower"), TR("Quit", "Sair")};
        static const int ids[] = {0, 15, 1, 8, 10, 12, 13, 9};
        for (int i = 0; i < 8; i++)
            if (ids[i] != 9 || in_game) tabs[ntabs++] = {names[i], ids[i], true};
        NuzlockeStatus run = {};
        if (in_game) rt_sv_nuzlocke_status(&run);
        if (run.on) {  // (before Quit, as Cheats)
            tabs[ntabs] = tabs[ntabs - 1];
            tabs[ntabs - 1] = {"Nuzlocke", 14, true};
            ntabs++;
        }
        if (in_game) {
            tabs[ntabs] = tabs[ntabs - 1];
            tabs[ntabs - 1] = {TR("Cheats", "Cheats"), 11, true};
            ntabs++;
        }
    } else {
        static const char *names[] = {"Video", "Audio", "Save Editor", "Randomizer", "Warp", "Cheats", "Gameplay",
                                      "Cosmetics", "Controls", "Quit"};
        static const int order[] = {8, 0, 1, 6, 7, 3, 5, 4, 2, 9};  // Controls, Video, Audio, Gameplay, Cosmetics,
                                                                    // Randomizer, Cheats, Warp, Save Editor, Quit
        for (int i : order)  // (Quit: in game only - the start screen has its own QUIT, and an eleventh tab cut names short)
            if (i != 9 || !prelaunch) tabs[ntabs++] = {names[i], i, in_game || (i != 2 && i != 4 && i != 5)};
    }
    int cur = 0;  // g_tab / g_tab_request hold ids
    for (int i = 0; i < ntabs; i++) if (tabs[i].id == g_tab) cur = i;
    if (!tabs[cur].on) cur = 0;
    // L/R (or Q/E) switch tabs, skipping greyed-out ones (not while typing: Q / E are letters then, and the on-screen
    // keyboard has the controller)
    if (g_tab_request_ext >= 0) { g_tab_request = g_tab_request_ext; g_tab_request_ext = -1; }
    bool any_popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), typing = ui_text_busy();
    static int focused_tab = -99;  // the tab the controller's cursor is on (from the frame before; -99: none)
    bool switching = false;  // (L / R this frame: the page changes next frame)
    if (!any_popup && !typing) {
        int step = ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false) || ImGui::IsKeyPressed(ImGuiKey_E, false) ? 1
                 : ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false) || ImGui::IsKeyPressed(ImGuiKey_Q, false) ? -1 : 0;
        if (step) {
            int i = cur;
            do i = (i + step + ntabs) % ntabs; while (!tabs[i].on);
            g_tab_request = tabs[i].id;
            // the cursor goes onto the new tab (left behind on the tab bar, A on it switched straight back - user
            // 2026-10-11; left in the old page, it stayed on a row that is gone, and Down went on from where that row
            // had been)
            g_focus_tab = tabs[i].id, g_focus_frames = 0;
            switching = true;
        }
    }
    bool down = !any_popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown) ||
                                          ImGui::IsKeyPressed(ImGuiKey_GamepadLStickDown) ||
                                          ImGui::IsKeyPressed(ImGuiKey_DownArrow));
    bool up = !any_popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp) ||
                                        ImGui::IsKeyPressed(ImGuiKey_GamepadLStickUp) || ImGui::IsKeyPressed(ImGuiKey_UpArrow));
    // The first Down on a page just switched to (L / R, a click or A on a tab, the menu opening), or Down with the
    // cursor on the tab bar: the page's first enabled row, top to bottom - never ImGui's pick from wherever its cursor
    // was (a row of the page before, the tab bar's x). Option rows take it (opt_focus_first); a page without them gets
    // its first control (g_page_focus_next).
    if (ImGui::GetIO().MouseClicked[0]) g_page_fresh = false;  // (the mouse went into the page)
    bool down_from_tab = down && !switching &&
                         ((focused_tab != -99 && ImGui::GetCurrentContext()->NavCursorVisible) || g_page_fresh);
    if (down_from_tab) {
        ImGui::NavMoveRequestCancel();  // (ImGui's own move this frame)
        g_page_fresh = false;
        g_focus_tab = -99, g_focus_frames = 0;  // (the cursor stops going back to the tab)
    }
    opt_focus_first(down_from_tab);
    // Up / Down on a page of option rows: the next / previous row in order (opt_nav_step), not ImGui's spatial pick
    if ((down || up) && !down_from_tab && !switching && opt_nav_step(down ? 1 : -1)) ImGui::NavMoveRequestCancel();
    opt_frame_reset();
    // The cursor moved out of the page (ImGui's pick, applied this frame for last frame's press - Up from the page's
    // top control): onto the selected tab. ImGui's pick was the tab nearest the control's x (Controls, from most
    // rows), or the close button
    ImGuiContext &g = *ImGui::GetCurrentContext();
    ImGuiWindow *root = ImGui::GetCurrentWindow()->RootWindow;
    static bool nav_in_page;  // (the frame before: the cursor on a control of the page - its child windows)
    if (nav_in_page && g.NavJustMovedToId && g.NavWindow == root && !any_popup) g_focus_tab = -100, g_focus_frames = 0;
    // (in game the window can be made narrow: the tabs then scroll instead of being cut short)
    if (ImGui::BeginTabBar("##tabs", in_game ? ImGuiTabBarFlags_FittingPolicyScroll : ImGuiTabBarFlags_NoTabListScrollingButtons)) {
        for (int k = 0; k < ntabs; k++) {
            const Tab &t = tabs[k];
            if (g_tabs_one && t.id != g_tab && t.id != g_tab_request) continue;  // (L / R still go through them all)
            ImGuiTabItemFlags f = g_tab_request == t.id && t.on ? ImGuiTabItemFlags_SetSelected : 0;
            char lbl[80];
            // (the tab's id after ###: its label changes with the language, its selection mustn't)
            snprintf(lbl, sizeof lbl, menu_la_tabs || ntabs > 7 ? (prelaunch || ntabs > 8 ? " %s ###t%d" : "  %s  ###t%d") : "   %s   ###t%d", t.name, t.id);
            ImGui::BeginDisabled(!t.on);  // (out of the game: Save Editor, Warp, Cheats)
            // focus (controller / keyboard): the tab lights up a little with a gold bar along its bottom, instead of
            // ImGui's outline (it sits 4 px outside the tab and the tab bar's clipping could cut its top off on macOS)
            // (focused_tab: from the frame before - colours go in before the tab is drawn)
            bool lit = focused_tab == t.id && ImGui::GetCurrentContext()->NavCursorVisible;
            ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
            if (lit) {
                ImGui::PushStyleColor(ImGuiCol_Tab, ImVec4(1, 1, 1, 0.14f));
                ImGui::PushStyleColor(ImGuiCol_TabHovered, ImVec4(1, 1, 1, 0.14f));
            }
            if (g_focus_tab == -1 && !prelaunch) g_focus_tab = menu_la_tabs ? 8 : 0;  // (no Prelaunch in game: the first tab)
            bool focus_here = g_focus_tab == t.id || (g_focus_tab == -100 && t.id == g_tab);
            bool open = ImGui::BeginTabItem(lbl, NULL, f);
            ImGui::PopStyleColor(lit ? 3 : 1);
            if (focus_here) {  // the controller's cursor starts on this tab (SetKeyboardFocusHere skips tabs: no tab stop)
                ImGui::SetFocusID(ImGui::GetItemID(), ImGui::GetCurrentWindow());
                ImGui::SetNavCursorVisible(true);
                // a few frames: the page's child window appearing makes ImGui pick its first widget once it's laid out
                if (++g_focus_frames >= 4) g_focus_tab = -99, g_focus_frames = 0;
                else g_focus_tab = t.id;
            }
            if (lit) {
                ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                float h = 4 * scale > 2 ? 4 * scale : 2;
                ImGui::GetWindowDrawList()->AddRectFilled(ImVec2(a.x + 2, b.y - h), ImVec2(b.x - 2, b.y),
                                                          IM_COL32(242, 181, 68, 255));  // (the menu's gold)
            }
            if (ImGui::IsItemFocused()) focused_tab = t.id;
            else if (focused_tab == t.id) focused_tab = -99;
            ImGui::EndDisabled();
            if (open) {
                if (t.id != g_shown_tab) g_shown_tab = t.id, g_page_fresh = true, g_page_focus_next = false;
                g_tab = t.id;
                ImGui::Spacing();
                ImGui::BeginChild("##page", ImVec2(0, 0), ImGuiChildFlags_None,  // (the rest of the window: no hint line)
                                  ImGuiWindowFlags_NavFlattened);
                if (g_page_focus_next) {  // (a page without option rows: its first control)
                    g_page_focus_next = false;
                    ImGui::SetKeyboardFocusHere();
                    ImGui::SetNavCursorVisible(true);
                }
                switch (t.id) {
                case -1: prelaunch(scale); break;
                case 0: tab_display(in_game); break;
                case 1: tab_audio(); break;
                case 2:
                    if (game_in_play()) save_editor_draw(scale);
                    else ImGui::TextDisabled("Load a save file and get into the game to edit it.");
                    break;
                case 3: rando_tab_draw(scale); break;
                case 4: if (warp_tab_draw(scale)) set_open(false); break;
                case 5: cheats_draw(scale); break;
                case 6: difficulty_draw(scale); break;
                case 7: tab_cosmetics(); break;
                case 8: controls_tab_draw(scale); break;
                case 9: tab_quit(scale, in_game); break;
                case 10: tab_game(in_game); break;
                case 11: sv_cheats_draw(scale); break;
                case 12: tab_link_play(in_game); break;
                case 13: tab_tower(in_game); break;
                case 14: tab_nuzlocke(); break;
                case 15: tab_screen(in_game); break;
                }
                static const char *scroll_test = getenv("LARECOMP_MENU_SCROLL");  // test hook: page scroll, 0..1
                if (scroll_test) ImGui::SetScrollY(ImGui::GetScrollMaxY() * (float)atof(scroll_test));
                // no enabled option row took the cursor: the page's first control, next frame (SetKeyboardFocusHere:
                // the first item that takes the cursor, in order)
                if (opt_focus_first_left() && down_from_tab) g_page_focus_next = true;
                ImGui::EndChild();
                ImGui::EndTabItem();
            }
        }
        g_tab_request = -2;
        opt_focus_first_left();  // (no page drawn: nothing took it)
        ImGui::EndTabBar();
    }
    nav_in_page = g.NavWindow && g.NavWindow != g.NavWindow->RootWindow && g.NavWindow->RootWindow == root;
    // (checks: fresh presses only - a held key's repeats come faster than a check's few frames)
    bool down1 = down && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown, false) ||
                          ImGui::IsKeyPressed(ImGuiKey_GamepadLStickDown, false) || ImGui::IsKeyPressed(ImGuiKey_DownArrow, false));
    bool up1 = up && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp, false) ||
                      ImGui::IsKeyPressed(ImGuiKey_GamepadLStickUp, false) || ImGui::IsKeyPressed(ImGuiKey_UpArrow, false));
    for (int k = 0; k < ntabs; k++)
        if (tabs[k].id == g_tab) focus_check(down1, up1, down, focused_tab, g_tab, tabs[k].name);
}

void menu_tabs_draw(float scale, ImFont *font, ImFont *font_big, bool in_game, void (*prelaunch)(float)) {
    ImFont *f0 = g_font, *f1 = g_font_big;
    g_font = font, g_font_big = font_big;
    ImGuiStyle saved = ImGui::GetStyle();  // the menu's look (the start screen has its own style)
    style_init();
    ImGui::GetStyle().ScaleAllSizes(scale);
    tabs_body(scale, in_game, prelaunch);
    ImGui::GetStyle() = saved;
    g_font = f0, g_font_big = f1;
}

// Draws a single pre-launch settings category (Controls=8, Video=0, Audio=1, Game=10, Link Play=12,
// Battle Tower=13) natively inside the redesigned launcher's SettingsView / ToolsView while sharing
// 100% single-source-of-truth state and behavior with the F1 in-game menu.
void menu_draw_category_content(int tab_id, float scale, ImFont *font, ImFont *font_big) {
    ImFont *f0 = g_font, *f1 = g_font_big;
    g_font = font, g_font_big = font_big;
    menu_la_tabs = false;
    opt_launcher_look(font_big);  // (this start screen's own look; the F1 menu keeps its capitals)

    const bool any_popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
    const bool typing = ui_text_busy();
    const bool down = !any_popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadDown) ||
                                                ImGui::IsKeyPressed(ImGuiKey_GamepadLStickDown) ||
                                                ImGui::IsKeyPressed(ImGuiKey_DownArrow));
    const bool up = !any_popup && !typing && (ImGui::IsKeyPressed(ImGuiKey_GamepadDpadUp) ||
                                              ImGui::IsKeyPressed(ImGuiKey_GamepadLStickUp) ||
                                              ImGui::IsKeyPressed(ImGuiKey_UpArrow));
    if ((down || up) && opt_nav_step(down ? 1 : -1)) ImGui::NavMoveRequestCancel();
    opt_frame_reset();

    if (font) ImGui::PushFont(font);
    switch (tab_id) {
        case 0:  tab_display(false); break;
        case 1:  tab_audio(); break;
        case 8:  controls_tab_draw(scale); break;
        case 10: tab_game(false); break;
        case 12: tab_link_play(false); break;
        case 13: tab_tower(false); break;
        case 15: tab_screen(false); break;
        default: tab_display(false); break;
    }
    if (font) ImGui::PopFont();
    opt_focus_first_left();

    opt_launcher_look(nullptr);
    g_font = f0, g_font_big = f1;
}

static float perf_gb(float mb) { return mb < 0 ? -1.0f : mb / 1024.0f; }

// The counter is drawn straight on a draw list, in the menu's fonts (the game's own, once made): small, and out of the
// way of the picture. size is the line's height; the capitals sit in its middle.
static float perf_w(ImFont *f, float size, const char *s) { return f->CalcTextSizeA(size, FLT_MAX, 0.0f, s).x; }
static void perf_text(ImDrawList *dl, ImFont *f, float size, float x, float y, ImU32 col, const char *s) {
    dl->AddText(f, size, ImVec2(floorf(x), floorf(y)), col, s);
}
static void perf_value(char *b, size_t n, const char *fmt, float v) {
    if (v < 0) snprintf(b, n, "-");
    else snprintf(b, n, fmt, v);
}

// "65°C" ending at right. The degree sign is drawn: the game font's is as wide as a Japanese character
static void perf_heat(ImDrawList *dl, float size, float right, float y, ImU32 col, float temp) {
    if (temp < 0) return perf_text(dl, g_menu_font, size, right - perf_w(g_menu_font, size, "-"), y, col, "-");
    char n[16];
    snprintf(n, sizeof n, "%.0f", temp);
    const float c = right - perf_w(g_menu_font, size, "C"), r = size * 0.065f, deg = r * 2 + size * 0.07f;
    perf_text(dl, g_menu_font, size, c, y, col, "C");
    dl->AddCircle(ImVec2(c - deg / 2, y + size * 0.3f + r), r, col, 0, fmaxf(1.0f, size * 0.055f));
    perf_text(dl, g_menu_font, size, c - deg - perf_w(g_menu_font, size, n), y, col, n);
}

static float g_perf_bottom;  // the counter's lower edge on screen (0: not up), for what goes under it (shiny_draw)

// Advanced: the full monitor (3 auto-sized tables, the frame times' graph, the hardware's names), in the menu's font
static void perf_cell_heat(float temp) {
    ImGui::TableNextColumn();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float w = ImGui::GetContentRegionAvail().x, size = ImGui::GetFontSize();
    perf_heat(ImGui::GetWindowDrawList(), size, p.x + w, p.y,
              ImGui::GetColorU32(temp < 0 ? ImGuiCol_TextDisabled : ImGuiCol_Text), temp);
    ImGui::Dummy(ImVec2(w, size));
}

static void perf_right_str(const char *s, bool dim) {
    float pad = ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize(s).x;
    if (pad > 0) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + pad);
    if (dim) ImGui::TextDisabled("%s", s);
    else ImGui::TextUnformatted(s);
}

static void perf_cell_fmt(const char *fmt, float v) {
    ImGui::TableNextColumn();
    if (v < 0) return perf_right_str("-", true);
    char b[64];
    snprintf(b, sizeof b, fmt, v);
    perf_right_str(b, false);
}

static void perf_label_str(const char *label, const ImVec4 &c) {
    ImGui::TableNextColumn();
    ImGui::TextColored(c, "%s", label);
}

static void perfmon_advanced(const ImVec2 &display, float scale) {
    PerfStats s;
    perfmon_snapshot(&s);
    ImGui::SetNextWindowPos(ImVec2(display.x - 12.0f * scale, 12.0f * scale), ImGuiCond_Always, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.65f);
    ImGui::PushFont(g_menu_font);
    ImGui::Begin("##perf", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                    ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav |
                                    ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
    if (g_open.load()) ImGui::BringWindowToDisplayBack(ImGui::GetCurrentWindow());
    else ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    ImGui::SetWindowFontScale(0.8f);

    const ImVec4 gpu_c(0.55f, 0.83f, 0.31f, 1.0f), cpu_c(0.18f, 0.59f, 0.80f, 1.0f),
                 ram_c(0.80f, 0.45f, 0.70f, 1.0f), fps_c(0.95f, 0.95f, 0.95f, 1.0f),
                 wait_c(0.93f, 0.76f, 0.33f, 1.0f), pic_c(0.62f, 0.70f, 0.95f, 1.0f);

    ImGui::TextDisabled(TR("PokeV-Recomp %s, game 4.0.0", "PokeV-Recomp %s, jogo 4.0.0"), rt_version());

    if (ImGui::BeginTable("##perft", 4, ImGuiTableFlags_SizingFixedFit)) {
        unsigned generated;
        unsigned presented = vk_present_fps(&generated);
        float w0 = ImGui::CalcTextSize(TR("Frame", "Quadro")).x + 8.0f * scale;
        const char *value_sample = generated ? "8888/8888" : "888.8 ms";
        float w1 = ImGui::CalcTextSize(value_sample).x + 8.0f * scale;
        float w2 = ImGui::CalcTextSize(TR("max 8888.8 ms", "máx. 8888.8 ms")).x + 8.0f * scale;
        float w3 = ImGui::CalcTextSize(TR("0.1% low 888", "0.1% piores 888")).x + 8.0f * scale;
        ImGui::TableSetupColumn("##c0", ImGuiTableColumnFlags_WidthFixed, w0);
        ImGui::TableSetupColumn("##c1", ImGuiTableColumnFlags_WidthFixed, w1);
        ImGui::TableSetupColumn("##c2", ImGuiTableColumnFlags_WidthFixed, w2);
        ImGui::TableSetupColumn("##c3", ImGuiTableColumnFlags_WidthFixed, w3);

        perf_label_str("GPU", gpu_c);
        perf_cell_fmt("%.0f%%", s.gpu_pct);
        perf_cell_heat(s.gpu_temp_c);
        perf_cell_fmt("%.0f W", s.gpu_power_w);

        perf_label_str("VRAM", gpu_c);
        perf_cell_fmt("%.1f GB", perf_gb(s.vram_used_mb));
        perf_cell_fmt("/ %.1f GB", perf_gb(s.vram_total_mb));
        perf_cell_fmt("%.0f MHz", s.gpu_clock_mhz);

        perf_label_str("CPU", cpu_c);
        perf_cell_fmt("%.0f%%", s.cpu_total_pct);
        perf_cell_heat(s.cpu_temp_c);
        perf_cell_fmt(TR("game %.0f%%", "jogo %.0f%%"), s.cpu_game_pct);

        perf_label_str("RAM", ram_c);
        perf_cell_fmt("%.1f GB", perf_gb(s.ram_used_mb));
        perf_cell_fmt("/ %.1f GB", perf_gb(s.ram_total_mb));
        perf_cell_fmt(TR("game %.1f GB", "jogo %.1f GB"), perf_gb(s.ram_game_mb));

        ImGui::TableNextRow(ImGuiTableRowFlags_None, 6.0f * scale);

        float cur_fps = s.fps > 0 ? s.fps : ImGui::GetIO().Framerate;
        float cur_ms = s.frame_ms_avg > 0 ? s.frame_ms_avg : (cur_fps > 0 ? 1000.0f / cur_fps : 16.6f);
        perf_label_str("FPS", fps_c);
        if (generated) {
            char rate[32];
            snprintf(rate, sizeof rate, "%u/%.0f", presented, cur_fps);
            ImGui::TableNextColumn();
            perf_right_str(rate, false);
        } else {
            perf_cell_fmt("%.0f", cur_fps);
        }
        perf_cell_fmt(TR("1%% low %.0f", "1%% piores %.0f"), s.low1_fps);
        perf_cell_fmt(TR("0.1%% low %.0f", "0.1%% piores %.0f"), s.low01_fps);

        perf_label_str(TR("Frame", "Quadro"), fps_c);
        perf_cell_fmt("%.1f ms", cur_ms);
        perf_cell_fmt(TR("max %.1f ms", "máx. %.1f ms"), s.frame_ms_max > 0 ? s.frame_ms_max : cur_ms);
        ImGui::TableNextColumn();
        ImGui::EndTable();
    }

    float top = s.frame_ms_max > 50.0f ? s.frame_ms_max : 50.0f;
    ImGuiWindow *win = ImGui::GetCurrentWindow();
    float max_x = win->DC.CursorMaxPos.x;
    ImGui::PlotLines("##ft", s.frame_ms, PERF_HISTORY, 0, nullptr, 0.0f, top, ImVec2(-FLT_MIN, 48.0f * scale));
    win->DC.CursorMaxPos.x = max_x;

    if (ImGui::BeginTable("##perfw", 2, ImGuiTableFlags_SizingFixedFit)) {
        float w1 = fmaxf(ImGui::CalcTextSize("888.88 ms").x, ImGui::CalcTextSize(TR("888.8 per frame", "888.8 por quadro")).x) + 8.0f * scale;
        ImGui::TableSetupColumn("##w0", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("##w1", ImGuiTableColumnFlags_WidthFixed, w1);

        perf_label_str(TR("GPU frame prep", "Preparo de quadro da GPU"), wait_c);
        perf_cell_fmt("%.2f ms", s.replay_ms);
        perf_label_str(TR("GPU busy per frame", "GPU ocupada por quadro"), wait_c);
        perf_cell_fmt("%.2f ms", s.gpu_ms);
        perf_label_str(TR("Pipeline waits", "Esperas de pipeline"), wait_c);
        perf_cell_fmt("%.2f ms", s.pipe_wait_ms);
        perf_label_str(TR("Shader waits", "Esperas de shader"), wait_c);
        perf_cell_fmt("%.2f ms", s.xlate_ms);
        perf_label_str(TR("Texture uploads", "Envios de textura"), wait_c);
        perf_cell_fmt(TR("%.1f per frame", "%.1f por quadro"), s.tex_uploads);
        ImGui::EndTable();
    }

    {
        uint32_t ww = s.win_w ? s.win_w : (uint32_t)display.x, wh = s.win_h ? s.win_h : (uint32_t)display.y;
        uint32_t iw = s.image_w ? s.image_w : ww, ih = s.image_h ? s.image_h : wh;
        uint32_t sw = s.scene_w ? s.scene_w : iw, sh = s.scene_h ? s.scene_h : ih;
        char v[6][64];
        snprintf(v[0], sizeof v[0], "%ux%u", ww, wh);
        snprintf(v[1], sizeof v[1], "%ux%u", iw, ih);
        snprintf(v[2], sizeof v[2], "%ux%u, %.0f%%", sw, sh, ww ? (sw * 100.0 / ww) : 100.0);
        snprintf(v[3], sizeof v[3], "%s",
                 s.scaler == 3 ? "Intel XeSS" :
                 s.scaler == 2 ? "AMD FSR 1" :
                 s.scaler == 4 ? TR("downscale", "redução") :
                 s.scaler == 1 ? TR("bilinear", "bilinear") : TR("none (1:1)", "nenhuma (1:1)"));
        snprintf(v[4], sizeof v[4], "%s", g_settings.fps60 ? "60 FPS" : "30 FPS");
        snprintf(v[5], sizeof v[5], "%s", g_settings.present_fifo ? "VSync" : TR("Low latency", "Baixa latência"));

        const char *labels[6] = {
            TR("Window", "Janela"),
            TR("Game image", "Imagem do jogo"),
            TR("3D scene", "Cena 3D"),
            TR("Scaling", "Escala"),
            TR("Frame limit", "Limite de quadros"),
            TR("Presentation", "Apresentação")
        };
        if (ImGui::BeginTable("##perfp", 2, ImGuiTableFlags_SizingFixedFit)) {
            float vw = 0;
            for (int i = 0; i < 6; i++) vw = fmaxf(vw, ImGui::CalcTextSize(v[i]).x);
            ImGui::TableSetupColumn("##p0", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("##p1", ImGuiTableColumnFlags_WidthFixed, vw + 8.0f * scale);
            for (int i = 0; i < 6; i++) {
                perf_label_str(labels[i], pic_c);
                ImGui::TableNextColumn();
                perf_right_str(v[i], false);
            }
            ImGui::EndTable();
        }
    }

    if (s.gpu_name[0]) ImGui::TextDisabled("%s", s.gpu_name);
    if (s.cpu_name[0]) ImGui::TextDisabled("%s", s.cpu_name);
    g_perf_bottom = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
    ImGui::End();
    ImGui::PopFont();
}

static void perfmon_draw(const ImVec2 &display, float scale) {
    // (Show FPS is the overlay's mode, from the menus, the ini or F10; the full one starts its sampler here)
    if (g_settings.show_fps != perfmon_get_mode()) perfmon_mode(g_settings.show_fps);
    int mode = perfmon_get_mode();
    g_perf_bottom = 0;
    if (!mode) return;
    if (mode == 3) return perfmon_advanced(display, scale);

    const float k = fmaxf(scale, 0.65f);  // (smaller than this and the words can't be read)
    const float margin = 12.0f * k;
    const ImU32 white = IM_COL32(255, 255, 255, 240), dim = IM_COL32(170, 180, 200, 235), back = IM_COL32(10, 15, 27, 195);
    ImDrawList *dl = g_open.load() ? ImGui::GetBackgroundDrawList() : ImGui::GetForegroundDrawList();

    if (mode == 1) {  // just the frame rate, in a pill in the top right corner
        char buf[64];
        fps_pill_text(buf, sizeof buf);
        const float size = 30.0f * k, pad = 11.0f * k;
        const float w = perf_w(g_menu_font_big, size, buf) + pad * 2;
        const ImVec2 p(display.x - margin - w, margin);
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + size), back, size / 2);
        perf_text(dl, g_menu_font_big, size, p.x + pad, p.y, white, buf);
        g_perf_bottom = p.y + size;
        return;
    }

    // Detailed: the frame rate and its lows, the frame times' graph, GPU / CPU and memory, the resolution
    PerfStats s;
    perfmon_snapshot(&s);
    const ImU32 gpu_c = IM_COL32(140, 212, 79, 255), cpu_c = IM_COL32(86, 180, 233, 255),
                ram_c = IM_COL32(214, 138, 196, 255), line_c = IM_COL32(155, 123, 255, 255);
    const float big = 46.0f * k, row = 28.0f * k, small = 26.0f * k, gap = 10.0f * k, pad = 11.0f * k,
                graph_h = 30.0f * k;

    float cur_fps = s.fps > 0 ? s.fps : ImGui::GetIO().Framerate;
    float cur_ms = s.frame_ms_avg > 0 ? s.frame_ms_avg : (cur_fps > 0 ? 1000.0f / cur_fps : 16.6f);
    float max_ms = s.frame_ms_max > 0 ? s.frame_ms_max : cur_ms;
    unsigned generated;
    unsigned presented = vk_present_fps(&generated);
    char fps[32], ms[32];
    if (generated) snprintf(fps, sizeof fps, "%u/%.0f", presented, cur_fps);  // (on screen / drawn by the game)
    else snprintf(fps, sizeof fps, "%.0f", cur_fps);
    snprintf(ms, sizeof ms, "%.1f ms", cur_ms);

    char low1[48], low01[48], worst[48], lows[160];
    perf_value(low1, sizeof low1, TR("1%% low %.0f", "1%% piores %.0f"), s.low1_fps);
    perf_value(low01, sizeof low01, TR("0.1%% low %.0f", "0.1%% piores %.0f"), s.low01_fps);
    snprintf(worst, sizeof worst, TR("max %.1f ms", "máx. %.1f ms"), max_ms);
    snprintf(lows, sizeof lows, "%s   %s   %s", low1, low01, worst);

    // up to two rows: a processor with its load and heat, and the memory next to it. Only what was measured is shown:
    // Windows and Linux sample them (perfmon.c; no load for an Intel GPU on Linux, nothing on macOS), and dashes only
    // take room
    const char *name[2] = {"GPU", "CPU"}, *mem_name[2] = {"VRAM", "RAM"};
    const ImU32 name_c[2] = {gpu_c, cpu_c}, mem_c[2] = {gpu_c, ram_c};
    char load[2][16], mem[2][32];
    const float pct[2] = {s.gpu_pct, s.cpu_total_pct}, temp[2] = {s.gpu_temp_c, s.cpu_temp_c};
    const float used[2] = {perf_gb(s.vram_used_mb), perf_gb(s.ram_used_mb)};
    const float total[2] = {perf_gb(s.vram_total_mb), perf_gb(s.ram_total_mb)};
    for (int i = 0; i < 2; i++) {
        perf_value(load[i], sizeof load[i], "%.0f%%", pct[i]);
        if (used[i] < 0) snprintf(mem[i], sizeof mem[i], "-");
        else if (total[i] < 0) snprintf(mem[i], sizeof mem[i], "%.1f GB", used[i]);
        else snprintf(mem[i], sizeof mem[i], "%.1f / %.0f GB", used[i], total[i]);
    }
    const bool has_load = pct[0] >= 0 || pct[1] >= 0, has_heat = temp[0] >= 0 || temp[1] >= 0, proc = has_load || has_heat;
    const bool shown[2] = {pct[0] >= 0 || temp[0] >= 0 || used[0] >= 0, pct[1] >= 0 || temp[1] >= 0 || used[1] >= 0};

    char res[128];
    {
        uint32_t ww = s.win_w ? s.win_w : (uint32_t)display.x, wh = s.win_h ? s.win_h : (uint32_t)display.y;
        uint32_t iw = s.image_w ? s.image_w : ww, ih = s.image_h ? s.image_h : wh;
        uint32_t sw = s.scene_w ? s.scene_w : iw, sh = s.scene_h ? s.scene_h : ih;
        const char *scaler = s.scaler == 3 ? "XeSS" : s.scaler == 2 ? "FSR 1" : NULL;
        int n = sw == ww && sh == wh ? snprintf(res, sizeof res, "3D %u×%u", sw, sh)
                                     : snprintf(res, sizeof res, "3D %u×%u » %u×%u", sw, sh, ww, wh);
        if (scaler && n > 0 && n < (int)sizeof res) snprintf(res + n, sizeof res - n, "   %s", scaler);
    }

    // columns as wide as their longest likely text, so the panel doesn't twitch as the numbers change
    const float c_name = fmaxf(perf_w(g_menu_font_big, row, "GPU"), perf_w(g_menu_font_big, row, "CPU")) + gap;
    const float c_load = perf_w(g_menu_font, row, "100%");
    const float c_heat = perf_w(g_menu_font, row, "100 C") + gap;
    const float c_mname = perf_w(g_menu_font_big, row, "VRAM") + gap;
    const float c_mem = perf_w(g_menu_font, row, "88.8 / 88 GB");
    const float table = (proc ? c_name + (has_load ? c_load : 0) + (has_heat ? c_heat : 0) + gap : 0) + c_mname + c_mem;
    float inner = fmaxf(table, perf_w(g_menu_font, small, lows));
    inner = fmaxf(inner, perf_w(g_menu_font, small, res));

    const float w = inner + pad * 2,
                h = pad * 2 + big * 0.8f + small + 4 * k + graph_h + 4 * k + row * (shown[0] + shown[1]) + small;
    const ImVec2 p(display.x - margin - w, margin);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), back, 10.0f * k);
    const float x = p.x + pad, right = p.x + w - pad;
    float y = p.y + pad - big * 0.1f;  // (the big number's line has air above and below it)

    perf_text(dl, g_menu_font_big, big, x, y, white, fps);
    const float fps_w = perf_w(g_menu_font_big, big, fps);
    const float low_y = y + (big - row) * 0.72f;  // (on the big number's baseline)
    perf_text(dl, g_menu_font, row, x + fps_w + 6.0f * k, low_y, dim, "FPS");
    perf_text(dl, g_menu_font, row, right - perf_w(g_menu_font, row, ms), low_y, white, ms);
    y += big * 0.9f;
    perf_text(dl, g_menu_font, small, x, y, dim, lows);
    y += small + 4 * k;

    {
        const float top = max_ms > 50.0f ? max_ms : 50.0f;
        ImVec2 pts[PERF_HISTORY];
        for (int i = 0; i < PERF_HISTORY; i++) {
            const float v = fminf(fmaxf(s.frame_ms[i], 0.0f), top);
            pts[i] = ImVec2(x + inner * i / (PERF_HISTORY - 1), y + graph_h - graph_h * v / top);
        }
        dl->AddLine(ImVec2(x, y + graph_h), ImVec2(right, y + graph_h), IM_COL32(255, 255, 255, 30), 1.0f);
        dl->AddPolyline(pts, PERF_HISTORY, line_c, 0, fmaxf(1.0f, 1.5f * k));
    }
    y += graph_h + 4 * k;

    for (int i = 0; i < 2; i++) {
        if (!shown[i]) continue;
        if (proc) {
            float cx = x;
            perf_text(dl, g_menu_font_big, row, cx, y, name_c[i], name[i]);
            cx += c_name;
            if (has_load) {
                cx += c_load;
                perf_text(dl, g_menu_font, row, cx - perf_w(g_menu_font, row, load[i]), y, white, load[i]);
            }
            if (has_heat) perf_heat(dl, row, cx + c_heat, y, white, temp[i]);
        }
        if (used[i] >= 0) {
            perf_text(dl, g_menu_font_big, row, proc ? right - c_mem - c_mname : x, y, mem_c[i], mem_name[i]);
            perf_text(dl, g_menu_font, row, right - perf_w(g_menu_font, row, mem[i]), y, white, mem[i]);
        }
        y += row;
    }
    perf_text(dl, g_menu_font, small, x, y, dim, res);
    g_perf_bottom = p.y + h;
}

// The Nuzlocke mode's mark (sv_nuzlocke_mark.h): white, its opacity from nuzlocke_mark_image.h (made from docs/nuzlocke/watermark.png).
// Textures have no smaller levels here, and thin lines shrunk by more than two flicker away: halved until it is less than
// twice the size asked for. Each size made is kept (three at the most), so a frame only draws one picture
static void nuzlocke_mark_draw(const ImVec2 &display) {
    static struct { bool tried; ImTextureID tex; } made[3];  // 128, 64, 32
    float x, y, s;
    nuzlocke_mark_place(g_picture_rect, display.x, display.y, &x, &y, &s);
    int n = NUZLOCKE_MARK_SIZE, k = 0;
    while (k < 2 && n / 2 >= s) n /= 2, k++;
    if (!made[k].tried) {
        made[k].tried = true;
        std::vector<uint8_t> px((size_t)n * n * 4, 255);
        const int f = 1 << k;
        for (int i = 0; i < n * n; i++) {
            int sum = 0;
            for (int j = 0; j < f * f; j++) sum += kNuzlockeMark[(i / n * f + j / f) * NUZLOCKE_MARK_SIZE + i % n * f + j % f];
            px[(size_t)i * 4 + 3] = (uint8_t)((sum + f * f / 2) / (f * f));
        }
#ifdef RT_METAL
        id<MTLDevice> dev = (__bridge id<MTLDevice>)ui_metal_device();
        MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:n height:n mipmapped:NO];
        id<MTLTexture> t = [dev newTextureWithDescriptor:td];
        [t replaceRegion:MTLRegionMake2D(0, 0, n, n) mipmapLevel:0 withBytes:px.data() bytesPerRow:n * 4];
        made[k].tex = (ImTextureID)(__bridge_retained void *)t;
#else
        made[k].tex = (ImTextureID)vk_imgui_texture_rgba(px.data(), n, n);
#endif
    }
    if (made[k].tex)
        ImGui::GetBackgroundDrawList()->AddImage(made[k].tex, ImVec2(x, y), ImVec2(x + s, y + s), ImVec2(0, 0), ImVec2(1, 1),
                                                 IM_COL32(255, 255, 255, (int)(NUZLOCKE_MARK_ALPHA * 255 + 0.5f)));
}

// It slides in from the right and fades away; the ✨ sign before the words
// (three four-pointed sparkles, drawn: the fonts have no emoji)
static void sparkle(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {
    const float t = r * 0.24f;  // (the waist)
    const ImVec2 p[8] = {{c.x, c.y - r}, {c.x + t, c.y - t}, {c.x + r, c.y}, {c.x + t, c.y + t},
                         {c.x, c.y + r}, {c.x - t, c.y + t}, {c.x - r, c.y}, {c.x - t, c.y - t}};
    dl->AddConcavePolyFilled(p, 8, col);
}
static void shiny_draw(const ImVec2 &display, float scale) {
    char text[sizeof g_shiny_text];
    pthread_mutex_lock(&q_lock);
    memcpy(text, g_shiny_text, sizeof text);
    pthread_mutex_unlock(&q_lock);
    const uint64_t now = SDL_GetTicks(), from = g_shiny_from.load(), until = g_shiny_until.load();
    if (now >= until) return;
    float in = fminf((now - from) / 250.0f, 1.0f), a = fminf((until - now) / 300.0f, 1.0f);
    in = 1.0f - (1.0f - in) * (1.0f - in);  // (eases into place)
    ImFont *font = ImGui::GetFont();
    const float size = ImGui::GetFontSize() * 0.85f, pad = 9 * scale, star = size * 0.7f;
    const ImVec2 ts = font->CalcTextSizeA(size, FLT_MAX, display.x * 0.4f, text);
    const float w = pad * 3 + star * 2 + ts.x, h = pad * 2 + fmaxf(ts.y, star * 2);
    float y = 12 * scale;
    if (g_perf_bottom > 0) y = g_perf_bottom + 8 * scale;  // (under the FPS counter)
    const float x = display.x - (w + 12 * scale) * in;
    ImDrawList *dl = ImGui::GetForegroundDrawList();
    const int alpha = (int)(255 * a);
    dl->AddRectFilled(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(16, 22, 36, alpha * 225 / 255), h / 2);
    dl->AddRect(ImVec2(x, y), ImVec2(x + w, y + h), IM_COL32(255, 210, 74, alpha), h / 2, 0, 2 * scale);
    const ImVec2 c(x + pad + star, y + h / 2);
    const ImU32 gold = IM_COL32(255, 214, 80, alpha);
    sparkle(dl, ImVec2(c.x + star * 0.22f, c.y + star * 0.12f), star * 0.78f, gold);
    sparkle(dl, ImVec2(c.x - star * 0.62f, c.y - star * 0.5f), star * 0.42f, gold);
    sparkle(dl, ImVec2(c.x - star * 0.55f, c.y + star * 0.62f), star * 0.3f, gold);
    dl->AddText(font, size, ImVec2(x + pad * 2 + star * 2, y + (h - ts.y) / 2), IM_COL32(255, 255, 255, alpha), text, nullptr,
                display.x * 0.4f);
}

// Whether menu_render draws anything: the menu, the keyboard, an overlay (FPS, inventory, tracker, chaos, race, a
// pickup card).
static bool render_needed(bool open, bool kbd, bool inv, bool trk, bool trkd, bool chaos, bool race, bool flyin) {
    return open || kbd || g_settings.show_fps || perfmon_get_mode() || inv || trk || trkd || chaos || race || flyin;
}

#ifdef RT_METAL
void menu_render(id<MTLDevice> dev, id<MTLCommandBuffer> cb, id<MTLTexture> target) {
    const double tw = target.width, th = target.height;
#else
// Reuse only the last completed overlay between real frames. Never poll events or advance ImGui twice.
static bool overlay_drawn;
extern "C" void menu_repeat_overlay(void *cmd) {
    if (!overlay_drawn || !g_inited || g_open.load()) return;
    ImGui::SetCurrentContext(g_ctx);
    ImDrawData *dd = ImGui::GetDrawData();
    if (!dd || !dd->Valid) return;
    void *oc = vk_overlay_begin(cmd);
    ImGui_ImplVulkan_RenderDrawData(dd, (VkCommandBuffer)oc);
    vk_overlay_end(cmd, oc);
}
void menu_render(void *cmd, uint32_t target_w, uint32_t target_h) {
    overlay_drawn = false;
    const double tw = target_w, th = target_h;
#endif
    bool open = g_open.load();
    bool inv = !open && inventory_overlay_wanted();
    bool trk = !open && tracker_overlay_wanted();
    bool trkd = !open && tracker_dungeon_wanted();
    bool chaos = !open && chaos_overlay_wanted();
    bool kbd = g_kbd.load() == 1;
    bool nuz = !open && rt_sv_nuzlocke_screen();
    bool pro = !open && !nuz && rt_sv_prologue_screen();
    bool notice = SDL_GetTicks() < g_notice_until.load();  // (menu_notice: a line at the bottom for a few seconds)
    const bool shiny = SDL_GetTicks() < g_shiny_until.load();  // (menu_shiny_notice)
    bool race = race_overlay_wanted();  // (run timer, race seed hash: race_overlay.mm)
    bool flyin = pickup_flyin_wanted() && !open;  // (a silent pickup's card)
    const bool mark = !open && !kbd && !nuz && !pro && rt_sv_nuzlocke_mark_wanted();  // (the Nuzlocke mode's, in the corner)
    const int ff = open ? 1 : ff_factor();  // (fast forward held: its mark in the corner)
    if (!render_needed(open, kbd, inv, trk, trkd, chaos, race, flyin) && !notice && !shiny && !nuz && !pro && !mark && ff <= 1) {
        if (g_inited) { pthread_mutex_lock(&q_lock); q_events.clear(); pthread_mutex_unlock(&q_lock); }
        g_ov_same = 0;  // (shown again: built afresh first)
        return;
    }
#ifdef RT_METAL
    if (!g_inited) init(dev);
#else
    if (!g_inited) init();
#endif
    ImGui::SetCurrentContext(g_ctx);
    static bool font_open_before;  // (the game's font may still be in the making at boot: looked for as the menu opens)
    const bool font_made = g_open.load() && !font_open_before && !g_fonts_game && !getenv("LARECOMP_MENU_FONT") && game_font_there();
    if (g_open.load() && !font_open_before) opt_input_device(g_last_pad.load());  // (what opened it)
    font_open_before = g_open.load();
    if (font_made || g_fonts_lang != settings_ui_language()) {  // (the language: changed on the start screen, back there from a game: the menu outlives it)
        fonts_load();
        g_ov_same = 0;
#ifdef RT_METAL
        ImGui_ImplMetal_DestroyFontsTexture();
        ImGui_ImplMetal_CreateFontsTexture(dev);
#else
        vk_imgui_fonts_refresh();
#endif
    }
    ImGuiIO &io = ImGui::GetIO();
    io.DisplaySize = ImVec2((float)tw, (float)th);
    io.DisplayFramebufferScale = ImVec2(1, 1);
    static double last;
    double now = SDL_GetTicks() / 1000.0;
    io.DeltaTime = last > 0 && now > last ? (float)(now - last) : 1.0f / 60;
    last = now;
    if (g_ov_cache < 0) g_ov_cache = !getenv("LARECOMP_OVERLAY_CACHE") || atoi(getenv("LARECOMP_OVERLAY_CACHE")) != 0;
    char key[sizeof g_ov_key];
    key[0] = 0;
    if (g_ov_cache) {
        char rk[64];
        // (only the FPS counter, the run timer and the Nuzlocke mark; no line of text up - it isn't in the key, and one that came
        // with the counter on was never seen; input only reaches ImGui while the menu or the name entry is up)
        // (the setting, not the overlay's mode: perfmon_draw is what follows F10, and a reused frame doesn't run it)
        if (!open && !kbd && !nuz && !pro && !notice && !shiny && !inv && !trk && !trkd && !chaos && !flyin && g_settings.show_fps < 2 && race_overlay_key(rk, sizeof rk)) {
            pthread_mutex_lock(&q_lock);
            bool events = !q_events.empty();
            pthread_mutex_unlock(&q_lock);
            char pill[64] = "";
            if (g_settings.show_fps) fps_pill_text(pill, sizeof pill);
            if (!events) {
                char mk[48] = "-";  // (the mark never changes but with the picture's place)
                if (mark) snprintf(mk, sizeof mk, "%.0f %.0f %.0f", g_picture_rect[0], g_picture_rect[1] + g_picture_rect[3], g_picture_rect[3]);
                snprintf(key, sizeof key, "%.0fx%.0f %d %s | %s | %s", tw, th, ff, mk, pill, rk);
            }
        }
        ImDrawData *dd = ImGui::GetDrawData();
        if (key[0] && g_ov_same >= 3 && !strcmp(key, g_ov_key) && dd && dd->Valid) {
            g_text_busy = false;  // (the menu is closed)
#ifdef RT_METAL
            MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture = target;
            rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            ImGui_ImplMetal_NewFrame(rp);  // (the backend's target description only)
            id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
            ImGui_ImplMetal_RenderDrawData(dd, cb, enc);
            [enc endEncoding];
#else
            overlay_drawn = true;
            void *oc = vk_overlay_begin(cmd);  // (as below)
            ImGui_ImplVulkan_RenderDrawData(dd, (VkCommandBuffer)oc);
            vk_overlay_end(cmd, oc);
#endif
            return;
        }
        if (key[0] && !strcmp(key, g_ov_key)) g_ov_same++;
        else { memcpy(g_ov_key, key, sizeof key); g_ov_same = key[0] ? 1 : 0; }
    }
    drain_events(io);
    // fonts are built at 34/56 px for a ~1080 px tall output; scale to the window
    float scale = (float)(th / 1080.0);
    if (scale < 0.45f) scale = 0.45f;
    io.FontGlobalScale = scale;

#ifdef RT_METAL
    MTLRenderPassDescriptor *rp = [MTLRenderPassDescriptor renderPassDescriptor];
    rp.colorAttachments[0].texture = target;
    rp.colorAttachments[0].loadAction = MTLLoadActionLoad;
    rp.colorAttachments[0].storeAction = MTLStoreActionStore;
#endif
    // spacing/rounding follow the output size too (style tuned for 1080 p)
    static ImGuiStyle base;
    static float style_scale = -1;
    if (style_scale < 0) base = ImGui::GetStyle();
    if (fabsf(style_scale - scale) > 0.01f) {
        ImGui::GetStyle() = base;
        ImGui::GetStyle().ScaleAllSizes(scale);
        style_scale = scale;
    }
#ifdef RT_METAL
    ImGui_ImplMetal_NewFrame(rp);
#else
    ImGui_ImplVulkan_NewFrame();
#endif
    ImGui::NewFrame();
    // (holding X - Nintendo's Y, Square - is ImGui's own window switcher, a list of "(Untitled)" over the page: the button
    // is claimed every frame, ahead of the press. A row's "?" takes it from here, option_rows.mm tip_key)
    ImGui::SetKeyOwner(ImGuiKey_GamepadFaceLeft, ImHashStr("##no-window-switcher"), ImGuiInputFlags_LockUntilRelease);

    if (mark) nuzlocke_mark_draw(io.DisplaySize);
    perfmon_draw(io.DisplaySize, scale);
    if (shiny) shiny_draw(io.DisplaySize, scale);

    if (ff > 1) {  // fast forward: two triangles and the speed, top left (drawn: the font has no such sign)
        ImDrawList *dl = ImGui::GetForegroundDrawList();
        char t[8];
        snprintf(t, sizeof t, "%dx", ff);
        ImVec2 ts = ImGui::CalcTextSize(t);
        float p = 6 * scale, h = ts.y * 0.6f, w = h * 0.85f, x = 12 * scale, y = 12 * scale, cy = y + p + ts.y / 2;
        dl->AddRectFilled(ImVec2(x, y), ImVec2(x + p * 4 + w * 2 + ts.x, y + p * 2 + ts.y), IM_COL32(0, 0, 0, 150), 6 * scale);
        for (int i = 0; i < 2; i++) {
            float l = x + p * 1.5f + w * i;
            dl->AddTriangleFilled(ImVec2(l, cy - h / 2), ImVec2(l + w, cy), ImVec2(l, cy + h / 2), IM_COL32_WHITE);
        }
        dl->AddText(ImVec2(x + p * 2.5f + w * 2, y + p), IM_COL32_WHITE, t);
    }

    if (notice) {  // menu_notice: a line at the bottom for a few seconds
        char text[sizeof g_notice_text];
        pthread_mutex_lock(&q_lock);
        memcpy(text, g_notice_text, sizeof text);
        pthread_mutex_unlock(&q_lock);
        ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - 40 * scale), 0, ImVec2(0.5f, 1));
        ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(io.DisplaySize.x * 0.8f, FLT_MAX));
        ImGui::SetNextWindowBgAlpha(0.8f);
        ImGui::Begin("##notice", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                           ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing);
        ImGui::PushTextWrapPos(io.DisplaySize.x * 0.75f);
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::End();
    }

    if (race) race_overlay_draw(io.DisplaySize, g_menu_font_big, scale);
    if (flyin) pickup_flyin_draw(io.DisplaySize, g_font_big ? g_font_big : ImGui::GetFont(), scale);
    if (trk) tracker_overlay_draw(io.DisplaySize, g_font_big ? g_font_big : ImGui::GetFont());
    if (chaos) chaos_overlay_draw(io.DisplaySize, g_font_big ? g_font_big : ImGui::GetFont());
    if (trkd) tracker_dungeon_draw(io.DisplaySize, g_font_big ? g_font_big : ImGui::GetFont());
    if (inv) {
        inventory_overlay_draw(io.DisplaySize, g_font_big ? g_font_big : ImGui::GetFont());
    }

    if (open) {
        // Where the player left it (dragged by any empty part, sized by its edges or corner), kept as fractions of the
        // screen so another resolution keeps it in place; by default centred with all the height. Minimized (the button by
        // the X, or Y / V): a small one at the right with the current tab alone, to see the game; its place is kept
        // while the app runs. The game behind is not dimmed: what an option changes shows as it is
        static ImVec2 s_screen, s_pos, s_size;
        static bool s_mini, s_shown_mini;
        static float s_mini_rect[4];
        const ImVec2 D = io.DisplaySize;
        if (!ui_text_busy() && (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false) || ImGui::IsKeyPressed(ImGuiKey_V, false)))
            s_mini = !s_mini;
        const ImVec2 least(fminf(D.x, (s_mini ? 460 : 620) * scale), fminf(D.y, (s_mini ? 300 : 420) * scale));
        if (D.x != s_screen.x || D.y != s_screen.y || s_mini != s_shown_mini) {
            const float *r = s_mini ? s_mini_rect : g_settings.menu_rect;
            const bool kept = r[2] > 0 && r[3] > 0;
            s_size.x = fminf(D.x, fmaxf(least.x, kept ? r[2] * D.x : fminf(D.x * 0.92f, (s_mini ? 640 : 1250) * scale)));
            s_size.y = fminf(D.y, fmaxf(least.y, kept ? r[3] * D.y : s_mini ? D.y * 0.62f : D.y - 36 * scale));
            const float free_x = s_mini ? D.x - s_size.x - 18 * scale : (D.x - s_size.x) * 0.5f;
            const float free_y = s_mini ? 18 * scale : (D.y - s_size.y) * 0.5f;
            s_pos.x = fmaxf(0, fminf(D.x - s_size.x, kept ? r[0] * D.x : free_x));
            s_pos.y = fmaxf(0, fminf(D.y - s_size.y, kept ? r[1] * D.y : free_y));
            // (whole points, as ImGui keeps them: a fraction would read as a move and save the default as the player's)
            s_size = ImVec2(floorf(s_size.x), floorf(s_size.y)), s_pos = ImVec2(floorf(s_pos.x), floorf(s_pos.y));
            ImGui::SetNextWindowPos(s_pos, ImGuiCond_Always);
            ImGui::SetNextWindowSize(s_size, ImGuiCond_Always);
            s_screen = D, s_shown_mini = s_mini;
        }
        ImGui::SetNextWindowSizeConstraints(least, D);
        ImGui::Begin("##menu", NULL, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
        {
            ImVec2 pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
            const ImVec2 in(fmaxf(0, fminf(D.x - size.x, pos.x)), fmaxf(0, fminf(D.y - size.y, pos.y)));  // (never lost off screen)
            if (in.x != pos.x || in.y != pos.y) ImGui::SetWindowPos(in), pos = in;
            if (!ImGui::IsMouseDown(0) && (pos.x != s_pos.x || pos.y != s_pos.y || size.x != s_size.x || size.y != s_size.y)) {
                float *r = s_mini ? s_mini_rect : g_settings.menu_rect;
                r[0] = pos.x / D.x, r[1] = pos.y / D.y, r[2] = size.x / D.x, r[3] = size.y / D.y;
                s_pos = pos, s_size = size;
                if (!s_mini) settings_save();
            }
        }
        ImFont *keep_big = g_font_big;  // (the window in the menu's font; header() uses g_font_big)
        g_font_big = g_menu_font_big;
        ImGui::PushFont(g_menu_font);
        // header as on the start screen's Settings: the title, and in the corner minimize and a close X (B / Esc too);
        // minimized, the two sit on the tab's line. ("Title screen" - rt_request_reboot(RT_REBOOT_TITLE) - is to find a
        // new home; user 2026-10-11.)
        const ImVec2 top = ImGui::GetCursorPos();
        const float bx = 44 * scale;
        if (!s_mini) {
            {   // the project's mark (a golden ring with an A), then the title
                float u = ImGui::GetFontSize() * 1.15f / 30;
                ImVec2 o = ImGui::GetCursorScreenPos();
                o.y += ImGui::GetFontSize() * 0.35f;
                auto Q = [&](float x, float y) { return ImVec2(o.x + x * u, o.y + y * u); };
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddCircle(Q(15, 15), 13 * u, IM_COL32(242, 181, 68, 255), 32, 2 * u);
                dl->AddLine(Q(15, 2), Q(15, 28), IM_COL32(242, 181, 68, 255), 1.5f * u);
                dl->AddLine(Q(2, 15), Q(28, 15), IM_COL32(242, 181, 68, 255), 1.5f * u);
                ImVec2 a_pts[] = {Q(9.5f, 22), Q(15, 8), Q(20.5f, 22)};
                dl->AddPolyline(a_pts, 3, IM_COL32(238, 243, 246, 255), 0, 2.2f * u);
                dl->AddLine(Q(11.5f, 17), Q(18.5f, 17), IM_COL32(238, 243, 246, 255), 2.0f * u);
                ImGui::Dummy(ImVec2(32 * u, 1));
                ImGui::SameLine();
            }
            ImGui::PushFont(g_font_big);
            ImGui::TextColored(ImVec4(0.95f, 0.71f, 0.27f, 1), "%s", TR("Settings", "Configurações"));
            ImGui::PopFont();
        }
        const float below = ImGui::GetCursorPosY();  // (under the title)
        {
            const float right = ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x;
            const float row_y = top.y;
            const ImU32 gold = IM_COL32(242, 181, 68, 255), grey = IM_COL32(194, 209, 219, 255);
            const float m = bx * 0.3f;
            // (one of the two: its button, lit under the mouse or the cursor)
            auto corner = [&](const char *id, float x, float w) {
                ImGui::SetCursorPos(ImVec2(x, row_y));
                ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0, 0, 0, 0));
                bool hit = ui_invisible_button(id, ImVec2(w, bx), ImGuiButtonFlags_EnableNav);
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered() || ImGui::IsItemFocused())
                    ImGui::GetWindowDrawList()->AddRectFilled(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                                              IM_COL32(255, 255, 255, 20), 8 * scale);
                return hit;
            };
            ImDrawList *dl = ImGui::GetWindowDrawList();
            {   // close
                if (corner("##close", right - bx, bx)) set_open(false);
                const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
                const ImVec2 p = ImGui::GetItemRectMin();
                const ImU32 col = hot ? gold : grey;
                const float t = (hot ? 3.0f : 2.4f) * scale * 1.5f;
                dl->AddLine(ImVec2(p.x + m, p.y + m), ImVec2(p.x + bx - m, p.y + bx - m), col, t);
                dl->AddLine(ImVec2(p.x + bx - m, p.y + m), ImVec2(p.x + m, p.y + bx - m), col, t);
            }
            {   // minimize / restore (also the controller's top face button, or V)
                if (corner("##mini", right - 2 * bx - 8 * scale, bx)) s_mini = !s_mini;
                const bool hot = ImGui::IsItemHovered() || ImGui::IsItemFocused();
                if (ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", s_mini ? TR("Restore", "Restaurar")
                                                   : TR("Minimize to see the game", "Minimizar para ver o jogo"));
                const ImVec2 p = ImGui::GetItemRectMin();
                const float ix = p.x, t = (hot ? 3.0f : 2.4f) * scale * 1.5f;
                const ImU32 col = hot ? gold : grey;
                if (!s_mini)
                    dl->AddLine(ImVec2(ix + m, p.y + bx - m), ImVec2(ix + bx - m, p.y + bx - m), col, t);
                else
                    dl->AddRect(ImVec2(ix + m, p.y + m), ImVec2(ix + bx - m, p.y + bx - m), col, 2 * scale, 0, t * 0.8f);
            }
        }
        ImGui::SetCursorPos(ImVec2(top.x, s_mini ? top.y : fmaxf(below, top.y + bx)));

        bool any_popup = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId), typing = ui_text_busy();  // (before the
        static bool popup_before;  // (pages run; B / Esc closes a list in ImGui's NewFrame, before any_popup is read)
        opt_dense(true);
        g_tabs_one = s_mini;
        tabs_body(scale, true, NULL);
        g_tabs_one = false;
        opt_dense(false);
        // B with nothing focused-deeper closes the menu (not the Esc / B that ends typing: typing is from the frame
        // before, so it's still true the frame a field lets go)
        if (!any_popup && !popup_before && !typing && !ui_text_busy() && !controls_ui_took_back() && !rando_tab_took_back() &&
            ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
            (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)))
            set_open(false);
        popup_before = ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId);
        ImGui::PopFont();
        g_font_big = keep_big;
        ImGui::End();
        osk_draw(g_font_big, scale);  // (a text field activated with the controller)
    }

    if (nuz) nuzlocke_draw(io, scale);
    if (pro) prologue_draw(io, scale);
    if (kbd) keyboard_draw(io, scale);
    ImGui::Render();
    g_text_busy = open && ui_text_busy();
#ifdef RT_METAL
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rp];
    ImGui_ImplMetal_RenderDrawData(ImGui::GetDrawData(), cb, enc);
    [enc endEncoding];
#else
    // ImGui records its commands itself. Not into cmd, the window image's command buffer, while the recorder thread
    // (record.c) may still be recording it (one thread at a time on a command buffer and its pool: f054d8b, the device
    // loss entering Mabe Village), and without waiting for the recorder to catch up every frame either (a full drain:
    // 20-30 ms a frame on the Steam Deck): into a secondary command buffer of device.c's, which the recorder executes
    // in cmd in order - after the uploads queued above (overlay icons). Decided right here, where the draw data is
    // final, so an overlay turning on during this function can't miss it. (Recorder off: into cmd directly.)
    overlay_drawn = !open && !kbd;
    void *oc = vk_overlay_begin(cmd);
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), (VkCommandBuffer)oc);  // inside the window image's rendering
    vk_overlay_end(cmd, oc);
#endif
}
