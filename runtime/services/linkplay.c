// Link Play settings and the process's co-op node (runtime/services/linkplay.h).
#include "linkplay.h"
#include "../ipc.h"
#include "../kernel.h"
#include "../paths.h"
#include "../rt.h"
#include "../game_identity.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <stdlib.h>  // rand_s (_CRT_RAND_S)
#endif

static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static bool g_built;
static coop_node *g_node;
static KEvent *g_state_ev;  // under g_klock

void linkplay_set_state_event(void *kevent) {
    pthread_mutex_lock(&g_klock);
    g_state_ev = kevent;
    pthread_mutex_unlock(&g_klock);
}

// ---- linkplay.ini: [net] key = value (';' and '#' start comments). The LARECOMP_LINKPLAY_<KEY> variable wins ----
static void trim(char *s) {
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    char *b = s;
    while (*b && isspace((unsigned char)*b)) b++;
    if (b != s) memmove(s, b, strlen(b) + 1);
}

static void ini_get(const char *key, char *out, size_t n, const char *def) {
    char env[64];
    snprintf(env, sizeof env, "LARECOMP_LINKPLAY_%s", key);
    for (char *p = env; *p; p++) *p = (char)toupper((unsigned char)*p);
    const char *e = getenv(env);
    if (e) {
        snprintf(out, n, "%s", e);
        trim(out);
        return;
    }
    snprintf(out, n, "%s", def);
    char path[1024];
    snprintf(path, sizeof path, "%s/linkplay.ini", rt_data_root());
    FILE *f = fopen(path, "r");
    if (!f) return;
    char line[512];
    bool in_net = false;
    while (fgets(line, sizeof line, f)) {
        char *c = strpbrk(line, ";#");
        if (c) *c = 0;
        trim(line);
        if (line[0] == '[') {
            in_net = !strncmp(line, "[net]", 5);
            continue;
        }
        char *eq = strchr(line, '=');
        if (!in_net || !eq) continue;
        *eq = 0;
        trim(line);
        char *v = eq + 1;
        trim(v);
        if (!strcmp(line, key)) snprintf(out, n, "%s", v);
    }
    fclose(f);
}

static bool truthy(const char *v) { return !strcmp(v, "1") || !strcmp(v, "true") || !strcmp(v, "on") || !strcmp(v, "yes"); }

static bool random_bytes(uint8_t *b, size_t n) {
#ifdef _WIN32
    for (size_t i = 0; i < n; i += 4) {
        unsigned v;
        if (rand_s(&v)) return false;
        for (size_t k = 0; k < 4 && i + k < n; k++) b[i + k] = (uint8_t)(v >> (8 * k));
    }
    return true;
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (!f) return false;
    bool ok = fread(b, 1, n, f) == n;
    fclose(f);
    return ok;
#endif
}

// The install's persistent uid (nn::account::Uid as 32 hex digits): what other players' games tell this player apart
// by. linkplay-uid.txt in the data folder, made from the OS random source on first use (so two copies on one PC, or two PCs
// from one copied folder, need their own: delete the file in the copy, or set [net] uid)
static void uid_load(char out[33]) {
    char path[1024];
    snprintf(path, sizeof path, "%s/linkplay-uid.txt", rt_data_root());
    FILE *f = fopen(path, "r");
    if (f) {
        char b[64] = {0};
        if (fgets(b, sizeof b, f)) {
            trim(b);
            bool ok = strlen(b) == 32 && strspn(b, "0123456789abcdefABCDEF") == 32 && strspn(b, "0") != 32;
            if (ok) {
                memcpy(out, b, 33);
                fclose(f);
                return;
            }
        }
        fclose(f);
        LOG("[linkplay] %s is not 32 hex digits: a new uid is made\n", path);
    }
    uint8_t r[16];
    if (!random_bytes(r, sizeof r)) {
        out[0] = 0;  // the module's constant uid: fine for one player per LAN
        return;
    }
    r[0] |= 1;  // never all zeros
    for (int i = 0; i < 16; i++) snprintf(out + 2 * i, 3, "%02x", r[i]);
    f = fopen(path, "w");
    if (f) {
        fprintf(f, "%s\n", out);
        fclose(f);
        LOG("[linkplay] new uid kept in %s\n", path);
    }
}

// The LocalCommunicationId put in place of the SDK's -1 ("this application"): nn::ldn on a Switch takes it from the
// game's control.nacp, and the game checks it in the NetworkInfo it reads back (Violet 4.0.0 answers a network that still
// says -1 with error 2318-6635 right after CreateNetwork). [net] lcid = <hex> wins; else the title ID of the game in
// extracted/exefs/main (Violet 01008F6008C5E000, Scarlet 0100A3D008C5C000)
static uint64_t lcid_pick(void) {
    char v[64];
    ini_get("lcid", v, sizeof v, "");
    if (v[0]) {
        uint64_t x = strtoull(v, NULL, 16);
        if (x) return x;
        LOG("[linkplay] lcid = %s is not a hex number: the game's own is used\n", v);
    }
    uint8_t id[8];
    const GameIdentity *g = game_identity_read("extracted/exefs/main", id) ? game_identity_find(id) : NULL;
    if (g && g->slot && !strcmp(g->slot, "scarlet")) return 0x0100A3D008C5C000ull;
    return 0x01008F6008C5E000ull;  // Violet (and anything unknown)
}

