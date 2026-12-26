// "Add DLC": the player's own DLC packages into a game that is set up already. One workflow for every entry point (Home,
// the Games page), on a JobRunner worker. Pure C++17 (no ImGui / SDL).
//
// The steps, as one button (LauncherController::request_add_dlc):
// - Ryujinx has this game's DLC: its packages, at once;
// - else the player picks the files;
// - no prod.keys found for them: the same button asks for that file next, for the same packages.
// The Games page's button (request_add_dlc_games) is for every game that is set up: what is picked is offered to each, which
// takes its own (Violet's DLC and Scarlet's are separate packages, sold separately).
#pragma once

#include "../domain/game_slot.h"
#include "../infra/job_runner.h"

#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace launcher {

struct DlcImportResult {
    bool ok = false;
    bool cancelled = false;
    bool needs_keys = false;  // not imported: the packages are encrypted and no prod.keys was found
    bool not_its_dlc = false; // not imported: nothing in the packages is this game's DLC
    std::string message;      // the reason when it failed
};

struct DlcBackendHooks {
    // The packages Ryujinx has for this game (UI thread; reads one small file).
    std::function<std::vector<std::string>(GameSlot)> find_ryujinx_packages;

    // Imports into <game_dir>/aoc, replacing nothing else of the game (worker thread; polls ctx for cancellation and
    // reports its progress there). `keys_file`: the prod.keys the player picked, "" to look for it.
    std::function<DlcImportResult(GameSlot slot, const std::string &game_dir, const std::vector<std::string> &packages,
                                  const std::string &keys_file, const JobContext &ctx)>
        import_packages;

    // File dialogs (UI thread); what is picked comes back through request_import_dlc() / request_import_dlc_keys().
    std::function<void(GameSlot)> open_package_picker;
    std::function<void(GameSlot)> open_keys_picker;

    // Worker thread, once per import, after the workflow is free again.
    std::function<void(GameSlot, const DlcImportResult &)> on_finished;
};

// How a game's last import went, until the next one.
struct DlcSlotState {
    bool failed = false;
    bool needs_keys = false;
    std::string message;                // (failed) the reason
    std::vector<std::string> packages;  // what it was given: imported again once the keys are picked
};

struct DlcSnapshot {
    bool busy = false;
    bool cancel_requested = false;
    GameSlot target_slot = GameSlot::Violet;  // (busy)
    float progress = -1.0f;                   // (busy) < 0: not known yet; 0..1
    DlcSlotState slots[kGameSlotCount];
};

struct DlcTarget {
    GameSlot slot = GameSlot::Violet;
    std::string game_dir;
    std::vector<std::string> packages;
};

class DlcWorkflow {
public:
    static constexpr const char *kJobKey = "dlc_import";

    DlcWorkflow(JobRunner &jobs, DlcBackendHooks hooks);

    bool start_import(GameSlot slot, const std::string &game_dir, const std::vector<std::string> &packages,
                      const std::string &keys_file);
    // One game after the other, as one job. A game that finds nothing of its own in the packages is no failure when
    // another one did.
    bool start_import(const std::vector<DlcTarget> &targets, const std::string &keys_file);
    void request_cancel();

    // How an import that ran elsewhere went (a setup reads the DLC it finds next to an extracted game).
    void record_result(GameSlot slot, const std::vector<std::string> &packages, const DlcImportResult &res);

    // The game is being deleted or set up again: how its last import went no longer says anything.
    void clear_result(GameSlot slot);

    bool is_busy() const;
    DlcSnapshot snapshot() const;

private:
    DlcImportResult import_one(const DlcTarget &target, const std::string &keys_file, const JobContext &ctx);

    JobRunner &jobs_;
    DlcBackendHooks hooks_;

    mutable std::mutex mu_;
    DlcSnapshot state_;
};

}  // namespace launcher
