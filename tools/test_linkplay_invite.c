// Link Play's invites and settings (runtime/services/linkplay.c), run by tools/test_linkplay_invite.py: no network, no game.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel.h"
#include "services/linkplay.h"
#include "services/linkplay_settings.h"

// what linkplay.c asks of the rest of the runtime
pthread_mutex_t g_klock = PTHREAD_MUTEX_INITIALIZER;
static const char *g_root;
const char *rt_data_root(void) { return g_root; }
void kernel_signal(KObject *o) { (void)o; }
void linkplay_upnp_start(coop_node *n) { (void)n; }
bool linkplay_public_ip_sync(char *out, size_t n) { (void)n; out[0] = 0; return false; }

int main(int argc, char **argv) {
    assert(argc == 2);
    g_root = argv[1];
    char ip[16];
    static const char *const good[] = {"8.8.8.8", "203.0.113.7", "100.63.0.1", "100.128.0.1", "172.15.0.1", "172.32.0.1", "192.167.1.1"};
    static const char *const bad[] = {"", "hello", "1.2.3", "1.2.3.4.5", "256.1.1.1", "8.8.8.8:47600", "2001:db8::1", "0.0.0.0", "10.0.0.1",
                                      "127.0.0.1", "100.64.0.1", "100.127.255.1", "169.254.1.1", "172.16.0.1", "172.31.0.1",
                                      "192.168.1.250", "224.0.0.1", "255.255.255.255"};
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) assert(linkplay_public_ip_parse(good[i], ip) && !strcmp(ip, good[i]));
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) assert(!linkplay_public_ip_parse(bad[i], ip) && !ip[0]);
    assert(!linkplay_public_ip_parse(NULL, ip));
    assert(linkplay_public_ip_parse("  203.0.113.7 \n", ip) && !strcmp(ip, "203.0.113.7"));

    // issue #180: no router answer, the address typed: saved, read back, and the friend gets it whole
    LinkplaySettings s, r, f;
    memset(&s, 0, sizeof s);
    s.kind = LINKPLAY_INTERNET, s.upnp = true;
    linkplay_new_room(s.host_room);
    char code[64];
    assert(!linkplay_invite_make("", "192.168.1.250", 47600, s.host_room, code, sizeof code));
    snprintf(s.public_ip, sizeof s.public_ip, "%s", ip);
    assert(linkplay_settings_save(&s));
    linkplay_settings_load(&r);
    assert(!strcmp(r.public_ip, "203.0.113.7") && !strcmp(r.host_room, s.host_room) && r.kind == LINKPLAY_INTERNET && r.upnp);
    assert(linkplay_invite_make(r.public_ip, "192.168.1.250", 47600, r.host_room, code, sizeof code));
    memset(&f, 0, sizeof f);
    assert(linkplay_invite_parse(code, &f));
    assert(!strcmp(f.join, "203.0.113.7:47600") && !strcmp(f.join_lan, "192.168.1.250:47600") && !strcmp(f.friend_room, s.host_room));

    // New invite: nothing to restart before the node is made; once it is, another code waits for a restart
    char other[24];
    linkplay_new_room(other);
    assert(!linkplay_room_pending(other));
    assert(linkplay_node());
    assert(!linkplay_room_pending(s.host_room) && linkplay_room_pending(other));
    puts("Link Play invites: ok");
    return 0;
}
