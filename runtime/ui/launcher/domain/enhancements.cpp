#include "enhancements.h"

#include "../../../hle/enhancements.h"

#include <cstring>

extern "C" const char *rt_data_root(void);  // runtime/paths.c

namespace launcher {

namespace {

// (an enhancement can be several of the runtime's switches)
const struct { const char *id, *env; } kSwitches[] = {
    {"unified-encounters", "LARECOMP_SV_VERSION_EXCLUSIVES"},
    {"paradox-pokemon", "LARECOMP_SV_PARADOX_PAST"},    // (Violet's: Scarlet has them)
    {"paradox-pokemon", "LARECOMP_SV_PARADOX_FUTURE"},  // (Scarlet's)
    {"armor-exchange", "LARECOMP_SV_CROSS_VERSION_ARMOR"},
    {"starter-raids", "LARECOMP_SV_STARTER_RAIDS"},
    {"paradox-raids", "LARECOMP_SV_PARADOX_RAIDS"},
    {"wake-leaves-raids", "LARECOMP_SV_WAKE_LEAVES_RAIDS"},
    {"snack-legendaries", "LARECOMP_SV_SNACK_LEGENDARIES"},
    {kOppositeLegendaryId, "LARECOMP_SV_OPPOSITE_LEGENDARY"},
    {kHisuiFormsId, "LARECOMP_SV_HISUI_FORMS"},
};

struct Text { const char *en, *pt; };
// (the page translates them, view and tools/test_ui_text.py find them by the English text)
#define UI_TR(en, pt) Text{en, pt}

EnhancementDescriptor make(const char *id, Text name, Text what, EnhancementCategory category, bool complete) {
    EnhancementDescriptor d;
    d.id = id;
    d.name = name.en, d.name_pt = name.pt;
    d.description = what.en, d.description_pt = what.pt;
    d.category = category;
    d.included_in_complete_edition = complete;
    return d;
}

}  // namespace

const std::vector<EnhancementDescriptor> &built_in_enhancements() {
    static const std::vector<EnhancementDescriptor> all = {
        make("unified-encounters", UI_TR("Unified encounters", "Encontros unificados"),
             UI_TR("The other version's exclusive wild Pokémon also appear in this game, in their own places.",
                   "Os Pokémon selvagens exclusivos da outra versão também aparecem neste jogo, nos lugares deles."),
             EnhancementCategory::Encounters, true),
        make("paradox-pokemon", UI_TR("Paradox Pokémon of both versions", "Pokémon Paradoxo das duas versões"),
             UI_TR("The other version's Paradox Pokémon also appear in Area Zero.",
                   "Os Pokémon Paradoxo da outra versão também aparecem na Área Zero."),
             EnhancementCategory::Encounters, true),
        make(kHisuiFormsId, UI_TR("Hisuian Pokémon", "Pokémon de Hisui"),
             UI_TR("Hisuian forms, and Pokémon first seen in Hisui such as Wyrdeer and Ursaluna, also appear in the wild in Paldea. To evolve into a Hisuian form, level up holding a Soothe Bell (Petilil: use a Shiny Stone). They stay in your save.",
                   "Formas de Hisui, e Pokémon vistos primeiro em Hisui como Wyrdeer e Ursaluna, também aparecem na natureza em Paldea. Para evoluir para uma forma de Hisui, suba de nível segurando um Soothe Bell (Petilil: use uma Shiny Stone). Eles ficam no seu save."),
             EnhancementCategory::Encounters, true),
        make("armor-exchange", UI_TR("Both armor exchanges", "As duas trocas de armadura"),
             UI_TR("In Zapapico, both people are there: one trades for the Auspicious Armor, the other for the Malicious Armor. Charcadet can evolve into Armarouge and Ceruledge in one game.",
                   "Em Zapapico, as duas pessoas estão lá: uma troca pela Auspicious Armor e a outra pela Malicious Armor. Charcadet pode evoluir para Armarouge e Ceruledge no mesmo jogo."),
             EnhancementCategory::Evolution, true),
        make("starter-raids", UI_TR("Paldea's starters in Tera Raids", "Iniciais de Paldea em Tera Raids"),
             UI_TR("Sprigatito, Fuecoco and Quaxly can be caught in Tera Raids, also without internet: each day, three glowing crystals of each in Paldea. If your save has another raid event, it comes back when you turn this off.",
                   "Sprigatito, Fuecoco e Quaxly podem ser capturados em Tera Raids, também sem internet: a cada dia, três cristais brilhantes de cada um em Paldea. Se o seu save tiver outro evento de raids, ele volta quando você desligar esta opção."),
             EnhancementCategory::Encounters, true),
        make("paradox-raids", UI_TR("The other version's Paradoxes in Tera Raids", "Paradoxos da outra versão em Tera Raids"),
             UI_TR("Gouging Fire and Raging Bolt in Violet, Iron Boulder and Iron Crown in Scarlet: after you meet your own two in Perrin's quest, two glowing crystals of each are in Paldea each day, from the next time you start the game. Never shiny, as in the quest.",
                   "Gouging Fire e Raging Bolt no Violet, Iron Boulder e Iron Crown no Scarlet: depois de encontrar os seus dois na missão da Perrin, há dois cristais brilhantes de cada um em Paldea por dia, a partir da próxima vez que você abrir o jogo. Nunca shiny, como na missão."),
              EnhancementCategory::Encounters, true),
        make("wake-leaves-raids", UI_TR("Walking Wake and Iron Leaves in Tera Raids", "Walking Wake e Iron Leaves em Tera Raids"),
             UI_TR("Both, in both games, once your save has 5-star raids: two glowing crystals of each are in Paldea each day, from the next time you start the game. The game only gave them in limited-time events. Never shiny, as then, unless the Tera Raid Shiny Cheat is on.",
                   "Os dois, nos dois jogos, depois que o seu save liberar as raids de 5 estrelas: há dois cristais brilhantes de cada um em Paldea por dia, a partir da próxima vez que você abrir o jogo. O jogo só os entregou em eventos por tempo limitado. Nunca shiny, como na época, a não ser com o Tera Raid Shiny Cheat ligado."),
             EnhancementCategory::Encounters, true),
        make("snack-legendaries", UI_TR("Snacksworth's legendaries, alone (beta)", "Lendários do Snacksworth sozinho (beta)"),
             UI_TR("In the Indigo Disk, all of Snacksworth's legendaries are earned by solo quests, without a Union Circle: also the other version's, and Rayquaza, Kyurem and Necrozma.",
                   "No Indigo Disk, todos os lendários do Snacksworth são conquistados por missões solo, sem Union Circle: também os da outra versão, além de Rayquaza, Kyurem e Necrozma."),
             EnhancementCategory::Encounters, true),
        // (not in Complete Edition while it is a prototype: nobody has tried it in the game on Windows or macOS)
        make(kOppositeLegendaryId, UI_TR("The other version's legendary", "O lendário da outra versão"),
             UI_TR("Experimental. After you catch the second Koraidon or Miraidon in Area Zero, the other game's one can be met there too, once, from the next time you start the game. It doesn't appear if you already have one in your party or boxes.",
                   "Experimental. Depois de capturar o segundo Koraidon ou Miraidon na Área Zero, o do outro jogo também pode ser encontrado lá, uma vez, a partir da próxima vez que você abrir o jogo. Ele não aparece se você já tiver um na equipe ou nas caixas."),
             EnhancementCategory::Encounters, false),
    };
    return all;
}

std::vector<const char *> enhancement_switches(const GameplayProfileConfig &cfg, GameSlot slot) {
    EnhancementRegistry reg;
    for (const auto &d : built_in_enhancements()) reg.register_enhancement(d);
    std::vector<const char *> out;
    for (const auto &item : resolve_gameplay_profile(cfg, reg, slot).items)
        for (const auto &s : kSwitches)
            if (item.effective && item.descriptor.id == s.id) out.push_back(s.env);
    return out;
}

bool profile_question_due(bool asked, const GameplayProfileConfig &cfg) {
    return !asked && !(cfg.active_profile == GameplayProfileKind::Custom && !cfg.custom_enabled_ids.empty());
}

}  // namespace launcher

// (read again at each boot: the start screen may have changed it. No file, or a damaged one: none, the original game)
extern "C" void rt_enhancements_load(const char *slot) {
    launcher::GameplayProfileConfig cfg;
    std::string path = rt_data_root() ? rt_data_root() : "";
    if (!path.empty() && path.back() != '/' && path.back() != '\\') path += '/';
    launcher::load_gameplay_profile_file_status(path + "gameplay_profiles.ini", cfg);
    rt_enhancements_clear();
    for (const char *env : launcher::enhancement_switches(cfg, launcher::slot_from_name(slot))) rt_enhancement_choose(env);
}
