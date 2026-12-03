/*
 * HD 1P-4P Control Configuration Sub-Page for Frogger (1997)
 * Renders over the live 3D Options pond using authentic 1997 PC OPT_VRAM.VLO
 * 3D-rendered Gamepad, Keyboard, X (None), and 1UP-4UP badges.
 */
#include "controls_ui.h"
#include "input_remap.h"
#include "ui_overlay.h"
#include "win32_config.h"
#include <SDL.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern int  PsyX_IsWindowFocused(void);
extern int  FroggerWin32_IsAutomatedQA(void);
extern void FroggerWin32_SaveConfig(void);
extern unsigned long Game_flags;
extern unsigned long Game_running;

enum {
    CTRL_ROW_DEVICE      = 0,
    CTRL_ROW_PRESET      = 1,
    CTRL_ROW_ACT_FIRST   = 2,
    CTRL_ROW_ACT_LAST    = CTRL_ROW_ACT_FIRST + FROGGER_ACT_COUNT - 1, /* 13 */
    CTRL_ROW_RESET_ONE   = CTRL_ROW_ACT_LAST + 1,                      /* 14 */
    CTRL_ROW_RESET_ALL   = CTRL_ROW_ACT_LAST + 2,                      /* 15 */
    CTRL_ROW_BACK        = CTRL_ROW_ACT_LAST + 3,                      /* 16 */
    CTRL_ROW_COUNT       = CTRL_ROW_BACK + 1                           /* 17 */
};

static int      s_active          = 0;
static int      s_player          = 0; /* 0..3 */
static int      s_row             = 0; /* 0..CTRL_ROW_COUNT-1 */
static int      s_col             = 0; /* 0 = Keyboard, 1 = Gamepad */
static int      s_qa_back_req     = 0;
static uint64_t s_open_tick       = 0;
static uint64_t s_perf_freq       = 0;

/* Debounced navigation state (wall-clock timed for 25 Hz / 30 Hz parity) */
enum {
    NAV_UP = 0, NAV_DOWN, NAV_LEFT, NAV_RIGHT,
    NAV_CONFIRM, NAV_BACK, NAV_TAB_PREV, NAV_TAB_NEXT,
    NAV_COUNT
};

static int      s_nav_prev[NAV_COUNT];
static double   s_nav_next_repeat[NAV_COUNT];
static int      s_ignore_esc_until_up = 0;

static double now_sec(void) {
    if (!s_perf_freq) s_perf_freq = SDL_GetPerformanceFrequency();
    if (!s_perf_freq) return 0.0;
    return (double)SDL_GetPerformanceCounter() / (double)s_perf_freq;
}

static void controls_ui_draw(void);

static int key_down(const Uint8* ks, int numkeys, SDL_Scancode sc) {
    return (ks && (int)sc > 0 && (int)sc < numkeys && ks[sc]) ? 1 : 0;
}

