// ldn:u - local wireless communication (nn::ldn): Union Circle, Link Trade and Link Battle's local choices.
// Link Play on (linkplay.ini [net] mode = auto / join:..., runtime/services/linkplay.h, the default): each command is one call
// into the co-op module (third_party/pokopia-coop), which runs nn::ldn's state machine and NetworkInfo, finds other
// PokeV-Recomp players on the LAN (or through a relay) and carries the game's UDP sockets (bsd.c) to them. The structs are
// the SDK's as the IPC carries them (NetworkInfo 0x480, NetworkConfig 0x20, SecurityConfig 0x44, SecurityParameter 0x20,
// UserConfig 0x30, ScanFilter 0x60; Switchbrew "LDN services"). Violet's PiaLocal uses the private pair, CreateNetworkPrivate
// (203) / ConnectPrivate (303), and ScanPrivate (103).
// Link Play off (mode = off, or the module could not start): the minimal HLE below, as before - the
// IUserServiceCreator factory (cmd 0) and IUserLocalCommunicationService lifecycle (GetState,
// AttachStateChangeEvent, Initialize, Finalize, Initialize2) so nn::ldn::Initialize() succeeds without
// crashing on a null service pointer, while rejecting active Local Wireless operations with controlled
// module-203 LDN errors (no fake networks, lobbies, or peers).
#include <stdatomic.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "../hle.h"
#include "../ipc.h"
#include "../hle/sv_nuzlocke.h"
#include "linkplay.h"
#include "net_common.h"

enum {
    LDN_STATE_NONE = 0,
    LDN_STATE_INITIALIZED = 1,
};

// Horizon OS ErrorModule::LDN (203 = 0xCB, error prefix 2203-xxxx).
#define LDN_RESULT(desc) (203u | ((uint32_t)(desc) << 9))
#define LDN_RESULT_DISABLED LDN_RESULT(22)   // 0x2CCB: local wireless disabled / unavailable
#define LDN_RESULT_BAD_STATE LDN_RESULT(32)  // 0x40CB: operation invalid in current LDN state

typedef struct {
    uint32_t state;
    uint32_t version;
} LdnUserState;

// Single static unsignaled KEvent backing AttachStateChangeEvent (cmd 100).
// runtime/kernel.c's handle_close() clears the handle slot and decrements refs without freeing KObject;
// using a pinned static KEvent (refs initialized to 1) guarantees zero heap leaks across repeated
// Initialize/Finalize cycles, zero leaked writable handles, and zero use-after-free if the guest keeps
// readable event handles open after closing IUserLocalCommunicationService.
static KEvent g_ldn_state_event = {
    .type = KOBJ_EVENT,
    .refs = 1,
    .signaled = false,
};

// ---- Link Play on: the co-op module ----
enum { NI_SIZE = 0x480, NODES_OFF = 0x50 + 0x18, NODE_SIZE = 0x40, NODE_CONNECTED = 0x0B };
enum { NODE_CONNECT = 1, NODE_DISCONNECT = 2 };  // NodeLatestUpdate.StateChange

// GetNetworkInfoLatestUpdate's per-node flags: joins and leaves since the table the game last read (the module keeps only
// the current table)
static pthread_mutex_t g_upd_lock = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_seen[8];
static uint8_t g_latest[8];

static void upd_forget(void) {
    pthread_mutex_lock(&g_upd_lock);
    memset(g_seen, 0, sizeof g_seen);
    memset(g_latest, 0, sizeof g_latest);
    pthread_mutex_unlock(&g_upd_lock);
}

static void upd_saw(const uint8_t *ni) {
    pthread_mutex_lock(&g_upd_lock);
    for (int i = 0; i < 8; i++) {
        const uint8_t *node = ni + NODES_OFF + i * NODE_SIZE;
        uint32_t now = 0;
        if (node[NODE_CONNECTED]) memcpy(&now, node, 4);
        if (now == g_seen[i]) continue;
        if (g_seen[i]) g_latest[i] |= NODE_DISCONNECT;
        if (now) g_latest[i] |= NODE_CONNECT;
        g_seen[i] = now;
    }
    pthread_mutex_unlock(&g_upd_lock);
}

