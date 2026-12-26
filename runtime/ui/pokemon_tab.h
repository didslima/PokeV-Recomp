// The start screen's Pokémon page: the party and the boxes of a save, and an editor for the one picked. Part of
// launcher.mm (included there once: it uses its fonts, buttons, icons and save helpers). Everything about the save is
// zaimport --pokemon's (PKHeX.Core), run on a thread; the page keeps the edits, asks what they'd give a moment after each
// change (--check: legality, stats, refusals) and saves them all together, after a backup, with the save locked.
#include "../log_private.h"
#include "pokemon_data.h"
#include <map>

typedef std::pair<int, int> PkSlot;  // box (-1: the party), slot
enum { PKJ_LIST, PKJ_CHECK, PKJ_APPLY };
struct PkJob {
    std::atomic<int> state{0};  // 0 none, 1 running, 2 done (the UI thread takes the answer and sets 0)
    int kind;
    bool want_catalog;
    std::string lang;           // the names' language (PKHeX.Core's: it has no Portuguese)
    std::string slot, key, edits;
    unsigned rev;               // (CHECK: the edits' revision it is about)
    bool ok;
    std::string error, backup;
    pk::Save save;
    pk::Catalog cat;
    std::vector<pk::Mon> mons;
};
static PkJob g_pkj;
static struct {
    std::string slot;           // the game picked here ("violet" / "scarlet")
    std::string key;            // the save file it was read from: path, size, time
    std::string tried;          // (the same, when it couldn't be read: not tried again every frame)
    bool loaded;
    pk::Save save;
    pk::Catalog cat;
    std::string lang;           // the language the names were read in
    std::string error;          // why there is nothing to show
    std::string msg;
    bool msg_bad;
    int box;
    bool illegal_moves;         // (the moves' lists: every move, not only what the Pokémon can learn)
    char find[48];              // the search: every box at once, instead of one
    bool find_shiny, find_illegal;
    int find_page;
    PkSlot sel;
    bool has_sel;
    std::map<PkSlot, pk::Values> edits;
    std::map<PkSlot, pk::Mon> preview;  // what the edits would give
    std::string refused;        // why they can't be saved
    unsigned rev, checked;      // the edits' revision, and the one preview / refused are about
    uint64_t check_at;
} g_pk;

