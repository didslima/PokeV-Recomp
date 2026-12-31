// battle_poll.h. One short-lived thread per request (at most one at a time).
#include "battle_poll.h"
#include "online_presence.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kMinRefreshSec = 5;
using Clock = std::chrono::steady_clock;

struct Ctx {
    std::mutex mu;
    std::string root;
    char id[33] = {0};
    bool started = false;
    BattleSnapshot snap{};
    Clock::time_point asked{}, answered{};
};

Ctx &ctx() {
    static Ctx *c = new Ctx;  // (never freed: a request may still be under way when the process ends)
    return *c;
}

std::string vote_path(const std::string &root) {
    std::string p = root;
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
    return p + "battle-vote.txt";
}

// The file: <day> <choice> <when that day ends, unix time> (the server's clock decides the day; this only says whether
// there may be a vote of ours to ask about).
bool voted_today(const std::string &root) {
    int day = 0, choice = 0;
    long long until = 0;
    if (FILE *f = std::fopen(vote_path(root).c_str(), "rb")) {
        if (std::fscanf(f, "%d %d %lld", &day, &choice, &until) != 3) until = 0;
        std::fclose(f);
    }
    return static_cast<long long>(std::time(nullptr)) < until;
}

// with c.mu held
void request(Ctx &c, int choice) {
    if (!c.started || c.snap.busy || !online_presence_available()) return;
    c.snap.busy = true;
    c.asked = Clock::now();

    std::string path = "/battle/state", body = "{}";
    if (choice) {
        path = "/battle/vote";
        body = std::string("{\"id\":\"") + c.id + "\",\"day\":" + std::to_string(c.snap.today.day) +
               ",\"choice\":" + std::to_string(choice) + "}";
    } else if (voted_today(c.root)) {
        body = std::string("{\"id\":\"") + c.id + "\"}";
    }

    std::thread([path, body] {
        char resp[4096];
        BattleSnapshot got{};
        const bool ok = online_presence_post(path.c_str(), body.c_str(), resp, sizeof resp) && battle_poll_parse(resp, &got);
        Ctx &c = ctx();
        std::lock_guard<std::mutex> lk(c.mu);
        if (ok) {
            c.snap = got;
            c.answered = Clock::now();
            if (got.mine) {
                if (FILE *f = std::fopen(vote_path(c.root).c_str(), "wb")) {
                    std::fprintf(f, "%d %d %lld\n", got.today.day, got.mine,
                                 static_cast<long long>(std::time(nullptr)) + got.seconds_left);
                    std::fclose(f);
                }
            }
        }
        c.snap.busy = false;
        c.snap.failed = !ok;
    }).detach();
}

void copy_name(char (&dst)[BATTLE_NAME_SIZE], const std::string &src) {
    std::snprintf(dst, sizeof dst, "%s", src.c_str());
}

bool number(const std::string &s, int *out) {
    if (s.empty() || s.size() > 9 || s.find_first_not_of("0123456789") != std::string::npos) return false;
    *out = std::atoi(s.c_str());
    return true;
}

}  // namespace

extern "C" bool battle_poll_parse(const char *text, BattleSnapshot *out) {
    if (!text || !out) return false;
    BattleSnapshot s{};
    bool header = false, today = false;
    const std::string all = text;
    for (size_t at = 0; at < all.size();) {
        size_t end = all.find('\n', at);
        if (end == std::string::npos) end = all.size();
        std::vector<std::string> f;
        for (size_t i = at;;) {
            size_t tab = all.find('\t', i);
            if (tab == std::string::npos || tab > end) tab = end;
            f.push_back(all.substr(i, tab - i));
            if (tab == end) break;
            i = tab + 1;
        }
        at = end + 1;
        if (!header) {
            if (f.size() != 2 || f[0] != "pokev-battle" || f[1] != "1") return false;
            header = true;
        } else if (f[0] == "today" && f.size() == 5) {
            if (!number(f[1], &s.today.day) || !number(f[2], &s.seconds_left) || f[3].empty() || f[4].empty()) return false;
            copy_name(s.today.name_a, f[3]);
            copy_name(s.today.name_b, f[4]);
            today = true;
        } else if (f[0] == "mine" && f.size() == 4) {
            int mine = 0;
            if (!number(f[1], &mine) || (mine != 1 && mine != 2) || !number(f[2], &s.today.votes_a) ||
                !number(f[3], &s.today.votes_b))
                return false;
            s.mine = mine;
        } else if (f[0] == "past" && f.size() == 6 && s.n_past < BATTLE_PAST_MAX) {
            BattleDay d{};
            if (!number(f[1], &d.day) || !number(f[2], &d.votes_a) || !number(f[3], &d.votes_b)) return false;
            copy_name(d.name_a, f[4]);
            copy_name(d.name_b, f[5]);
            s.past[s.n_past++] = d;
        }
    }
    if (!today) return false;
    s.has_data = true;
    *out = s;
    return true;
}

extern "C" void battle_poll_init(const char *data_root) {
    Ctx &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    if (c.started) return;
    c.root = data_root ? data_root : "";
    online_presence_load_or_create_id(c.root.c_str(), c.id);
    c.started = true;
}

extern "C" void battle_poll_refresh(void) {
    Ctx &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    if (c.asked != Clock::time_point{} && Clock::now() - c.asked < std::chrono::seconds(kMinRefreshSec)) return;
    request(c, 0);
}

extern "C" void battle_poll_vote(int choice) {
    Ctx &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    if ((choice != 1 && choice != 2) || !c.snap.has_data || c.snap.mine) return;
    request(c, choice);
}

extern "C" void battle_poll_snapshot(BattleSnapshot *out) {
    if (!out) return;
    Ctx &c = ctx();
    std::lock_guard<std::mutex> lk(c.mu);
    *out = c.snap;
    out->asked = c.asked != Clock::time_point{};
    if (out->has_data) {
        const int gone = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - c.answered).count());
        out->seconds_left = out->seconds_left > gone ? out->seconds_left - gone : 0;
    }
}
