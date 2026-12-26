#!/usr/bin/env python3
"""The start screen's layout at Windows display scales, in windows of a FIXED size (1280x720 and 1920x1080 at 100-200%).

Runs the real shell, views, components, translations and icons headless and looks at every item Dear ImGui lays out
(its own test-engine hook, so no list of buttons to keep up to date). Four properties, on every page, in all languages:

1. Scale equivariance: the layout of a WxH window at scale s is s times the layout of a (W/s)x(H/s) window at 100%.
   One dimension left in raw pixels breaks it, and so does a scale that isn't applied at all.
2. Reach: every control lies inside its window's visible width, and is on screen or can be scrolled to, through every
   parent up to the screen.
3. No two controls of a window overlap, and no button is narrower than its text.
4. What the audit of PR #201 found by hand: all sections and the language selector on the sidebar, the Scarlet / Violet
   switcher whole and clickable, Save inside its card with several edits.

The window is never enlarged to make up for the scale: test_launcher_ui.py did that, and passed with Settings and Updates
off the screen.

  python3 tools/test_launcher_dpi.py                the test
  python3 tools/test_launcher_dpi.py --shots DIR    also draws the pages to DIR (PNG, for a look; not compared)
"""
import os
import struct
import subprocess
import sys
import tempfile
import zlib
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_launcher_ui as ui  # noqa: E402  (the stubs, the source list, the compiler probes)

ROOT = Path(__file__).resolve().parent.parent
CELLS = 10  # two window sizes, five scales

