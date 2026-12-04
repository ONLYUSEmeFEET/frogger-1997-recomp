/*
 * Native Windows 11 Winsock2 TCP/IP Lockstep Engine & UDP LAN Discovery
 * for Frogger (1997) Network Race & Multi-Monitor Multi-Instance Multiplayer.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "net_tcp.h"
#include "win32_config.h"
#include "ui_overlay.h"
#include <SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int  PsyX_GetMonitorCount(void);
extern void PsyX_SetWindowMode(int monitor_idx, int x, int y, int w, int h, int display_mode);
extern int  FroggerWin32_GetLogicHz(void);
extern const char* FroggerWin32_GetCliIniPath(void);
extern int  FroggerWin32_HasCliDiscOverride(void);
extern int  FroggerWin32_HasCliPcDiscOverride(void);
extern int  FroggerWin32_HasCliIniOverride(void);
extern int  FroggerWin32_GetLocalFrogSlot(void);
extern void FroggerWin32_SetAutoTileSuppressSave(int suppress);

/* Wire protocol constants */
#define NET_MAGIC            0x46524737u /* "FRG7" */
#define NET_BEACON_MAGIC     0x46524742u /* "FRGB" */
#define NET_PROTO_VER        3u
#define NET_APPEARANCE_WIRE  36
#define NET_HEADER_SIZE      12
#define NET_MAX_PAYLOAD      256
#define NET_RECV_BUF_SIZE    2048
#define NET_SEND_BUF_SIZE    4096
#define NET_INPUT_RING       64
#define NET_INPUT_DELAY      2
#define NET_STALL_WARN_MS    500
#define NET_STALL_DROP_MS    8000
#define NET_CONNECT_TMO_MS   5000
#define NET_MASK_START       0x0008u /* MR_IPPSX_START stripped from lockstep bundles */

typedef enum {
    PKT_HELLO        = 1,
    PKT_LOBBY_STATE  = 2,
    PKT_CLIENT_READY = 3,
    PKT_START_MATCH  = 4,
    PKT_INPUT_FRAME  = 5,
    PKT_TICK_BUNDLE  = 6,
    PKT_LEAVE        = 7,
    PKT_PING         = 8,
    PKT_PONG         = 9
} NetPktType;

/* Verified Retail + Restored Race arenas (SELECT.C:529-630, LIBRARY.C) */
static const int s_arena_ids[FROGGER_NET_ARENA_COUNT] = { 29, 53, 17, 59, 23, 5, 11, 41, 47 };
static const char* s_arena_names[FROGGER_NET_ARENA_COUNT] = {
    "RETRO MP (ORIGINAL)",
    "SUBURBIA MP",
    "FOREST MP",
    "VOLCANO MP",
    "JUNGLE MP",
    "CAVES MP",
    "DESERT MP",
    "SWAMP MP",
    "SKY MP"
};

int FroggerNet_GetArenaMapId(int arena_idx) {
    if (arena_idx < 0 || arena_idx >= FROGGER_NET_ARENA_COUNT) return 29;
    return s_arena_ids[arena_idx];
}

int FroggerNet_IsValidArenaMapId(int map_id) {
    for (int i = 0; i < FROGGER_NET_ARENA_COUNT; i++) {
        if (s_arena_ids[i] == map_id) return 1;
    }
    return 0;
}

const char* FroggerNet_GetArenaName(int map_id) {
    for (int i = 0; i < FROGGER_NET_ARENA_COUNT; i++) {
        if (s_arena_ids[i] == map_id) return s_arena_names[i];
    }
    return "RETRO MP (ORIGINAL)";
}

/* Framed non-blocking TCP peer connection */
typedef struct {
    SOCKET   sock;
    uint8_t  recv_buf[NET_RECV_BUF_SIZE];
    int      recv_len;
    uint8_t  send_buf[NET_SEND_BUF_SIZE];
    int      send_len;
    int      handshake_done;
    uint64_t last_ping_sent_ms;
    int      rtt_ms;
} NetPeer;

typedef struct {
    uint32_t tick;
    uint8_t  valid;
    uint16_t buttons[FROGGER_NET_MAX_PLAYERS];
    uint32_t hash_tick;
    uint32_t hash_val;
} NetBundleEntry;

typedef struct {
    uint32_t tick;
    uint8_t  valid_mask; /* bit p = slot p input received */
    uint16_t buttons[FROGGER_NET_MAX_PLAYERS];
} HostCollectEntry;

typedef struct {
    uint32_t tick;
    uint8_t  valid;
    uint32_t hash;
} HashRingEntry;

/* Global state */
static int             s_wsa_inited      = 0;
static FroggerNetState s_state           = NET_STATE_IDLE;
static int             s_is_host         = 0;
static int             s_local_slot      = 0;
static int             s_num_players     = 1;
static int             s_listen_port     = FROGGER_NET_DEFAULT_PORT;
static int             s_selected_map_id = 29;

static int             s_match_map_id       = 29;
static int             s_match_logic_hz     = 30;
static int             s_match_content_mode = 0;
static uint32_t        s_match_seed         = 1;
static int             s_input_delay        = NET_INPUT_DELAY;
static int             s_match_start_pending = 0;

static SOCKET          s_listen_sock     = INVALID_SOCKET;
static NetPeer         s_host_clients[FROGGER_NET_MAX_PLAYERS]; /* indices 1..3 used */
static NetPeer         s_client_peer;                           /* used by Client */
static FroggerNetSlot  s_slots[FROGGER_NET_MAX_PLAYERS];
static FroggerFrogCustomCfg s_local_appearance;

/* UDP Discovery sockets & table */
static SOCKET            s_beacon_sock   = INVALID_SOCKET;
static SOCKET            s_disc_sock     = INVALID_SOCKET;
static uint64_t          s_last_beacon_ms = 0;
static FroggerNetLanHost s_lan_hosts[FROGGER_NET_MAX_LAN_HOSTS];
static int               s_lan_host_count = 0;

/* Lockstep ring buffers */
static uint32_t         s_cur_tick            = 0;
static uint32_t         s_host_broadcast_tick = 0;
static uint32_t         s_submitted_tick      = 0;
static int              s_submitted_any       = 0;
static NetBundleEntry   s_bundle_ring[NET_INPUT_RING];
static HostCollectEntry s_host_collect[NET_INPUT_RING];
static HashRingEntry    s_local_hashes[NET_INPUT_RING];
static HashRingEntry    s_remote_hashes[NET_INPUT_RING];
static uint32_t         s_last_completed_hash_tick = 0;
static uint32_t         s_last_completed_hash_val  = 0;
static int              s_desync_count        = 0;
static int              s_is_stalled          = 0;
static int              s_first_step_done     = 0;
static uint64_t         s_last_bundle_ms      = 0;
static uint64_t         s_connect_start_ms    = 0;
static uint64_t         s_last_lobby_bcast_ms = 0;
static char             s_last_error[96]      = { 0 };

/* CLI auto-boot config */
static int  s_cli_mode             = 0; /* 0 = none, 1 = host, 2 = join */
static int  s_cli_port             = FROGGER_NET_DEFAULT_PORT;
static int  s_cli_expected_players = 2;
static int  s_cli_auto_start       = 0;
static char s_cli_join_ip[64]      = "127.0.0.1";

/* ============================================================================
 * Utilities & Little-Endian Byte-by-Byte Serialization
 * ============================================================================ */

static uint64_t now_ms(void) {
    return (uint64_t)SDL_GetTicks();
}

