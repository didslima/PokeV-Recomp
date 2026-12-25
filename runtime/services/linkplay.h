// Link Play (the game's local connection: Union Circle, Link Trade, Link Battle over nn::ldn) between PokeV-Recomp copies,
// by invite, on the same network or over the internet (no relay server: the host's router lets friends in, through
// UPnP or a port forwarded by hand). The transport, the nn::ldn state machine and the game's UDP sockets on the virtual
// network are third_party/pokopia-coop (MIT); runtime/services/ldn.c (ldn:u) and bsd.c (bsd:u / bsd:s) are its IPC side,
// upnp.c the router's port forward, ui/menu.mm's Link Play tab the settings (linkplay_settings.h, with the invites).
// Settings: linkplay.ini in the data folder (not larecomp.ini: the F1 menu rewrites that one from its own fields), or the
// LARECOMP_LINKPLAY_<KEY> variables, which win:
//   [net]
//   mode = off             ; off (default): no Link Play (the game sees no local wireless); auto: host while the game hosts,
//                          ; and look for hosts while it searches; join:<IPv4>[:<port>]: only visit that host (an invite's)
//   internet = true        ; true (the menu's "on"): links prove a room code (not encrypted), any address; false: LAN peers
//                          ; only, no codes (Windows finds hosts by itself; elsewhere give mode = join:<host's LAN address>)
//   room =                 ; the friend's room code, when joining (from the invite)
//   host_room =            ; this player's own room code, when hosting: made once, kept (the menu's New invite replaces it)
//   join_lan =             ; the invite host's address on its own network: used when both are behind the same router
//   public_ip =            ; this player's public IPv4, for the invite when the router does not tell it (no UPnP, the port
//                          ; forwarded by hand); the router's answer wins
//   upnp = true            ; hosting: ask the router (UPnP) to forward the port while a room is open
//   relay =                ; <IPv4>[:47610]: a relay instead (tools/coop-relay's protocol; none is run for this project)
//   uid =                  ; 32 hex digits; default: linkplay-uid.txt in the data folder, made once from the OS random source
//   lcid =                 ; hex: the LocalCommunicationId told to the game (default: Scarlet's or Violet's)
#pragma once
#include <stdbool.h>

#include "../../third_party/pokopia-coop/coop.h"

// The process's co-op node, made on first use from the settings; NULL when Link Play is off or the settings are invalid
// (logged once). Thread-safe.
coop_node *linkplay_node(void);
// The node when ldn:u already made it and the game's LDN is initialized (bsd.c: the game's UDP sockets go to the virtual
// network then), else NULL. Never makes it.
coop_node *linkplay_node_active(void);
// The other version's LocalCommunicationId (Scarlet's for Violet's and back), 0 for any other ID
#define LCID_SCARLET 0x0100A3D008C5C000ull
#define LCID_VIOLET 0x01008F6008C5E000ull
uint64_t linkplay_lcid_alt(uint64_t lcid);
// A room open or joined: other players' games follow this one (fast_forward.c)
bool linkplay_in_room(void);
// The state-change hook's target: ldn.c's AttachStateChangeEvent event (NULL: none attached yet).
void linkplay_set_state_event(void *kevent);
// Internet play hosting without a relay: forwards the module's port on the router while a room is open (upnp.c)
void linkplay_upnp_start(coop_node *n);
