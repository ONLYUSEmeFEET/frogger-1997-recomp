#ifndef FROGGER_WIN32_INPUT_REMAP_H
#define FROGGER_WIN32_INPUT_REMAP_H

#include <SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FROGGER_ACT_UP        = 0,
    FROGGER_ACT_DOWN      = 1,
    FROGGER_ACT_LEFT      = 2,
    FROGGER_ACT_RIGHT     = 3,
    FROGGER_ACT_SUPERJUMP = 4,
    FROGGER_ACT_TONGUE    = 5,
    FROGGER_ACT_CROAK     = 6,
    FROGGER_ACT_CAM_LEFT  = 7,
    FROGGER_ACT_CAM_RIGHT = 8,
    FROGGER_ACT_PAUSE     = 9,
    FROGGER_ACT_BACK      = 10,
    FROGGER_ACT_SELECT    = 11,
    FROGGER_ACT_COUNT     = 12
} FroggerAction;

typedef enum {
    INPUT_DEV_AUTO      = 0, /* P1: KB + Pad 1; P2: Pad 2 if attached else Split-KB */
    INPUT_DEV_KEYBOARD  = 1,
    INPUT_DEV_GAMEPAD_0 = 2,
    INPUT_DEV_GAMEPAD_1 = 3,
    INPUT_DEV_GAMEPAD_2 = 4,
    INPUT_DEV_GAMEPAD_3 = 5,
    INPUT_DEV_NONE      = 6  /* Disallowed for P1 */
} FroggerInputDeviceMode;

/* Encoded gamepad binding values stored in pad_binds[]:
 *  -1                   : Unbound
 *  0 .. BUTTON_MAX - 1  : SDL_GameControllerButton
 *  0x1000 | axis        : Positive axis (> 12000)
 *  0x2000 | axis        : Negative axis (< -12000)
 */
#define FROGGER_PAD_UNBOUND   (-1)
#define FROGGER_PAD_AXIS_POS  0x1000
#define FROGGER_PAD_AXIS_NEG  0x2000

typedef struct {
    int device_mode;                  /* FroggerInputDeviceMode */
    int ps1_preset;                   /* 0..3 */
    int kb_keys[FROGGER_ACT_COUNT];   /* SDL_Scancode (0 = unbound) */
    int pad_binds[FROGGER_ACT_COUNT]; /* Encoded SDL button or axis */
} FroggerPlayerInputCfg;

/* Lifecycle (call FroggerInput_Init AFTER PsyX_Initialise) */
void FroggerInput_Init(void);
void FroggerInput_Shutdown(void);

/* Defaults, presets & validation */
void FroggerInput_SetPlayerDefaults(FroggerPlayerInputCfg* cfg, int player);
void FroggerInput_ApplyPS1Preset(FroggerPlayerInputCfg* cfg, int preset);
int  FroggerInput_SanitizePadBind(int bind);
int  FroggerInput_SanitizeScancode(int scancode);

/* Per-frame MRInput[0..7] unified polling (called from MRReadInput) */
void FroggerInput_PollAll(void);

/* Connected gamepad queries (single-owner SDL_GameController handles) */
int                 FroggerInput_GetGamepadCount(void);
int                 FroggerInput_IsGamepadConnected(int pad_idx);
const char*         FroggerInput_GetGamepadName(int pad_idx);
SDL_GameController* FroggerInput_GetGamepadHandle(int pad_idx);

/* Human-readable names for UI badges & INI */
const char* FroggerInput_GetActionName(int action);
const char* FroggerInput_GetDeviceModeName(int player, int device_mode);
void        FroggerInput_FormatKeyName(int scancode, char* out, int out_sz);
void        FroggerInput_FormatPadBindName(int bind, char* out, int out_sz);

/* Press-to-Bind live capture API */
void FroggerInput_BeginCapture(int player, int is_pad, int action);
void FroggerInput_CancelCapture(void);
int  FroggerInput_IsCapturing(void);
int  FroggerInput_GetCaptureInfo(int* out_player, int* out_is_pad, int* out_action);
/* Returns 1 if capture just committed, -1 if cancelled, 0 if still listening/idle */
int  FroggerInput_UpdateCapture(void);

/* One-tick raw PS1 mask injection for dormant automated QA menu scripts */
void FroggerInput_InjectQAButton(unsigned short raw_mask);

/* Single-PC multi-instance forced gamepad override (-1 = default, 0..3 = dedicated pad) */
void FroggerInput_SetForcedPad(int pad_idx);
int  FroggerInput_GetForcedPad(void);

/* Deterministic network lockstep input hooks */
void           FroggerInput_ResetNetworkState(void);
unsigned short FroggerInput_PollLocalNetworkRaw(int* out_pause_edge);
unsigned short FroggerInput_ConsumeLocalNetworkLatch(void);
void           FroggerInput_ApplyNetworkFrame(const unsigned short raw_masks[4], int num_players);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_INPUT_REMAP_H */
