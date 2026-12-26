// tools/test_sv_save_edit.py: the saves and the "game" of test_sv_save_edit.cpp (C: sv_save_format.h isn't C++)
#include "test_sv_saves.h"
#include "save_lock.h"
#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>

void sv_opposite_save_reset(void);
void sv_opposite_save_read(const char *path, uint64_t addr, uint64_t size);
void sv_opposite_save_written(const char *dir);
void sv_opposite_save_caught(void);
bool sv_opposite_save_has(void);

static const char *slot = "scarlet";
const char *fs_game_slot(void) { return slot; }
bool sv_opposite_on(void) { return true; }
static const char *locked;  // the save folder that is being edited: nobody else gets its lock while the list is written
void t_edited(const char *root) { locked = root; }
int fs_replace_file(const char *from, const char *to) {
    SaveLock l;
    if (locked) assert(save_lock_edit(locked, &l) == SAVE_LOCK_BUSY);
    return rename(from, to);
}
void fs_sync_dir_of(const char *path) { (void)path; }
void rt_log(const char *fmt, ...) { (void)fmt; }

void t_slot(const char *s) { slot = s; }
void t_trainer(uint32_t id) { trainer = id; }
// A save of play time `number`, with this game's event's Pokémon or without
void t_write(const char *path, int number, bool caught) {
    make(number, caught ? slot[0] == 's' ? MIRAIDON : KORAIDON : NOBODY);
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(file, 1, len + 32, f) == len + 32 && !fclose(f));
}
static void load(const char *dir) {
    static uint8_t d[sizeof file];
    char path[600];
    snprintf(path, sizeof path, "%s/main", dir);
    FILE *f = fopen(path, "rb");
    assert(f);
    size_t n = fread(d, 1, sizeof d, f);
    fclose(f), sv_opposite_save_read(path, (uint64_t)(uintptr_t)d, n);
}
// The game is started, the legendary caught and the game saved
void t_capture(const char *dir, int number) {
    char path[600];
    snprintf(path, sizeof path, "%s/main", dir);
    t_write(path, number, false), sv_opposite_save_reset(), load(dir), sv_opposite_save_caught();
    t_write(path, number + 1, true), sv_opposite_save_written(dir), assert(sv_opposite_save_has());
}
bool t_caught_after_start(const char *dir) { sv_opposite_save_reset(), load(dir); return sv_opposite_save_has(); }
