#ifdef _WIN32
#define _CRT_RAND_S
#endif
#include "online_presence.h"
#include "updater.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

// Deployed Cloudflare Worker URL (tools/presence-worker). Leave empty until deployed, or
// override at runtime with LARECOMP_PRESENCE_URL=https://pokev-presence.<subdomain>.workers.dev.
#ifndef ONLINE_PRESENCE_DEFAULT_URL
#define ONLINE_PRESENCE_DEFAULT_URL "https://pokev-presence.diegowlp.workers.dev"
#endif

static constexpr int kHeartbeatIntervalSec = 50;
static constexpr int kCurlTimeoutSec = 8;

static bool is_hex32(const char *s) {
    if (!s || std::strlen(s) != 32) return false;
    for (int i = 0; i < 32; i++) {
        char c = s[i];
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

static bool fill_random_bytes(unsigned char *buf, size_t len) {
#ifdef _WIN32
    size_t i = 0;
    while (i < len) {
        unsigned int v = 0;
        if (rand_s(&v) != 0) break;
        size_t take = std::min<size_t>(sizeof(v), len - i);
        std::memcpy(buf + i, &v, take);
        i += take;
    }
    if (i == len) return true;
#else
    int fd = open("/dev/urandom", O_RDONLY);
    if (fd >= 0) {
        size_t got = 0;
        while (got < len) {
            ssize_t r = read(fd, buf + got, len - got);
            if (r <= 0) break;
            got += static_cast<size_t>(r);
        }
        close(fd);
        if (got == len) return true;
    }
#endif
    std::random_device rd;
    for (size_t i = 0; i < len; i++) buf[i] = static_cast<unsigned char>(rd() & 0xffu);
    return true;
}

extern "C" bool online_presence_load_or_create_id(const char *data_root, char out[33]) {
    if (!out) return false;
    out[0] = '\0';

    std::string path;
    if (data_root && *data_root) {
        path = data_root;
        char last = path.back();
        if (last != '/' && last != '\\') path += '/';
    }
    path += "presence-id.txt";

    {
        std::ifstream f(path);
        if (f) {
            std::string line;
            if (std::getline(f, line)) {
                while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ' || line.back() == '\t'))
                    line.pop_back();
                if (is_hex32(line.c_str())) {
                    for (int i = 0; i < 32; i++) {
                        char c = line[i];
                        if (c >= 'A' && c <= 'F') c = static_cast<char>(c - 'A' + 'a');
                        out[i] = c;
                    }
                    out[32] = '\0';
                    return true;
                }
            }
        }
    }

    unsigned char raw[16];
    fill_random_bytes(raw, sizeof(raw));
    static const char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < 16; i++) {
        out[i * 2] = kHex[(raw[i] >> 4) & 0xf];
        out[i * 2 + 1] = kHex[raw[i] & 0xf];
    }
    out[32] = '\0';

    std::ofstream wf(path, std::ios::trunc);
    if (wf) {
        wf << out << '\n';
    }
    return true;
}

static bool extract_json_int(const char *json, const char *key, int *out_val) {
    if (!json || !key || !out_val) return false;
    std::string needle = std::string("\"") + key + "\"";
    const char *p = std::strstr(json, needle.c_str());
    if (!p) return false;
    p += needle.size();
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    if (*p < '0' || *p > '9') return false;
    long val = 0;
    while (*p >= '0' && *p <= '9') {
        val = val * 10 + (*p - '0');
        if (val > 100000000) return false;
        p++;
    }
    *out_val = static_cast<int>(val);
    return true;
}

extern "C" bool online_presence_parse_stats(const char *json, OnlinePresenceSnapshot *out) {
    if (!json || !out) return false;
    int total = 0, violet = 0, scarlet = 0, in_game = 0, in_launcher = 0;
    if (!extract_json_int(json, "total", &total)) return false;
    if (!extract_json_int(json, "violet", &violet)) return false;
    if (!extract_json_int(json, "scarlet", &scarlet)) return false;
    extract_json_int(json, "in_game", &in_game);
    extract_json_int(json, "in_launcher", &in_launcher);
    out->total = total;
    out->violet = violet;
    out->scarlet = scarlet;
    out->in_game = in_game;
    out->in_launcher = in_launcher;
    out->has_stats = true;
    return true;
}

namespace {

std::string resolve_base_url() {
    std::string u;
    if (const char *env = std::getenv("LARECOMP_PRESENCE_URL")) {
        u = env;
    } else {
        u = ONLINE_PRESENCE_DEFAULT_URL;
    }
    while (!u.empty() && (u.back() == '/' || u.back() == ' ' || u.back() == '\t')) u.pop_back();
    if (u.empty()) return {};
    // Allow https:// everywhere; allow http:// only for local loopback testing.
    if (u.rfind("https://", 0) == 0) return u;
    if (u.rfind("http://127.0.0.1", 0) == 0 || u.rfind("http://localhost", 0) == 0) return u;
    return {};
}

static bool curl_post_json(const std::string &curl, const std::string &url,
                           const std::string &body, std::string &out_resp) {
    out_resp.clear();
    if (curl.empty() || url.empty()) return false;

    std::string timeout_str = std::to_string(kCurlTimeoutSec);
#ifdef _WIN32
    auto quote_win = [](const std::string &s) -> std::string {
        std::string r = "\"";
        for (char c : s) {
            if (c == '"') r += "\\\"";
            else r += c;
        }
        r += "\"";
        return r;
    };
    std::string cmd = quote_win(curl) +
                      " -sS -f --max-time " + timeout_str +
                      " --connect-timeout " + timeout_str +
                      " -H \"Content-Type: application/json\"" +
                      " -A \"PokeV-Recomp-Presence/1\"" +
                      " -X POST -d " + quote_win(body) +
                      " " + quote_win(url);

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    si.hStdInput = nullptr;

    PROCESS_INFORMATION pi{};
    std::vector<char> cmd_mut(cmd.begin(), cmd.end());
    cmd_mut.push_back('\0');
    BOOL ok = CreateProcessA(nullptr, cmd_mut.data(), nullptr, nullptr, TRUE,
                             CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (!ok) {
        CloseHandle(rd);
        return false;
    }

    char buf[1024];
    DWORD n = 0;
    while (ReadFile(rd, buf, sizeof(buf), &n, nullptr) && n > 0) {
        if (out_resp.size() < 4096) out_resp.append(buf, n);
    }
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, (kCurlTimeoutSec + 3) * 1000);
    DWORD exit_code = 1;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return exit_code == 0;
#else
    int pfd[2];
    if (pipe(pfd) != 0) return false;
    // posix_spawn, never fork: this runs every 50 s while the game plays, and fork() copies the page tables of the
    // whole process (~9 GB resident), freezing the game for ~1 s each time. (glibc spawns with CLONE_VFORK.)
    const char *argv[] = {
        curl.c_str(),
        "-s", "-f",
        "--max-time", timeout_str.c_str(),
        "--connect-timeout", timeout_str.c_str(),
        "-H", "Content-Type: application/json",
        "-A", "PokeV-Recomp-Presence/1",
        "-X", "POST",
        "-d", body.c_str(),
        url.c_str(),
        nullptr
    };
    posix_spawn_file_actions_t fa;
    if (posix_spawn_file_actions_init(&fa) != 0) {
        close(pfd[0]);
        close(pfd[1]);
        return false;
    }
    posix_spawn_file_actions_addclose(&fa, pfd[0]);
    posix_spawn_file_actions_adddup2(&fa, pfd[1], STDOUT_FILENO);
    posix_spawn_file_actions_addclose(&fa, pfd[1]);
    posix_spawn_file_actions_addopen(&fa, STDERR_FILENO, "/dev/null", O_WRONLY, 0);
    pid_t pid = -1;
    const int err = posix_spawn(&pid, curl.c_str(), &fa, nullptr, const_cast<char *const *>(argv), environ);
    posix_spawn_file_actions_destroy(&fa);
    if (err != 0) {
        close(pfd[0]);
        close(pfd[1]);
        return false;
    }
    close(pfd[1]);
    char buf[1024];
    ssize_t n;
    while ((n = read(pfd[0], buf, sizeof(buf))) > 0) {
        if (out_resp.size() < 4096) out_resp.append(buf, static_cast<size_t>(n));
    }
    close(pfd[0]);
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
}

struct PresenceCtx {
    std::mutex mu;
    std::condition_variable cv;
    std::thread worker;
    bool running = false;
    bool stop_req = false;
    bool wake_now = false;
    bool send_leave = false;

    std::string base_url;
    std::string curl_bin;
    char machine_id[33] = {0};

    std::string state = "launcher";
    std::string game = "violet";
    OnlinePresenceSnapshot snap{};

    ~PresenceCtx() {
        std::thread to_join;
        {
            std::lock_guard<std::mutex> lk(mu);
            stop_req = true;
            wake_now = true;
            running = false;
            cv.notify_all();
            to_join = std::move(worker);
        }
        if (to_join.joinable()) to_join.join();
    }
};

PresenceCtx &ctx() {
    static PresenceCtx c;
    return c;
}

void worker_loop() {
    auto &c = ctx();
    while (true) {
        bool do_leave = false;
        bool do_ping = false;
        std::string url, curl, id, st, game;

        {
            std::unique_lock<std::mutex> lk(c.mu);
            if (c.send_leave) {
                do_leave = true;
                c.send_leave = false;
                url = c.base_url;
                curl = c.curl_bin;
                id = c.machine_id;
            } else if (c.stop_req) {
                break;
            } else if (c.snap.enabled && c.snap.configured && !c.curl_bin.empty()) {
                do_ping = true;
                url = c.base_url;
                curl = c.curl_bin;
                id = c.machine_id;
                st = c.state;
                game = c.game;
                c.wake_now = false;
            } else {
                c.wake_now = false;
                c.cv.wait(lk, [&] { return c.stop_req || c.wake_now || c.send_leave; });
                continue;
            }
        }

        if (do_leave) {
            if (!url.empty() && !curl.empty() && !id.empty()) {
                std::string body = std::string("{\"id\":\"") + id + "\"}";
                std::string resp;
                curl_post_json(curl, url + "/leave", body, resp);
            }
            continue;
        }

        if (do_ping) {
            std::string body = std::string("{\"id\":\"") + id +
                               "\",\"game\":\"" + game +
                               "\",\"state\":\"" + st + "\"}";
            std::string resp;
            bool ok = curl_post_json(curl, url + "/heartbeat", body, resp);
            OnlinePresenceSnapshot parsed{};
            bool valid = ok && online_presence_parse_stats(resp.c_str(), &parsed);

            std::unique_lock<std::mutex> lk(c.mu);
            if (c.snap.enabled && !c.stop_req) {
                if (valid) {
                    c.snap.total = parsed.total;
                    c.snap.violet = parsed.violet;
                    c.snap.scarlet = parsed.scarlet;
                    c.snap.in_game = parsed.in_game;
                    c.snap.in_launcher = parsed.in_launcher;
                    c.snap.has_stats = true;
                } else {
                    c.snap.has_stats = false;
                }
            }
            if (!c.stop_req && !c.wake_now && !c.send_leave) {
                c.cv.wait_for(lk, std::chrono::seconds(kHeartbeatIntervalSec),
                              [&] { return c.stop_req || c.wake_now || c.send_leave; });
            }
        }
    }
}

}  // namespace

extern "C" bool online_presence_available(void) {
    static const bool ok = !resolve_base_url().empty() && !updater_find_curl().empty();
    return ok;
}

extern "C" bool online_presence_post(const char *path, const char *body, char *resp, size_t resp_size) {
    if (!path || !body || !resp || !resp_size || !online_presence_available()) return false;
    std::string out;
    if (!curl_post_json(updater_find_curl(), resolve_base_url() + path, body, out) || out.size() >= resp_size) return false;
    std::memcpy(resp, out.c_str(), out.size() + 1);
    return true;
}

extern "C" void online_presence_start(const char *data_root, bool enabled) {
    auto &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    if (c.running) {
        if (c.snap.enabled != enabled) {
            c.snap.enabled = enabled;
            if (!enabled) {
                c.snap.has_stats = false;
                c.send_leave = true;
            }
            c.wake_now = true;
            c.cv.notify_all();
        }
        return;
    }

    c.base_url = resolve_base_url();
    c.curl_bin = c.base_url.empty() ? std::string() : updater_find_curl();
    online_presence_load_or_create_id(data_root, c.machine_id);

    c.snap = OnlinePresenceSnapshot{};
    c.snap.enabled = enabled;
    c.snap.configured = !c.base_url.empty();
    c.stop_req = false;
    c.wake_now = enabled && c.snap.configured;
    c.send_leave = false;
    c.running = true;
    c.worker = std::thread(worker_loop);
    static bool atexit_reg = false;
    if (!atexit_reg) {
        atexit_reg = true;
        std::atexit(online_presence_stop);  // (ui_run may call exit(0) without returning to main.c)
    }
}

extern "C" void online_presence_set_state(const char *state, const char *game_slot) {
    auto &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    std::string st = (state && std::strcmp(state, "game") == 0) ? "game" : "launcher";
    std::string gm = (game_slot && std::strcmp(game_slot, "scarlet") == 0) ? "scarlet" : "violet";
    if (c.state != st || c.game != gm) {
        c.state = st;
        c.game = gm;
        c.wake_now = true;
        c.cv.notify_all();
    }
}

extern "C" void online_presence_set_enabled(bool enabled) {
    auto &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    if (c.snap.enabled == enabled) return;
    c.snap.enabled = enabled;
    if (!enabled) {
        c.snap.has_stats = false;
        if (c.running && c.snap.configured) c.send_leave = true;
    }
    c.wake_now = true;
    c.cv.notify_all();
}

extern "C" void online_presence_stop(void) {
    std::thread to_join;
    {
        auto &c = ctx();
        std::lock_guard<std::mutex> lk(c.mu);
        if (!c.running) return;
        c.stop_req = true;
        if (c.snap.enabled && c.snap.configured) c.send_leave = true;
        c.wake_now = true;
        c.cv.notify_all();
        to_join = std::move(c.worker);
        c.running = false;
    }
    if (to_join.joinable()) to_join.join();
}

extern "C" void online_presence_snapshot(OnlinePresenceSnapshot *out) {
    if (!out) return;
    auto &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    *out = c.snap;
}
