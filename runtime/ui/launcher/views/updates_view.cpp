#include "updates_view.h"

#include "../../cjk_font.h"
#include "../../design/icons.h"
#include "../../design/theme.h"
#include "../../design/tokens.h"
#include "../components/primitives.h"
#include "../components/progress.h"

#include "imgui.h"
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

extern "C" {
#include "log_private.h"
#include "settings.h"
}

namespace launcher::views {

namespace {

std::string redact_display_path(const std::string &in) {
    if (in.empty()) return "—";
    size_t need = log_private(in.c_str(), nullptr, 0);
    std::string out(need, '\0');
    log_private(in.c_str(), out.data(), need + 1);
    return out;
}

std::string join_spans_plain(const std::vector<UpdaterMdSpan> &spans) {
    std::string out;
    for (const auto &s : spans) out += s.text;
    return out;
}

void draw_section_medallion(ImDrawList *dl, ImVec2 p, ui_design::Icon icon, const ImVec4 &col) {
    const auto &t = ui_design::tokens();
    const float med = ui_design::sc(30.0f);
    const float rad = ui_design::sc(ui_design::RAD_MD);
    dl->AddRectFilled(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.surface_2), rad);
    dl->AddRect(p, ImVec2(p.x + med, p.y + med), ui_design::to_u32(t.border_subtle), rad, 0, 1.0f);
    ui_design::draw_icon(dl, icon, ImVec2(p.x + med * 0.5f, p.y + med * 0.5f), ui_design::sc(15.0f), ui_design::to_u32(col));
}

void render_inline_md(LauncherController &ctrl, const std::vector<UpdaterMdSpan> &spans,
                      const ui_design::FontSet &fonts) {
    const auto &t = ui_design::tokens();
    if (spans.size() == 1 && spans[0].kind == UPD_SPAN_TEXT) {
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s", spans[0].text.c_str());
        ImGui::PopStyleColor();
        return;
    }
    // Word-level inline span flow so bold/code/link spans wrap cleanly at any width without overflowing.
    const float start_x = ImGui::GetCursorPosX();
    const float max_x = start_x + std::max(ui_design::sc(60.0f), ImGui::GetContentRegionAvail().x);
    bool at_line_start = true;
    for (const auto &r : spans) {
        const bool use_bold = (r.kind == UPD_SPAN_BOLD && fonts.body_bold != nullptr);
        if (use_bold) ImGui::PushFont(fonts.body_bold);
        const ImVec4 col = (r.kind == UPD_SPAN_BOLD) ? t.text_primary
                         : (r.kind == UPD_SPAN_CODE) ? t.status_info
                         : (r.kind == UPD_SPAN_LINK) ? t.cta_primary
                                                     : t.text_secondary;
        ImGui::PushStyleColor(ImGuiCol_Text, col);

        const std::string &txt = r.text;
        size_t pos = 0;
        while (pos < txt.size()) {
            size_t end = pos;
            while (end < txt.size() && txt[end] != ' ' && txt[end] != '\n') end++;
            while (end < txt.size() && txt[end] == ' ') end++;
            const bool has_nl = (end < txt.size() && txt[end] == '\n');
            const char *chunk_b = txt.data() + pos;
            const char *chunk_e = txt.data() + end;
            const float cw = ImGui::CalcTextSize(chunk_b, chunk_e, false).x;

            if (!at_line_start) {
                ImGui::SameLine(0.0f, 0.0f);
                if (ImGui::GetCursorPosX() + cw > max_x) {
                    ImGui::NewLine();
                    ImGui::SetCursorPosX(start_x);
                }
            }
            ImGui::TextUnformatted(chunk_b, chunk_e);
            if (r.kind == UPD_SPAN_LINK) {
                if (ImGui::IsItemHovered()) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    if (!r.url.empty()) ImGui::SetTooltip("%s", r.url.c_str());
                }
                if (ImGui::IsItemClicked() && !r.url.empty()) {
                    ctrl.request_open_url(r.url);
                }
            }
            at_line_start = has_nl;
            pos = has_nl ? (end + 1) : end;
        }
        ImGui::PopStyleColor();
        if (use_bold) ImGui::PopFont();
    }
}

