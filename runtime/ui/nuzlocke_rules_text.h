// The Nuzlocke rules in words, for F1 > Nuzlocke (menu.mm) and the start screen's Tools > Nuzlocke (tools_view.cpp): each
// rule that can be turned off (NuzlockeRule, sv_nuzlocke.h), the two locked ones, and how the rules work.
#pragma once

#include "../hle/sv_nuzlocke.h"
extern "C" {
#include "../settings.h"  // (UI_TR)
}

typedef struct { const char *label, *desc; } NuzlockeText;

static inline NuzlockeText nuzlocke_death_text(void) {
    return {UI_TR("Permanent death", "Morte permanente"),
            UI_TR("Always on: a Pokémon that faints is dead.", "Sempre ligada: o Pokémon que desmaia morre.")};
}

static inline NuzlockeText nuzlocke_solo_text(void) {
    return {UI_TR("No Link Play", "Sem Link Play"),
            UI_TR("Always on: the run is played alone, and no room is made or joined.",
                  "Sempre ligada: a jornada é jogada sozinho, e nenhuma sala é criada ou acessada.")};
}

static inline NuzlockeText nuzlocke_rule_text(int rule) {
    switch (rule) {
    case NUZ_AREAS:
        return {UI_TR("One catch per area", "Uma captura por área"),
                UI_TR("Only one Pokémon may be caught in each area. Off: catch as many as you like.",
                      "Só um Pokémon pode ser capturado em cada área. Desligada: capture quantos quiser.")};
    case NUZ_DUPES:
        return {UI_TR("No duplicates", "Sem repetidos"),
                UI_TR("No second catch from a family you already caught. Off: families may be caught again.",
                      "Nada de segunda captura de uma família já capturada. Desligada: as famílias podem ser capturadas de novo.")};
    case NUZ_CAP:
        return {UI_TR("Level cap", "Limite de nível"),
                UI_TR("No experience past the next boss's level. Off: Pokémon level up as in the normal game.",
                      "Sem experiência acima do nível do próximo chefe. Desligada: os Pokémon sobem de nível como no jogo normal.")};
    case NUZ_SET:
        return {UI_TR("No switching between opponents", "Sem troca entre adversários"),
                UI_TR("No switch question when an opponent's Pokémon faints. Off: the game asks, as in Switch mode.",
                      "Sem a pergunta de troca quando um Pokémon do adversário cai. Desligada: o jogo pergunta, como no modo Switch.")};
    case NUZ_BAG:
        return {UI_TR("No items in battle", "Sem itens em batalha"),
                UI_TR("The bag is closed in battle. Off: items may be used, though nothing revives the dead.",
                      "A mochila fica fechada em batalha. Desligada: os itens podem ser usados, mas nada revive os mortos.")};
    default:  // NUZ_EXP
        return {UI_TR("Exp. Share off", "Exp. Share desligado"),
                UI_TR("Only Pokémon that enter battle earn experience. Off: Exp. Share follows your choice in Cheats.",
                      "Só os Pokémon que entram em batalha ganham experiência. Desligada: o Exp. Share segue a sua escolha nas Trapaças.")};
    }
}

#define NUZLOCKE_HOW 5
static inline NuzlockeText nuzlocke_how_text(int i) {
    switch (i) {
    case 0:
        return {UI_TR("Start of the run", "Começo da jornada"),
                UI_TR("The rules begin with your first Poké Balls, so the first battles may be lost. Every rule but permanent death and no Link Play can be turned on and off at any time, for that save.",
                      "As regras começam com as primeiras Poké Balls, então as primeiras batalhas podem ser perdidas. Todas as regras, menos a morte permanente e o bloqueio do Link Play, podem ser ligadas e desligadas a qualquer momento, naquele save.")};
    case 1:
        return {UI_TR("Death and game over", "Morte e fim de jogo"),
                UI_TR("A Pokémon whose HP reaches 0 is dead: wild Pokémon, trainers and Tera Raids alike. Nothing heals or revives it. When the whole party is dead the run is over, whatever is in your Boxes; eggs don't count.",
                      "Um Pokémon que chega a 0 HP morre: contra selvagens, treinadores e em Tera Raids. Nada o cura ou revive. Quando o time inteiro morre, a jornada acaba, não importa o que há nas Boxes; ovos não contam.")};
    case 2:
        return {UI_TR("Catching", "Capturas"),
                UI_TR("Only a catch uses up an area: fleeing, winning or missing the ball doesn't. A family you already caught can't be caught again and leaves the area free. Shiny Pokémon and the story's own catches are never refused. An area is kept when you save the game.",
                      "Só uma captura gasta a área: fugir, vencer ou errar a bola não gasta. Uma família já capturada não pode ser capturada de novo e deixa a área livre. Pokémon shiny e as capturas da própria história nunca são recusados. A área fica registrada quando você salva o jogo.")};
    case 3:
        return {UI_TR("Level cap", "Limite de nível"),
                UI_TR("The level of the strongest Pokémon of the lowest-level Gym, Titan or Team Star boss you haven't beaten, then 67 until the credits. Candies used at the cap are spent all the same. A Pokémon already past it keeps its level.",
                      "O nível do Pokémon mais forte do chefe de menor nível (Ginásio, Titã ou Equipe Estrela) que você ainda não venceu, depois 67 até os créditos. Doces usados no limite são gastos mesmo assim. Um Pokémon já acima dele mantém o nível.")};
    default:
        return {"Battle Tower",
                UI_TR("No faint in the Battle Tower's tournament counts as a death.",
                      "Nenhum desmaio no torneio da Battle Tower conta como morte.")};
    }
}
