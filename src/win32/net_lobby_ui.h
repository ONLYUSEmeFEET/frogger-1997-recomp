#ifndef FROGGER_WIN32_NET_LOBBY_UI_H
#define FROGGER_WIN32_NET_LOBBY_UI_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    NET_UI_ACT_NONE = 0,
    NET_UI_ACT_BACK,
    NET_UI_ACT_LOCAL_RACE,
    NET_UI_ACT_START_NET_MATCH
} NetLobbyUiAction;

void             FroggerNetLobbyUI_OpenRaceChooser(void);
void             FroggerNetLobbyUI_OpenHostLobby(int port, int initial_map_id);
void             FroggerNetLobbyUI_OpenFromCLI(int initial_map_id);
void             FroggerNetLobbyUI_Close(void);
int              FroggerNetLobbyUI_IsActive(void);
int              FroggerNetLobbyUI_IsEditingText(void);
NetLobbyUiAction FroggerNetLobbyUI_Update(void);

/* Non-blocking in-game Network HUD (Stall / Spectating / F1 Telemetry) */
void FroggerNetLobbyUI_EnableInGameHud(int enable);
void FroggerNetLobbyUI_SetLocalEliminated(int eliminated);

/* QA triggers */
void FroggerNetLobbyUI_QASelectLocalRace(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_NET_LOBBY_UI_H */
