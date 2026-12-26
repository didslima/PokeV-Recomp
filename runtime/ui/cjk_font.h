// Chinese glyphs for the start screen and the F1 menu: Noto Sans SC (third_party/fonts/NotoSansSC, shipped), merged into
// their own fonts, which are Latin only. ImGui draws every glyph into one texture beforehand, so only characters that
// can show go in: the translation's (ui_text.c), and those of names seen on the way (cjk_want).
#pragma once
#include "imgui.h"
#include <string>
#include <vector>

enum { CJK_ALL = 1,     // every character of the translation
       CJK_SHORT = 2,   // of its short lines only (headings, buttons: the big sizes)
       CJK_SEEN = 4,    // of the text seen so far (cjk_want)
       CJK_TITLES = 8,  // the same, of the text drawn in the biggest sizes only
       CJK_NAMES = 16 };  // of the save editor's lists (cjk_want_name)
// Into the font added last. The translation's sets are for Chinese only (nothing in the other languages). keep: the glyph
// lists, which must live until the atlas is built. lower: how far down, in sizes (Baloo 2 sits low in its line).
void cjk_merge(ImFontAtlas *atlas, float size, int sets, std::vector<ImVector<ImWchar>> &keep, const std::string &more = "",
               float lower = 0.05f);
// Text about to be drawn with font: its characters that font has no glyph for yet are remembered (set: CJK_SEEN or
// CJK_TITLES); cjk_changed() then says so once (the caller builds its fonts again). One thread only: the start screen's.
void cjk_want(const char *utf8, const ImFont *font, int set = CJK_SEEN);
void cjk_want_name(const char *utf8);
bool cjk_changed(void);
bool cjk_can_draw(const std::string &utf8);  // every character is Latin-1 or in the Chinese font
