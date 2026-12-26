// Internet Link Play without touching the router (runtime/services/linkplay.h, [net] upnp): while the game hosts a room
// (the co-op module listens: coop_port), the router is asked through UPnP IGD to forward that port, TCP (the control
// link) and UDP (the game's datagrams), to this PC; when the room closes the forward is taken back, and at exit too.
// Leases are an hour, renewed every 20 minutes, so a crash leaves nothing open for long (routers that only take
// permanent forwards, UPnP error 725, get one: the exit and room-close deletes still run). No NAT-PMP / PCP: the
// home routers that answer those answer UPnP as well. A router without UPnP (or with it off) gets one log line with
// what to forward by hand. Nothing here is on a guest thread: a thread of its own polls the module every 2 s.
// LARECOMP_LINKPLAY_UPNP=0 (or [net] upnp = false) turns it off.
#ifdef _WIN32
#include <winsock2.h>  // (before anything that brings windows.h)
#include <ws2tcpip.h>
#endif
#include "linkplay.h"
#include "linkplay_settings.h"
#include "../rt.h"
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
typedef SOCKET usock;
#define strncasecmp _strnicmp
#define USOCK_BAD INVALID_SOCKET
#define uclose closesocket
static void usleep_ms(int ms) { Sleep((DWORD)ms); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <strings.h>
#include <sys/time.h>
#include <unistd.h>
typedef int usock;
#define USOCK_BAD (-1)
#define uclose close
static void usleep_ms(int ms) {
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&t, NULL);
}
#endif

#define LEASE_S 3600
#define RENEW_S 1200
#define DESC "PokeV-Recomp Link Play"

static void set_timeout(usock s, int ms) {
#ifdef _WIN32
    DWORD t = (DWORD)ms;
#else
    struct timeval t = {ms / 1000, (ms % 1000) * 1000};
#endif
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char *)&t, sizeof t);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char *)&t, sizeof t);
}

// ---- the router's IGD: its control URL, found once ----
typedef struct {
    bool found;
    char host[64];   // dotted IPv4 of the control URL
    uint16_t port;
    char path[256];  // control path
    char service[96];  // urn:schemas-upnp-org:service:WANIPConnection:1 (or 2, or WANPPPConnection:1)
    char local_ip[INET_ADDRSTRLEN];  // this PC's address as the router sees it (the forward's InternalClient)
} Igd;

// http://host[:port]/path -> parts (IPv4 hosts only: an IGD's LOCATION always is one)
static bool split_url(const char *url, char *host, size_t hn, uint16_t *port, char *path, size_t pn) {
    if (strncmp(url, "http://", 7)) return false;
    const char *h = url + 7, *slash = strchr(h, '/'), *end = slash ? slash : h + strlen(h);
    const char *colon = memchr(h, ':', (size_t)(end - h));
    size_t hl = (size_t)((colon ? colon : end) - h);
    if (!hl || hl >= hn) return false;
    memcpy(host, h, hl);
    host[hl] = 0;
    *port = colon ? (uint16_t)atoi(colon + 1) : 80;
    snprintf(path, pn, "%s", slash ? slash : "/");
    return *port != 0;
}

// One HTTP/1.0 exchange (no keep-alive, no chunking: a 1.0 request gets a plain body); the reply, NUL-terminated, in
// out. Returns the status code, or -1.
static int http(const char *host, uint16_t port, const char *req, size_t reqn, char *out, size_t outn, char *local_ip) {
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &a.sin_addr) != 1) return -1;
    usock s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == USOCK_BAD) return -1;
    set_timeout(s, 3000);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { uclose(s); return -1; }
    if (local_ip) {  // the address this PC reaches the router from: the forward's target
        struct sockaddr_in me;
        socklen_t ml = sizeof me;
        if (!getsockname(s, (struct sockaddr *)&me, &ml)) inet_ntop(AF_INET, &me.sin_addr, local_ip, INET_ADDRSTRLEN);
    }
    size_t sent = 0;
    while (sent < reqn) {
        int k = (int)send(s, req + sent, (int)(reqn - sent), 0);
        if (k <= 0) { uclose(s); return -1; }
        sent += (size_t)k;
    }
    size_t got = 0;
    for (;;) {
        if (got + 1 >= outn) break;
        int k = (int)recv(s, out + got, (int)(outn - 1 - got), 0);
        if (k <= 0) break;
        got += (size_t)k;
    }
    uclose(s);
    out[got] = 0;
    int code = -1;
    if (sscanf(out, "HTTP/%*d.%*d %d", &code) != 1) return -1;
    return code;
}