static void put_u16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static void put_u32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static uint16_t get_u16(const uint8_t* p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void pack_appearance(uint8_t dst[NET_APPEARANCE_WIRE], const FroggerFrogCustomCfg* src) {
    FroggerFrogCustomCfg a;
    if (src) {
        a = *src;
        FrogCustom_SanitizeCfg(&a);
    } else {
        FrogCustom_SetDefaultCfg(&a);
    }
    memset(dst, 0, NET_APPEARANCE_WIRE);
    dst[0] = a.rgb_enabled & (FROG_CUSTOM_FLAG_PRIMARY_RGB | FROG_CUSTOM_FLAG_STRIPE_RGB | FROG_CUSTOM_FLAG_FEET_RGB);
    dst[1] = a.r;
    dst[2] = a.g;
    dst[3] = a.b;
    dst[4] = a.model_id;
    dst[5] = a.stripe_r;
    dst[6] = a.stripe_g;
    dst[7] = a.stripe_b;
    dst[8] = a.feet_r;
    dst[9] = a.feet_g;
    dst[10] = a.feet_b;
    dst[11] = 0;
    memcpy(dst + 12, a.mod_name, FROG_CUSTOM_MOD_NAME_LEN);
}

static void unpack_appearance(const uint8_t src[NET_APPEARANCE_WIRE], FroggerFrogCustomCfg* dst) {
    if (!dst) return;
    memset(dst, 0, sizeof(*dst));
    dst->rgb_enabled = src[0] & (FROG_CUSTOM_FLAG_PRIMARY_RGB | FROG_CUSTOM_FLAG_STRIPE_RGB | FROG_CUSTOM_FLAG_FEET_RGB);
    dst->r           = src[1];
    dst->g           = src[2];
    dst->b           = src[3];
    dst->model_id    = src[4];
    dst->stripe_r    = src[5];
    dst->stripe_g    = src[6];
    dst->stripe_b    = src[7];
    dst->feet_r      = src[8];
    dst->feet_g      = src[9];
    dst->feet_b      = src[10];
    memcpy(dst->mod_name, src + 12, FROG_CUSTOM_MOD_NAME_LEN);
    dst->mod_name[FROG_CUSTOM_MOD_NAME_LEN - 1] = '\0';
    FrogCustom_SanitizeCfg(dst);
}

static void sanitize_name(const char* src, char dst[FROGGER_NET_NAME_LEN]) {
    int j = 0;
    if (src) {
        for (int i = 0; src[i] && j < FROGGER_NET_NAME_LEN - 1; i++) {
            unsigned char c = (unsigned char)src[i];
            if (isalnum(c) || c == '_' || c == '-') {
                dst[j++] = (char)toupper(c);
            }
        }
    }
    if (j == 0) {
        strcpy(dst, "PLAYER");
    } else {
        dst[j] = '\0';
    }
}

static void set_nonblocking_nodelay(SOCKET s) {
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    BOOL nd = TRUE;
    setsockopt(s, IPPROTO_TCP, TCP_NODELAY, (const char*)&nd, sizeof(nd));
}

static void peer_reset(NetPeer* peer) {
    if (peer->sock != INVALID_SOCKET) {
        closesocket(peer->sock);
        peer->sock = INVALID_SOCKET;
    }
    peer->recv_len          = 0;
    peer->send_len          = 0;
    peer->handshake_done    = 0;
    peer->last_ping_sent_ms = 0;
    peer->rtt_ms            = 0;
}

static int peer_queue_packet(NetPeer* peer, uint8_t type, uint32_t tick,
                             const uint8_t* payload, uint16_t len) {
    if (peer->sock == INVALID_SOCKET) return 0;
    if (len > NET_MAX_PAYLOAD) return 0;
    int total = NET_HEADER_SIZE + (int)len;
    if (peer->send_len + total > NET_SEND_BUF_SIZE) {
        /* Overflow -> caller closes this peer cleanly */
        return 0;
    }
    uint8_t* dst = peer->send_buf + peer->send_len;
    put_u32(dst + 0, NET_MAGIC);
    dst[4] = (uint8_t)NET_PROTO_VER;
    dst[5] = type;
    put_u16(dst + 6, len);
    put_u32(dst + 8, tick);
    if (len > 0 && payload) {
        memcpy(dst + NET_HEADER_SIZE, payload, len);
    }
    peer->send_len += total;
    return 1;
}

static int peer_flush_send(NetPeer* peer) {
    if (peer->sock == INVALID_SOCKET || peer->send_len <= 0) return 1;
    while (peer->send_len > 0) {
        int sent = send(peer->sock, (const char*)peer->send_buf, peer->send_len, 0);
        if (sent > 0) {
            if (sent < peer->send_len) {
                memmove(peer->send_buf, peer->send_buf + sent, (size_t)(peer->send_len - sent));
            }
            peer->send_len -= sent;
        } else if (sent == 0) {
            return 0;
        } else {
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) return 1;
            return 0;
        }
    }
    return 1;
}

/* Returns 1 on OK (or buffer full awaiting pop), 0 on disconnect/error */
static int peer_recv_bytes(NetPeer* peer) {
    if (peer->sock == INVALID_SOCKET) return 0;
    for (;;) {
        int space = NET_RECV_BUF_SIZE - peer->recv_len;
        if (space <= 0) return 1; /* buffer full: let caller pop framed packets before reading more */
        int n = recv(peer->sock, (char*)(peer->recv_buf + peer->recv_len), space, 0);
        if (n > 0) {
            peer->recv_len += n;
        } else if (n == 0) {
            return 0; /* graceful TCP EOF */
        } else {
            int err = WSAGetLastError();
            if (err == WSAEWOULDBLOCK) return 1;
            return 0;
        }
    }
}

/* Pops one framed packet from peer->recv_buf. Returns 1 if packet popped, 0 if incomplete, -1 on invalid framing */
static int peer_pop_packet(NetPeer* peer, uint8_t* out_type, uint32_t* out_tick,
                           uint8_t out_payload[NET_MAX_PAYLOAD], uint16_t* out_len) {
    if (peer->recv_len < NET_HEADER_SIZE) return 0;
    uint32_t magic = get_u32(peer->recv_buf + 0);
    uint8_t  ver   = peer->recv_buf[4];
    uint8_t  type  = peer->recv_buf[5];
    uint16_t len   = get_u16(peer->recv_buf + 6);
    uint32_t tick  = get_u32(peer->recv_buf + 8);
    if (magic != NET_MAGIC || ver != NET_PROTO_VER || len > NET_MAX_PAYLOAD) {
        return -1;
    }
    int total = NET_HEADER_SIZE + (int)len;
    if (peer->recv_len < total) return 0;
    if (len > 0) {
        memcpy(out_payload, peer->recv_buf + NET_HEADER_SIZE, len);
    }
    int rem = peer->recv_len - total;
    if (rem > 0) {
        memmove(peer->recv_buf, peer->recv_buf + total, (size_t)rem);
    }
    peer->recv_len = rem;
    *out_type = type;
    *out_tick = tick;
    *out_len  = len;
    return 1;
}

static void close_all_sockets(void) {
    if (s_listen_sock != INVALID_SOCKET) {
        closesocket(s_listen_sock);
        s_listen_sock = INVALID_SOCKET;
    }
    if (s_beacon_sock != INVALID_SOCKET) {
        closesocket(s_beacon_sock);
        s_beacon_sock = INVALID_SOCKET;
    }
    for (int i = 0; i < FROGGER_NET_MAX_PLAYERS; i++) {
        peer_reset(&s_host_clients[i]);
    }
    peer_reset(&s_client_peer);
}

static void reset_lockstep_rings(void) {
    memset(s_bundle_ring, 0, sizeof(s_bundle_ring));
    memset(s_host_collect, 0, sizeof(s_host_collect));
    memset(s_local_hashes, 0, sizeof(s_local_hashes));
    memset(s_remote_hashes, 0, sizeof(s_remote_hashes));
    s_cur_tick                 = 0;
    s_host_broadcast_tick      = 0;
    s_submitted_tick           = 0;
    s_submitted_any            = 0;
    s_last_completed_hash_tick = 0;
    s_last_completed_hash_val  = 0;
    s_desync_count             = 0;
    s_is_stalled               = 0;
    s_first_step_done          = 0;
    s_last_bundle_ms           = now_ms();

    /* Pre-seed ticks 0..input_delay-1 with neutral 0 buttons so tick 0 runs immediately */
    for (int t = 0; t < s_input_delay; t++) {
        NetBundleEntry* b = &s_bundle_ring[t % NET_INPUT_RING];
        b->tick  = (uint32_t)t;
        b->valid = 1;
        memset(b->buttons, 0, sizeof(b->buttons));
        b->hash_tick = 0;
        b->hash_val  = 0;
    }
    s_host_broadcast_tick = (uint32_t)s_input_delay;
}

static void check_causal_hash(uint32_t htick, uint32_t hval) {
    if (htick == 0 || hval == 0) return;
    HashRingEntry* re = &s_remote_hashes[htick % NET_INPUT_RING];
    /* Avoid duplicate desync counts when the same tick's hash is resent across 30 ticks */
    if (re->valid && re->tick == htick && re->hash == hval) return;
    re->tick  = htick;
    re->valid = 1;
    re->hash  = hval;

    HashRingEntry* le = &s_local_hashes[htick % NET_INPUT_RING];
    if (le->valid && le->tick == htick && le->hash != hval) {
        s_desync_count++;
        printf("[FroggerNet] DESYNC DETECTED at tick %u: local=0x%08X remote=0x%08X (total=%d)\n",
               htick, le->hash, hval, s_desync_count);
        fflush(stdout);
    }
}

void FroggerNet_RecordLocalHash(uint32_t completed_tick, uint32_t state_hash) {
    if (s_state != NET_STATE_IN_GAME) return;
    if (completed_tick == 0 || (completed_tick % 30u) != 0) return;
    if (state_hash == 0) state_hash = 1u; /* reserve 0 for "no hash" */

    HashRingEntry* le = &s_local_hashes[completed_tick % NET_INPUT_RING];
    le->tick  = completed_tick;
    le->valid = 1;
    le->hash  = state_hash;
    s_last_completed_hash_tick = completed_tick;
    s_last_completed_hash_val  = state_hash;

    HashRingEntry* re = &s_remote_hashes[completed_tick % NET_INPUT_RING];
    if (re->valid && re->tick == completed_tick && re->hash != state_hash) {
        s_desync_count++;
        printf("[FroggerNet] DESYNC DETECTED at tick %u: local=0x%08X remote=0x%08X (total=%d)\n",
               completed_tick, state_hash, re->hash, s_desync_count);
        fflush(stdout);
    }
}

/* ============================================================================
 * Lifecycle & Discovery
 * ============================================================================ */

void FroggerNet_Init(void) {
    if (s_wsa_inited) return;
    for (int i = 0; i < FROGGER_NET_MAX_PLAYERS; i++) {
        s_host_clients[i].sock = INVALID_SOCKET;
    }
    s_client_peer.sock = INVALID_SOCKET;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) == 0) {
        s_wsa_inited = 1;
    } else {
        snprintf(s_last_error, sizeof(s_last_error), "WINSOCK INIT FAILED");
    }
}

void FroggerNet_Shutdown(void) {
    FroggerNet_LeaveMatch();
    FroggerNet_StopDiscovery();
    if (s_wsa_inited) {
        s_wsa_inited = 0;
        WSACleanup();
    }
}

