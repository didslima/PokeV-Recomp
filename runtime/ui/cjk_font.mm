#include "cjk_font.h"
#include "launcher/infra/utf8_path.h"
#include "imgui_internal.h"  // (ImTextCharFromUtf8)

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <set>

extern "C" {
#include "../paths.h"
#include "../settings.h"
}

namespace {
struct FontFile {
    std::vector<unsigned char> data;
    std::vector<bool> has;  // by character (the basic plane: ImWchar is 16 bits)
    unsigned u16(size_t o) const { return o + 2 <= data.size() ? data[o] << 8 | data[o + 1] : 0; }
    size_t u32(size_t o) const { return (size_t)u16(o) << 16 | u16(o + 2); }
    FontFile() : has(65536) {
        char p[1024];
        FILE *f = rt_resource("NotoSansSC-Medium.otf", "third_party/fonts/NotoSansSC/NotoSansSC-Medium.otf", p, sizeof p) ? launcher::utf8_fopen(p, "rb") : NULL;
        if (!f) { fprintf(stderr, "[ui] NotoSansSC-Medium.otf is missing: no Chinese text\n"); return; }
        unsigned char b[65536];
        for (size_t k; (k = fread(b, 1, sizeof b, f)) > 0;) data.insert(data.end(), b, b + k);
        fclose(f);
        // its character map (cmap, format 4: runs of characters)
        for (unsigned t = 0, n = u16(4); t < n; t++) {
            size_t r = 12 + t * 16, cmap = u32(r + 8);
            if (r + 16 > data.size() || memcmp(&data[r], "cmap", 4)) continue;
            for (unsigned s = 0, m = u16(cmap + 2); s < m; s++) {
                size_t sub = cmap + u32(cmap + 4 + s * 8 + 4);
                if (u16(sub) != 4) continue;
                unsigned x2 = u16(sub + 6);
                for (unsigned i = 0; i < x2; i += 2) {
                    unsigned end = u16(sub + 14 + i), start = u16(sub + 16 + x2 + i);
                    for (unsigned c = start; c <= end && c < 0xFFFF; c++) has[c] = true;
                }
            }
        }
    }
};
const FontFile &font(void) { static const FontFile f; return f; }

std::set<unsigned> g_seen, g_titles, g_names;
bool g_changed;

// what the start screen's own fonts are loaded with (launcher.mm ranges)
bool latin(unsigned c) {
    return c <= 0xFF || c == 0x2014 || c == 0x2026 || (c >= 0x2039 && c <= 0x203A) || c == 0x2192 || c == 0x2713 || c == 0x25B8;
}
template <class F> void each_char(const char *s, F f) {
    while (*s) {
        if (!(*s & 0x80)) { s++; continue; }
        unsigned c;
        s += ImTextCharFromUtf8(&c, s, NULL);
        f(c);
    }
}
void want(std::set<unsigned> &to, const char *s, const ImFont *in) {
    each_char(s, [&](unsigned c) {
        if (!latin(c) && c < 0xFFFF && !(in && ((ImFont *)in)->FindGlyphNoFallback((ImWchar)c)) && font().has[c] && to.insert(c).second)
            g_changed = true;
    });
}
}  // namespace

void cjk_want(const char *utf8, const ImFont *font, int set) { want(set == CJK_TITLES ? g_titles : g_seen, utf8, font); }
void cjk_want_name(const char *utf8) { want(g_names, utf8, NULL); }
bool cjk_changed(void) { bool c = g_changed; g_changed = false; return c; }
bool cjk_can_draw(const std::string &s) {
    bool ok = !s.empty();
    each_char(s.c_str(), [&](unsigned c) { ok = ok && (latin(c) || (c < 0xFFFF && font().has[c])); });
    return ok;
}

void cjk_merge(ImFontAtlas *atlas, float size, int sets, std::vector<ImVector<ImWchar>> &keep, const std::string &more) {
    ImFontGlyphRangesBuilder b;
    bool any = false;
    auto add = [&](unsigned c) { if (c > 0xFF && c < 0xFFFF && font().has[c]) b.AddChar((ImWchar)c), any = true; };
    if (settings_ui_language() == UI_LANG_ZH) {
        if (sets & (CJK_ALL | CJK_SHORT))
            for (int i = 0; const char *t = ui_text_zh(i); i++)
                if ((sets & CJK_ALL) || strlen(t) <= 30) each_char(t, add);  // (3 bytes a character)
        each_char(more.c_str(), add);
    }
    if (sets & CJK_SEEN) for (unsigned c : g_seen) add(c);
    if (sets & CJK_TITLES) for (unsigned c : g_titles) add(c);
    if (sets & CJK_NAMES) for (unsigned c : g_names) add(c);
    if (!any) return;
    keep.emplace_back();
    b.BuildRanges(&keep.back());
    ImFontConfig cfg;
    cfg.MergeMode = true;
    cfg.FontDataOwnedByAtlas = false;  // (one copy of the file for every size)
    cfg.OversampleH = cfg.OversampleV = 1;
    cfg.GlyphOffset.y = roundf(size * 0.05f);  // (Baloo 2 sits low in its line: level with it)
    const FontFile &f = font();
    atlas->AddFontFromMemoryTTF((void *)f.data.data(), (int)f.data.size(), size, &cfg, keep.back().Data);
}
