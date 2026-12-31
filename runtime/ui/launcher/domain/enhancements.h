// The gameplay enhancements there are: what the Enhancements page lists, and which switch of the runtime each one is.
// Pure C++17: zero ImGui/SDL dependencies (main.c needs it too, when a game starts without the start screen).
#pragma once

#include "gameplay_profile.h"

#include <string>
#include <vector>

namespace launcher {

// The one whose scene file is made from the player's own game files first (runtime/hle/sv_opposite_legendary.c)
inline constexpr const char *kOppositeLegendaryId = "opposite-legendary";
// And the one whose encounter table is (runtime/hle/sv_hisui_forms.c)
inline constexpr const char *kHisuiFormsId = "hisuian-forms";

const std::vector<EnhancementDescriptor> &built_in_enhancements();

// The runtime's switches (runtime/hle/enhancements.h) this profile turns on for this game
std::vector<const char *> enhancement_switches(const GameplayProfileConfig &cfg, GameSlot slot);

// Is the start screen to ask, once, "original or Complete Edition?" Not someone who has picked enhancements themselves.
// (Complete Edition kept from when it had none is asked: it does something now)
bool profile_question_due(bool asked, const GameplayProfileConfig &cfg);

}  // namespace launcher