// The text of the first <tag>...</tag> at or after p (no nesting is needed for the fields read here)
static bool xml_get(const char *p, const char *tag, char *out, size_t n) {
    char open[64], close_[64];
    snprintf(open, sizeof open, "<%s>", tag);
    snprintf(close_, sizeof close_, "</%s>", tag);
    const char *b = strstr(p, open);
    if (!b) return false;
    b += strlen(open);
    const char *e = strstr(b, close_);
    if (!e || (size_t)(e - b) >= n) return false;
    memcpy(out, b, (size_t)(e - b));
    out[e - b] = 0;
    return true;
}

// Reads the device description at url and picks its WAN connection service's control URL
static bool igd_from_location(Igd *g, const char *url) {
    char host[64], path[256], req[512];
    uint16_t port;
    if (!split_url(url, host, sizeof host, &port, path, sizeof path)) return false;
    int n = snprintf(req, sizeof req, "GET %s HTTP/1.0\r\nHost: %s:%u\r\nConnection: close\r\n\r\n", path, host, port);
    static char body[64 * 1024];  // (only the discovery thread uses it)
    if (http(host, port, req, (size_t)n, body, sizeof body, g->local_ip) != 200) return false;
    static const char *const kinds[] = {"urn:schemas-upnp-org:service:WANIPConnection:2",
                                        "urn:schemas-upnp-org:service:WANIPConnection:1",
                                        "urn:schemas-upnp-org:service:WANPPPConnection:1"};
    for (int i = 0; i < 3; i++) {
        char want[128];
        snprintf(want, sizeof want, "<serviceType>%s</serviceType>", kinds[i]);
        const char *at = strstr(body, want);
        char ctl[256];
        if (!at || !xml_get(at, "controlURL", ctl, sizeof ctl)) continue;
        snprintf(g->service, sizeof g->service, "%s", kinds[i]);
        if (!strncmp(ctl, "http://", 7)) {
            if (!split_url(ctl, g->host, sizeof g->host, &g->port, g->path, sizeof g->path)) continue;
        } else {  // relative: against the description's own host (URLBase is optional and rarely differs)
            snprintf(g->host, sizeof g->host, "%s", host);
            g->port = port;
            snprintf(g->path, sizeof g->path, "%s%s", ctl[0] == '/' ? "" : "/", ctl);
        }
        return g->found = g->local_ip[0] != 0;
    }
    return false;
}

// SSDP: an M-SEARCH for an Internet Gateway Device, the first answer's LOCATION
static bool igd_discover(Igd *g) {
    usock s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == USOCK_BAD) return false;
    set_timeout(s, 2500);
    struct sockaddr_in to = {0};
    to.sin_family = AF_INET;
    to.sin_port = htons(1900);
    inet_pton(AF_INET, "239.255.255.250", &to.sin_addr);
    static const char *const sts[] = {"urn:schemas-upnp-org:device:InternetGatewayDevice:1",
                                      "urn:schemas-upnp-org:service:WANIPConnection:1",
                                      "urn:schemas-upnp-org:device:InternetGatewayDevice:2"};
    for (int i = 0; i < 3; i++) {
        char m[256];
        int n = snprintf(m, sizeof m, "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 2\r\nST: %s\r\n\r\n", sts[i]);
        sendto(s, m, n, 0, (struct sockaddr *)&to, sizeof to);
    }
    bool ok = false;
    char buf[2048];
    for (int tries = 0; tries < 8 && !ok; tries++) {
        int k = (int)recv(s, buf, sizeof buf - 1, 0);
        if (k <= 0) break;
        buf[k] = 0;
        for (char *p = buf; *p; p++)  // header names are case-insensitive: LOCATION / Location
            if ((p == buf || p[-1] == '\n') && !strncasecmp(p, "location:", 9)) {
                char url[512];
                const char *v = p + 9;
                while (*v == ' ') v++;
                size_t l = strcspn(v, "\r\n");
                if (l >= sizeof url) break;
                memcpy(url, v, l);
                url[l] = 0;
                ok = igd_from_location(g, url);
                break;
            }
    }
    uclose(s);
    return ok;
}