static void read_nav_raw(int out[NAV_COUNT]) {
    memset(out, 0, sizeof(int) * NAV_COUNT);
    int forced_pad = FroggerInput_GetForcedPad();
    int numkeys = 0;
    const Uint8* ks = SDL_GetKeyboardState(&numkeys);
    int focused = (PsyX_IsWindowFocused() || FroggerWin32_IsAutomatedQA()) ? 1 : 0;

    if (focused && ks && forced_pad < 0) {
        int alt_held = (SDL_GetModState() & KMOD_ALT) ? 1 : 0;
        if (key_down(ks, numkeys, SDL_SCANCODE_UP)    || key_down(ks, numkeys, SDL_SCANCODE_W)) out[NAV_UP]    = 1;
        if (key_down(ks, numkeys, SDL_SCANCODE_DOWN)  || key_down(ks, numkeys, SDL_SCANCODE_S)) out[NAV_DOWN]  = 1;
        if (key_down(ks, numkeys, SDL_SCANCODE_LEFT)  || key_down(ks, numkeys, SDL_SCANCODE_A)) out[NAV_LEFT]  = 1;
        if (key_down(ks, numkeys, SDL_SCANCODE_RIGHT) || key_down(ks, numkeys, SDL_SCANCODE_D)) out[NAV_RIGHT] = 1;
        if ((!alt_held && key_down(ks, numkeys, SDL_SCANCODE_RETURN)) || key_down(ks, numkeys, SDL_SCANCODE_SPACE)) out[NAV_CONFIRM] = 1;
        if (key_down(ks, numkeys, SDL_SCANCODE_ESCAPE) || key_down(ks, numkeys, SDL_SCANCODE_BACKSPACE)) out[NAV_BACK] = 1;
        if (key_down(ks, numkeys, SDL_SCANCODE_Q) || key_down(ks, numkeys, SDL_SCANCODE_PAGEUP))   out[NAV_TAB_PREV] = 1;
        if (key_down(ks, numkeys, SDL_SCANCODE_E) || key_down(ks, numkeys, SDL_SCANCODE_PAGEDOWN) ||
            key_down(ks, numkeys, SDL_SCANCODE_TAB)) out[NAV_TAB_NEXT] = 1;
    }

    /* Single-owner gamepad navigation: when forced_pad is set, honor only that pad;
     * when opened from Pause (MP-safe), poll all connected pads; otherwise P1's active pad. */
    int poll_all_pads = (forced_pad < 0 && Game_running && (Game_flags & (1u << 8))) ? 1 : 0;
    for (int p_idx = 0; p_idx < 4; p_idx++) {
        SDL_GameController* gc = NULL;
        if (forced_pad >= 0 && forced_pad <= 3) {
            if (p_idx == 0) gc = FroggerInput_GetGamepadHandle(forced_pad);
        } else if (poll_all_pads) {
            gc = FroggerInput_GetGamepadHandle(p_idx);
        } else if (p_idx == 0) {
            int p1_mode = g_frogger_cfg.controls[0].device_mode;
            if (p1_mode >= INPUT_DEV_GAMEPAD_0 && p1_mode <= INPUT_DEV_GAMEPAD_3) {
                gc = FroggerInput_GetGamepadHandle(p1_mode - INPUT_DEV_GAMEPAD_0);
            }
            if (!gc) {
                for (int i = 0; i < 4 && !gc; i++) gc = FroggerInput_GetGamepadHandle(i);
            }
        }
        if (!gc) continue;
        int lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
        int ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP)    || ly < -14000) out[NAV_UP]    = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN)  || ly >  14000) out[NAV_DOWN]  = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT)  || lx < -14000) out[NAV_LEFT]  = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx >  14000) out[NAV_RIGHT] = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A))             out[NAV_CONFIRM]  = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B) ||
            SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y))             out[NAV_BACK]     = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_LEFTSHOULDER))  out[NAV_TAB_PREV] = 1;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) out[NAV_TAB_NEXT] = 1;
    }
}

void FroggerControlsUI_Open(void) {
    s_active      = 1;
    s_player      = 0;
    s_row         = 0;
    s_col         = 0;
    s_qa_back_req = 0;
    s_ignore_esc_until_up = 0;
    if (!s_perf_freq) s_perf_freq = SDL_GetPerformanceFrequency();
    s_open_tick   = SDL_GetPerformanceCounter();

    /* Seed prev nav state from currently held inputs so entering Controls never fires an instant click */
    read_nav_raw(s_nav_prev);
    double t = now_sec();
    for (int i = 0; i < NAV_COUNT; i++) {
        s_nav_next_repeat[i] = t + 0.40;
    }

    UI_SetActiveDrawCallback(controls_ui_draw);
}

void FroggerControlsUI_Close(void) {
    FroggerInput_CancelCapture();
    s_active      = 0;
    s_qa_back_req = 0;
    UI_SetActiveDrawCallback(NULL);
}

int FroggerControlsUI_IsActive(void) {
    return s_active;
}

void FroggerControlsUI_RequestBack(void) {
    s_qa_back_req = 1;
}

static void cycle_device_mode(int player, int delta) {
    /* P1 cannot select INPUT_DEV_NONE (prevents permanent menu lockout) */
    int max_mode = (player == 0) ? INPUT_DEV_GAMEPAD_3 : INPUT_DEV_NONE;
    int count = max_mode + 1;
    int m = g_frogger_cfg.controls[player].device_mode;
    m = (m + delta + count) % count;
    g_frogger_cfg.controls[player].device_mode = m;
    FroggerWin32_SaveConfig();
}

