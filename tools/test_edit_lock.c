// runtime/save_lock.c between processes: this program is each of them (tools/test_edit_lock.py).
#include "save_lock.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static const char *name(SaveLockResult r) { return r == SAVE_LOCK_OK ? "ok" : r == SAVE_LOCK_BUSY ? "busy" : "none"; }
int main(int argc, char **argv) {  // <game|edit|move|release> <root> [wait ms | second root]: takes it, says how it went, holds until stdin ends
    if (argc < 3) return 2;
    SaveLock l;
    if (!strcmp(argv[1], "edit")) puts(name(save_lock_edit(argv[2], &l)));
    else if (!strcmp(argv[1], "move")) {
        SaveLockResult a = save_lock_game(argv[2], 0), again = save_lock_game(argv[2], 0), b = save_lock_game(argv[3], 0);
        puts(a == SAVE_LOCK_OK && again == SAVE_LOCK_OK ? name(b) : "failed");
    } else if (!strcmp(argv[1], "release")) {
        // Models F1 -> Quit to Start Screen -> Play again inside the same process:
        // 1) Release before acquire and release on zero-initialized SaveLock{0} must be safe no-ops (never close stdin).
        // 2) Acquire game lock -> edit is busy.
        // 3) Wait for newline -> save_lock_game_release() (idempotent) -> edit succeeds.
        // 4) Wait for second newline -> re-acquire save_lock_game() on same root -> edit is busy again.
        // 5) Wait for third newline -> release + acquire second root (if given) -> hold until EOF.
        save_lock_game_release();
        SaveLock zero_l = {0};
        save_lock_release(&zero_l);
        SaveLockResult g = save_lock_game(argv[2], 0);
        SaveLockResult e_before = save_lock_edit(argv[2], &l);
        if (e_before == SAVE_LOCK_OK) save_lock_release(&l);
        printf("%s %s\n", name(g), name(e_before));
        fflush(stdout);
        int ch;
        while ((ch = getchar()) != EOF && ch != '\n') {}
        save_lock_game_release();
        save_lock_game_release();  // idempotent
        SaveLockResult e_after = save_lock_edit(argv[2], &l);
        if (e_after == SAVE_LOCK_OK) save_lock_release(&l);
        puts(name(e_after));
        fflush(stdout);
        while ((ch = getchar()) != EOF && ch != '\n') {}
        SaveLockResult g2 = save_lock_game(argv[2], 0);
        SaveLockResult e_reacq = save_lock_edit(argv[2], &l);
        if (e_reacq == SAVE_LOCK_OK) save_lock_release(&l);
        printf("%s %s\n", name(g2), name(e_reacq));
        fflush(stdout);
        if (argc > 3) {
            while ((ch = getchar()) != EOF && ch != '\n') {}
            save_lock_game_release();
            SaveLockResult g3 = save_lock_game(argv[3], 0);
            puts(name(g3));
            fflush(stdout);
        }
        while (getchar() != EOF) {}
        return 0;
    } else puts(name(save_lock_game(argv[2], argc > 3 ? atoi(argv[3]) : 0)));
    fflush(stdout);
    while (getchar() != EOF) {}
    return 0;
}
