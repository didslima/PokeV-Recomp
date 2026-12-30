// The game's own "take a picture" (Scarlet/Violet's camera: nn::album::SaveCurrentScreenshot, ISelfController
// command 120, runtime/services/am.c). The Switch keeps those in its album; here each one is a PNG in photos/ under
// the data root, named by date and time, so they stay apart from F12's screenshots/.
#pragma once
#include <SDL3/SDL.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/stat.h>

#include "../platform.h"  // (mkdir on Windows)

extern volatile int g_photo_request;  // set by the game's thread, taken by the next present

static inline bool photo_take_request(void) { return __atomic_exchange_n(&g_photo_request, 0, __ATOMIC_ACQ_REL) != 0; }

// photos/photo_YYYY-MM-DD_HH-MM-SS.png (-2, -3... for more within one second: never over an earlier photo)
static inline void photo_next_path(char *path, size_t size) {
    SDL_Time now = 0;
    SDL_DateTime t = {0};
    SDL_GetCurrentTime(&now);
    SDL_TimeToDateTime(now, &t, true);
    mkdir("photos", 0755);
    for (int n = 1; n < 1000; n++) {
        char tail[8] = "";
        if (n > 1) snprintf(tail, sizeof tail, "-%d", n);
        snprintf(path, size, "photos/photo_%04d-%02d-%02d_%02d-%02d-%02d%s.png", t.year, t.month, t.day, t.hour,
                 t.minute, t.second, tail);
        if (!SDL_GetPathInfo(path, NULL)) return;
    }
}
