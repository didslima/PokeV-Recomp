#include "toast_overlay.h"

#include "primitives.h"
#include "../../cjk_font.h"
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

// The messages the workflows and the controller give (they are plain C++, in English: tests and logs read them), in the
// player's language. "%s" stands for the part that varies (a game, a path, a reason: looked up too). Spanish and Chinese:
// runtime/ui_text.c. tools/test_ui_text.py reads the messages out of the workflows' source and fails for one that has no
// row here or there.
static const struct { const char *en, *pt; } kMessages[] = {
    {"DLC added to %s",
     "DLC adicionada ao %s"},
    {"The game uses it from its next start.",
     "O jogo a usa a partir da próxima vez que iniciar."},
    {"Could not add the DLC",
     "Não foi possível adicionar a DLC"},
    {"The DLC couldn't be added.",
     "A DLC não pôde ser adicionada."},
    {"Adding the DLC was cancelled",
     "A adição da DLC foi cancelada"},
    {"The game's files were not changed.",
     "Os arquivos do jogo não foram alterados."},
    {"Set up the game first.",
     "Prepare o jogo primeiro."},
    {"Diagnostics copied",
     "Diagnóstico copiado"},
    {"System summary copied (personal folder paths redacted).",
     "Resumo do sistema copiado (caminhos pessoais ocultados)."},
    {"System summary copied to clipboard.",
     "Resumo do sistema copiado para a área de transferência."},
    {"The firmware fonts couldn't be imported.",
     "Não foi possível importar as fontes do firmware."},
    {"there is no firmware in this .zip (no .nca files)",
     "este .zip não tem um firmware (nenhum arquivo .nca)"},
    {"there are no fonts in this .zip: choose a complete firmware",
     "este .zip não tem fontes: escolha um firmware completo"},
    {"that isn't a .zip file, or it is damaged: choose the firmware's .zip",
     "isso não é um arquivo .zip, ou ele está danificado: escolha o .zip do firmware"},
    {"your prod.keys couldn't read this firmware: use keys as new as the firmware or newer",
     "o seu prod.keys não conseguiu ler este firmware: use chaves da mesma versão do firmware ou mais novas"},
    {"Game fonts imported",
     "Fontes do jogo importadas"},
    {"Imported fonts will be used on the next game start.",
     "As fontes importadas serão usadas no próximo início do jogo."},
    {"Could not import fonts",
     "Não foi possível importar fontes"},
    {"Check file permissions and try again.",
     "Verifique as permissões de arquivo e tente novamente."},
    {"No Nintendo fonts recognized",
     "Nenhuma fonte Nintendo reconhecida"},
    {"Select nintendo_udsg-r_std_003.bfttf or nintendo_ext_003.bfttf (.ttf also supported).",
     "Selecione nintendo_udsg-r_std_003.bfttf ou nintendo_ext_003.bfttf (.ttf também é suportado)."},
    {"Substitute font restored",
     "Fonte substituta restaurada"},
    {"Imported Nintendo fonts were removed from fonts/.",
     "As fontes Nintendo importadas foram removidas de fonts/."},
    {"Could not launch updater",
     "Não foi possível iniciar o atualizador"},
    {"Please update manually from the GitHub Releases page.",
     "Atualize manualmente pela página de Releases do GitHub."},
    {"Gift added to the save",
     "Presente adicionado ao save"},
    {"Gift not added",
     "Presente não adicionado"},
    {"Added and verified. Backup: %s",
     "Adicionado e verificado. Backup: %s"},
    {"Not added: %s",
     "Não adicionado: %s"},
    {"Save or undo your edits before adding a gift.",
     "Salve ou desfaça suas edições antes de adicionar um presente."},
    {"Save or undo your edits before removing a Pokémon.",
     "Salve ou desfaça suas edições antes de remover um Pokémon."},
    {"Removed and verified. Backup: %s",
     "Removido e verificado. Backup: %s"},
    {"Not removed: %s",
     "Não removido: %s"},
    {"Pokémon removed",
     "Pokémon removido"},
    {"Pokémon not removed",
     "Pokémon não removido"},
    {"Pokémon save updated",
     "Save de Pokémon atualizado"},
    {"Pokémon save failed",
     "Falha ao salvar Pokémon"},
    {"That .zip is damaged or isn't safe to open. Nothing was changed.",
     "Esse .zip está danificado ou não é seguro para abrir. Nada foi alterado."},
    {"Mod deleted",
     "Mod apagado"},
    {"Could not delete mod",
     "Não foi possível apagar o mod"},
    {"HD textures deleted",
     "Texturas HD apagadas"},
    {"Removed upscaled textures from textures/hd.",
     "Texturas ampliadas removidas de textures/hd."},
    {"Could not delete HD textures",
     "Não foi possível apagar as texturas HD"},
    {"Some files in textures/hd could not be removed.",
     "Alguns arquivos em textures/hd não puderam ser removidos."},
    {"Cheat could not be applied",
     "Não foi possível aplicar o cheat"},
    {"Saved and verified. Backup: %s",
     "Salvo e verificado. Backup: %s"},
    {"Not saved: %s",
     "Não salvo: %s"},
    {"The save changed: it was read again and the unsaved edits were dropped.",
     "O save mudou: ele foi lido de novo e as edições não salvas foram descartadas."},
    {"Game files verified and native code compiled.",
     "Arquivos do jogo verificados e código nativo compilado."},
    {"Build cancelled",
     "Compilação cancelada"},
    {"Completed objects were kept so you can resume anytime.",
     "O que já foi compilado foi mantido: você pode retomar quando quiser."},
    {"Game setup failed",
     "Falha ao preparar o jogo"},
    {"Check the error details in Games.",
     "Veja os detalhes do erro em Jogos."},
    {"Save imported",
     "Save importado"},
    {"Ready for a new game", "Pronto para um novo jogo"},
    {"Could not start over", "Não foi possível começar do zero"},
    {"Your save is now a backup. Press Play to start from the beginning.",
     "Seu save agora é um backup. Aperte Jogar para começar do zero."},
    {"There is no save to set aside.", "Não há save para guardar."},
    {"Backup restored",
     "Backup restaurado"},
    {"Wardrobe updated and verified (backup created).",
     "Guarda-roupa atualizado e verificado (backup criado)."},
    {"Save exported",
     "Save exportado"},
    {"Save import failed",
     "Falha ao importar o save"},
    {"Backup restore failed",
     "Falha ao restaurar o backup"},
    {"Save export failed",
     "Falha ao exportar o save"},
    {"The save operation couldn't be completed.",
     "Não foi possível concluir a operação com o save."},
    {"Save directory could not be resolved.",
     "A pasta do save não foi encontrada."},
    {"The game is open on this save: close it first. Nothing was changed.",
     "O jogo está aberto com este save: feche-o primeiro. Nada foi alterado."},
    {"Archive extractor is not available.",
     "O extrator de arquivos não está disponível."},
    {"That file couldn't be opened: choose the save's folder, or a .zip of it.",
     "Esse arquivo não pôde ser aberto: escolha a pasta do save, ou um .zip dela."},
    {"No save found there (a folder with the file \"main\").",
     "Nenhum save encontrado aí (uma pasta com o arquivo \"main\")."},
    {"That folder is already this game's active save: nothing was changed.",
     "Essa pasta já é o save ativo deste jogo: nada foi alterado."},
    {"The save couldn't be copied. Your current save was not modified.",
     "Não foi possível copiar o save. Seu save atual não foi alterado."},
    {"Could not allocate a unique backup folder: nothing changed.",
     "Não foi possível criar uma pasta de backup: nada foi alterado."},
    {"The current save couldn't be moved aside: nothing changed.",
     "Não foi possível mover o save atual: nada foi alterado."},
    {"The save couldn't be installed. Your previous save was restored.",
     "Não foi possível instalar o save. Seu save anterior foi restaurado."},
    {"The save couldn't be installed. Your previous save is in %s.",
     "Não foi possível instalar o save. Seu save anterior está em %s."},
    {"Save imported.",
     "Save importado."},
    {"Save imported. Your previous save was kept as a backup.",
     "Save importado. Seu save anterior foi guardado como backup."},
    {"Selected backup folder no longer exists.",
     "A pasta do backup escolhido não existe mais."},
    {"Selected backup path is outside this game's save folder.",
     "O backup escolhido está fora da pasta de saves deste jogo."},
    {"Selected backup does not contain a valid save file (\"main\").",
     "O backup escolhido não tem um arquivo de save válido (\"main\")."},
    {"The backup couldn't be copied. Your current save was not modified.",
     "Não foi possível copiar o backup. Seu save atual não foi alterado."},
    {"The backup couldn't be installed. Your current save was preserved.",
     "Não foi possível instalar o backup. Seu save atual foi preservado."},
    {"The backup couldn't be installed. Your previous save is in %s.",
     "Não foi possível instalar o backup. Seu save anterior está em %s."},
    {"Backup restored. The save it replaced is now a backup too.",
     "Backup restaurado. O save que ele substituiu agora também é um backup."},
    {"No save file found to export.",
     "Nenhum save encontrado para exportar."},
    {"The game is open on this save: close it first before exporting.",
     "O jogo está aberto com este save: feche-o antes de exportar."},
    {"Save exported to %s",
     "Save exportado para %s"},
    {"The save couldn't be exported. Check that there is free space and that the folder can be written to.",
     "Não foi possível exportar o save. Veja se há espaço livre e se a pasta permite gravação."},
    {"Gameplay profile reset to Vanilla",
     "Perfil de jogo voltou para Vanilla"},
    {"Corrupted gameplay_profiles.ini could not be read; saves were untouched.",
     "O gameplay_profiles.ini está corrompido e não pôde ser lido; os saves não foram tocados."},
    {"Could not save gameplay profile",
     "Não foi possível salvar o perfil de jogo"},
    {"Could not save enhancement setting",
     "Não foi possível salvar o aprimoramento"},
    {"%s folder updated",
     "Pasta de %s atualizada"},
    {"Original installation kept", "Instalação original mantida"},
    {"Could not start copy", "Não foi possível iniciar a cópia"},
    {"Could not reset folder", "Não foi possível restaurar a pasta"},
    {"Choose another folder. The destination must be new and outside the installation.", "Escolha outra pasta. O destino deve ser novo e ficar fora da instalação."},
    {"An unfinished copy already exists. Choose another folder.", "Já existe uma cópia incompleta. Escolha outra pasta."},
    {"Cannot copy links or special files.", "Não foi possível copiar links ou arquivos especiais."},
    {"Missing game files or insufficient free space.", "Faltam arquivos do jogo ou espaço livre."},
    {"Cannot create the destination.", "Não foi possível criar o destino."},
    {"Destination changed during copy.", "O destino mudou durante a cópia."},
    {"Copy failed.", "Falha na cópia."},
    {"Cannot open files for verification.", "Não foi possível abrir os arquivos para verificação."},
    {"Verification failed. The original is unchanged.", "Falha na verificação. O original permanece intacto."},
    {"Installation changed during copy.", "A instalação mudou durante a cópia."},
    {"Could not use selected folder",
     "Não foi possível usar a pasta selecionada"},
    {"Folder does not contain valid game files.",
     "A pasta não contém arquivos válidos do jogo."},
    {"%s folder reset",
     "Pasta de %s redefinida"},
    {"Using the default installation folder.",
     "Usando a pasta de instalação padrão."},
    {"Gameplay profile: %s",
     "Perfil de jogo: %s"},
    {"Saved independently of game files and cheats.",
     "Salvo à parte dos arquivos do jogo e dos cheats."},
    {"Original gameplay restored (saves untouched).",
     "Jogabilidade original restaurada (saves não foram tocados)."},
    {"Preference saved (0 enhancements registered in this build; saves untouched).",
     "Preferência salva (0 aprimoramentos nesta versão; saves não foram tocados)."},
    {"Operation already running",
     "Já há uma operação em andamento"},
    {"Wait for the current save or build operation to finish first.",
     "Espere a operação atual de save ou compilação terminar."},
    {"The file was not used. Try again when the current operation finishes.",
     "O arquivo não foi usado. Tente de novo quando a operação atual terminar."},
    {"Save operation already running",
     "Já há uma operação de save em andamento"},
    {"Wait for the current save operation to finish first.",
     "Espere a operação atual com o save terminar."},
    {"Maintenance already running",
     "Já há uma manutenção em andamento"},
    {"Wait for the current file or save operation to finish first.",
     "Espere a operação atual de arquivos ou save terminar."},
    {"Deleted %s game files",
     "Arquivos de %s apagados"},
    {"Your saves, mods, and settings were preserved.",
     "Seus saves, mods e configurações foram mantidos."},
    {"Could not delete game files",
     "Não foi possível apagar os arquivos do jogo"},
    {"Refused to remove game directory.",
     "A pasta do jogo não foi removida, por segurança."},
    {"Operation already in progress",
     "Operação já em andamento"},
    {"Could not start file deletion right now.",
     "Não foi possível apagar os arquivos agora."},
    {"Build cache cleared",
     "Cache de compilação limpo"},
    {"Next %s build will compile fresh objects.",
     "A próxima compilação de %s será feita do zero."},
    {"Could not clear build cache",
     "Não foi possível limpar o cache de compilação"},
    {"Could not clear the build cache right now.",
     "Não foi possível limpar o cache de compilação agora."},
    {"Update recovery failed",
     "Falha ao recuperar a atualização"},
    {"Restore .PokeV-Recomp.update.bak manually or reinstall.",
     "Restaure .PokeV-Recomp.update.bak manualmente ou reinstale."},
    {"Invalid mod name",
     "Nome de mod inválido"},
    {"Refused to delete an invalid mod path.",
     "O caminho do mod é inválido: nada foi apagado."},
    {"Refused to delete path outside mods/.",
     "O caminho fica fora de mods/: nada foi apagado."},
    {"Mod install in progress",
     "Instalação de mod em andamento"},
    {"Wait for the current mod installation to finish first.",
     "Espere a instalação atual do mod terminar."},
    {"Save updated",
     "Save atualizado"},
    {"Save edit failed",
     "Falha ao editar o save"},
    {"Save edit failed: %s",
     "Falha ao editar o save: %s"},
    {"No cheats selected in this view.",
     "Nenhum cheat selecionado nesta tela."},
    {"Close the game and wait for setup to finish before editing saves.",
     "Feche o jogo e espere a preparação terminar antes de editar saves."},
    {"No save file found for this game yet. Launch and save at least once first.",
     "Ainda não há save deste jogo. Abra o jogo e salve ao menos uma vez."},
    {"Save editor helper (zaimport) is missing from this build.",
     "O editor de saves (zaimport) não está nesta versão."},
    {"Could not create automatic save backup: nothing was modified.",
     "Não foi possível criar o backup automático: nada foi alterado."},
    {"Cheat removed and verified (backup created).",
     "Cheat removido e verificado (backup criado)."},
    {"Applied %s cheat(s) and verified save integrity (backup created).",
     "%s cheat(s) aplicado(s) e integridade do save verificada (backup criado)."},
    {"the save changed meanwhile: nothing was written",
     "o save mudou nesse meio-tempo: nada foi gravado"},
    {"the backup couldn't be made: nothing was changed",
     "não foi possível fazer o backup: nada foi alterado"},
    {"the save folder can't be written",
     "não é possível gravar na pasta do save"},
    {"%s ready",
     "%s pronto"},
};

std::string localize_toast_text(const std::string &src) {
    if (src.empty()) return src;
    for (const auto &m : kMessages)
        if (src == m.en) return ui_tr(m.en, m.pt);
    for (const auto &m : kMessages) {
        const char *var = std::strstr(m.en, "%s");
        if (!var) continue;
        const size_t pre = static_cast<size_t>(var - m.en), post = std::strlen(var + 2);
        if (src.size() <= pre + post || src.compare(0, pre, m.en, pre) != 0 || src.compare(src.size() - post, post, var + 2) != 0) continue;
        std::string out = ui_tr(m.en, m.pt);
        const size_t at = out.find("%s");
        if (at == std::string::npos) return src;
        return out.replace(at, 2, localize_toast_text(src.substr(pre, src.size() - pre - post)));
    }
    return src;
}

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
                cjk_want(title_loc.c_str(), nullptr);  // (a mod's or a folder's name in it)
                ImGui::PushStyleColor(ImGuiCol_Text, t.text_primary);
                ImGui::TextWrapped("%s", title_loc.c_str());
                ImGui::PopStyleColor();
                if (!it.detail.empty()) {
                    const std::string detail_loc = localize_toast_text(it.detail);
                    cjk_want(detail_loc.c_str(), nullptr);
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