static void hook_log(void *u, const char *line) {
    (void)u;
    LOG("[linkplay] coop: %s\n", line);
}

// Every LDN state change and NetworkInfo update: nn::ldn's state-change event (the game waits on it, then reads GetState /
// GetNetworkInfoLatestUpdate). Called from the module's threads without its lock held.
static void hook_state(void *u, int state) {
    (void)u;
    (void)state;
    pthread_mutex_lock(&g_klock);
    if (g_state_ev) kernel_signal((KObject *)g_state_ev);
    pthread_mutex_unlock(&g_klock);
}

coop_node *linkplay_node_active(void) {
    pthread_mutex_lock(&g_mu);
    coop_node *n = g_built ? g_node : NULL;
    pthread_mutex_unlock(&g_mu);
    return n && coop_ldn_state(n) != COOP_LS_NONE ? n : NULL;
}

coop_node *linkplay_node(void) {
    pthread_mutex_lock(&g_mu);
    if (g_built) {
        pthread_mutex_unlock(&g_mu);
        return g_node;
    }
    g_built = true;
    char mode[128], internet[16], relay[128], uid[64], room[64];
    ini_get("mode", mode, sizeof mode, "auto");
    for (char *p = mode; *p; p++) *p = (char)tolower((unsigned char)*p);
    ini_get("internet", internet, sizeof internet, "false");
    ini_get("relay", relay, sizeof relay, "");
    ini_get("uid", uid, sizeof uid, "");
    ini_get("room", room, sizeof room, "");
    const bool inet = truthy(internet);
    // A relay needs mode auto (the module refuses join: with one): a join: left over from a LAN visit is not a choice then
    if (inet && relay[0] && !strncmp(mode, "join:", 5)) {
        LOG("[linkplay] mode = %s cannot be combined with relay = %s (a relay needs mode = auto): using auto\n", mode, relay);
        snprintf(mode, sizeof mode, "auto");
    }
    const bool off = !strcmp(mode, "off") || !strcmp(mode, "0") || !mode[0];
    if (!uid[0] && !off) {
        char u[33];
        uid_load(u);
        snprintf(uid, sizeof uid, "%s", u);
    }
    coop_cfg c;
    char err[256] = "";
    // internet play: every link proves the host's room code ([net] room). A host with none gets a new one each session (in
    // the log: "this session's room code is ..."); a visitor must give the host's, or the module refuses (no open code: with
    // one, anyone who learned the host's address could walk in). Through a relay with no code the room is listed there.
    int r = coop_cfg_parse_ex(&c, mode, uid, inet ? "1" : "0", room, relay, err, sizeof err);
    if (r <= 0) {
        if (r < 0) LOG("[linkplay] linkplay.ini [net]: %s: Link Play off\n", err);
        else LOG("[linkplay] mode = off: Link Play off\n");
        pthread_mutex_unlock(&g_mu);
        return NULL;
    }
    c.lcid = lcid_pick();
    // NodeInfo.Platform: the module comes from a Switch 2 game and says 1 (Switch 2); Scarlet / Violet are Switch 1 games,
    // whose SDK has a reserved byte there that a Switch leaves 0
    c.platform = 0;
    c.hooks.user = NULL;
    c.hooks.log = hook_log;
    c.hooks.sleep_ns = NULL;  // a plain host sleep: guest threads are host threads, and no lock is held in an IPC call
    c.hooks.on_state = hook_state;
    c.hooks.build = NULL;     // not compared: the game's own local communication version keeps releases apart
    c.hooks.mods = NULL;
    g_node = coop_create(&c);
    if (g_node) LOG("[linkplay] LocalCommunicationId %016llx\n", (unsigned long long)c.lcid);
    if (!g_node) {
        LOG("[linkplay] the co-op module did not start (no sockets): Link Play off\n");
    } else {
        LOG("[linkplay] on: mode %s, port %u, %s\n", c.role == COOP_ROLE_JOIN ? "join" : c.role == COOP_ROLE_HOST ? "host" : "auto",
            c.port, c.scope == COOP_SCOPE_INTERNET ? "internet play (links prove the room code; not encrypted)"
                    : c.scope == COOP_SCOPE_LOOPBACK ? "loopback peers only" : "LAN peers only");
        if (c.auth) {  // (the module's own lines for this are in its env-variable setup, which this runtime does not use)
            char shown[COOP_ROOM_SHOWN];
            coop_room_format(c.room, shown);
            if (c.x_list) LOG("[linkplay] internet play: no room code: the room is listed at the relay, anyone can visit\n");
            else if (c.room_new) LOG("[linkplay] internet play: this session's room code is %s; visitors put it in [net] room\n", shown);
            else LOG("[linkplay] internet play: room code %s\n", shown);
            LOG("[linkplay] internet play: every link proves the room code, but nothing is encrypted\n");
        }
        char upnp[16];
        ini_get("upnp", upnp, sizeof upnp, "true");
        if (c.auth && !c.relay_ip && c.role != COOP_ROLE_JOIN && c.scope == COOP_SCOPE_INTERNET) {
            if (truthy(upnp)) linkplay_upnp_start(g_node);
            else LOG("[linkplay] upnp = off: friends outside this network need port %u (TCP and UDP) forwarded by hand\n", c.port);
        }
    }
    pthread_mutex_unlock(&g_mu);
    return g_node;
}
