/*
 * Unified 1P-4P Native SDL2 Input Manager & Press-to-Bind Remapper for Frogger (1997)
 * Single owner of SDL2 GameControllers 0..3 and Keyboard -> MRInput[0..7] mapping.
 */
#include "input_remap.h"
#include "win32_config.h"
#include "controls_ui.h"
#include "net_tcp.h"
#include "mr_all.h"
#include "gamesys.h"
#include <SDL.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern MR_USHORT MRInput_default_map[];
extern MR_LONG   Frog_input_ports[];
extern MR_ULONG  Frog_current_control_methods[];

extern int  PsyX_IsWindowFocused(void);
extern int  g_psyx_suppress_alt_enter;
extern int  FroggerWin32_IsAutomatedQA(void);
extern void FroggerWin32_SaveConfig(void);
extern int  FroggerMenuUI_BlocksGameInput(void);

static SDL_GameController* s_pads[4]        = { NULL, NULL, NULL, NULL };
static uint32_t            s_prev_mapped[4] = { 0, 0, 0, 0 };
static uint32_t            s_net_prev_mapped[4] = { 0, 0, 0, 0 };
static uint16_t            s_net_local_latch    = 0;
static int                 s_net_prev_pause     = 0;
static int                 s_forced_pad         = -1;
static int                 s_inited         = 0;
static int                 s_mtap_active    = 0;
static int                 s_rescan_counter = 0;
static uint16_t            s_qa_inject_mask = 0;

/* Capture state */
static int s_cap_active       = 0;
static int s_cap_player       = 0;
static int s_cap_is_pad       = 0;
static int s_cap_action       = 0;
static int s_cap_wait_release = 0;

/* ============================================================================
 * Validation, Defaults & PS1 Presets
 * ============================================================================ */
int FroggerInput_SanitizeScancode(int scancode) {
    if (scancode < 0 || scancode >= SDL_NUM_SCANCODES) return 0;
    return scancode;
}

int FroggerInput_SanitizePadBind(int bind) {
    if (bind == FROGGER_PAD_UNBOUND) return FROGGER_PAD_UNBOUND;
    if (bind >= 0 && bind < SDL_CONTROLLER_BUTTON_MAX) return bind;
    if ((bind & 0xF000) == FROGGER_PAD_AXIS_POS || (bind & 0xF000) == FROGGER_PAD_AXIS_NEG) {
        int axis = bind & 0x0FFF;
        if (axis >= 0 && axis < SDL_CONTROLLER_AXIS_MAX) return bind;
    }
    return FROGGER_PAD_UNBOUND;
}

void FroggerInput_ApplyPS1Preset(FroggerPlayerInputCfg* cfg, int preset) {
    if (!cfg) return;
    if (preset < 0 || preset > 3) preset = 0;
    cfg->ps1_preset = preset;

    /* Shared across all 4 classic presets */
    cfg->pad_binds[FROGGER_ACT_UP]        = SDL_CONTROLLER_BUTTON_DPAD_UP;
    cfg->pad_binds[FROGGER_ACT_DOWN]      = SDL_CONTROLLER_BUTTON_DPAD_DOWN;
    cfg->pad_binds[FROGGER_ACT_LEFT]      = SDL_CONTROLLER_BUTTON_DPAD_LEFT;
    cfg->pad_binds[FROGGER_ACT_RIGHT]     = SDL_CONTROLLER_BUTTON_DPAD_RIGHT;
    cfg->pad_binds[FROGGER_ACT_CAM_LEFT]  = FROGGER_PAD_AXIS_POS | SDL_CONTROLLER_AXIS_TRIGGERLEFT;
    cfg->pad_binds[FROGGER_ACT_CAM_RIGHT] = FROGGER_PAD_AXIS_POS | SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    cfg->pad_binds[FROGGER_ACT_PAUSE]     = SDL_CONTROLLER_BUTTON_START;
    cfg->pad_binds[FROGGER_ACT_SELECT]    = SDL_CONTROLLER_BUTTON_BACK;

    switch (preset) {
        default:
        case 0: /* Preset 1: Classic Default */
            cfg->pad_binds[FROGGER_ACT_SUPERJUMP] = SDL_CONTROLLER_BUTTON_A;
            cfg->pad_binds[FROGGER_ACT_TONGUE]    = SDL_CONTROLLER_BUTTON_X;
            cfg->pad_binds[FROGGER_ACT_CROAK]     = SDL_CONTROLLER_BUTTON_B;
            cfg->pad_binds[FROGGER_ACT_BACK]      = SDL_CONTROLLER_BUTTON_Y;
            break;
        case 1: /* Preset 2: Shoulder Tongue */
            cfg->pad_binds[FROGGER_ACT_SUPERJUMP] = SDL_CONTROLLER_BUTTON_A;
            cfg->pad_binds[FROGGER_ACT_TONGUE]    = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
            cfg->pad_binds[FROGGER_ACT_CROAK]     = SDL_CONTROLLER_BUTTON_B;
            cfg->pad_binds[FROGGER_ACT_BACK]      = SDL_CONTROLLER_BUTTON_Y;
            break;
        case 2: /* Preset 3: Circle Jump */
            cfg->pad_binds[FROGGER_ACT_SUPERJUMP] = SDL_CONTROLLER_BUTTON_B;
            cfg->pad_binds[FROGGER_ACT_TONGUE]    = SDL_CONTROLLER_BUTTON_Y;
            cfg->pad_binds[FROGGER_ACT_CROAK]     = SDL_CONTROLLER_BUTTON_A;
            cfg->pad_binds[FROGGER_ACT_BACK]      = SDL_CONTROLLER_BUTTON_X;
            break;
        case 3: /* Preset 4: Cross Tongue */
            cfg->pad_binds[FROGGER_ACT_SUPERJUMP] = SDL_CONTROLLER_BUTTON_B;
            cfg->pad_binds[FROGGER_ACT_TONGUE]    = SDL_CONTROLLER_BUTTON_A;
            cfg->pad_binds[FROGGER_ACT_CROAK]     = SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
            cfg->pad_binds[FROGGER_ACT_BACK]      = SDL_CONTROLLER_BUTTON_Y;
            break;
    }
}

