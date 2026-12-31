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
static int      s_ctrl_page       = 0; /* 0 = Main, 1 = Rebind 1/2 (acts 0..5), 2 = Rebind 2/2 (acts 6..11) */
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
    s_ctrl_page   = 0;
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

    /* Mouse cursor support synced to s_ctrl_page (0=Main, 1=Rebind 1/2, 2=Rebind 2/2) */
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
            if (s_ctrl_page == 0) {
                float ry0 = 118.0f, rh = 56.0f;
                for (int i = 0; i < 6; i++) {
                    if (UI_MouseHit(340.0f, ry0 + (float)i * rh, 580.0f, rh - 6.0f)) {
                        if (UI_MouseMoved() || lclick) s_row = i;
                        if (lclick) {
                            UI_MouseConsumeClick();
                            if (i <= 1) trig[UI_MouseX() < 640.0f ? NAV_LEFT : NAV_RIGHT] = 1;
                            else trig[NAV_CONFIRM] = 1;
                        }
                        break;
                    }
                }
            } else {
                float ry0 = 132.0f, rh = 44.0f;
                for (int k = 0; k < 6; k++) {
                    if (UI_MouseHit(300.0f, ry0 + (float)k * rh, 630.0f, rh - 4.0f)) {
                        if (UI_MouseMoved() || lclick) {
                            s_row = k;
                            if (UI_MouseX() >= 736.0f) s_col = 1;
                            else if (UI_MouseX() >= 530.0f) s_col = 0;
                        }
                        if (lclick) { UI_MouseConsumeClick(); trig[NAV_CONFIRM] = 1; }
                        break;
                    }
                }
                for (int k = 6; k < 8; k++) {
                    float fy = ry0 + (float)k * rh + 6.0f;
                    if (UI_MouseHit(300.0f, fy, 630.0f, 38.0f)) {
                        if (UI_MouseMoved() || lclick) s_row = k;
                        if (lclick) { UI_MouseConsumeClick(); trig[NAV_CONFIRM] = 1; }
                        break;
                    }
                }
            }
        }
    }

    if (trig[NAV_BACK]) {
        if (s_ctrl_page != 0) {
            s_ctrl_page = 0;
            s_row = 2;
            return 0;
        }
        return 1;
    }

    if (trig[NAV_TAB_PREV]) s_player = (s_player + 3) % 4;
    if (trig[NAV_TAB_NEXT]) s_player = (s_player + 1) % 4;

    int rc = (s_ctrl_page == 0) ? 6 : 8;
    if (trig[NAV_UP])   s_row = (s_row + rc - 1) % rc;
    if (trig[NAV_DOWN]) s_row = (s_row + 1) % rc;

    if (s_ctrl_page == 0) {
        if (s_row == 0) {
            if (trig[NAV_LEFT])  cycle_device_mode(s_player, -1);
            if (trig[NAV_RIGHT] || trig[NAV_CONFIRM]) cycle_device_mode(s_player, +1);
        } else if (s_row == 1) {
            if (trig[NAV_LEFT])  cycle_ps1_preset(s_player, -1);
            if (trig[NAV_RIGHT] || trig[NAV_CONFIRM]) cycle_ps1_preset(s_player, +1);
        } else if (s_row == 2 && trig[NAV_CONFIRM]) {
            s_ctrl_page = 1;
            s_row = 0;
            s_col = 0;
        } else if (s_row == 3 && trig[NAV_CONFIRM]) {
            FroggerInput_SetPlayerDefaults(&g_frogger_cfg.controls[s_player], s_player);
            FroggerWin32_SaveConfig();
            UI_ShowToast("PLAYER RESET", 1.6);
        } else if (s_row == 4 && trig[NAV_CONFIRM]) {
            for (int p = 0; p < 4; p++) {
                FroggerInput_SetPlayerDefaults(&g_frogger_cfg.controls[p], p);
            }
            FroggerWin32_SaveConfig();
            UI_ShowToast("ALL PLAYERS RESET", 1.6);
        } else if (s_row == 5 && trig[NAV_CONFIRM]) {
            return 1;
        }
    } else {
        int base_act = (s_ctrl_page == 1) ? 0 : 6;
        if (s_row >= 0 && s_row < 6) {
            if (trig[NAV_LEFT] || trig[NAV_RIGHT]) s_col = !s_col;
            if (trig[NAV_CONFIRM]) {
                int action = base_act + s_row;
                if (s_col == 1 && FroggerInput_GetGamepadCount() == 0) {
                    UI_ShowToast("NO GAMEPAD", 1.8);
                } else {
                    FroggerInput_BeginCapture(s_player, s_col, action);
                }
            }
        } else if (s_row == 6 && trig[NAV_CONFIRM]) {
            s_ctrl_page = (s_ctrl_page == 1) ? 2 : 1;
            s_row = 0;
        } else if (s_row == 7 && trig[NAV_CONFIRM]) {
            s_ctrl_page = 0;
            s_row = 2;
        }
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

    /* Top Header + 1UP..4UP Player Tabs */
    const char* title = (s_ctrl_page == 0) ? "CONTROLS"
                      : (s_ctrl_page == 1) ? "REBIND 1/2"
                                           : "REBIND 2/2";
    UI_DrawTextOutlined(40.0f, 22.0f, 2.25f, UI_COL_WHITE, UI_COL_BLACK, title);

    for (int p = 0; p < 4; p++) {
        float tx = 532.0f + (float)p * 98.0f;
        float ty = 18.0f;
        int sel = (p == s_player);
        float bw = (p == 3) ? 54.0f : 51.0f;
        float bh = 26.0f;
        uint32_t tint = sel ? UI_RGBA(255, 255, 255, 255) : UI_RGBA(175, 175, 175, 195);
        if (sel) {
            UI_DrawTextSelected(tx - 4.0f, ty + 8.0f, 1.65f, ">");
            UI_DrawRect(tx + (90.0f - bw) * 0.5f, ty + 33.0f, bw, 4.0f, UI_COL_BLACK);
            UI_DrawRect(tx + (90.0f - bw) * 0.5f + 1.0f, ty + 34.0f, bw - 2.0f, 2.0f, UI_COL_SELECT);
        }
        UI_DrawIcon((UiIconId)(UI_ICON_1UP + p), tx + (90.0f - bw) * 0.5f, ty + 5.0f, bw, bh, tint);
    }

    const FroggerPlayerInputCfg* pcfg = &g_frogger_cfg.controls[s_player];
    static const char* const k_preset_names[4] = {
        "CLASSIC", "SHOULDER", "CIRCLE JUMP", "CROSS TONGUE"
    };

    /* Left Showcase: Floating 1997 PC 3D Device Art */
    UI_DrawIcon((UiIconId)(UI_ICON_1UP + s_player), 116.0f, 88.0f, 84.0f, 40.0f, UI_RGBA(255, 255, 255, 255));
    float bob_y = (float)(sin(elapsed * 2.4) * 5.0);
    UI_DrawIcon(resolve_player_device_icon(s_player), 48.0f, 150.0f + bob_y, 220.0f, 140.0f, UI_RGBA(255, 255, 255, 255));

    int pad_count = FroggerInput_GetGamepadCount();
    char pad_line[32];
    snprintf(pad_line, sizeof(pad_line), pad_count > 0 ? "PADS %d" : "NO PADS", pad_count);
    UI_DrawTextCenteredOutlined(158.0f, 322.0f, 1.55f, pad_count > 0 ? UI_COL_WHITE : UI_COL_DIM, UI_COL_BLACK, pad_line);

    if (s_ctrl_page == 0) {
        /* Main Controls: 6 BIG rows on right */
        float lx = 368.0f, rx = 912.0f, ry = 122.0f, rh = 56.0f, sc = 1.88f;
        const char* dev = FroggerInput_GetDeviceModeName(s_player, pcfg->device_mode);
        const char* short_dev = strstr(dev, "AUTO") ? "AUTO" : (strstr(dev, "KEY") ? "KEYBOARD" : dev);
        const char* labels[6] = { "DEVICE", "PRESET", "REBIND KEYS", "RESET PLAYER", "RESET ALL", "BACK" };
        const char* vals[6]   = { short_dev, k_preset_names[pcfg->ps1_preset & 3], "OPEN", "", "", "" };

        for (int i = 0; i < 6; i++) {
            int sel = (s_row == i);
            float y = ry + (float)i * rh;
            if (i >= 2) {
                char buf[48];
                snprintf(buf, sizeof(buf), sel ? "> %s" : "%s", labels[i]);
                if (sel) UI_DrawTextCenteredSelected((lx + rx) * 0.5f, y, sc, buf);
                else     UI_DrawTextCenteredOutlined((lx + rx) * 0.5f, y, sc, UI_COL_WHITE, UI_COL_BLACK, buf);
            } else {
                if (sel) {
                    UI_DrawTextSelected(lx - 26.0f, y, sc, ">");
                    UI_DrawTextSelected(lx, y, sc, labels[i]);
                    UI_DrawTextRightSelected(rx, y, sc, vals[i]);
                } else {
                    UI_DrawTextOutlined(lx, y, sc, UI_COL_WHITE, UI_COL_BLACK, labels[i]);
                    UI_DrawTextRightOutlined(rx, y, sc, UI_COL_WHITE, UI_COL_BLACK, vals[i]);
                }
            }
        }
        return;
    }

    /* Rebind Page 1/2 or 2/2: 6 big rows + Next/Prev + Back */
    int cap_p = -1, cap_pad = 0, cap_act = -1;
    int is_cap = FroggerInput_GetCaptureInfo(&cap_p, &cap_pad, &cap_act);
    int base_act = (s_ctrl_page == 1) ? 0 : 6;

    UI_DrawTextOutlined(316.0f, 92.0f, 1.50f, UI_COL_WHITE, UI_COL_BLACK, "ACTION");
    UI_DrawTextCenteredOutlined(628.0f, 92.0f, 1.50f, UI_COL_WHITE, UI_COL_BLACK, "KEYS");
    UI_DrawTextCenteredOutlined(830.0f, 92.0f, 1.50f, UI_COL_WHITE, UI_COL_BLACK, "PAD");

    float ry0 = 134.0f, rh = 44.0f, sc = 1.55f;
    for (int k = 0; k < 6; k++) {
        int a = base_act + k;
        float y = ry0 + (float)k * rh;
        int row_sel = (s_row == k);
        if (row_sel) {
            UI_DrawTextSelected(294.0f, y + 6.0f, sc, ">");
            UI_DrawTextSelected(316.0f, y + 6.0f, sc, FroggerInput_GetActionName(a));
        } else {
            UI_DrawTextOutlined(316.0f, y + 6.0f, sc, UI_COL_WHITE, UI_COL_BLACK, FroggerInput_GetActionName(a));
        }

        int kb_cap  = (is_cap && cap_p == s_player && !cap_pad && cap_act == a);
        int pad_cap = (is_cap && cap_p == s_player &&  cap_pad && cap_act == a);
        char kb_str[32], pad_str[32];
        if (kb_cap)  snprintf(kb_str,  sizeof(kb_str),  "PRESS");
        else         FroggerInput_FormatKeyName(pcfg->kb_keys[a], kb_str, sizeof(kb_str));
        if (pad_cap) snprintf(pad_str, sizeof(pad_str), "PRESS");
        else         FroggerInput_FormatPadBindName(pcfg->pad_binds[a], pad_str, sizeof(pad_str));

        UI_DrawKeyBadge(536.0f, y, 184.0f, 34.0f, kb_str,  row_sel && s_col == 0, kb_cap);
        UI_DrawKeyBadge(738.0f, y, 184.0f, 34.0f, pad_str, row_sel && s_col == 1, pad_cap);
    }

    const char* next_lbl = (s_ctrl_page == 1) ? "NEXT PAGE" : "PREV PAGE";
    for (int f = 0; f < 2; f++) {
        int r_idx = 6 + f;
        float fy = ry0 + (float)r_idx * rh + 10.0f;
        int sel = (s_row == r_idx);
        char buf[32];
        snprintf(buf, sizeof(buf), sel ? "> %s" : "%s", f == 0 ? next_lbl : "BACK");
        if (sel) UI_DrawTextCenteredSelected(628.0f, fy, 1.75f, buf);
        else     UI_DrawTextCenteredOutlined(628.0f, fy, 1.75f, UI_COL_WHITE, UI_COL_BLACK, buf);
    }
}
