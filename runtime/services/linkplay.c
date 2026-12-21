// Link Play settings and the process's co-op node (runtime/services/linkplay.h).
#include "linkplay.h"
#include "linkplay_settings.h"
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
#define strncasecmp _strnicmp
#else
#include <strings.h>
#endif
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
    // the room code: a visitor's is the friend's ([net] room); a host's is its own, kept across sessions so a friend can
    // save it ([net] host_room, made here the first time; a room = left from an older linkplay.ini still counts)
    if (inet && strncmp(mode, "join:", 5) && !relay[0]) {
        char hr[64];
        ini_get("host_room", hr, sizeof hr, "");
        if (hr[0]) snprintf(room, sizeof room, "%s", hr);
        else if (!room[0]) {
            LinkplaySettings st;
            linkplay_settings_load(&st);
            linkplay_new_room(st.host_room);
            linkplay_settings_save(&st);
            snprintf(room, sizeof room, "%s", st.host_room);
        }
    }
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

// ---- the F1 menu's rows (linkplay_settings.h) ----
void linkplay_settings_load(LinkplaySettings *s) {
    char mode[128], internet[16], upnp[16];
    memset(s, 0, sizeof *s);
    ini_get("mode", mode, sizeof mode, "auto");
    for (char *p = mode; *p; p++) *p = (char)tolower((unsigned char)*p);
    ini_get("internet", internet, sizeof internet, "false");
    ini_get("upnp", upnp, sizeof upnp, "true");
    ini_get("room", s->friend_room, sizeof s->friend_room, "");
    ini_get("host_room", s->host_room, sizeof s->host_room, "");
    bool off = !strcmp(mode, "off") || !strcmp(mode, "0") || !mode[0];
    s->kind = off ? LINKPLAY_OFF : truthy(internet) ? LINKPLAY_INTERNET : LINKPLAY_LAN;
    if (!strncmp(mode, "join:", 5)) snprintf(s->join, sizeof s->join, "%s", mode + 5);
    s->upnp = truthy(upnp);
}

bool linkplay_settings_save(const LinkplaySettings *s) {
    char relay[128], uid[64], lcid[32];  // (kept: no rows for them)
    ini_get("relay", relay, sizeof relay, "");
    ini_get("uid", uid, sizeof uid, "");
    ini_get("lcid", lcid, sizeof lcid, "");
    char path[1024], tmp[1040];
    snprintf(path, sizeof path, "%s/linkplay.ini", rt_data_root());
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return false;
    char join[64];
    snprintf(join, sizeof join, "%s", s->join);
    trim(join);
    fprintf(f, "; Link Play (F1 > Game > Link Play); keys in runtime/services/linkplay.h\n[net]\n");
    if (s->kind == LINKPLAY_OFF) fprintf(f, "mode = off\n");
    else if (join[0]) fprintf(f, "mode = join:%s\n", join);
    else fprintf(f, "mode = auto\n");
    fprintf(f, "internet = %s\nroom = %s\nhost_room = %s\nupnp = %s\n", s->kind == LINKPLAY_INTERNET ? "true" : "false",
            s->friend_room, s->host_room, s->upnp ? "true" : "false");
    if (relay[0]) fprintf(f, "relay = %s\n", relay);
    if (uid[0]) fprintf(f, "uid = %s\n", uid);
    if (lcid[0]) fprintf(f, "lcid = %s\n", lcid);
    bool ok = !ferror(f);
    ok = !fclose(f) && ok;
    if (!ok) { remove(tmp); return false; }
#ifdef _WIN32
    remove(path);  // (rename does not replace on Windows)
#endif
    return !rename(tmp, path);
}

void linkplay_new_room(char out[24]) {
    char norm[COOP_ROOM_LEN + 1], shown[COOP_ROOM_SHOWN];
    coop_room_new(norm);
    coop_room_format(norm, shown);
    snprintf(out, 24, "%s", shown);
}

static pthread_mutex_t g_status_mu = PTHREAD_MUTEX_INITIALIZER;
static LinkplayStatus g_status;

void linkplay_upnp_report(int upnp, int port, int error, const char *public_ip, const char *local_ip) {
    pthread_mutex_lock(&g_status_mu);
    if (upnp >= 0) g_status.upnp = upnp, g_status.port = port, g_status.error = error;  // (-1: the address only)
    if (public_ip && public_ip[0]) snprintf(g_status.public_ip, sizeof g_status.public_ip, "%s", public_ip);
    if (local_ip && local_ip[0]) snprintf(g_status.local_ip, sizeof g_status.local_ip, "%s", local_ip);
    pthread_mutex_unlock(&g_status_mu);
}