void FroggerInput_SetPlayerDefaults(FroggerPlayerInputCfg* cfg, int player) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
        cfg->kb_keys[a]   = 0;
        cfg->pad_binds[a] = FROGGER_PAD_UNBOUND;
    }

    FroggerInput_ApplyPS1Preset(cfg, 0);

    switch (player) {
        case 0:
            cfg->device_mode = INPUT_DEV_AUTO;
            cfg->kb_keys[FROGGER_ACT_UP]        = SDL_SCANCODE_UP;
            cfg->kb_keys[FROGGER_ACT_DOWN]      = SDL_SCANCODE_DOWN;
            cfg->kb_keys[FROGGER_ACT_LEFT]      = SDL_SCANCODE_LEFT;
            cfg->kb_keys[FROGGER_ACT_RIGHT]     = SDL_SCANCODE_RIGHT;
            cfg->kb_keys[FROGGER_ACT_SUPERJUMP] = SDL_SCANCODE_SPACE;
            cfg->kb_keys[FROGGER_ACT_TONGUE]    = SDL_SCANCODE_Z;
            cfg->kb_keys[FROGGER_ACT_CROAK]     = SDL_SCANCODE_X;
            cfg->kb_keys[FROGGER_ACT_CAM_LEFT]  = SDL_SCANCODE_Q;
            cfg->kb_keys[FROGGER_ACT_CAM_RIGHT] = SDL_SCANCODE_E;
            cfg->kb_keys[FROGGER_ACT_PAUSE]     = SDL_SCANCODE_RETURN;
            cfg->kb_keys[FROGGER_ACT_BACK]      = SDL_SCANCODE_LSHIFT;
            cfg->kb_keys[FROGGER_ACT_SELECT]    = SDL_SCANCODE_ESCAPE;
            break;
        case 1:
            cfg->device_mode = INPUT_DEV_AUTO;
            cfg->kb_keys[FROGGER_ACT_UP]        = SDL_SCANCODE_I;
            cfg->kb_keys[FROGGER_ACT_DOWN]      = SDL_SCANCODE_K;
            cfg->kb_keys[FROGGER_ACT_LEFT]      = SDL_SCANCODE_J;
            cfg->kb_keys[FROGGER_ACT_RIGHT]     = SDL_SCANCODE_L;
            cfg->kb_keys[FROGGER_ACT_SUPERJUMP] = SDL_SCANCODE_RSHIFT;
            cfg->kb_keys[FROGGER_ACT_TONGUE]    = SDL_SCANCODE_RCTRL;
            cfg->kb_keys[FROGGER_ACT_CROAK]     = SDL_SCANCODE_M;
            cfg->kb_keys[FROGGER_ACT_CAM_LEFT]  = SDL_SCANCODE_U;
            cfg->kb_keys[FROGGER_ACT_CAM_RIGHT] = SDL_SCANCODE_O;
            cfg->kb_keys[FROGGER_ACT_PAUSE]     = SDL_SCANCODE_P;
            cfg->kb_keys[FROGGER_ACT_BACK]      = SDL_SCANCODE_SLASH;
            cfg->kb_keys[FROGGER_ACT_SELECT]    = SDL_SCANCODE_BACKSPACE;
            break;
        case 2:
            cfg->device_mode = INPUT_DEV_GAMEPAD_2;
            cfg->kb_keys[FROGGER_ACT_UP]        = SDL_SCANCODE_KP_8;
            cfg->kb_keys[FROGGER_ACT_DOWN]      = SDL_SCANCODE_KP_5;
            cfg->kb_keys[FROGGER_ACT_LEFT]      = SDL_SCANCODE_KP_4;
            cfg->kb_keys[FROGGER_ACT_RIGHT]     = SDL_SCANCODE_KP_6;
            cfg->kb_keys[FROGGER_ACT_SUPERJUMP] = SDL_SCANCODE_KP_0;
            cfg->kb_keys[FROGGER_ACT_TONGUE]    = SDL_SCANCODE_KP_1;
            cfg->kb_keys[FROGGER_ACT_CROAK]     = SDL_SCANCODE_KP_2;
            cfg->kb_keys[FROGGER_ACT_CAM_LEFT]  = SDL_SCANCODE_KP_7;
            cfg->kb_keys[FROGGER_ACT_CAM_RIGHT] = SDL_SCANCODE_KP_9;
            cfg->kb_keys[FROGGER_ACT_PAUSE]     = SDL_SCANCODE_KP_ENTER;
            cfg->kb_keys[FROGGER_ACT_BACK]      = SDL_SCANCODE_KP_3;
            cfg->kb_keys[FROGGER_ACT_SELECT]    = SDL_SCANCODE_KP_MINUS;
            break;
        default:
            cfg->device_mode = INPUT_DEV_GAMEPAD_3;
            break;
    }
}

/* ============================================================================
 * Single-Owner SDL2 GameController Management
 * ============================================================================ */