static std::string pk_save_key(const char *slot) {
    std::string p = save_slot0_for_slot(slot) + "/main";
    struct stat sb;
    if (stat(p.c_str(), &sb) != 0) return "";
    return p + "|" + std::to_string((long long)sb.st_size) + "|" + std::to_string((long long)sb.st_mtime);
}
static bool pk_run(const std::string &sr, const std::vector<std::string> &args, pk::Json &out, std::string &err) {
    char tool[1100];
    if (!rt_resource("zaimport/zaimport" PLAT_EXE_SUFFIX, "build/zaimport/zaimport" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        err = TR("the save editor helper (zaimport) is missing from this build", "o utilitário de edição de save (zaimport) não está nesta build");
        return false;
    }
    std::string log = sr + "/.pokemon.log", text;
    std::vector<const char *> argv = {tool, "--pokemon"};
    for (auto &a : args) argv.push_back(a.c_str());
    argv.push_back(NULL);
    PlatProc p = plat_spawn(argv.data(), log.c_str(), false);
    int r = p ? plat_proc_wait(p, true) : -1;
    if (FILE *f = p ? fopen(log.c_str(), "rb") : NULL) {
        char buf[16384];
        for (size_t k; (k = fread(buf, 1, sizeof buf, f)) > 0;) text.append(buf, k);
        fclose(f);
    }
    if (p) remove(log.c_str());
    if (!pk::json_parse(text, out)) {
        fprintf(stderr, "[launcher] zaimport --pokemon: exit %d, %.300s\n", r, text.c_str());
        err = p ? TR("the save editor helper stopped without an answer", "o utilitário de edição de save parou sem responder")
                : TR("the save editor helper didn't start", "o utilitário de edição de save não iniciou");
        return false;
    }
    if (r != 0 || !out["ok"].b()) {
        err = out["error"].str.empty() ? "?" : out["error"].str;
        return false;
    }
    return true;
}
static void *pk_thread(void *) {
    PkJob &j = g_pkj;
    std::string sr = save_root_for_slot(j.slot.c_str()), main_path = sr + "/save_0/main", file = sr + "/.pokemon-edits.json";
    pk::Json out;
    const char *odd = TR("unexpected answer from the save editor helper", "resposta inesperada do utilitário de edição de save");
    j.ok = false, j.error.clear(), j.backup.clear(), j.mons.clear();
    if (j.kind == PKJ_LIST) {
        j.ok = pk_run(sr, {"--save", main_path, "--game", j.slot, "--lang", j.lang, "--list"}, out, j.error);
        if (j.ok && !pk::read_save(out, j.save)) j.ok = false, j.error = odd;
        if (j.ok && j.want_catalog) {
            j.ok = pk_run(sr, {"--lang", j.lang, "--catalog"}, out, j.error);
            if (j.ok && !pk::read_catalog(out, j.cat)) j.ok = false, j.error = odd;
        }
    } else {
        SaveLock l = {};
        SaveLockResult lr = SAVE_LOCK_NONE;
        bool go = true;
        if (j.kind == PKJ_APPLY) {
            lr = save_lock_edit(sr.c_str(), &l);
            if (lr == SAVE_LOCK_BUSY) go = false, j.error = save_busy_text();
            else if (pk_save_key(j.slot.c_str()) != j.key)
                go = false, j.error = TR("the save changed meanwhile: nothing was written", "o save mudou nesse meio-tempo: nada foi gravado");
            else if (!cheat_backup_save(j.slot, j.backup))
                go = false, j.error = TR("the backup couldn't be made: nothing was changed", "não deu para criar o backup: nada foi alterado");
        }
        FILE *f = go ? fopen(file.c_str(), "wb") : NULL;
        if (f) {
            bool wrote = fwrite(j.edits.data(), 1, j.edits.size(), f) == j.edits.size();
            wrote = fclose(f) == 0 && wrote;
            unsigned opposite = j.kind == PKJ_APPLY ? sv_opposite_edit_before((sr + "/save_0").c_str()) : 0;
            if (wrote) j.ok = pk_run(sr, {"--save", main_path, "--game", j.slot, "--lang", j.lang, j.kind == PKJ_APPLY ? "--apply" : "--check", file}, out, j.error);
            else j.error = TR("the save folder can't be written", "não dá para gravar na pasta do save");
            if (j.ok) sv_opposite_edit_after((sr + "/save_0").c_str(), opposite);
            remove(file.c_str());
        } else if (go) j.error = TR("the save folder can't be written", "não dá para gravar na pasta do save");
        if (j.ok && !pk::read_mons(out["pokemon"], j.mons)) j.ok = false, j.error = odd;
        if (lr == SAVE_LOCK_OK) save_lock_release(&l);
    }
    j.state = 2;
    return NULL;
}
static const char *pk_lang(void) { int l = settings_ui_language(); return l == UI_LANG_ZH ? "zh-Hans" : l == UI_LANG_ES ? "es" : "en"; }
static const char *pk_stat(int k) { return TR(pk::STAT_NAMES[k], pk::STAT_NAMES[k]); }
static bool pk_start(int kind) {
    if (g_pkj.state != 0) return false;
    g_pkj.kind = kind, g_pkj.slot = g_pk.slot, g_pkj.key = pk_save_key(g_pk.slot.c_str()), g_pkj.rev = g_pk.rev;
    g_pkj.lang = kind == PKJ_LIST || g_pk.lang.empty() ? pk_lang() : g_pk.lang;
    g_pkj.want_catalog = !g_pk.cat.ok() || g_pkj.lang != g_pk.lang;
    g_pkj.edits = "{\"edits\": [";
    bool first = true;
    if (kind != PKJ_LIST)
        for (auto &e : g_pk.edits)
            if (const pk::Mon *m = g_pk.save.at(e.first.first, e.first.second))
                g_pkj.edits += (first ? "" : ", ") + pk::edit_json(*m, e.second), first = false;
    g_pkj.edits += "]}";
    g_pkj.state = 1;
    pthread_t t;
    if (pthread_create(&t, NULL, pk_thread, NULL) != 0) { g_pkj.state = 0; return false; }
    pthread_detach(t);
    return true;
}
static void pk_drop_edits(void) {
    g_pk.edits.clear(), g_pk.preview.clear(), g_pk.refused.clear();
    g_pk.checked = ++g_pk.rev;
}
static void pk_edited(void) { g_pk.rev++, g_pk.check_at = plat_now_ns() + 350000000ull, g_pk.msg.clear(); }

// once a frame while the page shows: takes a finished answer, starts what is due
static void pk_update(void) {
    if (g_pkj.state == 2) {
        PkJob &j = g_pkj;
        bool mine = j.slot == g_pk.slot;
        if (j.kind == PKJ_LIST) {
            if (j.ok && j.want_catalog) {
                g_pk.cat = std::move(j.cat);
                g_pk.lang = j.lang;
                const char *stats[6];
                for (int k = 0; k < 6; k++) stats[k] = j.lang == "en" ? pk::STAT_NAMES[k] : pk_stat(k);
                for (auto &n : g_pk.cat.natures) n.name = pk::nature_label(n, stats);
                for (auto *v : {&g_pk.cat.moves, &g_pk.cat.items, &g_pk.cat.abilities, &g_pk.cat.natures, &g_pk.cat.types, &g_pk.cat.balls})
                    for (auto &n : *v) cjk_want_name(n.name.c_str());  // (the lists: ImGui's own drawing)
            }
            if (mine) {
                g_pk.loaded = j.ok, g_pk.error = j.ok ? "" : j.error;
                if (j.ok) g_pk.save = std::move(j.save), g_pk.key = j.key;
                else g_pk.tried = j.key;
                if (j.ok && !(g_pk.has_sel && g_pk.save.at(g_pk.sel.first, g_pk.sel.second))) {
                    g_pk.has_sel = !g_pk.save.mons.empty();
                    if (g_pk.has_sel) g_pk.sel = {g_pk.save.mons[0].box, g_pk.save.mons[0].slot};
                }
                if (g_pk.box >= g_pk.save.boxes) g_pk.box = 0;
            }
        } else if (j.kind == PKJ_CHECK) {
            if (mine && j.rev == g_pk.rev) {
                g_pk.checked = j.rev, g_pk.refused = j.ok ? "" : j.error;
                g_pk.preview.clear();
                for (auto &m : j.mons) g_pk.preview[{m.box, m.slot}] = m;
            }
        } else {
            if (mine) {
                g_pk.msg_bad = !j.ok;
                if (j.ok) {
                    for (auto &m : j.mons)
                        for (auto &o : g_pk.save.mons)
                            if (o.box == m.box && o.slot == m.slot) o = m;
                    pk_drop_edits();
                    g_pk.key = pk_save_key(g_pk.slot.c_str());
                    g_pk.msg = std::string(TR("Saved and verified. Backup: ", "Salvo e verificado. Backup: ")) + j.backup;
                } else g_pk.msg = std::string(TR("Not saved: ", "Não foi salvo: ")) + j.error;
            }
            g_save_scanned = false, g_shiny_state.key.clear();
            party_invalidate();
            log_err("[launcher] pokemon edits (%s): %s\n", j.slot.c_str(), j.ok ? "saved" : j.error.c_str());
        }
        j.state = 0;
    }
    if (g_pkj.state != 0) return;
    std::string key = pk_save_key(g_pk.slot.c_str());
    if (key.empty()) {
        g_pk.loaded = false, g_pk.key.clear(), pk_drop_edits();
        g_pk.error = TR("No save file found for this game yet. Launch it and save at least once first.",
                        "Nenhum save encontrado para este jogo ainda. Abra o jogo e salve pelo menos uma vez antes.");
    } else if (key != (g_pk.loaded ? g_pk.key : g_pk.tried) ||
               (g_pk.loaded && g_pk.edits.empty() && g_pk.lang != pk_lang())) {  // (another language: its names)
        if (!g_pk.edits.empty()) {
            pk_drop_edits();
            g_pk.msg = TR("The save changed: it was read again and the unsaved edits were dropped.",
                          "O save mudou: ele foi lido de novo e as edições não salvas foram descartadas.");
            g_pk.msg_bad = true;
        }
        g_pk.loaded = false, g_pk.error.clear();
        pk_start(PKJ_LIST);
    } else if (g_pk.loaded && g_pk.checked != g_pk.rev && plat_now_ns() >= g_pk.check_at) {
        if (g_pk.edits.empty()) pk_drop_edits();
        else pk_start(PKJ_CHECK);
    }
}

// ---- drawing
static const char *pk_shown_name(const pk::Mon &m, const std::string &nick) {
    if (m.egg) return TR("Egg", "Ovo");
    return cjk_can_draw(nick) ? nick.c_str() : m.name.c_str();
}
static void pk_sparkle(ImDrawList *dl, float x, float y, float size) {  // (shiny: the fonts have no U+2728)
    ImVec2 c = P(x, y), pts[8];
    for (int k = 0; k < 8; k++) {
        float a = -1.5707963f + k * 0.7853982f, r = (k & 1 ? size * 0.28f : size) * g_s;
        pts[k] = ImVec2(c.x + cosf(a) * r, c.y + sinf(a) * r);
    }
    dl->AddConcavePolyFilled(pts, 8, C_GOLD_HI);
}
static int g_pk_icons_left;  // (new textures this frame: a box's 30 icons come in over a few frames)
static void pk_icon(ImDrawList *dl, const pk::Mon &m, bool shiny, float x, float y, float size) {
    PartyMon pm = {m.species, m.form, 0, m.egg, shiny, ""};
    size_t had = g_party_icons.size();
    uint64_t tex = g_pk_icons_left > 0 ? party_icon(pm) : 0;
    if (g_party_icons.size() != had) g_pk_icons_left--;
    if (tex) { dl->AddImage((ImTextureID)tex, P(x, y), P(x + size, y + size)); return; }
    ImVec2 c = P(x + size / 2, y + size / 2);
    float r = size * 0.3f * g_s;
    dl->AddCircleFilled(c, r, IM_COL32(255, 255, 255, 30), 32);
    dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), IM_COL32(255, 255, 255, 60), 2 * g_s);
    dl->AddCircle(c, r * 0.3f, IM_COL32(255, 255, 255, 60), 16, 2 * g_s);
}
static std::string pk_box_name(int b) {
    const std::string &n = g_pk.save.box_names[(size_t)b];
    return cjk_can_draw(n) ? n : TR("Box ", "Box ") + std::to_string(b + 1);
}
static void pk_cell(ImDrawList *dl, int box, int slot, float x, float y, float w, float h) {
    const pk::Mon *m = g_pk.save.at(box, slot);
    PkSlot at(box, slot);
    if (!m) {
        dl->AddRectFilled(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, 7), 8 * g_s);
        return;
    }
    auto e = g_pk.edits.find(at);
    auto pv = g_pk.preview.find(at);
    bool on = g_pk.has_sel && g_pk.sel == at, shiny = e != g_pk.edits.end() ? e->second.shiny : m->v.shiny;
    bool legal = pv != g_pk.preview.end() ? pv->second.legal : m->legal;
    ImGui::SetCursorScreenPos(P(x, y));
    ImGui::PushID(box * 100 + slot);
    if (ui_invisible_button("##mon", S(w, h), ImGuiButtonFlags_EnableNav)) g_pk.sel = at, g_pk.has_sel = true;
    ImGui::PopID();
    bool hot = item_hot();
    dl->AddRectFilled(P(x, y), P(x + w, y + h), on ? IM_COL32(242, 181, 68, 46) : IM_COL32(255, 255, 255, hot ? 34 : 16), 8 * g_s);
    if (on || hot) dl->AddRect(P(x, y), P(x + w, y + h), on ? C_GOLD : IM_COL32(255, 255, 255, 80), 8 * g_s, 0, 1.4f * g_s);
    float is = fminf(w - 4, h + 12);  // (the art stands at the bottom of its picture, most of it with air above)
    dl->PushClipRect(P(x, y), P(x + w, y + h), true);
    pk_icon(dl, *m, shiny, x + (w - is) / 2, y + h - is - 1, is);
    dl->PopClipRect();
    if (shiny && !m->egg) pk_sparkle(dl, x + w - 10, y + 11, 6);
    if (!legal && !m->egg) dl->AddCircleFilled(P(x + 9, y + 10), 4 * g_s, C_RED);
    if (e != g_pk.edits.end()) dl->AddCircleFilled(P(x + w - 9, y + h - 9), 4 * g_s, C_GOLD);
    if (hot && ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ImGui::SetTooltip("%s · %s %d · %s", pk_shown_name(*m, m->v.nickname), TR("Lv.", "Nv."), m->v.level,
                          box < 0 ? TR("Party", "Time") : pk_box_name(box).c_str());
    }
}