void FroggerNet_StartDiscovery(void) {
    if (!s_wsa_inited) FroggerNet_Init();
    if (s_disc_sock != INVALID_SOCKET) return;
    s_lan_host_count = 0;

    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) return;
    BOOL reuse = TRUE;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((u_short)FROGGER_NET_DISCOVERY_PORT);
    if (bind(s, (struct sockaddr*)&addr, sizeof(addr)) != 0) {
        closesocket(s);
        return;
    }
    s_disc_sock = s;
}

void FroggerNet_StopDiscovery(void) {
    if (s_disc_sock != INVALID_SOCKET) {
        closesocket(s_disc_sock);
        s_disc_sock = INVALID_SOCKET;
    }
    s_lan_host_count = 0;
}

static void pump_discovery_recv(void) {
    uint64_t t = now_ms();
    if (s_disc_sock != INVALID_SOCKET) {
        for (;;) {
            uint8_t buf[64];
            struct sockaddr_in from;
            int from_len = sizeof(from);
            int n = recvfrom(s_disc_sock, (char*)buf, sizeof(buf), 0,
                             (struct sockaddr*)&from, &from_len);
            if (n < 0) break;
            if (n < 26) continue;
            if (get_u32(buf) != NET_BEACON_MAGIC) continue;
            int port    = (int)get_u16(buf + 4);
            int players = (int)buf[6];
            int map_id  = (int)buf[7];
            char raw_name[FROGGER_NET_NAME_LEN];
            char hname[FROGGER_NET_NAME_LEN];
            memcpy(raw_name, buf + 8, FROGGER_NET_NAME_LEN);
            raw_name[FROGGER_NET_NAME_LEN - 1] = '\0';
            sanitize_name(raw_name, hname);

            char ip_str[40];
            strncpy(ip_str, inet_ntoa(from.sin_addr), sizeof(ip_str) - 1);
            ip_str[sizeof(ip_str) - 1] = '\0';

            int idx = -1;
            for (int i = 0; i < s_lan_host_count; i++) {
                if (strcmp(s_lan_hosts[i].ip, ip_str) == 0 && s_lan_hosts[i].port == port) {
                    idx = i;
                    break;
                }
            }
            if (idx < 0) {
                if (s_lan_host_count < FROGGER_NET_MAX_LAN_HOSTS) {
                    idx = s_lan_host_count++;
                } else {
                    continue;
                }
            }
            strncpy(s_lan_hosts[idx].ip, ip_str, sizeof(s_lan_hosts[idx].ip) - 1);
            s_lan_hosts[idx].ip[sizeof(s_lan_hosts[idx].ip) - 1] = '\0';
            s_lan_hosts[idx].port         = port;
            s_lan_hosts[idx].players      = players;
            s_lan_hosts[idx].map_id       = map_id;
            strncpy(s_lan_hosts[idx].host_name, hname, FROGGER_NET_NAME_LEN - 1);
            s_lan_hosts[idx].host_name[FROGGER_NET_NAME_LEN - 1] = '\0';
            s_lan_hosts[idx].last_seen_ms = t;
        }
    }
    /* Expire stale hosts > 4000ms */
    int dst = 0;
    for (int i = 0; i < s_lan_host_count; i++) {
        if (t - s_lan_hosts[i].last_seen_ms <= 4000u) {
            if (dst != i) s_lan_hosts[dst] = s_lan_hosts[i];
            dst++;
        }
    }
    s_lan_host_count = dst;
}

int FroggerNet_GetLanHosts(FroggerNetLanHost* out_list, int max_out) {
    pump_discovery_recv();
    int n = s_lan_host_count < max_out ? s_lan_host_count : max_out;
    if (out_list && n > 0) {
        memcpy(out_list, s_lan_hosts, (size_t)n * sizeof(FroggerNetLanHost));
    }
    return n;
}

static void send_host_udp_beacon(void) {
    if (s_beacon_sock == INVALID_SOCKET || s_state != NET_STATE_HOST_LOBBY) return;
    uint64_t t = now_ms();
    if (t - s_last_beacon_ms < 1000u) return;
    s_last_beacon_ms = t;

    uint8_t buf[26];
    memset(buf, 0, sizeof(buf));
    put_u32(buf + 0, NET_BEACON_MAGIC);
    put_u16(buf + 4, (uint16_t)s_listen_port);
    buf[6] = (uint8_t)s_num_players;
    buf[7] = (uint8_t)s_selected_map_id;
    memcpy(buf + 8, s_slots[0].name, FROGGER_NET_NAME_LEN);

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port   = htons((u_short)FROGGER_NET_DISCOVERY_PORT);

    dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    sendto(s_beacon_sock, (const char*)buf, sizeof(buf), 0, (struct sockaddr*)&dst, sizeof(dst));

    dst.sin_addr.s_addr = inet_addr("127.0.0.1");
    sendto(s_beacon_sock, (const char*)buf, sizeof(buf), 0, (struct sockaddr*)&dst, sizeof(dst));
}

/* ============================================================================
 * Host / Client Packet Builders & Handlers
 * ============================================================================ */

static void host_recount_players(void) {
    int cnt = 0;
    for (int i = 0; i < FROGGER_NET_MAX_PLAYERS; i++) {
        if (s_slots[i].occupied) cnt++;
    }
    s_num_players = cnt > 0 ? cnt : 1;
}

static void host_broadcast_lobby_state(void) {
    if (!s_is_host || s_state != NET_STATE_HOST_LOBBY) return;
    host_recount_players();
    uint8_t pay[6 + FROGGER_NET_MAX_PLAYERS * (20 + NET_APPEARANCE_WIRE)];
    for (int target = 1; target < FROGGER_NET_MAX_PLAYERS; target++) {
        if (!s_slots[target].occupied || s_host_clients[target].sock == INVALID_SOCKET) continue;
        memset(pay, 0, sizeof(pay));
        pay[0] = (uint8_t)target;
        pay[1] = (uint8_t)s_num_players;
        pay[2] = (uint8_t)s_selected_map_id;
        pay[3] = (uint8_t)FroggerWin32_GetLogicHz();
        pay[4] = (uint8_t)(g_frogger_cfg.content_mode ? 1 : 0);
        pay[5] = 0;
        for (int s = 0; s < FROGGER_NET_MAX_PLAYERS; s++) {
            uint8_t* p = pay + 6 + s * (20 + NET_APPEARANCE_WIRE);
            p[0] = (uint8_t)(s_slots[s].occupied ? 1 : 0);
            p[1] = (uint8_t)(s_slots[s].ready ? 1 : 0);
            p[2] = (uint8_t)(s_slots[s].frog_skin & 3);
            p[3] = (uint8_t)(s_slots[s].rtt_ms > 255 ? 255 : s_slots[s].rtt_ms);
            memcpy(p + 4, s_slots[s].name, FROGGER_NET_NAME_LEN);
            pack_appearance(p + 20, &s_slots[s].appearance);
        }
        if (!peer_queue_packet(&s_host_clients[target], PKT_LOBBY_STATE, 0, pay, (uint16_t)sizeof(pay))) {
            peer_reset(&s_host_clients[target]);
            memset(&s_slots[target], 0, sizeof(s_slots[target]));
        } else {
            peer_flush_send(&s_host_clients[target]);
        }
    }
    s_last_lobby_bcast_ms = now_ms();
}

static void host_drop_client(int slot, int is_in_game) {
    if (slot < 1 || slot >= FROGGER_NET_MAX_PLAYERS) return;
    peer_reset(&s_host_clients[slot]);
    memset(&s_slots[slot], 0, sizeof(s_slots[slot]));
    host_recount_players();

    if (is_in_game) {
        /* Fan out PKT_LEAVE to all remaining clients so nobody hangs 8s */
        for (int i = 1; i < FROGGER_NET_MAX_PLAYERS; i++) {
            if (s_host_clients[i].sock != INVALID_SOCKET) {
                peer_queue_packet(&s_host_clients[i], PKT_LEAVE, s_cur_tick, NULL, 0);
                peer_flush_send(&s_host_clients[i]);
                peer_reset(&s_host_clients[i]);
            }
        }
        close_all_sockets();
        snprintf(s_last_error, sizeof(s_last_error), "PLAYER %d DISCONNECTED", slot + 1);
        s_state = NET_STATE_DISCONNECTED;
    } else {
        host_broadcast_lobby_state();
    }
}

