// Who is using a save folder (save/, save/scarlet/): a running game or an editor. An operating-system lock on
// <save root>/.lock, so it goes away with its process, whatever way that ends (a leftover .lock file means nothing).
// A game holds it shared for as long as it runs (two copies of the game may share a save folder, as before); whatever
// rewrites the save from outside the game (cheats, Pokémon editor, import, restore) needs it exclusively meanwhile.
#pragma once
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SAVE_LOCK_OK,    // held: save_lock_release it
    SAVE_LOCK_BUSY,  // a game is running on this save (or another editor is writing it)
    SAVE_LOCK_NONE,  // the file system has no locks, or the folder can't be written: nothing is known
} SaveLockResult;

typedef struct { long long h; } SaveLock;  // (a file descriptor / HANDLE)

SaveLockResult save_lock_edit(const char *save_root, SaveLock *out);  // exclusive; never waits
void save_lock_release(SaveLock *l);
// The game's own, from boot until teardown (in-place return to the start screen) or process exit. Waits up to wait_ms
// for an edit in progress to finish. Called again (another save root, an in-place restart), it moves to that root.
SaveLockResult save_lock_game(const char *save_root, int wait_ms);
void save_lock_game_release(void);

#ifdef __cplusplus
}
#endif