static void pk_box_frame(ImDrawList *dl, float x, float y, float w, float h, bool hot, bool enabled) {
    dl->AddRectFilled(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, !enabled ? 8 : hot ? 30 : 16), 7 * g_s);
    dl->AddRect(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, hot && enabled ? 90 : 36), 7 * g_s, 0, 1.1f * g_s);
}
static void pk_clipped(ImDrawList *dl, float size, float x, float y, float w, float h, ImU32 col, const char *t) {
    dl->PushClipRect(P(x, y), P(x + w, y + h), true);
    text(dl, F_BODY, size, x, y + (h - text_size(F_BODY, size, t).y) / 2, col, t);
    dl->PopClipRect();
}
static ImU32 pk_type_color(int t) {
    static const uint32_t C[18] = {0xB8B8A0, 0xE0605A, 0xA9B8F5, 0xC07AD0, 0xDDB868, 0xC8B070, 0xB4C840, 0xA090D0, 0xA8B4C8,
                                   0xF59050, 0x6CA8F5, 0x7CCB66, 0xF7D548, 0xF880A8, 0x8EDCE0, 0x8C78F8, 0xA89080, 0xF4A0D0};
    uint32_t c = t >= 0 && t < 18 ? C[t] : 0xFFFFFF;
    return IM_COL32(c >> 16, c >> 8 & 255, c & 255, 255);
}
// A move's category as the game tells them apart, drawn here: physical a burst on red, special rings on blue, status a
// split disc on grey. p: its top left, h: its height (in pixels); 1.7 times as wide
static void pk_category_icon(ImDrawList *dl, ImVec2 p, float h, int category) {
    if (category < 0 || category > 2) return;
    static const ImU32 BACK[3] = {IM_COL32(128, 134, 146, 255), IM_COL32(205, 62, 36, 255), IM_COL32(58, 92, 190, 255)};
    ImVec2 c(p.x + h * 0.85f, p.y + h / 2);
    dl->AddRectFilled(p, ImVec2(p.x + h * 1.7f, p.y + h), BACK[category], h * 0.28f);
    if (category == 1) {
        ImVec2 pts[16];
        for (int k = 0; k < 16; k++) {
            float a = k * 0.39269908f, r = h * (k & 1 ? 0.19f : 0.43f);
            pts[k] = ImVec2(c.x + cosf(a) * r * 1.25f, c.y + sinf(a) * r);
        }
        dl->AddConcavePolyFilled(pts, 16, IM_COL32(255, 214, 92, 255));
    } else if (category == 2) {
        dl->AddCircleFilled(c, h * 0.13f, IM_COL32(255, 255, 255, 255), 16);
        dl->AddCircle(c, h * 0.27f, IM_COL32(225, 234, 255, 255), 24, h * 0.09f);
        dl->AddEllipse(c, ImVec2(h * 0.56f, h * 0.41f), IM_COL32(190, 208, 255, 255), 0, 28, h * 0.08f);
    } else {
        dl->AddCircle(c, h * 0.34f, IM_COL32(255, 255, 255, 255), 24, h * 0.09f);
        dl->PathArcTo(c, h * 0.34f, 2.3561945f, 5.4977871f, 16);
        dl->PathFillConvex(IM_COL32(255, 255, 255, 255));
    }
}
// A value from a list: a field that opens the list under it (with a search box when it is long). True when changed.
// shown: the current value's entry when the list may not have it; bad: in red
static bool pk_pick(ImDrawList *dl, const char *id, const char *label, float x, float y, float w, int *v,
                    const std::vector<pk::Named> &opts, const char *none, bool enabled, const pk::Named *shown = NULL,
                    bool bad = false) {
    static char find[48];
    const float h = 28;
    float fy = label ? y + 16 : y;
    if (label) text(dl, F_SMALL, 11, x, y - 1, C_MUTED, label);
    ImGui::PushID(id);
    ImGui::SetCursorScreenPos(P(x, fy));
    ImGui::BeginDisabled(!enabled);
    if (ui_invisible_button("##f", S(w, h), ImGuiButtonFlags_EnableNav)) find[0] = 0, ImGui::OpenPopup("##list");
    ImGui::EndDisabled();
    bool hot = enabled && item_hot(), changed = false;
    pk_box_frame(dl, x, fy, w, h, hot, enabled);
    const char *cur = shown ? shown->name.c_str() : pk::name_of(opts, *v);
    std::string odd = "#" + std::to_string(*v);
    if (!cur) cur = none && *v == 0 ? none : odd.c_str();
    bool category = shown && shown->category >= 0;
    if (category) pk_category_icon(dl, P(x + w - 50, fy + 7), 14 * g_s, shown->category);
    pk_clipped(dl, 13, x + 9, fy, w - (category ? 63 : 30), h, !enabled ? C_MUTED : bad ? C_RED : C_TEXT, cur);
    if (enabled) icon(dl, IC_CHEV_DOWN, x + w - 13, fy + h / 2, 12, C_MUTED);

    // the controller's keyboard, opened from the search box, closes the list (one popup at a time): open again after it
    static ImGuiID listed, again;
    static int listed_at;
    ImGuiID me = ImGui::GetID("##list");
    if (again == me && !osk_is_open()) again = 0, ImGui::OpenPopup("##list");
    if (listed == me && listed_at == ImGui::GetFrameCount() - 1 && osk_is_open()) again = me;
    bool search = opts.size() > 30;
    float lw = fmaxf(w, !opts.empty() && opts[0].type >= 0 ? 290 : 190), lh = fminf(300, 16 + (search ? 38 : 0) + 25 * (float)(opts.size() + (none ? 1 : 0)));
    float ly = fy + h + 3 + lh > H_ - 8 ? fmaxf(8, fy - 3 - lh) : fy + h + 3;
    ImGui::SetNextWindowPos(P(fminf(x, W_ - lw - 8), ly));
    ImGui::SetNextWindowSize(S(lw, lh));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.04f, 0.09f, 0.15f, 0.98f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, S(8, 8));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, S(8, 3));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, S(6, 4));
    if (ImGui::BeginPopup("##list")) {
        listed = me, listed_at = ImGui::GetFrameCount();
        ImGui::SetWindowFontScale(1.15f);
        std::string needle;
        if (search) {
            if (ImGui::IsWindowAppearing() && !GImGui->NavCursorVisible) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(-1);
            ui_input_text("##find", find, sizeof find, 0, TR("Search...", "Buscar..."), TR("Search", "Buscar"));
            needle = pk::fold(find);
        }
        ImGui::BeginChild("##rows", ImVec2(0, 0), 0, ImGuiWindowFlags_NavFlattened);  // (takes the popup's font scale)
        static std::string last;
        if (needle != last && !needle.empty()) ImGui::SetScrollY(0);  // (a new search: from its first)
        last = needle;
        std::vector<int> rows;  // (indices; -1: none)
        if (none && needle.empty()) rows.push_back(-1);
        for (size_t i = 0; i < opts.size(); i++)
            if (needle.empty() || pk::fold(opts[i].name).find(needle) != std::string::npos) rows.push_back((int)i);
        int at = -1;
        for (size_t k = 0; k < rows.size(); k++)
            if ((rows[k] < 0 ? 0 : opts[(size_t)rows[k]].id) == *v) { at = (int)k; break; }
        ImGuiListClipper clip;
        clip.Begin((int)rows.size());
        if (ImGui::IsWindowAppearing() && at >= 0) clip.IncludeItemByIndex(at);
        while (clip.Step())
            for (int k = clip.DisplayStart; k < clip.DisplayEnd; k++) {
                int val = rows[(size_t)k] < 0 ? 0 : opts[(size_t)rows[(size_t)k]].id;
                ImGui::PushID(k);
                if (k == at) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1, 0.84f, 0.48f, 1));
                if (ImGui::Selectable(rows[(size_t)k] < 0 ? none : opts[(size_t)rows[(size_t)k]].name.c_str(), k == at)) {
                    changed = val != *v, *v = val;
                    ImGui::CloseCurrentPopup();
                }
                if (k == at) ImGui::PopStyleColor();
                if (rows[(size_t)k] >= 0 && opts[(size_t)rows[(size_t)k]].type >= 0) {  // (a move: its type and PP at the right)
                    const pk::Named &m = opts[(size_t)rows[(size_t)k]];
                    const char *ty = pk::name_of(g_pk.cat.types, m.type);
                    std::string pp = std::to_string(m.pp) + " PP";
                    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
                    // columns from the right: PP, type (as wide as the widest), category
                    float ty_x = b.x - ImGui::CalcTextSize("88 PP").x - 10 * g_s - ImGui::CalcTextSize("Fighting").x;
                    float ty_y = (a.y + b.y - ImGui::GetTextLineHeight()) / 2;
                    ImDrawList *wl = ImGui::GetWindowDrawList();
                    wl->AddText(ImVec2(b.x - ImGui::CalcTextSize(pp.c_str()).x - 2 * g_s, ty_y), C_MUTED, pp.c_str());
                    if (ty) wl->AddText(ImVec2(ty_x, ty_y), pk_type_color(m.type), ty);
                    pk_category_icon(wl, ImVec2(ty_x - 32 * g_s, (a.y + b.y) / 2 - 7 * g_s), 14 * g_s, m.category);
                }
                if (k == at && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(), ImGui::SetItemDefaultFocus();
                ImGui::PopID();
            }
        if (rows.empty()) ImGui::TextDisabled("%s", TR("Nothing found", "Nada encontrado"));
        ImGui::EndChild();
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false) && !ui_text_busy()) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
    ImGui::PopID();
    return changed;
}
static bool pk_text(const char *id, float x, float y, float w, char *buf, size_t n, bool digits, bool enabled, const char *title,
                    const char *hint = NULL) {
    ImGui::SetCursorScreenPos(P(x, y));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, S(8, 4));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7 * g_s);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(1, 1, 1, enabled ? 0.07f : 0.03f));
    ImGui::SetNextItemWidth(w * g_s);
    ImGui::BeginDisabled(!enabled);
    // The controller's keyboard (osk.mm) keeps the text's address and writes there when it's done, frames later: a place
    // of the field's own, not the caller's (often a local). Different from what was left there: its answer.
    struct Kept { char now[64], left[64]; };
    static std::map<ImGuiID, Kept> kept;
    Kept &k = kept[ImGui::GetID(id)];
    if (n > sizeof k.now) n = sizeof k.now;
    if (!strcmp(k.now, k.left)) snprintf(k.now, n, "%s", buf);
    bool r = ui_input_text(id, k.now, n, digits ? ImGuiInputTextFlags_CharsDecimal | ImGuiInputTextFlags_AutoSelectAll : 0, hint, title);
    snprintf(k.left, sizeof k.left, "%s", k.now);
    snprintf(buf, n, "%s", k.now);
    ImGui::EndDisabled();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    return r;
}
static bool pk_number(const char *id, float x, float y, float w, int *v, int lo, int hi, bool enabled, const char *title) {
    char buf[12];
    snprintf(buf, sizeof buf, "%d", *v);
    if (!pk_text(id, x, y, w, buf, sizeof buf, true, enabled, title) || !isdigit((unsigned char)buf[0])) return false;
    long n = strtol(buf, NULL, 10);
    int now = n < lo ? lo : n > hi ? hi : (int)n;
    if (now != n)  // (past a limit: the field itself goes to it, not only the value)
        if (ImGuiInputTextState *st = ImGui::GetInputTextState(ImGui::GetID(id))) st->ReloadUserBufAndMoveToEnd();
    if (now == *v) return false;
    *v = now;
    return true;
}

