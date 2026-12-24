// Explicit, mockable interface for invoking the `zaimport` CLI tool (--cheat, --pokemon).
// Keeps subprocess execution, log tailing, and error sanitization cleanly inside Infrastructure.
#pragma once

#include <string>
#include <utility>
#include <vector>

namespace launcher {

struct ZaImportCallResult {
    int exit_code = -1;     // 0 = success, -1 = helper missing or failed to spawn
    std::string last_line;  // Last non-empty stdout/stderr line (for --cheat)
    std::string full_output; // Full stdout/stderr payload (for --pokemon JSON)
};

class IZaImportClient {
public:
    virtual ~IZaImportClient() = default;

    // True if the zaimport executable is present on disk.
    virtual bool available() const = 0;

    // Runs `zaimport --cheat --save <main_path> --game <slot> --query <cheat_id>`.
    virtual ZaImportCallResult query_cheat(const std::string &save_main_path,
                                           const std::string &slot_name,
                                           const std::string &cheat_id,
                                           const std::string &log_dir) = 0;

    // Runs `zaimport --cheat --save <main_path> --game <slot> --apply <id:qty>...` (or `--remove <id>`).
    virtual ZaImportCallResult mutate_cheats(const std::string &save_main_path,
                                             const std::string &slot_name,
                                             const std::vector<std::pair<std::string, int>> &apply_items,
                                             const std::string &remove_id,
                                             const std::string &log_dir) = 0;

    // Runs `zaimport --pokemon ...` with arbitrary subcommand args (`--catalog`, `--list`, `--check`, `--apply`).
    virtual ZaImportCallResult run_pokemon(const std::vector<std::string> &args,
                                           const std::string &log_dir) = 0;
};

// Production implementation backed by `rt_resource("zaimport/zaimport" PLAT_EXE_SUFFIX, ...)` and `plat_spawn`.
class ProcessZaImportClient final : public IZaImportClient {
public:
    bool available() const override;
    ZaImportCallResult query_cheat(const std::string &save_main_path,
                                   const std::string &slot_name,
                                   const std::string &cheat_id,
                                   const std::string &log_dir) override;
    ZaImportCallResult mutate_cheats(const std::string &save_main_path,
                                     const std::string &slot_name,
                                     const std::vector<std::pair<std::string, int>> &apply_items,
                                     const std::string &remove_id,
                                     const std::string &log_dir) override;
    ZaImportCallResult run_pokemon(const std::vector<std::string> &args,
                                   const std::string &log_dir) override;

private:
    bool resolve_tool(std::string &out_path) const;
    ZaImportCallResult exec_args(const std::vector<std::string> &args,
                                 const std::string &log_path,
                                 bool keep_full_output);
};

// Strips leading "error: " prefix when displaying sanitized helper error lines.
std::string sanitize_zaimport_error(const std::string &line);

}  // namespace launcher