// A command that may have left the network: the node table the game saw is gone
static uint32_t upd_left(coop_node *n, uint32_t r) {
    int st = coop_ldn_state(n);
    if (st != COOP_LS_AP_CREATED && st != COOP_LS_STATION_CONNECTED) upd_forget();
    return r;
}

static void buf_put(IpcBuf *b, const void *src, uint64_t n) {
    if (b && b->addr && b->size) memcpy((void *)(uintptr_t)b->addr, src, n < b->size ? n : b->size);
}

static const char *ldn_cmd_name(uint32_t c) {
    switch (c) {
    case 102: return "Scan";
    case 103: return "ScanPrivate";
    case 200: return "OpenAccessPoint";
    case 201: return "CloseAccessPoint";
    case 202: return "CreateNetwork";
    case 203: return "CreateNetworkPrivate";
    case 204: return "DestroyNetwork";
    case 205: return "Reject";
    case 206: return "SetAdvertiseData";
    case 207: return "SetStationAcceptPolicy";
    case 208: return "AddAcceptFilterEntry";
    case 209: return "ClearAcceptFilter";
    case 300: return "OpenStation";
    case 301: return "CloseStation";
    case 302: return "Connect";
    case 303: return "ConnectPrivate";
    case 304: return "Disconnect";
    case 400: return "Initialize";
    case 401: return "Finalize";
    case 402: return "Initialize2";
    default: return NULL;
    }
}

// LARECOMP_NET_TRACE=1: what the game sends and reads (the LocalCommunicationId, node 0, the advertise data's size)
static void trace_ni(const char *what, const uint8_t *ni) {
    uint64_t lcid;
    uint32_t ip;
    uint16_t adv;
    int16_t ver;
    memcpy(&lcid, ni, 8);
    memcpy(&ip, ni + NODES_OFF, 4);
    memcpy(&ver, ni + NODES_OFF + 0x2E, 2);
    memcpy(&adv, ni + 0x50 + 0x21A, 2);
    LOG("[ldn] trace %s: lcid %016llx scene %u, ssid len %u, channel %d, nodes %u/%u, node0 ip %08x connected %u name of %zu bytes ver %d, "
        "accept %u, adv %u bytes, secmode %u\n", what, (unsigned long long)lcid, *(const uint16_t *)(ni + 10), ni[0x26], *(const int16_t *)(ni + 0x48),
        ni[0x50 + 0x17], ni[0x50 + 0x16], ip, ni[NODES_OFF + NODE_CONNECTED], strnlen((const char *)(ni + NODES_OFF + 0x0C), 32), ver, ni[0x50 + 0x12], adv,
        *(const uint16_t *)(ni + 0x50 + 0x10));
}

