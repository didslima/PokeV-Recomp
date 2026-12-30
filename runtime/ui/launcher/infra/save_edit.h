// A save changed in place from the start screen: the one way there is to do it, for whichever editor.
//
// What this program knows of a save beside the game's own data goes by the save's contents (its hash: runtime/hle/
// sv_opposite_save.h), so an editor that wrote the file and nothing else would leave a save nothing is known of: the Area Zero
// legendary caught in it would be met again. Not part of the lock (SaveEditGuard, save_lock.h): an import or a restore holds that one
// too, and there another save takes the place, whose own list comes with its folder.
#pragma once
#include <functional>
#include <string>
#include "../../../hle/sv_opposite_save.h"

namespace launcher {

// For as long as it lives, the save in `dir` (.../save_0) is changed in place. An edit that failed left the file as it was: nothing
// to write down then
class SaveRecordCarry {
public:
    explicit SaveRecordCarry(std::string dir) : dir_(std::move(dir)), was_(sv_opposite_edit_before(dir_.c_str())) {}
    ~SaveRecordCarry() { sv_opposite_edit_after(dir_.c_str(), was_); }
    SaveRecordCarry(const SaveRecordCarry &) = delete;
    SaveRecordCarry &operator=(const SaveRecordCarry &) = delete;

private:
    std::string dir_;
    SvOppositeEdit was_;
};

// Runs body() on <save_root>/save_0 with the save locked. false and out_busy: a game runs on it, body wasn't run
bool edit_save_in_place(const std::string &save_root, bool &out_busy, const std::function<void()> &body);

}  // namespace launcher
