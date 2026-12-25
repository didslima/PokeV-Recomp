// Link Play's invites and settings (runtime/services/linkplay.c), run by tools/test_linkplay_invite.py: no network, no game.
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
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

static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static void *host_reads(void *n) {  // (as the game does: the host lets a visitor in once its game has read the new player list)
    uint8_t info[0x480];
    for (int i = 0; i < 500; i++) {
        if (!coop_ldn_network_info(n, info) && info[0x67] == 2) return NULL;
        struct timespec t = {0, 10000000};
        nanosleep(&t, NULL);
    }
    return NULL;
}

static coop_node *node(const char *mode, const char *uid, uint64_t lcid, uint64_t alt, uint16_t port) {
    coop_cfg c;
    char err[256] = "";
    assert(coop_cfg_parse_ex(&c, mode, uid, "1", "XB3M-93TJ-9C1M-HA9P", "", err, sizeof err) == 1);
    c.lcid = lcid, c.lcid_alt = alt, c.platform = 0;
    if (port) c.port = port;
    coop_node *n = coop_create(&c);
    assert(n && !coop_ldn_initialize(n));
    return n;
}

static void datagram(coop_node *from, int ffd, coop_node *to, int tfd, const char *text) {  // the game's own traffic
    uint32_t ip, mask;
    assert(!coop_ldn_ipv4(to, &ip, &mask));
    uint8_t sa[16] = {16, 2, 12345 >> 8, 12345 & 255, (uint8_t)(ip >> 24), (uint8_t)(ip >> 16), (uint8_t)(ip >> 8), (uint8_t)ip}, src[16];
    char got[64] = "";
    uint32_t sl = sizeof src;
    assert(coop_vnet_sendto(from, ffd, text, strlen(text) + 1, 0, sa, 16) == (int64_t)strlen(text) + 1);
    coop_pollfd p = {tfd, COOP_POLLIN, 0};
    assert(coop_vnet_poll(to, &p, 1, 3000) == 1);
    assert(coop_vnet_recvfrom(to, tfd, got, sizeof got, 0, src, &sl) == (int64_t)strlen(text) + 1 && !strcmp(got, text));
}

// A room of one version, searched for by a player with visitor's ID (alt: the other one it takes), over 127.0.0.1; true
// when it is found: then the player joins and the two exchange datagrams
static bool meet(uint64_t host_id, uint64_t visitor, uint64_t alt) {
    coop_node *h = node("host:0", "11111111111111111111111111111111", host_id, linkplay_lcid_alt(host_id), 0);
    uint8_t net[0x20] = {0}, sec[0x44] = {0}, user[0x30] = "Host", filter[0x60] = {0}, info[0x480], mine[0x480];
    memset(net, 0xFF, 8);  // (the SDK's -1: "this application")
    net[0x12] = 4, net[0x14] = 21;
    assert(!coop_ldn_open_ap(h) && !coop_ldn_create_network(h, net, sec, user));
    char mode[64];
    snprintf(mode, sizeof mode, "join:127.0.0.1:%u", coop_port(h));
    coop_node *v = node(mode, "22222222222222222222222222222222", visitor, alt, 0);
    assert(!coop_ldn_open_station(v));
    memset(filter, 0xFF, 8);
    put32(filter + 0x20, 3), put32(filter + 0x5C, 0x01 | 0x04 | 0x20);
    int count = 0;
    assert(!coop_ldn_scan(v, info, &count, 1, filter, 0));
    if (count) {
        assert(!memcmp(info, &host_id, 8));  // (the room keeps its own ID: both games read the same one)
        pthread_t t;
        assert(!pthread_create(&t, NULL, host_reads, h));
        assert(!coop_ldn_connect(v, info, sec, user, 21, 0));
        pthread_join(t, NULL);
        assert(!coop_ldn_network_info(h, info) && !coop_ldn_network_info(v, mine) && info[0x67] == 2 && !memcmp(info, mine, 0x20));
        uint8_t any[16] = {16, 2, 12345 >> 8, 12345 & 255};
        int hf = coop_vnet_socket(h, 2, 2, 17), vf = coop_vnet_socket(v, 2, 2, 17);
        assert(hf >= 0 && vf >= 0 && !coop_vnet_bind(h, hf, any, 16) && !coop_vnet_bind(v, vf, any, 16));
        datagram(v, vf, h, hf, "a trade offer"), datagram(h, hf, v, vf, "the answer");
    }
    coop_destroy(v), coop_destroy(h);
    return count == 1;
}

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

    // issue #180: Scarlet and Violet find each other's rooms, whichever hosts; nothing else is let in
    assert(linkplay_lcid_alt(LCID_SCARLET) == LCID_VIOLET && linkplay_lcid_alt(LCID_VIOLET) == LCID_SCARLET && !linkplay_lcid_alt(1234));
    assert(!meet(LCID_VIOLET, LCID_SCARLET, 0));  // (v0.25.3-test.3: what the player met)
    assert(meet(LCID_VIOLET, LCID_SCARLET, LCID_VIOLET) && meet(LCID_SCARLET, LCID_VIOLET, LCID_SCARLET));
    assert(meet(LCID_VIOLET, LCID_VIOLET, LCID_SCARLET) && meet(LCID_SCARLET, LCID_SCARLET, LCID_VIOLET));
    assert(!meet(1234, LCID_SCARLET, LCID_VIOLET));
    puts("Link Play invites, Scarlet with Violet: ok");
    return 0;
}