static void ldn_coop_handler(coop_node *n, IpcReq *req, IpcResp *resp) {
    const uint32_t cmd = req->cmd;
    uint32_t r = 0;
    if (net_trace_enabled() && (cmd == 202 || cmd == 203)) {
        const uint8_t *nc = req->data + (cmd == 202 ? 0x78 : 0x98);
        uint64_t lcid;
        memcpy(&lcid, nc, 8);
        LOG("[ldn] trace %s NetworkConfig: lcid %016llx scene %u channel %u nodemax %u ver %u; SecurityConfig mode %u passlen %u; user name of %zu bytes\n",
            ldn_cmd_name(cmd), (unsigned long long)lcid, *(const uint16_t *)(nc + 10), *(const uint16_t *)(nc + 0x10), nc[0x12],
            *(const uint16_t *)(nc + 0x14), *(const uint16_t *)req->data, *(const uint16_t *)(req->data + 2),
            strnlen((const char *)(req->data + (cmd == 202 ? 0x44 : 0x64)), 32));  // (players' names stay out of the log)
    }
    if (net_trace_enabled() && cmd == 206) {
        IpcBuf *b = in_buf(req, 0);
        LOG("[ldn] trace SetAdvertiseData %llu bytes\n", (unsigned long long)(b ? b->size : 0));
    }
    switch (cmd) {
    case 0: OUT(uint32_t, 0) = (uint32_t)coop_ldn_state(n); resp_size(resp, 4); break;  // GetState
    case 1: {  // GetNetworkInfo -> out buffer NetworkInfo
        uint8_t ni[NI_SIZE] = {0};
        if (!(r = coop_ldn_network_info(n, ni))) {
            buf_put(out_buf(req, 0), ni, sizeof ni);
            upd_saw(ni);
            if (net_trace_enabled()) trace_ni("GetNetworkInfo", ni);
        }
        break;
    }
    case 2: {  // GetIpv4Address -> u32 address, u32 netmask
        uint32_t ip = 0, mask = 0;
        r = coop_ldn_ipv4(n, &ip, &mask);
        OUT(uint32_t, 0) = ip;
        OUT(uint32_t, 4) = mask;
        resp_size(resp, 8);
        break;
    }
    case 3: OUT(int16_t, 0) = (int16_t)coop_ldn_disconnect_reason(n); resp_size(resp, 4); break;
    case 4: r = coop_ldn_security_parameter(n, resp->data); resp_size(resp, 0x20); break;
    case 5: r = coop_ldn_network_config(n, resp->data); resp_size(resp, 0x20); break;
    case 100: {  // AttachStateChangeEvent: the pinned event, signaled by the module (linkplay.c hook_state)
        uint32_t h = kernel_new_handle(&g_ldn_state_event);
        if (!h) {
            r = LDN_RESULT_DISABLED;
            break;
        }
        linkplay_set_state_event(&g_ldn_state_event);
        resp->copy_handles[resp->ncopy++] = h;
        break;
    }
    case 101: {  // GetNetworkInfoLatestUpdate -> NetworkInfo, NodeLatestUpdate[8]
        uint8_t ni[NI_SIZE] = {0};
        if ((r = coop_ldn_network_info(n, ni))) break;
        buf_put(out_buf(req, 0), ni, sizeof ni);
        upd_saw(ni);
        uint8_t up[8 * 8] = {0};
        pthread_mutex_lock(&g_upd_lock);
        for (int i = 0; i < 8; i++) up[i * 8] = g_latest[i];
        memset(g_latest, 0, sizeof g_latest);
        pthread_mutex_unlock(&g_upd_lock);
        buf_put(out_buf(req, 1), up, sizeof up);
        break;
    }
    case 102: case 103: {  // Scan / ScanPrivate(s16 channel, ScanFilter at 8) -> NetworkInfo[] buffer, s16 count
        IpcBuf *out = out_buf(req, 0);
        int cap = out ? (int)(out->size / NI_SIZE) : 0;
        if (cap > 64) cap = 64;
        uint8_t *found = calloc(cap > 0 ? (size_t)cap : 1, NI_SIZE);
        int count = 0;
        if (!found || req->data_size < 8 + 0x60) {
            free(found);
            r = COOP_LDN_INVALID_ARGUMENT;
            break;
        }
        r = coop_ldn_scan(n, found, &count, cap, req->data + 8, IN(int16_t, 0));
        if (!r && count > 0) buf_put(out, found, (uint64_t)count * NI_SIZE);
        free(found);
        LOG("[ldn] %s: %d network(s)\n", ldn_cmd_name(cmd), r ? 0 : count);
        OUT(uint32_t, 0) = r ? 0 : (uint32_t)count;
        resp_size(resp, 4);
        break;
    }
    case 104: case 105: case 106: case 403: break;  // SetWirelessControllerRestriction, SetWirelessAudioPolicy, SetProtocol, SetOperationMode
    case 200: r = coop_ldn_open_ap(n); break;
    case 201: r = upd_left(n, coop_ldn_close_ap(n)); break;
    case 202:  // CreateNetwork(SecurityConfig, UserConfig at 0x44, NetworkConfig at 0x78)
        upd_forget();
        r = coop_ldn_create_network(n, req->data + 0x78, req->data, req->data + 0x44);
        break;
    case 203:  // CreateNetworkPrivate(SecurityConfig, SecurityParameter at 0x44, UserConfig at 0x64, NetworkConfig at 0x98; the address list unused)
        upd_forget();
        r = coop_ldn_create_network_private(n, req->data + 0x98, req->data, req->data + 0x44, req->data + 0x64);
        break;
    case 204: r = upd_left(n, coop_ldn_destroy_network(n)); break;
    case 205: r = coop_ldn_reject(n, IN(uint32_t, 0)); break;
    case 206: {  // SetAdvertiseData(in buffer, at most 384 bytes)
        IpcBuf *b = in_buf(req, 0);
        uint64_t sz = b && b->addr ? b->size : 0;
        r = sz > 384 ? COOP_LDN_INVALID_ARGUMENT : coop_ldn_set_advertise(n, sz ? (const void *)(uintptr_t)b->addr : "", sz);
        break;
    }
    case 207: r = coop_ldn_set_accept_policy(n, IN(uint8_t, 0)); break;
    case 208: case 209: {  // AddAcceptFilterEntry / ClearAcceptFilter: accepted in access point states, not applied
        int st = coop_ldn_state(n);
        r = st == COOP_LS_AP || st == COOP_LS_AP_CREATED ? 0 : COOP_LDN_INVALID_STATE;
        break;
    }
    case 300: r = coop_ldn_open_station(n); break;
    case 301: r = upd_left(n, coop_ldn_close_station(n)); break;
    case 302: {  // Connect(SecurityConfig, UserConfig at 0x44, s32 version at 0x74, s32 option at 0x78; NetworkInfo in buffer)
        uint8_t ni[NI_SIZE] = {0};
        IpcBuf *b = in_buf(req, 0);
        if (b && b->addr) memcpy(ni, (const void *)(uintptr_t)b->addr, b->size < NI_SIZE ? b->size : NI_SIZE);
        upd_forget();
        r = coop_ldn_connect(n, ni, req->data, req->data + 0x44, IN(int32_t, 0x74), IN(int32_t, 0x78));
        break;
    }
    case 303:  // ConnectPrivate(SecurityConfig, SecurityParameter at 0x44, UserConfig at 0x64, s32 version at 0x94, s32 option at 0x98, NetworkConfig at 0xA0)
        upd_forget();
        r = coop_ldn_connect_private(n, req->data + 0xA0, req->data, req->data + 0x44, req->data + 0x64, IN(int32_t, 0x94), IN(int32_t, 0x98));
        break;
    case 304: r = upd_left(n, coop_ldn_disconnect(n)); break;
    case 400: case 402: r = coop_ldn_initialize(n); break;  // Initialize / Initialize2(version)
    case 401:  // Finalize
        if (coop_ldn_state(n) != COOP_LS_NONE) coop_ldn_finalize(n);
        upd_forget();
        break;
    default:
        LOG("[ldn] IUserLocalCommunicationService unhandled cmd %u (ok)\n", cmd);
    }
    // the state-changing commands are logged (the polled ones, 0..5 and 101, would flood the log)
    if (net_trace_enabled()) {  // LARECOMP_NET_TRACE=1: every command, the polled ones too
        LOG("[ldn] trace cmd %u -> 0x%x (state %d, out %u bytes", cmd, r, coop_ldn_state(n), resp->data_size);
        for (uint32_t i = 0; i < resp->data_size && i < 16; i += 4) LOG(" %08x", *(const uint32_t *)(resp->data + i));
        LOG(")\n");
    } else if (ldn_cmd_name(cmd) && cmd != 206) LOG("[ldn] %s -> 0x%x (state %d)\n", ldn_cmd_name(cmd), r, coop_ldn_state(n));
    else if (r && cmd != 206) LOG("[ldn] cmd %u -> 0x%x\n", cmd, r);
    resp->result = r;
}