int FroggerNet_StartHost(int port, const char* player_name, int initial_map_id) {
    FroggerNet_LeaveMatch();
    if (!s_wsa_inited) FroggerNet_Init();
    if (!s_wsa_inited) return 0;

    if (port < 1024 || port > 65535) port = FROGGER_NET_DEFAULT_PORT;
    if (!FroggerNet_IsValidArenaMapId(initial_map_id)) initial_map_id = 29;

    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (ls == INVALID_SOCKET) {
        snprintf(s_last_error, sizeof(s_last_error), "SOCKET CREATE FAILED");
        return 0;
    }
    BOOL reuse = TRUE;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, (const char*)&reuse, sizeof(reuse));
    set_nonblocking_nodelay(ls);

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port        = htons((u_short)port);
    if (bind(ls, (struct sockaddr*)&addr, sizeof(addr)) != 0 || listen(ls, 4) != 0) {
        closesocket(ls);
        snprintf(s_last_error, sizeof(s_last_error), "TCP PORT %d IN USE", port);
        return 0;
    }

    s_listen_sock = ls;
    s_listen_port = port;
    s_beacon_sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s_beacon_sock != INVALID_SOCKET) {
        BOOL bc = TRUE;
        setsockopt(s_beacon_sock, SOL_SOCKET, SO_BROADCAST, (const char*)&bc, sizeof(bc));
        u_long nb = 1;
        ioctlsocket(s_beacon_sock, FIONBIO, &nb);
    }

    memset(s_slots, 0, sizeof(s_slots));
    for (int i = 0; i < FROGGER_NET_MAX_PLAYERS; i++) {
        FrogCustom_SetDefaultCfg(&s_slots[i].appearance);
    }
    {
        int local_cfg_slot = FroggerWin32_GetLocalFrogSlot();
        s_local_appearance = g_frogger_cfg.frog_custom[local_cfg_slot];
        FrogCustom_SanitizeCfg(&s_local_appearance);
    }
    s_slots[0].occupied   = 1;
    s_slots[0].ready      = 1;
    s_slots[0].frog_skin  = 0;
    s_slots[0].rtt_ms     = 0;
    s_slots[0].appearance = s_local_appearance;
    sanitize_name(player_name ? player_name : g_frogger_cfg.net_player_name, s_slots[0].name);

    s_is_host             = 1;
    s_local_slot          = 0;
    s_num_players         = 1;
    s_selected_map_id     = initial_map_id;
    s_match_start_pending = 0;
    s_last_error[0]       = '\0';
    s_last_beacon_ms      = 0;
    s_state               = NET_STATE_HOST_LOBBY;

    printf("[FroggerNet] Hosting TCP/IP Race on port %d (map=%d, host=%s)\n",
           port, initial_map_id, s_slots[0].name);
    fflush(stdout);
    return 1;
}

int FroggerNet_StartJoin(const char* ip, int port, const char* player_name) {
    FroggerNet_LeaveMatch();
    if (!s_wsa_inited) FroggerNet_Init();
    if (!s_wsa_inited) return 0;

    if (!ip || !ip[0]) ip = "127.0.0.1";
    if (port < 1024 || port > 65535) port = FROGGER_NET_DEFAULT_PORT;

    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%d", port);
    if (getaddrinfo(ip, port_str, &hints, &res) != 0 || !res) {
        snprintf(s_last_error, sizeof(s_last_error), "INVALID ADDRESS: %s", ip);
        s_state = NET_STATE_DISCONNECTED;
        return 0;
    }

    SOCKET s = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (s == INVALID_SOCKET) {
        freeaddrinfo(res);
        snprintf(s_last_error, sizeof(s_last_error), "SOCKET CREATE FAILED");
        s_state = NET_STATE_DISCONNECTED;
        return 0;
    }
    set_nonblocking_nodelay(s);

    int rc = connect(s, res->ai_addr, (int)res->ai_addrlen);
    freeaddrinfo(res);
    if (rc != 0) {
        int err = WSAGetLastError();
        if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS) {
            closesocket(s);
            snprintf(s_last_error, sizeof(s_last_error), "CONNECT FAILED (%d)", err);
            s_state = NET_STATE_DISCONNECTED;
            return 0;
        }
    }

    peer_reset(&s_client_peer);
    s_client_peer.sock = s;
    memset(s_slots, 0, sizeof(s_slots));
    for (int i = 0; i < FROGGER_NET_MAX_PLAYERS; i++) {
        FrogCustom_SetDefaultCfg(&s_slots[i].appearance);
    }
    {
        int local_cfg_slot = FroggerWin32_GetLocalFrogSlot();
        s_local_appearance = g_frogger_cfg.frog_custom[local_cfg_slot];
        FrogCustom_SanitizeCfg(&s_local_appearance);
    }
    sanitize_name(player_name ? player_name : g_frogger_cfg.net_player_name, s_slots[0].name);
    s_slots[0].frog_skin  = 1;
    s_slots[0].ready      = 1;
    s_slots[0].appearance = s_local_appearance;

    s_is_host             = 0;
    s_local_slot          = 1;
    s_num_players         = 1;
    s_listen_port         = port;
    s_match_start_pending = 0;
    s_last_error[0]       = '\0';
    s_connect_start_ms    = now_ms();
    s_state               = NET_STATE_CLIENT_CONNECTING;

    printf("[FroggerNet] Connecting to %s:%d as %s...\n", ip, port, s_slots[0].name);
    fflush(stdout);
    return 1;
}

void FroggerNet_LeaveMatch(void) {
    if (s_state == NET_STATE_HOST_LOBBY ||
        s_state == NET_STATE_CLIENT_LOBBY ||
        s_state == NET_STATE_IN_GAME) {
        if (s_is_host) {
            for (int i = 1; i < FROGGER_NET_MAX_PLAYERS; i++) {
                if (s_host_clients[i].sock != INVALID_SOCKET) {
                    peer_queue_packet(&s_host_clients[i], PKT_LEAVE, s_cur_tick, NULL, 0);
                    peer_flush_send(&s_host_clients[i]);
                }
            }
        } else if (s_client_peer.sock != INVALID_SOCKET) {
            peer_queue_packet(&s_client_peer, PKT_LEAVE, s_cur_tick, NULL, 0);
            peer_flush_send(&s_client_peer);
        }
    }
    close_all_sockets();
    s_state               = NET_STATE_IDLE;
    s_is_host             = 0;
    s_local_slot          = 0;
    s_num_players         = 1;
    s_match_start_pending = 0;
    s_is_stalled          = 0;
}

void FroggerNet_HostSetMap(int map_id) {
    if (!s_is_host || s_state != NET_STATE_HOST_LOBBY) return;
    if (!FroggerNet_IsValidArenaMapId(map_id)) return;
    s_selected_map_id = map_id;
    host_broadcast_lobby_state();
}

void FroggerNet_SetLocalSkin(int skin) {
    skin &= 3;
    if (s_is_host && s_state == NET_STATE_HOST_LOBBY) {
        s_slots[0].frog_skin = skin;
        host_broadcast_lobby_state();
    } else if (!s_is_host && s_state == NET_STATE_CLIENT_LOBBY) {
        if (s_local_slot >= 0 && s_local_slot < FROGGER_NET_MAX_PLAYERS) {
            s_slots[s_local_slot].frog_skin = skin;
            uint8_t pay[2 + NET_APPEARANCE_WIRE];
            pay[0] = (uint8_t)(s_slots[s_local_slot].ready ? 1 : 0);
            pay[1] = (uint8_t)skin;
            pack_appearance(pay + 2, &s_local_appearance);
            peer_queue_packet(&s_client_peer, PKT_CLIENT_READY, 0, pay, (uint16_t)sizeof(pay));
            peer_flush_send(&s_client_peer);
        }
    }
}

void FroggerNet_SetLocalAppearance(const FroggerFrogCustomCfg* appearance) {
    if (!appearance) return;
    s_local_appearance = *appearance;
    FrogCustom_SanitizeCfg(&s_local_appearance);
    if (s_is_host && s_state == NET_STATE_HOST_LOBBY) {
        s_slots[0].appearance = s_local_appearance;
        host_broadcast_lobby_state();
    } else if (!s_is_host && s_state == NET_STATE_CLIENT_LOBBY) {
        if (s_local_slot >= 0 && s_local_slot < FROGGER_NET_MAX_PLAYERS) {
            s_slots[s_local_slot].appearance = s_local_appearance;
            uint8_t pay[2 + NET_APPEARANCE_WIRE];
            pay[0] = (uint8_t)(s_slots[s_local_slot].ready ? 1 : 0);
            pay[1] = (uint8_t)(s_slots[s_local_slot].frog_skin & 3);
            pack_appearance(pay + 2, &s_local_appearance);
            peer_queue_packet(&s_client_peer, PKT_CLIENT_READY, 0, pay, (uint16_t)sizeof(pay));
            peer_flush_send(&s_client_peer);
        }
    }
}

void FroggerNet_ToggleLocalReady(void) {
    if (!s_is_host && s_state == NET_STATE_CLIENT_LOBBY &&
        s_local_slot >= 1 && s_local_slot < FROGGER_NET_MAX_PLAYERS) {
        s_slots[s_local_slot].ready = !s_slots[s_local_slot].ready;
        uint8_t pay[2 + NET_APPEARANCE_WIRE];
        pay[0] = (uint8_t)(s_slots[s_local_slot].ready ? 1 : 0);
        pay[1] = (uint8_t)(s_slots[s_local_slot].frog_skin & 3);
        pack_appearance(pay + 2, &s_local_appearance);
        peer_queue_packet(&s_client_peer, PKT_CLIENT_READY, 0, pay, (uint16_t)sizeof(pay));
        peer_flush_send(&s_client_peer);
    }
}