void render_updates_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const auto &us = st.updater_snapshot;

    if (st.update_recovery_blocked) {
        const char *msg = !st.update_recovery_error.empty()
                              ? st.update_recovery_error.c_str()
                              : UI_TR("An interrupted update left this installation incomplete. Restore the backup or reinstall before playing.",
                                      "Uma atualização interrompida deixou esta instalação incompleta. Restaure o backup ou reinstale antes de jogar.");
        if (ui::banner("##upd_rec_banner", ui::SemanticTone::Danger,
                       UI_TR("Update recovery required — Play disabled",
                             "Recuperação de atualização necessária — Jogar desativado"),
                       msg, UI_TR("Restore previous version", "Restaurar versão anterior"))) {
            ctrl.request_update_recovery();
        }
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
    }

    if (!st.update_notice.empty()) {
        ui::banner("##upd_notice_banner", ui::SemanticTone::Info,
                   UI_TR("Update notice", "Aviso de atualização"), st.update_notice.c_str());
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
    }

    // ---- 1. Status & Action Card
    const bool has_upd = (us.state == UPD_CHK_AVAILABLE && !st.update_suppressed);
    const std::optional<ImVec4> card_acc =
        has_upd ? std::optional<ImVec4>(t.status_warning) : std::optional<ImVec4>(t.cta_primary);
    if (ui::card_begin("##upd_status_card", ImVec2(0.0f, 0.0f), card_acc, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        const ImVec4 wash_col = has_upd ? t.status_warning : t.cta_primary;
        if (ws.y > ui_design::sc(16.0f)) {
            dl->AddRectFilledMultiColor(ImVec2(wp.x + 1.5f, wp.y + 1.5f),
                                        ImVec2(wp.x + ws.x - 1.5f, wp.y + std::min(ws.y - 1.5f, ui_design::sc(64.0f))),
                                        ui_design::to_u32(ui_design::with_alpha(wash_col, has_upd ? 0.12f : 0.07f)),
                                        ui_design::to_u32(ui_design::with_alpha(wash_col, has_upd ? 0.12f : 0.07f)),
                                        ui_design::to_u32(ui_design::with_alpha(wash_col, 0.0f)),
                                        ui_design::to_u32(ui_design::with_alpha(wash_col, 0.0f)));
        }

        draw_section_medallion(dl, ImGui::GetCursorScreenPos(), ui_design::Icon::Updates, wash_col);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(30.0f) + ui_design::sc(ui_design::SP_3));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(4.0f));
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Application Updates", "Atualizações do aplicativo"));
        if (fonts.h2) ImGui::PopFont();

        const char *status_lbl = UI_TR("Up to date", "Atualizado");
        ui::SemanticTone tone = ui::SemanticTone::Success;
        std::optional<ui_design::Icon> status_ic = ui_design::Icon::Check;
        if (st.update_suppressed) {
            status_lbl = UI_TR("Managed externally", "Gerenciado externamente");
            tone = ui::SemanticTone::Neutral;
            status_ic = std::nullopt;
        } else if (us.state == UPD_CHK_CHECKING) {
            status_lbl = UI_TR("Checking...", "Verificando...");
            tone = ui::SemanticTone::Info;
            status_ic = ui_design::Icon::Refresh;
        } else if (us.state == UPD_CHK_AVAILABLE) {
            status_lbl = UI_TR("Update available", "Atualização disponível");
            tone = ui::SemanticTone::Warning;
            status_ic = ui_design::Icon::Updates;
        } else if (us.state == UPD_CHK_OFFLINE || us.state == UPD_CHK_RATE_LIMITED || us.state == UPD_CHK_HTTP_ERROR) {
            status_lbl = UI_TR("Check failed", "Falha na verificação");
            tone = ui::SemanticTone::Danger;
            status_ic = ui_design::Icon::Error;
        }

        const float badge_est = ImGui::CalcTextSize(status_lbl).x + (status_ic ? ui_design::sc(36.0f) : ui_design::sc(22.0f));
        ui::align_right(badge_est);
        ui::badge(status_lbl, tone, status_ic);

        ui::divider(ui_design::SP_3);

        // Recessed version & channel metadata well
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_3), ui_design::sc(ui_design::SP_2)));
        if (ImGui::BeginChild("##upd_meta_well", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ui::kv_row(UI_TR("Installed version", "Versão instalada"), st.current_version.c_str());
            ui::kv_row(us.is_prerelease_channel ? UI_TR("Latest pre-release", "Última pré-versão")
                                                : UI_TR("Latest stable", "Última versão estável"),
                       !us.latest_tag.empty() ? us.latest_tag.c_str() : "—",
                       has_upd ? std::optional<ImVec4>(t.status_warning) : std::nullopt);
            ui::kv_row(UI_TR("Channel", "Canal"),
                       us.is_prerelease_channel ? UI_TR("Pre-release", "Pré-versão") : UI_TR("Stable", "Estável"),
                       std::nullopt, false);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        if (!us.error.empty()) {
            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
            ui::banner("##upd_chk_err", ui::SemanticTone::Danger,
                       UI_TR("Could not check for updates", "Não foi possível verificar atualizações"),
                       us.error.c_str());
        }
        if (!us.install_error.empty()) {
            ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));
            ui::banner("##upd_inst_err", ui::SemanticTone::Danger,
                       UI_TR("Update error", "Erro na atualização"),
                       us.install_error.c_str());
        }

        ui::divider(ui_design::SP_3);

        const float btn_h = ui_design::sc(36.0f);
        const bool installing_busy = (us.install_state == UPD_INST_DOWNLOADING || us.install_state == UPD_INST_VERIFYING);
        if (has_upd) {
            const bool can_self_update =
                (us.install_kind == UPD_INSTALL_WINDOWS_ZIP || us.install_kind == UPD_INSTALL_LINUX_APPIMAGE);
            if (can_self_update) {
                const bool is_win = (us.install_kind == UPD_INSTALL_WINDOWS_ZIP);
                const std::string &asset_url = is_win ? us.windows_asset_url : us.linux_asset_url;
                if (us.install_state == UPD_INST_DOWNLOADING) {
                    float frac = us.total_bytes > 0
                                     ? std::clamp(static_cast<float>(us.downloaded_bytes) / static_cast<float>(us.total_bytes),
                                                  0.0f, 1.0f)
                                     : -1.0f;
                    char pbuf[64];
                    if (us.total_bytes > 0) {
                        std::snprintf(pbuf, sizeof pbuf, "%.1f / %.1f MB",
                                      static_cast<double>(us.downloaded_bytes) / 1e6,
                                      static_cast<double>(us.total_bytes) / 1e6);
                    } else {
                        std::snprintf(pbuf, sizeof pbuf, "%.1f MB",
                                      static_cast<double>(us.downloaded_bytes) / 1e6);
                    }
                    ui::progress_bar(frac, pbuf, 8.0f);
                    ImGui::Spacing();
                    if (ui::button("##upd_cancel_dl", UI_TR("Cancel Download", "Cancelar download"),
                                   ui::ButtonVariant::Secondary, true, ui_design::Icon::Close, 0.0f, btn_h)) {
                        ctrl.request_cancel_update_download();
                    }
                } else if (us.install_state == UPD_INST_VERIFYING) {
                    ui::banner("##upd_verifying", ui::SemanticTone::Info,
                               UI_TR("Verifying SHA-256 checksum...", "Verificando checksum SHA-256..."),
                               UI_TR("Do not close the application while verification completes.",
                                     "Não feche o aplicativo enquanto a verificação termina."));
                } else if (us.install_state == UPD_INST_STAGED) {
                    ui::banner("##upd_staged", ui::SemanticTone::Success,
                               UI_TR("Update verified (SHA-256 OK)", "Atualização verificada (SHA-256 OK)"),
                               is_win ? UI_TR("Verified (SHA-256 OK). Ready to install update and restart.",
                                              "Verificado (SHA-256 OK). Pronto para instalar a atualização e reiniciar.")
                                      : UI_TR("Verified (SHA-256 OK). Ready to replace AppImage and restart.",
                                              "Verificado (SHA-256 OK). Pronto para substituir o AppImage e reiniciar."));
                    ImGui::Spacing();
                    if (ui::button("##upd_apply_now", UI_TR("Install & Restart", "Instalar e reiniciar"),
                                   ui::ButtonVariant::HeroPlay, true, ui_design::Icon::Refresh, 0.0f, btn_h)) {
                        ctrl.request_apply_staged_update();
                    }
                    ui::same_row(ui::button_width(UI_TR("Download & Update", "Baixar e atualizar"), true), ui_design::sc(ui_design::SP_2));
                } else if (!asset_url.empty() && !us.sha256sums_url.empty()) {
                    if (ui::button("##upd_download", UI_TR("Download & Update", "Baixar e atualizar"),
                                   ui::ButtonVariant::HeroPlay, true, ui_design::Icon::Updates, 0.0f, btn_h)) {
                        ctrl.open_confirm_install_update();
                    }
                    ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
                }
            } else if (!us.install_reason.empty()) {
                if (fonts.caption) ImGui::PushFont(fonts.caption);
                ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
                ImGui::TextWrapped("%s", us.install_reason.c_str());
                ImGui::PopStyleColor();
                if (fonts.caption) ImGui::PopFont();
                ImGui::Spacing();
            }
        }

        if (!installing_busy) {
            if (ui::button("##upd_check_btn",
                           us.state == UPD_CHK_CHECKING ? UI_TR("Checking...", "Verificando...")
                                                        : UI_TR("Check for updates", "Verificar atualizações"),
                           has_upd ? ui::ButtonVariant::Secondary : ui::ButtonVariant::Primary,
                           us.state != UPD_CHK_CHECKING, ui_design::Icon::Refresh, 0.0f, btn_h)) {
                ctrl.request_check_updates();
            }
            if (!us.html_url.empty()) {
                ui::same_row(ui::button_width(UI_TR("Open GitHub Release", "Abrir no GitHub"), true), ui_design::sc(ui_design::SP_2));
                if (ui::button("##upd_open_gh", UI_TR("Open GitHub Release", "Abrir no GitHub"),
                               ui::ButtonVariant::Secondary, true, ui_design::Icon::ExternalLink, 0.0f, btn_h)) {
                    ctrl.request_open_url(us.html_url);
                }
            }
        }
    }
    ui::card_end();

    // ---- 2. Release Notes Card
    if (!us.notes.empty()) {
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));
        if (ui::card_begin("##upd_notes_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
            if (fonts.h2) ImGui::PushFont(fonts.h2);
            ImGui::TextColored(t.text_primary, "%s", UI_TR("Release Notes", "Notas da versão"));
            if (fonts.h2) ImGui::PopFont();
            ui::divider(ui_design::SP_3);

            static std::string cached_md;
            static std::vector<UpdaterMdBlock> cached_blocks;
            if (cached_md != us.notes) {
                cached_md = us.notes;
                cached_blocks = ctrl.parse_update_markdown(us.notes);
            }

            ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
            ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_3)));
            if (ImGui::BeginChild("##upd_notes_scroll", ImVec2(0.0f, ui_design::sc(260.0f)), true,
                                  ImGuiWindowFlags_AlwaysUseWindowPadding)) {
                for (const auto &blk : cached_blocks) {
                    if (blk.kind == UPD_MD_HEADING1 || blk.kind == UPD_MD_HEADING2) {
                        ImGui::Spacing();
                        if (fonts.h2) ImGui::PushFont(fonts.h2);
                        ImGui::TextColored(t.text_primary, "%s", join_spans_plain(blk.spans).c_str());
                        if (fonts.h2) ImGui::PopFont();
                    } else if (blk.kind == UPD_MD_HEADING3) {
                        ImGui::Spacing();
                        if (fonts.body_bold) ImGui::PushFont(fonts.body_bold);
                        ImGui::TextColored(t.text_primary, "%s", join_spans_plain(blk.spans).c_str());
                        if (fonts.body_bold) ImGui::PopFont();
                    } else if (blk.kind == UPD_MD_BULLET) {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        if (!blk.spans.empty()) render_inline_md(ctrl, blk.spans, fonts);
                    } else if (blk.kind == UPD_MD_CODE) {
                        ImGui::PushStyleColor(ImGuiCol_Text, t.status_info);
                        ImGui::TextWrapped("%s", join_spans_plain(blk.spans).c_str());
                        ImGui::PopStyleColor();
                    } else if (blk.kind == UPD_MD_QUOTE) {
                        ImGui::Indent(ui_design::sc(12.0f));
                        ImGui::PushStyleColor(ImGuiCol_Text, t.text_muted);
                        ImGui::TextWrapped("%s", join_spans_plain(blk.spans).c_str());
                        ImGui::PopStyleColor();
                        ImGui::Unindent(ui_design::sc(12.0f));
                    } else {
                        if (!blk.spans.empty()) render_inline_md(ctrl, blk.spans, fonts);
                    }
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);
        }
        ui::card_end();
    }
}

