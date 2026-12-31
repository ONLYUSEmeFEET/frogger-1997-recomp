/*
 * HD Race Mode Chooser, TCP/IP Network Lobby, Multi-Monitor 2nd-Screen Launcher,
 * and Non-Blocking In-Game Network HUD Overlay for Frogger (1997).
 */
#include "net_lobby_ui.h"
#include "net_tcp.h"
#include "menu_pages.h"
#include "input_remap.h"
#include "ui_overlay.h"
#include "win32_config.h"
#include "PsyX/PsyX_public.h"
#include <SDL.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern int  PsyX_IsWindowFocused(void);
extern int  PsyX_GetMonitorCount(void);
extern void PsyX_GetMonitorName(int idx, char* out, int out_sz);
extern int  FroggerWin32_IsAutomatedQA(void);
extern int  FroggerWin32_IsDebugOverlay(void);
extern void FroggerWin32_CommitNetworkConfig(void);
extern int  FroggerWin32_GetLocalFrogSlot(void);
extern void FroggerWin32_PlayMenuHopSfx(void);
extern void FroggerWin32_PlayMenuConfirmSfx(void);

typedef enum {
    NET_UI_NONE = 0,
    NET_UI_RACE_CHOOSER,
    NET_UI_HOST_LOBBY,
    NET_UI_JOIN_BROWSER,
    NET_UI_CLIENT_LOBBY
} NetUiMode;

enum {
    CHOOSER_LOCAL = 0,
    CHOOSER_HOST,
    CHOOSER_JOIN,
    CHOOSER_BACK,
    CHOOSER_COUNT
};

enum {
    HOST_ROW_START = 0,
    HOST_ROW_ARENA,
    HOST_ROW_SKIN,
    HOST_ROW_CUSTOMIZER,
    HOST_ROW_LAUNCH_2ND,
    HOST_ROW_2ND_TARGET,
    HOST_ROW_2ND_PAD,
    HOST_ROW_CANCEL,
    HOST_ROW_COUNT
};

enum {
    JOIN_ROW_IP = 0,
    JOIN_ROW_NAME,
    JOIN_ROW_CONNECT,
    JOIN_ROW_LAN_FIRST,
    JOIN_ROW_LAN_LAST = JOIN_ROW_LAN_FIRST + 3, /* up to 4 visible LAN servers */
    JOIN_ROW_BACK,
    JOIN_ROW_COUNT
};

enum {
    CLIENT_ROW_SKIN = 0,
    CLIENT_ROW_CUSTOMIZER,
    CLIENT_ROW_READY,
    CLIENT_ROW_LEAVE,
    CLIENT_ROW_COUNT
};

enum {
    NAV_UP = 0, NAV_DOWN, NAV_LEFT, NAV_RIGHT,
    NAV_CONFIRM, NAV_BACK, NAV_COUNT
};

static const char* s_skin_names[4] = { "GREEN", "PINK", "YELLOW", "CYAN" };
static const uint32_t s_skin_colors[4] = {
    UI_RGBA(74, 226, 118, 255),
    UI_RGBA(244, 92, 180, 255),
    UI_RGBA(255, 224, 72, 255),
    UI_RGBA(64, 220, 236, 255)
};

static NetUiMode s_mode            = NET_UI_NONE;
static int       s_row             = 0;
static int       s_arena_idx       = 0;
static int       s_2nd_target_mode = 0; /* 0 = Auto (Mon2/Tiled), 1 = Borderless Mon, 2 = 640x480 Side-by-Side */
static int       s_2nd_monitor     = 1;
static int       s_2nd_pad_opt     = 0; /* 0 = PAD 2 (1), 1 = PAD 1 (0), 2 = PAD 3 (2), 3 = PAD 4 (3), 4 = KEYBOARD (-1) */
static int       s_qa_select_local = 0;
static int       s_local_eliminated = 0;
static int       s_in_customizer    = 0;

/* Text editing state (for SERVER IP:PORT & PLAYER NAME in Join Browser) */
static int       s_editing_field   = 0; /* 0 = none, 1 = IP:PORT, 2 = PLAYER NAME */
static char      s_edit_ip[64]     = "127.0.0.1:2302";
static char      s_edit_name[FROGGER_NET_NAME_LEN] = "PLAYER1";
static FroggerNetLanHost s_lan_cache[FROGGER_NET_MAX_LAN_HOSTS];
static int               s_lan_count = 0;

static uint64_t  s_perf_freq       = 0;
static int       s_nav_prev[NAV_COUNT];
static double    s_nav_next_repeat[NAV_COUNT];

static void net_lobby_draw(void);
static void net_ingame_hud_draw(void);

static double now_sec(void) {
    if (!s_perf_freq) s_perf_freq = SDL_GetPerformanceFrequency();
    if (!s_perf_freq) return 0.0;
    return (double)SDL_GetPerformanceCounter() / (double)s_perf_freq;
}

static int key_down(const Uint8* ks, int numkeys, SDL_Scancode sc) {
    return (ks && (int)sc > 0 && (int)sc < numkeys && ks[sc]) ? 1 : 0;
}

static void on_sdl_text_input(const char* text) {
    if (!s_editing_field) return;
    if (!text) {
        /* PsyX passes NULL on SDL_SCANCODE_BACKSPACE */
        char* buf = (s_editing_field == 1) ? s_edit_ip : s_edit_name;
        size_t len = strlen(buf);
        if (len > 0) buf[len - 1] = '\0';
        return;
    }
    char*  buf = (s_editing_field == 1) ? s_edit_ip : s_edit_name;
    size_t cap = (s_editing_field == 1) ? (sizeof(s_edit_ip) - 1) : (sizeof(s_edit_name) - 1);
    for (const char* p = text; *p; p++) {
        size_t len = strlen(buf);
        if (len >= cap) break;
        unsigned char c = (unsigned char)*p;
        if (s_editing_field == 1) {
            if (isdigit(c) || c == '.' || c == ':') {
                buf[len] = (char)c;
                buf[len + 1] = '\0';
            }
        } else {
            if (isalnum(c) || c == '_' || c == '-') {
                buf[len] = (char)toupper(c);
                buf[len + 1] = '\0';
            }
        }
    }
}