static void ldn_user_on_close(Service *s) {
    if (!s || !s->state) return;
    LdnUserState *st = (LdnUserState *)s->state;
    st->state = LDN_STATE_NONE;
    free(st);
    s->state = NULL;
}

static void ldn_user_handler(Service *s, IpcReq *req, IpcResp *resp) {
    // A Nuzlocke run is played alone: no room is made or joined, as with no wireless at all. Before anything of the network's
    // is touched, so there is nothing to undo; looking for rooms and leaving one still work.
    const uint32_t c = req->cmd;
    if ((c == 200 || c == 202 || c == 203 || c == 300 || c == 302 || c == 303) && rt_sv_nuzlocke_active()) {
        LOG("[ldn] %s refused: a Nuzlocke run is on\n", ldn_cmd_name(c));
        menu_nuzlocke_alone();
        resp->result = LDN_RESULT_DISABLED;
        return;
    }
    coop_node *n = linkplay_node();
    if (n) {
        ldn_coop_handler(n, req, resp);
        return;
    }
    LdnUserState *st = (LdnUserState *)s->state;
    if (!st) {
        resp->result = LDN_RESULT_BAD_STATE;
        return;
    }

    switch (req->cmd) {
    case 0:  // GetState
        OUT(uint32_t, 0) = st->state;
        resp_size(resp, 4);
        break;
    case 100: {  // AttachStateChangeEvent (SDK aborts if result != 0 or handle == 0)
        uint32_t h = kernel_new_handle(&g_ldn_state_event);
        if (!h) {
            resp->result = LDN_RESULT_DISABLED;
            LOG("[ldn] IUserLocalCommunicationService AttachStateChangeEvent failed (no handle)\n");
            break;
        }
        resp->copy_handles[resp->ncopy++] = h;
        LOG("[ldn] IUserLocalCommunicationService AttachStateChangeEvent -> handle %x\n", h);
        break;
    }
    case 400:  // Initialize
        st->state = LDN_STATE_INITIALIZED;
        LOG("[ldn] IUserLocalCommunicationService Initialize -> state=%u\n", st->state);
        break;
    case 401:  // Finalize (Violet 4.0.0 SDK: nn::ldn::Finalize -> cmd 401)
        st->state = LDN_STATE_NONE;
        LOG("[ldn] IUserLocalCommunicationService Finalize -> state=%u\n", st->state);
        break;
    case 402: {  // Initialize2 (Violet 4.0.0 SDK: nn::ldn::Initialize -> cmd 402)
        uint32_t ver = (req->data && req->data_size >= 4) ? IN(uint32_t, 0) : 0;
        st->version = ver;
        st->state = LDN_STATE_INITIALIZED;
        LOG("[ldn] IUserLocalCommunicationService Initialize2(version=%u) -> state=%u\n", ver, st->state);
        break;
    }
    // Unsupported active Local Wireless operations: never fabricate scans, rooms, or peers.
    case 102:  // Scan
    case 103:  // ScanPrivate
    case 200:  // OpenAccessPoint
    case 202:  // CreateNetwork
    case 203:  // CreateNetworkPrivate
    case 300:  // OpenStation
    case 302:  // Connect
    case 303:  // ConnectPrivate
        resp->result = LDN_RESULT_DISABLED;
        LOG("[ldn] IUserLocalCommunicationService cmd %u unsupported -> 0x%x (disabled)\n", req->cmd, resp->result);
        break;
    // Operations invalid when no AccessPoint / Station session is active.
    case 1:    // GetNetworkInfo
    case 2:    // GetIpv4Address
    case 3:    // GetDisconnectReason
    case 4:    // GetSecurityParameter
    case 5:    // GetNetworkConfig
    case 101:  // GetNetworkInfoLatestUpdate
    case 201:  // CloseAccessPoint
    case 204:  // DestroyNetwork
    case 301:  // CloseStation
    case 304:  // Disconnect
        resp->result = LDN_RESULT_BAD_STATE;
        {   // (the game asks ~80 times a second while it isn't in a session: over half of a log. The first few, then each doubling)
            static _Atomic uint32_t asked[512];
            uint32_t k = ++asked[req->cmd & 511];
            if (k <= 3 || !(k & (k - 1)))
                LOG("[ldn] IUserLocalCommunicationService cmd %u -> 0x%x (bad state=%u), time %u\n", req->cmd, resp->result, st->state, k);
        }
        break;
    default:  // Includes unhandled cmds such as 104/105 (not imported by Violet 4.0.0)
        resp->result = LDN_RESULT_DISABLED;
        LOG("[ldn] IUserLocalCommunicationService unhandled cmd %u -> 0x%x\n", req->cmd, resp->result);
        break;
    }
}

SERVICE("ldn:u", ldn_u_handler) {
    (void)s;
    if (req->cmd == 0) {  // CreateUserLocalCommunicationService
        LdnUserState *st = calloc(1, sizeof *st);
        if (!st) {
            resp->result = LDN_RESULT_DISABLED;
            return;
        }
        Service *child = service_new("IUserLocalCommunicationService", ldn_user_handler, st);
        if (!child) {
            free(st);
            resp->result = LDN_RESULT_DISABLED;
            return;
        }
        child->on_close = ldn_user_on_close;
        ipc_return_object(resp, child);
        LOG("[ldn] ldn:u CreateUserLocalCommunicationService -> ok\n");
        return;
    }
    resp->result = LDN_RESULT_DISABLED;
    LOG("[ldn] ldn:u unhandled cmd %u -> 0x%x\n", req->cmd, resp->result);
}
