// Link Play's settings as the F1 menu shows them (ui/menu.mm, Game > Link Play), over linkplay.ini [net] (linkplay.h has
// the keys). Plain C, no co-op types: the menu is C++. Changes apply when the game starts (the co-op node is made once).
#pragma once
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { LINKPLAY_OFF = 0, LINKPLAY_LAN = 1, LINKPLAY_INTERNET = 2 };

typedef struct {
    int kind;             // LINKPLAY_*
    char join[64];        // a friend's address, <IPv4>[:<port>]: join only that host; empty: host, and find LAN hosts
    char friend_room[24]; // the friend's room code (internet play, joining)
    char join_lan[64];    // the friend's address on their own network (from the invite): used instead of join when both
                          // players turn out to be behind the same router (no router lets a PC reach its own public address)
    char host_room[24];   // this player's own room code (internet play, hosting): made once, kept
    char public_ip[16];   // this player's public IPv4, typed in the menu: for the invite when the router cannot tell it (no
                          // UPnP, the port forwarded by hand: issue #180). The router's own answer wins; empty: none
    bool upnp;            // forward the port on the router while hosting (internet play)
} LinkplaySettings;

void linkplay_settings_load(LinkplaySettings *s);
bool linkplay_settings_save(const LinkplaySettings *s);
// A new room code into out (XXXX-XXXX-XXXX-XXXX)
void linkplay_new_room(char out[24]);
// Internet play's invite: the host's public address, port, room code and address on its own network in one code to
// paste (PKV-XXXX-... 34 symbols, Crockford base32, with a check byte). It hides the numbers from the screen, not from
// the friend: a direct link always tells the visitor the host's address. make: false without a public address
// (local_ip may be empty). parse: true when the code is whole; fills s->join (<IPv4>:<port>), s->join_lan and
// s->friend_room.
bool linkplay_invite_make(const char *public_ip, const char *local_ip, int port, const char *room, char *out, size_t n);
bool linkplay_invite_parse(const char *code, LinkplaySettings *s);
// An IPv4 the internet can reach, without the spaces around it, into out; false (out empty) for anything else: not an
// address, or a private / carrier-grade NAT / loopback / multicast one
bool linkplay_public_ip_parse(const char *in, char out[16]);
// The game is running with another room code than host_room (New invite pressed since: the co-op node is made once), so
// invites with host_room only work after a restart
bool linkplay_room_pending(const char *host_room);
// This PC's address on its network (the route to the internet's interface; nothing is sent). False: none
bool linkplay_local_ip(char *out, size_t n);
// The public address from the router (UPnP), waiting at most ~3 s the first time; cached. False: no router answered
bool linkplay_public_ip_sync(char *out, size_t n);
// Asks the router for the public address in the background (UPnP; no forward made): linkplay_status's public_ip, and
// upnp NO_ROUTER when nothing answers. Once a session (a second call does nothing)
void linkplay_public_ip_lookup(void);
// The router's port forward this session (upnp.c), for the menu
enum { LINKPLAY_UPNP_NONE, LINKPLAY_UPNP_OPEN, LINKPLAY_UPNP_CLOSED, LINKPLAY_UPNP_NO_ROUTER, LINKPLAY_UPNP_REFUSED };
typedef struct {
    int upnp;              // LINKPLAY_UPNP_*
    int port, error;       // the port asked; the router's UPnP error (REFUSED)
    char public_ip[64];    // the router's public address (empty: not known)
    char local_ip[48];     // this PC's address on the network (empty: not known)
} LinkplayStatus;
void linkplay_status(LinkplayStatus *st);
// (upnp -1: only the addresses, the state kept)
void linkplay_upnp_report(int upnp, int port, int error, const char *public_ip, const char *local_ip);

#ifdef __cplusplus
}
#endif
