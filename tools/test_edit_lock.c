// runtime/save_lock.c between processes: this program is each of them (tools/test_edit_lock.py).
#include "save_lock.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static const char *name(SaveLockResult r) { return r == SAVE_LOCK_OK ? "ok" : r == SAVE_LOCK_BUSY ? "busy" : "none"; }
int main(int argc, char **argv) {  // <game|edit|move> <root> [wait ms | second root]: takes it, says how it went, holds until stdin ends
    if (argc < 3) return 2;
    SaveLock l;
    if (!strcmp(argv[1], "edit")) puts(name(save_lock_edit(argv[2], &l)));
    else if (!strcmp(argv[1], "move")) {
        SaveLockResult a = save_lock_game(argv[2], 0), again = save_lock_game(argv[2], 0), b = save_lock_game(argv[3], 0);
        puts(a == SAVE_LOCK_OK && again == SAVE_LOCK_OK ? name(b) : "failed");
    } else puts(name(save_lock_game(argv[2], argc > 3 ? atoi(argv[3]) : 0)));
    fflush(stdout);
    while (getchar() != EOF) {}
    return 0;
}