HARNESS = r'''
#include "launcher/components/toast_overlay.h"
#include "launcher/infra/window_fit.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <functional>
#include <map>

// ---- every item of the frame
struct Item {
    ImGuiID id;
    std::string label;
    ImRect bb;
    ImGuiWindow *win;
};
static std::vector<Item> g_items;
static bool g_record = false;
struct TextFit { std::string id; float need, have; };
static std::vector<TextFit> g_texts;
void pokev_ui_test_record_text(const char *id, float need, float have) {
    if (g_record) g_texts.push_back({id, need, have});
}
static std::vector<Item> g_badges;  // (drawn, not items: ui::badge reports them)
void pokev_ui_test_record_badge(const char *label, ImVec2 a, ImVec2 b) {
    if (g_record && ImGui::IsRectVisible(a, b)) g_badges.push_back({0, label, ImRect(a, b), ImGui::GetCurrentWindow()});
}
void ImGuiTestEngineHook_ItemAdd(ImGuiContext *ctx, ImGuiID id, const ImRect &bb, const ImGuiLastItemData *) {
    if (g_record && id) g_items.push_back({id, "", bb, ctx->CurrentWindow});
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext *, ImGuiID id, const char *label, ImGuiItemStatusFlags) {
    if (!g_record) return;
    for (size_t i = g_items.size(); i-- > 0;)
        if (g_items[i].id == id) { g_items[i].label = label ? label : ""; return; }
}
void ImGuiTestEngineHook_Log(ImGuiContext *, const char *, ...) {}
const char *ImGuiTestEngine_FindItemDebugLabel(ImGuiContext *, ImGuiID) { return nullptr; }

static int g_fail = 0;
static std::string g_where;
static void fail(const char *fmt, ...) {
    char b[600];
    va_list ap; va_start(ap, fmt); std::vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    if (++g_fail <= 60) std::printf("FAIL %s: %s\n", g_where.c_str(), b);
}

class DpiZa final : public IZaImportClient {
public:
    bool available() const override { return true; }
    ZaImportCallResult query_cheat(const std::string &, const std::string &, const std::string &, const std::string &) override {
        return {0, "state: owned=0 pokedex_known=1 pokedex_complete=0 can_remove=0 caught=10/400", ""};
    }
    ZaImportCallResult mutate_cheats(const std::string &, const std::string &, const std::vector<std::pair<std::string, int>> &,
                                     const std::string &, const std::string &) override { return {0, "ok: applied", ""}; }
    ZaImportCallResult run_pokemon(const std::vector<std::string> &args, const std::string &) override {
        for (const auto &a : args) {
            if (a != "--catalog") continue;
            std::string nats;
            for (int i = 0; i < 25; i++) nats += std::string(i ? "," : "") + "{\"id\":" + std::to_string(i) + ",\"name\":\"Modest\"}";
            return {0, "", "{\"ok\":true,\"moves\":[{\"id\":84,\"name\":\"Thunder Shock\",\"type\":12,\"pp\":30,\"category\":2}],"
                           "\"items\":[{\"id\":1,\"name\":\"Master Ball\"}],\"abilities\":[{\"id\":9,\"name\":\"Static\"}],\"natures\":[" + nats +
                           "],\"types\":[{\"id\":11,\"name\":\"Grass\"},{\"id\":12,\"name\":\"Electric\"}],\"balls\":[{\"id\":4,\"name\":\"Poke Ball\"}]}"};
        }
        std::string mons;
        for (int i = 0; i < 30; i++) {
            mons += std::string(i ? "," : "") + "{\"box\":" + (i < 6 ? "-1" : "0") + ",\"slot\":" + std::to_string(i < 6 ? i : i - 6) +
                    ",\"fingerprint\":\"fp" + std::to_string(i) + "\",\"species\":25,\"form\":0,\"name\":\"Pikachu\",\"nickname\":\"Pikachu\","
                    "\"nicknamed\":false,\"egg\":false,\"level\":50,\"gender\":0,\"shiny\":false,\"nature\":15,\"statNature\":15,\"ability\":9,"
                    "\"abilitySlot\":0,\"abilities\":[{\"slot\":0,\"id\":9},{\"slot\":1,\"id\":9},{\"slot\":2,\"id\":9}],\"ivs\":[31,0,31,31,31,31],"
                    "\"evs\":[0,0,0,252,4,252],\"stats\":[110,54,60,112,71,142],\"baseStats\":[35,55,40,50,50,90],\"moves\":[84,0,0,0],"
                    "\"heldItem\":0,\"teraType\":12,\"teraOriginal\":12,\"teraEditable\":true,\"ball\":4,\"trainer\":\"Ash\",\"trainerId\":1,"
                    "\"maxNickname\":12,\"locked\":false,\"legal\":true,\"issues\":[],\"types\":[12],\"legalMoves\":[84]}";
        }
        return {0, "", "{\"ok\":true,\"boxes\":2,\"slotsPerBox\":30,\"boxNames\":[\"Box 1\",\"Box 2\"],\"pokemon\":[" + mons + "]}"};
    }
};

// ---- a software renderer for --shots (what the real backends draw: the same draw lists and font atlas)
static void write_ppm(const fs::path &path) {
    ImDrawData *dd = ImGui::GetDrawData();
    const int W = (int)dd->DisplaySize.x, H = (int)dd->DisplaySize.y;
    std::vector<float> fb((size_t)W * H * 3, 0.0f);
    unsigned char *px; int tw, th;
    ImGui::GetIO().Fonts->GetTexDataAsAlpha8(&px, &tw, &th);
    for (ImDrawList *cl : dd->CmdLists) for (const ImDrawCmd &c : cl->CmdBuffer) {
        if (c.UserCallback) continue;
        const int cx0 = std::max(0, (int)c.ClipRect.x), cy0 = std::max(0, (int)c.ClipRect.y);
        const int cx1 = std::min(W, (int)c.ClipRect.z), cy1 = std::min(H, (int)c.ClipRect.w);
        for (unsigned i = 0; i + 2 < c.ElemCount; i += 3) {
            const ImDrawVert *v[3];
            for (int j = 0; j < 3; j++) v[j] = &cl->VtxBuffer[c.VtxOffset + cl->IdxBuffer[c.IdxOffset + i + j]];
            const float ax = v[1]->pos.x - v[0]->pos.x, ay = v[1]->pos.y - v[0]->pos.y, bx = v[2]->pos.x - v[0]->pos.x, by = v[2]->pos.y - v[0]->pos.y;
            const float area = ax * by - ay * bx;
            if (std::fabs(area) < 1e-6f) continue;
            const int x0 = std::max(cx0, (int)std::floor(std::min({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x}))), x1 = std::min(cx1, (int)std::ceil(std::max({v[0]->pos.x, v[1]->pos.x, v[2]->pos.x})));
            const int y0 = std::max(cy0, (int)std::floor(std::min({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y}))), y1 = std::min(cy1, (int)std::ceil(std::max({v[0]->pos.y, v[1]->pos.y, v[2]->pos.y})));
            for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
                const float dx = x + 0.5f - v[0]->pos.x, dy = y + 0.5f - v[0]->pos.y;
                const float w1 = (dx * by - dy * bx) / area, w2 = (ax * dy - ay * dx) / area, w0 = 1 - w1 - w2;
                if (w0 < 0 || w1 < 0 || w2 < 0) continue;
                const float u = w0 * v[0]->uv.x + w1 * v[1]->uv.x + w2 * v[2]->uv.x, t = w0 * v[0]->uv.y + w1 * v[1]->uv.y + w2 * v[2]->uv.y;
                const float ta = px[std::clamp((int)(t * th), 0, th - 1) * tw + std::clamp((int)(u * tw), 0, tw - 1)] / 255.0f;
                auto ch = [&](int s) { return (w0 * ((v[0]->col >> s) & 255) + w1 * ((v[1]->col >> s) & 255) + w2 * ((v[2]->col >> s) & 255)) / 255.0f; };
                const float a = ch(24) * ta;
                float *p = &fb[((size_t)y * W + x) * 3];
                for (int q = 0; q < 3; q++) p[q] = p[q] * (1 - a) + ch(q * 8) * a;
            }
        }
    }
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << W << " " << H << "\n255\n";
    for (float v : fb) f.put((char)(int)(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f));
}

// ---- checks
static bool has(const char *s, const char *what) { return std::strstr(s, what) != nullptr; }

// Every control is inside the visible width, and visible or scrollable to, through all its parents.
static void check_reach(const Item &it) {
    ImRect r = it.bb;
    const float tol = 1.5f;
    for (ImGuiWindow *w = it.win; w; w = w->ParentWindow) {
        const ImRect in = w->InnerRect;
        if (r.Min.x < in.Min.x - tol || r.Max.x > in.Max.x + tol)
            { fail("%s runs out of %s: x %.0f-%.0f in %.0f-%.0f", it.label.c_str(), w->Name, r.Min.x, r.Max.x, in.Min.x, in.Max.x); return; }
        const float up = w->Scroll.y, down = w->ScrollMax.y - w->Scroll.y;
        if (r.Min.y < in.Min.y - up - tol || r.Max.y > in.Max.y + down + tol)
            { fail("%s can't be reached in %s: y %.0f-%.0f in %.0f-%.0f, scroll %.0f/%.0f", it.label.c_str(), w->Name, r.Min.y, r.Max.y, in.Min.y, in.Max.y, w->Scroll.y, w->ScrollMax.y); return; }
        const bool off = r.Min.y < in.Min.y - tol || r.Max.y > in.Max.y + tol;
        if (off && (w->Flags & ImGuiWindowFlags_NoScrollWithMouse))
            { fail("%s is off screen and %s doesn't scroll with the wheel", it.label.c_str(), w->Name); return; }
        // scrolled into view it lies somewhere inside this window: that is what the parent has to show
        const float h = std::min(r.GetHeight(), in.GetHeight());
        if (off) { r.Min.y = std::clamp(r.Min.y, in.Min.y, in.Max.y - h); r.Max.y = r.Min.y + h; }
        if (!(w->Flags & ImGuiWindowFlags_ChildWindow)) break;
    }
}

static void check_items() {
    std::vector<const Item *> c;
    // (Dear ImGui hooks the windows and child regions as items too; those overlap what they hold)
    for (const Item &it : g_items)
        if (it.label.rfind("##", 0) == 0 && !has(it.label.c_str(), "/") && !ImGui::FindWindowByName(it.label.c_str())) c.push_back(&it);
    for (const Item *it : c) {
        if (!(it->bb.GetWidth() >= 6.0f && it->bb.GetHeight() >= 6.0f && it->bb.GetWidth() < 1e5f))
            fail("%s has no usable hit area: %.1f x %.1f", it->label.c_str(), it->bb.GetWidth(), it->bb.GetHeight());
        check_reach(*it);
    }
    for (size_t i = 0; i < c.size(); i++) for (size_t j = i + 1; j < c.size(); j++) {
        if (c[i]->win != c[j]->win || c[i]->id == c[j]->id) continue;
        const float ox = std::min(c[i]->bb.Max.x, c[j]->bb.Max.x) - std::max(c[i]->bb.Min.x, c[j]->bb.Min.x);
        const float oy = std::min(c[i]->bb.Max.y, c[j]->bb.Max.y) - std::max(c[i]->bb.Min.y, c[j]->bb.Min.y);
        if (ox > 1.5f && oy > 1.5f) fail("%s and %s overlap by %.0f x %.0f", c[i]->label.c_str(), c[j]->label.c_str(), ox, oy);
    }
    for (const Item &b : g_badges) {
        const ImRect in = b.win->InnerRect;
        if (b.bb.Min.x < in.Min.x - 1.5f || b.bb.Max.x > in.Max.x + 1.5f) fail("the badge \"%s\" runs out of %s", b.label.c_str(), b.win->Name);
        for (const Item *it : c) {
            const float ox = std::min(b.bb.Max.x, it->bb.Max.x) - std::max(b.bb.Min.x, it->bb.Min.x);
            const float oy = std::min(b.bb.Max.y, it->bb.Max.y) - std::max(b.bb.Min.y, it->bb.Min.y);
            // (a whole row that can be clicked holds its badges)
            if (it->win == b.win && ox > 1.5f && oy > 1.5f && !it->bb.Contains(b.bb)) fail("the badge \"%s\" is drawn over %s", b.label.c_str(), it->label.c_str());
        }
    }
    for (const TextFit &t : g_texts) if (t.need > t.have + 1.0f) fail("%s: its text needs %.0f of %.0f px", t.id.c_str(), t.need, t.have);
}

static const Item *find(const char *label, const char *in_window = nullptr) {
    for (const Item &it : g_items) if (it.label == label && (!in_window || has(it.win->Name, in_window))) return &it;
    return nullptr;
}
static bool on_screen(const Item &it) {
    const ImRect v = it.win->ClipRect;  // (already cut by every parent's)
    return it.bb.Min.x >= v.Min.x - 1.5f && it.bb.Max.x <= v.Max.x + 1.5f && it.bb.Min.y >= v.Min.y - 1.5f && it.bb.Max.y <= v.Max.y + 1.5f;
}

int main(int argc, char **argv) {
    assert(argc >= 5);
    const int only = std::atoi(argv[4]);  // which size and scale (one process each, side by side)
    const fs::path tmp = fs::u8path(argv[1]), fonts_dir = fs::u8path(argv[2]);
    const std::string shots = argv[3];
    fs::create_directories(tmp / "logs");
    { std::ofstream(tmp / "logs/play.log") << "[launcher] a line\n"; }

    // Window sizes (render_host.mm): the design size times the scale, never larger than the screen, never too small
    {
        const WindowFit a = launcher_window_fit(1.0f, 1920, 1040);
        assert(a.w == 1280 && a.h == 720 && a.min_w == 640 && a.min_h == 360);
        const WindowFit b = launcher_window_fit(2.0f, 3840, 2080);
        assert(b.w == 2560 && b.h == 1440 && b.min_w == 1280 && b.min_h == 720);
        const WindowFit c = launcher_window_fit(2.0f, 1920, 1040);  // 200% on a full HD laptop
        assert(c.w <= 1920 && c.h <= 1040 && c.w >= c.min_w && c.h >= c.min_h && c.min_w == 1280 && c.min_h == 720);
        const WindowFit d = launcher_window_fit(2.5f, 1280, 680);   // (a minimum never larger than the screen)
        assert(d.min_w <= 1280 && d.min_h <= 680 && d.w >= d.min_w && d.h >= d.min_h);
        const WindowFit e = launcher_window_fit(0.0f, 0, 0);        // (SDL couldn't tell)
        assert(e.w == 1280 && e.h == 720 && e.min_w == 640 && e.min_h == 360);
    }

    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // (as RenderHost: Escape closes the language list)
    io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
    ImGui::GetCurrentContext()->TestEngineHookItems = true;

    // One atlas at 2x, sized with FontGlobalScale: text is then exactly proportional to the scale (rasterised per scale, a
    // glyph's rounded advance would move wrapped lines), which is what lets the layouts be compared.
    ui_design::FontSet fonts{};
    {
        static const ImWchar cjk[] = {0x2000, 0x206f, 0x3000, 0x30ff, 0x4e00, 0x9fff, 0xff00, 0xffef, 0};
        auto add = [&](const char *f, float sz) {
            ImFont *r = io.Fonts->AddFontFromFileTTF((fonts_dir / "DejaVu" / f).u8string().c_str(), sz * 2.0f);
            ImFontConfig m; m.MergeMode = true; m.OversampleH = 1;
            io.Fonts->AddFontFromFileTTF((fonts_dir / "NotoSansSC/NotoSansSC-Medium.otf").u8string().c_str(), sz * 2.0f * ui_design::CJK_SIZE, &m, cjk);
            return r;
        };
        fonts.body = add("DejaVuSans.ttf", ui_design::TYPE_BODY);
        fonts.body_bold = add("DejaVuSans-Bold.ttf", ui_design::TYPE_BODY);
        fonts.display = add("DejaVuSans-Bold.ttf", ui_design::TYPE_DISPLAY);
        fonts.h1 = add("DejaVuSans-Bold.ttf", ui_design::TYPE_H1);
        fonts.h2 = add("DejaVuSans-Bold.ttf", ui_design::TYPE_H2);
        fonts.caption = add("DejaVuSans.ttf", ui_design::TYPE_CAPTION);
        fonts.kicker = add("DejaVuSans-Bold.ttf", ui_design::TYPE_KICKER);
        io.FontDefault = fonts.body;
        unsigned char *px; int w, h;
        io.Fonts->GetTexDataAsAlpha8(&px, &w, &h);
        assert(px && w > 0);
    }

    NullUpdater upd;
    LauncherBackendHooks hooks;
    enum Dlc { INSTALLED, NONE, IN_RYUJINX, ADDING, FAILED };
    Dlc dlc = INSTALLED;
    hooks.dlc_hooks.find_ryujinx_packages = [&](GameSlot) { return std::vector<std::string>(dlc == IN_RYUJINX ? 1 : 0, "/r/a.nsp"); };
    hooks.probe_installation = [&](GameSlot s) {
        GameInstallation i; i.slot = s; i.readiness = GameReadiness::Ready; i.version = "4.0.0"; i.dlc_count = dlc == INSTALLED ? 2 : 0;
        i.has_dlc = i.dlc_count > 0;
        i.build_cache_present = true;
        i.install_dir = "/home/player/.local/share/pokev-recomp/extracted";
        return i;
    };
    hooks.probe_save = [&](GameSlot s) {
        SaveSummary q; q.slot = s; q.exists = q.has_main = true; q.mtime = 1735050000; q.bytes = 4435308;
        q.save_root = "/home/player/save"; q.slot0_path = "save/save_0"; q.has_nuzlocke = true;
        for (int i = 0; i < 4; i++) {
            BackupEntry b; b.name = "backup-20251224-10101" + std::to_string(i); b.path = "x"; b.mtime = 1735050000; b.bytes = 4435308;
            q.backups.push_back(b);
        }
        return q;
    };
    hooks.load_party = [](GameSlot) {
        std::vector<PartyMon> p;
        for (int i = 0; i < 6; i++) { PartyMon m; m.species = 906; m.level = 50 + i; m.shiny = i == 0; m.name = "Sprigatito"; p.push_back(m); }
        return p;
    };
    LauncherController ctrl(std::move(hooks), &upd);
    ctrl.initialize("v0.26.0", tmp.u8string(), "Vulkan", GameSlot::Violet, UI_LANG_EN, false);

    DpiZa za;
    CheatWorkflowDeps cd;
    cd.resolve_save_root = [&](GameSlot) { return tmp.u8string(); };
    cd.file_exists = [](const std::string &) { return true; };
    cd.save_fingerprint = [](const std::string &, const std::string &) { return std::string("1"); };
    cd.create_backup = [](GameSlot, std::string &) { return true; };
    CheatWorkflow cwf(ctrl.jobs(), za, ctrl.notifications(), std::move(cd));
    PokemonWorkflowDeps pd;
    pd.resolve_save_root = [&](GameSlot) { return tmp.u8string(); };
    pd.save_key = [](GameSlot s) { return std::string(slot_key(s)); };
    pd.ui_lang_code = [] { return std::string("en"); };
    pd.now_ms = []() -> uint64_t { return 1000; };  // (a clock that stands still: the debounced legality check never starts)
    PokemonWorkflow pwf(ctrl.jobs(), za, ctrl.notifications(), std::move(pd));
    auto load_pokemon = [&](GameSlot s, int edits) {
        pwf.select_slot(s);
        for (int i = 0; i < 3; i++) { pwf.poll(); ctrl.jobs().wait(PokemonWorkflow::kJobKey); }
        pwf.poll();
        assert(pwf.state().loaded && pwf.state().slot == s);
        pwf.undo_all();
        for (int i = 0; i < edits; i++) { auto v = pwf.state().save.at(-1, i)->v; v.shiny = true; pwf.set_edit({-1, i}, v); }
    };

    views::AppShellCallbacks cb;
    cb.pokemon.workflow = &pwf;
    cb.tools.cheat_workflow = &cwf;
    cb.tools.has_save_for_slot = [](GameSlot) { return true; };
    cb.tools.get_shiny_rate = [](GameSlot) { return 64u; };
    cb.tools.get_mods = [] {
        std::vector<ModEntry> o;
        for (const char *n : {"SampleMod with a rather longer name", "Pokemon Compass", "Third"}) {
            ModEntry m; m.name = n; m.files = 12; m.scarlet_on = false; o.push_back(m);
        }
        return o;
    };
    cb.tools.probe_hd_textures = [] {
        views::HdTexturesSnapshot s; s.have_tool = s.have_game = s.has_progress = true; s.done = s.total = 100; return s;
    };
    cb.tools.probe_nuzlocke = [](GameSlot) {
        NuzlockeSummary n; n.state = NuzlockeState::Active; n.checksum_present = n.checksum_valid = true;
        n.areas.push_back("South Province"); n.dead.push_back({"deadbeef", 10, "Lechonk"}); n.recent_events.push_back({"1735050000", "catch", "Sprigatito"});
        return n;
    };

    struct Page { const char *name; NavSection sec; int sub; int edits; Dlc dlc = INSTALLED; };
    const Page pages[] = {
        {"home", NavSection::Home, 0, 0},
        {"home-nodlc", NavSection::Home, 0, 0, NONE}, {"home-dlcadding", NavSection::Home, 0, 0, ADDING}, {"home-dlcfailed", NavSection::Home, 0, 0, FAILED},
        {"games-ryujinx", NavSection::Games, 0, 0, IN_RYUJINX}, {"games-dlcadding", NavSection::Games, 0, 0, ADDING}, {"games-dlcfailed", NavSection::Games, 0, 0, FAILED},
        {"games", NavSection::Games, 0, 0}, {"saves", NavSection::Games, 1, 0}, {"shared", NavSection::Games, 2, 0},
        {"pokemon", NavSection::Pokemon, 0, 0}, {"pokemon-3edits", NavSection::Pokemon, 0, 3},
        {"enhancements", NavSection::GameplayEnhancements, 0, 0},
        {"mods", NavSection::Tools, 0, 0}, {"cheats", NavSection::Tools, 1, 0}, {"tower", NavSection::Tools, 2, 0},
        {"hd", NavSection::Tools, 3, 0}, {"nuzlocke", NavSection::Tools, 4, 0},
        {"settings", NavSection::Settings, 0, 0},
        {"updates", NavSection::UpdatesDiagnostics, 0, 0}, {"diagnostics", NavSection::UpdatesDiagnostics, 1, 0}, {"about", NavSection::UpdatesDiagnostics, 2, 0},
    };
    auto open_page = [&](const Page &p) {
        dlc = p.dlc;
        ctrl.refresh_all();
        DlcSnapshot &d = ctrl.mutable_state_for_tests().dlc;  // (no tick() here: it stays)
        d = DlcSnapshot{};
        if (dlc == ADDING) d.busy = true, d.progress = 0.42f;
        if (dlc == FAILED) for (DlcSlotState &q : d.slots) {
            q.failed = q.needs_keys = true;
            q.message = "No prod.keys. Put your prod.keys next to the game's files, or choose it here (it comes from your own Switch, with Lockpick_RCM).";
        }
        ctrl.navigate_to(p.sec);
        if (p.sec == NavSection::Games) ctrl.set_games_subtab((GamesSubTab)p.sub);
        if (p.sec == NavSection::Tools) ctrl.set_tools_subtab((ToolsSubTab)p.sub);
        if (p.sec == NavSection::UpdatesDiagnostics) ctrl.set_updates_subtab((UpdatesSubTab)p.sub);
        if (p.sec == NavSection::Pokemon) load_pokemon(GameSlot::Violet, p.edits);
    };
    float cur_scale = 0;
    auto set_scale = [&](float s) {
        if (s != cur_scale) ui_design::apply_imgui_style(ImGui::GetStyle(), s);
        cur_scale = s;
        io.FontGlobalScale = s * 0.5f;
        assert(ui_design::sc(10.0f) == std::round(10.0f * s) && ui_design::scf(3.3f) == 3.3f * s);  // (scf: icons and strokes, no item to see)
    };
    auto frame = [&](float w, float h) {
        g_items.clear(); g_texts.clear(); g_badges.clear();
        begin_headless_frame(w, h);
        g_record = true;
        views::render_app_shell(ctrl, fonts, cb, true);
        g_record = false;
        end_headless_frame();
    };
    auto settle = [&](float w, float h) { for (int f = 0; f < 4; f++) frame(w, h); };  // (auto-sized children take a few)
    auto click = [&](ImVec2 p, float w, float h) {
        io.AddMousePosEvent(p.x, p.y); frame(w, h);
        io.AddMouseButtonEvent(0, true); frame(w, h);
        io.AddMouseButtonEvent(0, false); frame(w, h);
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); settle(w, h);
    };

    // The page from top to bottom, a bit under one window's height at a time, as a player scrolls it: what is off screen
    // isn't submitted (nor are its automatic heights known), so each position is laid out and looked at. Two passes: the
    // first lets every card find its height.
    auto page_window = [&]() -> ImGuiWindow * {
        for (ImGuiWindow *w : ImGui::GetCurrentContext()->Windows)
            if (w->Active && has(w->Name, "##shell_content_") && !has(std::strstr(w->Name, "##shell_content_"), "/")) return w;
        return nullptr;
    };
    // (screens: how many to look at, the last at the page's end; 0 = as many as the page has)
    auto sweep = [&](float w, float h, float s, size_t screens, const std::function<void(int)> &visit) {
        settle(w, h);
        const float step = std::floor(h / s * 0.6f) * s;
        for (int pass = 0; pass < 2; pass++) {
            for (int k = 0; k < 40; k++) {
                ImGuiWindow *pw = page_window();
                if (!pw) { fail("no page"); return; }
                const bool last = screens ? k + 1 >= (int)screens : k * step >= pw->ScrollMax.y;
                const float y = last ? pw->ScrollMax.y : k * step;
                ImGui::SetScrollY(pw, y);
                frame(w, h); frame(w, h);
                if (pass) visit(k);
                if (last) break;
            }
            if (ImGuiWindow *pw = page_window()) ImGui::SetScrollY(pw, 0.0f);
            settle(w, h);
        }
    };

    const struct { float w, h; } sizes[] = {{1280, 720}, {1920, 1080}};
    const float scales[] = {1.0f, 1.25f, 1.5f, 1.75f, 2.0f};
    const struct { int id; const char *name; } langs[] = {{UI_LANG_EN, "en"}, {UI_LANG_PT, "pt"}, {UI_LANG_ES, "es"}, {UI_LANG_ZH, "zh"}};
    const char *nav_ids[] = {"##nav_home", "##nav_games", "##nav_pokemon", "##nav_enhancements", "##nav_tools", "##nav_settings", "##nav_updates"};
    int layouts = 0, controls = 0, aligned = 0;

    int cell = 0;
    for (const auto &sz : sizes) for (float s : scales) {
        if (cell++ != only) continue;
        const int before = g_fail;
        for (const auto &lang : langs) {
            g_test_lang = lang.id;
            ctrl.set_ui_language(lang.id);
            for (const Page &p : pages) {
                char where[96];
                std::snprintf(where, sizeof where, "%.0fx%.0f@%.0f%% %s %s", sz.w, sz.h, s * 100, lang.name, p.name);
                g_where = where;
                open_page(p);

                // 1. the same layout as a 100% window of (W/s)x(H/s), s times larger
                std::vector<std::map<ImGuiID, Item>> ref;
                std::vector<float> ref_scroll;
                if (s != 1.0f) {
                    set_scale(1.0f);
                    sweep(sz.w / s, sz.h / s, 1.0f, 0, [&](int) {
                        ref.emplace_back();
                        ref_scroll.push_back(page_window()->Scroll.y);
                        for (const Item &it : g_items) ref.back().emplace(it.id, it);
                    });
                }
                set_scale(s);
                size_t at = 0;
                bool saved = false, dlc_seen = false;
                // (as many screens as at 100%: a few pixels of rounding on a long page are no screen of their own)
                sweep(sz.w, sz.h, s, ref.size(), [&](int k) {
                    at++;
                    check_items();  // 2 and 3
                    controls += (int)g_items.size();
                    for (const Item &it : g_items) if (has(it.label.c_str(), "_dlc_") && on_screen(it)) dlc_seen = true;
                    if (const Item *sv = find("##pk_save")) {
                        if (on_screen(*sv)) saved = true;
                        const ImRect card = sv->win->InnerRect;  // inside it, and inside its padding
                        const ImVec2 pad = sv->win->WindowPadding;
                        if (sv->bb.Min.x < card.Min.x + pad.x - 2 || sv->bb.Max.x > card.Max.x - pad.x + 2 || sv->bb.Max.y > card.Max.y - pad.y + 2 * s)
                            fail("Save (x %.0f-%.0f, to y %.0f) runs out of its card (x %.0f-%.0f, to y %.0f)", sv->bb.Min.x, sv->bb.Max.x, sv->bb.Max.y,
                                 card.Min.x + pad.x, card.Max.x - pad.x, card.Max.y - pad.y);
                    }
                    if (shots != "-") write_ppm(fs::u8path(shots) / (std::to_string((int)sz.w) + "_" + std::to_string((int)(s * 100)) + "_" + lang.name + "_" + p.name + "_" + std::to_string(k) + ".ppm"));
                    if (s == 1.0f) return;
                    if (at == ref.size() && std::fabs(page_window()->ScrollMax.y - ref_scroll.back() * s) > 6.0f + 0.01f * page_window()->ScrollMax.y) {
                        fail("the page scrolls %.1f, %.1f at 100%%", page_window()->ScrollMax.y / s, ref_scroll.back());
                        return;
                    }
                    // (the last position is the page's end: compared from there, whatever the rounding added on the way)
                    const float dscroll = page_window()->Scroll.y - ref_scroll[at - 1] * s;
                    if (std::fabs(dscroll) > 6.0f + 0.01f * page_window()->Scroll.y) { fail("the page scrolls to %.0f, expected %.0f", page_window()->Scroll.y, ref_scroll[at - 1] * s); return; }
                    size_t met = 0;
                    for (const Item &it : g_items) {
                        auto f = ref[at - 1].find(it.id);
                        if (f == ref[at - 1].end()) continue;
                        met++;
                        const ImRect a = f->second.bb, b = it.bb;
                        const float dx = std::max(std::fabs(a.Min.x * s - b.Min.x), std::fabs(a.Max.x * s - b.Max.x));
                        const float dh = std::fabs(a.GetHeight() * s - b.GetHeight());
                        const float dy = std::fabs(a.Min.y * s - b.Min.y);
                        // lengths are rounded one by one, so an edge is a few pixels off; a tall card adds up its rows'
                        if (dx > 5.0f || dh > 4.0f + 0.015f * b.GetHeight() || dy > 8.0f + 0.01f * (page_window()->Scroll.y + std::fabs(b.Min.y))) {
                            fail("not scaled: \"%s\" is x %.0f-%.0f y %.0f-%.0f, expected x %.0f-%.0f y %.0f-%.0f", it.label.c_str(),
                                 b.Min.x, b.Max.x, b.Min.y, b.Max.y, a.Min.x * s, a.Max.x * s, a.Min.y * s, a.Max.y * s);
                            break;  // (one per position: the rest follow from it)
                        }
                    }
                    if (met < g_items.size() * 9 / 10) fail("%zu of %zu items aren't there at 100%%", g_items.size() - met, g_items.size());
                });
                layouts++;
                const bool dlc_shown = p.sec == NavSection::Home ? p.dlc != INSTALLED : !std::strncmp(p.name, "games", 5);
                if (dlc_seen != dlc_shown) fail("Add DLC %s", dlc_shown ? "can't be brought on screen" : "is on a page that has no use for it");
                if (p.sec == NavSection::Pokemon && !saved) fail("Save can't be brought on screen");

                // Home's cards side by side: the same top and the same bottom
                if (p.sec == NavSection::Home) for (const auto &pair : {std::pair{"##home_hero", "##home_summary_card"}, std::pair{"##home_party_card", "##home_actions_card"}}) {
                    const ImGuiWindow *l = nullptr, *r = nullptr;
                    for (const ImGuiWindow *w : GImGui->Windows) if (w->WasActive) {
                        if (std::strstr(w->Name, pair.first)) l = w;
                        if (std::strstr(w->Name, pair.second)) r = w;
                    }
                    if (!l || !r) { fail("no %s or %s", pair.first, pair.second); continue; }
                    if (l->Pos.x + l->Size.x > r->Pos.x) continue;  // (one under the other)
                    aligned++;
                    if (std::fabs(l->Pos.y - r->Pos.y) > 0.5f || std::fabs(l->Pos.y + l->Size.y - r->Pos.y - r->Size.y) > 0.5f)
                        fail("%s is y %.0f-%.0f, %s y %.0f-%.0f", pair.first, l->Pos.y, l->Pos.y + l->Size.y, pair.second, r->Pos.y, r->Pos.y + r->Size.y);
                }

                // 4. the audit's findings
                for (const char *n : nav_ids) {
                    const Item *it = find(n);
                    if (!it || !on_screen(*it)) fail("%s isn't visible on the sidebar", n);
                }
                const Item *lt = find("##lang_trigger");
                if (!lt || !on_screen(*lt)) fail("the language selector isn't visible");
                const bool has_switch = p.sec == NavSection::Pokemon || !std::strcmp(p.name, "saves") || !std::strcmp(p.name, "cheats") || !std::strcmp(p.name, "nuzlocke");
                if (has_switch) for (const char *n : {"##slot_violet", "##slot_scarlet"}) {
                    const Item *it = find(n, "shell_content");
                    if (!it || !on_screen(*it)) fail("the switcher's %s isn't wholly visible", n);
                    else if (it->bb.GetWidth() < 60 * s || it->bb.GetHeight() < 24 * s) fail("the switcher's %s is only %.0f x %.0f", n, it->bb.GetWidth(), it->bb.GetHeight());
                }
            }
        }

        // The controls work where they are drawn: every section, the language list, and the switcher in both directions
        g_test_lang = UI_LANG_ES;
        ctrl.set_ui_language(UI_LANG_ES);
        g_where = std::to_string((int)sz.w) + "x" + std::to_string((int)sz.h) + "@" + std::to_string((int)(s * 100)) + "% clicks";
        load_pokemon(GameSlot::Violet, 0);
        ctrl.navigate_to(NavSection::Home);
        settle(sz.w, sz.h);
        for (int i = 6; i >= 0; i--) {
            const Item *it = find(nav_ids[i]);
            if (it) click(it->bb.GetCenter(), sz.w, sz.h);
            if (ctrl.state().active_section != (NavSection)i) fail("a click on %s doesn't open it", nav_ids[i]);
        }
        if (const Item *it = find("##lang_trigger")) {
            click(it->bb.GetCenter(), sz.w, sz.h);
            int rows = 0;
            for (const Item &r : g_items) if (r.label == "##lang_row" && on_screen(r) && r.bb.Min.y >= 0) rows++;
            if (rows != 4) fail("the language list shows %d of 4", rows);
            io.AddKeyEvent(ImGuiKey_Escape, true); frame(sz.w, sz.h); io.AddKeyEvent(ImGuiKey_Escape, false); settle(sz.w, sz.h);
        }
        for (GameSlot want : {GameSlot::Scarlet, GameSlot::Violet}) {
            const char *seg = want == GameSlot::Scarlet ? "##slot_scarlet" : "##slot_violet";
            ctrl.navigate_to(NavSection::Pokemon);
            settle(sz.w, sz.h);
            if (const Item *it = find(seg, "shell_content")) click(it->bb.GetCenter(), sz.w, sz.h);
            ctrl.jobs().wait(PokemonWorkflow::kJobKey);
            settle(sz.w, sz.h);
            if (pwf.state().slot != want) fail("Pokemon: a click on %s doesn't select it", seg);
            ctrl.navigate_to(NavSection::Games);
            ctrl.set_games_subtab(GamesSubTab::Saves);
            settle(sz.w, sz.h);
            if (const Item *it = find(seg, "shell_content")) click(it->bb.GetCenter(), sz.w, sz.h);
            if (ctrl.state().saves_slot != want) fail("Saves: a click on %s doesn't select it", seg);
        }
        std::printf("%s %4.0fx%-4.0f %3.0f%%\n", g_fail == before ? "ok  " : "FAIL", sz.w, sz.h, s * 100);
        std::fflush(stdout);
    }

    // Windows narrower than those, down to the smallest there is (render_host.mm): the cheats' controls go under their text
    if (only < 2) {
        const int before = g_fail;
        int stacked = 0;
        std::vector<std::pair<std::string, int>> all;  // (their "Applied" badges are what makes the rows tight)
        for (const CheatEntry &c : default_cheat_catalog()) all.emplace_back(c.id, 1);
        for (GameSlot q : {GameSlot::Violet, GameSlot::Scarlet}) {
            if (!cwf.apply_cheats(q, all, "")) fail("the cheats weren't applied");
            ctrl.jobs().wait("cheat_apply");
        }
        for (const auto &lang : langs) for (const ImVec2 sz : {ImVec2(640, 360), ImVec2(700, 480), ImVec2(760, 600)}) {
            const float s = only ? 2.0f : 1.0f;  // (at 200% the same windows are twice as large)
            char where[64];
            std::snprintf(where, sizeof where, "%.0fx%.0f@%.0f%% %s cheats", sz.x * s, sz.y * s, s * 100, lang.name);
            g_where = where;
            g_test_lang = lang.id;
            ctrl.set_ui_language(lang.id);
            set_scale(s);
            open_page({"cheats", NavSection::Tools, 1, 0});
            sweep(sz.x * s, sz.y * s, s, 0, [&](int) {
                check_items();
                // (the text's column is the row's width when stacked, and never less than it needs)
                for (const TextFit &t : g_texts) if (t.id == "##cheat_row_text") {
                    const ImGuiWindow *list = nullptr;
                    for (ImGuiWindow *w : ImGui::GetCurrentContext()->Windows) if (w->Active && has(w->Name, "##tools_cheats_list")) list = w;
                    if (list && t.have > list->ContentRegionRect.GetWidth() - 100 * s) stacked++;  // (100: the icon and the margins)
                }
            });
        }
        if (!stacked) fail("no window was narrow enough for a stacked cheat row");
        std::printf("%s narrow windows %s\n", g_fail == before ? "ok  " : "FAIL", only ? "200%" : "100%");
    }

    // The messages in the four languages, as the toasts show them (which messages there are: test_ui_text.py)
    g_where = "messages";
    for (int l : {UI_LANG_PT, UI_LANG_ES, UI_LANG_ZH}) {
        g_test_lang = l;
        const std::string part = ui::localize_toast_text("Save exported to /home/x/a.zip");
        if (part.find("/home/x/a.zip") == std::string::npos || part.rfind("Save exported", 0) == 0) fail("\"%s\"", part.c_str());
        const std::string both = ui::localize_toast_text("Not saved: the save folder can't be written");
        if (both.find("Not saved") != std::string::npos || both.find("the save folder") != std::string::npos || both.find("%s") != std::string::npos) fail("\"%s\"", both.c_str());
        if (ui::localize_toast_text("Build cancelled") == "Build cancelled") fail("not translated");
        if (ui::localize_toast_text("PokemonCompass") != "PokemonCompass") fail("a name was changed");
    }

    // A window shorter than any of these still gives every section a way in: the list scrolls, the language selector stays
    g_where = "640x250@100%";
    set_scale(1.0f);
    ctrl.navigate_to(NavSection::Home);
    settle(640, 250);
    std::map<std::string, bool> seen;
    for (int k = 0; k < 12; k++) {
        for (ImGuiWindow *w : ImGui::GetCurrentContext()->Windows) if (w->Active && has(w->Name, "##shell_nav")) ImGui::SetScrollY(w, std::min(k * 30.0f, w->ScrollMax.y));
        frame(640, 250); frame(640, 250);
        for (const char *n : nav_ids) if (const Item *it = find(n)) { check_reach(*it); if (on_screen(*it)) seen[n] = true; }
    }
    for (const char *n : nav_ids) if (!seen[n]) fail("%s can't be scrolled to", n);
    if (const Item *it = find("##lang_trigger"); !it || !on_screen(*it)) fail("the language selector isn't visible");

    ctrl.shutdown();
    if (g_fail) { std::printf("%d failures\n", g_fail); return 1; }
    assert(layouts == (int)(IM_ARRAYSIZE(langs) * IM_ARRAYSIZE(pages)) && controls > layouts * 10);
    assert(aligned > 0 || (only != 0 && only != 5));  // (100%: the cards are side by side)
    ImGui::DestroyContext();
    return 0;
}
'''