void render_diagnostics_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const auto &d = st.diagnostics;

    // ---- 1. System & Environment Card
    if (ui::card_begin("##diag_sys_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        draw_section_medallion(ImGui::GetWindowDrawList(), ImGui::GetCursorScreenPos(),
                               ui_design::Icon::Tools, t.cta_primary);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(30.0f) + ui_design::sc(ui_design::SP_3));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(4.0f));
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("System & Runtime Summary", "Resumo do sistema e runtime"));
        if (fonts.h2) ImGui::PopFont();
        ui::divider(ui_design::SP_3);

        // Recessed metadata well (user home names redacted via log_private for safe screenshot/issue sharing)
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_3), ui_design::sc(ui_design::SP_2)));
        if (ImGui::BeginChild("##diag_sys_well", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ui::kv_row(UI_TR("Version", "Versão"),
                       !d.app_version.empty() ? d.app_version.c_str() : st.current_version.c_str());
            ui::kv_row(UI_TR("Operating System", "Sistema operacional"),
                       !d.os_name.empty() ? d.os_name.c_str() : "—");
            ui::kv_row("CPU", !d.cpu_info.empty() ? d.cpu_info.c_str() : "—");
            std::string gpu_line = (!d.gpu_name.empty() ? d.gpu_name : std::string("—")) +
                                   " (" + (!d.graphics_backend.empty() ? d.graphics_backend : st.backend_name) + ")";
            ui::kv_row("GPU", gpu_line.c_str());
            ui::kv_row(UI_TR("Active Game", "Jogo ativo"),
                       !d.active_game.empty() ? d.active_game.c_str() : slot_display_name(st.active_game));
            ui::kv_row("GameLib ID", !d.gamelib_id.empty() ? d.gamelib_id.c_str() : "—");
            const std::string safe_root = redact_display_path(st.data_root);
            ui::kv_row(UI_TR("Data Folder", "Pasta de dados"), safe_root.c_str(), std::nullopt, false);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        ui::divider(ui_design::SP_3);

        const float btn_h = ui_design::sc(36.0f);
        if (ui::button("##diag_copy_btn", UI_TR("Copy Diagnostic Report", "Copiar relatório de diagnóstico"),
                       ui::ButtonVariant::Primary, true, ui_design::Icon::Copy, 0.0f, btn_h)) {
            ctrl.request_copy_diagnostics_report(true);
        }
        ui::same_row(ui::button_width(UI_TR("Locate Game Log", "Localizar log do jogo"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##diag_logs_btn", UI_TR("Locate Game Log", "Localizar log do jogo"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::Folder, 0.0f, btn_h)) {
            ctrl.request_open_logs_folder();
        }
        ui::same_row(ui::button_width(UI_TR("Open Data Folder", "Abrir pasta de dados"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##diag_data_btn", UI_TR("Open Data Folder", "Abrir pasta de dados"),
                       ui::ButtonVariant::Secondary, !st.data_root.empty(), ui_design::Icon::Folder, 0.0f, btn_h)) {
            ctrl.request_open_data_folder();
        }
    }
    ui::card_end();

    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    // ---- 2. Recent Log Tail Viewer Card (auto-refreshes on tab entry AND after in-place reboot / fresh ImGuiContext)
    static std::vector<std::string> log_lines;
    static std::string log_name;
    static int last_diag_frame = -100;
    static const ImGuiContext *last_diag_ctx = nullptr;
    auto refresh_log = [&]() {
        log_lines = ctrl.read_recent_log_lines(120);
        const std::string p = ctrl.latest_game_log_path();
        const size_t sep = p.find_last_of("/\\");
        log_name = (sep == std::string::npos) ? p : p.substr(sep + 1);
    };
    const ImGuiContext *cur_ctx = ImGui::GetCurrentContext();
    const int cur_frame = ImGui::GetFrameCount();
    if (cur_ctx != last_diag_ctx || cur_frame < last_diag_frame || cur_frame - last_diag_frame > 2 || last_diag_frame < 0) {
        refresh_log();
        last_diag_ctx = cur_ctx;
    }
    last_diag_frame = cur_frame;

    if (ui::card_begin("##diag_log_card", ImVec2(0.0f, 0.0f), std::nullopt, ImGuiWindowFlags_NoScrollbar)) {
        if (fonts.h2) ImGui::PushFont(fonts.h2);
        ImGui::TextColored(t.text_primary, "%s", UI_TR("Recent Log Output", "Log recente"));
        if (fonts.h2) ImGui::PopFont();

        if (!log_lines.empty()) {
            ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
            char lbuf[24];
            std::snprintf(lbuf, sizeof lbuf, "%zu", log_lines.size());
            ui::badge(lbuf, ui::SemanticTone::Neutral);
            if (!log_name.empty()) {
                ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_2));
                ImGui::TextColored(t.text_muted, "%s", log_name.c_str());
            }
        }

        const char *ref_lbl = UI_TR("Refresh", "Atualizar");
        const float btn_w = ImGui::CalcTextSize(ref_lbl).x + ui_design::sc(44.0f);
        ui::align_right(btn_w);
        if (ui::button("##diag_log_refresh", ref_lbl, ui::ButtonVariant::Secondary, true,
                       ui_design::Icon::Refresh, 0.0f, ui_design::sc(30.0f))) {
            refresh_log();
        }

        ui::divider(ui_design::SP_3);

        if (log_lines.empty()) {
            ui::empty_state("##diag_log_empty", ui_design::Icon::Updates,
                            UI_TR("No log file recorded yet", "Nenhum arquivo de log registrado ainda"),
                            UI_TR("Runtime and play session logs appear here once the game runs.",
                                  "Os logs de execução e das sessões de jogo aparecerão aqui após iniciar o jogo."));
        } else {
            ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_canvas);
            ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
            ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(12.0f), ui_design::sc(10.0f)));
            if (ImGui::BeginChild("##diag_log_scroll", ImVec2(0.0f, ui_design::sc(250.0f)), true,
                                  ImGuiWindowFlags_AlwaysUseWindowPadding | ImGuiWindowFlags_HorizontalScrollbar)) {
                if (fonts.caption) ImGui::PushFont(fonts.caption);
                for (const auto &line : log_lines) {
                    ImVec4 col = t.text_secondary;
                    if (line.find("ERROR") != std::string::npos || line.find("FAIL") != std::string::npos) {
                        col = t.status_danger;
                    } else if (line.find("WARN") != std::string::npos || line.find("[slow]") != std::string::npos) {
                        col = t.status_warning;
                    }
                    cjk_want(line.c_str(), nullptr);  // (folder and mod names)
                    ImGui::TextColored(col, "%s", line.c_str());
                }
                if (fonts.caption) ImGui::PopFont();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(3);
            ImGui::PopStyleColor(2);
        }
    }
    ui::card_end();
}

