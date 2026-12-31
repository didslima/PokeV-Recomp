// Asynchronous Cheats workflow coordinator over JobRunner + IZaImportClient.
// Fixes:
//  1) Permanent post-setup lockout bug: gates on explicit `is_build_busy()` bool (NEVER `!g_job.empty()`).
//  2) UI-thread freeze: runs Shiny Charm query and save backup + cheat apply asynchronously on JobRunner.
//  3) Enforces SaveEditGuard lock -> automatic backup -> zaimport apply -> verified exit 0 before reporting success.
#pragma once

#include "notifications.h"
#include "../domain/cheats_model.h"
#include "../domain/clothing_model.h"
#include "../domain/game_slot.h"
#include "../infra/job_runner.h"
#include "../infra/zaimport_client.h"

#include <functional>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace launcher {

struct CheatWorkflowDeps {
    std::function<bool()> is_game_in_play;
    std::function<bool()> is_build_busy;
    std::function<std::string(GameSlot)> resolve_save_root;  // e.g. "save" or "save/scarlet"
    std::function<bool(const std::string &path)> file_exists;
    std::function<std::string(const std::string &slot_name, const std::string &main_path)> save_fingerprint;

    // Exclusive lock guard callback: runs `body()` while holding OS save lock on `save_root`.
    // Returns false with `out_busy = true` if another process holds the save lock.
    std::function<bool(const std::string &save_root, bool &out_busy, const std::function<void()> &body)>
        with_save_edit_lock;

    // Creates automatic timestamped backup before save mutation. Returns true and fills `out_backup_dir`.
    std::function<bool(GameSlot slot, std::string &out_backup_dir)> create_backup;

    // Called after a verified save mutation so Saves / Party / Pokémon views invalidate caches.
    std::function<void(GameSlot slot)> on_save_mutated;
};

struct CheatWorkflowSnapshot {
    bool query_running = false;
    bool apply_running = false;
    GameSlot shiny_slot = GameSlot::Violet;
    CheatToggleState shiny_charm;  // Mirrors most recently updated slot (legacy test compat)
    CheatToggleState shiny_charm_by_slot[kGameSlotCount];
    bool last_failed[kGameSlotCount] = {false, false};
    std::string last_message[kGameSlotCount];
    std::vector<std::string> applied_ids[kGameSlotCount];
    ClothingState clothing[kGameSlotCount];  // the wardrobe's choice, read from the save's record

    const CheatToggleState &shiny_charm_for(GameSlot slot) const {
        return shiny_charm_by_slot[slot_index(slot)];
    }
    bool query_running_for(GameSlot slot) const {
        return query_running && shiny_slot == slot;
    }
};

class CheatWorkflow {
public:
    static constexpr const char *kQueryJobKey = "cheat_query";
    static constexpr const char *kApplyJobKey = "cheat_apply";
    static constexpr const char *kClothingJobKey = "cheat_clothing_query";

    CheatWorkflow(JobRunner &jobs, IZaImportClient &client, NotificationCenter &toasts, CheatWorkflowDeps deps);

    // Asynchronously refreshes Shiny Charm state for `slot` when save fingerprint changed or `force` is true.
    bool refresh_shiny_charm(GameSlot slot, bool force = false);

    // Asynchronously applies quantity cheats (or removes `remove_id`, e.g. "shiny_charm") to `slot`.
    // Refuses runtime-only cheats before touching disk or invoking zaimport.
    bool apply_cheats(GameSlot slot,
                      const std::vector<std::pair<std::string, int>> &apply_items,
                      const std::string &remove_id = "");

    // Asynchronously reads `slot`'s clothing choice when the save changed (nothing while the game or a setup runs).
    void refresh_clothing(GameSlot slot);

    void invalidate_shiny_cache();
    CheatWorkflowSnapshot snapshot() const;

private:
    JobRunner &jobs_;
    IZaImportClient &client_;
    NotificationCenter &toasts_;
    CheatWorkflowDeps deps_;
    mutable std::mutex mu_;
    CheatWorkflowSnapshot state_;
    uint64_t mutation_gen_ = 0;
    std::string clothing_key_[kGameSlotCount];  // the save the choice above was read from ("": read again)
    uint64_t query_token_ = 0;  // identifies the refresh that set state_.query_running: only that one may clear it
    bool pending_query_ = false;
    GameSlot pending_query_slot_ = GameSlot::Violet;
    bool pending_query_force_ = false;
};

}  // namespace launcher
