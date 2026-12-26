#!/usr/bin/env python3
"""The start screen's real fonts (runtime/ui/design/typography.cpp, cjk_font.mm) with Chinese text: a name that is not in
the translation gets its characters once it is asked for, in every size, and the Chinese is as large as the Latin beside it.

  python3 tools/test_cjk_font.py
"""
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import test_launcher_ui as ui  # noqa: E402

SRC = r'''
#undef NDEBUG
#include "design/tokens.h"
#include "design/typography.h"
#include "cjk_font.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
extern "C" {
#include "paths.h"
#include "settings.h"
static int g_lang = UI_LANG_ZH;
int settings_ui_language(void) { return g_lang; }
const char *ui_text_zh(int i) { static const char *t[] = {"\xe6\xb8\xb8\xe7\x8e\xa9"}; return i < 1 ? t[i] : NULL; }  // 游玩
bool rt_resource(const char *, const char *dev, char *out, size_t cap) {
    snprintf(out, cap, "%s/%s", ROOT_DIR, dev);
    FILE *f = fopen(out, "rb");
    if (f) fclose(f);
    return f != NULL;
}
}
int main() {
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    ui_design::FontSet fs;
    const ImWchar known = 0x6E38, name = 0x6B27;  // 游 (the translation's), 欧 (a Pokémon's name only)
    const auto all = [&] { return std::vector<ImFont *>{fs.body, fs.body_bold, fs.caption, fs.kicker, fs.h2, fs.h1, fs.display}; };
    assert(ui_design::build_font_set(io, 1.0f, 1.0f, UI_LANG_ZH, fs));
    for (ImFont *f : all()) assert(f->FindGlyphNoFallback(known) && !f->FindGlyphNoFallback(name));
    assert(!ui_design::font_set_needs_rebuild(fs, 1.0f, 1.0f, UI_LANG_ZH));
    cjk_want("\xe8\xb7\xaf\xe5\x8d\xa1\xe5\x88\xa9\xe6\xac\xa7", nullptr);  // 路卡利欧
    assert(ui_design::font_set_needs_rebuild(fs, 1.0f, 1.0f, UI_LANG_ZH));
    for (int lang : {UI_LANG_ZH, UI_LANG_EN}) {  // (a Chinese name shows in the other languages too)
        g_lang = lang;
        assert(ui_design::build_font_set(io, 2.0f, 1.0f, lang, fs));
        for (ImFont *f : all()) assert(f->FindGlyphNoFallback(name));
    }
    cjk_want("\xe6\xac\xa7", nullptr);  // (asked for every frame: no new atlas every frame)
    assert(!ui_design::font_set_needs_rebuild(fs, 2.0f, 1.0f, UI_LANG_EN));
    // One em is one em in both: a Chinese character is an em wide, DejaVu's line 1.164 of them. And level with the capitals.
    for (ImFont *f : all()) {
        const ImFontGlyph *c = f->FindGlyphNoFallback(name), *h = f->FindGlyphNoFallback('H');
        const float em = f->FontSize / 1.164f;
        assert(std::fabs(c->AdvanceX - em) <= 1.0f);
        assert(std::fabs((c->Y0 + c->Y1) - (h->Y0 + h->Y1)) * 0.5f <= em * 0.06f + 1.0f);
        assert(c->Y0 >= -0.5f && c->Y1 <= f->FontSize + 0.5f);  // (inside the line)
    }
    ImGui::DestroyContext();
    return 0;
}
'''


def main():
    with tempfile.TemporaryDirectory(prefix="pokev-cjk-") as td:
        src, exe = Path(td) / "t.cpp", Path(td) / "t.exe"
        src.write_text(SRC, encoding="utf-8")
        im = ROOT / "third_party/imgui"
        subprocess.run([*ui.find_cxx(), "-std=c++17", "-O1", "-g", f'-DROOT_DIR="{ROOT.as_posix()}"', f"-I{ROOT / 'runtime'}", f"-I{ROOT / 'runtime/ui'}",
                        f"-I{im}", str(src), str(ROOT / "runtime/ui/design/typography.cpp"), "-x", "c++", str(ROOT / "runtime/ui/cjk_font.mm"),
                        *[str(im / f"imgui{x}.cpp") for x in ("", "_draw", "_tables", "_widgets")],
                        *(["-static"] if sys.platform == "win32" else []), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print("ok: the start screen's fonts with Chinese names")


if __name__ == "__main__":
    main()
