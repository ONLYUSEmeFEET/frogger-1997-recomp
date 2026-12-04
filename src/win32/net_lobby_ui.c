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

static const char* s_skin_names[4] = { "GREEN (FROGGER)", "PINK (MAGENTA)", "YELLOW", "CYAN (BLUE)" };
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
                rx = 178.0f + 22.0f; ry0 = 96.0f + 64.0f; rw = UI_VIRT_W - 356.0f - 44.0f; rh = 62.0f; hh = 54.0f; cnt = CHOOSER_COUNT;
            } else if (s_mode == NET_UI_HOST_LOBBY) {
                rx = 54.0f + 20.0f; ry0 = 18.0f + 158.0f; rw = UI_VIRT_W - 108.0f - 40.0f; rh = 35.0f; hh = 31.0f; cnt = HOST_ROW_COUNT;
            } else if (s_mode == NET_UI_JOIN_BROWSER) {
                rx = 84.0f + 20.0f; ry0 = 24.0f + 56.0f; rw = UI_VIRT_W - 168.0f - 40.0f; rh = 48.0f; hh = 40.0f; cnt = JOIN_ROW_COUNT;
            } else if (s_mode == NET_UI_CLIENT_LOBBY) {
                rx = 68.0f + 60.0f; ry0 = 36.0f + 206.0f; rw = UI_VIRT_W - 136.0f - 120.0f; rh = 46.0f; hh = 38.0f; cnt = CLIENT_ROW_COUNT;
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
    if (sel) {
        UI_DrawRect(x, y, w, h, UI_RGBA(32, 108, 68, 225));
        UI_DrawRectOutline(x, y, w, h, 1.5f, UI_RGBA(255, 228, 72, 245));
    } else {
        UI_DrawRect(x, y, w, h, UI_RGBA(10, 26, 40, 155));
    }
}

static void draw_roster_cards(float x, float y, float w) {
    float card_w = (w - 24.0f) * 0.25f;
    for (int s = 0; s < 4; s++) {
        FroggerNetSlot slot;
        int occ = FroggerNet_GetSlot(s, &slot);
        float cx = x + (float)s * (card_w + 8.0f);
        uint32_t bg = occ ? UI_RGBA(14, 42, 62, 232) : UI_RGBA(10, 22, 34, 175);
        uint32_t bd = (occ && s == FroggerNet_GetLocalSlot())
                          ? UI_RGBA(255, 232, 82, 255)
                          : (occ ? UI_RGBA(74, 186, 134, 220) : UI_RGBA(56, 86, 98, 160));
        UI_DrawPanel(cx, y, card_w, 108.0f, bg, bd);

        /* Authentic 1997 PC 1UP..4UP sprite badge */
        float bw = (s == 3) ? 54.0f : 51.0f;
        UI_DrawIcon((UiIconId)(UI_ICON_1UP + s), cx + (card_w - bw) * 0.5f, y + 8.0f, bw, 26.0f,
                    occ ? UI_RGBA(255, 255, 255, 255) : UI_RGBA(140, 155, 160, 150));

        if (occ) {
            UI_DrawTextCentered(cx + card_w * 0.5f, y + 42.0f, 1.3f, UI_RGBA(255, 246, 186, 255), slot.name);
            int sk = slot.frog_skin & 3;
            const FroggerFrogCustomCfg* app = &slot.appearance;
            char tag[36];
            int has_prim   = (app->rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB) ? 1 : 0;
            int has_stripe = (app->rgb_enabled & FROG_CUSTOM_FLAG_STRIPE_RGB) ? 1 : 0;
            uint32_t tcol  = has_prim ? UI_RGBA(app->r, app->g, app->b, 255)
                                      : (has_stripe ? UI_RGBA(app->stripe_r, app->stripe_g, app->stripe_b, 255) : s_skin_colors[sk]);
            if (app->mod_name[0] != '\0') {
                snprintf(tag, sizeof(tag), "MOD:%.12s", app->mod_name);
            } else if (app->model_id > 0 && app->model_id < FROG_CUSTOM_NUM_BUILTINS) {
                snprintf(tag, sizeof(tag), "%.15s", FrogCustom_GetBuiltInName((int)app->model_id));
            } else if (has_prim) {
                snprintf(tag, sizeof(tag), "RGB #%02X%02X%02X", (unsigned)app->r, (unsigned)app->g, (unsigned)app->b);
            } else if (has_stripe) {
                snprintf(tag, sizeof(tag), "STRIPE #%02X%02X%02X",
                         (unsigned)app->stripe_r, (unsigned)app->stripe_g, (unsigned)app->stripe_b);
            } else {
                snprintf(tag, sizeof(tag), "%s",
                         sk == 0 ? "GREEN FROG" : sk == 1 ? "PINK FROG" : sk == 2 ? "YELLOW FROG" : "CYAN FROG");
            }
            if (has_prim || has_stripe) {
                uint8_t sw_r = has_prim ? app->r : app->stripe_r;
                uint8_t sw_g = has_prim ? app->g : app->stripe_g;
                uint8_t sw_b = has_prim ? app->b : app->stripe_b;
                UI_DrawRect(cx + 10.0f, y + 63.0f, 12.0f, 12.0f, UI_RGBA(sw_r, sw_g, sw_b, 255));
                UI_DrawRectOutline(cx + 10.0f, y + 63.0f, 12.0f, 12.0f, 1.0f, UI_RGBA(255, 255, 255, 220));
            }
            UI_DrawTextCentered(cx + card_w * 0.5f + ((has_prim || has_stripe) ? 6.0f : 0.0f), y + 64.0f, 1.02f, tcol, tag);
            char st[32];
            if (s == 0) {
                snprintf(st, sizeof(st), "HOST");
            } else {
                snprintf(st, sizeof(st), "%s (%dms)", slot.ready ? "READY" : "WAIT", slot.rtt_ms);
            }
            UI_DrawTextCentered(cx + card_w * 0.5f, y + 84.0f, 1.05f,
                                slot.ready ? UI_RGBA(130, 255, 170, 255) : UI_RGBA(240, 200, 110, 240), st);
        } else {
            UI_DrawTextCentered(cx + card_w * 0.5f, y + 58.0f, 1.25f, UI_RGBA(120, 148, 156, 190), "OPEN SLOT");
        }
    }
}

