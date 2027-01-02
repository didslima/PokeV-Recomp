#include "cheats_model.h"

#include <cctype>
#include <cstring>

namespace launcher {

namespace {

std::string to_lower_ascii(const char *s) {
    std::string out;
    if (!s) return out;
    for (; *s; ++s) out.push_back((char)std::tolower((unsigned char)*s));
    return out;
}

}  // namespace

std::vector<CheatEntry> default_cheat_catalog() {
    return {
        {"master_ball", CHEAT_CAT_ITEMS, "Master Balls", "Master Balls",
         "Set Master Ball quantity in your Balls pocket (1-999).",
         "Define a quantidade de Master Balls na mochila (1-999).",
         true, 99, 999, true, 99, false, false, false},
        {"shiny_charm", CHEAT_CAT_SHINY, "Shiny Charm", "Shiny Charm",
         "Adds the Shiny Charm to your Key Items. Can be turned off only while the Paldea Pok\xc3\xa9""dex is incomplete.",
         "Adiciona o Shiny Charm aos Itens-chave. S\xc3\xb3 pode ser desligado enquanto a Pok\xc3\xa9""dex de Paldea estiver incompleta.",
         false, 1, 1, true, 1, false, true, false},
        {"gold_bottle_cap", CHEAT_CAT_ITEMS, "Golden Bottle Caps", "Tampas Douradas",
         "Set Gold Bottle Cap quantity for Hyper Training (1-999).",
         "Define a quantidade de Gold Bottle Caps para Hyper Training (1-999).",
         true, 99, 999, true, 99, false, false, false},
        {"rare_candy", CHEAT_CAT_ITEMS, "Rare Candies", "Rare Candies",
         "Set Rare Candy quantity in your Items pocket (1-999).",
         "Define a quantidade de Rare Candies na mochila (1-999).",
         true, 99, 999, true, 99, false, false, false},
        {"exp_candy_xs", CHEAT_CAT_TRAINING, "Exp. Candies XS", "Exp. Candies XS",
         "Set Exp. Candy XS quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
         "Define a quantidade de Exp. Candy XS na mochila (1-999); substitui a quantidade atual, n\xc3\xa3o soma.",
         true, 99, 999, true, 99, false, false, false},
        {"exp_candy_s", CHEAT_CAT_TRAINING, "Exp. Candies S", "Exp. Candies S",
         "Set Exp. Candy S quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
         "Define a quantidade de Exp. Candy S na mochila (1-999); substitui a quantidade atual, n\xc3\xa3o soma.",
         true, 99, 999, true, 99, false, false, false},
        {"exp_candy_m", CHEAT_CAT_TRAINING, "Exp. Candies M", "Exp. Candies M",
         "Set Exp. Candy M quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
         "Define a quantidade de Exp. Candy M na mochila (1-999); substitui a quantidade atual, n\xc3\xa3o soma.",
         true, 99, 999, true, 99, false, false, false},
        {"exp_candy_l", CHEAT_CAT_TRAINING, "Exp. Candies L", "Exp. Candies L",
         "Set Exp. Candy L quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
         "Define a quantidade de Exp. Candy L na mochila (1-999); substitui a quantidade atual, n\xc3\xa3o soma.",
         true, 99, 999, true, 99, false, false, false},
        {"exp_candy_xl", CHEAT_CAT_TRAINING, "Exp. Candies XL", "Exp. Candies XL",
         "Set Exp. Candy XL quantity in your Items pocket (1-999); replaces the current amount, not added to it.",
         "Define a quantidade de Exp. Candy XL na mochila (1-999); substitui a quantidade atual, n\xc3\xa3o soma.",
         true, 99, 999, true, 99, false, false, false},
        {"ability_capsule", CHEAT_CAT_ITEMS, "Ability Capsules", "C\xc3\xa1psulas de Habilidade",
         "Set Ability Capsule quantity to switch standard abilities (1-999).",
         "Define a quantidade de Ability Capsules para trocar habilidades padr\xc3\xa3o (1-999).",
         true, 99, 999, true, 99, false, false, false},
        {"ability_patch", CHEAT_CAT_ITEMS, "Ability Patches", "Patches de Habilidade",
         "Set Ability Patch quantity to switch Hidden Abilities (1-999).",
         "Define a quantidade de Ability Patches para trocar habilidades ocultas (1-999).",
         true, 99, 999, true, 99, false, false, false},
        {"all_tms", CHEAT_CAT_TMS, "All TMs", "Todas as TMs",
         "Unlock all legal Technical Machines for your save revision with at least this quantity (1-999).",
         "Desbloqueia todas as TMs legais para a revis\xc3\xa3o do seu save com pelo menos esta quantidade (1-999).",
         true, 1, 999, true, 1, false, false, false},
        {"higher_shiny_rate", CHEAT_CAT_SHINY, "Higher Shiny Rate", "Higher Shiny Rate",
         "Wild Pok\xc3\xa9mon only: the base shiny odds; the Shiny Charm still triples them. Not raids, eggs or fixed encounters.",
         "S\xc3\xb3 Pok\xc3\xa9mon selvagens: a chance base de shiny; o Shiny Charm ainda a triplica. N\xc3\xa3o vale para raids, ovos ou encontros fixos.",
         false, 0, 0, true, 0, false, false, true},
        {"tera_raid_shiny", CHEAT_CAT_SHINY, "Tera Raid Shiny Cheat", "Tera Raid Shiny Cheat",
         "Normal Paldea Tera Raids, offline: the raid Pok\xc3\xa9mon is shiny. Same species, stars and Tera Type; its IVs, nature, "
         "ability and size are those of the shiny version. Not event or black raids, except the enhancement's Walking Wake and Iron Leaves (from the next start).",
         "Tera Raids normais de Paldea, offline: o Pok\xc3\xa9mon da raid \xc3\xa9 shiny. Mesma esp\xc3\xa9""cie, estrelas e Tera Type; IVs, "
         "natureza, habilidade e tamanho s\xc3\xa3o os da vers\xc3\xa3o shiny. N\xc3\xa3o vale para raids de evento ou pretas, exceto o Walking Wake e o Iron Leaves do aprimoramento (a partir da pr\xc3\xb3xima abertura do jogo).",
         false, 0, 0, true, 0, false, false, true},
        // Shiny Alert: g_settings.sv_shiny_alert (runtime/hle/sv_shiny_alert.c), also in F1 > Cheats.
        {"shiny_sound", CHEAT_CAT_SHINY, "Shiny sound", "Som de shiny",
         "A soft chime when a wild Pokémon appears shiny, at most one every 4 seconds. It may still be out of sight. Not raids, eggs or fixed encounters.",
         "Um som suave quando um Pokémon selvagem aparece shiny, no máximo um a cada 4 segundos. Ele ainda pode estar fora de vista. Não vale para raids, ovos nem encontros fixos.",
         false, 0, 0, true, 0, false, false, true},
        {"shiny_notice", CHEAT_CAT_SHINY, "Shiny message", "Aviso de shiny na tela",
         "A notice in the top right corner when a wild Pokémon appears shiny, at most one every 4 seconds. Leave it off if you play with a high shiny rate.",
         "Um aviso no canto superior direito quando um Pokémon selvagem aparece shiny, no máximo um a cada 4 segundos. Deixe desligado se joga com a chance de shiny alta.",
         false, 0, 0, true, 0, false, false, true},
        {"shiny_sparkle", CHEAT_CAT_SHINY, "Shiny sparkle", "Brilho no shiny",
          "A sparkle over a wild Pokémon that is shiny, for as long as it is there (in battle too). Pokémon that appear after this is turned on.",
          "Um brilho sobre o Pokémon selvagem que é shiny, enquanto ele estiver lá (na batalha também). Vale para os que aparecerem depois de ligar.",
          false, 0, 0, true, 0, false, false, true},
        // Exp. Share toggle: g_settings.exp_share (runtime/sv_plugin.c), also in F1 > Cheats. Forced off in Nuzlocke.
        {"exp_share", CHEAT_CAT_TRAINING, "Exp. Share", "Exp. Share",
         "Share battle experience with the whole party (on by default). Turn off so only Pokémon that enter battle earn experience. Off in Nuzlocke mode unless that rule is turned off.",
         "Divide a experiência da batalha com o time inteiro (ligado por padrão). Desligue para que só os Pokémon que entram em batalha ganhem experiência. Desligado no modo Nuzlocke, a menos que essa regra seja desativada.",
         false, 0, 0, true, 0, false, false, true},
        // XP and EV multiplier: g_settings.sv_exp_mult (runtime/hle/sv_exp_mult.c), also in F1 > Cheats. A slider, not a switch.
        {"exp_multiplier", CHEAT_CAT_TRAINING, "XP and EV multiplier", "Multiplicador de XP e EVs",
         "Experience and effort values (EVs) from battles, from 0.5x to 2x; 1x is the game's own. A fraction of an EV is a chance of one more, and EVs given never drop to 0. Candies and vitamins are unchanged; a Nuzlocke level cap still holds.",
         "Experiência e effort values (EVs) das batalhas, de 0,5x a 2x; 1x é o do jogo. Uma fração de EV vira chance de ganhar mais um, e o EV que seria dado nunca cai para 0. Doces e vitaminas não mudam; o limite de nível do Nuzlocke continua valendo.",
         false, 0, 0, true, 0, false, false, true},
        // Trade evolutions by level: g_settings.sv_trade_evo_level (runtime/hle/sv_cheats.c), also in F1 > Cheats.
        {"trade_evolution", CHEAT_CAT_GAMEPLAY, "Trade evolutions by level", "Evoluções por troca por nível",
         "Pokémon that evolve by trade evolve on level up instead; those that need an item must still be holding it. Inkay and Finizen evolve on level up too.",
         "Pokémon que evoluem por troca passam a evoluir ao subir de nível; os que precisam de um item ainda têm que segurá-lo. Inkay e Finizen também evoluem ao subir de nível.",
         false, 0, 0, true, 0, false, false, true},
        // IV Judge with numbers: g_settings.sv_iv_judge (runtime/hle/sv_iv_judge.c), also in F1 > Cheats.
        {"iv_judge", CHEAT_CAT_GAMEPLAY, "Judge with numbers", "Avaliação com números",
         "Unlocks the Boxes' Judge from the start and shows exact IV numbers (0-31) instead of words.",
         "Libera o Judge nas Boxes desde o início e mostra os números exatos dos IVs (0-31) no lugar das palavras.",
         false, 0, 0, true, 0, false, false, true},
    };
}

int cheat_icon_item(const std::string &id) {
    static const struct { const char *id; int item; } icons[] = {  // (the items of tools/zaimport/SaveCheatEngine.cs)
        {"master_ball", 1},     {"shiny_charm", 632},     {"gold_bottle_cap", 796}, {"rare_candy", 50},
        {"exp_candy_xs", 1124}, {"exp_candy_s", 1125},    {"exp_candy_m", 1126},    {"exp_candy_l", 1127},
        {"exp_candy_xl", 1128}, {"ability_capsule", 645}, {"ability_patch", 1606},
        {"all_tms", 329},            // (TM002's disc: any has the same shape)
        {"tera_raid_shiny", 1833},   // (the Tera Orb)
        {"shiny_sound", 632},       // (the Shiny Charm)
        {"shiny_notice", 632},
        {"shiny_sparkle", 632},
        {"trade_evolution", 233},    // (Metal Coat, of Onix's and Scyther's trades: the game has no Linking Cord)
        {"exp_multiplier", 231},     // (Lucky Egg)
        {"exp_share", 216},          // (Exp. Share: extracted from the player's own game files into cache/item_icons)
        {"iv_judge", 795},           // (Bottle Cap: IV training / judging)
    };
    for (const auto &e : icons)
        if (id == e.id) return e.item;
    return 0;
}

int cheat_parse_clamp_qty(const char *text, int current_qty, int max_qty) {
    if (!text) return current_qty;
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) return current_qty;
    long long val = 0;
    for (const char *p = text; *p; p++) {
        if (*p == ' ' || *p == '\t') {
            while (*p == ' ' || *p == '\t') p++;
            if (*p) return current_qty;
            break;
        }
        if (*p < '0' || *p > '9') return current_qty;
        val = val * 10 + (*p - '0');
        if (val > max_qty) return max_qty;
    }
    if (val < 1) return current_qty;
    return (int)val;
}