int FroggerNet_HostStartMatch(void) {
    if (!s_is_host || s_state != NET_STATE_HOST_LOBBY) return 0;
    host_recount_players();
    if (s_num_players < 2) return 0;

    /* Compact occupied slots into contiguous 0..num_players-1 */
    FroggerNetSlot compact[FROGGER_NET_MAX_PLAYERS];
    NetPeer        compact_peers[FROGGER_NET_MAX_PLAYERS];
    memset(compact, 0, sizeof(compact));
    memset(compact_peers, 0, sizeof(compact_peers));
    for (int i = 0; i < FROGGER_NET_MAX_PLAYERS; i++) compact_peers[i].sock = INVALID_SOCKET;

    int dst = 0;
    for (int i = 0; i < FROGGER_NET_MAX_PLAYERS; i++) {
        if (s_slots[i].occupied) {
            compact[dst] = s_slots[i];
            if (i > 0) {
                compact_peers[dst] = s_host_clients[i];
                s_host_clients[i].sock = INVALID_SOCKET;
            }
            dst++;
        }
    }
    memcpy(s_slots, compact, sizeof(s_slots));
    for (int i = 1; i < FROGGER_NET_MAX_PLAYERS; i++) {
        s_host_clients[i] = compact_peers[i];
    }
    s_num_players = dst;

    s_match_map_id       = s_selected_map_id;
    s_match_logic_hz     = FroggerWin32_GetLogicHz();
    s_match_content_mode = g_frogger_cfg.content_mode ? 1 : 0;
    s_match_seed         = (uint32_t)(SDL_GetPerformanceCounter() ^ 0x5A17F23Du);
    if (s_match_seed == 0) s_match_seed = 0x19971997u;
    s_input_delay        = NET_INPUT_DELAY;

    /* Close listen & beacon sockets once match starts */
    if (s_listen_sock != INVALID_SOCKET) { closesocket(s_listen_sock); s_listen_sock = INVALID_SOCKET; }
    if (s_beacon_sock != INVALID_SOCKET) { closesocket(s_beacon_sock); s_beacon_sock = INVALID_SOCKET; }

    /* Send PKT_START_MATCH to each client with its compacted slot_id & atomic appearances */
    uint8_t pay[10 + FROGGER_NET_MAX_PLAYERS * (17 + NET_APPEARANCE_WIRE)];
    for (int c = 1; c < s_num_players; c++) {
        memset(pay, 0, sizeof(pay));
        pay[0] = (uint8_t)c;
        pay[1] = (uint8_t)s_num_players;
        pay[2] = (uint8_t)s_match_map_id;
        pay[3] = (uint8_t)s_match_logic_hz;
        pay[4] = (uint8_t)s_match_content_mode;
        pay[5] = (uint8_t)s_input_delay;
        put_u32(pay + 6, s_match_seed);
        for (int s = 0; s < FROGGER_NET_MAX_PLAYERS; s++) {
            uint8_t* p = pay + 10 + s * (17 + NET_APPEARANCE_WIRE);
            p[0] = (uint8_t)(s_slots[s].frog_skin & 3);
            memcpy(p + 1, s_slots[s].name, FROGGER_NET_NAME_LEN);
            pack_appearance(p + 17, &s_slots[s].appearance);
        }
        peer_queue_packet(&s_host_clients[c], PKT_START_MATCH, 0, pay, (uint16_t)sizeof(pay));
        peer_flush_send(&s_host_clients[c]);
    }

    reset_lockstep_rings();
    s_state               = NET_STATE_IN_GAME;
    s_match_start_pending = 1;
    printf("[FroggerNet] Host starting match: players=%d map=%d hz=%d seed=0x%08X\n",
           s_num_players, s_match_map_id, s_match_logic_hz, s_match_seed);
    fflush(stdout);
    return 1;
}

int FroggerNet_ConsumeMatchStart(void) {
    int r = s_match_start_pending;
    s_match_start_pending = 0;
    return r;
}

void FroggerNet_RefreshStallClock(void) {
    s_last_bundle_ms  = now_ms();
    s_is_stalled      = 0;
    s_first_step_done = 0;
}

/* ============================================================================
 * Lobby Pumping
 * ============================================================================ */

static void host_pump_lobby(void) {
    send_host_udp_beacon();

    /* Accept incoming clients */
    if (s_listen_sock != INVALID_SOCKET) {
        for (;;) {
            struct sockaddr_in caddr;
            int clen = sizeof(caddr);
            SOCKET cs = accept(s_listen_sock, (struct sockaddr*)&caddr, &clen);
            if (cs == INVALID_SOCKET) break;
            set_nonblocking_nodelay(cs);

            int free_slot = -1;
            for (int i = 1; i < FROGGER_NET_MAX_PLAYERS; i++) {
                if (!s_slots[i].occupied) {
                    free_slot = i;
                    break;
                }
            }
            if (free_slot < 0) {
                closesocket(cs);
                continue;
            }
            peer_reset(&s_host_clients[free_slot]);
            s_host_clients[free_slot].sock = cs;
            memset(&s_slots[free_slot], 0, sizeof(s_slots[free_slot]));
            FrogCustom_SetDefaultCfg(&s_slots[free_slot].appearance);
            s_slots[free_slot].occupied  = 1;
            s_slots[free_slot].ready     = 1;
            s_slots[free_slot].frog_skin = free_slot;
            snprintf(s_slots[free_slot].name, FROGGER_NET_NAME_LEN, "PLAYER%d", free_slot + 1);
            host_recount_players();
            host_broadcast_lobby_state();
        }
    }

    uint64_t t = now_ms();
    for (int i = 1; i < FROGGER_NET_MAX_PLAYERS; i++) {
        NetPeer* peer = &s_host_clients[i];
        if (peer->sock == INVALID_SOCKET) continue;
        if (!peer_flush_send(peer) || !peer_recv_bytes(peer)) {
            host_drop_client(i, 0);
            continue;
        }
        uint8_t  type;
        uint32_t tick;
        uint16_t len;
        uint8_t  pay[NET_MAX_PAYLOAD];
        int pop;
        while ((pop = peer_pop_packet(peer, &type, &tick, pay, &len)) > 0) {
            if (type == PKT_HELLO && len >= (uint16_t)(18 + NET_APPEARANCE_WIRE)) {
                char nm[FROGGER_NET_NAME_LEN];
                memcpy(nm, pay + 2, FROGGER_NET_NAME_LEN);
                nm[FROGGER_NET_NAME_LEN - 1] = '\0';
                sanitize_name(nm, s_slots[i].name);
                s_slots[i].frog_skin = pay[1] & 3;
                unpack_appearance(pay + 18, &s_slots[i].appearance);
                s_slots[i].ready     = 1;
                peer->handshake_done = 1;
                host_broadcast_lobby_state();
            } else if (type == PKT_CLIENT_READY && len >= (uint16_t)(2 + NET_APPEARANCE_WIRE)) {
                s_slots[i].ready     = pay[0] ? 1 : 0;
                s_slots[i].frog_skin = pay[1] & 3;
                unpack_appearance(pay + 2, &s_slots[i].appearance);
                host_broadcast_lobby_state();
            } else if (type == PKT_LEAVE) {
                host_drop_client(i, 0);
                break;
            } else if (type == PKT_PONG && len >= 4) {
                uint32_t sent_ms = get_u32(pay);
                int rtt = (int)((uint32_t)t - sent_ms);
                if (rtt < 0) rtt = 0;
                if (rtt > 999) rtt = 999;
                peer->rtt_ms = rtt;
                s_slots[i].rtt_ms = rtt;
            }
        }
        if (pop < 0) {
            host_drop_client(i, 0);
            continue;
        }
        if (peer->sock != INVALID_SOCKET && (t - peer->last_ping_sent_ms >= 1000u)) {
            uint8_t pbuf[4];
            put_u32(pbuf, (uint32_t)t);
            peer_queue_packet(peer, PKT_PING, 0, pbuf, 4);
            peer_flush_send(peer);
            peer->last_ping_sent_ms = t;
        }
    }

    if (t - s_last_lobby_bcast_ms >= 1000u) {
        host_broadcast_lobby_state();
    }

    /* CLI --auto-start trigger once expected players connect */
    if (s_cli_auto_start && s_state == NET_STATE_HOST_LOBBY && s_num_players >= s_cli_expected_players) {
        int all_handshook = 1;
        for (int i = 1; i < FROGGER_NET_MAX_PLAYERS; i++) {
            if (s_slots[i].occupied && !s_host_clients[i].handshake_done) {
                all_handshook = 0;
                break;
            }
        }
        if (all_handshook) {
            FroggerNet_HostStartMatch();
        }
    }
}

