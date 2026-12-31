// Android storage/activity JNI bridge (implemented in runtime/platform/android.c).
// Adapted from peiikai/LASRecomp (MIT).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Calls a no-arg boolean/void method on PokeVActivity.
bool android_call(const char *method);
// Opens Android's Storage Access Framework folder picker; callback runs on UI thread.
bool android_pick_folder(void (*done)(const char *uri));
// Copies exefs/ and romfs(.bin) from a SAF tree URI into dst (blocking; call from worker thread).
// Returns: 0 ok, 1 not found, 2 unusable packages (.xci/.nsp), 3 copy failed, -1 cancelled.
int android_import_game(const char *uri, const char *dst,
                        void (*progress)(uint64_t done, uint64_t total),
                        bool (*cancelled)(void));
// Opens a URL in the system browser.
bool android_open_url(const char *url);
// Shows a driver-failure dialog letting the player switch back to the system Vulkan driver.
bool android_driver_error_dialog(const char *text);

// Runs the built-in Android guest-memory + Vulkan diagnostic summary to logcat/log file.
void android_run_diagnostics(bool guest_reserved);

#ifdef __cplusplus
}
#endif