static void scan_controllers(void) {
    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) return;

    for (int i = 0; i < 4; i++) {
        if (s_pads[i] && !SDL_GameControllerGetAttached(s_pads[i])) {
            SDL_GameControllerClose(s_pads[i]);
            s_pads[i] = NULL;
        }
    }

    int count = SDL_NumJoysticks();
    for (int j = 0; j < count; j++) {
        if (!SDL_IsGameController(j)) continue;
        SDL_JoystickID jid = SDL_JoystickGetDeviceInstanceID(j);
        int already = 0;
        for (int k = 0; k < 4; k++) {
            if (s_pads[k]) {
                SDL_Joystick* joy = SDL_GameControllerGetJoystick(s_pads[k]);
                if (joy && SDL_JoystickInstanceID(joy) == jid) {
                    already = 1;
                    break;
                }
            }
        }
        if (already) continue;
        for (int k = 0; k < 4; k++) {
            if (!s_pads[k]) {
                s_pads[k] = SDL_GameControllerOpen(j);
                break;
            }
        }
    }
}

void FroggerInput_Init(void) {
    if (s_inited) return;
    s_inited = 1;
    memset(s_pads, 0, sizeof(s_pads));
    memset(s_prev_mapped, 0, sizeof(s_prev_mapped));
    s_mtap_active = 0;
    s_rescan_counter = 0;
    FroggerInput_CancelCapture();

    if (!SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
        SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER);
    }
    scan_controllers();
}

void FroggerInput_Shutdown(void) {
    FroggerInput_CancelCapture();
    if (SDL_WasInit(SDL_INIT_GAMECONTROLLER)) {
        for (int i = 0; i < 4; i++) {
            if (s_pads[i]) {
                SDL_GameControllerClose(s_pads[i]);
                s_pads[i] = NULL;
            }
        }
    } else {
        memset(s_pads, 0, sizeof(s_pads));
    }
    memset(s_prev_mapped, 0, sizeof(s_prev_mapped));
    s_inited = 0;
}

int FroggerInput_GetGamepadCount(void) {
    int n = 0;
    for (int i = 0; i < 4; i++) {
        if (s_pads[i] && SDL_GameControllerGetAttached(s_pads[i])) n++;
    }
    return n;
}

int FroggerInput_IsGamepadConnected(int pad_idx) {
    if (pad_idx < 0 || pad_idx >= 4) return 0;
    return (s_pads[pad_idx] && SDL_GameControllerGetAttached(s_pads[pad_idx])) ? 1 : 0;
}

const char* FroggerInput_GetGamepadName(int pad_idx) {
    if (pad_idx < 0 || pad_idx >= 4) return "Disconnected";
    if (!s_pads[pad_idx] || !SDL_GameControllerGetAttached(s_pads[pad_idx])) return "Disconnected";
    const char* name = SDL_GameControllerName(s_pads[pad_idx]);
    return (name && name[0]) ? name : "Gamepad";
}

SDL_GameController* FroggerInput_GetGamepadHandle(int pad_idx) {
    if (pad_idx < 0 || pad_idx >= 4) return NULL;
    if (!s_pads[pad_idx] || !SDL_GameControllerGetAttached(s_pads[pad_idx])) return NULL;
    return s_pads[pad_idx];
}

/* ============================================================================
 * Action Bit Mapping & Hardware Reading
 * ============================================================================ */
static uint16_t action_to_psx_bit(int action) {
    switch (action) {
        case FROGGER_ACT_UP:        return MR_IPPSX_UP;
        case FROGGER_ACT_DOWN:      return MR_IPPSX_DOWN;
        case FROGGER_ACT_LEFT:      return MR_IPPSX_LEFT;
        case FROGGER_ACT_RIGHT:     return MR_IPPSX_RIGHT;
        case FROGGER_ACT_SUPERJUMP: return MR_IPPSX_CROSS;
        case FROGGER_ACT_TONGUE:    return MR_IPPSX_SQUARE;
        case FROGGER_ACT_CROAK:     return MR_IPPSX_CIRCLE;
        case FROGGER_ACT_CAM_LEFT:  return MR_IPPSX_L2;
        case FROGGER_ACT_CAM_RIGHT: return MR_IPPSX_R2;
        case FROGGER_ACT_PAUSE:     return MR_IPPSX_START;
        case FROGGER_ACT_BACK:      return MR_IPPSX_TRIANGLE;
        case FROGGER_ACT_SELECT:    return MR_IPPSX_SELECT;
        default:                    return 0;
    }
}

static int is_pad_bind_pressed(SDL_GameController* gc, int bind) {
    if (!gc || bind == FROGGER_PAD_UNBOUND) return 0;
    if (bind >= 0 && bind < SDL_CONTROLLER_BUTTON_MAX) {
        return SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)bind) ? 1 : 0;
    }
    int flag = bind & 0xF000;
    int axis = bind & 0x0FFF;
    if (axis < 0 || axis >= SDL_CONTROLLER_AXIS_MAX) return 0;
    int val = SDL_GameControllerGetAxis(gc, (SDL_GameControllerAxis)axis);
    if (flag == FROGGER_PAD_AXIS_POS) return val > 12000;
    if (flag == FROGGER_PAD_AXIS_NEG) return val < -12000;
    return 0;
}

static int is_scancode_bound_anywhere(int sc) {
    if (sc <= 0) return 0;
    for (int p = 0; p < 4; p++) {
        const FroggerPlayerInputCfg* c = &g_frogger_cfg.controls[p];
        if (c->device_mode == INPUT_DEV_NONE) continue;
        for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
            if (c->kb_keys[a] == sc) return 1;
        }
    }
    return 0;
}