static void client_pump_lobby(void) {
    uint64_t t = now_ms();
    if (s_state == NET_STATE_CLIENT_CONNECTING) {
        if (s_client_peer.sock == INVALID_SOCKET) {
            s_state = NET_STATE_DISCONNECTED;
            return;
        }
        fd_set wfds, efds;
        FD_ZERO(&wfds);
        FD_ZERO(&efds);
        FD_SET(s_client_peer.sock, &wfds);
        FD_SET(s_client_peer.sock, &efds);
        struct timeval tv = { 0, 0 };
        int sel = select(0, NULL, &wfds, &efds, &tv);
        if (sel > 0) {
            int so_err = 0;
            int optlen = sizeof(so_err);
            getsockopt(s_client_peer.sock, SOL_SOCKET, SO_ERROR, (char*)&so_err, &optlen);
            if (FD_ISSET(s_client_peer.sock, &efds) || so_err != 0) {
                peer_reset(&s_client_peer);
                snprintf(s_last_error, sizeof(s_last_error), "CONNECTION REFUSED");
                s_state = NET_STATE_DISCONNECTED;
                return;
            }
            if (FD_ISSET(s_client_peer.sock, &wfds)) {
                /* Connected! Send PKT_HELLO with synced appearance */
                uint8_t pay[18 + NET_APPEARANCE_WIRE];
                memset(pay, 0, sizeof(pay));
                pay[0] = (uint8_t)NET_PROTO_VER;
                pay[1] = (uint8_t)(s_slots[0].frog_skin & 3);
                memcpy(pay + 2, s_slots[0].name, FROGGER_NET_NAME_LEN);
                pack_appearance(pay + 18, &s_local_appearance);
                peer_queue_packet(&s_client_peer, PKT_HELLO, 0, pay, (uint16_t)sizeof(pay));
                peer_flush_send(&s_client_peer);
                s_state = NET_STATE_CLIENT_LOBBY;
                printf("[FroggerNet] Connected to host; waiting in lobby.\n");
                fflush(stdout);
            }
        } else if (t - s_connect_start_ms > NET_CONNECT_TMO_MS) {
            peer_reset(&s_client_peer);
            snprintf(s_last_error, sizeof(s_last_error), "CONNECTION TIMED OUT");
            s_state = NET_STATE_DISCONNECTED;
        }
        return;
    }

    if (s_state != NET_STATE_CLIENT_LOBBY) return;
    if (!peer_flush_send(&s_client_peer) || !peer_recv_bytes(&s_client_peer)) {
        peer_reset(&s_client_peer);
        snprintf(s_last_error, sizeof(s_last_error), "HOST CLOSED LOBBY");
        s_state = NET_STATE_DISCONNECTED;
        return;
    }

    uint8_t  type;
    uint32_t tick;
    uint16_t len;
    uint8_t  pay[NET_MAX_PAYLOAD];
    int pop;
    while ((pop = peer_pop_packet(&s_client_peer, &type, &tick, pay, &len)) > 0) {
        if (type == PKT_LOBBY_STATE && len >= (uint16_t)(6 + FROGGER_NET_MAX_PLAYERS * (20 + NET_APPEARANCE_WIRE))) {
            s_local_slot      = (int)pay[0];
            if (s_local_slot < 0 || s_local_slot >= FROGGER_NET_MAX_PLAYERS) s_local_slot = 1;
            s_num_players     = (int)pay[1];
            if (s_num_players < 1) s_num_players = 1;
            if (s_num_players > FROGGER_NET_MAX_PLAYERS) s_num_players = FROGGER_NET_MAX_PLAYERS;
            s_selected_map_id = FroggerNet_IsValidArenaMapId((int)pay[2]) ? (int)pay[2] : 29;
            for (int s = 0; s < FROGGER_NET_MAX_PLAYERS; s++) {
                const uint8_t* p = pay + 6 + s * (20 + NET_APPEARANCE_WIRE);
                s_slots[s].occupied  = p[0] ? 1 : 0;
                s_slots[s].ready     = p[1] ? 1 : 0;
                s_slots[s].frog_skin = p[2] & 3;
                s_slots[s].rtt_ms    = (int)p[3];
                memcpy(s_slots[s].name, p + 4, FROGGER_NET_NAME_LEN);
                s_slots[s].name[FROGGER_NET_NAME_LEN - 1] = '\0';
                unpack_appearance(p + 20, &s_slots[s].appearance);
            }
            s_client_peer.rtt_ms = s_slots[s_local_slot].rtt_ms;
        } else if (type == PKT_START_MATCH && len >= (uint16_t)(10 + FROGGER_NET_MAX_PLAYERS * (17 + NET_APPEARANCE_WIRE))) {
            s_local_slot = (int)pay[0];
            if (s_local_slot < 0 || s_local_slot >= FROGGER_NET_MAX_PLAYERS) s_local_slot = 1;
            s_num_players = (int)pay[1];
            if (s_num_players < 2) s_num_players = 2;
            if (s_num_players > FROGGER_NET_MAX_PLAYERS) s_num_players = FROGGER_NET_MAX_PLAYERS;
            s_match_map_id       = FroggerNet_IsValidArenaMapId((int)pay[2]) ? (int)pay[2] : 29;
            s_match_logic_hz     = (pay[3] == 25) ? 25 : 30;
            s_match_content_mode = pay[4] ? 1 : 0;
            s_input_delay        = (pay[5] >= 1 && pay[5] <= 8) ? (int)pay[5] : NET_INPUT_DELAY;
            s_match_seed         = get_u32(pay + 6);
            for (int s = 0; s < FROGGER_NET_MAX_PLAYERS; s++) {
                const uint8_t* p = pay + 10 + s * (17 + NET_APPEARANCE_WIRE);
                s_slots[s].occupied  = (s < s_num_players) ? 1 : 0;
                s_slots[s].frog_skin = p[0] & 3;
                memcpy(s_slots[s].name, p + 1, FROGGER_NET_NAME_LEN);
                s_slots[s].name[FROGGER_NET_NAME_LEN - 1] = '\0';
                unpack_appearance(p + 17, &s_slots[s].appearance);
            }
            reset_lockstep_rings();
            s_state               = NET_STATE_IN_GAME;
            s_match_start_pending = 1;
            printf("[FroggerNet] Client match start: slot=%d players=%d map=%d hz=%d seed=0x%08X\n",
                   s_local_slot, s_num_players, s_match_map_id, s_match_logic_hz, s_match_seed);
            fflush(stdout);
            return;
        } else if (type == PKT_PING && len >= 4) {
            peer_queue_packet(&s_client_peer, PKT_PONG, 0, pay, 4);
            peer_flush_send(&s_client_peer);
        } else if (type == PKT_LEAVE) {
            peer_reset(&s_client_peer);
            snprintf(s_last_error, sizeof(s_last_error), "HOST CLOSED LOBBY");
            s_state = NET_STATE_DISCONNECTED;
            return;
        }
    }
    if (pop < 0) {
        peer_reset(&s_client_peer);
        snprintf(s_last_error, sizeof(s_last_error), "PROTOCOL ERROR");
        s_state = NET_STATE_DISCONNECTED;
    }
}

void FroggerNet_PumpLobby(void) {
    if (s_state == NET_STATE_HOST_LOBBY) {
        host_pump_lobby();
    } else if (s_state == NET_STATE_CLIENT_CONNECTING || s_state == NET_STATE_CLIENT_LOBBY) {
        client_pump_lobby();
    }
}

/* ============================================================================
 * In-Game Deterministic Lockstep
 * ============================================================================ */

static void host_try_broadcast_bundles(void) {
    uint8_t full_mask = (uint8_t)((1u << s_num_players) - 1u);
    while (s_host_broadcast_tick < s_cur_tick + NET_INPUT_RING) {
        HostCollectEntry* ce = &s_host_collect[s_host_broadcast_tick % NET_INPUT_RING];
        if (ce->tick != s_host_broadcast_tick || (ce->valid_mask & full_mask) != full_mask) {
            break;
        }
        uint32_t t_bcast = s_host_broadcast_tick;
        NetBundleEntry* b = &s_bundle_ring[t_bcast % NET_INPUT_RING];
        b->tick      = t_bcast;
        b->valid     = 1;
        b->hash_tick = s_last_completed_hash_tick;
        b->hash_val  = s_last_completed_hash_val;
        memcpy(b->buttons, ce->buttons, sizeof(b->buttons));

        uint8_t pay[17];
        for (int p = 0; p < FROGGER_NET_MAX_PLAYERS; p++) {
            put_u16(pay + p * 2, ce->buttons[p]);
        }
        put_u32(pay + 8, s_last_completed_hash_tick);
        put_u32(pay + 12, s_last_completed_hash_val);
        pay[16] = 0;

        for (int c = 1; c < s_num_players; c++) {
            if (!peer_queue_packet(&s_host_clients[c], PKT_TICK_BUNDLE, t_bcast, pay, 17) ||
                !peer_flush_send(&s_host_clients[c])) {
                host_drop_client(c, 1);
                return;
            }
        }
        ce->valid_mask = 0;
        s_host_broadcast_tick++;
    }
}

