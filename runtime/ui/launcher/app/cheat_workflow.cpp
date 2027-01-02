#include "cheat_workflow.h"

namespace launcher {

CheatWorkflow::CheatWorkflow(JobRunner &jobs, IZaImportClient &client, NotificationCenter &toasts,
                             CheatWorkflowDeps deps)
    : jobs_(jobs), client_(client), toasts_(toasts), deps_(std::move(deps)) {}

bool CheatWorkflow::refresh_shiny_charm(GameSlot slot, bool force) {
    const int sidx = slot_index(slot);
    const std::string slot_name = slot_key(slot);
    const std::string sr = deps_.resolve_save_root ? deps_.resolve_save_root(slot) : slot_default_save_root(slot);
    const std::string main_path = sr + "/save_0/main";
    const std::string key = deps_.save_fingerprint ? deps_.save_fingerprint(slot_name, main_path) : (slot_name + "|");

    {
        std::lock_guard<std::mutex> lk(mu_);
        // Never start a query while another query or an apply operation is active.
        // If the user switched slots or requested a forced refresh while busy, remember it so
        // the next poll after completion runs it rather than silently dropping the request.
        if (state_.query_running || state_.apply_running) {
            if (force || state_.shiny_slot != slot) {
                if (pending_query_ && pending_query_slot_ == slot) {
                    pending_query_force_ = pending_query_force_ || force;
                } else {
                    pending_query_ = true;
                    pending_query_slot_ = slot;
                    pending_query_force_ = force;
                }
            }
            return false;
        }
        if (pending_query_ && pending_query_slot_ == slot) {
            force = force || pending_query_force_;
            pending_query_ = false;
            pending_query_force_ = false;
        }
        if (!force && !key.empty() && key == state_.shiny_charm_by_slot[sidx].key) {
            state_.shiny_slot = slot;
            state_.shiny_charm = state_.shiny_charm_by_slot[sidx];
            return false;
        }
    }

    const bool has_save = deps_.file_exists ? deps_.file_exists(main_path) : false;
    if (!has_save) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.query_running || state_.apply_running) return false;
        CheatToggleState st{};
        st.key = key;
        st.err = "No save file found for this game yet.";
        state_.shiny_slot = slot;
        state_.shiny_charm_by_slot[sidx] = st;
        state_.shiny_charm = std::move(st);
        return false;
    }

    const bool game_open = deps_.is_game_in_play && deps_.is_game_in_play();
    const bool build_busy = deps_.is_build_busy && deps_.is_build_busy();
    if (game_open || build_busy) {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.query_running || state_.apply_running) return false;
        CheatToggleState st{};
        st.key.clear();  // Retry automatically once game closes / build finishes
        st.err = "Close the game to read the save.";
        state_.shiny_slot = slot;
        state_.shiny_charm_by_slot[sidx] = st;
        state_.shiny_charm = std::move(st);
        return false;
    }

    uint64_t start_gen = 0, token = 0;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.query_running || state_.apply_running) return false;
        state_.query_running = true;
        token = ++query_token_;
        start_gen = mutation_gen_;
        state_.shiny_slot = slot;
        // Invalidate only this slot's stale cached state when fingerprint changed, leaving
        // the other game's cached Shiny Charm state completely isolated.
        if (state_.shiny_charm_by_slot[sidx].key != key) {
            state_.shiny_charm_by_slot[sidx] = CheatToggleState{};
        }
        state_.shiny_charm = state_.shiny_charm_by_slot[sidx];
    }

    auto task = [this, slot, sidx, main_path, slot_name, sr, key, start_gen, token](const JobContext &ctx) -> JobResult {
        ZaImportCallResult r = client_.query_cheat_cancellable(
            main_path, slot_name, "shiny_charm", sr, [&ctx]() { return ctx.is_cancelled(); });
        if (r.exit_code == -2) {
            std::lock_guard<std::mutex> lk(mu_);
            if (query_token_ == token) state_.query_running = false;
            return {false, true, "cancelled"};
        }
        CheatToggleState st{};
        st.key = key;
        if (r.exit_code == 0 && cheat_parse_state(r.last_line.c_str(), st)) {
            st.valid = true;
        } else {
            st = CheatToggleState{};
            st.key = key;
            st.err = "Couldn't read the save: " + sanitize_zaimport_error(r.last_line);
        }
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (query_token_ == token) state_.query_running = false;
            // Discard stale query result if an apply or explicit invalidation occurred while in flight.
            if (mutation_gen_ == start_gen) {
                state_.shiny_slot = slot;
                state_.shiny_charm_by_slot[sidx] = st;
                state_.shiny_charm = st;
            }
        }
        return {st.valid, false, st.err};
    };

    if (!jobs_.start(kQueryJobKey, std::move(task))) {
        std::lock_guard<std::mutex> lk(mu_);
        // The previous job clears query_running from inside its task, a moment before JobRunner marks that job finished:
        // a poll in between is refused here. No task will run for this token, so release it now, whatever is_running()
        // says (the job it sees is the previous one, which has already let go of the flag). The next poll tries again.
        if (query_token_ == token) state_.query_running = false;
        // A forced refresh stays queued: its slot's key may be unchanged, and an ordinary poll would skip it.
        if (force && (!pending_query_ || pending_query_slot_ == slot)) {
            pending_query_ = true;
            pending_query_slot_ = slot;
            pending_query_force_ = true;
        }
        return false;
    }
    return true;
}

