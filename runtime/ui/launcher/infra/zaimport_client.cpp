#include "zaimport_client.h"
#include "utf8_path.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

extern "C" {
#include "log_private.h"
#include "paths.h"
#include "platform.h"
}

namespace launcher {

namespace {

std::atomic<uint64_t> g_log_seq{1};

std::string extract_last_line(const std::string &text) {
    size_t end = text.size();
    while (end > 0 && (text[end - 1] == '\n' || text[end - 1] == '\r')) end--;
    if (end == 0) return {};
    size_t nl = text.rfind('\n', end - 1);
    return (nl == std::string::npos) ? text.substr(0, end) : text.substr(nl + 1, end - nl - 1);
}

}  // namespace

std::string sanitize_zaimport_error(const std::string &line) {
    if (line.rfind("error: ", 0) == 0) return line.substr(7);
    return line.empty() ? std::string("unknown error") : line;
}

bool ProcessZaImportClient::resolve_tool(std::string &out_path) const {
    char tool[1100];
    if (!rt_resource("zaimport/zaimport" PLAT_EXE_SUFFIX,
                     "build/zaimport/zaimport" PLAT_EXE_SUFFIX, tool, sizeof tool)) {
        return false;
    }
    out_path = tool;
    return true;
}

bool ProcessZaImportClient::available() const {
    std::string p;
    return resolve_tool(p);
}

ZaImportCallResult ProcessZaImportClient::exec_args(const std::vector<std::string> &args,
                                                    const std::string &log_path,
                                                    bool keep_full_output,
                                                    const std::function<bool()> &is_cancelled) {
    ZaImportCallResult res;
    if (is_cancelled && is_cancelled()) {
        res.exit_code = -2;
        res.last_line = "error: cancelled";
        return res;
    }
    std::string tool;
    if (!resolve_tool(tool)) {
        log_err("[launcher] zaimport: helper binary not found (expected zaimport/zaimport%s or build/zaimport/zaimport%s)\n",
                PLAT_EXE_SUFFIX, PLAT_EXE_SUFFIX);
        res.exit_code = -1;
        res.last_line = "error: save editor helper (zaimport) is missing";
        return res;
    }

    std::vector<const char *> argv;
    argv.reserve(args.size() + 2);
    argv.push_back(tool.c_str());
    for (const auto &a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);

    PlatProc p = plat_spawn(argv.data(), log_path.c_str(), false);
    if (!p) {
        log_err("[launcher] zaimport: failed to start '%s'\n", tool.c_str());
        utf8_remove_file(log_path);
        res.exit_code = -1;
        res.last_line = "error: failed to start the save editor helper";
        return res;
    }
    if (is_cancelled) {
        for (;;) {
            const int rc = plat_proc_wait(p, false);
            if (rc >= 0) {
                res.exit_code = rc;
                break;
            }
            if (is_cancelled()) {
                // plat_proc_kill terminates, waits, and frees the process handle on all platforms.
                plat_proc_kill(p);
                utf8_remove_file(log_path);
                res.exit_code = -2;
                res.last_line = "error: cancelled";
                return res;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(15));
        }
    } else {
        res.exit_code = plat_proc_wait(p, true);
    }

    {
        std::ifstream f(utf8_path(log_path), std::ios::binary);
        if (f) {
            std::ostringstream ss;
            ss << f.rdbuf();
            std::string body = ss.str();
            res.last_line = extract_last_line(body);
            if (keep_full_output) res.full_output = std::move(body);
        }
    }
    utf8_remove_file(log_path);
    return res;
}

ZaImportCallResult ProcessZaImportClient::query_cheat(const std::string &save_main_path,
                                                      const std::string &slot_name,
                                                      const std::string &cheat_id,
                                                      const std::string &log_dir) {
    return query_cheat_cancellable(save_main_path, slot_name, cheat_id, log_dir, nullptr);
}

ZaImportCallResult ProcessZaImportClient::query_cheat_cancellable(const std::string &save_main_path,
                                                                  const std::string &slot_name,
                                                                  const std::string &cheat_id,
                                                                  const std::string &log_dir,
                                                                  const std::function<bool()> &is_cancelled) {
    std::string log = log_dir + "/.cheat-query-" + std::to_string(g_log_seq.fetch_add(1)) + ".log";
    return exec_args({"--cheat", "--save", save_main_path, "--game", slot_name, "--query", cheat_id},
                     log, false, is_cancelled);
}

ZaImportCallResult ProcessZaImportClient::mutate_cheats(const std::string &save_main_path,
                                                        const std::string &slot_name,
                                                        const std::vector<std::pair<std::string, int>> &apply_items,
                                                        const std::string &remove_id,
                                                        const std::string &log_dir) {
    std::string log = log_dir + "/.cheat-apply-" + std::to_string(g_log_seq.fetch_add(1)) + ".log";
    std::vector<std::string> args = {"--cheat", "--save", save_main_path, "--game", slot_name};
    if (!remove_id.empty()) {
        args.push_back("--remove");
        args.push_back(remove_id);
    } else {
        for (const auto &item : apply_items) {
            args.push_back("--apply");
            args.push_back(item.first + ":" + std::to_string(item.second));
        }
    }
    return exec_args(args, log, false, nullptr);
}

ZaImportCallResult ProcessZaImportClient::run_pokemon(const std::vector<std::string> &args,
                                                      const std::string &log_dir) {
    return run_pokemon_cancellable(args, log_dir, nullptr);
}

ZaImportCallResult ProcessZaImportClient::run_gift(const std::vector<std::string> &args,
                                                   const std::string &log_dir) {
    std::string log = log_dir + "/.gift-" + std::to_string(g_log_seq.fetch_add(1)) + ".log";
    std::vector<std::string> full{"--gift"};
    full.insert(full.end(), args.begin(), args.end());
    return exec_args(full, log, true);
}

ZaImportCallResult ProcessZaImportClient::run_pokemon_cancellable(const std::vector<std::string> &args,
                                                                  const std::string &log_dir,
                                                                  const std::function<bool()> &is_cancelled) {
    std::string log = log_dir + "/.pokemon-" + std::to_string(g_log_seq.fetch_add(1)) + ".log";
    std::vector<std::string> full;
    full.reserve(args.size() + 1);
    full.push_back("--pokemon");
    full.insert(full.end(), args.begin(), args.end());
    return exec_args(full, log, true, is_cancelled);
}

}  // namespace launcher