static void pump_in_game_sockets(int wait_ms) {
    if (s_state != NET_STATE_IN_GAME) return;

    if (wait_ms > 0) {
        fd_set rfds;
        FD_ZERO(&rfds);
        int any = 0;
        if (s_is_host) {
            for (int c = 1; c < s_num_players; c++) {
                if (s_host_clients[c].sock != INVALID_SOCKET) {
                    FD_SET(s_host_clients[c].sock, &rfds);
                    any = 1;
                }
            }
        } else if (s_client_peer.sock != INVALID_SOCKET) {
            FD_SET(s_client_peer.sock, &rfds);
            any = 1;
        }
        if (any) {
            struct timeval tv;
            tv.tv_sec  = 0;
            tv.tv_usec = wait_ms * 1000;
            select(0, &rfds, NULL, NULL, &tv);
        }
    }

    uint64_t t = now_ms();
    if (s_is_host) {
        for (int c = 1; c < s_num_players; c++) {
            NetPeer* peer = &s_host_clients[c];
            if (peer->sock == INVALID_SOCKET) {
                host_drop_client(c, 1);
                return;
            }
            if (!peer_flush_send(peer) || !peer_recv_bytes(peer)) {
                host_drop_client(c, 1);
                return;
            }
            uint8_t  type;
            uint32_t tick;
            uint16_t len;
            uint8_t  pay[NET_MAX_PAYLOAD];
            int pop;
            while ((pop = peer_pop_packet(peer, &type, &tick, pay, &len)) > 0) {
                if (type == PKT_INPUT_FRAME && len >= 10) {
                    uint16_t raw   = get_u16(pay + 0) & (uint16_t)(~NET_MASK_START);
                    uint32_t htick = get_u32(pay + 2);
                    uint32_t hval  = get_u32(pay + 6);
                    check_causal_hash(htick, hval);
                    if (tick >= s_host_broadcast_tick && tick < s_cur_tick + NET_INPUT_RING) {
                        HostCollectEntry* ce = &s_host_collect[tick % NET_INPUT_RING];
                        if (ce->tick != tick) {
                            ce->tick       = tick;
                            ce->valid_mask = 0;
                            memset(ce->buttons, 0, sizeof(ce->buttons));
                        }
                        ce->buttons[c] = raw;
                        ce->valid_mask |= (uint8_t)(1u << c);
                    }
                } else if (type == PKT_PONG && len >= 4) {
                    uint32_t sent_ms = get_u32(pay);
                    int rtt = (int)((uint32_t)t - sent_ms);
                    if (rtt < 0) rtt = 0;
                    if (rtt > 999) rtt = 999;
                    peer->rtt_ms = rtt;
                    s_slots[c].rtt_ms = rtt;
                } else if (type == PKT_LEAVE) {
                    host_drop_client(c, 1);
                    return;
                }
            }
            if (pop < 0) {
                host_drop_client(c, 1);
                return;
            }
            if (t - peer->last_ping_sent_ms >= 1000u) {
                uint8_t pbuf[4];
                put_u32(pbuf, (uint32_t)t);
                peer_queue_packet(peer, PKT_PING, s_cur_tick, pbuf, 4);
                peer_flush_send(peer);
                peer->last_ping_sent_ms = t;
            }
        }
        host_try_broadcast_bundles();
    } else {
        if (s_client_peer.sock == INVALID_SOCKET ||
            !peer_flush_send(&s_client_peer) ||
            !peer_recv_bytes(&s_client_peer)) {
            peer_reset(&s_client_peer);
            snprintf(s_last_error, sizeof(s_last_error), "CONNECTION TO HOST LOST");
            s_state = NET_STATE_DISCONNECTED;
            return;
        }
        uint8_t  type;
        uint32_t tick;
        uint16_t len;
        uint8_t  pay[NET_MAX_PAYLOAD];
        int pop;
        while ((pop = peer_pop_packet(&s_client_peer, &type, &tick, pay, &len)) > 0) {
            if (type == PKT_TICK_BUNDLE && len >= 17) {
                uint32_t htick = get_u32(pay + 8);
                uint32_t hval  = get_u32(pay + 12);
                check_causal_hash(htick, hval);
                if (tick >= s_cur_tick && tick < s_cur_tick + NET_INPUT_RING) {
                    NetBundleEntry* b = &s_bundle_ring[tick % NET_INPUT_RING];
                    b->tick      = tick;
                    b->valid     = 1;
                    b->hash_tick = htick;
                    b->hash_val  = hval;
                    for (int p = 0; p < FROGGER_NET_MAX_PLAYERS; p++) {
                        b->buttons[p] = get_u16(pay + p * 2) & (uint16_t)(~NET_MASK_START);
                    }
                }
            } else if (type == PKT_PING && len >= 4) {
                peer_queue_packet(&s_client_peer, PKT_PONG, s_cur_tick, pay, 4);
                peer_flush_send(&s_client_peer);
            } else if (type == PKT_LEAVE) {
                peer_reset(&s_client_peer);
                snprintf(s_last_error, sizeof(s_last_error), "HOST ENDED NETWORK MATCH");
                s_state = NET_STATE_DISCONNECTED;
                return;
            }
        }
        if (pop < 0) {
            peer_reset(&s_client_peer);
            snprintf(s_last_error, sizeof(s_last_error), "PROTOCOL ERROR");
            s_state = NET_STATE_DISCONNECTED;
        }
    }
}

int FroggerNet_NeedsLocalInput(void) {
    if (s_state != NET_STATE_IN_GAME) return 0;
    uint32_t target_tick = s_cur_tick + (uint32_t)s_input_delay;
    return (!s_submitted_any || target_tick > s_submitted_tick) ? 1 : 0;
}

int FroggerNet_StepLockstep(uint16_t local_raw, uint16_t out_raw[FROGGER_NET_MAX_PLAYERS]) {
    if (s_state != NET_STATE_IN_GAME) return -1;

    uint64_t t = now_ms();
    if (!s_first_step_done) {
        s_first_step_done = 1;
        s_last_bundle_ms  = t;
    }

    uint16_t clean_raw = local_raw & (uint16_t)(~NET_MASK_START);
    uint32_t target_tick = s_cur_tick + (uint32_t)s_input_delay;

    /* Submit local input once for target_tick */
    if (!s_submitted_any || target_tick > s_submitted_tick) {
        s_submitted_any  = 1;
        s_submitted_tick = target_tick;
        if (s_is_host) {
            HostCollectEntry* ce = &s_host_collect[target_tick % NET_INPUT_RING];
            if (ce->tick != target_tick) {
                ce->tick       = target_tick;
                ce->valid_mask = 0;
                memset(ce->buttons, 0, sizeof(ce->buttons));
            }
            ce->buttons[0] = clean_raw;
            ce->valid_mask |= 1u;
        } else {
            uint8_t pay[10];
            put_u16(pay + 0, clean_raw);
            put_u32(pay + 2, s_last_completed_hash_tick);
            put_u32(pay + 6, s_last_completed_hash_val);
            if (!peer_queue_packet(&s_client_peer, PKT_INPUT_FRAME, target_tick, pay, 10) ||
                !peer_flush_send(&s_client_peer)) {
                peer_reset(&s_client_peer);
                snprintf(s_last_error, sizeof(s_last_error), "SEND FAILED - DISCONNECTED");
                s_state = NET_STATE_DISCONNECTED;
                return -1;
            }
        }
    }

    pump_in_game_sockets(0);
    if (s_state != NET_STATE_IN_GAME) return -1;

    NetBundleEntry* b = &s_bundle_ring[s_cur_tick % NET_INPUT_RING];
    if (!(b->valid && b->tick == s_cur_tick)) {
        /* Brief bounded 4ms select wait to absorb tiny jitter without dropping a render frame */
        pump_in_game_sockets(4);
        if (s_state != NET_STATE_IN_GAME) return -1;
        b = &s_bundle_ring[s_cur_tick % NET_INPUT_RING];
    }

    if (b->valid && b->tick == s_cur_tick) {
        for (int p = 0; p < FROGGER_NET_MAX_PLAYERS; p++) {
            out_raw[p] = b->buttons[p];
        }
        b->valid         = 0;
        s_cur_tick++;
        s_last_bundle_ms = now_ms();
        s_is_stalled     = 0;
        return 1;
    }

    uint64_t stall_ms = now_ms() - s_last_bundle_ms;
    s_is_stalled = (stall_ms >= NET_STALL_WARN_MS) ? 1 : 0;
    if (stall_ms >= NET_STALL_DROP_MS) {
        if (s_is_host) {
            for (int c = 1; c < FROGGER_NET_MAX_PLAYERS; c++) {
                if (s_host_clients[c].sock != INVALID_SOCKET) {
                    peer_queue_packet(&s_host_clients[c], PKT_LEAVE, s_cur_tick, NULL, 0);
                    peer_flush_send(&s_host_clients[c]);
                }
            }
            close_all_sockets();
            s_state = NET_STATE_DISCONNECTED;
        } else {
            peer_reset(&s_client_peer);
            s_state = NET_STATE_DISCONNECTED;
        }
        snprintf(s_last_error, sizeof(s_last_error), "NETWORK TIMEOUT");
        return -1;
    }
    return 0;
}

/* ============================================================================
 * Queries & Local IPv4 Hint
 * ============================================================================ */

FroggerNetState FroggerNet_GetState(void)           { return s_state; }
int             FroggerNet_IsActive(void)           { return s_state == NET_STATE_IN_GAME ? 1 : 0; }
int             FroggerNet_IsHost(void)             { return s_is_host; }
int             FroggerNet_GetLocalSlot(void)       { return s_local_slot; }
int             FroggerNet_GetPlayerCount(void)     { return s_num_players; }
int             FroggerNet_GetListenPort(void)      { return s_listen_port; }
int             FroggerNet_GetSelectedMapId(void)   { return s_selected_map_id; }
int             FroggerNet_GetMatchMapId(void)      { return s_match_map_id; }
int             FroggerNet_GetMatchLogicHz(void)    { return s_match_logic_hz; }
int             FroggerNet_GetMatchContentMode(void){ return s_match_content_mode; }
uint32_t        FroggerNet_GetMatchSeed(void)       { return s_match_seed; }
uint32_t        FroggerNet_GetCurrentTick(void)     { return s_cur_tick; }
int             FroggerNet_GetDesyncCount(void)     { return s_desync_count; }
int             FroggerNet_IsStalled(void)          { return s_is_stalled; }
const char*     FroggerNet_GetLastError(void)       { return s_last_error; }

int FroggerNet_GetRttMs(void) {
    if (!s_is_host) return s_client_peer.rtt_ms;
    int max_rtt = 0;
    for (int i = 1; i < FROGGER_NET_MAX_PLAYERS; i++) {
        if (s_slots[i].occupied && s_slots[i].rtt_ms > max_rtt) {
            max_rtt = s_slots[i].rtt_ms;
        }
    }
    return max_rtt;
}

int FroggerNet_GetSlot(int slot, FroggerNetSlot* out_slot) {
    if (slot < 0 || slot >= FROGGER_NET_MAX_PLAYERS) return 0;
    if (out_slot) *out_slot = s_slots[slot];
    return s_slots[slot].occupied;
}