static uint16_t read_player_keyboard_mask(int player, const Uint8* ks, int numkeys) {
    if (!ks || numkeys <= 0) return 0;
    const FroggerPlayerInputCfg* c = &g_frogger_cfg.controls[player];
    uint16_t mask = 0;
    int alt_held = (SDL_GetModState() & KMOD_ALT) ? 1 : 0;
    for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
        int sc = c->kb_keys[a];
        if (sc == SDL_SCANCODE_RETURN && alt_held) continue;
        if (sc > 0 && sc < numkeys && ks[sc]) {
            mask |= action_to_psx_bit(a);
        }
    }
    /* Convenience WASD alias for P1 only when P1 uses default Arrow keys and W/A/S/D aren't bound elsewhere */
    if (player == 0 &&
        c->kb_keys[FROGGER_ACT_UP]    == SDL_SCANCODE_UP &&
        c->kb_keys[FROGGER_ACT_DOWN]  == SDL_SCANCODE_DOWN &&
        c->kb_keys[FROGGER_ACT_LEFT]  == SDL_SCANCODE_LEFT &&
        c->kb_keys[FROGGER_ACT_RIGHT] == SDL_SCANCODE_RIGHT) {
        if (SDL_SCANCODE_W < numkeys && ks[SDL_SCANCODE_W] && !is_scancode_bound_anywhere(SDL_SCANCODE_W)) mask |= MR_IPPSX_UP;
        if (SDL_SCANCODE_S < numkeys && ks[SDL_SCANCODE_S] && !is_scancode_bound_anywhere(SDL_SCANCODE_S)) mask |= MR_IPPSX_DOWN;
        if (SDL_SCANCODE_A < numkeys && ks[SDL_SCANCODE_A] && !is_scancode_bound_anywhere(SDL_SCANCODE_A)) mask |= MR_IPPSX_LEFT;
        if (SDL_SCANCODE_D < numkeys && ks[SDL_SCANCODE_D] && !is_scancode_bound_anywhere(SDL_SCANCODE_D)) mask |= MR_IPPSX_RIGHT;
    }
    return mask;
}

static uint16_t read_player_gamepad_mask(int player, SDL_GameController* gc, int menu_mode) {
    if (!gc) return 0;
    uint16_t mask = 0;

    /* Left Analog Stick always mirrors movement directions */
    int lx = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTX);
    int ly = SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_LEFTY);
    if (lx < -12000) mask |= MR_IPPSX_LEFT;
    if (lx >  12000) mask |= MR_IPPSX_RIGHT;
    if (ly < -12000) mask |= MR_IPPSX_UP;
    if (ly >  12000) mask |= MR_IPPSX_DOWN;

    if (menu_mode) {
        /* Standard PS1 menu buttons regardless of active gameplay preset */
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_UP))    mask |= MR_IPPSX_UP;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  mask |= MR_IPPSX_DOWN;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  mask |= MR_IPPSX_LEFT;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) mask |= MR_IPPSX_RIGHT;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_A))          mask |= MR_IPPSX_CROSS;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_B))          mask |= MR_IPPSX_CIRCLE;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_X))          mask |= MR_IPPSX_SQUARE;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_Y))          mask |= MR_IPPSX_TRIANGLE;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START))      mask |= MR_IPPSX_START;
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_BACK))       mask |= MR_IPPSX_SELECT;
        if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERLEFT)  > 12000) mask |= MR_IPPSX_L2;
        if (SDL_GameControllerGetAxis(gc, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > 12000) mask |= MR_IPPSX_R2;
        return mask;
    }

    const FroggerPlayerInputCfg* c = &g_frogger_cfg.controls[player];
    for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
        if (is_pad_bind_pressed(gc, c->pad_binds[a])) {
            mask |= action_to_psx_bit(a);
        }
    }
    return mask;
}

static int resolve_player_active_and_mask(int player, const Uint8* ks, int numkeys,
                                          int kb_focused, int menu_mode,
                                          uint16_t* out_raw) {
    if (player == 0 && s_forced_pad >= 0 && s_forced_pad <= 3) {
        *out_raw = 0;
        SDL_GameController* gc_forced = FroggerInput_GetGamepadHandle(s_forced_pad);
        if (gc_forced) *out_raw = read_player_gamepad_mask(0, gc_forced, menu_mode);
        return 1;
    }
    const FroggerPlayerInputCfg* c = &g_frogger_cfg.controls[player];
    int mode = c->device_mode;
    if (player == 0 && mode == INPUT_DEV_NONE) mode = INPUT_DEV_AUTO;

    *out_raw = 0;
    if (mode == INPUT_DEV_NONE) return 0;

    if (mode == INPUT_DEV_KEYBOARD) {
        if (kb_focused) *out_raw = read_player_keyboard_mask(player, ks, numkeys);
        return 1;
    }

    if (mode >= INPUT_DEV_GAMEPAD_0 && mode <= INPUT_DEV_GAMEPAD_3) {
        int pad_idx = mode - INPUT_DEV_GAMEPAD_0;
        SDL_GameController* gc = FroggerInput_GetGamepadHandle(pad_idx);
        if (!gc) return 0;
        *out_raw = read_player_gamepad_mask(player, gc, menu_mode);
        return 1;
    }

    /* INPUT_DEV_AUTO */
    if (player == 0) {
        if (kb_focused) *out_raw |= read_player_keyboard_mask(0, ks, numkeys);
        SDL_GameController* gc0 = FroggerInput_GetGamepadHandle(0);
        if (gc0) *out_raw |= read_player_gamepad_mask(0, gc0, menu_mode);
        return 1;
    }
    if (player == 1) {
        SDL_GameController* gc1 = FroggerInput_GetGamepadHandle(1);
        if (gc1) {
            *out_raw = read_player_gamepad_mask(1, gc1, menu_mode);
        } else if (kb_focused) {
            *out_raw = read_player_keyboard_mask(1, ks, numkeys);
        }
        return 1;
    }
    /* P3/P4 AUTO -> respective gamepad if connected */
    {
        SDL_GameController* gc = FroggerInput_GetGamepadHandle(player);
        if (!gc) return 0;
        *out_raw = read_player_gamepad_mask(player, gc, menu_mode);
        return 1;
    }
}