static void stop_text_edit(void) {
    if (s_editing_field) {
        if (s_editing_field == 2 && s_edit_name[0]) {
            strncpy(g_frogger_cfg.net_player_name, s_edit_name, sizeof(g_frogger_cfg.net_player_name) - 1);
            g_frogger_cfg.net_player_name[sizeof(g_frogger_cfg.net_player_name) - 1] = '\0';
            FroggerWin32_CommitNetworkConfig();
        }
        s_editing_field = 0;
        g_cfg_gameOnTextInput = NULL;
        SDL_StopTextInput();
    }
}

static void start_text_edit(int field) {
    s_editing_field = field;
    g_cfg_gameOnTextInput = on_sdl_text_input;
    SDL_StartTextInput();
}

static void read_nav_raw(int out[NAV_COUNT]) {
    memset(out, 0, sizeof(int) * NAV_COUNT);
    int forced_pad = FroggerInput_GetForcedPad();
    int numkeys = 0;
    const Uint8* ks = SDL_GetKeyboardState(&numkeys);
    int focused = (PsyX_IsWindowFocused() || FroggerWin32_IsAutomatedQA()) ? 1 : 0;

    if (focused && ks) {
        int alt_held = (SDL_GetModState() & KMOD_ALT) ? 1 : 0;
        if (forced_pad < 0) {
            if (!s_editing_field) {
                if (key_down(ks, numkeys, SDL_SCANCODE_UP)    || key_down(ks, numkeys, SDL_SCANCODE_W)) out[NAV_UP]    = 1;
                if (key_down(ks, numkeys, SDL_SCANCODE_DOWN)  || key_down(ks, numkeys, SDL_SCANCODE_S)) out[NAV_DOWN]  = 1;
                if (key_down(ks, numkeys, SDL_SCANCODE_LEFT)  || key_down(ks, numkeys, SDL_SCANCODE_A)) out[NAV_LEFT]  = 1;
                if (key_down(ks, numkeys, SDL_SCANCODE_RIGHT) || key_down(ks, numkeys, SDL_SCANCODE_D)) out[NAV_RIGHT] = 1;
                if ((!alt_held && key_down(ks, numkeys, SDL_SCANCODE_RETURN)) || key_down(ks, numkeys, SDL_SCANCODE_SPACE)) {
                    out[NAV_CONFIRM] = 1;
                }
                if (key_down(ks, numkeys, SDL_SCANCODE_ESCAPE) || key_down(ks, numkeys, SDL_SCANCODE_BACKSPACE)) {
                    out[NAV_BACK] = 1;
                }
            } else {
                if (!alt_held && key_down(ks, numkeys, SDL_SCANCODE_RETURN)) out[NAV_CONFIRM] = 1;
                if (key_down(ks, numkeys, SDL_SCANCODE_ESCAPE))              out[NAV_BACK]    = 1;
            }
        } else if (s_editing_field && key_down(ks, numkeys, SDL_SCANCODE_ESCAPE)) {
            /* Always allow focused keyboard Escape to exit text-edit mode safely */
            out[NAV_BACK] = 1;
        }
    }

    SDL_GameController* gc = NULL;
    if (forced_pad >= 0 && forced_pad <= 3) {
        gc = FroggerInput_GetGamepadHandle(forced_pad);
    } else {
        int p1_mode = g_frogger_cfg.controls[0].device_mode;
        if (p1_mode >= INPUT_DEV_GAMEPAD_0 && p1_mode <= INPUT_DEV_GAMEPAD_3) {
            gc = FroggerInput_GetGamepadHandle(p1_mode - INPUT_DEV_GAMEPAD_0);
        }
        if (!gc) {
            for (int i = 0; i < 4 && !gc; i++) gc = FroggerInput_GetGamepadHandle(i);
        }
    }
    if (gc) {
        if (!s_editing_field) {
            int lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
            int ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP)    || ly < -14000) out[NAV_UP]    = 1;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN)  || ly >  14000) out[NAV_DOWN]  = 1;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT)  || lx < -14000) out[NAV_LEFT]  = 1;
            if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx >  14000) out[NAV_RIGHT] = 1;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A) ||
            (s_editing_field && SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START))) {
            out[NAV_CONFIRM] = 1;
        }
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B) ||
            SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y)) {
            out[NAV_BACK] = 1;
        }
    }
}

static void seed_nav(void) {
    read_nav_raw(s_nav_prev);
    double t = now_sec();
    for (int i = 0; i < NAV_COUNT; i++) s_nav_next_repeat[i] = t + 0.40;
}

static void poll_nav(int trig[NAV_COUNT]) {
    int raw[NAV_COUNT];
    read_nav_raw(raw);
    double t = now_sec();
    for (int i = 0; i < NAV_COUNT; i++) {
        trig[i] = 0;
        int rep = (i == NAV_UP || i == NAV_DOWN || i == NAV_LEFT || i == NAV_RIGHT);
        if (raw[i] && !s_nav_prev[i]) {
            trig[i] = 1;
            s_nav_next_repeat[i] = t + 0.35;
        } else if (raw[i] && rep && t >= s_nav_next_repeat[i]) {
            trig[i] = 1;
            s_nav_next_repeat[i] = t + 0.11;
        }
        s_nav_prev[i] = raw[i];
    }
}