// a filter: a small button that stays pressed. Returns its left edge
static float pk_chip(ImDrawList *dl, const char *id, const char *label, int n, bool *v, float right, float y, ImU32 col) {
    std::string t = n < 0 ? label : std::string(label) + "  " + std::to_string(n);
    // (n: how many there are; -1: not said)
    float w = text_size(F_SMALL, 11, t.c_str()).x + 20, h = 19, x = right - w;
    ImGui::SetCursorScreenPos(P(x, y));
    if (ui_invisible_button(id, S(w, h), ImGuiButtonFlags_EnableNav)) *v = !*v, g_pk.find_page = 0;
    bool hot = item_hot();
    dl->AddRectFilled(P(x, y), P(x + w, y + h), IM_COL32(255, 255, 255, *v ? 40 : hot ? 28 : 12), h / 2 * g_s);
    dl->AddRect(P(x, y), P(x + w, y + h), *v ? col : IM_COL32(255, 255, 255, 36), h / 2 * g_s, 0, 1.1f * g_s);
    text(dl, F_SMALL, 11, x + 10, y + h / 2 - text_size(F_SMALL, 11, t.c_str()).y / 2, *v ? col : hot ? C_TEXT : C_SOFT, t.c_str());
    return x;
}
static void pk_editor(ImDrawList *dl, float x, float y, float w, float h) {
    panel(dl, x, y, w, h);
    const pk::Mon *base = g_pk.has_sel ? g_pk.save.at(g_pk.sel.first, g_pk.sel.second) : NULL;
    if (!base) {
        text(dl, F_BODY, 15, x + 26, y + 26, C_MUTED, TR("Pick a Pokémon to edit it.", "Escolha um Pokémon para editar."));
        return;
    }
    auto pv = g_pk.preview.find(g_pk.sel);
    const pk::Mon &now = pv != g_pk.preview.end() ? pv->second : *base;  // (what the last check said, else the save's)
    auto it = g_pk.edits.find(g_pk.sel);
    pk::Values v = it != g_pk.edits.end() ? it->second : base->v, before = v;
    bool saving = g_pkj.state != 0 && g_pkj.kind == PKJ_APPLY, en = !base->egg && !base->locked && !saving;
    ImGui::PushID(g_pk.sel.first * 100 + g_pk.sel.second);  // (a text field being typed in belongs to one Pokémon)
    const float L = x + 24, CW = w - 48;

    // header: icon, name, species, legality
    pk_icon(dl, *base, v.shiny, L - 4, y + 10, 72);
    text(dl, F_H2, 21, L + 80, y + 14, C_TEXT, pk_shown_name(*base, v.nickname));
    float tx = L + 80 + text_size(F_H2, 21, pk_shown_name(*base, v.nickname)).x + 12;
    for (size_t k = 0; k < now.types.size() && !base->egg; k++) {  // (an egg's would give it away)
        const char *t = pk::name_of(g_pk.cat.types, now.types[k]);
        if (!t) continue;
        ImVec2 ts = text_size(F_LABEL, 11, t);
        dl->AddRectFilled(P(tx, y + 20), P(tx + ts.x + 18, y + 39), pk_type_color(now.types[k]), 9.5f * g_s);
        text(dl, F_LABEL, 11, tx + 9, y + 29.5f - ts.y / 2, IM_COL32(16, 20, 28, 255), t);
        tx += ts.x + 24;
    }
    char sub[160];
    std::string where = TR("Party", "Time");
    if (base->box >= 0) where = pk_box_name(base->box);
    snprintf(sub, sizeof sub, "%s · %s %d · %s", base->name.c_str(), TR("Lv.", "Nv."), v.level, where.c_str());
    if (cjk_can_draw(base->trainer)) {
        size_t n = strlen(sub);
        snprintf(sub + n, sizeof sub - n, " · %s %s", TR("OT", "TO"), base->trainer.c_str());
    }
    text(dl, F_BODY, 13, L + 80, y + 46, C_SOFT, sub);
    bool waiting = g_pk.checked != g_pk.rev;
    if (!base->egg) {
        const char *t = waiting ? TR("Checking...", "Verificando...") : now.legal ? TR("Legal", "Legal") : TR("Not legal", "Ilegal");
        ImU32 col = waiting ? C_MUTED : now.legal ? C_GREEN : C_RED;
        float tw = text_size(F_LABEL, 13, t).x;
        dl->AddRect(P(x + w - 24 - tw - 24, y + 20), P(x + w - 24, y + 48), col, 14 * g_s, 0, 1.3f * g_s);
        text(dl, F_LABEL, 13, x + w - 24 - tw - 12, y + 34 - text_size(F_LABEL, 13, t).y / 2, col, t);
    }

    float gap = 14, c2 = (CW - gap) / 2, X2 = L + c2 + gap, cy = y + 84;
    ImGui::PushFont(F_BODY);
    ImGui::SetWindowFontScale(1.15f);
    // nickname, level, shiny
    text(dl, F_SMALL, 11, L, cy - 1, C_MUTED, TR("Nickname (empty: the species' name)", "Apelido (vazio: nome da espécie)"));
    char nick[64];
    snprintf(nick, sizeof nick, "%s", v.nickname.c_str());
    if (pk_text("##nick", L, cy + 16, c2, nick, sizeof nick, false, en, TR("Nickname", "Apelido"))) v.nickname = nick;
    text(dl, F_SMALL, 11, X2, cy - 1, C_MUTED, TR("Level", "Nível"));
    pk_number("##level", X2, cy + 16, 90, &v.level, 1, 100, en, TR("Level", "Nível"));
    text(dl, F_SMALL, 11, X2 + 120, cy - 1, C_MUTED, TR("Shiny", "Shiny"));
    ImGui::BeginDisabled(!en);
    toggle("##shiny", &v.shiny, X2 + 120, cy + 15);
    ImGui::EndDisabled();
    cy += 50;
    int nature = v.nature;
    if (pk_pick(dl, "nature", TR("Nature", "Natureza"), L, cy, c2, &nature, g_pk.cat.natures, NULL, en)) {
        if (v.stat_nature == v.nature) v.stat_nature = nature;  // (no mint used: they go together, as in the save)
        v.nature = nature;
    }
    pk_pick(dl, "mint", TR("Nature for stats (mint)", "Natureza dos status (mint)"), X2, cy, c2, &v.stat_nature, g_pk.cat.natures, NULL, en);
    cy += 50;
    std::vector<pk::Named> abilities;
    for (int k = 0; k < 3; k++) {
        const char *n = pk::name_of(g_pk.cat.abilities, now.abilities[k]);
        if (k == 1 && now.abilities[1] == now.abilities[0] && v.ability_slot != 1) continue;  // (just one normal ability)
        abilities.push_back({k, std::string(n ? n : "?") + (k == 2 ? TR(" (hidden)", " (oculta)") : "")});
    }
    pk_pick(dl, "ability", TR("Ability", "Habilidade"), L, cy, c2, &v.ability_slot, abilities, NULL, en);
    pk_pick(dl, "item", TR("Held item", "Item"), X2, cy, c2, &v.item, g_pk.cat.items, TR("None", "Nenhum"), en);
    cy += 50;
    pk_pick(dl, "tera", TR("Tera Type", "Tera Type"), L, cy, c2, &v.tera, g_pk.cat.types, NULL, en && base->tera_editable);
    pk_pick(dl, "ball", TR("Ball", "Bola"), X2, cy, c2, &v.ball, g_pk.cat.balls, NULL, en);
    cy += 50;
    text(dl, F_SMALL, 11, L, cy - 1, C_MUTED, TR("Moves", "Golpes"));
    {   // a small switch at the line's end
        const char *t = TR("Show illegal moves", "Mostrar golpes ilegais");
        float tw = text_size(F_SMALL, 11, t).x, sx = L + CW - 28, sy = cy - 2;
        ImGui::SetCursorScreenPos(P(sx - tw - 8, sy));
        if (ui_invisible_button("##illegal_moves", S(tw + 36, 15), ImGuiButtonFlags_EnableNav)) g_pk.illegal_moves = !g_pk.illegal_moves;
        bool hot = item_hot(), on = g_pk.illegal_moves;
        text(dl, F_SMALL, 11, sx - tw - 8, cy - 1, hot || on ? C_TEXT : C_MUTED, t);
        dl->AddRectFilled(P(sx, sy), P(sx + 28, sy + 15), on ? C_RED : IM_COL32(255, 255, 255, hot ? 70 : 46), 7.5f * g_s);
        dl->AddCircleFilled(P(on ? sx + 20.5f : sx + 7.5f, sy + 7.5f), 5.5f * g_s, on ? IM_COL32(255, 255, 255, 255) : C_SOFT);
    }
    cy += 16;
    for (int k = 0; k < 4; k++) {
        char id[8];
        snprintf(id, sizeof id, "move%d", k);
        // what it can learn as it is now (all of the game's with the switch on), less what the other three already are
        std::vector<pk::Named> moves;
        for (auto &m : g_pk.cat.moves) {
            bool other = false;
            for (int i = 0; i < 4; i++) other |= i != k && v.moves[i] == m.id;
            if (!other && (g_pk.illegal_moves || now.can_learn(m.id))) moves.push_back(m);
        }
        const pk::Named *cur = pk::entry_of(g_pk.cat.moves, v.moves[k]);
        pk_pick(dl, id, NULL, k & 1 ? X2 : L, cy + (k / 2) * 33, c2, &v.moves[k], moves, "—", en, cur,
                v.moves[k] && !waiting && !base->egg && !now.can_learn(v.moves[k]));
    }
    cy += 74;
    // IVs, EVs and the stats they give
    float lab = 42, sw = (CW - lab - 62) / 6;
    int evs = 0;
    for (int k = 0; k < 6; k++) {
        float sx = L + lab + k * sw;
        char id[8], st[12];
        // the stat's name says what the nature does to it, and a click changes that (mouse only: the lists above do the same)
        int up = pk::nature_up(v.stat_nature), down = pk::nature_down(v.stat_nature);
        std::string nm = std::string(pk_stat(k)) + (k && k == up ? " +" : k && k == down ? " -" : "");
        bool hot = false;
        if (k && en) {
            snprintf(id, sizeof id, "##st%d", k);
            ImGui::SetCursorScreenPos(P(sx, cy - 4));
            bool hit = ui_invisible_button(id, S(sw - 6, 18), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
            hot = ImGui::IsItemHovered();
            if (hit) v.stat_nature = pk::nature_click(v.stat_nature, k, !ImGui::IsMouseReleased(ImGuiMouseButton_Right));
            if (hot) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("%s", TR("Left click: raise (+) · right click: lower (-)\nChanges the nature for stats (mint)",
                                           "Botão esquerdo: aumenta (+) · direito: diminui (-)\nMuda a natureza dos status (mint)"));
            }
        }
        text(dl, F_SMALL, 11, sx + 2, cy - 1, k && k == up ? C_GREEN : k && k == down ? C_RED : hot ? C_TEXT : C_MUTED, nm.c_str());
        snprintf(id, sizeof id, "##iv%d", k);
        pk_number(id, sx, cy + 15, sw - 6, &v.ivs[k], 0, 31, en, "IV");
        snprintf(id, sizeof id, "##ev%d", k);
        pk_number(id, sx, cy + 46, sw - 6, &v.evs[k], 0, pk::ev_cap(v.evs, k), en, "EV");
        ImVec2 e0 = P(sx, cy + 46), e1 = P(sx + sw - 6, cy + 73);
        if (en && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(e0, e1)) {
            int cap = pk::ev_cap(v.evs, k);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && v.evs[k] != cap) {
                v.evs[k] = cap;
                if (ImGuiInputTextState *s = ImGui::GetInputTextState(ImGui::GetID(id))) s->ReloadUserBufAndSelectAll();
            }
            if (v.evs[k] != cap) ImGui::SetTooltip(TR("Right click: %d, the most that fits", "Botão direito: %d, o máximo que cabe"), cap);
        }
        evs += v.evs[k];
        snprintf(st, sizeof st, "%d", now.stats[k]);
        text(dl, F_LABEL, 13, sx + 8, cy + 76, now.stats[k] != base->stats[k] ? C_GOLD_HI : C_TEXT, st);
    }
    text(dl, F_LABEL, 12, L, cy + 20, C_SOFT, TR("IVs", "IVs"));
    text(dl, F_LABEL, 12, L, cy + 51, C_SOFT, TR("EVs", "EVs"));
    text(dl, F_LABEL, 12, L, cy + 77, C_SOFT, TR("Stats", "Status"));
    if (button("##max_ivs", TR("Max", "Máx"), L + CW - 58, cy + 15, 58, 27, BTN_SECONDARY, en, IC_NONE, F_LABEL, 12))
        for (int &i : v.ivs) i = 31;
    if (button("##clear_evs", TR("Clear", "Zerar"), L + CW - 58, cy + 46, 58, 27, BTN_SECONDARY, en, IC_NONE, F_LABEL, 12))
        for (int &i : v.evs) i = 0;
    char tot[24];
    snprintf(tot, sizeof tot, "%d/510", evs);
    text(dl, F_SMALL, 11, L + CW - 56, cy + 78, evs > 510 ? C_RED : evs == 510 ? C_GOLD_HI : C_MUTED, tot);
    cy += 102;
    ImGui::SetWindowFontScale(1);
    ImGui::PopFont();

    if (!(v == before)) {
        if (v == base->v) g_pk.edits.erase(g_pk.sel);
        else g_pk.edits[g_pk.sel] = v;
        pk_edited();
    }

    // what is wrong, else a word about the state
    float by = y + h - 54;
    ImGui::SetCursorScreenPos(P(L, cy));
    ImGui::BeginChild("##issues", S(CW, by - cy - 6), 0, ImGuiWindowFlags_NavFlattened);
    ImDrawList *il = ImGui::GetWindowDrawList();
    std::string why;
    ImU32 col = C_MUTED;
    if (base->egg) why = TR("Eggs can't be edited.", "Ovos não podem ser editados.");
    else if (base->locked) why = TR("Registered for a competition: locked by the game.", "Inscrito numa competição: bloqueado pelo jogo.");
    else if (!g_pk.refused.empty()) why = std::string(TR("Can't be saved: ", "Não dá para salvar: ")) + g_pk.refused, col = C_RED;
    else if (!now.legal) {
        for (auto &i : now.issues) why += (why.empty() ? "" : "\n") + i;
        col = C_RED;
    }
    if (!why.empty()) {
        ImVec2 o = ImGui::GetCursorScreenPos();
        float fs = 12 * g_fb * g_s;
        ImVec2 ts = F_BODY->CalcTextSizeA(fs, FLT_MAX, (CW - 16) * g_s, why.c_str());
        il->AddText(F_BODY, fs, o, col, why.c_str(), NULL, (CW - 16) * g_s);
        ImGui::Dummy(ts);
    }
    ImGui::EndChild();
    ImGui::PopID();

    char lbl[48];
    size_t n = g_pk.edits.size();
    bool idle = g_pkj.state == 0;
    if (button("##discard", TR("Undo this one", "Desfazer este"), L, by, 0, 40, BTN_SECONDARY, g_pk.edits.count(g_pk.sel) && !saving, IC_RESTORE, F_LABEL, 14))
        g_pk.edits.erase(g_pk.sel), g_pk.preview.erase(g_pk.sel), pk_edited();
    float dx = L + ImGui::GetItemRectSize().x / g_s + 10;
    if (n > 1 && button("##discard_all", TR("Undo all", "Desfazer tudo"), dx, by, 0, 40, BTN_GHOST, !saving, IC_NONE, F_LABEL, 14)) pk_drop_edits();
    if (saving) snprintf(lbl, sizeof lbl, "%s", TR("Saving...", "Salvando..."));
    else if (n > 1) snprintf(lbl, sizeof lbl, TR("Save %d Pokémon", "Salvar %d Pokémon"), (int)n);
    else snprintf(lbl, sizeof lbl, "%s", TR("Save", "Salvar"));
    if (button("##save", lbl, L + CW - 220, by, 220, 40, BTN_PRIMARY, n && idle && !waiting && g_pk.refused.empty(), IC_SAVE, F_LABEL, 15))
        g_pk.msg.clear(), pk_start(PKJ_APPLY);
}