static uint32_t build_mapped_bits(const MR_INPUT* input, uint16_t raw) {
    uint32_t mapped = 0;
    const MR_USHORT* pad_remap = input->in_pad_remap ? input->in_pad_remap : MRInput_default_map;
    const MR_USHORT* pad_fixed = MRInput_default_map;
    int bit = 0;
    while (*pad_remap && bit < 16) {
        if (*pad_remap & raw) mapped |= (1u << bit);
        bit++;
        pad_remap++;
    }
    bit = 16;
    while (*pad_fixed && bit < 32) {
        if (*pad_fixed & raw) mapped |= (1u << bit);
        bit++;
        pad_fixed++;
    }
    return mapped;
}

static void write_mr_input_slot(MR_INPUT* input, int player, uint16_t raw,
                                int set_tap, int suppress_output) {
    uint32_t mapped = build_mapped_bits(input, raw);
    input->in_flags = MRIF_TYPE_PAD | (set_tap ? MRIF_TYPE_TAP : 0);

    if (suppress_output) {
        /* Track live held state in s_prev_mapped[] so releasing/holding across UI close
         * never injects a spurious rising edge on the first frame back in OptionsUpdate. */
        s_prev_mapped[player] = mapped;
        input->in_pad_old   = 0;
        input->in_pad_new   = 0;
        input->in_pad_delta = 0;
        input->in_pad_up    = 0;
        input->in_pad_down  = 0;
        return;
    }

    input->in_pad_old   = s_prev_mapped[player];
    input->in_pad_new   = mapped;
    input->in_pad_delta = input->in_pad_new ^ input->in_pad_old;
    input->in_pad_up    = input->in_pad_old & input->in_pad_delta;
    input->in_pad_down  = input->in_pad_new & input->in_pad_delta;
    s_prev_mapped[player] = mapped;
}

void FroggerInput_InjectQAButton(unsigned short raw_mask) {
    s_qa_inject_mask |= (uint16_t)raw_mask;
}

void FroggerInput_SetForcedPad(int pad_idx) {
    if (pad_idx >= 0 && pad_idx <= 3) {
        s_forced_pad = pad_idx;
    } else {
        s_forced_pad = -1;
    }
}

int FroggerInput_GetForcedPad(void) {
    return s_forced_pad;
}

void FroggerInput_ResetNetworkState(void) {
    memset(s_net_prev_mapped, 0, sizeof(s_net_prev_mapped));
    s_net_local_latch = 0;
    s_net_prev_pause  = 0;
}

unsigned short FroggerInput_PollLocalNetworkRaw(int* out_pause_edge) {
    if (out_pause_edge) *out_pause_edge = 0;
    if (!s_inited) {
        FroggerInput_Init();
    }
    if ((++s_rescan_counter % 60) == 0) {
        scan_controllers();
    }

    SDL_PumpEvents();
    int numkeys = 0;
    const Uint8* ks = SDL_GetKeyboardState(&numkeys);
    int kb_focused  = (PsyX_IsWindowFocused() || FroggerWin32_IsAutomatedQA()) ? 1 : 0;

    uint16_t raw = 0;
    resolve_player_active_and_mask(0, ks, numkeys, kb_focused, 0, &raw);

    /* Consume QA injected buttons before suppression so automated network tests can inject hops */
    if (s_qa_inject_mask) {
        raw |= s_qa_inject_mask;
        s_qa_inject_mask = 0;
    }

    int esc_held   = (kb_focused && ks && s_forced_pad < 0 &&
                      SDL_SCANCODE_ESCAPE < numkeys && ks[SDL_SCANCODE_ESCAPE]) ? 1 : 0;
    int pause_held = ((raw & MR_IPPSX_START) || esc_held) ? 1 : 0;
    int pause_edge = (pause_held && !s_net_prev_pause) ? 1 : 0;
    s_net_prev_pause = pause_held;

    if (FroggerMenuUI_BlocksGameInput() || FroggerInput_IsCapturing()) {
        /* Local non-freezing pause or overlay open: do not submit local navigation as hops */
        return 0;
    }

    if (pause_edge && out_pause_edge) {
        *out_pause_edge = 1;
    }

    raw &= (uint16_t)(~MR_IPPSX_START);
    s_net_local_latch |= raw;
    return raw;
}

unsigned short FroggerInput_ConsumeLocalNetworkLatch(void) {
    uint16_t out = s_net_local_latch;
    s_net_local_latch = 0;
    return out;
}

void FroggerInput_ApplyNetworkFrame(const unsigned short raw_masks[4], int num_players) {
    if (num_players < 1) num_players = 1;
    if (num_players > 4) num_players = 4;

    for (int i = 0; i < 4; i++) {
        Frog_current_control_methods[i] = 0;
    }
    for (int i = 0; i < 8; i++) {
        MRClearInput(&MRInput[i]);
    }
    for (int p = 0; p < num_players; p++) {
        uint16_t raw = raw_masks ? (uint16_t)(raw_masks[p] & (uint16_t)(~MR_IPPSX_START)) : 0;
        MR_INPUT* input = &MRInput[p];
        uint32_t mapped = build_mapped_bits(input, raw);
        input->in_flags     = MRIF_TYPE_PAD | MRIF_TYPE_TAP;
        input->in_pad_old   = s_net_prev_mapped[p];
        input->in_pad_new   = mapped;
        input->in_pad_delta = input->in_pad_new ^ input->in_pad_old;
        input->in_pad_up    = input->in_pad_old & input->in_pad_delta;
        input->in_pad_down  = input->in_pad_new & input->in_pad_delta;
        s_net_prev_mapped[p] = mapped;
    }
}