bool cheat_parse_state(const char *line, CheatToggleState &st) {
    if (!line || std::strncmp(line, "state:", 6) != 0) return false;
    struct Field {
        const char *name;
        bool *dst;
    } fields[4] = {
        {"owned=", &st.owned},
        {"pokedex_known=", &st.dex_known},
        {"pokedex_complete=", &st.dex_complete},
        {"can_remove=", &st.can_remove},
    };
    for (const auto &e : fields) {
        const char *p = std::strstr(line, e.name);
        if (!p) return false;
        p += std::strlen(e.name);
        if (*p != '0' && *p != '1') return false;
        *e.dst = (*p == '1');
    }
    if (st.can_remove && !(st.owned && st.dex_known && !st.dex_complete)) return false;
    return true;
}

bool cheat_matches_filter(const CheatEntry &c, int category, const std::string &query) {
    if (category != CHEAT_CAT_ALL && c.category != category) return false;
    if (query.empty()) return true;
    std::string q = to_lower_ascii(query.c_str());
    return to_lower_ascii(c.name_en).find(q) != std::string::npos ||
           to_lower_ascii(c.name_pt).find(q) != std::string::npos ||
           to_lower_ascii(c.desc_en).find(q) != std::string::npos ||
           to_lower_ascii(c.id).find(q) != std::string::npos;
}

std::vector<int> cheat_batch_indices(const std::vector<CheatEntry> &entries, int category, const std::string &query) {
    std::vector<int> batch;
    for (size_t i = 0; i < entries.size(); i++) {
        const auto &e = entries[i];
        if (!e.supported || e.toggle || e.runtime) continue;
        if (cheat_matches_filter(e, category, query)) batch.push_back((int)i);
    }
    return batch;
}

bool cheat_shiny_charm_enabled(bool has_save, bool supported, const CheatToggleState &st) {
    return has_save && supported && st.valid && (!st.owned || st.can_remove);
}

}  // namespace launcher
