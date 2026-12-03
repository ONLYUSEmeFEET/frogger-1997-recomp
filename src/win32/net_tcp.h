#ifndef FROGGER_WIN32_NET_TCP_H
#define FROGGER_WIN32_NET_TCP_H

#include <stdint.h>
#include "frog_customizer.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FROGGER_NET_DEFAULT_PORT   2302
#define FROGGER_NET_DISCOVERY_PORT 2303
#define FROGGER_NET_MAX_PLAYERS    4
#define FROGGER_NET_MAX_LAN_HOSTS  8
#define FROGGER_NET_NAME_LEN       16

typedef enum {
    NET_STATE_IDLE = 0,
    NET_STATE_HOST_LOBBY,
    NET_STATE_CLIENT_CONNECTING,
    NET_STATE_CLIENT_LOBBY,
    NET_STATE_IN_GAME,
    NET_STATE_DISCONNECTED
} FroggerNetState;

typedef struct {
    int                  occupied;
    int                  ready;
    int                  frog_skin; /* 0..3 */
    int                  rtt_ms;
    char                 name[FROGGER_NET_NAME_LEN];
    FroggerFrogCustomCfg appearance;
} FroggerNetSlot;

typedef struct {
    char     ip[40];
    int      port;
    int      players;
    int      map_id;
    char     host_name[FROGGER_NET_NAME_LEN];
    uint64_t last_seen_ms;
} FroggerNetLanHost;

/* Retail + Restored Race Arena catalog: 29 (Retro), 53 (Suburbia), 17 (Forest), 59 (Volcano), 23 (Jungle),
 * 5 (Caves), 11 (Desert), 41 (Swamp), 47 (Sky) */
#define FROGGER_NET_ARENA_COUNT 9
int         FroggerNet_GetArenaMapId(int arena_idx);
const char* FroggerNet_GetArenaName(int map_id);
int         FroggerNet_IsValidArenaMapId(int map_id);

/* Lifecycle */
void FroggerNet_Init(void);
void FroggerNet_Shutdown(void);

/* Hosting / Joining / Discovery */
int  FroggerNet_StartHost(int port, const char* player_name, int initial_map_id);
int  FroggerNet_StartJoin(const char* ip, int port, const char* player_name);
void FroggerNet_LeaveMatch(void);

void FroggerNet_StartDiscovery(void);
void FroggerNet_StopDiscovery(void);
int  FroggerNet_GetLanHosts(FroggerNetLanHost* out_list, int max_out);

/* Lobby controls & pumping (called once per frame while in Lobby) */
void FroggerNet_PumpLobby(void);
void FroggerNet_HostSetMap(int map_id);
void FroggerNet_SetLocalSkin(int skin);
void FroggerNet_SetLocalAppearance(const FroggerFrogCustomCfg* appearance);
void FroggerNet_ToggleLocalReady(void);
int  FroggerNet_HostStartMatch(void);
int  FroggerNet_ConsumeMatchStart(void);

/* In-game lockstep */
void FroggerNet_RefreshStallClock(void);
int  FroggerNet_NeedsLocalInput(void);
int  FroggerNet_StepLockstep(uint16_t local_raw, uint16_t out_raw[FROGGER_NET_MAX_PLAYERS]);
void FroggerNet_RecordLocalHash(uint32_t completed_tick, uint32_t state_hash);

/* Queries */
FroggerNetState FroggerNet_GetState(void);
int             FroggerNet_IsActive(void);
int             FroggerNet_IsHost(void);
int             FroggerNet_GetLocalSlot(void);
int             FroggerNet_GetPlayerCount(void);
int             FroggerNet_GetListenPort(void);
int             FroggerNet_GetSelectedMapId(void);
int             FroggerNet_GetMatchMapId(void);
int             FroggerNet_GetMatchLogicHz(void);
int             FroggerNet_GetMatchContentMode(void);
uint32_t        FroggerNet_GetMatchSeed(void);
uint32_t        FroggerNet_GetCurrentTick(void);
int             FroggerNet_GetDesyncCount(void);
int             FroggerNet_GetRttMs(void);
int             FroggerNet_IsStalled(void);
int             FroggerNet_GetSlot(int slot, FroggerNetSlot* out_slot);
int             FroggerNet_GetSlotSkin(int slot);
int             FroggerNet_GetSlotAppearance(int slot, FroggerFrogCustomCfg* out_appearance);
const char*     FroggerNet_GetSlotName(int slot);
const char*     FroggerNet_GetLastError(void);
void            FroggerNet_GetLocalIPv4Hint(char* out, int out_sz);

/* Single-PC Multi-Monitor / Side-by-Side 2nd instance launcher */
int FroggerNet_LaunchSecondInstance(int target_mode, int target_monitor, int pad_idx,
                                    const char* second_name, int mute_bgm);

/* CLI auto-boot helpers */
void FroggerNet_ConfigureCliHost(int port, int expected_players, int auto_start);
void FroggerNet_ConfigureCliJoin(const char* ip, int port);
int  FroggerNet_HasCliMode(void);
int  FroggerNet_IsCliHost(void);
int  FroggerNet_GetCliExpectedPlayers(void);
int  FroggerNet_IsCliAutoStart(void);
const char* FroggerNet_GetCliJoinIp(void);
int  FroggerNet_GetCliPort(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_NET_TCP_H */