static void net_lobby_draw(void) {
    if (s_mode == NET_UI_RACE_CHOOSER) {
        static const char* s_labels[CHOOSER_COUNT] = {
            "LOCAL SPLITSCREEN RACE (2P-4P)",
            "HOST NETWORK / MULTI-MONITOR RACE",
            "JOIN NETWORK RACE (LAN / IP)",
            "BACK TO MAIN MENU"
        };
        static const char* s_descs[CHOOSER_COUNT] = {
            "CLASSIC 2-4 PLAYER SHARED-SCREEN RACE",
            "HOST TCP/IP MATCH OR LAUNCH 2ND MONITOR",
            "BROWSE LAN GAMES OR CONNECT BY IP:PORT",
            "RETURN TO TITLE SCREEN"
        };
        float px = 178.0f, py = 96.0f, pw = UI_VIRT_W - 356.0f, ph = 336.0f;
        UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 236), UI_RGBA(246, 210, 62, 245));
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 16.0f, 2.15f, UI_RGBA(255, 228, 72, 255), "MULTIPLAYER RACE MODE");
        UI_DrawRect(px + 24.0f, py + 50.0f, pw - 48.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

        float ry = py + 64.0f;
        for (int i = 0; i < CHOOSER_COUNT; i++) {
            int sel = (i == s_row);
            draw_row_hl(px + 22.0f, ry, pw - 44.0f, 54.0f, sel);
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 11.0f, 1.55f,
                                sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240), s_labels[i]);
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 33.0f, 1.05f,
                                sel ? UI_RGBA(164, 244, 206, 240) : UI_RGBA(134, 174, 172, 210), s_descs[i]);
            ry += 62.0f;
        }
        UI_DrawHintBar("UP/DOWN: SELECT   ENTER/SPACE/A: OPEN   ESC/B: MAIN MENU");
    } else if (s_mode == NET_UI_HOST_LOBBY) {
        float px = 54.0f, py = 18.0f, pw = UI_VIRT_W - 108.0f, ph = 468.0f;
        UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 236), UI_RGBA(246, 210, 62, 245));

        char ip_hint[48], hdr[128];
        FroggerNet_GetLocalIPv4Hint(ip_hint, sizeof(ip_hint));
        snprintf(hdr, sizeof(hdr), "HOST NETWORK / MULTI-MONITOR LOBBY  |  %s:%d  (%d/4)",
                 ip_hint, FroggerNet_GetListenPort(), FroggerNet_GetPlayerCount());
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 12.0f, 1.55f, UI_RGBA(255, 228, 72, 255), hdr);

        draw_roster_cards(px + 18.0f, py + 40.0f, pw - 36.0f);

        static const char* s_pad_labels[5] = {
            "GAMEPAD 2 (IDX 1)", "GAMEPAD 1 (IDX 0)", "GAMEPAD 3 (IDX 2)", "GAMEPAD 4 (IDX 3)", "KEYBOARD"
        };
        const char* target_label =
            (s_2nd_target_mode == 0) ? (PsyX_GetMonitorCount() >= 2 ? "AUTO (MONITOR 2 BORDERLESS)" : "AUTO (SIDE-BY-SIDE TILED)") :
            (s_2nd_target_mode == 1) ? "BORDERLESS FULLSCREEN" : "SIDE-BY-SIDE 640x480";

        float ry = py + 158.0f;
        float rh = 35.0f;
        for (int i = 0; i < HOST_ROW_COUNT; i++) {
            int sel = (i == s_row);
            draw_row_hl(px + 20.0f, ry, pw - 40.0f, rh - 4.0f, sel);
            uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
            uint32_t vcol = sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235);
            if (i == HOST_ROW_START) {
                int ready_cnt = FroggerNet_GetPlayerCount();
                char sbuf[64];
                snprintf(sbuf, sizeof(sbuf), ready_cnt >= 2 ? "[ START NETWORK RACE (%d PLAYERS) ]"
                                                            : "[ WAITING FOR 2ND PLAYER (%d/4) ]", ready_cnt);
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 8.0f, 1.44f,
                                    ready_cnt >= 2 ? UI_RGBA(130, 255, 160, 255) : UI_RGBA(230, 196, 118, 220), sbuf);
            } else if (i == HOST_ROW_ARENA) {
                UI_DrawText(px + 34.0f, ry + 8.0f, 1.35f, lcol, "RACE ARENA");
                char v[64];
                snprintf(v, sizeof(v), "< %s >", FroggerNet_GetArenaName(FroggerNet_GetSelectedMapId()));
                UI_DrawTextRight(px + pw - 34.0f, ry + 8.0f, 1.32f, vcol, v);
            } else if (i == HOST_ROW_SKIN) {
                int sk = FroggerNet_GetSlotSkin(0);
                UI_DrawText(px + 34.0f, ry + 8.0f, 1.35f, lcol, "MY FROG COLOR");
                char v[48];
                snprintf(v, sizeof(v), "< %s >", s_skin_names[sk]);
                UI_DrawTextRight(px + pw - 34.0f, ry + 8.0f, 1.32f, s_skin_colors[sk], v);
            } else if (i == HOST_ROW_CUSTOMIZER) {
                UI_DrawText(px + 34.0f, ry + 8.0f, 1.35f, lcol, "FROG CUSTOMIZER (RGB / MODEL / MOD)");
                UI_DrawTextRight(px + pw - 34.0f, ry + 8.0f, 1.32f,
                                 sel ? UI_RGBA(255, 236, 96, 255) : UI_RGBA(140, 230, 255, 240),
                                 "[ OPEN 3D STUDIO ]");
            } else if (i == HOST_ROW_LAUNCH_2ND) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 8.0f, 1.42f,
                                    sel ? UI_RGBA(255, 236, 96, 255) : UI_RGBA(140, 230, 255, 245),
                                    "[ LAUNCH 2ND SCREEN ON THIS PC ]");
            } else if (i == HOST_ROW_2ND_TARGET) {
                UI_DrawText(px + 34.0f, ry + 8.0f, 1.35f, lcol, "2ND SCREEN LAYOUT");
                char v[64];
                snprintf(v, sizeof(v), "< %s >", target_label);
                UI_DrawTextRight(px + pw - 34.0f, ry + 8.0f, 1.30f, vcol, v);
            } else if (i == HOST_ROW_2ND_PAD) {
                UI_DrawText(px + 34.0f, ry + 8.0f, 1.35f, lcol, "2ND SCREEN INPUT");
                char v[48];
                snprintf(v, sizeof(v), "< %s >", s_pad_labels[s_2nd_pad_opt]);
                UI_DrawTextRight(px + pw - 34.0f, ry + 8.0f, 1.30f, vcol, v);
            } else if (i == HOST_ROW_CANCEL) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 8.0f, 1.40f, lcol, "< CANCEL & CLOSE LOBBY >");
            }
            ry += rh;
        }
        UI_DrawHintBar("UP/DOWN: SELECT   LEFT/RIGHT: ADJUST   ENTER/A: START / CUSTOMIZE / LAUNCH   ESC/B: CLOSE");
    } else if (s_mode == NET_UI_JOIN_BROWSER) {
        float px = 84.0f, py = 24.0f, pw = UI_VIRT_W - 168.0f, ph = 462.0f;
        UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 236), UI_RGBA(246, 210, 62, 245));
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 14.0f, 2.0f, UI_RGBA(255, 228, 72, 255), "JOIN NETWORK RACE (LAN / TCP-IP)");
        UI_DrawRect(px + 20.0f, py + 44.0f, pw - 40.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

        float ry = py + 56.0f;
        for (int i = 0; i < JOIN_ROW_COUNT; i++) {
            int sel = (i == s_row);
            int editing = (i == JOIN_ROW_IP && s_editing_field == 1) || (i == JOIN_ROW_NAME && s_editing_field == 2);
            draw_row_hl(px + 20.0f, ry, pw - 40.0f, 40.0f, sel || editing);
            uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
            uint32_t vcol = editing ? UI_RGBA(255, 236, 92, 255) :
                            (sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235));
            if (i == JOIN_ROW_IP) {
                UI_DrawText(px + 34.0f, ry + 12.0f, 1.4f, lcol, "SERVER IP:PORT");
                char v[80];
                snprintf(v, sizeof(v), editing ? "%s_" : "%s", s_edit_ip);
                UI_DrawTextRight(px + pw - 34.0f, ry + 12.0f, 1.4f, vcol, v);
            } else if (i == JOIN_ROW_NAME) {
                UI_DrawText(px + 34.0f, ry + 12.0f, 1.4f, lcol, "PLAYER NAME");
                char v[48];
                snprintf(v, sizeof(v), editing ? "%s_" : "%s", s_edit_name);
                UI_DrawTextRight(px + pw - 34.0f, ry + 12.0f, 1.4f, vcol, v);
            } else if (i == JOIN_ROW_CONNECT) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 12.0f, 1.5f,
                                    sel ? UI_RGBA(130, 255, 160, 255) : UI_RGBA(150, 230, 190, 240),
                                    "[ CONNECT TO SERVER IP NOW ]");
            } else if (i >= JOIN_ROW_LAN_FIRST && i <= JOIN_ROW_LAN_LAST) {
                int idx = i - JOIN_ROW_LAN_FIRST;
                if (idx < s_lan_count) {
                    char line[128];
                    snprintf(line, sizeof(line), "LAN: %s  (%s:%d)  %d/4  %s",
                             s_lan_cache[idx].host_name, s_lan_cache[idx].ip, s_lan_cache[idx].port,
                             s_lan_cache[idx].players, FroggerNet_GetArenaName(s_lan_cache[idx].map_id));
                    UI_DrawText(px + 34.0f, ry + 12.0f, 1.25f, vcol, line);
                } else {
                    UI_DrawText(px + 34.0f, ry + 12.0f, 1.25f, UI_RGBA(120, 150, 158, 175),
                                idx == 0 ? "SCANNING LAN (UDP PORT 2303)..." : "---");
                }
            } else if (i == JOIN_ROW_BACK) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 12.0f, 1.45f, lcol, "< BACK >");
            }
            ry += 48.0f;
        }
        UI_DrawHintBar(s_editing_field
                           ? "TYPE TEXT   BACKSPACE: DELETE   ENTER/ESC: FINISH EDITING"
                           : "UP/DOWN: SELECT   ENTER/A: EDIT OR CONNECT   ESC/B: BACK");
    } else if (s_mode == NET_UI_CLIENT_LOBBY) {
        float px = 68.0f, py = 36.0f, pw = UI_VIRT_W - 136.0f, ph = 428.0f;
        UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 236), UI_RGBA(246, 210, 62, 245));
        const char* status = (FroggerNet_GetState() == NET_STATE_CLIENT_CONNECTING)
                                 ? "CONNECTING TO HOST..."
                                 : "CONNECTED - WAITING FOR HOST TO START";
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 14.0f, 1.75f, UI_RGBA(255, 228, 72, 255), status);
        draw_roster_cards(px + 18.0f, py + 48.0f, pw - 36.0f);

        char arena_line[96];
        snprintf(arena_line, sizeof(arena_line), "ARENA: %s", FroggerNet_GetArenaName(FroggerNet_GetSelectedMapId()));
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 174.0f, 1.45f, UI_RGBA(172, 238, 220, 245), arena_line);

        float ry = py + 206.0f;
        for (int i = 0; i < CLIENT_ROW_COUNT; i++) {
            int sel = (i == s_row);
            draw_row_hl(px + 60.0f, ry, pw - 120.0f, 38.0f, sel);
            uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
            if (i == CLIENT_ROW_SKIN) {
                int sk = FroggerNet_GetSlotSkin(FroggerNet_GetLocalSlot());
                UI_DrawText(px + 80.0f, ry + 11.0f, 1.40f, lcol, "MY FROG COLOR");
                char v[48];
                snprintf(v, sizeof(v), "< %s >", s_skin_names[sk]);
                UI_DrawTextRight(px + pw - 80.0f, ry + 11.0f, 1.40f, s_skin_colors[sk], v);
            } else if (i == CLIENT_ROW_CUSTOMIZER) {
                UI_DrawText(px + 80.0f, ry + 11.0f, 1.40f, lcol, "FROG CUSTOMIZER (RGB / MODEL / MOD)");
                UI_DrawTextRight(px + pw - 80.0f, ry + 11.0f, 1.38f,
                                 sel ? UI_RGBA(255, 236, 96, 255) : UI_RGBA(140, 230, 255, 240),
                                 "[ OPEN 3D STUDIO ]");
            } else if (i == CLIENT_ROW_READY) {
                FroggerNetSlot sl;
                FroggerNet_GetSlot(FroggerNet_GetLocalSlot(), &sl);
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 11.0f, 1.45f,
                                    sl.ready ? UI_RGBA(130, 255, 165, 255) : UI_RGBA(255, 224, 96, 255),
                                    sl.ready ? "[ STATUS: READY ]" : "[ STATUS: NOT READY ]");
            } else {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 11.0f, 1.40f, lcol, "< DISCONNECT >");
            }
            ry += 46.0f;
        }
        UI_DrawHintBar("UP/DOWN: SELECT   LEFT/RIGHT/ENTER/A: CHANGE   ESC/B: DISCONNECT");
    }
}