void render_about_subtab(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();

    if (ui::card_begin("##about_card", ImVec2(0.0f, 0.0f), t.cta_primary, ImGuiWindowFlags_NoScrollbar)) {
        ImDrawList *dl = ImGui::GetWindowDrawList();
        const ImVec2 wp = ImGui::GetWindowPos();
        const ImVec2 ws = ImGui::GetWindowSize();
        if (ws.y > ui_design::sc(16.0f)) {
            dl->AddRectFilledMultiColor(ImVec2(wp.x + 1.5f, wp.y + 1.5f),
                                        ImVec2(wp.x + ws.x - 1.5f, wp.y + std::min(ws.y - 1.5f, ui_design::sc(84.0f))),
                                        ui_design::to_u32(ui_design::with_alpha(t.cta_primary, 0.10f)),
                                        ui_design::to_u32(ui_design::with_alpha(t.cta_primary, 0.10f)),
                                        ui_design::to_u32(ui_design::with_alpha(t.cta_primary, 0.0f)),
                                        ui_design::to_u32(ui_design::with_alpha(t.cta_primary, 0.0f)));
        }

        // Authentic split Scarlet/Violet brand V mark + Display title + Version badge
        const ImVec2 bp = ImGui::GetCursorScreenPos();
        const float bsz = ui_design::sc(38.0f);
        ui_design::draw_brand_v_icon(dl, ImVec2(bp.x + bsz * 0.5f, bp.y + bsz * 0.5f), bsz);
        ImGui::Dummy(ImVec2(bsz + ui_design::sc(12.0f), bsz));
        ImGui::SameLine(0.0f, 0.0f);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(2.0f));
        if (fonts.display) ImGui::PushFont(fonts.display);
        ImGui::TextColored(t.text_primary, "PokeV-Recomp");
        if (fonts.display) ImGui::PopFont();

        ImGui::SameLine(0.0f, ui_design::sc(ui_design::SP_3));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_design::sc(8.0f));
        ui::badge(st.current_version.c_str(), ui::SemanticTone::Info);

        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_3)));
        if (fonts.body) ImGui::PushFont(fonts.body);
        ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
        ImGui::TextWrapped("%s",
                           UI_TR("Static-recompilation PC port of Pokémon Scarlet & Violet (4.0.0). No Nintendo files are included — players supply their own legally dumped game files.",
                                 "Port para PC por recompilação estática de Pokémon Scarlet & Violet (4.0.0). Nenhum arquivo da Nintendo está incluído — os jogadores fornecem seus próprios arquivos do jogo."));
        ImGui::PopStyleColor();
        if (fonts.body) ImGui::PopFont();

        ui::divider(ui_design::SP_4);

        if (fonts.kicker) ImGui::PushFont(fonts.kicker);
        ImGui::TextColored(t.text_muted, "%s", UI_TR("ATTRIBUTIONS & LIBRARIES", "ATRIBUIÇÕES E BIBLIOTECAS"));
        if (fonts.kicker) ImGui::PopFont();
        ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

        // Recessed attributions well
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t.bg_sidebar);
        ImGui::PushStyleColor(ImGuiCol_Border, t.border_subtle);
        ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_design::sc(ui_design::RAD_MD));
        ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_3), ui_design::sc(ui_design::SP_2)));
        if (ImGui::BeginChild("##about_attr_well", ImVec2(0.0f, 0.0f),
                              ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY,
                              ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
            ui::kv_row(UI_TR("Upstream Architecture", "Arquitetura base"), "LAS Recomp (peiikai) · PokeZ-ARecomp · PokeL-ARecomp");
            ui::kv_row(UI_TR("Save Legality & Editor", "Editor e legalidade de save"), "PKHeX.Core (kwsch)");
            ui::kv_row(UI_TR("UI & Platform", "Interface e plataforma"), "Dear ImGui v1.91.9 · SDL3 · Vulkan / Metal · VMA");
            ui::kv_row(UI_TR("Typography", "Tipografia"), "DejaVu Sans · Noto Sans SC (OFL)", std::nullopt, false);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(2);

        ui::divider(ui_design::SP_4);

        const float btn_h = ui_design::sc(36.0f);
        if (ui::button("##about_github", UI_TR("Project page (GitHub)", "Página do projeto (GitHub)"),
                       ui::ButtonVariant::Primary, true, ui_design::Icon::ExternalLink, 0.0f, btn_h)) {
            ctrl.request_open_url("https://github.com/didslima/PokeV-Recomp");
        }
        ui::same_row(ui::button_width(UI_TR("Report a problem", "Relatar um problema"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##about_issues", UI_TR("Report a problem", "Relatar um problema"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::ExternalLink, 0.0f, btn_h)) {
            ctrl.request_open_url("https://github.com/didslima/PokeV-Recomp/issues");
        }
        ui::same_row(ui::button_width(UI_TR("Locate Game Log", "Localizar log do jogo"), true), ui_design::sc(ui_design::SP_2));
        if (ui::button("##about_logs", UI_TR("Locate Game Log", "Localizar log do jogo"),
                       ui::ButtonVariant::Secondary, true, ui_design::Icon::Folder, 0.0f, btn_h)) {
            ctrl.request_open_logs_folder();
        }
    }
    ui::card_end();
}

}  // namespace

void render_updates_view(LauncherController &ctrl, const ui_design::FontSet &fonts) {
    const auto &st = ctrl.state();
    const auto &t = ui_design::tokens();
    const bool is_scarlet = (st.active_game == GameSlot::Scarlet);

    if (fonts.h1) ImGui::PushFont(fonts.h1);
    ImGui::TextColored(t.text_primary, "%s", UI_TR("Updates & Diagnostics", "Atualizações e Diagnóstico"));
    if (fonts.h1) ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_2)));

    const char *subtabs[3] = {
        UI_TR("Updates", "Atualizações"),
        UI_TR("Diagnostics", "Diagnóstico"),
        UI_TR("About", "Sobre"),
    };
    const ui_design::Icon subtab_icons[3] = {
        ui_design::Icon::Updates,
        ui_design::Icon::Tools,
        ui_design::Icon::Info,
    };
    int cur = static_cast<int>(st.updates_tab);
    if (ui::subtab_bar("##upd_subtabs", subtabs, 3, &cur, is_scarlet, subtab_icons)) {
        ctrl.set_updates_subtab(static_cast<UpdatesSubTab>(cur));
    }
    ImGui::Dummy(ImVec2(0.0f, ui_design::sc(ui_design::SP_4)));

    if (st.updates_tab == UpdatesSubTab::Diagnostics) {
        render_diagnostics_subtab(ctrl, fonts);
    } else if (st.updates_tab == UpdatesSubTab::About) {
        render_about_subtab(ctrl, fonts);
    } else {
        render_updates_subtab(ctrl, fonts);
    }
}

}  // namespace launcher::views
