#include "updater_adapter.h"

namespace launcher {

void DefaultUpdaterService::configure(const char *current_version, const char *data_root,
                                      bool launched_with_play, bool launched_with_prepare) {
    updater_configure(current_version, data_root, launched_with_play, launched_with_prepare);
}

bool DefaultUpdaterService::is_suppressed_by_launcher() const {
    return updater_is_suppressed_by_launcher();
}

void DefaultUpdaterService::start_check(bool manual) {
    updater_start_check(manual);
}

void DefaultUpdaterService::start_install() {
    updater_start_install();
}

void DefaultUpdaterService::cancel_install() {
    updater_cancel_install();
}

bool DefaultUpdaterService::launch_external_apply_and_exit_ready() {
    return updater_launch_external_apply_and_exit_ready();
}

bool DefaultUpdaterService::is_recovery_blocked() const {
    return updater_is_recovery_blocked();
}

bool DefaultUpdaterService::launch_windows_recovery_and_exit_ready() {
    return updater_launch_windows_recovery_and_exit_ready();
}

void DefaultUpdaterService::shutdown() {
    updater_shutdown();
}

UpdaterSnapshot DefaultUpdaterService::snapshot() const {
    return updater_get_snapshot();
}

std::vector<UpdaterMdBlock> DefaultUpdaterService::parse_markdown(const std::string &md) const {
    return updater_parse_markdown(md);
}

}  // namespace launcher
