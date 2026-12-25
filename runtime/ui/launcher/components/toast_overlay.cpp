#include "toast_overlay.h"

#include "primitives.h"
#include "../../design/icons.h"
#include "../../design/theme.h"

#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cstring>
#include <string>

extern "C" {
#include "settings.h"
}

namespace launcher::ui {

namespace {

// Localize standard English toast titles/details emitted by pure C++17 workflows & controller.
std::string localize_toast_text(const std::string &src) {
    if (src.empty()) return src;
    struct Pair { const char *en; const char *pt; };
    static const Pair kExact[] = {
        {"Diagnostics copied", "Diagnóstico copiado"},
        {"System summary copied (personal folder paths redacted).",
         "Resumo do sistema copiado (caminhos pessoais ocultados)."},
        {"System summary copied to clipboard.",
         "Resumo do sistema copiado para a área de transferência."},
        {"Game fonts imported", "Fontes do jogo importadas"},
        {"Imported fonts will be used on the next game start.",
         "As fontes importadas serão usadas no próximo início do jogo."},
        {"Could not import fonts", "Não foi possível importar fontes"},
        {"Check file permissions and try again.", "Verifique as permissões de arquivo e tente novamente."},
        {"No Nintendo fonts recognized", "Nenhuma fonte Nintendo reconhecida"},
        {"Select nintendo_udsg-r_std_003.bfttf or nintendo_ext_003.bfttf (.ttf also supported).",
         "Selecione nintendo_udsg-r_std_003.bfttf ou nintendo_ext_003.bfttf (.ttf também é suportado)."},
        {"Substitute font restored", "Fonte substituta restaurada"},
        {"Imported Nintendo fonts were removed from fonts/.",
         "As fontes Nintendo importadas foram removidas de fonts/."},
        {"Could not launch updater", "Não foi possível iniciar o atualizador"},
        {"Please update manually from the GitHub Releases page.",
         "Atualize manualmente pela página de Releases do GitHub."},
        {"Pokémon save updated", "Save de Pokémon atualizado"},
        {"Pokémon save failed", "Falha ao salvar Pokémon"},
        {"That .zip is damaged or isn't safe to open. Nothing was changed.",
         "Esse .zip está danificado ou não é seguro para abrir. Nada foi alterado."},
        {"Mod deleted", "Mod apagado"},
        {"Could not delete mod", "Não foi possível apagar o mod"},
        {"HD textures deleted", "Texturas HD apagadas"},
        {"Removed upscaled textures from textures/hd.",
         "Texturas ampliadas removidas de textures/hd."},
        {"Could not delete HD textures", "Não foi possível apagar as texturas HD"},
        {"Some files in textures/hd could not be removed.",
         "Alguns arquivos em textures/hd não puderam ser removidos."},
        {"Cheat could not be applied", "Não foi possível aplicar o cheat"},
    };
    for (const auto &p : kExact) {
        if (src == p.en) return UI_TR(p.en, p.pt);
    }
    const char *kSavedPrefix = "Saved and verified. Backup: ";
    if (src.rfind(kSavedPrefix, 0) == 0) {
        return std::string(UI_TR("Saved and verified. Backup: ", "Salvo e verificado. Backup: ")) +
               src.substr(std::strlen(kSavedPrefix));
    }
    const char *kNotSavedPrefix = "Not saved: ";
    if (src.rfind(kNotSavedPrefix, 0) == 0) {
        return std::string(UI_TR("Not saved: ", "Não salvo: ")) +
               src.substr(std::strlen(kNotSavedPrefix));
    }
    return src;
}

}  // namespace

void draw_toast_overlay(NotificationCenter &center, float bottom_inset) {
    auto items = center.snapshot();
    if (items.empty()) return;

    const auto &t = ui_design::tokens();
    ImVec2 ds = ImGui::GetIO().DisplaySize;
    const float toast_w = std::min(ui_design::sc(360.0f), std::max(ui_design::sc(240.0f), ds.x - ui_design::sc(32.0f)));
    const float rad_xl = ui_design::sc(ui_design::RAD_XL);
    bool any_hovered = false;

    ImGui::SetNextWindowPos(ImVec2(ds.x - ui_design::sc(16.0f), ds.y - bottom_inset - ui_design::sc(12.0f)),
                            ImGuiCond_Always, ImVec2(1.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(toast_w, 0.0f), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0, 0, 0, 0));

    ImGuiWindowFlags wf = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoNav |
                          ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                          ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing;

    if (ImGui::Begin("##toast_overlay", nullptr, wf)) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        for (const auto &it : items) {
            ImVec4 accent = t.status_info;
            ui_design::Icon ic = ui_design::Icon::Info;
            if (it.kind == ToastKind::Success) {
                accent = t.status_success;
                ic = ui_design::Icon::Check;
            } else if (it.kind == ToastKind::Warning) {
                accent = t.status_warning;
                ic = ui_design::Icon::Warning;
            } else if (it.kind == ToastKind::Error) {
                accent = t.status_danger;
                ic = ui_design::Icon::Error;
            }

            ImGui::PushID((int)it.id);
            ImGui::PushStyleColor(ImGuiCol_ChildBg, t.surface_modal);
            ImGui::PushStyleColor(ImGuiCol_Border, t.border_strong);
            ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, rad_xl);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_design::sc(ui_design::SP_4), ui_design::sc(ui_design::SP_3)));

            if (ImGui::BeginChild("##toast", ImVec2(toast_w, 0.0f),
                                  ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                                  ImGuiWindowFlags_NoScrollbar)) {
                if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
                    any_hovered = true;
                }
                ImVec2 wp = ImGui::GetWindowPos();
                ImVec2 ws = ImGui::GetWindowSize();
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(wp, ImVec2(wp.x + ui_design::sc(3.0f), wp.y + ws.y),
                                  ui_design::to_u32(accent), rad_xl, ImDrawFlags_RoundCornersLeft);

                ImVec2 p = ImGui::GetCursorScreenPos();
                ui_design::draw_icon(dl, ic, ImVec2(p.x + ui_design::sc(10.0f), p.y + ui_design::sc(10.0f)),
                                     ui_design::sc(15.0f), ui_design::to_u32(accent));
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ui_design::sc(26.0f));
                ImGui::BeginGroup();
                const std::string title_loc = localize_toast_text(it.title);
                ImGui::PushStyleColor(ImGuiCol_Text, t.text_primary);
                ImGui::TextWrapped("%s", title_loc.c_str());
                ImGui::PopStyleColor();
                if (!it.detail.empty()) {
                    const std::string detail_loc = localize_toast_text(it.detail);
                    ImGui::PushStyleColor(ImGuiCol_Text, t.text_secondary);
                    ImGui::TextWrapped("%s", detail_loc.c_str());
                    ImGui::PopStyleColor();
                }
                ImGui::EndGroup();

                if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    center.dismiss(it.id);
                }
            }
            ImGui::EndChild();
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
            ImGui::PopID();
        }
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    center.tick((double)ImGui::GetIO().DeltaTime, any_hovered);
}

}  // namespace launcher::ui