static void cycle_ps1_preset(int player, int delta) {
    int p = (g_frogger_cfg.controls[player].ps1_preset + delta + 4) % 4;
    FroggerInput_ApplyPS1Preset(&g_frogger_cfg.controls[player], p);
    FroggerWin32_SaveConfig();
}

int FroggerControlsUI_Update(void) {
    if (!s_active) return 0;

    if (s_qa_back_req) {
        s_qa_back_req = 0;
        return 1;
    }

    /* If Press-to-Bind capture is active, let input_remap process it exclusively */
    if (FroggerInput_IsCapturing()) {
        int res = FroggerInput_UpdateCapture();
        if (res != 0) {
            /* Reseed nav state so key/button just bound or Escape used to cancel does not fire navigation */
            read_nav_raw(s_nav_prev);
            double t = now_sec();
            for (int i = 0; i < NAV_COUNT; i++) s_nav_next_repeat[i] = t + 0.35;
            if (res < 0) s_ignore_esc_until_up = 1;
            UI_ShowToast(res > 0 ? "BINDING SAVED" : "REBIND CANCELLED", 1.5);
        }
        return 0;
    }

    int raw[NAV_COUNT];
    int trig[NAV_COUNT];
    read_nav_raw(raw);
    double t = now_sec();

    if (s_ignore_esc_until_up) {
        if (!raw[NAV_BACK]) s_ignore_esc_until_up = 0;
        raw[NAV_BACK] = 0;
    }

    for (int i = 0; i < NAV_COUNT; i++) {
        trig[i] = 0;
        int repeatable = (i == NAV_UP || i == NAV_DOWN || i == NAV_LEFT || i == NAV_RIGHT);
        if (raw[i] && !s_nav_prev[i]) {
            trig[i] = 1;
            s_nav_next_repeat[i] = t + 0.35;
        } else if (raw[i] && repeatable && t >= s_nav_next_repeat[i]) {
            trig[i] = 1;
            s_nav_next_repeat[i] = t + 0.11;
        }
        s_nav_prev[i] = raw[i];
    }

    /* Mouse cursor support on Controls page (1UP-4UP tabs, Device/Preset, 12 Actions, Reset/Back) */
    {
        extern void FroggerWin32_PlayMenuHopSfx(void);
        if (UI_MouseRightClicked()) {
            UI_MouseConsumeClick();
            trig[NAV_BACK] = 1;
        } else {
            int lclick = UI_MouseLeftClicked();
            if (lclick) {
                for (int p = 0; p < 4; p++) {
                    float tx = 532.0f + (float)p * 98.0f;
                    if (UI_MouseHit(tx, 18.0f, 90.0f, 36.0f)) {
                        UI_MouseConsumeClick();
                        if (s_player != p) {
                            s_player = p;
                            FroggerWin32_PlayMenuHopSfx();
                        }
                        lclick = 0;
                        break;
                    }
                }
            }
            /* Row 0 = Device (y=75..99), Row 1 = Preset (y=103..127) */
            if (UI_MouseHit(328.0f, 75.0f, 600.0f, 24.0f)) {
                if (UI_MouseMoved() || lclick) s_row = CTRL_ROW_DEVICE;
                if (lclick) { UI_MouseConsumeClick(); trig[UI_MouseX() < 628.0f ? NAV_LEFT : NAV_RIGHT] = 1; lclick = 0; }
            } else if (UI_MouseHit(328.0f, 103.0f, 600.0f, 24.0f)) {
                if (UI_MouseMoved() || lclick) s_row = CTRL_ROW_PRESET;
                if (lclick) { UI_MouseConsumeClick(); trig[UI_MouseX() < 628.0f ? NAV_LEFT : NAV_RIGHT] = 1; lclick = 0; }
            }
            /* Rows 2..13 = all 12 remappable actions (y=154 + a*22, Keyboard x=542..718, Gamepad x=736..912) */
            for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
                float ry = 154.0f + (float)a * 22.0f;
                if (UI_MouseHit(328.0f, ry - 1.0f, 600.0f, 21.0f)) {
                    if (UI_MouseMoved() || lclick) {
                        s_row = CTRL_ROW_ACT_FIRST + a;
                        if (UI_MouseX() >= 730.0f) s_col = 1;
                        else if (UI_MouseX() >= 536.0f) s_col = 0;
                    }
                    if (lclick) { UI_MouseConsumeClick(); trig[NAV_CONFIRM] = 1; lclick = 0; }
                    break;
                }
            }
            /* Footer rows 14..16 (CTRL_ROW_RESET_ONE..CTRL_ROW_BACK: y=425 + f*22) */
            for (int f = 0; f < 3; f++) {
                float fy = 425.0f + (float)f * 22.0f;
                if (UI_MouseHit(328.0f, fy, 600.0f, 20.0f)) {
                    if (UI_MouseMoved() || lclick) s_row = CTRL_ROW_RESET_ONE + f;
                    if (lclick) { UI_MouseConsumeClick(); trig[NAV_CONFIRM] = 1; lclick = 0; }
                    break;
                }
            }
        }
    }

    if (trig[NAV_BACK]) return 1;

    if (trig[NAV_TAB_PREV]) s_player = (s_player + 3) % 4;
    if (trig[NAV_TAB_NEXT]) s_player = (s_player + 1) % 4;

    if (trig[NAV_UP])   s_row = (s_row + CTRL_ROW_COUNT - 1) % CTRL_ROW_COUNT;
    if (trig[NAV_DOWN]) s_row = (s_row + 1) % CTRL_ROW_COUNT;

    if (s_row == CTRL_ROW_DEVICE) {
        if (trig[NAV_LEFT])  cycle_device_mode(s_player, -1);
        if (trig[NAV_RIGHT] || trig[NAV_CONFIRM]) cycle_device_mode(s_player, +1);
    } else if (s_row == CTRL_ROW_PRESET) {
        if (trig[NAV_LEFT])  cycle_ps1_preset(s_player, -1);
        if (trig[NAV_RIGHT] || trig[NAV_CONFIRM]) cycle_ps1_preset(s_player, +1);
    } else if (s_row >= CTRL_ROW_ACT_FIRST && s_row <= CTRL_ROW_ACT_LAST) {
        if (trig[NAV_LEFT] || trig[NAV_RIGHT]) s_col = !s_col;
        if (trig[NAV_CONFIRM]) {
            int action = s_row - CTRL_ROW_ACT_FIRST;
            if (s_col == 1 && FroggerInput_GetGamepadCount() == 0) {
                UI_ShowToast("CONNECT A GAMEPAD TO REBIND PAD BUTTONS", 2.0);
            } else {
                FroggerInput_BeginCapture(s_player, s_col, action);
            }
        }
    } else if (s_row == CTRL_ROW_RESET_ONE && trig[NAV_CONFIRM]) {
        FroggerInput_SetPlayerDefaults(&g_frogger_cfg.controls[s_player], s_player);
        FroggerWin32_SaveConfig();
        char msg[64];
        snprintf(msg, sizeof(msg), "RESET %dUP TO DEFAULTS", s_player + 1);
        UI_ShowToast(msg, 1.8);
    } else if (s_row == CTRL_ROW_RESET_ALL && trig[NAV_CONFIRM]) {
        for (int p = 0; p < 4; p++) {
            FroggerInput_SetPlayerDefaults(&g_frogger_cfg.controls[p], p);
        }
        FroggerWin32_SaveConfig();
        UI_ShowToast("RESET ALL PLAYERS TO DEFAULTS", 1.8);
    } else if (s_row == CTRL_ROW_BACK && trig[NAV_CONFIRM]) {
        return 1;
    }

    return 0;
}

