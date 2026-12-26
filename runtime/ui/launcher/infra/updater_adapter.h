// Thin mockable adapter over existing runtime/ui/updater.h.
// Preserves updater.cpp, win_zip.cpp, and tools/win_updater_helper.cpp completely untouched (PR #63).
#pragma once

#include "../../updater.h"

#include <string>
#include <vector>

namespace launcher {

class IUpdaterService {
public:
    virtual ~IUpdaterService() = default;

    virtual void configure(const char *current_version, const char *data_root,
                           bool launched_with_play, bool launched_with_prepare) = 0;
    virtual bool is_suppressed_by_launcher() const = 0;
    virtual void start_check(bool manual) = 0;
    virtual void start_install() = 0;
    virtual void cancel_install() = 0;
    virtual bool launch_external_apply_and_exit_ready() = 0;
    virtual bool is_recovery_blocked() const = 0;
    virtual bool launch_windows_recovery_and_exit_ready() = 0;
    virtual void shutdown() = 0;
    virtual UpdaterSnapshot snapshot() const = 0;
    virtual std::vector<UpdaterMdBlock> parse_markdown(const std::string &md) const = 0;
};

class DefaultUpdaterService final : public IUpdaterService {
public:
    void configure(const char *current_version, const char *data_root,
                   bool launched_with_play, bool launched_with_prepare) override;
    bool is_suppressed_by_launcher() const override;
    void start_check(bool manual) override;
    void start_install() override;
    void cancel_install() override;
    bool launch_external_apply_and_exit_ready() override;
    bool is_recovery_blocked() const override;
    bool launch_windows_recovery_and_exit_ready() override;
    void shutdown() override;
    UpdaterSnapshot snapshot() const override;
    std::vector<UpdaterMdBlock> parse_markdown(const std::string &md) const override;
};

}  // namespace launcher