void FroggerInput_PollAll(void) {
    if (Game_running && FroggerNet_IsActive()) {
        /* Network Mode feeds MRInput[0..N-1] strictly from lockstep bundles */
        return;
    }
    if (!s_inited) {
        FroggerInput_Init();
    }
    if ((++s_rescan_counter % 60) == 0) {
        scan_controllers();
    }

    /* Always keep Frog_current_control_methods[0..3] = 0 so custom KB/Pad bindings are 1-to-1 */
    for (int i = 0; i < 4; i++) {
        Frog_current_control_methods[i] = 0;
    }

    SDL_PumpEvents();
    int numkeys = 0;
    const Uint8* ks = SDL_GetKeyboardState(&numkeys);
    int kb_focused  = (PsyX_IsWindowFocused() || FroggerWin32_IsAutomatedQA()) ? 1 : 0;
    int menu_mode   = (!Game_running || (Game_flags & GAME_FLAG_PAUSED)) ? 1 : 0;
    int suppress    = (FroggerMenuUI_BlocksGameInput() || FroggerInput_IsCapturing()) ? 1 : 0;

    int      active[4] = { 0, 0, 0, 0 };
    uint16_t raw[4]    = { 0, 0, 0, 0 };
    for (int p = 0; p < 4; p++) {
        active[p] = resolve_player_active_and_mask(p, ks, numkeys, kb_focused, menu_mode, &raw[p]);
    }
    if (s_qa_inject_mask) {
        raw[0] |= s_qa_inject_mask;
        s_qa_inject_mask = 0;
    }

    /* Lock multitap topology while Game_running == TRUE so mid-race plug/unplug never breaks P2 */
    if (!Game_running) {
        s_mtap_active = (active[2] || active[3]) ? 1 : 0;
    }

    /* Clear all 8 slots first so stale flags/buttons never linger across multitap transitions */
    for (int i = 0; i < 8; i++) {
        MRClearInput(&MRInput[i]);
    }

    /* Slot 0 (P1) */
    if (active[0]) {
        write_mr_input_slot(&MRInput[MR_INPUT_PORT_0_0], 0, raw[0], s_mtap_active, suppress);
    } else {
        s_prev_mapped[0] = 0;
    }
    /* Always preserve MRIF_TYPE_TAP on MRInput[0] when multitap is active (even if P1 pad disconnected) */
    if (s_mtap_active) {
        MRInput[MR_INPUT_PORT_0_0].in_flags |= MRIF_TYPE_TAP;
    }

    /* Slot 1 (P2): during gameplay honor Frog_input_ports[1] latched by CreateFrog() / --map */
    int p2_port = s_mtap_active ? MR_INPUT_PORT_0_1 : MR_INPUT_PORT_1_0;
    if (Game_running && Frog_input_ports[1] >= 0 && Frog_input_ports[1] < 8) {
        p2_port = (int)Frog_input_ports[1];
    }
    if (active[1]) {
        write_mr_input_slot(&MRInput[p2_port], 1, raw[1],
                            (p2_port < 4 && s_mtap_active) ? 1 : 0, suppress);
    } else {
        s_prev_mapped[1] = 0;
    }

    /* Slots 2 & 3 (P3 & P4) when multitap is active */
    if (s_mtap_active) {
        for (int p = 2; p < 4; p++) {
            if (active[p]) {
                write_mr_input_slot(&MRInput[p], p, raw[p], 1, suppress);
            } else {
                s_prev_mapped[p] = 0;
            }
        }
    } else {
        s_prev_mapped[2] = 0;
        s_prev_mapped[3] = 0;
    }
}

/* ============================================================================
 * Human-Readable Formatting
 * ============================================================================ */
const char* FroggerInput_GetActionName(int action) {
    switch (action) {
        case FROGGER_ACT_UP:        return "MOVE UP";
        case FROGGER_ACT_DOWN:      return "MOVE DOWN";
        case FROGGER_ACT_LEFT:      return "MOVE LEFT";
        case FROGGER_ACT_RIGHT:     return "MOVE RIGHT";
        case FROGGER_ACT_SUPERJUMP: return "SUPERJUMP / OK";
        case FROGGER_ACT_TONGUE:    return "TONGUE";
        case FROGGER_ACT_CROAK:     return "CROAK";
        case FROGGER_ACT_CAM_LEFT:  return "CAMERA -90";
        case FROGGER_ACT_CAM_RIGHT: return "CAMERA +90";
        case FROGGER_ACT_PAUSE:     return "PAUSE / START";
        case FROGGER_ACT_BACK:      return "BACK / REPEAT";
        case FROGGER_ACT_SELECT:    return "SELECT / MENU";
        default:                    return "UNKNOWN";
    }
}

const char* FroggerInput_GetDeviceModeName(int player, int device_mode) {
    switch (device_mode) {
        case INPUT_DEV_AUTO:      return (player == 0) ? "AUTO (KB + PAD 1)"
                                       : (player == 1) ? "AUTO (PAD 2 / KB)"
                                                       : "AUTO (PAD)";
        case INPUT_DEV_KEYBOARD:  return "KEYBOARD";
        case INPUT_DEV_GAMEPAD_0: return "GAMEPAD 1";
        case INPUT_DEV_GAMEPAD_1: return "GAMEPAD 2";
        case INPUT_DEV_GAMEPAD_2: return "GAMEPAD 3";
        case INPUT_DEV_GAMEPAD_3: return "GAMEPAD 4";
        case INPUT_DEV_NONE:      return "NONE (DISABLED)";
        default:                  return "AUTO";
    }
}

