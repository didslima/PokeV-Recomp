// The game's log files, one rule for every system. The running session's log is logs/play.log (on macOS / Linux the
// same file as lasrecomp.log). When the next session starts it is moved, never overwritten, to logs/sessions/:
//   play-<date>_<time>.log   a session that started the game: the last 15 (LARECOMP_LOG_SESSIONS=<n>)
//   start-<date>_<time>.log  only the start screen was opened: the last 5, apart, so they can't push games out
// and the folder stays under 100 MB (the oldest go first; the newest always stays). A session's own log stays under
// 16 MB (LARECOMP_LOG_MAX_MB=<n>, 0: no limit): past that its start and its latest part are kept, not the middle.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SLOG_GAMES 15
#define SLOG_STARTS 5
#define SLOG_TOTAL (100ll << 20)
#define SLOG_MAX (16ll << 20)
#define SLOG_HEAD (1ll << 20)
#define SLOG_TAIL (4ll << 20)

// Moves the log `live` into `dir`/sessions (dir: the logs folder; both made if missing) and drops the oldest ones.
// Returns false when there was nothing to move, or it could not be moved (it then stays where it is)
bool slog_keep(const char *live, const char *dir);
void slog_prune(const char *dir, int games, int starts, int64_t total);
void slog_watch(void);        // this process's stderr is a session log (opened for reading and appending)
void slog_begin(void);        // main: the first lines (when, how the last session ended), then the watch thread
void slog_game(void);         // the game starts: this is a game session
void slog_end(const char *why);  // a normal end (once)
// the file at fd down to its first `head` and last `tail` bytes, whole lines; false: left as it was
bool slog_trim(int fd, int64_t head, int64_t tail);