static void net_ingame_hud_draw(void) {
    if (!FroggerNet_IsActive()) return;

    if (FroggerNet_IsStalled()) {
        UI_DrawPanel(240.0f, 54.0f, 480.0f, 44.0f, UI_RGBA(34, 16, 12, 232), UI_RGBA(255, 180, 64, 245));
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, 68.0f, 1.6f, UI_RGBA(255, 228, 120, 255),
                            "WAITING FOR NETWORK PLAYERS...");
    }

    if (s_local_eliminated) {
        UI_DrawPanel(260.0f, 108.0f, 440.0f, 36.0f, UI_RGBA(12, 24, 38, 220), UI_RGBA(140, 210, 255, 235));
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, 120.0f, 1.45f, UI_RGBA(190, 236, 255, 255),
                            "ELIMINATED - SPECTATING PLAY-OFF");
    }

    if (FroggerWin32_IsDebugOverlay()) {
        char buf[128];
        snprintf(buf, sizeof(buf), "NET %d/%d  TICK %u  RTT %dms  DESYNC %d",
                 FroggerNet_GetLocalSlot() + 1, FroggerNet_GetPlayerCount(),
                 (unsigned)FroggerNet_GetCurrentTick(),
                 FroggerNet_GetRttMs(),
                 FroggerNet_GetDesyncCount());
        UI_DrawPanel(14.0f, 46.0f, 380.0f, 26.0f, UI_RGBA(8, 22, 34, 200), UI_RGBA(74, 196, 148, 220));
        UI_DrawText(24.0f, 54.0f, 1.15f, UI_RGBA(168, 255, 204, 255), buf);
    }
}
