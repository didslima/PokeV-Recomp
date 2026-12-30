// Which gameplay enhancements this game runs with (enhancements.h)
#include "enhancements.h"
#include <stdlib.h>
#include <string.h>

static const char *chosen[16];  // (written before the game's threads start, only read after)
static int nchosen;

void rt_enhancements_clear(void) { nchosen = 0; }
void rt_enhancement_choose(const char *env) {
    if (nchosen < (int)(sizeof chosen / sizeof *chosen)) chosen[nchosen++] = env;
}
bool rt_enhancement_on(const char *env) {
    const char *e = getenv(env);  // (not ENV(): that keeps the first answer, and a debugger may switch it in a running game)
    if (e) return !strcmp(e, "1");
    for (int i = 0; i < nchosen; i++)
        if (!strcmp(chosen[i], env)) return true;
    return false;
}
