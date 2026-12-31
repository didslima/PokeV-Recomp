// The clothing cheat's choice (tools/zaimport/ClothingEngine.cs): the wardrobe's categories and the items' colours, in its
// bit order, and the count the card shows while the boxes change (the same rules as the engine's).
#pragma once

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

namespace launcher {

constexpr int kClothingCats = 8;
constexpr int kClothingColours = 15;  // the game's 14 basic colour names, and the patterns and everything else
constexpr const char *kClothingId = "clothing";
constexpr const char *kClothingNoId = "clothing_no";
constexpr const char *kClothingWantId = "clothing_want";

struct ClothingCat {
    const char *name_en;
    const char *name_pt;
};

constexpr ClothingCat kClothing[kClothingCats] = {
    {"Hats", "Chap\xc3\xa9us"},       {"Glasses", "\xc3\x93""culos"},      {"Gloves", "Luvas"},
    {"Bags", "Bolsas"},              {"Shoes", "Cal\xc3\xa7""ados"},      {"Legwear", "Meias e cal\xc3\xa7""as"},
    {"Uniforms", "Uniformes"},       {"Phone cases", "Capas de Rotom"},
};

struct ClothingColour {
    const char *name_en;
    const char *name_pt;
    unsigned rgb;  // the dot beside the name (0: none)
};

constexpr ClothingColour kClothingColour[kClothingColours] = {
    {"White", "Branco", 0xF2F2F2},        {"Black", "Preto", 0x1A1A1A},      {"Red", "Vermelho", 0xD93A3A},
    {"Yellow", "Amarelo", 0xF2D43A},      {"Green", "Verde", 0x3FA653},      {"Blue", "Azul", 0x3A72D9},
    {"Orange", "Laranja", 0xEE8A2E},      {"Navy", "Azul-marinho", 0x1F2F6B}, {"Purple", "Roxo", 0x8A4FC7},
    {"Pink", "Rosa", 0xEC7BB0},           {"Gray", "Cinza", 0x8C8C8C},       {"Beige", "Bege", 0xD8C3A0},
    {"Olive", "Verde-oliva", 0x7D7F32},   {"Brown", "Marrom", 0x7A4B2A},     {"Patterns and others", "Estampas e outros", 0},
};

enum class ClothingTaste { Neutral, Want, No };

struct ClothingChoice {
    int cats = 0;
    bool one_colour = true;
    int want = 0, no = 0;  // colour bits

    ClothingTaste taste(int colour) const {
        return (no >> colour) & 1 ? ClothingTaste::No : (want >> colour) & 1 ? ClothingTaste::Want : ClothingTaste::Neutral;
    }
    void set_taste(int colour, ClothingTaste t) {
        const int bit = 1 << colour;
        want = t == ClothingTaste::Want ? want | bit : want & ~bit;
        no = t == ClothingTaste::No ? no | bit : no & ~bit;
    }
};

// What zaimport takes as the cheat's quantities: 512 | (one colour of each << 8) | category bits, and 32768 | colour bits.
inline int clothing_spec(int cats, bool one_colour) { return 512 | (one_colour ? 256 : 0) | (cats & 255); }
inline int clothing_colour_spec(int bits) { return 32768 | (bits & 32767); }

// Items of one category, model and set of colours that the save could be given; `has`: the player has that model already.
struct ClothingGroup {
    int cat, model, colours, has, n;
};

struct ClothingState {
    bool valid = false;
    ClothingChoice choice;  // as last applied
    int added = 0;          // items the cheat put in the wardrobe
    std::vector<ClothingGroup> pool;
};

// How many items category `cat` would hold from the cheat with these colours.
inline int clothing_count(const ClothingState &st, const ClothingChoice &choice, int cat) {
    int n = 0;
    std::set<int> models;
    for (const ClothingGroup &g : st.pool) {
        if (g.cat != cat) continue;
        if (choice.one_colour && ((g.colours & choice.no) || (choice.want && !(g.colours & choice.want)))) continue;
        if (!choice.one_colour)
            n += g.n;
        else if (!g.has)
            models.insert(g.model);
    }
    return choice.one_colour ? static_cast<int>(models.size()) : n;
}

// "state: cats=<bits> one=<0|1> added=<n> no=<bits> want=<bits> pool=<cat:model:colours:has:n;...|->"
inline bool clothing_parse_state(const char *line, ClothingState &st) {
    int cats = 0, one = 0, added = 0, no = 0, want = 0, at = 0;
    if (!line || std::sscanf(line, "state: cats=%d one=%d added=%d no=%d want=%d pool=%n", &cats, &one, &added, &no, &want,
                             &at) != 5 || !at)
        return false;
    if (cats < 0 || cats > 255 || (one != 0 && one != 1) || added < 0 || no < 0 || no > 32767 || want < 0 || want > 32767)
        return false;
    std::vector<ClothingGroup> pool;
    const char *p = line + at;
    if (std::strcmp(p, "-") != 0) {
        while (*p) {
            ClothingGroup g{};
            int used = 0;
            if (std::sscanf(p, "%d:%d:%d:%d:%d;%n", &g.cat, &g.model, &g.colours, &g.has, &g.n, &used) != 5 || !used)
                return false;
            pool.push_back(g);
            p += used;
        }
    }
    st.valid = true;
    st.choice.cats = cats;
    st.choice.one_colour = one == 1;
    st.choice.no = no;
    st.choice.want = want;
    st.added = added;
    st.pool = std::move(pool);
    return true;
}

}  // namespace launcher
