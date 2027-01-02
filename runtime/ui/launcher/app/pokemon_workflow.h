// Asynchronous Pokémon Save Editor workflow over JobRunner + IZaImportClient (PKHeX.Core).
// Preserves full Scarlet/Violet isolation, SaveEditGuard locking, save-fingerprint race checks,
// automatic pre-write backup, 350ms debounced legality checks, and zero UI-thread blocking.
#pragma once

#include "notifications.h"
#include "../domain/game_slot.h"
#include "../infra/job_runner.h"
#include "../infra/zaimport_client.h"
#include "../../pokemon_data.h"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace launcher {

using PkSlot = std::pair<int, int>;  // (box: -1 = party, slot: 0..29)

enum class PokemonJobKind {
    None = 0,
    List,
    Check,
    Apply,
    GiftCheck,  // wonder cards (.wc9) and Pokémon files (.pk*): what they'd add
    GiftApply,  // added
    Remove,     // Pokémon taken out of the save
};

enum class PokemonLoadErrorKind {
    None = 0,
    NoSave,
    HelperMissing,
    HelperLaunchFailed,
    HelperFailed,
    InvalidResponse,
};

struct PokemonWorkflowDeps {
    std::function<std::string(GameSlot)> resolve_save_root;
    std::function<std::string(GameSlot)> save_key;  // path|size|mtime or "" if missing
    std::function<std::string()> ui_lang_code;      // "en", "es", "zh-Hans"
    std::function<uint64_t()> now_ms;
    std::function<std::string(int stat_idx)> localized_stat_name;

    std::function<bool(const std::string &save_root, bool &out_busy, const std::function<void()> &body)>
        with_save_edit_lock;
    std::function<bool(GameSlot slot, std::string &out_backup_dir)> create_backup;
    std::function<void(const pk::Catalog &cat)> on_catalog_loaded;
    std::function<void(GameSlot slot)> on_save_mutated;
};

struct PokemonEditorState {
    GameSlot slot = GameSlot::Violet;
    std::string key;
    std::string tried_key;
    bool loaded = false;
    bool busy = false;
    PokemonJobKind active_job = PokemonJobKind::None;
    pk::Save save;
    pk::Catalog cat;
    std::string lang;
    PokemonLoadErrorKind error_kind = PokemonLoadErrorKind::None;
    std::string error;
    std::string status_msg;
    bool status_error = false;

    int box = 0;
    bool show_illegal_moves = false;
    PkSlot sel{-1, 0};
    bool has_sel = false;

    std::map<PkSlot, pk::Values> edits;
    std::map<PkSlot, pk::Mon> preview;
    std::string refused;
    unsigned rev = 0;
    unsigned checked_rev = 0;
    uint64_t check_due_ms = 0;

    std::vector<std::string> cards;  // wonder cards' / Pokémon files' paths, and what they'd add: waiting for a yes
    bool cards_to_party = false;     // (picked from the party's "+")
    std::vector<pk::Gift> gifts;
    std::string gifts_key;           // the save they were checked against
    std::vector<PkSlot> removing;    // the Pokémon whose removal is being asked about
    bool selecting = false;          // picking several of the open box's Pokémon, to remove them together
    std::set<int> marked;            // the slots picked, in `box`
    unsigned jumps = 0;              // counts the gifts that moved the page to their box (the view drops its search)
};

class PokemonWorkflow {
public:
    static constexpr const char *kJobKey = "pokemon_op";

    PokemonWorkflow(JobRunner &jobs, IZaImportClient &client, NotificationCenter &toasts,
                    PokemonWorkflowDeps deps);

    // Switches active Violet/Scarlet target save cleanly (blocked while Apply is running).
    // Unsaved edits are kept for when it is shown again (if its save is still the same then).
    bool select_slot(GameSlot slot);

    // The game chosen for Play (the sidebar's switcher): the editor goes to it when it changes, and the first time. The
    // editor's own switcher still picks the other game until then. True when another save is shown now; while an Apply
    // runs nothing happens, and the next call does it.
    bool follow_active_game(GameSlot active);

    // Call once per frame while Pokémon view is active: ingests completed job results and triggers
    // initial/changed save list or debounced legality check.
    void poll();

    // Clears a failed load attempt for the current save so the next poll() retries immediately.
    void retry_load();

    // Mutates staged edits for `slot_pos` (removes entry if equal to base save values).
    void set_edit(PkSlot slot_pos, const pk::Values &val);
    void undo_slot(PkSlot slot_pos);
    void undo_all();

    // Triggers async SaveEditGuard -> save-key verify -> backup -> zaimport --pokemon --apply.
    bool apply_edits();

    // Wonder cards (issue 249) and Pokémon files (issue 314): check_gifts() asks zaimport what they'd add (state().gifts); apply_gifts() adds them,
    // locked and backed up as an edit is. Refused while there are unsaved edits. A Pokémon goes to the boxes, or with
    // to_party to the party while it has room.
    bool check_gifts(const std::vector<std::string> &paths, bool to_party = false);
    bool apply_gifts();
    void cancel_gifts();

    // ask_remove() picks a Pokémon to take out of the save; confirm_remove() does it, locked and backed up as an edit
    // is. Refused while there are unsaved edits (the party closes up: their slots would move).
    void ask_remove(PkSlot slot_pos);
    void ask_remove_marked();
    // Selecting is for the open box's slots alone: another box, another game or the save read again drops the marks
    // (and set_selecting(false) ends it). toggle_mark() starts it; a locked or empty slot can't be marked.
    void set_selecting(bool on);
    void toggle_mark(int slot);
    bool confirm_remove();
    void cancel_remove();

    void select_mon(PkSlot slot_pos);
    void set_box(int box);
    void set_show_illegal_moves(bool show);

    const PokemonEditorState &state() const { return st_; }
    // Staged edits not applied yet, this game's or the other's.
    bool has_unsaved_edits() const { return !st_.edits.empty() || !kept_[0].edits.empty() || !kept_[1].edits.empty(); }

private:
    struct PendingResult {
        bool ready = false;
        PokemonJobKind kind = PokemonJobKind::None;
        GameSlot slot = GameSlot::Violet;
        std::string key;
        std::string lang;
        bool want_catalog = false;
        unsigned rev = 0;
        bool ok = false;
        PokemonLoadErrorKind error_kind = PokemonLoadErrorKind::None;
        std::string error;
        std::string backup;
        pk::Save save;
        pk::Catalog cat;
        std::vector<pk::Mon> mons;
        std::vector<pk::Gift> gifts;
    };

    struct KeptEdits {  // the other game's, not saved yet
        std::string key;  // of the save they were made on
        std::map<PkSlot, pk::Values> edits;
        PkSlot sel{-1, 0};
        int box = 0;
    };

    bool start_job(PokemonJobKind kind);
    void drop_edits_internal();
    void mark_edited_internal();
    uint64_t current_ms() const;

    JobRunner &jobs_;
    IZaImportClient &client_;
    NotificationCenter &toasts_;
    PokemonWorkflowDeps deps_;
    PokemonEditorState st_;
    KeptEdits kept_[2];
    bool followed_ = false;
    GameSlot followed_game_ = GameSlot::Violet;

    mutable std::mutex mu_;
    PendingResult pending_;
};

}  // namespace launcher
