// Online player counter client (tools/presence-worker): sends a periodic anonymous heartbeat
// (1 per machine via a random 32-hex ID in <data root>/presence-id.txt) and displays the live
// Violet vs Scarlet split in the launcher. Enabled by default; users can toggle it by clicking
// the indicator (g_settings.online_presence in larecomp.ini).
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool enabled;       // g_settings.online_presence (user toggle)
    bool configured;    // true when a Worker URL is set (compiled default or LARECOMP_PRESENCE_URL)
    bool has_stats;     // true once a valid response was received and not disabled
    int total;
    int violet;
    int scarlet;
    int in_game;
    int in_launcher;
} OnlinePresenceSnapshot;

// Configure and start the background heartbeat thread (idempotent).
// data_root: path where presence-id.txt is stored (e.g., rt_data_root()).
// enabled: initial g_settings.online_presence value.
void online_presence_start(const char *data_root, bool enabled);

// Update whether this client is currently in "launcher" or "game" and which slot ("violet" / "scarlet").
// Safe to call from any thread; triggers an immediate refresh if state/slot changed.
void online_presence_set_state(const char *state, const char *game_slot);

// Turn presence on or off immediately. When turned off, sends a best-effort POST /leave and clears stats.
void online_presence_set_enabled(bool enabled);

// Stop the background thread (best-effort POST /leave on clean exit).
void online_presence_stop(void);

// Copy the latest snapshot for UI rendering (lock-protected, never blocks on network).
void online_presence_snapshot(OnlinePresenceSnapshot *out);

// The same Worker for the other things that talk to it (battle_poll.cpp): POST a JSON body to `path`, blocking; false
// with no Worker URL, no curl, no answer or an HTTP error. Never on the UI thread.
bool online_presence_post(const char *path, const char *body, char *resp, size_t resp_size);
bool online_presence_available(void);

// Pure helpers (also used by unit tests).
bool online_presence_parse_stats(const char *json, OnlinePresenceSnapshot *out);
bool online_presence_load_or_create_id(const char *data_root, char out[33]);

#ifdef __cplusplus
}
#endif
