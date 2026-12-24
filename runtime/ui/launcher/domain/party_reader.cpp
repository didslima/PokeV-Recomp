#include "party_reader.h"
#include "../infra/utf8_path.h"

#include <cstdio>
#include <cstring>

namespace launcher {

namespace {

struct SaveXs {
    uint32_t s;
    int c = 0;

    static uint32_t adv(uint32_t v) {
        v ^= v << 2;
        v ^= v >> 15;
        v ^= v << 13;
        return v;
    }

    static int popcount32(uint32_t v) {
#if defined(__GNUC__) || defined(__clang__)
        return __builtin_popcount(v);
#else
        int n = 0;
        while (v) { v &= (v - 1); n++; }
        return n;
#endif
    }

    explicit SaveXs(uint32_t key) : s(key) {
        for (int i = popcount32(key); i > 0; i--) s = adv(s);
    }

    uint8_t next() {
        uint8_t r = (uint8_t)(s >> (c * 8));
        if (c == 3) {
            s = adv(s);
            c = 0;
        } else {
            c++;
        }
        return r;
    }

    uint32_t next32() {
        uint32_t v = next();
        v |= (uint32_t)next() << 8;
        v |= (uint32_t)next() << 16;
        return v | ((uint32_t)next() << 24);
    }
};

uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

}  // namespace

int party_national(int internal_species) {
    static const short gen9[109] = {  // 917 ... 1025
        982, 917, 918, 919, 920, 953, 954, 971, 972, 955, 956, 981, 960, 961, 977, 976, 963, 964, 928, 929, 930,
        951, 952, 938, 939, 965, 966, 968, 924, 925, 974, 975, 996, 997, 998, 978, 967, 921, 922, 923, 940, 941,
        962, 931, 973, 950, 932, 933, 934, 969, 970, 944, 945, 926, 927, 942, 943, 946, 947, 999, 1000, 984, 986,
        1009, 989, 985, 987, 988, 1005, 990, 1010, 994, 992, 993, 995, 991, 1006, 1003, 1002, 1001, 1004, 1007,
        1008, 957, 958, 959, 935, 936, 937, 948, 949, 983, 980, 979, 1017, 1011, 1019, 1014, 1015, 1016, 1020, 1021,
        1023, 1022, 1024, 1025, 1018, 1012, 1013};
    return (internal_species >= 917 && internal_species <= 1025) ? gen9[internal_species - 917] : internal_species;
}

int party_model(int national_species) {
    static const short kalos[72] = {  // 650 Chespin ... 721 Volcanion
        720, 721, 722, 717, 718, 719, 723, 724, 725, 711, 712, 753, 754, 755, 706, 707, 708, 704, 705, 713, 714, 715,
        728, 729, 752, 730, 701, 733, 734, 744, 745, 746, 758, 759, 742, 743, 726, 727, 747, 748, 709, 710, 756, 757,
        731, 732, 737, 738, 739, 740, 767, 761, 741, 766, 763, 764, 765, 760, 702, 703, 735, 736, 749, 751, 716, 762,
        768, 769, 770, 772, 774, 773};
    static const short later[][2] = {
        {739, 859}, {740, 860}, {767, 866}, {768, 867}, {769, 822}, {770, 823}, {778, 819}, {780, 856}, {801, 882},
        {802, 883}, {807, 888}, {808, 891}, {809, 892}, {821, 918}, {822, 919}, {823, 920}, {827, 901}, {828, 902},
        {848, 921}, {849, 922}, {850, 923}, {851, 923}, {852, 964}, {853, 965}, {876, 942}, {877, 941}, {920, 1025},
        {926, 1074}, {927, 1075}, {931, 1064}, {932, 1067}, {933, 1068}, {934, 1069}, {935, 1107}, {936, 1108},
        {937, 1109}, {942, 1076}, {943, 1077}, {951, 1042}, {952, 1043}, {957, 1104}, {958, 1105}, {959, 1106},
        {965, 1046}, {966, 1047}, {967, 1057}, {969, 1070}, {970, 1071}, {971, 1028}, {972, 1029}, {973, 1065},
        {977, 1035}, {978, 1056}, {979, 1114}, {996, 1053}, {997, 1054}, {998, 1055}, {999, 1080}, {1000, 1081}};
    if (national_species < 650) return national_species;
    if (national_species <= 721) return kalos[national_species - 650];
    for (const auto &l : later) {
        if (l[0] == national_species) return l[1];
    }
    return -1;
}

bool party_extract_block(std::vector<uint8_t> &p, std::vector<uint8_t> &out) {
    static const uint8_t pad[0x7F] = {
        0xA0, 0x92, 0xD1, 0x06, 0x07, 0xDB, 0x32, 0xA1, 0xAE, 0x01, 0xF5, 0xC5, 0x1E, 0x84, 0x4F, 0xE3, 0x53, 0xCA, 0x37,
        0xF4, 0xA7, 0xB0, 0x4D, 0xA0, 0x18, 0xB7, 0xC2, 0x97, 0xDA, 0x5F, 0x53, 0x2B, 0x75, 0xFA, 0x48, 0x16, 0xF8, 0xD4,
        0x8A, 0x6F, 0x61, 0x05, 0xF4, 0xE2, 0xFD, 0x04, 0xB5, 0xA3, 0x0F, 0xFC, 0x44, 0x92, 0xCB, 0x32, 0xE6, 0x1B, 0xB9,
        0xB1, 0x2E, 0x01, 0xB0, 0x56, 0x53, 0x36, 0xD2, 0xD1, 0x50, 0x3D, 0xDE, 0x5B, 0x2E, 0x0E, 0x52, 0xFD, 0xDF, 0x2F,
        0x7B, 0xCA, 0x63, 0x50, 0xA4, 0x67, 0x5D, 0x23, 0x17, 0xC0, 0x52, 0xE1, 0xA6, 0x30, 0x7C, 0x2B, 0xB6, 0x70, 0x36,
        0x5B, 0x2A, 0x27, 0x69, 0x33, 0xF5, 0x63, 0x7B, 0x36, 0x3F, 0x26, 0x9B, 0xA3, 0xED, 0x7A, 0x53, 0x00, 0xA4, 0x48,
        0xB3, 0x50, 0x9E, 0x14, 0xA0, 0x52, 0xDE, 0x7E, 0x10, 0x2B, 0x1B, 0x77, 0x6E};
    static const int width[18] = {0, 0, 0, 1, 0, 0, 0, 0, 1, 2, 4, 8, 1, 2, 4, 8, 4, 8};
    if (p.size() < 64) return false;
    size_t n = p.size() - 32;
    for (size_t i = 0; i < n; i++) p[i] ^= pad[i % 0x7F];
    for (size_t o = 0; o + 5 <= n;) {
        uint32_t key = rd32(&p[o]);
        o += 4;
        SaveXs x(key);
        uint8_t t = p[o++] ^ x.next();
        uint64_t size = 0;
        if (t == 1 || t == 2) continue;
        if (t == 4) {
            if (o + 4 > n) return false;
            size = rd32(&p[o]) ^ x.next32();
            o += 4;
        } else if (t == 5) {
            if (o + 5 > n) return false;
            uint32_t cnt = rd32(&p[o]) ^ x.next32();
            uint8_t sub = p[o + 4] ^ x.next();
            o += 5;
            if (sub >= 18 || !width[sub]) return false;
            size = (uint64_t)cnt * (uint64_t)width[sub];
        } else if (t < 18 && width[t]) {
            size = (uint64_t)width[t];
        } else {
            return false;
        }
        if (size > n - o) return false;
        if (key == 0x3AA1A9ADu) {
            out.resize((size_t)size);
            for (uint64_t i = 0; i < size; i++) out[(size_t)i] = p[o + (size_t)i] ^ x.next();
            return true;
        }
        o += (size_t)size;
    }
    return false;
}

void party_decrypt_slot(uint8_t d[0x158]) {
    static const uint8_t pos[96] = {
        0, 1, 2, 3, 0, 1, 3, 2, 0, 2, 1, 3, 0, 3, 1, 2, 0, 2, 3, 1, 0, 3, 2, 1,
        1, 0, 2, 3, 1, 0, 3, 2, 2, 0, 1, 3, 3, 0, 1, 2, 2, 0, 3, 1, 3, 0, 2, 1,
        1, 2, 0, 3, 1, 3, 0, 2, 2, 1, 0, 3, 3, 1, 0, 2, 2, 3, 0, 1, 3, 2, 0, 1,
        1, 2, 3, 0, 1, 3, 2, 0, 2, 1, 3, 0, 3, 1, 2, 0, 2, 3, 1, 0, 3, 2, 1, 0};
    uint32_t ec = rd32(d);
    uint32_t seed = ec;
    for (int i = 8; i < 0x158; i += 2) {
        if (i == 0x148) seed = ec;
        seed = 0x41C64E6Du * seed + 0x6073u;
        uint16_t v = (uint16_t)(d[i] | (d[i + 1] << 8)) ^ (uint16_t)(seed >> 16);
        d[i] = (uint8_t)v;
        d[i + 1] = (uint8_t)(v >> 8);
    }
    uint8_t src[0x140];
    std::memcpy(src, d + 8, sizeof src);
    int sv = (int)((ec >> 13) & 31u) % 24;
    for (int b = 0; b < 4; b++) {
        std::memcpy(d + 8 + 0x50 * b, src + 0x50 * pos[sv * 4 + b], 0x50);
    }
}

std::vector<PartyMon> party_parse_buffer(std::vector<uint8_t> save_bytes) {
    std::vector<PartyMon> result;
    std::vector<uint8_t> blk;
    if (!party_extract_block(save_bytes, blk)) return result;
    for (size_t i = 0; i + 0x158 <= blk.size() && i < 6 * 0x158; i += 0x158) {
        uint8_t d[0x158];
        std::memcpy(d, &blk[i], sizeof d);
        if (!rd32(d)) continue;
        party_decrypt_slot(d);
        PartyMon m;
        m.species = party_national(d[8] | (d[9] << 8));
        m.form = d[0x24];
        m.level = d[0x148];
        m.egg = ((rd32(d + 0x8C) >> 30) & 1u) != 0;
        uint32_t pid = rd32(d + 0x1C);
        uint32_t id = rd32(d + 0x0C);
        m.shiny = (((pid >> 16) ^ (pid & 0xFFFFu) ^ (id >> 16) ^ (id & 0xFFFFu)) < 16u);
        for (int k = 0; k < 13; k++) {
            unsigned c = (unsigned)d[0x58 + 2 * k] | ((unsigned)d[0x59 + 2 * k] << 8);
            if (!c) break;
            if (c < 0x80u) {
                m.name += (char)c;
            } else if (c < 0x800u) {
                m.name += (char)(0xC0u | (c >> 6));
                m.name += (char)(0x80u | (c & 63u));
            } else {
                m.name += (char)(0xE0u | (c >> 12));
                m.name += (char)(0x80u | ((c >> 6) & 63u));
                m.name += (char)(0x80u | (c & 63u));
            }
        }
        if (m.species <= 0 || m.species > 1025 || m.level > 100) continue;
        result.push_back(std::move(m));
    }
    return result;
}

bool party_read_save_file(const std::string &main_path, std::vector<PartyMon> &out_party) {
    out_party.clear();
    FILE *f = utf8_fopen(main_path, "rb");
    if (!f) return false;
    std::vector<uint8_t> buf;
    if (std::fseek(f, 0, SEEK_END) == 0) {
        long sz = std::ftell(f);
        if (sz > 0 && sz < (64L << 20) && std::fseek(f, 0, SEEK_SET) == 0) {
            buf.resize((size_t)sz);
            if (std::fread(buf.data(), 1, (size_t)sz, f) != (size_t)sz) buf.clear();
        }
    }
    std::fclose(f);
    if (buf.empty()) return false;
    out_party = party_parse_buffer(std::move(buf));
    return true;
}

bool party_load_species_map(const std::string &map_path, std::vector<PartySpeciesEntry> &entries) {
    entries.clear();
    FILE *f = utf8_fopen(map_path, "rb");
    if (!f) return false;
    char line[96];
    while (std::fgets(line, sizeof line, f)) {
        int sp = 0, fm = 0, mdl = 0, mfm = 0, reg = 0;
        if (std::sscanf(line, "%d %d %d %d %d", &sp, &fm, &mdl, &mfm, &reg) < 4) continue;
        entries.push_back({party_national(sp), fm, mdl, mfm, reg});
    }
    std::fclose(f);
    return true;
}

bool party_resolve_icon_model(const std::vector<PartySpeciesEntry> &entries, int species, int form,
                              int *out_model, int *out_form, int *out_region) {
    if (!out_model || !out_form || !out_region) return false;
    *out_region = 0;
    for (const auto &e : entries) {
        if (e.species == species && e.form == form) {
            *out_model = e.model;
            *out_form = e.mform;
            *out_region = e.region;
            return true;
        }
    }
    if (form != 0) {
        for (const auto &e : entries) {
            if (e.species == species && e.form == 0) {
                *out_model = e.model;
                *out_form = form;
                return true;
            }
        }
    }
    int m = party_model(species);
    if (m >= 0) {
        *out_model = m;
        *out_form = form;
        return true;
    }
    return false;
}

std::vector<std::string> party_icon_candidates(const std::vector<PartySpeciesEntry> &entries,
                                               int species, int form, bool shiny) {
    std::vector<std::string> out;
    int model = 0, mform = 0, region = 0;
    if (!party_resolve_icon_model(entries, species, form, &model, &mform, &region)) return out;

    const int forms[5] = {mform, form, 11 + form, 0, 11};
    const int regs[2] = {region, 0};
    const int sh[2] = {shiny ? 1 : 0, 0};
    char fname[64];

    for (int ri = 0; ri < 2; ri++) {
        if (ri == 1 && region == 0) break;
        for (int si = 0; si < 2; si++) {
            if (si == 1 && !shiny) break;
            for (int fi = 0; fi < 5; fi++) {
                bool dup = false;
                for (int k = 0; k < fi; k++) {
                    if (forms[k] == forms[fi]) { dup = true; break; }
                }
                if (dup || forms[fi] < 0) continue;
                std::snprintf(fname, sizeof fname, "pm%04d_%02d_%02d_00_%d.png",
                              model, forms[fi], regs[ri], sh[si]);
                out.emplace_back(fname);
            }
        }
    }
    return out;
}

}  // namespace launcher