int FroggerNet_GetSlotSkin(int slot) {
    if (slot < 0 || slot >= FROGGER_NET_MAX_PLAYERS) return 0;
    return s_slots[slot].frog_skin & 3;
}

int FroggerNet_GetSlotAppearance(int slot, FroggerFrogCustomCfg* out_appearance) {
    if (slot < 0 || slot >= FROGGER_NET_MAX_PLAYERS || !s_slots[slot].occupied) {
        if (out_appearance) FrogCustom_SetDefaultCfg(out_appearance);
        return 0;
    }
    if (out_appearance) {
        *out_appearance = s_slots[slot].appearance;
        FrogCustom_SanitizeCfg(out_appearance);
    }
    return 1;
}

const char* FroggerNet_GetSlotName(int slot) {
    if (slot < 0 || slot >= FROGGER_NET_MAX_PLAYERS) return "PLAYER";
    return s_slots[slot].name[0] ? s_slots[slot].name : "PLAYER";
}

void FroggerNet_GetLocalIPv4Hint(char* out, int out_sz) {
    if (!out || out_sz <= 0) return;
    strncpy(out, "127.0.0.1", (size_t)out_sz - 1);
    out[out_sz - 1] = '\0';
    if (!s_wsa_inited) return;

    char host[128];
    if (gethostname(host, sizeof(host)) != 0) return;
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family   = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res) return;
    for (struct addrinfo* cur = res; cur; cur = cur->ai_next) {
        struct sockaddr_in* sin = (struct sockaddr_in*)cur->ai_addr;
        const char* s = inet_ntoa(sin->sin_addr);
        if (s && strncmp(s, "127.", 4) != 0) {
            strncpy(out, s, (size_t)out_sz - 1);
            out[out_sz - 1] = '\0';
            break;
        }
    }
    freeaddrinfo(res);
}

/* ============================================================================
 * Single-PC Multi-Monitor / Custom Side-by-Side 2nd Instance Launcher
 * target_mode: 0 = Auto (Monitor 2 borderless if >=2 monitors, else single-monitor tiled)
 *              1 = Target Monitor Borderless Fullscreen
 *              2 = Side-by-Side 640x480 Tiled Windows on Target Monitor
 * ============================================================================ */

int FroggerNet_LaunchSecondInstance(int target_mode, int target_monitor, int pad_idx,
                                    const char* second_name, int mute_bgm) {
    char exe_path[MAX_PATH];
    DWORD nlen = GetModuleFileNameA(NULL, exe_path, MAX_PATH);
    if (nlen == 0 || nlen >= MAX_PATH) {
        UI_ShowToast("FAILED TO RESOLVE EXE PATH", 2.5);
        return 0;
    }

    int mon_count = PsyX_GetMonitorCount();
    if (mon_count < 1) mon_count = 1;

    int mon = target_monitor;
    int disp_mode = 0; /* 0 = windowed, 1 = borderless */
    int pos_x = 0, pos_y = 0, win_w = 640, win_h = 480;
    int use_pos = 0;

    if (target_mode == 0) {
        if (mon_count >= 2) {
            mon       = (g_frogger_cfg.display_monitor == 0) ? 1 : 0;
            disp_mode = 1; /* Borderless Fullscreen on 2nd monitor */
        } else {
            /* Single-monitor side-by-side tiling */
            SDL_Rect usable = { 0, 0, 1280, 720 };
            if (SDL_GetDisplayUsableBounds(0, &usable) != 0) {
                usable.x = 0; usable.y = 0; usable.w = 1280; usable.h = 720;
            }
            int half_w = usable.w / 2;
            int top_pad = 36;
            int tile_h  = usable.h - top_pad - 8;
            if (half_w < 480) half_w = 480;
            if (tile_h < 360) tile_h = 360;
            /* Tile Host on left half cleanly without overwriting saved frogger.ini dimensions */
            FroggerWin32_SetAutoTileSuppressSave(1);
            PsyX_SetWindowMode(0, usable.x, usable.y + top_pad, half_w, tile_h, 0);
            mon       = 0;
            disp_mode = 0;
            use_pos   = 1;
            pos_x     = usable.x + half_w;
            pos_y     = usable.y + top_pad;
            win_w     = half_w;
            win_h     = tile_h;
        }
    } else if (target_mode == 1) {
        if (mon < 0) mon = 0;
        if (mon >= mon_count) mon = mon_count - 1;
        disp_mode = 1;
    } else {
        if (mon < 0) mon = 0;
        if (mon >= mon_count) mon = mon_count - 1;
        SDL_Rect usable = { 0, 0, 1280, 720 };
        if (SDL_GetDisplayUsableBounds(mon, &usable) != 0) {
            usable.x = 0; usable.y = 0; usable.w = 1280; usable.h = 720;
        }
        disp_mode = 0;
        use_pos   = 1;
        win_w     = 640;
        win_h     = 480;
        pos_x     = usable.x + 680;
        pos_y     = usable.y + 60;
        if (pos_x + win_w > usable.x + usable.w) pos_x = usable.x + (usable.w - win_w);
        if (pos_x < usable.x) pos_x = usable.x;
    }

    char clean_name[FROGGER_NET_NAME_LEN];
    sanitize_name(second_name ? second_name : "PLAYER2", clean_name);

    char cmdline[2048];
    size_t pos = 0;
    int trunc = 0;
    #define APPEND_CMD(...) do { \
        if (!trunc) { \
            size_t rem_ = sizeof(cmdline) - pos; \
            int n_ = snprintf(cmdline + pos, rem_, __VA_ARGS__); \
            if (n_ < 0 || (size_t)n_ >= rem_) { trunc = 1; } \
            else { pos += (size_t)n_; } \
        } \
    } while (0)

    APPEND_CMD("\"%s\" --join 127.0.0.1:%d --name %s --multi-instance --frog-slot 1 --monitor %d",
               exe_path, s_listen_port, clean_name, mon);
    if (disp_mode == 1) {
        APPEND_CMD(" --borderless");
    } else {
        APPEND_CMD(" --windowed --size %d %d", win_w, win_h);
        if (use_pos) {
            APPEND_CMD(" --pos %d %d", pos_x, pos_y);
        }
    }
    if (pad_idx >= 0 && pad_idx <= 3) {
        APPEND_CMD(" --pad %d", pad_idx);
    }
    if (mute_bgm) {
        APPEND_CMD(" --mute-bgm");
    }
    if (FroggerWin32_HasCliIniOverride()) {
        APPEND_CMD(" --ini \"%s\"", FroggerWin32_GetCliIniPath());
    }
    if (FroggerWin32_HasCliDiscOverride()) {
        APPEND_CMD(" --disc \"%s\"", g_frogger_cfg.disc_image);
    }
    if (FroggerWin32_HasCliPcDiscOverride()) {
        APPEND_CMD(" --pc-disc \"%s\"", g_frogger_cfg.pc_disc_image);
    }
    #undef APPEND_CMD

    if (trunc) {
        printf("[FroggerNet] Launch command line exceeded buffer limit.\n");
        fflush(stdout);
        UI_ShowToast("2ND SCREEN LAUNCH PATH TOO LONG", 2.5);
        return 0;
    }

    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    memset(&si, 0, sizeof(si));
    memset(&pi, 0, sizeof(pi));
    si.cb = sizeof(si);

    if (!CreateProcessA(exe_path, cmdline, NULL, NULL, FALSE, DETACHED_PROCESS, NULL, NULL, &si, &pi)) {
        printf("[FroggerNet] CreateProcessA failed (err=%lu): %s\n",
               (unsigned long)GetLastError(), cmdline);
        fflush(stdout);
        UI_ShowToast("FAILED TO LAUNCH 2ND INSTANCE", 2.5);
        return 0;
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    printf("[FroggerNet] Launched 2nd instance: %s\n", cmdline);
    fflush(stdout);
    UI_ShowToast("LAUNCHED 2ND SCREEN INSTANCE", 2.0);
    return 1;
}

/* ============================================================================
 * CLI Auto-Boot Helpers
 * ============================================================================ */

void FroggerNet_ConfigureCliHost(int port, int expected_players, int auto_start) {
    s_cli_mode             = 1;
    s_cli_port             = (port >= 1024 && port <= 65535) ? port : FROGGER_NET_DEFAULT_PORT;
    s_cli_expected_players = (expected_players >= 2 && expected_players <= 4) ? expected_players : 2;
    s_cli_auto_start       = auto_start ? 1 : 0;
}

void FroggerNet_ConfigureCliJoin(const char* ip, int port) {
    s_cli_mode = 2;
    s_cli_port = (port >= 1024 && port <= 65535) ? port : FROGGER_NET_DEFAULT_PORT;
    if (ip && ip[0]) {
        strncpy(s_cli_join_ip, ip, sizeof(s_cli_join_ip) - 1);
        s_cli_join_ip[sizeof(s_cli_join_ip) - 1] = '\0';
    }
}

int         FroggerNet_HasCliMode(void)           { return s_cli_mode != 0 ? 1 : 0; }
int         FroggerNet_IsCliHost(void)            { return s_cli_mode == 1 ? 1 : 0; }
int         FroggerNet_GetCliExpectedPlayers(void){ return s_cli_expected_players; }
int         FroggerNet_IsCliAutoStart(void)       { return s_cli_auto_start; }
const char* FroggerNet_GetCliJoinIp(void)         { return s_cli_join_ip; }
int         FroggerNet_GetCliPort(void)           { return s_cli_port; }