def prelude():
    """test_launcher_ui.py's stubs and mocks: everything before its first test."""
    s = ui.HARNESS_CPP
    return s[:s.index("// ------------------------------------------------------------------ Test 1")]


def png(ppm):
    _, dim, _, body = ppm.read_bytes().split(b"\n", 3)
    w, h = map(int, dim.split())
    raw = b"".join(b"\0" + body[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    ppm.with_suffix(".png").write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                                        chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
    ppm.unlink()


def main():
    shots = None
    if "--shots" in sys.argv:
        shots = Path(sys.argv[sys.argv.index("--shots") + 1])
        shots.mkdir(parents=True, exist_ok=True)
    skip_san = os.environ.get("SKIP_SANITIZERS", "0") == "1" or os.name == "nt" or shots
    with tempfile.TemporaryDirectory(prefix="pokev-dpi-") as td:
        cxx = ui.find_cxx()
        # (the sanitizers in the same run where there are some: the layout is the same, and a second pass doubles the time)
        flags, label, san = ["-O2"], "standard", None
        if not skip_san:
            san = ui.find_sanitizer_cxx(cxx, "-fsanitize=address,undefined")
            if san:
                cxx, flags, label = san, ["-O1", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"], "asan_ubsan"
            elif os.environ.get("REQUIRE_SANITIZERS", "0") == "1":
                sys.exit("FAIL: ASan/UBSan unavailable")
        exe = ui.build_harness(cxx, [*flags, "-DIMGUI_ENABLE_TEST_ENGINE"], label, td, prelude() + HARNESS, "test_launcher_dpi")
        def cell(i):
            return subprocess.run([str(exe), str(Path(td) / f"scratch{i}"), str(ROOT / "third_party/fonts"), str(shots) if shots else "-", str(i)],
                                  capture_output=True, text=True, encoding="utf-8", errors="replace")
        with ThreadPoolExecutor(max(1, min(5, (os.cpu_count() or 2) - 1))) as ex:
            runs = list(ex.map(cell, range(CELLS)))
        for r in runs:
            print(r.stdout, end="")
            if r.returncode:
                print(r.stderr[-4000:], file=sys.stderr)
        if shots:
            for p in shots.glob("*.ppm"):
                png(p)
        # (a cell that printed no "ok" line didn't run: never a pass)
        if any(r.returncode or not r.stdout.startswith("ok ") for r in runs):
            sys.exit(f"FAIL test_launcher_dpi ({label})")
        print(f"PASS test_launcher_dpi ({label})")


if __name__ == "__main__":
    main()
