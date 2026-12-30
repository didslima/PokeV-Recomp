#include "typography.h"

#include "tokens.h"
#include "../cjk_font.h"
#include "../launcher/infra/utf8_path.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <vector>

extern "C" {
#include "paths.h"
}

namespace ui_design {

namespace {

bool path_exists(const char *p) {
    if (!p || !*p) return false;
    return launcher::utf8_is_regular_file(p);
}

std::string find_font_file(const char *env_key, const char *res_name, const char *dev_rel,
                           const char *const *fallbacks, size_t n_fallbacks) {
    if (env_key) {
        if (const char *env = std::getenv(env_key); env && *env && path_exists(env)) return env;
    }
    char buf[1100];
    if (rt_resource(res_name, dev_rel, buf, sizeof buf) && path_exists(buf)) return buf;
    for (size_t i = 0; i < n_fallbacks; i++) {
        if (fallbacks[i] && path_exists(fallbacks[i])) return fallbacks[i];
    }
    return {};
}

ImFont *load_slot(ImFontAtlas *atlas, const std::string &path, float logical_px, float raster_scale,
                  const ImWchar *ranges, int cjk_sets, std::vector<ImVector<ImWchar>> &keep,
                  const std::string &extra_chars = "") {
    const float px = std::round(logical_px * raster_scale);
    ImFont *f = nullptr;
    if (!path.empty()) {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH = true;
        f = atlas->AddFontFromFileTTF(path.c_str(), px, &cfg, ranges);
    }
    if (!f) {
        ImFontConfig cfg;
        cfg.SizePixels = px;
        f = atlas->AddFontDefault(&cfg);
    }
    if (cjk_sets != 0) {
        cjk_merge(atlas, std::round(px * CJK_SIZE), cjk_sets, keep, extra_chars, 0.0f);
    }
    return f;
}

}  // namespace

void resolve_ui_font_paths(std::string &out_regular, std::string &out_bold) {
    std::string win_reg = "C:/Windows/Fonts/segoeui.ttf";
    std::string win_bold = "C:/Windows/Fonts/segoeuib.ttf";
#ifdef _WIN32
    if (const char *sysroot = std::getenv("SystemRoot"); sysroot && *sysroot) {
        win_reg = std::string(sysroot) + "/Fonts/segoeui.ttf";
        win_bold = std::string(sysroot) + "/Fonts/segoeuib.ttf";
    } else if (const char *windir = std::getenv("WINDIR"); windir && *windir) {
        win_reg = std::string(windir) + "/Fonts/segoeui.ttf";
        win_bold = std::string(windir) + "/Fonts/segoeuib.ttf";
    }
#endif
    const char *const kRegFallbacks[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf",
        "/usr/share/fonts/TTF/DejaVuSans.ttf",
        win_reg.c_str(),
        "/System/Library/Fonts/Helvetica.ttc",
    };
    const char *const kBoldFallbacks[] = {
        "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans-Bold.ttf",
        "/usr/share/fonts/TTF/DejaVuSans-Bold.ttf",
        win_bold.c_str(),
        "/System/Library/Fonts/Helvetica.ttc",
    };

    out_regular = find_font_file("LARECOMP_LAUNCHER_FONT", "DejaVuSans.ttf",
                                 "third_party/fonts/DejaVu/DejaVuSans.ttf",
                                 kRegFallbacks, sizeof(kRegFallbacks) / sizeof(kRegFallbacks[0]));
    out_bold = find_font_file("LARECOMP_LAUNCHER_FONT_BOLD", "DejaVuSans-Bold.ttf",
                              "third_party/fonts/DejaVu/DejaVuSans-Bold.ttf",
                              kBoldFallbacks, sizeof(kBoldFallbacks) / sizeof(kBoldFallbacks[0]));
    if (out_bold.empty()) out_bold = out_regular;
}

bool build_font_set(ImGuiIO &io, float raster_scale, float fb_scale, int ui_lang, FontSet &out) {
    const float rs = std::clamp(raster_scale, 1.0f, 3.0f);
    const float fb = std::clamp(fb_scale, 1.0f, 3.0f);
    std::string reg_path, bold_path;
    resolve_ui_font_paths(reg_path, bold_path);

    // Base Latin-1 + punctuation/arrows used across the launcher and settings menus.
    static const ImWchar kRanges[] = {
        0x0020, 0x00FF,
        0x2013, 0x2014,  // en/em dash
        0x2022, 0x2022,  // bullet
        0x2026, 0x2026,  // ellipsis
        0x2039, 0x203A,  // single guillemets
        0x2190, 0x2193,  // arrows
        0x25B8, 0x25B8,  // small right triangle
        0x2713, 0x2713,  // check mark
        0,
    };

    io.Fonts->Clear();
    io.Fonts->Flags |= ImFontAtlasFlags_NoPowerOfTwoHeight;
    cjk_want("\xe4\xb8\xad\xe6\x96\x87", nullptr);  // "中文" always available in sidebar language switcher
    cjk_changed();
    std::vector<ImVector<ImWchar>> keep;
    // Must reserve up front: cjk_merge stores raw pointers to keep[i].Data inside ImFontConfig::GlyphRanges
    // until io.Fonts->Build() runs; vector reallocation would dangle earlier ranges.
    keep.reserve(32);

    // M4-C4: Include CJK_ALL + CJK_NAMES in bold/heading slots (not just CJK_SHORT <= 30 bytes)
    // so long Chinese headings, status lines, and Pokémon species/nicknames never render as '?'.
    // Note: cjk_merge() is a no-op for CJK_ALL when ui_lang != UI_LANG_ZH, so non-ZH builds pay zero atlas cost.
    out.body = load_slot(io.Fonts, reg_path, TYPE_BODY, rs, kRanges,
                         CJK_ALL | CJK_SEEN | CJK_NAMES, keep);
    out.body_bold = load_slot(io.Fonts, bold_path, TYPE_BODY, rs, kRanges,
                              CJK_ALL | CJK_SEEN | CJK_NAMES, keep);
    out.caption = load_slot(io.Fonts, reg_path, TYPE_CAPTION, rs, kRanges,
                            CJK_ALL | CJK_SEEN | CJK_NAMES, keep);
    out.kicker = load_slot(io.Fonts, bold_path, TYPE_KICKER, rs, kRanges,
                           CJK_ALL | CJK_SEEN, keep);
    out.h2 = load_slot(io.Fonts, bold_path, TYPE_H2, rs, kRanges,
                       CJK_ALL | CJK_SEEN | CJK_NAMES, keep);
    out.h1 = load_slot(io.Fonts, bold_path, TYPE_H1, rs, kRanges,
                       CJK_ALL | CJK_TITLES | CJK_SEEN, keep);
    out.display = load_slot(io.Fonts, bold_path, TYPE_DISPLAY, rs, kRanges,
                            CJK_ALL | CJK_TITLES | CJK_SEEN, keep);

    io.FontDefault = out.body;
    io.FontGlobalScale = 1.0f / fb;

    const bool ok = io.Fonts->Build();
    out.raster_scale = rs;
    out.fb_scale = fb;
    out.ui_lang = ui_lang;
    out.regular_path = reg_path;
    out.bold_path = bold_path;
    return ok;
}

bool font_set_needs_rebuild(const FontSet &fs, float raster_scale, float fb_scale, int ui_lang) {
    if (!fs.body) return true;
    const float rs = std::clamp(raster_scale, 1.0f, 3.0f);
    const float fb = std::clamp(fb_scale, 1.0f, 3.0f);
    if (std::fabs(fs.raster_scale - rs) > 0.05f) return true;
    if (std::fabs(fs.fb_scale - fb) > 0.05f) return true;
    if (fs.ui_lang != ui_lang) return true;
    if (cjk_changed()) return true;
    return false;
}

}  // namespace ui_design
