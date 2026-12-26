#include "diagnostics_model.h"
#include "../infra/utf8_path.h"
#include "log_private.h"

#include <algorithm>
#include <cstdio>
#include <sstream>

namespace launcher {

namespace {

std::string redact_line(const std::string &in) {
    if (in.empty()) return in;
    size_t need = log_private(in.c_str(), nullptr, 0);
    std::string out(need, '\0');
    log_private(in.c_str(), out.data(), need + 1);
    return out;
}

}  // namespace

std::string diagnostics_format_report(const DiagnosticsSummary &s, bool redact_paths) {
    std::ostringstream os;
    os << "PokeV-Recomp Diagnostics\n";
    os << "------------------------\n";
    os << "Version: " << (s.app_version.empty() ? "unknown" : s.app_version) << "\n";
    os << "OS: " << (s.os_name.empty() ? "unknown" : s.os_name) << "\n";
    os << "CPU: " << (s.cpu_info.empty() ? "unknown" : s.cpu_info) << "\n";
    os << "GPU: " << (s.gpu_name.empty() ? "unknown" : s.gpu_name)
       << " (" << (s.graphics_backend.empty() ? "unknown" : s.graphics_backend) << ")\n";
    os << "Game: " << (s.active_game.empty() ? "not installed" : s.active_game)
       << (s.has_dlc ? " + DLC" : "") << "\n";
    os << "GameLib ID: " << (s.gamelib_id.empty() ? "unknown" : s.gamelib_id) << "\n";
    os << "Active Mods: " << s.active_mods_count << "\n";
    if (s.recovery_blocked) os << "Update Recovery: REQUIRED (Play blocked)\n";
    if (!redact_paths && !s.data_root.empty()) {
        os << "Data Root: " << s.data_root << "\n";
    }
    return os.str();
}

std::vector<std::string> diagnostics_tail_lines(const std::string &log_text, size_t max_lines) {
    std::vector<std::string> lines;
    if (log_text.empty() || max_lines == 0) return lines;
    size_t pos = 0;
    while (pos < log_text.size()) {
        size_t nl = log_text.find('\n', pos);
        size_t end = (nl == std::string::npos) ? log_text.size() : nl;
        std::string line = log_text.substr(pos, end - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(redact_line(line));
        pos = (nl == std::string::npos) ? log_text.size() : nl + 1;
    }
    if (lines.size() > max_lines) {
        lines.erase(lines.begin(), lines.begin() + (std::ptrdiff_t)(lines.size() - max_lines));
    }
    return lines;
}

std::vector<std::string> diagnostics_read_log_tail(const std::string &log_path,
                                                   size_t max_lines, size_t max_bytes) {
    if (log_path.empty() || max_lines == 0 || max_bytes == 0) return {};
    FILE *f = utf8_fopen(log_path, "rb");
    if (!f) return {};
    std::string buf;
    if (std::fseek(f, 0, SEEK_END) == 0) {
        long sz = std::ftell(f);
        if (sz > 0) {
            size_t want = std::min((size_t)sz, max_bytes);
            long start = sz - (long)want;
            if (std::fseek(f, start, SEEK_SET) == 0) {
                buf.resize(want);
                size_t got = std::fread(buf.data(), 1, want, f);
                buf.resize(got);
                if (start > 0) {
                    // Drop partial leading line when seeking into the middle of a large log.
                    size_t nl = buf.find('\n');
                    if (nl != std::string::npos) buf.erase(0, nl + 1);
                }
            }
        }
    }
    std::fclose(f);
    return diagnostics_tail_lines(buf, max_lines);
}

}  // namespace launcher
