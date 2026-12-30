// A custom installation is never a deletion grant. Copy only game data into a new directory,
// publish it after verification, then let the UI thread change the setting. A crash leaves the
// original usable and an unmistakably unfinished sibling, never a selectable half-copy.
#pragma once
#include "utf8_path.h"
#include "job_runner.h"
#include <algorithm>
#include <vector>
#include <stdexcept>

namespace launcher::location {
namespace fs = std::filesystem;

inline bool contains(fs::path parent, fs::path child) {
    parent = fs::weakly_canonical(parent);
    child = fs::weakly_canonical(child);
    while (!child.empty()) {
        if (parent == child || (fs::exists(parent) && fs::exists(child) && fs::equivalent(parent, child))) return true;
        if (child == child.root_path()) break;
        child = child.parent_path();
    }
    return false;
}

inline bool overlap(const fs::path &a, const fs::path &b) {
    return contains(a, b) || contains(b, a);
}

inline bool valid_path(const std::string &path) {
    return path.size() < 512 && path.find_first_of("\r\n") == std::string::npos &&
           utf8_path(path).is_absolute();
}

inline bool empty_target(const fs::path &path) {
    return fs::is_directory(path) && !fs::is_symlink(path) && fs::is_empty(path);
}

inline bool can_import(const std::string &source, const std::string &target) {
    try {
        const auto dest = utf8_path(target);
        return empty_target(dest) && !overlap(utf8_path(source), dest);
    } catch (const fs::filesystem_error &) { return false; }
}

inline JobResult copy_install(const std::string &from, const std::string &to, const JobContext &ctx) {
    const auto source = fs::canonical(utf8_path(from)), target = utf8_path(to);
    if (!valid_path(to) || !fs::is_directory(target.parent_path()) || overlap(source, target) || fs::exists(target))
        return {false, false, "Choose another folder. The destination must be new and outside the installation."};
    auto stage = target;
    stage += ".partial";
    if (overlap(source, stage) || fs::exists(stage))
        return {false, false, "An unfinished copy already exists. Choose another folder."};

    std::vector<fs::path> files, dirs;
    uintmax_t total = 0;
    auto collect = [&](const fs::path &p) {
        const auto status = fs::symlink_status(p);
        if (fs::is_directory(status)) dirs.push_back(p.lexically_relative(source));
        else if (fs::is_regular_file(status)) {
            files.push_back(p.lexically_relative(source));
            total += fs::file_size(p);
        } else throw std::runtime_error("Cannot copy links or special files.");
    };
    for (auto name : {"exefs", "romfs", "romfs.bin", "aoc", ".gamebuild", "recomp_state.ini",
                      "lasgame.dll", "lasgame.dll.id", "lasgame.so", "lasgame.so.id", "lasgame.dylib", "lasgame.dylib.id"}) {
        auto p = source / name;
        if (!fs::exists(fs::symlink_status(p))) continue;
        collect(p);
        if (fs::is_directory(p)) for (const auto &e : fs::recursive_directory_iterator(p)) {
            if (ctx.is_cancelled()) return {false, true, {}};
            collect(e.path());
        }
    }
    if (!fs::is_regular_file(source / "exefs/main") || !total || fs::space(target.parent_path()).available < total)
        return {false, false, "Missing game files or insufficient free space."};
    if (!fs::create_directory(stage)) return {false, false, "Cannot create the destination."};
    for (const auto &dir : dirs)
        if (!fs::create_directory(stage / dir)) return {false, false, "Destination changed during copy."};

    std::vector<char> a(1024 * 1024), b(a.size());
    uintmax_t done = 0;
    for (const auto &file : files) {
        const auto src = source / file, dst = stage / file;
        if (ctx.is_cancelled()) return {false, true, {}};
        // A single RomFS image can be many GB. Keep cancellation and progress responsive during the write too.
        std::ifstream in(src, std::ios::binary);
        std::unique_ptr<FILE, decltype(&fclose)> writer(utf8_fopen(utf8_from_path(dst), "wbx"), fclose);
        if (!in || !writer) return {false, false, "Copy failed."};
        while (in) {
            if (ctx.is_cancelled()) return {false, true, {}};
            in.read(a.data(), a.size());
            const auto bytes = static_cast<size_t>(in.gcount());
            if (fwrite(a.data(), 1, bytes, writer.get()) != bytes) return {false, false, "Copy failed."};
            done += bytes;
            ctx.report_progress(float(done) / (2.0f * total), "Copying and verifying");
        }
        if (in.bad() || fclose(writer.release())) return {false, false, "Copy failed."};
        in.clear();
        in.seekg(0);
        std::ifstream out(dst, std::ios::binary);
        if (!in || !out) return {false, false, "Cannot open files for verification."};
        while (true) {
            if (ctx.is_cancelled()) return {false, true, {}};
            in.read(a.data(), a.size());
            out.read(b.data(), b.size());
            if (in.bad() || out.bad() || in.gcount() != out.gcount() ||
                !std::equal(a.begin(), a.begin() + in.gcount(), b.begin()))
                return {false, false, "Verification failed. The original is unchanged."};
            if (!in.gcount()) break;
            done += in.gcount();
            ctx.report_progress(float(done) / (2.0f * total), "Copying and verifying");
        }
        fs::last_write_time(dst, fs::last_write_time(src));
    }
    if (ctx.is_cancelled()) return {false, true, {}};
    if (done != 2 * total || fs::exists(target)) return {false, false, "Installation changed during copy."};
    fs::rename(stage, target);
    return {true, false, to};
}
}  // namespace launcher::location