// One SOAP action; args is the inner XML. Returns the HTTP status (200 ok; 500 carries a UPnP <errorCode>)
static int soap(const Igd *g, const char *action, const char *args, char *out, size_t outn) {
    char body[1536], req[2560];
    int bn = snprintf(body, sizeof body,
                      "<?xml version=\"1.0\"?><s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\" "
                      "s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body><u:%s xmlns:u=\"%s\">%s</u:%s>"
                      "</s:Body></s:Envelope>",
                      action, g->service, args, action);
    int n = snprintf(req, sizeof req,
                     "POST %s HTTP/1.0\r\nHost: %s:%u\r\nContent-Type: text/xml; charset=\"utf-8\"\r\n"
                     "SOAPAction: \"%s#%s\"\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s",
                     g->path, g->host, g->port, g->service, action, bn, body);
    return http(g->host, g->port, req, (size_t)n, out, outn, NULL);
}

static int upnp_error(const char *reply) {
    char e[16];
    return xml_get(reply, "errorCode", e, sizeof e) ? atoi(e) : 0;
}

// Asks for one forward; *lease is lowered to 0 for routers that only take permanent ones (725)
static int map_one(const Igd *g, uint16_t port, const char *proto, int *lease) {
    char args[768], reply[4096];
    for (int attempt = 0; attempt < 2; attempt++) {
        snprintf(args, sizeof args,
                 "<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort><NewProtocol>%s</NewProtocol>"
                 "<NewInternalPort>%u</NewInternalPort><NewInternalClient>%s</NewInternalClient><NewEnabled>1</NewEnabled>"
                 "<NewPortMappingDescription>" DESC "</NewPortMappingDescription><NewLeaseDuration>%d</NewLeaseDuration>",
                 port, proto, port, g->local_ip, *lease);
        int code = soap(g, "AddPortMapping", args, reply, sizeof reply);
        if (code == 200) return 0;
        int err = upnp_error(reply);
        if (err == 725 && *lease) { *lease = 0; continue; }
        return err ? err : code;
    }
    return -1;
}

static void unmap_one(const Igd *g, uint16_t port, const char *proto) {
    char args[256], reply[2048];
    snprintf(args, sizeof args, "<NewRemoteHost></NewRemoteHost><NewExternalPort>%u</NewExternalPort><NewProtocol>%s</NewProtocol>",
             port, proto);
    soap(g, "DeletePortMapping", args, reply, sizeof reply);
}

static void external_ip(const Igd *g, char *out, size_t n) {
    char reply[2048];
    out[0] = 0;
    if (soap(g, "GetExternalIPAddress", "", reply, sizeof reply) == 200) xml_get(reply, "NewExternalIPAddress", out, n);
}

// ---- the thread ----
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static Igd g_igd;
static uint16_t g_mapped;  // the port forwarded now (0: none); under g_mu
static bool g_started;

static void unmap_locked(void) {
    if (!g_mapped) return;
    unmap_one(&g_igd, g_mapped, "TCP");
    unmap_one(&g_igd, g_mapped, "UDP");
    LOG("[linkplay] upnp: port %u forward taken back from the router\n", g_mapped);
    linkplay_upnp_report(LINKPLAY_UPNP_CLOSED, g_mapped, 0, NULL, NULL);
    g_mapped = 0;
}

static void at_exit(void) {
    pthread_mutex_lock(&g_mu);
    unmap_locked();
    pthread_mutex_unlock(&g_mu);
}