// the page; bar: the status line at the window's bottom
static void pokemon_page(ImDrawList *dl, Status &bar) {
    if (g_pk.slot.empty()) g_pk.slot = active_slot_name();
    g_pk_icons_left = 6;
    if (g_party_icons_proc && plat_proc_wait(g_party_icons_proc, false) >= 0)
        g_party_icons_proc = 0, g_party_icons.clear(), g_party_species_map_loaded = false;  // (as party_panel)
    party_icons_kick();
    pk_update();
    float x = 36, y = 76, h = H_ - 134, lw = fminf(560, W_ * 0.45f), rx = x + lw + 14, rw = W_ - 36 - rx;
    panel(dl, x, y, lw, h);
    text(dl, F_H2, 24, x + 22, y + 14, C_TEXT, TR("Pokémon", "Pokémon"));
    struct { const char *slot, *label; } games[2] = {{"violet", "Violet"}, {"scarlet", "Scarlet"}};
    for (int i = 0; i < 2; i++) {
        bool on = g_pk.slot == games[i].slot;
        float bw = 92, bx = x + lw - 22 - (2 - i) * (bw + 6) + 6;
        ImGui::SetCursorScreenPos(P(bx, y + 16));
        ImGui::BeginDisabled(g_pkj.state != 0 && g_pkj.kind == PKJ_APPLY);
        if (ui_invisible_button(games[i].slot, S(bw, 30), ImGuiButtonFlags_EnableNav) && !on) {
            g_pk.slot = games[i].slot;
            g_pk.loaded = g_pk.has_sel = false, g_pk.box = g_pk.find_page = 0;
            g_pk.key.clear(), g_pk.tried.clear(), g_pk.error.clear(), g_pk.msg.clear();
            pk_drop_edits();
            on = true;
        }
        ImGui::EndDisabled();
        bool hot = item_hot();
        dl->AddRectFilled(P(bx, y + 16), P(bx + bw, y + 46), on ? (i ? IM_COL32(218, 86, 72, 235) : IM_COL32(138, 102, 224, 235))
                                                            : IM_COL32(255, 255, 255, hot ? 34 : 14), 8 * g_s);
        ImVec2 ts = text_size(F_LABEL, 13, games[i].label);
        text(dl, F_LABEL, 13, bx + (bw - ts.x) / 2, y + 31 - ts.y / 2, on ? IM_COL32(255, 255, 255, 255) : C_SOFT, games[i].label);
    }
    bar = {C_TEAL, TR("A backup is made before every save · legality by PKHeX.Core", "Um backup é feito antes de cada gravação · legalidade pelo PKHeX.Core")};
    if (!g_pk.msg.empty()) bar = {g_pk.msg_bad ? C_RED : C_GREEN, g_pk.msg};
    if (!g_pk.loaded) {
        text(dl, F_BODY, 14, x + 24, y + 70, g_pk.error.empty() ? C_SOFT : C_GOLD_HI,
             g_pk.error.empty() ? TR("Reading the save...", "Lendo o save...") : g_pk.error.c_str(), lw - 48);
        return;
    }
    // the search, over every box and the party
    pk::Find find;
    float fx = x + 132, fw = x + lw - 226 - fx;
    bool was_on = g_pk.find[0] || g_pk.find_shiny || g_pk.find_illegal;
    ImGui::PushFont(F_BODY);
    ImGui::SetWindowFontScale(1.1f);
    if (pk_text("##find_mon", fx, y + 18, fw, g_pk.find, sizeof g_pk.find, false, true, TR("Find a Pokémon", "Buscar Pokémon"),
                TR("Search...", "Buscar..."))) g_pk.find_page = 0;
    ImGui::SetWindowFontScale(1);
    ImGui::PopFont();
    int shinies = 0, illegals = 0;
    for (auto &m : g_pk.save.mons) shinies += !m.egg && m.v.shiny, illegals += !m.egg && !m.legal;
    float left = pk_chip(dl, "##find_illegal", TR("Not legal", "Ilegais"), illegals, &g_pk.find_illegal, x + lw - 22, y + 54, C_RED);
    left = pk_chip(dl, "##find_shiny", TR("Shiny", "Shiny"), shinies, &g_pk.find_shiny, left - 6, y + 54, C_GOLD_HI);
    if (was_on) {
        bool clear = false;
        pk_chip(dl, "##find_clear", TR("Clear the search", "Limpar busca"), -1, &clear, left - 6, y + 54, C_TEXT);
        if (clear) g_pk.find[0] = 0, g_pk.find_shiny = g_pk.find_illegal = false;
    }
    find.text = pk::fold(g_pk.find), find.shiny = g_pk.find_shiny, find.illegal = g_pk.find_illegal;
    if (was_on && !find.on() && g_pk.has_sel && g_pk.sel.first >= 0) g_pk.box = g_pk.sel.first;  // (back to the boxes: the picked one's)

    float gap = 6, cw = (lw - 44 - gap * 5) / 6, cy = y + 58;
    text(dl, F_SMALL, 12, x + 22, cy, C_GOLD_HI, TR("PARTY", "TIME"));
    cy += 20;
    for (int i = 0; i < 6; i++) pk_cell(dl, -1, i, x + 22 + i * (cw + gap), cy, cw, 66);
    cy += 78;
    float ch = (y + h - 18 - (cy + 42) - gap * 4) / 5;
    if (find.on()) {
        std::vector<PkSlot> hits;
        for (auto &m : g_pk.save.mons) {
            auto e = g_pk.edits.find({m.box, m.slot});
            auto p = g_pk.preview.find({m.box, m.slot});
            if (pk::found(find, m, e != g_pk.edits.end() ? &e->second : NULL, p != g_pk.preview.end() ? &p->second : NULL))
                hits.push_back({m.box, m.slot});
        }
        int n = (int)hits.size(), pages = n ? (n + 29) / 30 : 1;
        if (g_pk.find_page >= pages) g_pk.find_page = pages - 1;
        if (button("##find_prev", "‹", x + 22, cy, 40, 32, BTN_SECONDARY, pages > 1, IC_NONE, F_LABEL, 18)) g_pk.find_page = (g_pk.find_page + pages - 1) % pages;
        if (button("##find_next", "›", x + lw - 62, cy, 40, 32, BTN_SECONDARY, pages > 1, IC_NONE, F_LABEL, 18)) g_pk.find_page = (g_pk.find_page + 1) % pages;
        std::string t = n ? std::to_string(n) + TR(" found", n == 1 ? " encontrado" : " encontrados") : TR("Nothing found", "Nada encontrado");
        if (pages > 1) t += " · " + std::to_string(g_pk.find_page + 1) + "/" + std::to_string(pages);
        ImVec2 ts = text_size(F_LABEL, 14, t.c_str());
        text(dl, F_LABEL, 14, x + (lw - ts.x) / 2, cy + 16 - ts.y / 2, n ? C_TEXT : C_SOFT, t.c_str());
        ImGui::PushID("found");  // (the party's are on the page twice)
        for (int s = 0; s < 30 && g_pk.find_page * 30 + s < n; s++) {
            PkSlot at = hits[(size_t)(g_pk.find_page * 30 + s)];
            pk_cell(dl, at.first, at.second, x + 22 + (s % 6) * (cw + gap), cy + 42 + (s / 6) * (ch + gap), cw, ch);
        }
        ImGui::PopID();
        pk_editor(dl, rx, y, rw, h);
        return;
    }
    int boxes = g_pk.save.boxes;
    if (button("##box_prev", "‹", x + 22, cy, 40, 32, BTN_SECONDARY, true, IC_NONE, F_LABEL, 18)) g_pk.box = (g_pk.box + boxes - 1) % boxes;
    if (button("##box_next", "›", x + lw - 62, cy, 40, 32, BTN_SECONDARY, true, IC_NONE, F_LABEL, 18)) g_pk.box = (g_pk.box + 1) % boxes;
    std::vector<pk::Named> names;
    for (int b = 0; b < boxes; b++) {
        int n = 0;
        for (auto &m : g_pk.save.mons) n += m.box == b;
        names.push_back({b, pk_box_name(b) + "  (" + std::to_string(n) + ")"});
    }
    ImGui::PushFont(F_BODY);
    pk_pick(dl, "box", NULL, x + 72, cy + 2, lw - 144, &g_pk.box, names, NULL, true);
    ImGui::PopFont();
    cy += 42;
    for (int s = 0; s < g_pk.save.slots; s++)
        pk_cell(dl, g_pk.box, s, x + 22 + (s % 6) * (cw + gap), cy + (s / 6) * (ch + gap), cw, ch);
    pk_editor(dl, rx, y, rw, h);
}
