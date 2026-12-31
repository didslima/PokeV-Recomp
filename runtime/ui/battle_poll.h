// The start screen's "battle of the day" (tools/presence-worker/battle.js): two Pokémon, one vote a day, the result shown
// to who has voted. Nothing is asked while g_settings.battle_poll is off. The vote made is kept in
// <data root>/battle-vote.txt, so the anonymous ID (presence-id.txt) is only sent to vote and to read a voted day.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { BATTLE_PAST_MAX = 3, BATTLE_NAME_SIZE = 48 };

typedef struct {
    int day;  // days since 1970, a day starting at 00:00 Mountain Time
    char name_a[BATTLE_NAME_SIZE], name_b[BATTLE_NAME_SIZE];
    int votes_a, votes_b;  // (today's: only once `mine` is set)
} BattleDay;

typedef struct {
    bool has_data;  // false: the card isn't shown (offline, no answer yet)
    bool busy;      // a request is under way
    bool failed;    // the last request failed (what was there stays)
    bool asked;     // a request was made since the process started
    int seconds_left;
    int mine;  // 0 not voted today, 1 A, 2 B
    BattleDay today;
    int n_past;
    BattleDay past[BATTLE_PAST_MAX];  // newest first
} BattleSnapshot;

void battle_poll_init(const char *data_root);   // once; asks nothing by itself
void battle_poll_refresh(void);                 // ignored within a few seconds of the last one
void battle_poll_vote(int choice);              // 1 or 2
void battle_poll_snapshot(BattleSnapshot *out);

bool battle_poll_parse(const char *text, BattleSnapshot *out);  // pure (the tests)

#ifdef __cplusplus
}
#endif