void CheatWorkflow::refresh_clothing(GameSlot slot) {
    const int sidx = slot_index(slot);
    const std::string slot_name = slot_key(slot);
    const std::string sr = deps_.resolve_save_root ? deps_.resolve_save_root(slot) : slot_default_save_root(slot);
    const std::string main_path = sr + "/save_0/main";
    const std::string key = deps_.save_fingerprint ? deps_.save_fingerprint(slot_name, main_path) : (slot_name + "|");
    if (deps_.file_exists && !deps_.file_exists(main_path)) {
        std::lock_guard<std::mutex> lk(mu_);
        state_.clothing[sidx] = ClothingState{};
        clothing_key_[sidx].clear();
        return;
    }
    if ((deps_.is_game_in_play && deps_.is_game_in_play()) || (deps_.is_build_busy && deps_.is_build_busy())) return;
    if (!client_.available() || jobs_.is_running(kClothingJobKey)) return;

    uint64_t start_gen = 0;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.apply_running || clothing_key_[sidx] == key) return;
        state_.clothing[sidx] = ClothingState{};
        start_gen = mutation_gen_;
    }
    jobs_.start(kClothingJobKey, [this, sidx, main_path, slot_name, sr, key, start_gen](const JobContext &ctx) -> JobResult {
        ZaImportCallResult r = client_.query_cheat_cancellable(
            main_path, slot_name, kClothingId, sr, [&ctx]() { return ctx.is_cancelled(); });
        if (r.exit_code == -2) return {false, true, "cancelled"};
        ClothingState st{};
        const bool ok = r.exit_code == 0 && clothing_parse_state(r.last_line.c_str(), st);
        std::lock_guard<std::mutex> lk(mu_);
        if (mutation_gen_ == start_gen) {  // (an edit in between: read again)
            state_.clothing[sidx] = st;
            clothing_key_[sidx] = key;  // (a failed read too: not asked again until the save changes)
        }
        return {ok, false, ""};
    });
}

