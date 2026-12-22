// Fast forward (runtime/hle/fast_forward.c): its key / button (input_bind.h BIND_FF), held or as a switch
// (g_settings.ff_toggle), makes the game run g_settings.ff_speed times as fast (0: off).
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FF_STEP_MAX_NS 50000000ull  // the longest step the game gets, as without fast forward (framepace.c)

void ff_frame(void);           // once a game frame, before its frame time is worked out: takes the state for the frame
int ff_factor(void);           // this frame's (1: normal speed)
uint64_t ff_step_ns(uint64_t real_ns, int factor);  // the frame time handed to the game
void ff_input(int dev, bool down);  // input.c: the key / button of BIND_DEV_* is down
void ff_switch_off(void);           // a switched-on fast forward ends (the controller is gone, a new boot)
// input.c, each controller poll: the stick presses held (bits ls, rs) -> what the game sees of them. Both together are fast
// forward's by default (BIND_FF_STICKS), and the game must see neither.
uint64_t ff_sticks(uint64_t held, uint64_t ls, uint64_t rs, uint64_t now_ns);
void ff_note_peer_data(void);  // bsd.c: a datagram came in from the network (someone else's console is in this)

#ifdef __cplusplus
}
#endif