static void parse_ip_port(const char* spec, char* out_ip, int out_ip_sz, int* out_port) {
    int port = g_frogger_cfg.net_port;
    if (port < 1024 || port > 65535) port = FROGGER_NET_DEFAULT_PORT;
    strncpy(out_ip, "127.0.0.1", (size_t)out_ip_sz - 1);
    out_ip[out_ip_sz - 1] = '\0';
    if (spec && spec[0]) {
        const char* colon = strchr(spec, ':');
        if (colon) {
            size_t ilen = (size_t)(colon - spec);
            if (ilen >= (size_t)out_ip_sz) ilen = (size_t)out_ip_sz - 1;
            if (ilen > 0) {
                memcpy(out_ip, spec, ilen);
                out_ip[ilen] = '\0';
            }
            int p = atoi(colon + 1);
            if (p >= 1024 && p <= 65535) port = p;
        } else {
            strncpy(out_ip, spec, (size_t)out_ip_sz - 1);
            out_ip[out_ip_sz - 1] = '\0';
        }
    }
    *out_port = port;
}

/* ============================================================================
 * Public Lifecycle API
 * ============================================================================ */

void FroggerNetLobbyUI_OpenRaceChooser(void) {
    if (s_in_customizer) { s_in_customizer = 0; FroggerMenuUI_CloseCustomizer(); }
    stop_text_edit();
    FroggerNet_LeaveMatch();
    FroggerNet_StopDiscovery();
    s_mode            = NET_UI_RACE_CHOOSER;
    s_row             = 0;
    s_qa_select_local = 0;
    seed_nav();
    UI_SetActiveDrawCallback(net_lobby_draw);
}

void FroggerNetLobbyUI_OpenHostLobby(int port, int initial_map_id) {
    if (s_in_customizer) { s_in_customizer = 0; FroggerMenuUI_CloseCustomizer(); }
    stop_text_edit();
    FroggerNet_StopDiscovery();
    if (!FroggerNet_IsValidArenaMapId(initial_map_id)) initial_map_id = 29;
    s_arena_idx = 0;
    for (int i = 0; i < FROGGER_NET_ARENA_COUNT; i++) {
        if (FroggerNet_GetArenaMapId(i) == initial_map_id) {
            s_arena_idx = i;
            break;
        }
    }
    int mon_count = PsyX_GetMonitorCount();
    s_2nd_monitor = (mon_count >= 2 && g_frogger_cfg.display_monitor == 0) ? 1 : 0;

    if (!FroggerNet_StartHost(port, g_frogger_cfg.net_player_name, initial_map_id)) {
        UI_ShowToast(FroggerNet_GetLastError()[0] ? FroggerNet_GetLastError() : "HOST FAILED", 2.5);
        s_mode = NET_UI_RACE_CHOOSER;
        s_row  = 0;
    } else {
        s_mode = NET_UI_HOST_LOBBY;
        s_row  = 0;
    }
    seed_nav();
    UI_SetActiveDrawCallback(net_lobby_draw);
}

void FroggerNetLobbyUI_OpenFromCLI(int initial_map_id) {
    if (FroggerNet_IsCliHost()) {
        FroggerNetLobbyUI_OpenHostLobby(FroggerNet_GetCliPort(), initial_map_id);
    } else if (FroggerNet_HasCliMode()) {
        stop_text_edit();
        FroggerNet_StopDiscovery();
        snprintf(s_edit_ip, sizeof(s_edit_ip), "%s:%d",
                 FroggerNet_GetCliJoinIp(), FroggerNet_GetCliPort());
        strncpy(s_edit_name, g_frogger_cfg.net_player_name, sizeof(s_edit_name) - 1);
        s_edit_name[sizeof(s_edit_name) - 1] = '\0';
        FroggerNet_StartJoin(FroggerNet_GetCliJoinIp(), FroggerNet_GetCliPort(),
                             g_frogger_cfg.net_player_name);
        s_mode = NET_UI_CLIENT_LOBBY;
        s_row  = 0;
        seed_nav();
        UI_SetActiveDrawCallback(net_lobby_draw);
    }
}

void FroggerNetLobbyUI_Close(void) {
    if (s_in_customizer) {
        s_in_customizer = 0;
        FroggerMenuUI_CloseCustomizer();
    }
    stop_text_edit();
    FroggerNet_StopDiscovery();
    s_mode            = NET_UI_NONE;
    s_qa_select_local = 0;
    UI_SetActiveDrawCallback(NULL);
}

int FroggerNetLobbyUI_IsActive(void) {
    return (s_mode != NET_UI_NONE) ? 1 : 0;
}

int FroggerNetLobbyUI_IsEditingText(void) {
    return (s_mode != NET_UI_NONE && s_editing_field != 0) ? 1 : 0;
}

void FroggerNetLobbyUI_EnableInGameHud(int enable) {
    s_local_eliminated = 0;
    UI_SetHudDrawCallback(enable ? net_ingame_hud_draw : NULL);
}

void FroggerNetLobbyUI_SetLocalEliminated(int eliminated) {
    s_local_eliminated = eliminated ? 1 : 0;
}

void FroggerNetLobbyUI_QASelectLocalRace(void) {
    s_qa_select_local = 1;
}

/* ============================================================================
 * Update Logic
 * ============================================================================ */

