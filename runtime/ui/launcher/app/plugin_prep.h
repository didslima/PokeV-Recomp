// Race-free Pokémon Compass / mod plugin preparation state machine.
// Pure C++17 (no ImGui / SDL deps): owns a joinable worker thread (never detached),
// passes mod names by value, and returns an explicit single-lock PluginPrepStatus so
// callers never re-read atomic state after calling prepare() (eliminating TOCTOU races).
#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace launcher {

enum class PluginPrepStatus {
    Ready = 0,
    Preparing,
    Failed,
};

struct PluginPrepResult {
    PluginPrepStatus status = PluginPrepStatus::Ready;
    std::string mod_name;
    std::string error_detail;  // guaranteed non-empty when status == Failed
};

struct PluginPrepHooks {
    // Returns true if the slot's active plugin mod is already built (or none is enabled).
    std::function<bool(const std::string &slot)> is_ready;

    // Returns the mod name needing compilation for `slot`, or empty if none.
    std::function<std::string(const std::string &slot)> find_pending_mod;

    // Runs plugin compilation on the worker thread for `mod_name` (value-owned).
    // Returns true on success; on failure, writes a reason into `out_why`.
    std::function<bool(const std::string &mod_name, std::string &out_why)> build_plugin;

    // Optional: true asks a running build_plugin to give up soon (shutdown), false before one starts. A cancelled build
    // is not a failure: on_failed isn't called, so the mod stays on and is prepared at the next PLAY.
    std::function<void(bool)> set_cancel;

    // Called on the UI thread when preparation fails (both async and synchronous launch failures).
    // Responsible for disabling the mod, calling mods_store(), and logging via log_err().
    std::function<void(const std::string &mod_name, const std::string &why)> on_failed;

    // Optional test hook to inject synchronous thread-launch failure without exhausting OS threads.
    std::function<bool(std::thread &out_thread, std::function<void()> fn)> spawn_thread;
};

class PluginPrepCoordinator {
public:
    PluginPrepCoordinator() = default;
    explicit PluginPrepCoordinator(PluginPrepHooks hooks) : hooks_(std::move(hooks)) {}

    ~PluginPrepCoordinator() { shutdown(); }

    PluginPrepCoordinator(const PluginPrepCoordinator &) = delete;
    PluginPrepCoordinator &operator=(const PluginPrepCoordinator &) = delete;

    void set_hooks(PluginPrepHooks hooks) {
        shutdown();
        std::lock_guard<std::mutex> lk(mu_);
        hooks_ = std::move(hooks);
    }

