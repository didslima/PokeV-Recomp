// Link Play (the game's local connection: Union Circle, Link Trade, Link Battle over nn::ldn) between PokeV-Recomp copies,
// on the LAN or through a relay. The transport, the nn::ldn state machine and the game's UDP sockets on the virtual
// network are third_party/pokopia-coop (MIT); runtime/services/ldn.c (ldn:u) and bsd.c (bsd:u / bsd:s) are its IPC side.
// Settings: linkplay.ini in the data folder (not larecomp.ini: the F1 menu rewrites that one from its own fields), or the
// LARECOMP_LINKPLAY_* variables, which win:
//   [net]
//   mode = auto            ; auto: host on the LAN while the game hosts, find LAN hosts while it searches (default)
//                          ; join:<IPv4>[:<port>]: only visit that host; off: no Link Play (the game sees no local wireless)
//   internet = false       ; true: links prove a room code (not encrypted); with relay = <IPv4>[:47610] rooms are listed there
//   relay =
//   room =                 ; internet play's room code (XXXX-XXXX-XXXX-XXXX): a visitor needs the host's; a host without
//                          ; one gets a new one each session, written to the log ("this session's room code is ...")
//   upnp = true            ; internet play hosting without a relay: ask the router (UPnP) to forward the port while a room is open
//   uid =                  ; 32 hex digits; default: linkplay-uid.txt in the data folder, made once from the OS random source
#pragma once
#include "../../third_party/pokopia-coop/coop.h"

// The process's co-op node, made on first use from the settings; NULL when Link Play is off or the settings are invalid
// (logged once). Thread-safe.
coop_node *linkplay_node(void);
// The node when ldn:u already made it and the game's LDN is initialized (bsd.c: the game's UDP sockets go to the virtual
// network then), else NULL. Never makes it.
coop_node *linkplay_node_active(void);
// The state-change hook's target: ldn.c's AttachStateChangeEvent event (NULL: none attached yet).
void linkplay_set_state_event(void *kevent);
// Internet play hosting without a relay: forwards the module's port on the router while a room is open (upnp.c)
void linkplay_upnp_start(coop_node *n);