/* ============================================================================
 * Visual Rendering over Live 3D Options Pond
 * ============================================================================ */
static UiIconId resolve_player_device_icon(int player) {
    int mode = g_frogger_cfg.controls[player].device_mode;
    if (player == 0 && mode == INPUT_DEV_NONE) mode = INPUT_DEV_AUTO;
    if (mode == INPUT_DEV_NONE) return UI_ICON_NONE;
    if (mode == INPUT_DEV_KEYBOARD) return UI_ICON_KEYBOARD;
    if (mode >= INPUT_DEV_GAMEPAD_0 && mode <= INPUT_DEV_GAMEPAD_3) {
        return UI_ICON_GAMEPAD;
    }
    /* INPUT_DEV_AUTO: show Gamepad if that player's gamepad is connected, else Keyboard */
    if (player == 0) {
        return FroggerInput_IsGamepadConnected(0) ? UI_ICON_GAMEPAD : UI_ICON_KEYBOARD;
    }
    if (player == 1) {
        return FroggerInput_IsGamepadConnected(1) ? UI_ICON_GAMEPAD : UI_ICON_KEYBOARD;
    }
    return FroggerInput_IsGamepadConnected(player) ? UI_ICON_GAMEPAD : UI_ICON_NONE;
}

static void controls_ui_draw(void) {
    if (!s_active) return;

    double elapsed = 0.0;
    if (s_perf_freq > 0) {
        elapsed = (double)(SDL_GetPerformanceCounter() - s_open_tick) / (double)s_perf_freq;
    }

    /* Top Header Bar + 1UP..4UP Player Tabs */
    UI_DrawPanel(24.0f, 12.0f, UI_VIRT_W - 48.0f, 48.0f,
                 UI_RGBA(8, 24, 38, 224), UI_RGBA(246, 210, 62, 235));
    UI_DrawText(40.0f, 27.0f, 2.15f, UI_RGBA(255, 228, 72, 255), "CONTROL CONFIGURATION");

    /* 4 Player Tabs with authentic 1997 1UP..4UP sprites */
    for (int p = 0; p < 4; p++) {
        float tx = 532.0f + (float)p * 98.0f;
        float ty = 18.0f;
        int sel = (p == s_player);
        UI_DrawRect(tx, ty, 90.0f, 36.0f,
                    sel ? UI_RGBA(34, 114, 72, 245) : UI_RGBA(12, 34, 52, 200));
        UI_DrawRectOutline(tx, ty, 90.0f, 36.0f, sel ? 2.0f : 1.0f,
                           sel ? UI_RGBA(255, 234, 92, 255) : UI_RGBA(64, 120, 112, 180));
        /* Authentic 32x16 / 34x16 1UP-4UP badge scaled 1.6x */
        float bw = (p == 3) ? 54.0f : 51.0f;
        float bh = 26.0f;
        uint32_t tint = sel ? UI_RGBA(255, 255, 255, 255) : UI_RGBA(185, 205, 200, 215);
        UI_DrawIcon((UiIconId)(UI_ICON_1UP + p), tx + (90.0f - bw) * 0.5f, ty + 5.0f, bw, bh, tint);
    }

    /* Left Showcase Panel: Authentic 1997 PC 3D Device Art + Live Controller Status */
    UI_DrawPanel(24.0f, 68.0f, 286.0f, 426.0f,
                 UI_RGBA(8, 22, 36, 214), UI_RGBA(78, 170, 122, 215));

    /* Selected Player Badge above 3D icon */
    UI_DrawIcon((UiIconId)(UI_ICON_1UP + s_player), 124.0f, 80.0f, 84.0f, 40.0f, UI_RGBA(255, 255, 255, 255));

    /* Subtle pond-glow pedestal behind the 3D-rendered PC controller/keyboard/X sprite */
    UI_DrawPanel(42.0f, 128.0f, 250.0f, 168.0f,
                 UI_RGBA(6, 36, 48, 205), UI_RGBA(88, 186, 134, 190));

    float bob_y = (float)(sin(elapsed * 2.4) * 5.0);
    UiIconId dev_icon = resolve_player_device_icon(s_player);
    UI_DrawIcon(dev_icon, 55.0f, 141.0f + bob_y, 224.0f, 142.0f, UI_RGBA(255, 255, 255, 255));

    /* Active Device Label */
    const FroggerPlayerInputCfg* pcfg = &g_frogger_cfg.controls[s_player];
    UI_DrawTextCentered(167.0f, 306.0f, 1.35f, UI_RGBA(150, 240, 175, 255),
                        FroggerInput_GetDeviceModeName(s_player, pcfg->device_mode));

    static const char* const k_preset_names[4] = {
        "PS1 PRESET 1: CLASSIC",
        "PS1 PRESET 2: SHOULDER",
        "PS1 PRESET 3: CIRCLE JUMP",
        "PS1 PRESET 4: CROSS TONGUE"
    };
    UI_DrawTextCentered(167.0f, 326.0f, 1.15f, UI_RGBA(224, 232, 180, 245),
                        k_preset_names[pcfg->ps1_preset & 3]);

    /* Connected Gamepads List */
    UI_DrawRect(38.0f, 348.0f, 258.0f, 2.0f, UI_RGBA(64, 132, 114, 170));
    UI_DrawText(42.0f, 358.0f, 1.25f, UI_RGBA(255, 224, 86, 255), "CONNECTED GAMEPADS:");

    int pad_count = FroggerInput_GetGamepadCount();
    if (pad_count == 0) {
        UI_DrawText(42.0f, 382.0f, 1.15f, UI_RGBA(170, 198, 204, 220), "NONE DETECTED");
        UI_DrawText(42.0f, 400.0f, 1.05f, UI_RGBA(140, 176, 184, 200), "PLUG IN XBOX / PS / USB");
        UI_DrawText(42.0f, 415.0f, 1.05f, UI_RGBA(140, 176, 184, 200), "CONTROLLER AT ANY TIME");
    } else {
        for (int i = 0; i < 4; i++) {
            char line[40];
            if (FroggerInput_IsGamepadConnected(i)) {
                snprintf(line, sizeof(line), "PAD %d: %.22s", i + 1, FroggerInput_GetGamepadName(i));
                UI_DrawText(42.0f, 380.0f + (float)i * 18.0f, 1.10f, UI_RGBA(150, 244, 170, 255), line);
            } else {
                snprintf(line, sizeof(line), "PAD %d: ---", i + 1);
                UI_DrawText(42.0f, 380.0f + (float)i * 18.0f, 1.10f, UI_RGBA(110, 140, 152, 190), line);
            }
        }
    }

    UI_DrawTextCentered(167.0f, 466.0f, 1.05f, UI_RGBA(144, 210, 188, 225),
                        UI_ArePCIconsLoaded() ? "1997 PC OPT_VRAM.VLO ART" : "BUILT-IN VECTOR ICON SET");

    /* Right Panel: Device, Preset, 12 Action Bindings, Reset & Back */
    UI_DrawPanel(320.0f, 68.0f, 616.0f, 426.0f,
                 UI_RGBA(8, 22, 36, 220), UI_RGBA(78, 170, 122, 215));

    int cap_p = -1, cap_pad = 0, cap_act = -1;
    int is_cap = FroggerInput_GetCaptureInfo(&cap_p, &cap_pad, &cap_act);

    /* Row 0: DEVICE */
    {
        int sel = (s_row == CTRL_ROW_DEVICE);
        if (sel) UI_DrawRect(328.0f, 75.0f, 600.0f, 24.0f, UI_RGBA(26, 86, 62, 225));
        UI_DrawText(340.0f, 81.0f, 1.45f, sel ? UI_RGBA(255, 240, 100, 255) : UI_RGBA(210, 236, 226, 255), "DEVICE");
        char val[48];
        snprintf(val, sizeof(val), "<  %s  >", FroggerInput_GetDeviceModeName(s_player, pcfg->device_mode));
        UI_DrawTextCentered(724.0f, 81.0f, 1.40f, sel ? UI_RGBA(140, 255, 165, 255) : UI_RGBA(230, 244, 240, 255), val);
    }

    /* Row 1: PS1 PAD PRESET */
    {
        int sel = (s_row == CTRL_ROW_PRESET);
        if (sel) UI_DrawRect(328.0f, 103.0f, 600.0f, 24.0f, UI_RGBA(26, 86, 62, 225));
        UI_DrawText(340.0f, 109.0f, 1.45f, sel ? UI_RGBA(255, 240, 100, 255) : UI_RGBA(210, 236, 226, 255), "PS1 PAD PRESET");
        char val[48];
        snprintf(val, sizeof(val), "<  %s  >", k_preset_names[pcfg->ps1_preset & 3]);
        UI_DrawTextCentered(724.0f, 109.0f, 1.30f, sel ? UI_RGBA(140, 255, 165, 255) : UI_RGBA(230, 244, 240, 255), val);
    }

    /* Column Headers */
    UI_DrawRect(332.0f, 132.0f, 592.0f, 1.5f, UI_RGBA(70, 138, 118, 175));
    UI_DrawText(340.0f, 138.0f, 1.20f, UI_RGBA(255, 220, 82, 245), "ACTION");
    UI_DrawTextCentered(630.0f, 138.0f, 1.20f, UI_RGBA(255, 220, 82, 245), "KEYBOARD");
    UI_DrawTextCentered(824.0f, 138.0f, 1.20f, UI_RGBA(255, 220, 82, 245), "GAMEPAD");

    /* 12 Remappable Action Rows */
    for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
        int r_idx = CTRL_ROW_ACT_FIRST + a;
        float ry = 154.0f + (float)a * 22.0f;
        int row_sel = (s_row == r_idx);
        if (row_sel) {
            UI_DrawRect(328.0f, ry - 1.0f, 600.0f, 21.0f, UI_RGBA(22, 68, 54, 195));
        } else if (a & 1) {
            UI_DrawRect(328.0f, ry - 1.0f, 600.0f, 21.0f, UI_RGBA(12, 30, 46, 110));
        }

        UI_DrawText(340.0f, ry + 4.0f, 1.30f,
                    row_sel ? UI_RGBA(255, 242, 116, 255) : UI_RGBA(214, 236, 232, 245),
                    FroggerInput_GetActionName(a));

        int kb_cap  = (is_cap && cap_p == s_player && !cap_pad && cap_act == a);
        int pad_cap = (is_cap && cap_p == s_player &&  cap_pad && cap_act == a);
        char kb_str[32], pad_str[32];
        if (kb_cap)  snprintf(kb_str,  sizeof(kb_str),  "PRESS KEY...");
        else         FroggerInput_FormatKeyName(pcfg->kb_keys[a], kb_str, sizeof(kb_str));
        if (pad_cap) snprintf(pad_str, sizeof(pad_str), "PRESS BTN...");
        else         FroggerInput_FormatPadBindName(pcfg->pad_binds[a], pad_str, sizeof(pad_str));

        UI_DrawKeyBadge(542.0f, ry, 176.0f, 19.0f, kb_str,  row_sel && s_col == 0, kb_cap);
        UI_DrawKeyBadge(736.0f, ry, 176.0f, 19.0f, pad_str, row_sel && s_col == 1, pad_cap);
    }

    /* Footer Utility Rows */
    UI_DrawRect(332.0f, 420.0f, 592.0f, 1.5f, UI_RGBA(70, 138, 118, 175));
    const char* footer_labels[3] = {
        "RESET THIS PLAYER TO DEFAULTS",
        "RESET ALL PLAYERS TO DEFAULTS",
        "BACK TO OPTIONS"
    };
    for (int f = 0; f < 3; f++) {
        int r_idx = CTRL_ROW_RESET_ONE + f;
        float fy = 425.0f + (float)f * 22.0f;
        int sel = (s_row == r_idx);
        if (sel) {
            UI_DrawRect(328.0f, fy, 600.0f, 20.0f,
                        f == 2 ? UI_RGBA(36, 108, 68, 235) : UI_RGBA(102, 58, 24, 225));
            UI_DrawRectOutline(328.0f, fy, 600.0f, 20.0f, 1.5f, UI_RGBA(255, 232, 92, 255));
        }
        UI_DrawTextCentered(628.0f, fy + 5.0f, 1.30f,
                            sel ? UI_RGBA(255, 248, 140, 255) : UI_RGBA(216, 236, 228, 245),
                            footer_labels[f]);
    }

    /* Bottom Hint Bar */
    if (is_cap) {
        UI_DrawHintBar(cap_pad
            ? "PRESS ANY GAMEPAD BUTTON OR TRIGGER TO BIND   |   ESC: CANCEL"
            : "PRESS ANY KEYBOARD KEY TO BIND (F1-F12 RESERVED)   |   ESC: CANCEL");
    } else {
        UI_DrawHintBar("UP/DOWN: ROW  |  LEFT/RIGHT: COL/VALUE  |  ENTER/A: REBIND  |  TAB/LB/RB: PLAYER  |  ESC/B: BACK");
    }
}