bool CheatWorkflow::apply_cheats(GameSlot slot,
                                 const std::vector<std::pair<std::string, int>> &apply_items,
                                 const std::string &remove_id) {
    const int sidx = slot_index(slot);
    // Reject runtime-only cheat IDs defensively and clamp quantities against catalog bounds.
    const auto catalog = default_cheat_catalog();
    std::vector<std::pair<std::string, int>> filtered;
    for (const auto &it : apply_items) {
        if (it.first == "higher_shiny_rate" || it.first == "tera_raid_shiny" ||
            it.first == "trade_evolution" || it.first == "iv_judge" || it.first == "shiny_sound" || it.first == "shiny_notice" ||
            it.first == "shiny_sparkle" || it.first == "exp_multiplier") continue;
        int qty = it.second;
        for (const auto &c : catalog) {
            if (it.first == c.id) {
                const int hi = c.max_qty > 0 ? c.max_qty : 1;
                if (qty < 1) qty = 1;
                if (qty > hi) qty = hi;
                break;
            }
        }
        filtered.emplace_back(it.first, qty);
    }

    auto fail_sync = [&](const std::string &msg) {
        std::lock_guard<std::mutex> lk(mu_);
        state_.last_failed[sidx] = true;
        state_.last_message[sidx] = msg;
        toasts_.push(ToastKind::Error, "Cheat could not be applied", msg);
        return false;
    };

    if (filtered.empty() && remove_id.empty()) {
        return fail_sync("No cheats selected in this view.");
    }

    const bool game_open = deps_.is_game_in_play && deps_.is_game_in_play();
    const bool build_busy = deps_.is_build_busy && deps_.is_build_busy();
    if (game_open || build_busy) {
        return fail_sync("Close the game and wait for setup to finish before editing saves.");
    }

    const std::string slot_name = slot_key(slot);
    const std::string sr = deps_.resolve_save_root ? deps_.resolve_save_root(slot) : slot_default_save_root(slot);
    const std::string main_path = sr + "/save_0/main";
    if (deps_.file_exists && !deps_.file_exists(main_path)) {
        return fail_sync("No save file found for this game yet. Launch and save at least once first.");
    }
    if (!client_.available()) {
        return fail_sync("Save editor helper (zaimport) is missing from this build.");
    }

    {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_.apply_running) return false;
        state_.apply_running = true;
        ++mutation_gen_;
        state_.last_failed[sidx] = false;
        state_.last_message[sidx].clear();
    }

    auto task = [this, slot, sidx, slot_name, sr, main_path, filtered, remove_id](const JobContext &) -> JobResult {
        bool ok = false;
        std::string msg;
        bool lock_busy = false;

        auto body = [&]() {
            std::string backup_dir;
            if (!deps_.create_backup || !deps_.create_backup(slot, backup_dir)) {
                msg = "Could not create automatic save backup: nothing was modified.";
                return;
            }
            ZaImportCallResult r = client_.mutate_cheats(main_path, slot_name, filtered, remove_id, sr);
            if (r.exit_code != 0) {
                msg = "Save edit failed: " + sanitize_zaimport_error(r.last_line);
                return;
            }
            ok = true;
            const bool wardrobe = !filtered.empty() && filtered.front().first == kClothingId;
            msg = !remove_id.empty()
                      ? "Cheat removed and verified (backup created)."
                      : wardrobe ? "Wardrobe updated and verified (backup created)."
                      : ("Applied " + std::to_string(filtered.size()) + " cheat(s) and verified save integrity (backup created).");
        };

        if (deps_.with_save_edit_lock) {
            if (!deps_.with_save_edit_lock(sr, lock_busy, body) || lock_busy) {
                ok = false;
                msg = "The game is open on this save: close it first. Nothing was changed.";
            }
        } else {
            body();
        }

        {
            std::lock_guard<std::mutex> lk(mu_);
            state_.apply_running = false;
            ++mutation_gen_;
            state_.last_failed[sidx] = !ok;
            state_.last_message[sidx] = msg;
            if (ok) {
                state_.shiny_charm_by_slot[sidx].key.clear();
                clothing_key_[sidx].clear();
                if (state_.shiny_slot == slot) state_.shiny_charm.key.clear();
                for (const auto &it : filtered) state_.applied_ids[sidx].push_back(it.first);
            }
        }

        if (ok) {
            if (deps_.on_save_mutated) deps_.on_save_mutated(slot);
            toasts_.push(ToastKind::Success, "Save updated", msg);
        } else {
            toasts_.push(ToastKind::Error, "Save edit failed", msg);
        }
        return {ok, false, msg};
    };

    if (!jobs_.start(kApplyJobKey, std::move(task))) {
        std::lock_guard<std::mutex> lk(mu_);
        state_.apply_running = false;
        return false;
    }
    return true;
}

void CheatWorkflow::invalidate_shiny_cache() {
    std::lock_guard<std::mutex> lk(mu_);
    ++mutation_gen_;
    pending_query_ = false;
    pending_query_force_ = false;
    state_.shiny_charm.key.clear();
    for (int i = 0; i < kGameSlotCount; i++) {
        state_.shiny_charm_by_slot[i].key.clear();
        clothing_key_[i].clear();
    }
}

CheatWorkflowSnapshot CheatWorkflow::snapshot() const {
    std::lock_guard<std::mutex> lk(mu_);
    return state_;
}

}  // namespace launcher