void FroggerInput_FormatKeyName(int scancode, char* out, int out_sz) {
    if (!out || out_sz <= 0) return;
    if (scancode <= 0 || scancode >= SDL_NUM_SCANCODES) {
        snprintf(out, (size_t)out_sz, "---");
        return;
    }
    const char* name = SDL_GetScancodeName((SDL_Scancode)scancode);
    if (!name || !name[0]) {
        snprintf(out, (size_t)out_sz, "KEY %d", scancode);
        return;
    }
    /* Uppercase concise label */
    int i = 0;
    for (; name[i] && i < out_sz - 1; i++) {
        out[i] = (char)toupper((unsigned char)name[i]);
    }
    out[i] = '\0';
}

void FroggerInput_FormatPadBindName(int bind, char* out, int out_sz) {
    if (!out || out_sz <= 0) return;
    if (bind == FROGGER_PAD_UNBOUND) {
        snprintf(out, (size_t)out_sz, "---");
        return;
    }
    if ((bind & 0xF000) == FROGGER_PAD_AXIS_POS || (bind & 0xF000) == FROGGER_PAD_AXIS_NEG) {
        int axis = bind & 0x0FFF;
        int pos  = ((bind & 0xF000) == FROGGER_PAD_AXIS_POS);
        switch (axis) {
            case SDL_CONTROLLER_AXIS_TRIGGERLEFT:  snprintf(out, (size_t)out_sz, "LT"); return;
            case SDL_CONTROLLER_AXIS_TRIGGERRIGHT: snprintf(out, (size_t)out_sz, "RT"); return;
            case SDL_CONTROLLER_AXIS_LEFTX:        snprintf(out, (size_t)out_sz, pos ? "LS RIGHT" : "LS LEFT"); return;
            case SDL_CONTROLLER_AXIS_LEFTY:        snprintf(out, (size_t)out_sz, pos ? "LS DOWN"  : "LS UP"); return;
            case SDL_CONTROLLER_AXIS_RIGHTX:       snprintf(out, (size_t)out_sz, pos ? "RS RIGHT" : "RS LEFT"); return;
            case SDL_CONTROLLER_AXIS_RIGHTY:       snprintf(out, (size_t)out_sz, pos ? "RS DOWN"  : "RS UP"); return;
            default:                               snprintf(out, (size_t)out_sz, "AXIS %d%c", axis, pos ? '+' : '-'); return;
        }
    }
    switch (bind) {
        case SDL_CONTROLLER_BUTTON_A:             snprintf(out, (size_t)out_sz, "A / CROSS"); break;
        case SDL_CONTROLLER_BUTTON_B:             snprintf(out, (size_t)out_sz, "B / CIRCLE"); break;
        case SDL_CONTROLLER_BUTTON_X:             snprintf(out, (size_t)out_sz, "X / SQUARE"); break;
        case SDL_CONTROLLER_BUTTON_Y:             snprintf(out, (size_t)out_sz, "Y / TRI"); break;
        case SDL_CONTROLLER_BUTTON_BACK:          snprintf(out, (size_t)out_sz, "BACK / SEL"); break;
        case SDL_CONTROLLER_BUTTON_START:         snprintf(out, (size_t)out_sz, "START"); break;
        case SDL_CONTROLLER_BUTTON_LEFTSTICK:     snprintf(out, (size_t)out_sz, "L3"); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSTICK:    snprintf(out, (size_t)out_sz, "R3"); break;
        case SDL_CONTROLLER_BUTTON_LEFTSHOULDER:  snprintf(out, (size_t)out_sz, "LB / L1"); break;
        case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: snprintf(out, (size_t)out_sz, "RB / R1"); break;
        case SDL_CONTROLLER_BUTTON_DPAD_UP:       snprintf(out, (size_t)out_sz, "DPAD UP"); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN:     snprintf(out, (size_t)out_sz, "DPAD DOWN"); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT:     snprintf(out, (size_t)out_sz, "DPAD LEFT"); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT:    snprintf(out, (size_t)out_sz, "DPAD RIGHT"); break;
        default:                                  snprintf(out, (size_t)out_sz, "BTN %d", bind); break;
    }
}

/* ============================================================================
 * Press-to-Bind Capture State Machine
 * ============================================================================ */
static int is_reserved_scancode(int sc) {
    if (sc == SDL_SCANCODE_ESCAPE) return 1;
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return 1;
    if (sc == SDL_SCANCODE_PRINTSCREEN) return 1;
    if (sc == SDL_SCANCODE_LGUI || sc == SDL_SCANCODE_RGUI) return 1;
    return 0;
}

static int resolve_capture_pad_index(int player) {
    if (player == 0 && s_forced_pad >= 0 && s_forced_pad <= 3) {
        return FroggerInput_IsGamepadConnected(s_forced_pad) ? s_forced_pad : -1;
    }
    int mode = g_frogger_cfg.controls[player].device_mode;
    if (mode >= INPUT_DEV_GAMEPAD_0 && mode <= INPUT_DEV_GAMEPAD_3) {
        return mode - INPUT_DEV_GAMEPAD_0;
    }
    if (FroggerInput_IsGamepadConnected(player)) return player;
    if (FroggerInput_IsGamepadConnected(0)) return 0;
    for (int i = 0; i < 4; i++) {
        if (FroggerInput_IsGamepadConnected(i)) return i;
    }
    return -1;
}