static void *upnp_thread(void *arg) {
    coop_node *n = arg;
    bool tried = false, failed = false;
    time_t renew_at = 0;
    for (;;) {
        usleep_ms(2000);
        uint16_t port = coop_port(n);
        pthread_mutex_lock(&g_mu);
        if (g_mapped && g_mapped != port) unmap_locked();  // the room closed (or moved)
        if (port && !failed && (!g_mapped || time(NULL) >= renew_at)) {
            if (!tried) {
                tried = true;
                if (!g_igd.found && !igd_discover(&g_igd)) {
                    failed = true;
                    LOG("[linkplay] upnp: no router answered (UPnP off, or not offered): for friends outside this network, "
                        "forward port %u TCP and UDP to this PC in the router and give its public address in F1 > Link Play, or play through a relay ([net] relay)\n", port);
                    linkplay_upnp_report(LINKPLAY_UPNP_NO_ROUTER, port, 0, NULL, NULL);
                    pthread_mutex_unlock(&g_mu);
                    continue;
                }
                LOG("[linkplay] upnp: router found (%s at %s:%u), this PC is %s\n", g_igd.service, g_igd.host, g_igd.port,
                    g_igd.local_ip);
            }
            int lease = LEASE_S, e1 = map_one(&g_igd, port, "TCP", &lease), e2 = e1 ? e1 : map_one(&g_igd, port, "UDP", &lease);
            if (e1 || e2) {
                failed = true;
                LOG("[linkplay] upnp: the router refused to forward port %u (error %d): forward it by hand (TCP and UDP to %s), "
                    "or play through a relay ([net] relay)\n", port, e1 ? e1 : e2, g_igd.local_ip);
                if (!e1) unmap_one(&g_igd, port, "TCP");
                linkplay_upnp_report(LINKPLAY_UPNP_REFUSED, port, e1 ? e1 : e2, NULL, g_igd.local_ip);
            } else {
                bool first = !g_mapped;
                g_mapped = port;
                renew_at = time(NULL) + RENEW_S;
                if (first) {
                    char ext[64];
                    external_ip(&g_igd, ext, sizeof ext);
                    // (the lease asked; a router may set its own, a Rogers XB7 gave a day: the room's close takes it back)
                    LOG("[linkplay] upnp: port %u forwarded to this PC (%s); friends join with mode = join:%s and the room code\n",
                        port, lease ? "a lease, renewed while the room is open" : "a permanent forward, taken back when the room closes",
                        ext[0] ? ext : "<this network's public address>");
                    linkplay_upnp_report(LINKPLAY_UPNP_OPEN, port, 0, ext, g_igd.local_ip);
                }
            }
        }
        pthread_mutex_unlock(&g_mu);
    }
    return NULL;
}

// The menu's public address, before any room (linkplay_settings.h): the same router search, no forward
static bool g_lookup_started, g_lookup_tried;
static void *lookup_thread(void *arg) {
    (void)arg;
    pthread_mutex_lock(&g_mu);
    if (!g_igd.found && !g_lookup_tried) {
        g_lookup_tried = true;
        if (!igd_discover(&g_igd)) {
            LOG("[linkplay] upnp: no router answered the public-address lookup\n");
            linkplay_upnp_report(LINKPLAY_UPNP_NO_ROUTER, 0, 0, NULL, NULL);
        }
    }
    if (g_igd.found) {
        char ext[64];
        external_ip(&g_igd, ext, sizeof ext);
        linkplay_upnp_report(-1, 0, 0, ext, g_igd.local_ip);
    }
    pthread_mutex_unlock(&g_mu);
    return NULL;
}

bool linkplay_public_ip_sync(char *out, size_t n) {
    static char cached[64];
    pthread_mutex_lock(&g_mu);
    if (!g_igd.found && !g_lookup_tried) {
        g_lookup_tried = true;
        igd_discover(&g_igd);
    }
    if (g_igd.found && !cached[0]) external_ip(&g_igd, cached, sizeof cached);
    snprintf(out, n, "%s", cached);
    pthread_mutex_unlock(&g_mu);
    return out[0] != 0;
}

bool linkplay_local_ip(char *out, size_t n) {
    usock s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == USOCK_BAD) return false;
    struct sockaddr_in a = {0};
    a.sin_family = AF_INET;
    a.sin_port = htons(53);
    inet_pton(AF_INET, "1.1.1.1", &a.sin_addr);  // (a UDP connect only picks the route: nothing is sent)
    bool ok = false;
    if (!connect(s, (struct sockaddr *)&a, sizeof a)) {
        struct sockaddr_in me;
        socklen_t ml = sizeof me;
        char buf[INET_ADDRSTRLEN];
        if (!getsockname(s, (struct sockaddr *)&me, &ml) && me.sin_addr.s_addr && inet_ntop(AF_INET, &me.sin_addr, buf, sizeof buf))
            snprintf(out, n, "%s", buf), ok = true;
    }
    uclose(s);
    return ok;
}

void linkplay_public_ip_lookup(void) {
    pthread_mutex_lock(&g_mu);
    bool go = !g_lookup_started;
    g_lookup_started = true;
    pthread_mutex_unlock(&g_mu);
    pthread_t t;
    if (go && !pthread_create(&t, NULL, lookup_thread, NULL)) pthread_detach(t);
}

void linkplay_upnp_start(coop_node *n) {
    pthread_mutex_lock(&g_mu);
    if (!g_started) {
        g_started = true;
        pthread_t t;
        if (!pthread_create(&t, NULL, upnp_thread, n)) {
            pthread_detach(t);
            atexit(at_exit);
        }
    }
    pthread_mutex_unlock(&g_mu);
}
