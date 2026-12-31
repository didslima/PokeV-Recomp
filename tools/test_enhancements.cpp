// The Enhancements page's choice, from its file to the game's switches (tools/test_enhancements.py)
#include "../runtime/hle/enhancements.h"
#include "../runtime/ui/launcher/domain/enhancements.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#ifdef _WIN32
static int setenv(const char *k, const char *v, int) { return _putenv_s(k, v); }
static int unsetenv(const char *k) { return _putenv_s(k, ""); }
#endif

using namespace launcher;
#define EXCLUSIVES "LARECOMP_SV_VERSION_EXCLUSIVES"
#define PAST "LARECOMP_SV_PARADOX_PAST"
#define FUTURE "LARECOMP_SV_PARADOX_FUTURE"
#define ARMOR "LARECOMP_SV_CROSS_VERSION_ARMOR"
#define STARTERS "LARECOMP_SV_STARTER_RAIDS"
#define PARADOXES "LARECOMP_SV_PARADOX_RAIDS"
#define WAKE "LARECOMP_SV_WAKE_LEAVES_RAIDS"
#define HISUI "LARECOMP_SV_HISUI_FORMS"
#define LEGENDARY "LARECOMP_SV_OPPOSITE_LEGENDARY"
#define SNACKS "LARECOMP_SV_SNACK_LEGENDARIES"
static const char *const ALL[] = {EXCLUSIVES, PAST, FUTURE, ARMOR, STARTERS, PARADOXES, WAKE, SNACKS, LEGENDARY, HISUI};
static std::string root;
extern "C" const char *rt_data_root(void) { return root.c_str(); }

static void profile(const char *text) {
    const std::string p = root + "/gameplay_profiles.ini";
    if (!text) { std::remove(p.c_str()); return; }
    FILE *f = std::fopen(p.c_str(), "wb");
    std::fputs(text, f), std::fclose(f);
}
static std::set<std::string> booted(const char *slot) {
    rt_enhancements_load(slot);
    std::set<std::string> on;
    for (const char *e : ALL)
        if (rt_enhancement_on(e)) on.insert(e);
    return on;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    root = argv[1];
    const std::set<std::string> none, complete = {EXCLUSIVES, PAST, FUTURE, ARMOR, STARTERS, PARADOXES, WAKE, SNACKS, HISUI};
    for (const char *game : {"scarlet", "violet"}) {
        // the original game: nothing chosen yet, Vanilla (also with choices kept from Custom), a damaged file
        profile(nullptr), assert(booted(game) == none);
        profile("version = 1\nprofile = vanilla\ncustom_enabled = opposite-legendary,armor-exchange\n"), assert(booted(game) == none);
        profile("version = 1\nprofile = BROKEN\ncustom_enabled = armor-exchange\n"), assert(booted(game) == none);
        // Complete Edition: all but the prototype
        GameplayProfileConfig cfg;
        cfg.active_profile = GameplayProfileKind::CompleteEdition;
        assert(save_gameplay_profile_file(root + "/gameplay_profiles.ini", cfg)), assert(booted(game) == complete);
        // Custom: what was picked and no more, one the program doesn't know left alone
        cfg.active_profile = GameplayProfileKind::Custom;
        const std::pair<const char *, std::set<std::string>> one[] = {{"unified-encounters", {EXCLUSIVES}}, {"paradox-pokemon", {PAST, FUTURE}},
            {"armor-exchange", {ARMOR}}, {"starter-raids", {STARTERS}}, {"paradox-raids", {PARADOXES}}, {"wake-leaves-raids", {WAKE}}, {"snack-legendaries", {SNACKS}},
            {kHisuiFormsId, {HISUI}}, {kOppositeLegendaryId, {LEGENDARY}}, {"of-a-newer-version", {}}};
        for (const auto &o : one) {
            cfg.custom_enabled_ids = {o.first};
            assert(save_gameplay_profile_file(root + "/gameplay_profiles.ini", cfg)), assert(booted(game) == o.second);
        }
    }
    // the variable goes first where it is set, both ways
    setenv(ARMOR, "1", 1), assert(booted("violet") == std::set<std::string>{ARMOR});
    GameplayProfileConfig cfg;
    cfg.active_profile = GameplayProfileKind::CompleteEdition;
    assert(save_gameplay_profile_file(root + "/gameplay_profiles.ini", cfg));
    for (const char *off : {"0", "2", "yes"}) setenv(ARMOR, off, 1), assert(booted("violet") == (std::set<std::string>{EXCLUSIVES, PAST, FUTURE, STARTERS, PARADOXES, WAKE, SNACKS, HISUI}));
    unsetenv(ARMOR), assert(booted("violet") == complete);
    rt_enhancements_clear();
    for (const char *e : ALL) assert(!rt_enhancement_on(e));

    // the one-time question: everyone once, but for who has picked their own
    for (auto kind : {GameplayProfileKind::Vanilla, GameplayProfileKind::CompleteEdition, GameplayProfileKind::Custom}) {
        cfg.active_profile = kind, cfg.custom_enabled_ids.clear();
        assert(profile_question_due(false, cfg) && !profile_question_due(true, cfg));
        cfg.custom_enabled_ids = {"armor-exchange"};
        assert(profile_question_due(false, cfg) == (kind != GameplayProfileKind::Custom) && !profile_question_due(true, cfg));
    }

    EnhancementRegistry reg;
    for (const auto &d : built_in_enhancements()) {
        assert(reg.register_enhancement(d));  // (its id is a good one, and no other's)
        assert(!d.name_pt.empty() && !d.description.empty() && !d.description_pt.empty());
    }
    std::puts("enhancements: from the page's file to the game's switches - passed");
}