void FroggerInput_BeginCapture(int player, int is_pad, int action) {
    if (player < 0 || player >= 4) return;
    if (action < 0 || action >= FROGGER_ACT_COUNT) return;
    s_cap_active       = 1;
    s_cap_player       = player;
    s_cap_is_pad       = is_pad ? 1 : 0;
    s_cap_action       = action;
    s_cap_wait_release = 1;
    g_psyx_suppress_alt_enter = 1;
}

void FroggerInput_CancelCapture(void) {
    s_cap_active       = 0;
    s_cap_wait_release = 0;
    g_psyx_suppress_alt_enter = 0;
}

int FroggerInput_IsCapturing(void) {
    return s_cap_active;
}

int FroggerInput_GetCaptureInfo(int* out_player, int* out_is_pad, int* out_action) {
    if (!s_cap_active) return 0;
    if (out_player) *out_player = s_cap_player;
    if (out_is_pad) *out_is_pad = s_cap_is_pad;
    if (out_action) *out_action = s_cap_action;
    return 1;
}

int FroggerInput_UpdateCapture(void) {
    if (!s_cap_active) return 0;

    int numkeys = 0;
    const Uint8* ks = SDL_GetKeyboardState(&numkeys);
    int kb_focused  = (PsyX_IsWindowFocused() || FroggerWin32_IsAutomatedQA()) ? 1 : 0;

    /* Always check Escape BEFORE held-input debounce so drifting sticks/triggers never trap the user */
    if (kb_focused && ks && SDL_SCANCODE_ESCAPE < numkeys && ks[SDL_SCANCODE_ESCAPE]) {
        FroggerInput_CancelCapture();
        return -1;
    }

    if (!s_cap_is_pad) {
        if (!kb_focused || !ks) return 0;
        int any_down = 0;
        for (int sc = 4; sc < numkeys && sc < SDL_NUM_SCANCODES; sc++) {
            if (ks[sc]) { any_down = 1; break; }
        }
        if (s_cap_wait_release) {
            if (!any_down) s_cap_wait_release = 0;
            return 0;
        }
        /* Ignore Alt+Enter chord completely so Alt is not captured either */
        int alt_held = ((SDL_SCANCODE_LALT < numkeys && ks[SDL_SCANCODE_LALT]) ||
                        (SDL_SCANCODE_RALT < numkeys && ks[SDL_SCANCODE_RALT]));
        if (alt_held && SDL_SCANCODE_RETURN < numkeys && ks[SDL_SCANCODE_RETURN]) {
            return 0;
        }
        for (int sc = 4; sc < numkeys && sc < SDL_NUM_SCANCODES; sc++) {
            if (!ks[sc]) continue;
            if (is_reserved_scancode(sc)) continue;

            FroggerPlayerInputCfg* cfg = &g_frogger_cfg.controls[s_cap_player];
            int prev_key = cfg->kb_keys[s_cap_action];
            /* Swap duplicate on same player cleanly */
            for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
                if (a != s_cap_action && cfg->kb_keys[a] == sc) {
                    cfg->kb_keys[a] = prev_key;
                    break;
                }
            }
            cfg->kb_keys[s_cap_action] = sc;
            FroggerInput_CancelCapture();
            FroggerWin32_SaveConfig();
            return 1;
        }
        return 0;
    } else {
        int pad_idx = resolve_capture_pad_index(s_cap_player);
        SDL_GameController* gc = FroggerInput_GetGamepadHandle(pad_idx);
        if (!gc) {
            FroggerInput_CancelCapture();
            return -1;
        }

        int any_down = 0;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++) {
            if (SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)b)) { any_down = 1; break; }
        }
        if (!any_down) {
            for (int ax = 0; ax < SDL_CONTROLLER_AXIS_MAX; ax++) {
                int v = SDL_GameControllerGetAxis(gc, (SDL_GameControllerAxis)ax);
                if (v > 18000 || v < -18000) { any_down = 1; break; }
            }
        }
        if (s_cap_wait_release) {
            if (!any_down) s_cap_wait_release = 0;
            return 0;
        }

        int captured = FROGGER_PAD_UNBOUND;
        for (int b = 0; b < SDL_CONTROLLER_BUTTON_MAX; b++) {
            if (b == SDL_CONTROLLER_BUTTON_GUIDE) continue;
            if (SDL_GameControllerGetButton(gc, (SDL_GameControllerButton)b)) {
                captured = b;
                break;
            }
        }
        if (captured == FROGGER_PAD_UNBOUND) {
            /* Check triggers first, then sticks */
            static const SDL_GameControllerAxis k_axes[6] = {
                SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_CONTROLLER_AXIS_TRIGGERRIGHT,
                SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY,
                SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY
            };
            for (int i = 0; i < 6; i++) {
                int v = SDL_GameControllerGetAxis(gc, k_axes[i]);
                if (v > 18000) {
                    captured = FROGGER_PAD_AXIS_POS | (int)k_axes[i];
                    break;
                }
                if (v < -18000 &&
                    k_axes[i] != SDL_CONTROLLER_AXIS_TRIGGERLEFT &&
                    k_axes[i] != SDL_CONTROLLER_AXIS_TRIGGERRIGHT) {
                    captured = FROGGER_PAD_AXIS_NEG | (int)k_axes[i];
                    break;
                }
            }
        }

        if (captured != FROGGER_PAD_UNBOUND) {
            FroggerPlayerInputCfg* cfg = &g_frogger_cfg.controls[s_cap_player];
            int prev_bind = cfg->pad_binds[s_cap_action];
            for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
                if (a != s_cap_action && cfg->pad_binds[a] == captured) {
                    cfg->pad_binds[a] = prev_bind;
                    break;
                }
            }
            cfg->pad_binds[s_cap_action] = captured;
            FroggerInput_CancelCapture();
            FroggerWin32_SaveConfig();
            return 1;
        }
        return 0;
    }
}