NetLobbyUiAction FroggerNetLobbyUI_Update(void) {
    if (s_mode == NET_UI_NONE) return NET_UI_ACT_NONE;

    if (s_qa_select_local) {
        s_qa_select_local = 0;
        FroggerNetLobbyUI_Close();
        return NET_UI_ACT_LOCAL_RACE;
    }

    /* Pump Winsock2 lobby & LAN discovery every frame */
    FroggerNet_PumpLobby();
    if (FroggerNet_ConsumeMatchStart()) {
        FroggerNetLobbyUI_Close();
        return NET_UI_ACT_START_NET_MATCH;
    }

    if (s_mode == NET_UI_JOIN_BROWSER) {
        s_lan_count = FroggerNet_GetLanHosts(s_lan_cache, FROGGER_NET_MAX_LAN_HOSTS);
    }

    if (s_mode == NET_UI_CLIENT_LOBBY && FroggerNet_GetState() == NET_STATE_DISCONNECTED) {
        if (s_in_customizer) {
            s_in_customizer = 0;
            FroggerMenuUI_CloseCustomizer();
            UI_SetActiveDrawCallback(net_lobby_draw);
        }
        const char* err = FroggerNet_GetLastError();
        UI_ShowToast((err && err[0]) ? err : "DISCONNECTED FROM HOST", 2.5);
        FroggerNet_LeaveMatch();
        FroggerNet_StartDiscovery();
        s_mode = NET_UI_JOIN_BROWSER;
        s_row  = JOIN_ROW_CONNECT;
        seed_nav();
        return NET_UI_ACT_NONE;
    }

    if (s_in_customizer) {
        if (FroggerMenuUI_UpdateCustomizer(0)) {
            s_in_customizer = 0;
            FroggerMenuUI_CloseCustomizer();
            UI_SetActiveDrawCallback(net_lobby_draw);
            seed_nav();
        }
        return NET_UI_ACT_NONE;
    }

    int trig[NAV_COUNT];
    poll_nav(trig);

    /* Mouse cursor support on Network Race Chooser, Host Lobby, Join Browser, and Client Lobby */
    if (!s_editing_field) {
        if (UI_MouseRightClicked()) {
            UI_MouseConsumeClick();
            trig[NAV_BACK] = 1;
        } else {
            int lclick = UI_MouseLeftClicked();
            float rx = 0, ry0 = 0, rw = 0, rh = 0, hh = 0;
            int cnt = 0;
            if (s_mode == NET_UI_RACE_CHOOSER) {
                rx = 160.0f; ry0 = 200.0f; rw = UI_VIRT_W - 320.0f; rh = 62.0f; hh = 54.0f; cnt = CHOOSER_COUNT;
            } else if (s_mode == NET_UI_HOST_LOBBY) {
                rx = 84.0f; ry0 = 194.0f; rw = UI_VIRT_W - 168.0f; rh = 40.0f; hh = 36.0f; cnt = HOST_ROW_COUNT;
            } else if (s_mode == NET_UI_JOIN_BROWSER) {
                rx = 84.0f; ry0 = 98.0f; rw = UI_VIRT_W - 168.0f; rh = 52.0f; hh = 44.0f; cnt = JOIN_ROW_COUNT;
            } else if (s_mode == NET_UI_CLIENT_LOBBY) {
                rx = 84.0f; ry0 = 256.0f; rw = UI_VIRT_W - 168.0f; rh = 56.0f; hh = 48.0f; cnt = CLIENT_ROW_COUNT;
            }
            for (int i = 0; i < cnt; i++) {
                if (UI_MouseHit(rx, ry0 + (float)i * rh, rw, hh)) {
                    if (UI_MouseMoved() || lclick) s_row = i;
                    if (lclick) {
                        UI_MouseConsumeClick();
                        int is_cycle = (s_mode == NET_UI_HOST_LOBBY &&
                                        (i == HOST_ROW_ARENA || i == HOST_ROW_SKIN || i == HOST_ROW_2ND_TARGET || i == HOST_ROW_2ND_PAD)) ||
                                       (s_mode == NET_UI_CLIENT_LOBBY && i == CLIENT_ROW_SKIN);
                        if (is_cycle && UI_MouseX() < rx + rw * 0.5f) {
                            trig[NAV_LEFT] = 1;
                        } else if (is_cycle) {
                            trig[NAV_RIGHT] = 1;
                        } else {
                            trig[NAV_CONFIRM] = 1;
                        }
                    }
                    break;
                }
            }
        }
    }

    /* Text editing capture */
    if (s_editing_field) {
        if (trig[NAV_CONFIRM] || trig[NAV_BACK]) {
            stop_text_edit();
            FroggerWin32_PlayMenuHopSfx();
            seed_nav();
        }
        return NET_UI_ACT_NONE;
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);

    if (s_mode == NET_UI_RACE_CHOOSER) {
        if (trig[NAV_BACK]) {
            FroggerWin32_PlayMenuHopSfx();
            FroggerNetLobbyUI_Close();
            return NET_UI_ACT_BACK;
        }
        if (trig[NAV_UP]) {
            s_row = (s_row + CHOOSER_COUNT - 1) % CHOOSER_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_DOWN]) {
            s_row = (s_row + 1) % CHOOSER_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuConfirmSfx();
            if (s_row == CHOOSER_LOCAL) {
                FroggerNetLobbyUI_Close();
                return NET_UI_ACT_LOCAL_RACE;
            } else if (s_row == CHOOSER_HOST) {
                FroggerNetLobbyUI_OpenHostLobby(g_frogger_cfg.net_port, 29);
            } else if (s_row == CHOOSER_JOIN) {
                snprintf(s_edit_ip, sizeof(s_edit_ip), "%s:%d",
                         g_frogger_cfg.net_last_ip[0] ? g_frogger_cfg.net_last_ip : "127.0.0.1",
                         g_frogger_cfg.net_port);
                strncpy(s_edit_name, g_frogger_cfg.net_player_name, sizeof(s_edit_name) - 1);
                s_edit_name[sizeof(s_edit_name) - 1] = '\0';
                FroggerNet_StartDiscovery();
                s_mode = NET_UI_JOIN_BROWSER;
                s_row  = JOIN_ROW_CONNECT;
                seed_nav();
            } else {
                FroggerNetLobbyUI_Close();
                return NET_UI_ACT_BACK;
            }
        }
    } else if (s_mode == NET_UI_HOST_LOBBY) {
        if (trig[NAV_BACK]) {
            FroggerWin32_PlayMenuHopSfx();
            FroggerNet_LeaveMatch();
            s_mode = NET_UI_RACE_CHOOSER;
            s_row  = CHOOSER_HOST;
            seed_nav();
            return NET_UI_ACT_NONE;
        }
        if (trig[NAV_UP]) {
            s_row = (s_row + HOST_ROW_COUNT - 1) % HOST_ROW_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_DOWN]) {
            s_row = (s_row + 1) % HOST_ROW_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        }

        if (s_row == HOST_ROW_START && trig[NAV_CONFIRM]) {
            if (FroggerNet_GetPlayerCount() < 2) {
                UI_ShowToast("WAIT FOR AT LEAST 2 PLAYERS", 2.0);
                FroggerWin32_PlayMenuHopSfx();
            } else if (FroggerNet_HostStartMatch()) {
                FroggerWin32_PlayMenuConfirmSfx();
                if (FroggerNet_ConsumeMatchStart()) {
                    FroggerNetLobbyUI_Close();
                    return NET_UI_ACT_START_NET_MATCH;
                }
            }
        } else if (s_row == HOST_ROW_ARENA && (delta || trig[NAV_CONFIRM])) {
            s_arena_idx = (s_arena_idx + (delta ? delta : +1) + FROGGER_NET_ARENA_COUNT) % FROGGER_NET_ARENA_COUNT;
            FroggerNet_HostSetMap(FroggerNet_GetArenaMapId(s_arena_idx));
            FroggerWin32_PlayMenuHopSfx();
        } else if (s_row == HOST_ROW_SKIN && (delta || trig[NAV_CONFIRM])) {
            int skin = (FroggerNet_GetSlotSkin(0) + (delta ? delta : +1) + 4) % 4;
            FroggerNet_SetLocalSkin(skin);
            FroggerWin32_PlayMenuHopSfx();
        } else if (s_row == HOST_ROW_CUSTOMIZER && trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuConfirmSfx();
            s_in_customizer = 1;
            FroggerMenuUI_OpenCustomizer(FroggerWin32_GetLocalFrogSlot(), 1);
            return NET_UI_ACT_NONE;
        } else if (s_row == HOST_ROW_LAUNCH_2ND && trig[NAV_CONFIRM]) {
            static const int s_pad_map[5] = { 1, 0, 2, 3, -1 };
            FroggerWin32_PlayMenuConfirmSfx();
            FroggerNet_LaunchSecondInstance(s_2nd_target_mode, s_2nd_monitor,
                                            s_pad_map[s_2nd_pad_opt], "PLAYER2", 1);
        } else if (s_row == HOST_ROW_2ND_TARGET && (delta || trig[NAV_CONFIRM])) {
            int d = delta ? delta : +1;
            int mon_count = PsyX_GetMonitorCount();
            if (mon_count < 1) mon_count = 1;
            s_2nd_target_mode = (s_2nd_target_mode + d + 3) % 3;
            if (s_2nd_target_mode == 1 && mon_count >= 2) {
                s_2nd_monitor = (g_frogger_cfg.display_monitor == 0) ? 1 : 0;
            }
            FroggerWin32_PlayMenuHopSfx();
        } else if (s_row == HOST_ROW_2ND_PAD && (delta || trig[NAV_CONFIRM])) {
            s_2nd_pad_opt = (s_2nd_pad_opt + (delta ? delta : +1) + 5) % 5;
            FroggerWin32_PlayMenuHopSfx();
        } else if (s_row == HOST_ROW_CANCEL && trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuHopSfx();
            FroggerNet_LeaveMatch();
            s_mode = NET_UI_RACE_CHOOSER;
            s_row  = CHOOSER_HOST;
            seed_nav();
        }
    } else if (s_mode == NET_UI_JOIN_BROWSER) {
        if (trig[NAV_BACK]) {
            FroggerWin32_PlayMenuHopSfx();
            FroggerNet_StopDiscovery();
            s_mode = NET_UI_RACE_CHOOSER;
            s_row  = CHOOSER_JOIN;
            seed_nav();
            return NET_UI_ACT_NONE;
        }
        if (trig[NAV_UP]) {
            s_row = (s_row + JOIN_ROW_COUNT - 1) % JOIN_ROW_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_DOWN]) {
            s_row = (s_row + 1) % JOIN_ROW_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_CONFIRM]) {
            if (s_row == JOIN_ROW_IP) {
                start_text_edit(1);
                FroggerWin32_PlayMenuHopSfx();
            } else if (s_row == JOIN_ROW_NAME) {
                start_text_edit(2);
                FroggerWin32_PlayMenuHopSfx();
            } else if (s_row == JOIN_ROW_CONNECT) {
                char ip[64];
                int  port = FROGGER_NET_DEFAULT_PORT;
                parse_ip_port(s_edit_ip, ip, sizeof(ip), &port);
                strncpy(g_frogger_cfg.net_last_ip, ip, sizeof(g_frogger_cfg.net_last_ip) - 1);
                g_frogger_cfg.net_last_ip[sizeof(g_frogger_cfg.net_last_ip) - 1] = '\0';
                g_frogger_cfg.net_port = port;
                strncpy(g_frogger_cfg.net_player_name, s_edit_name, sizeof(g_frogger_cfg.net_player_name) - 1);
                g_frogger_cfg.net_player_name[sizeof(g_frogger_cfg.net_player_name) - 1] = '\0';
                FroggerWin32_CommitNetworkConfig();
                FroggerWin32_PlayMenuConfirmSfx();
                if (FroggerNet_StartJoin(ip, port, s_edit_name)) {
                    FroggerNet_StopDiscovery();
                    s_mode = NET_UI_CLIENT_LOBBY;
                    s_row  = 0;
                    seed_nav();
                } else {
                    UI_ShowToast(FroggerNet_GetLastError(), 2.5);
                }
            } else if (s_row >= JOIN_ROW_LAN_FIRST && s_row <= JOIN_ROW_LAN_LAST) {
                int idx = s_row - JOIN_ROW_LAN_FIRST;
                if (idx < s_lan_count) {
                    FroggerWin32_PlayMenuConfirmSfx();
                    if (FroggerNet_StartJoin(s_lan_cache[idx].ip, s_lan_cache[idx].port, s_edit_name)) {
                        FroggerNet_StopDiscovery();
                        s_mode = NET_UI_CLIENT_LOBBY;
                        s_row  = 0;
                        seed_nav();
                    }
                }
            } else if (s_row == JOIN_ROW_BACK) {
                FroggerWin32_PlayMenuHopSfx();
                FroggerNet_StopDiscovery();
                s_mode = NET_UI_RACE_CHOOSER;
                s_row  = CHOOSER_JOIN;
                seed_nav();
            }
        }
    } else if (s_mode == NET_UI_CLIENT_LOBBY) {
        if (trig[NAV_BACK]) {
            FroggerWin32_PlayMenuHopSfx();
            FroggerNet_LeaveMatch();
            FroggerNet_StartDiscovery();
            s_mode = NET_UI_JOIN_BROWSER;
            s_row  = JOIN_ROW_CONNECT;
            seed_nav();
            return NET_UI_ACT_NONE;
        }
        if (trig[NAV_UP]) {
            s_row = (s_row + CLIENT_ROW_COUNT - 1) % CLIENT_ROW_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_DOWN]) {
            s_row = (s_row + 1) % CLIENT_ROW_COUNT;
            FroggerWin32_PlayMenuHopSfx();
        }
        if (s_row == CLIENT_ROW_SKIN && (delta || trig[NAV_CONFIRM])) {
            int sl = FroggerNet_GetLocalSlot();
            int skin = (FroggerNet_GetSlotSkin(sl) + (delta ? delta : +1) + 4) % 4;
            FroggerNet_SetLocalSkin(skin);
            FroggerWin32_PlayMenuHopSfx();
        } else if (s_row == CLIENT_ROW_CUSTOMIZER && trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuConfirmSfx();
            s_in_customizer = 1;
            FroggerMenuUI_OpenCustomizer(FroggerWin32_GetLocalFrogSlot(), 1);
            return NET_UI_ACT_NONE;
        } else if (s_row == CLIENT_ROW_READY && trig[NAV_CONFIRM]) {
            FroggerNet_ToggleLocalReady();
            FroggerWin32_PlayMenuConfirmSfx();
        } else if (s_row == CLIENT_ROW_LEAVE && trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuHopSfx();
            FroggerNet_LeaveMatch();
            FroggerNet_StartDiscovery();
            s_mode = NET_UI_JOIN_BROWSER;
            s_row  = JOIN_ROW_CONNECT;
            seed_nav();
        }
    }

    return NET_UI_ACT_NONE;
}