    // Advances and queries Compass preparation for `slot` with a single consistent state snapshot.
    PluginPrepResult prepare(const std::string &slot) {
        std::string fail_mod, fail_why;
        std::function<void(const std::string &, const std::string &)> fail_cb;
        std::thread to_join;

        {
            std::lock_guard<std::mutex> lk(mu_);
            if (state_ == InternalState::Building) {
                return {PluginPrepStatus::Preparing, active_mod_, {}};
            }
            if (state_ == InternalState::Failed) {
                to_join = std::move(worker_);
                fail_mod = active_mod_;
                fail_why = active_why_.empty() ? "unknown build error" : active_why_;
                fail_cb = hooks_.on_failed;
                state_ = InternalState::Idle;
                active_mod_.clear();
                active_slot_.clear();
                active_why_.clear();
            } else if (state_ == InternalState::Built) {
                to_join = std::move(worker_);
                state_ = InternalState::Idle;
                active_mod_.clear();
                active_slot_.clear();
                active_why_.clear();
            }
        }

        if (to_join.joinable()) to_join.join();

        if (!fail_mod.empty()) {
            if (fail_cb) fail_cb(fail_mod, fail_why);
            return {PluginPrepStatus::Failed, fail_mod, fail_why};
        }

        // Now guaranteed Idle and no worker running.
        std::function<bool(const std::string &)> is_ready_cb;
        std::function<std::string(const std::string &)> find_mod_cb;
        std::function<bool(const std::string &, std::string &)> build_cb;
        std::function<bool(std::thread &, std::function<void()>)> spawn_cb;
        {
            std::lock_guard<std::mutex> lk(mu_);
            is_ready_cb = hooks_.is_ready;
            find_mod_cb = hooks_.find_pending_mod;
            build_cb = hooks_.build_plugin;
            fail_cb = hooks_.on_failed;
            spawn_cb = hooks_.spawn_thread;
        }

        if (is_ready_cb && is_ready_cb(slot)) {
            return {PluginPrepStatus::Ready, {}, {}};
        }
        const std::string mod = find_mod_cb ? find_mod_cb(slot) : std::string{};
        if (mod.empty()) {
            return {PluginPrepStatus::Ready, {}, {}};
        }

        auto worker_fn = [this, mod, build_cb]() {
            std::string why;
            bool ok = false;
            try {  // (an exception leaving a std::thread ends the whole program)
                ok = build_cb && build_cb(mod, why);
            } catch (const std::exception &e) {
                why = e.what();
            } catch (...) {
            }
            if (!ok && why.empty()) why = "plugin build failed";
            std::lock_guard<std::mutex> lk(mu_);
            active_why_ = ok ? std::string{} : std::move(why);
            state_ = ok ? InternalState::Built : InternalState::Failed;
        };

        std::thread th;
        bool spawned = false;
        std::string spawn_err = "could not start plugin build thread";
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (hooks_.set_cancel) hooks_.set_cancel(false);
            state_ = InternalState::Building;
            active_mod_ = mod;
            active_slot_ = slot;
            active_why_.clear();
        }

        if (spawn_cb) {
            spawned = spawn_cb(th, std::move(worker_fn));
        } else {
            try {
                th = std::thread(std::move(worker_fn));
                spawned = true;
            } catch (const std::system_error &e) {
                spawn_err = std::string("could not start plugin build thread: ") + e.what();
                spawned = false;
            } catch (...) {
                spawned = false;
            }
        }

        if (!spawned) {
            {
                std::lock_guard<std::mutex> lk(mu_);
                state_ = InternalState::Idle;
                active_mod_.clear();
                active_slot_.clear();
                active_why_.clear();
            }
            if (fail_cb) fail_cb(mod, spawn_err);
            return {PluginPrepStatus::Failed, mod, spawn_err};
        }

        {
            std::lock_guard<std::mutex> lk(mu_);
            worker_ = std::move(th);
        }
        return {PluginPrepStatus::Preparing, mod, {}};
    }

    bool is_preparing(std::string *out_mod = nullptr) const {
        std::lock_guard<std::mutex> lk(mu_);
        if (state_ == InternalState::Building) {
            if (out_mod) *out_mod = active_mod_;
            return true;
        }
        if (out_mod) out_mod->clear();
        return false;
    }

    // Joins any in-flight worker cleanly before shutdown / exit(0) so no worker ever accesses destroyed state. It is asked
    // to stop first (set_cancel): the wait is for the build to notice, not for the build.
    void shutdown() {
        std::thread to_join;
        {
            std::lock_guard<std::mutex> lk(mu_);
            if (state_ == InternalState::Building && hooks_.set_cancel) hooks_.set_cancel(true);
            to_join = std::move(worker_);
        }
        if (to_join.joinable()) to_join.join();
        {
            std::lock_guard<std::mutex> lk(mu_);
            state_ = InternalState::Idle;
            active_mod_.clear();
            active_slot_.clear();
            active_why_.clear();
        }
    }

private:
    enum class InternalState {
        Idle = 0,
        Building,
        Built,
        Failed,
    };

    mutable std::mutex mu_;
    PluginPrepHooks hooks_;
    InternalState state_ = InternalState::Idle;
    std::string active_mod_;
    std::string active_slot_;
    std::string active_why_;
    std::thread worker_;
};

}  // namespace launcher
