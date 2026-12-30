#include "save_edit.h"
#include "../../../save_lock.h"

namespace launcher {

bool edit_save_in_place(const std::string &save_root, bool &out_busy, const std::function<void()> &body) {
    struct Lock {
        SaveLock l = {};
        SaveLockResult r;
        explicit Lock(const std::string &root) : r(save_lock_edit(root.c_str(), &l)) {}
        ~Lock() { if (r == SAVE_LOCK_OK) save_lock_release(&l); }
    } lock(save_root);
    out_busy = lock.r == SAVE_LOCK_BUSY;
    if (out_busy) return false;
    SaveRecordCarry carry(save_root + "/save_0");  // (gone before the lock is)
    body();
    return true;
}

}  // namespace launcher