void linkplay_status(LinkplayStatus *st) {
    pthread_mutex_lock(&g_status_mu);
    *st = g_status;
    pthread_mutex_unlock(&g_status_mu);
}

// ---- invites (linkplay_settings.h): [IPv4 4][port 2][room 10][check 1] = 17 bytes, 136 bits = 28 base32 symbols ----
static const char k_b32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";  // Crockford's (no I L O U)

static int b32_val(char c) {
    c = (char)toupper((unsigned char)c);
    if (c == 'O') c = '0';
    if (c == 'I' || c == 'L') c = '1';
    const char *p = strchr(k_b32, c);
    return c && p ? (int)(p - k_b32) : -1;
}

static uint8_t invite_check(const uint8_t *b, int n) {  // (a typo or a cut-off paste: not a stranger's address)
    uint32_t h = 0x50;  // 'P': the format's tag, a later format starts from another
    for (int i = 0; i < n; i++) h = h * 31 + b[i];
    return (uint8_t)(h ^ h >> 8 ^ h >> 16);
}

bool linkplay_invite_make(const char *public_ip, int port, const char *room, char *out, size_t n) {
    unsigned a, b, c, d;
    if (!public_ip || sscanf(public_ip, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255)
        return false;
    char norm[COOP_ROOM_LEN + 1];
    if (!coop_room_normalize(room, norm)) return false;
    uint8_t by[17] = {(uint8_t)a, (uint8_t)b, (uint8_t)c, (uint8_t)d, (uint8_t)(port >> 8), (uint8_t)port};
    for (int i = 0; i < COOP_ROOM_LEN; i++) {  // 16 symbols of 5 bits into bytes 6..15
        int v = b32_val(norm[i]), bit = i * 5;
        for (int k = 4; k >= 0; k--, bit++)
            if (v >> k & 1) by[6 + bit / 8] |= (uint8_t)(0x80 >> bit % 8);
    }
    by[16] = invite_check(by, 16);
    char sym[29];
    for (int i = 0; i < 28; i++) {
        int v = 0;
        for (int k = 0; k < 5; k++) {
            int bit = i * 5 + k;
            v = v << 1 | (bit < 136 && by[bit / 8] & 0x80 >> bit % 8 ? 1 : 0);
        }
        sym[i] = k_b32[v];
    }
    sym[28] = 0;
    size_t o = (size_t)snprintf(out, n, "PKV");
    for (int i = 0; i < 28 && o + 6 < n; i += 4) o += (size_t)snprintf(out + o, n - o, "-%.4s", sym + i);
    return true;
}

bool linkplay_invite_parse(const char *code, LinkplaySettings *s) {
    if (!code) return false;
    while (*code && isspace((unsigned char)*code)) code++;
    if (!strncasecmp(code, "PKV", 3)) code += 3;
    int vals[28], nv = 0;
    for (const char *p = code; *p; p++) {
        if (*p == '-' || isspace((unsigned char)*p)) continue;
        int v = b32_val(*p);
        if (v < 0 || nv == 28) return false;
        vals[nv++] = v;
    }
    if (nv != 28) return false;
    uint8_t by[18] = {0};
    for (int i = 0; i < 28; i++)
        for (int k = 4; k >= 0; k--) {
            int bit = i * 5 + (4 - k);
            if (vals[i] >> k & 1 && bit < 136) by[bit / 8] |= (uint8_t)(0x80 >> bit % 8);
        }
    if (by[16] != invite_check(by, 16)) return false;
    int port = by[4] << 8 | by[5];
    if (!port || !by[0]) return false;
    char room[COOP_ROOM_LEN + 1], shown[COOP_ROOM_SHOWN];
    for (int i = 0; i < COOP_ROOM_LEN; i++) {
        int v = 0;
        for (int k = 0; k < 5; k++) {
            int bit = i * 5 + k;
            v = v << 1 | (by[6 + bit / 8] & 0x80 >> bit % 8 ? 1 : 0);
        }
        room[i] = k_b32[v];
    }
    room[COOP_ROOM_LEN] = 0;
    coop_room_format(room, shown);
    snprintf(s->join, sizeof s->join, "%u.%u.%u.%u:%d", by[0], by[1], by[2], by[3], port);
    snprintf(s->friend_room, sizeof s->friend_room, "%s", shown);
    return true;
}
