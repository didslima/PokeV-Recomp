#include "pokemon_workflow.h"
#include "../infra/utf8_path.h"
#include "log_private.h"

#include <chrono>
#include <cstdio>

namespace launcher {

PokemonWorkflow::PokemonWorkflow(JobRunner &jobs, IZaImportClient &client, NotificationCenter &toasts,
                                 PokemonWorkflowDeps deps)
    : jobs_(jobs), client_(client), toasts_(toasts), deps_(std::move(deps)) {}

uint64_t PokemonWorkflow::current_ms() const {
    if (deps_.now_ms) return deps_.now_ms();
    using namespace std::chrono;
    return static_cast<uint64_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void PokemonWorkflow::drop_edits_internal() {
    st_.edits.clear();
    st_.preview.clear();
    st_.refused.clear();
    st_.checked_rev = ++st_.rev;
}

void PokemonWorkflow::mark_edited_internal() {
    st_.rev++;
    st_.check_due_ms = current_ms() + 350ull;
    st_.status_msg.clear();
    st_.status_error = false;
}

bool PokemonWorkflow::select_slot(GameSlot slot) {
    if (st_.busy && st_.active_job == PokemonJobKind::Apply) return false;
    if (st_.slot == slot && (st_.loaded || !st_.error.empty() || st_.busy)) return false;
    if (st_.slot != slot && st_.loaded && !st_.edits.empty())
        kept_[slot_index(st_.slot)] = {st_.key, st_.edits, st_.sel, st_.box};
    st_.slot = slot;
    st_.loaded = false;
    st_.has_sel = false;
    st_.box = 0;
    st_.key.clear();
    st_.tried_key.clear();
    st_.error_kind = PokemonLoadErrorKind::None;
    st_.error.clear();
    st_.status_msg.clear();
    st_.status_error = false;
    cancel_gifts();
    cancel_remove();
    set_selecting(false);
    drop_edits_internal();
    return true;
}

bool PokemonWorkflow::follow_active_game(GameSlot active) {
    if (followed_ && followed_game_ == active) return false;
    if (st_.busy && st_.active_job == PokemonJobKind::Apply) return false;
    followed_ = true;
    followed_game_ = active;
    return st_.slot != active && select_slot(active);
}

void PokemonWorkflow::retry_load() {
    if (st_.busy) return;
    st_.tried_key.clear();
    st_.error_kind = PokemonLoadErrorKind::None;
    st_.error.clear();
}

void PokemonWorkflow::select_mon(PkSlot slot_pos) {
    st_.sel = slot_pos;
    st_.has_sel = true;
}

void PokemonWorkflow::set_selecting(bool on) {
    st_.selecting = on;
    st_.marked.clear();
}

void PokemonWorkflow::toggle_mark(int slot) {
    const pk::Mon *m = st_.save.at(st_.box, slot);
    if (!m || m->locked || st_.busy) return;
    st_.selecting = true;
    if (!st_.marked.erase(slot)) st_.marked.insert(slot);
}

void PokemonWorkflow::set_box(int box) {
    const int before = st_.box;
    if (st_.save.boxes <= 0) {
        st_.box = 0;
        return;
    }
    st_.box = ((box % st_.save.boxes) + st_.save.boxes) % st_.save.boxes;
    if (st_.box != before) st_.marked.clear();
}

void PokemonWorkflow::set_show_illegal_moves(bool show) {
    st_.show_illegal_moves = show;
}

void PokemonWorkflow::set_edit(PkSlot slot_pos, const pk::Values &val) {
    const pk::Mon *base = st_.save.at(slot_pos.first, slot_pos.second);
    if (!base) return;
    if (val == base->v) {
        st_.edits.erase(slot_pos);
    } else {
        st_.edits[slot_pos] = val;
    }
    mark_edited_internal();
}

void PokemonWorkflow::undo_slot(PkSlot slot_pos) {
    st_.edits.erase(slot_pos);
    st_.preview.erase(slot_pos);
    mark_edited_internal();
}

void PokemonWorkflow::undo_all() {
    drop_edits_internal();
}

bool PokemonWorkflow::apply_edits() {
    if (st_.busy || !st_.loaded || st_.edits.empty()) return false;
    if (st_.checked_rev != st_.rev || !st_.refused.empty()) return false;
    st_.status_msg.clear();
    st_.status_error = false;
    return start_job(PokemonJobKind::Apply);
}

bool PokemonWorkflow::check_gifts(const std::vector<std::string> &paths, bool to_party) {
    if (st_.busy || !st_.loaded || paths.empty()) return false;
    cancel_gifts();
    if (!st_.edits.empty()) {
        st_.status_msg = "Save or undo your edits before adding a gift.";
        st_.status_error = true;
        return false;
    }
    st_.cards = paths;
    st_.cards_to_party = to_party;
    st_.status_msg.clear();
    st_.status_error = false;
    return start_job(PokemonJobKind::GiftCheck);
}

bool PokemonWorkflow::apply_gifts() {
    if (st_.busy || !st_.loaded || st_.gifts.empty() || !st_.edits.empty()) return false;
    if (!start_job(PokemonJobKind::GiftApply)) return false;
    st_.gifts.clear();  // (answered)
    return true;
}

void PokemonWorkflow::cancel_gifts() {
    st_.cards.clear();
    st_.gifts.clear();
    st_.gifts_key.clear();
}

void PokemonWorkflow::ask_remove(PkSlot slot_pos) {
    cancel_remove();
    if (st_.busy || !st_.loaded || !st_.save.at(slot_pos.first, slot_pos.second)) return;
    if (!st_.edits.empty()) {
        st_.status_msg = "Save or undo your edits before removing a Pokémon.";
        st_.status_error = true;
        return;
    }
    st_.removing = {slot_pos};
}

void PokemonWorkflow::ask_remove_marked() {
    cancel_remove();
    for (int slot : st_.marked) {
        ask_remove({st_.box, slot});  // (its checks, for each)
        if (st_.removing.empty()) return;
    }
    st_.removing.clear();
    for (int slot : st_.marked) st_.removing.push_back({st_.box, slot});
}

bool PokemonWorkflow::confirm_remove() {
    if (st_.busy || !st_.loaded || st_.removing.empty() || !st_.edits.empty()) return false;
    st_.status_msg.clear();
    st_.status_error = false;
    if (!start_job(PokemonJobKind::Remove)) return false;
    st_.removing.clear();  // (answered)
    return true;
}

void PokemonWorkflow::cancel_remove() {
    st_.removing.clear();
}

bool PokemonWorkflow::start_job(PokemonJobKind kind) {
    if (st_.busy) return false;

    const GameSlot target_slot = st_.slot;
    const std::string slot_str = slot_key(target_slot);
    const std::string sr = deps_.resolve_save_root ? deps_.resolve_save_root(target_slot)
                                                   : slot_default_save_root(target_slot);
    const std::string main_path = sr + "/save_0/main";
    // For Apply, always verify against the save key we actually loaded in --list (catches external
    // modifications made between --list and --apply even before acquiring SaveEditGuard).
    const bool writes = (kind == PokemonJobKind::Apply || kind == PokemonJobKind::GiftApply ||
                         kind == PokemonJobKind::Remove);
    const bool gift = (kind == PokemonJobKind::GiftCheck || kind == PokemonJobKind::GiftApply);
    const std::vector<std::string> cards = st_.cards;
    const bool to_party = st_.cards_to_party;
    const std::string cur_key =
        (kind == PokemonJobKind::GiftApply) ? st_.gifts_key  // (the save the player was shown)
        : ((kind == PokemonJobKind::Apply || kind == PokemonJobKind::Remove) && !st_.key.empty())
            ? st_.key
            : (deps_.save_key ? deps_.save_key(target_slot) : std::string{});
    const std::string ui_lang = deps_.ui_lang_code ? deps_.ui_lang_code() : std::string("en");
    const std::string lang = (kind == PokemonJobKind::List || st_.lang.empty()) ? ui_lang : st_.lang;
    const bool want_catalog = !st_.cat.ok() || (lang != st_.lang);
    const unsigned rev = st_.rev;

    std::string edits_json = "{\"edits\": [";
    if (kind != PokemonJobKind::List) {
        bool first = true;
        for (const auto &e : st_.edits) {
            if (const pk::Mon *m = st_.save.at(e.first.first, e.first.second)) {
                edits_json += (first ? "" : ", ") + pk::edit_json(*m, e.second);
                first = false;
            }
        }
    }
    edits_json += "]}";
    if (kind == PokemonJobKind::Remove) {
        edits_json = "{\"edits\": [";
        for (const PkSlot &at : st_.removing) {
            const pk::Mon *m = st_.save.at(at.first, at.second);
            if (!m) return false;
            edits_json += std::string(&at == &st_.removing.front() ? "" : ", ") + "{\"box\": " + std::to_string(m->box) +
                          ", \"slot\": " + std::to_string(m->slot) + ", \"fingerprint\": " + pk::quoted(m->fingerprint) + "}";
        }
        edits_json += "]}";
    }

    st_.busy = true;
    st_.active_job = kind;

    auto task = [this, kind, writes, gift, cards, to_party, target_slot, slot_str, sr, main_path, cur_key, lang, want_catalog,
                 rev, edits_json](const JobContext &ctx) -> JobResult {
        PendingResult res;
        res.ready = true;
        res.kind = kind;
        res.slot = target_slot;
        res.key = cur_key;
        res.lang = lang;
        res.want_catalog = want_catalog;
        res.rev = rev;

        auto run_pk = [&](const std::vector<std::string> &args, pk::Json &out,
                          PokemonLoadErrorKind &err_kind, std::string &err) -> bool {
            if (!client_.available()) {
                log_err("[launcher] pokemon (%s): save editor helper (zaimport) is missing "
                        "(expected zaimport/zaimport or build/zaimport/zaimport)\n",
                        slot_str.c_str());
                err_kind = PokemonLoadErrorKind::HelperMissing;
                err = "The save editor helper (zaimport) is missing from this build. "
                      "Install a full release package or stage zaimport next to the launcher.";
                return false;
            }
            // Allow cooperative cancellation for read-only List/Check; never kill Apply mid-save-write.
            ZaImportCallResult r = gift ? client_.run_gift(args, sr)
                                   : writes ? client_.run_pokemon(args, sr)
                                       : client_.run_pokemon_cancellable(args, sr, [&ctx]() { return ctx.is_cancelled(); });
            if (r.exit_code == -2) {
                err_kind = PokemonLoadErrorKind::None;
                err = "Cancelled.";
                return false;
            }
            bool parsed = pk::json_parse(r.full_output, out);
            if (!parsed) {
                // If .NET/dyld prepended or appended stderr warnings around the JSON line, try parsing
                // the last line starting with '{' (bounded to that line so trailing stderr doesn't break it).
                const size_t pos = r.full_output.rfind("\n{");
                const size_t start = (pos != std::string::npos) ? (pos + 1)
                                   : (!r.full_output.empty() && r.full_output[0] == '{' ? 0 : std::string::npos);
                if (start != std::string::npos) {
                    const size_t eol = r.full_output.find('\n', start);
                    const std::string line = (eol == std::string::npos)
                                                 ? r.full_output.substr(start)
                                                 : r.full_output.substr(start, eol - start);
                    parsed = pk::json_parse(line, out);
                }
            }
            if (!parsed) {
                if (r.exit_code == -1) {
                    log_err("[launcher] pokemon (%s): zaimport failed to start (exit -1)\n",
                            slot_str.c_str());
                    err_kind = PokemonLoadErrorKind::HelperLaunchFailed;
                    err = "The save editor helper (zaimport) failed to start. "
                          "Verify that it is executable and its runtime dependencies are available.";
                } else if (r.exit_code != 0) {
                    std::string detail = r.last_line;
                    if (detail.rfind("error: ", 0) == 0) detail.erase(0, 7);
                    log_err("[launcher] pokemon (%s): zaimport exited %d without JSON: %.300s\n",
                            slot_str.c_str(), r.exit_code, r.full_output.c_str());
                    err_kind = PokemonLoadErrorKind::HelperFailed;
                    err = detail.empty()
                              ? ("The save editor helper failed (exit " + std::to_string(r.exit_code) + ").")
                              : ("The save editor helper failed (exit " + std::to_string(r.exit_code) + "): " + detail);
                } else {
                    log_err("[launcher] pokemon (%s): zaimport returned invalid JSON (exit 0): %.300s\n",
                            slot_str.c_str(), r.full_output.c_str());
                    err_kind = PokemonLoadErrorKind::InvalidResponse;
                    err = "The save editor helper returned an invalid response. Check the console or logs for details.";
                }
                return false;
            }
            if (out.type != pk::Json::OBJ) {
                log_err("[launcher] pokemon (%s): zaimport returned non-object JSON (exit %d)\n",
                        slot_str.c_str(), r.exit_code);
                err_kind = PokemonLoadErrorKind::InvalidResponse;
                err = "The save editor helper returned an invalid response. Check the console or logs for details.";
                return false;
            }
            if (r.exit_code != 0 || !out["ok"].b()) {
                err_kind = PokemonLoadErrorKind::HelperFailed;
                err = out["error"].str.empty()
                          ? ("The save editor helper failed (exit " + std::to_string(r.exit_code) + ").")
                          : out["error"].str;
                log_err("[launcher] pokemon (%s): zaimport error (exit %d): %s\n",
                        slot_str.c_str(), r.exit_code, err.c_str());
                return false;
            }
            err_kind = PokemonLoadErrorKind::None;
            return true;
        };

        const char *kUnexpected = "Unexpected answer from the save editor helper. Check the console or logs for details.";
        pk::Json out;
        if (kind == PokemonJobKind::List) {
            res.ok = run_pk({"--save", main_path, "--game", slot_str, "--lang", lang, "--list"},
                            out, res.error_kind, res.error);
            if (res.ok && !pk::read_save(out, res.save)) {
                res.ok = false;
                res.error_kind = PokemonLoadErrorKind::InvalidResponse;
                res.error = kUnexpected;
                log_err("[launcher] pokemon (%s): unexpected JSON structure from --list\n",
                        slot_str.c_str());
            }
            if (res.ok && want_catalog) {
                res.ok = run_pk({"--lang", lang, "--catalog"}, out, res.error_kind, res.error);
                if (res.ok && !pk::read_catalog(out, res.cat)) {
                    res.ok = false;
                    res.error_kind = PokemonLoadErrorKind::InvalidResponse;
                    res.error = kUnexpected;
                    log_err("[launcher] pokemon (%s): unexpected JSON structure from --catalog\n",
                            slot_str.c_str());
                }
            }
        } else {
            const std::string edits_file = sr + "/.pokemon-edits.json";
            auto run_edit = [&]() {
                if (writes) {
                    const std::string live_key = deps_.save_key ? deps_.save_key(target_slot) : std::string{};
                    if (live_key != cur_key) {
                        res.error = "the save changed meanwhile: nothing was written";
                        return;
                    }
                    if (!deps_.create_backup || !deps_.create_backup(target_slot, res.backup)) {
                        res.error = "the backup couldn't be made: nothing was changed";
                        return;
                    }
                }
                if (gift) {
                    std::vector<std::string> args = {"--save", main_path, "--game", slot_str, "--lang", lang,
                                                     writes ? "--apply" : "--check"};
                    if (to_party) args.push_back("--party");
                    args.insert(args.end(), cards.begin(), cards.end());
                    res.ok = run_pk(args, out, res.error_kind, res.error);
                    if (res.ok && !pk::read_gifts(out, res.gifts)) {
                        res.ok = false;
                        res.error_kind = PokemonLoadErrorKind::InvalidResponse;
                        res.error = kUnexpected;
                    }
                    return;
                }
                FILE *f = utf8_fopen(edits_file, "wb");
                if (!f) {
                    res.error = "the save folder can't be written";
                    return;
                }
                bool wrote = (std::fwrite(edits_json.data(), 1, edits_json.size(), f) == edits_json.size());
                wrote = (std::fclose(f) == 0) && wrote;
                if (wrote) {
                    res.ok = run_pk(
                        {"--save", main_path, "--game", slot_str, "--lang", lang,
                         kind == PokemonJobKind::Remove  ? "--remove"
                         : kind == PokemonJobKind::Apply ? "--apply"
                                                         : "--check",
                         edits_file},
                        out, res.error_kind, res.error);
                } else {
                    res.error = "the save folder can't be written";
                }
                utf8_remove_file(edits_file);
                if (res.ok && !pk::read_mons(out["pokemon"], res.mons)) {
                    res.ok = false;
                    res.error_kind = PokemonLoadErrorKind::InvalidResponse;
                    res.error = kUnexpected;
                    log_err("[launcher] pokemon (%s): unexpected JSON structure from %s\n",
                            slot_str.c_str(), kind == PokemonJobKind::Apply ? "--apply" : "--check");
                }
            };

            if (writes && deps_.with_save_edit_lock) {
                bool lock_busy = false;
                if (!deps_.with_save_edit_lock(sr, lock_busy, run_edit) || lock_busy) {
                    res.ok = false;
                    res.error = "The game is open on this save: close it first. Nothing was changed.";
                }
            } else {
                run_edit();
            }
        }

        {
            std::lock_guard<std::mutex> lk(mu_);
            pending_ = std::move(res);
        }
        return {true, false, ""};
    };

    if (!jobs_.start(kJobKey, std::move(task))) {
        st_.busy = false;
        st_.active_job = PokemonJobKind::None;
        return false;
    }
    return true;
}

void PokemonWorkflow::poll() {
    PendingResult done;
    {
        std::lock_guard<std::mutex> lk(mu_);
        if (pending_.ready) {
            done = std::move(pending_);
            pending_ = PendingResult{};
        }
    }

    if (done.ready) {
        // Ensure JobRunner has finished tearing down the completed worker slot before clearing st_.busy,
        // so an immediate back-to-back apply_edits()/start_job() in this frame is never rejected.
        jobs_.wait(kJobKey);
        st_.busy = false;
        st_.active_job = PokemonJobKind::None;
        const bool mine = (done.slot == st_.slot);

        if (done.kind == PokemonJobKind::List) {
            if (done.ok && done.want_catalog) {
                st_.cat = std::move(done.cat);
                st_.lang = done.lang;
                std::string stat_storage[6];
                const char *stats[6];
                for (int k = 0; k < 6; k++) {
                    if (done.lang != "en" && deps_.localized_stat_name) {
                        stat_storage[k] = deps_.localized_stat_name(k);
                        stats[k] = stat_storage[k].c_str();
                    } else {
                        stats[k] = pk::STAT_NAMES[k];
                    }
                }
                for (auto &n : st_.cat.natures) n.name = pk::nature_label(n, stats);
                if (deps_.on_catalog_loaded) deps_.on_catalog_loaded(st_.cat);
            }
            if (mine) {
                st_.loaded = done.ok;
                st_.error_kind = done.ok ? PokemonLoadErrorKind::None : done.error_kind;
                st_.error = done.ok ? "" : done.error;
                if (done.ok) {
                    st_.save = std::move(done.save);
                    st_.key = done.key;
                    KeptEdits kept = std::move(kept_[slot_index(st_.slot)]);
                    kept_[slot_index(st_.slot)] = KeptEdits{};
                    if (!kept.edits.empty() && kept.key == done.key) {
                        st_.edits = std::move(kept.edits);
                        st_.sel = kept.sel;
                        st_.has_sel = true;
                        st_.box = kept.box;
                        mark_edited_internal();  // (checked again)
                    } else if (!kept.edits.empty()) {
                        st_.status_msg = "The save changed: it was read again and the unsaved edits were dropped.";
                        st_.status_error = true;
                    }
                } else {
                    st_.tried_key = done.key;
                }
                if (done.ok && !(st_.has_sel && st_.save.at(st_.sel.first, st_.sel.second))) {
                    st_.has_sel = !st_.save.mons.empty();
                    if (st_.has_sel) st_.sel = {st_.save.mons[0].box, st_.save.mons[0].slot};
                }
                if (st_.box >= st_.save.boxes) st_.box = 0;
            }
        } else if (done.kind == PokemonJobKind::Check) {
            if (mine && done.rev == st_.rev) {
                st_.checked_rev = done.rev;
                st_.refused = done.ok ? "" : done.error;
                st_.preview.clear();
                for (const auto &m : done.mons) {
                    st_.preview[{m.box, m.slot}] = m;
                }
            }
        } else if (done.kind == PokemonJobKind::GiftCheck) {
            if (mine) {
                if (done.ok) {
                    st_.gifts = std::move(done.gifts);
                    st_.gifts_key = done.key;
                } else {
                    st_.status_msg = std::string("Not added: ") + done.error;
                    st_.status_error = true;
                    toasts_.push(ToastKind::Error, "Gift not added", done.error);
                }
            }
        } else if (done.kind == PokemonJobKind::GiftApply) {
            if (mine) {
                st_.status_error = !done.ok;
                if (done.ok) {
                    st_.status_msg = std::string("Added and verified. Backup: ") + done.backup;
                    toasts_.push(ToastKind::Success, "Gift added to the save", st_.status_msg);
                    for (const auto &g : done.gifts) {  // (to the box it went to; an item card has none)
                        if (!g.pokemon) continue;
                        if (g.box >= 0) st_.box = g.box;
                        st_.sel = {g.box, g.slot};
                        st_.has_sel = true;
                        st_.jumps++;
                        break;
                    }
                    st_.loaded = false;  // (read the save again)
                    st_.key.clear();
                    st_.tried_key.clear();
                } else {
                    st_.status_msg = std::string("Not added: ") + done.error;
                    toasts_.push(ToastKind::Error, "Gift not added", done.error);
                }
            }
            if ((done.ok || !done.backup.empty()) && deps_.on_save_mutated) {
                deps_.on_save_mutated(done.slot);
            }
        } else if (done.kind == PokemonJobKind::Remove) {
            if (mine) {
                st_.status_error = !done.ok;
                if (done.ok) {
                    st_.status_msg = std::string("Removed and verified. Backup: ") + done.backup;
                    toasts_.push(ToastKind::Success, "Pokémon removed", st_.status_msg);
                    st_.loaded = false;  // (read the save again)
                    st_.has_sel = false;
                    set_selecting(false);
                    st_.key.clear();
                    st_.tried_key.clear();
                } else {
                    st_.status_msg = std::string("Not removed: ") + done.error;
                    toasts_.push(ToastKind::Error, "Pokémon not removed", done.error);
                }
            }
            if ((done.ok || !done.backup.empty()) && deps_.on_save_mutated) {
                deps_.on_save_mutated(done.slot);
            }
        } else if (done.kind == PokemonJobKind::Apply) {
            if (mine) {
                st_.status_error = !done.ok;
                if (done.ok) {
                    for (const auto &m : done.mons) {
                        for (auto &o : st_.save.mons) {
                            if (o.box == m.box && o.slot == m.slot) o = m;
                        }
                    }
                    drop_edits_internal();
                    st_.key = deps_.save_key ? deps_.save_key(st_.slot) : std::string{};
                    st_.status_msg = std::string("Saved and verified. Backup: ") + done.backup;
                    toasts_.push(ToastKind::Success, "Pokémon save updated", st_.status_msg);
                } else {
                    st_.status_msg = std::string("Not saved: ") + done.error;
                    toasts_.push(ToastKind::Error, "Pokémon save failed", done.error);
                }
            }
            if ((done.ok || !done.backup.empty()) && deps_.on_save_mutated) {
                deps_.on_save_mutated(done.slot);
            }
        }
    }

    if (st_.busy) return;

    const std::string live_key = deps_.save_key ? deps_.save_key(st_.slot) : std::string{};
    const std::string ui_lang = deps_.ui_lang_code ? deps_.ui_lang_code() : std::string("en");

    if (live_key.empty()) {
        st_.loaded = false;
        st_.key.clear();
        st_.tried_key.clear();
        drop_edits_internal();
        st_.error_kind = PokemonLoadErrorKind::NoSave;
        st_.error = "No save file found for this game yet. Launch it and save at least once first.";
    } else if (live_key != (st_.loaded ? st_.key : st_.tried_key) ||
               (st_.loaded && st_.edits.empty() && st_.lang != ui_lang)) {
        if (!st_.edits.empty()) {
            drop_edits_internal();
            st_.status_msg = "The save changed: it was read again and the unsaved edits were dropped.";
            st_.status_error = true;
        }
        st_.loaded = false;
        st_.error_kind = PokemonLoadErrorKind::None;
        st_.error.clear();
        start_job(PokemonJobKind::List);
    } else if (st_.loaded && st_.checked_rev != st_.rev && current_ms() >= st_.check_due_ms) {
        if (st_.edits.empty()) {
            drop_edits_internal();
        } else {
            start_job(PokemonJobKind::Check);
        }
    }
}

}  // namespace launcher