/* ============================================================================
 * Visual Rendering
 * ============================================================================ */

static void draw_row_hl(float x, float y, float w, float h, int sel) {
    (void)x; (void)y; (void)w; (void)h; (void)sel;
}

static void draw_net_text(float x, float y, float scale, int sel, const char* text) {
    if (sel) UI_DrawTextSelected(x, y, scale, text);
    else     UI_DrawTextOutlined(x, y, scale, UI_COL_WHITE, UI_COL_BLACK, text);
}

static void draw_net_text_centered(float cx, float y, float scale, int sel, const char* text) {
    if (sel) UI_DrawTextCenteredSelected(cx, y, scale, text);
    else     UI_DrawTextCenteredOutlined(cx, y, scale, UI_COL_WHITE, UI_COL_BLACK, text);
}

static void draw_net_text_right(float rx, float y, float scale, int sel, const char* text) {
    if (sel) UI_DrawTextRightSelected(rx, y, scale, text);
    else     UI_DrawTextRightOutlined(rx, y, scale, UI_COL_WHITE, UI_COL_BLACK, text);
}

static void draw_roster_cards(float x, float y, float w) {
    float card_w = (w - 24.0f) * 0.25f;
    for (int s = 0; s < 4; s++) {
        FroggerNetSlot slot;
        int occ = FroggerNet_GetSlot(s, &slot);
        float cx = x + (float)s * (card_w + 8.0f);

        /* Authentic 1997 PC 1UP..4UP sprite badge floating directly over the pond */
        float bw = (s == 3) ? 62.0f : 58.0f;
        UI_DrawIcon((UiIconId)(UI_ICON_1UP + s), cx + (card_w - bw) * 0.5f, y, bw, 30.0f,
                    occ ? UI_RGBA(255, 255, 255, 255) : UI_RGBA(180, 180, 180, 175));

        if (occ) {
            UI_DrawTextCenteredOutlined(cx + card_w * 0.5f, y + 36.0f, 1.55f, UI_COL_WHITE, UI_COL_BLACK, slot.name);
            char st[24];
            if (s == 0) snprintf(st, sizeof(st), "HOST");
            else        snprintf(st, sizeof(st), "%s", slot.ready ? "READY" : "WAIT");
            UI_DrawTextCenteredOutlined(cx + card_w * 0.5f, y + 62.0f, 1.35f, UI_COL_WHITE, UI_COL_BLACK, st);
        } else {
            UI_DrawTextCenteredOutlined(cx + card_w * 0.5f, y + 42.0f, 1.48f, UI_COL_DIM, UI_COL_BLACK, "OPEN");
        }
    }
}

static void net_lobby_draw(void) {
    float cx = UI_VIRT_W * 0.5f;
    if (s_mode == NET_UI_RACE_CHOOSER) {
        static const char* s_labels[CHOOSER_COUNT] = {
            "LOCAL RACE",
            "HOST NETWORK",
            "JOIN NETWORK",
            "BACK"
        };
        UI_DrawTextCenteredOutlined(cx, 108.0f, 2.40f, UI_COL_WHITE, UI_COL_BLACK, "RACE MODE");
        float ry = 200.0f;
        for (int i = 0; i < CHOOSER_COUNT; i++) {
            int sel = (i == s_row);
            char buf[48];
            snprintf(buf, sizeof(buf), sel ? "> %s" : "%s", s_labels[i]);
            draw_net_text_centered(cx, ry, 2.00f, sel, buf);
            ry += 62.0f;
        }
    } else if (s_mode == NET_UI_HOST_LOBBY) {
        float px = 84.0f, pw = UI_VIRT_W - 168.0f;
        char ip_hint[48], addr_line[80];
        FroggerNet_GetLocalIPv4Hint(ip_hint, sizeof(ip_hint));
        snprintf(addr_line, sizeof(addr_line), "%s:%d  %d/4",
                 ip_hint, FroggerNet_GetListenPort(), FroggerNet_GetPlayerCount());
        UI_DrawTextCenteredOutlined(cx, 18.0f, 2.25f, UI_COL_WHITE, UI_COL_BLACK, "HOST LOBBY");
        UI_DrawTextCenteredOutlined(cx, 50.0f, 1.50f, UI_COL_WHITE, UI_COL_BLACK, addr_line);

        draw_roster_cards(px, 84.0f, pw);

        float ry = 194.0f;
        float rh = 50.0f;
        float sc = 1.80f;
        static const char* s_pad_labels[5] = {
            "GAMEPAD 2", "GAMEPAD 1", "GAMEPAD 3", "GAMEPAD 4", "KEYBOARD"
        };
        const char* target_label =
            (s_2nd_target_mode == 0) ? (PsyX_GetMonitorCount() >= 2 ? "MONITOR 2" : "TILED") :
            (s_2nd_target_mode == 1) ? "BORDERLESS" : "WINDOWED";

        for (int i = 0; i < HOST_ROW_COUNT; i++) {
            int sel = (i == s_row);
            if (i == HOST_ROW_START) {
                int ready_cnt = FroggerNet_GetPlayerCount();
                const char* sbuf = ready_cnt >= 2 ? (sel ? "> START RACE" : "START RACE")
                                                  : (sel ? "> WAIT FOR 2P" : "WAIT FOR 2P");
                if (ready_cnt >= 2) draw_net_text_centered(cx, ry, sc, sel, sbuf);
                else if (sel)       UI_DrawTextCenteredSelected(cx, ry, sc, sbuf);
                else                UI_DrawTextCenteredOutlined(cx, ry, sc, UI_COL_DIM, UI_COL_BLACK, sbuf);
            } else if (i == HOST_ROW_ARENA) {
                const char* aname = FroggerNet_GetArenaName(FroggerNet_GetSelectedMapId());
                if (strstr(aname, "RETRO")) aname = "RETRO MP";
                if (sel) UI_DrawTextSelected(px - 26.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, sel, "ARENA");
                draw_net_text_right(px + pw, ry, sc, sel, aname);
            } else if (i == HOST_ROW_SKIN) {
                int sk = FroggerNet_GetSlotSkin(0);
                if (sel) UI_DrawTextSelected(px - 26.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, sel, "COLOR");
                draw_net_text_right(px + pw, ry, sc, sel, s_skin_names[sk]);
            } else if (i == HOST_ROW_CUSTOMIZER) {
                if (sel) UI_DrawTextSelected(px - 26.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, sel, "CUSTOMIZER");
                draw_net_text_right(px + pw, ry, sc, sel, "OPEN");
            } else if (i == HOST_ROW_LAUNCH_2ND) {
                draw_net_text_centered(cx, ry, sc, sel, sel ? "> 2ND SCREEN" : "2ND SCREEN");
            } else if (i == HOST_ROW_2ND_TARGET) {
                if (sel) UI_DrawTextSelected(px - 26.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, sel, "LAYOUT");
                draw_net_text_right(px + pw, ry, sc, sel, target_label);
            } else if (i == HOST_ROW_2ND_PAD) {
                if (sel) UI_DrawTextSelected(px - 26.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, sel, "2ND INPUT");
                draw_net_text_right(px + pw, ry, sc, sel, s_pad_labels[s_2nd_pad_opt]);
            } else if (i == HOST_ROW_CANCEL) {
                draw_net_text_centered(cx, ry, sc, sel, sel ? "> CLOSE" : "CLOSE");
            }
            ry += 40.0f;
        }
    } else if (s_mode == NET_UI_JOIN_BROWSER) {
        float px = 84.0f, pw = UI_VIRT_W - 168.0f;
        UI_DrawTextCenteredOutlined(cx, 28.0f, 2.30f, UI_COL_WHITE, UI_COL_BLACK, "JOIN RACE");

        float ry = 98.0f, sc = 1.75f;
        for (int i = 0; i < JOIN_ROW_COUNT; i++) {
            int sel = (i == s_row);
            int editing = (i == JOIN_ROW_IP && s_editing_field == 1) || (i == JOIN_ROW_NAME && s_editing_field == 2);
            int active = sel || editing;
            if (i == JOIN_ROW_IP) {
                if (active) UI_DrawTextSelected(px - 24.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, active, "IP");
                char v[80];
                snprintf(v, sizeof(v), editing ? "%s_" : "%s", s_edit_ip);
                draw_net_text_right(px + pw, ry, sc, active, v);
            } else if (i == JOIN_ROW_NAME) {
                if (active) UI_DrawTextSelected(px - 24.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, active, "NAME");
                char v[48];
                snprintf(v, sizeof(v), editing ? "%s_" : "%s", s_edit_name);
                draw_net_text_right(px + pw, ry, sc, active, v);
            } else if (i == JOIN_ROW_CONNECT) {
                draw_net_text_centered(cx, ry, 1.90f, active, active ? "> CONNECT" : "CONNECT");
            } else if (i >= JOIN_ROW_LAN_FIRST && i <= JOIN_ROW_LAN_LAST) {
                int idx = i - JOIN_ROW_LAN_FIRST;
                if (idx < s_lan_count) {
                    char line[96];
                    snprintf(line, sizeof(line), "%s  %s  %d/4",
                             s_lan_cache[idx].host_name, s_lan_cache[idx].ip, s_lan_cache[idx].players);
                    if (active) UI_DrawTextSelected(px - 24.0f, ry, 1.55f, ">");
                    draw_net_text(px, ry, 1.55f, active, line);
                } else {
                    UI_DrawTextOutlined(px, ry, 1.55f, UI_COL_DIM, UI_COL_BLACK,
                                        idx == 0 ? "SCANNING LAN..." : "---");
                }
            } else if (i == JOIN_ROW_BACK) {
                draw_net_text_centered(cx, ry, 1.90f, active, active ? "> BACK" : "BACK");
            }
            ry += 52.0f;
        }
    } else if (s_mode == NET_UI_CLIENT_LOBBY) {
        float px = 84.0f, pw = UI_VIRT_W - 168.0f;
        const char* status = (FroggerNet_GetState() == NET_STATE_CLIENT_CONNECTING)
                                 ? "CONNECTING"
                                 : "WAITING FOR HOST";
        UI_DrawTextCenteredOutlined(cx, 28.0f, 2.20f, UI_COL_WHITE, UI_COL_BLACK, status);
        draw_roster_cards(px, 88.0f, pw);

        char arena_line[64];
        snprintf(arena_line, sizeof(arena_line), "ARENA  %s", FroggerNet_GetArenaName(FroggerNet_GetSelectedMapId()));
        UI_DrawTextCenteredOutlined(cx, 198.0f, 1.75f, UI_COL_WHITE, UI_COL_BLACK, arena_line);

        float ry = 256.0f, sc = 1.90f;
        for (int i = 0; i < CLIENT_ROW_COUNT; i++) {
            int sel = (i == s_row);
            if (i == CLIENT_ROW_SKIN) {
                int sk = FroggerNet_GetSlotSkin(FroggerNet_GetLocalSlot());
                if (sel) UI_DrawTextSelected(px - 26.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, sel, "COLOR");
                draw_net_text_right(px + pw, ry, sc, sel, s_skin_names[sk]);
            } else if (i == CLIENT_ROW_CUSTOMIZER) {
                if (sel) UI_DrawTextSelected(px - 26.0f, ry, sc, ">");
                draw_net_text(px, ry, sc, sel, "CUSTOMIZER");
                draw_net_text_right(px + pw, ry, sc, sel, "OPEN");
            } else if (i == CLIENT_ROW_READY) {
                FroggerNetSlot sl;
                FroggerNet_GetSlot(FroggerNet_GetLocalSlot(), &sl);
                const char* rlabel = sl.ready ? (sel ? "> READY" : "READY")
                                              : (sel ? "> NOT READY" : "NOT READY");
                draw_net_text_centered(cx, ry, sc, sel, rlabel);
            } else {
                draw_net_text_centered(cx, ry, sc, sel, sel ? "> DISCONNECT" : "DISCONNECT");
            }
            ry += 56.0f;
        }
    }
}

static void net_ingame_hud_draw(void) {
    if (!FroggerNet_IsActive()) return;

    if (FroggerNet_IsStalled()) {
        UI_DrawTextCenteredOutlined(UI_VIRT_W * 0.5f, 68.0f, 1.65f, UI_COL_WHITE, UI_COL_BLACK,
                                    "WAITING FOR PLAYERS...");
    }

    if (s_local_eliminated) {
        UI_DrawTextCenteredOutlined(UI_VIRT_W * 0.5f, 118.0f, 1.50f, UI_COL_WHITE, UI_COL_BLACK,
                                    "SPECTATING");
    }

    if (FroggerWin32_IsDebugOverlay()) {
        char buf[128];
        snprintf(buf, sizeof(buf), "NET %d/%d  TICK %u  RTT %dms  DESYNC %d",
                 FroggerNet_GetLocalSlot() + 1, FroggerNet_GetPlayerCount(),
                 (unsigned)FroggerNet_GetCurrentTick(),
                 FroggerNet_GetRttMs(),
                 FroggerNet_GetDesyncCount());
        UI_DrawTextOutlined(20.0f, 50.0f, 1.15f, UI_COL_WHITE, UI_COL_BLACK, buf);
    }
}
