/*
 * Unified HD Options Hub, Video/Audio/Gameplay/Cheats Sub-Pages,
 * Transition Backdrop, and Upgraded In-Game Pause Menu for Frogger (1997)
 */
#include "menu_pages.h"
#include "arcade_mode.h"
#include "museum_ui.h"
#include "controls_ui.h"
#include "input_remap.h"
#include "net_tcp.h"
#include "net_lobby_ui.h"
#include "ui_overlay.h"
#include "win32_config.h"
#include "gfx_fx.h"
#include "frog_customizer.h"
#include <SDL.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* PsyCross & Win32 hooks */
extern int  PsyX_IsWindowFocused(void);
extern int  PsyX_GetMonitorCount(void);
extern void PsyX_GetMonitorName(int idx, char* out, int out_sz);
extern int  g_dbg_wireframeMode;

extern int  FroggerWin32_IsAutomatedQA(void);
extern void FroggerWin32_ApplyWindowMode(void);
extern void FroggerWin32_CommitDisplayMode(void);
extern void FroggerWin32_CommitVideoField(VideoCommitField field);
extern void FroggerWin32_CommitGameplayField(GameplayCommitField field);
extern void FroggerWin32_CommitAudio(int music_vol, int sfx_vol);
extern void FroggerWin32_CommitFrogCustom(int player_idx);
extern int  FroggerWin32_GetLocalFrogSlot(void);
extern void FroggerWin32_ResetInterpolation(void);

/* Frogger game globals & hooks */
extern unsigned long Game_running;
extern unsigned long Game_flags;
extern unsigned char Music_volume;
extern unsigned char Sound_volume;
extern unsigned long Cheat_time_toggle;
extern unsigned long Cheat_collision_toggle;
extern unsigned long Cheat_infinite_lives_toggle;
extern void          FroggerWin32_TriggerCheat(int cheat_id);
extern void          FroggerWin32_AutoSave(void);
extern int           FroggerWin32_ReloadSave(void);
extern void          FroggerWin32_ResetProgress(void);
extern void          FroggerWin32_PlayMenuHopSfx(void);
extern void          FroggerWin32_PlayMenuConfirmSfx(void);
extern void          FroggerWin32_XAPause(void);
extern void          FroggerWin32_XAResume(void);

/* Standard resolution presets */
typedef struct {
    int w;
    int h;
} ResPreset;

static const ResPreset s_res_presets[] = {
    {  640,  480 },
    {  800,  600 },
    { 1024,  768 },
    { 1280,  720 },
    { 1600,  900 },
    { 1920, 1080 },
    { 2560, 1440 },
    { 3840, 2160 }
};
#define NUM_RES_PRESETS ((int)(sizeof(s_res_presets) / sizeof(s_res_presets[0])))

/* Video page rows */
enum {
    VID_ROW_MONITOR = 0,
    VID_ROW_DISPMODE,
    VID_ROW_RES,
    VID_ROW_APPLY,
    VID_ROW_ASPECT,
    VID_ROW_VSYNC,
    VID_ROW_FILTER,
    VID_ROW_PGXP_TEX,
    VID_ROW_PGXP_Z,
    VID_ROW_CAM_DIST,
    VID_ROW_RETRO_CAM,
    VID_ROW_RENDER_FPS,
    VID_ROW_LOGIC_HZ,
    VID_ROW_BACK,
    VID_ROW_COUNT
};

/* Video Graphics FX (Opt-In) tab rows (Phase 2C.2) */
enum {
    VFX_ROW_PRESET = 0,
    VFX_ROW_MSAA,
    VFX_ROW_WATER,
    VFX_ROW_LIGHTS,
    VFX_ROW_BLOOM,
    VFX_ROW_SHADOWS,
    VFX_ROW_HD_TEX,
    VFX_ROW_DISC_STYLE,
    VFX_ROW_PC_COLOR,
    VFX_ROW_BACK,
    VFX_ROW_COUNT
};

/* Gameplay tab rows */
enum {
    GP_ROW_LIVES = 0,
    GP_ROW_DIFF,
    GP_ROW_CONTENT,
    GP_ROW_LANGUAGE,
    GP_ROW_SKIP_FMV,
    GP_ROW_CUSTOMIZER,
    GP_ROW_MUSEUM,
    GP_ROW_SAVE_NOW,
    GP_ROW_RELOAD_SAVE,
    GP_ROW_RESET_PROG,
    GP_ROW_BACK,
    GP_ROW_COUNT
};

/* Frog Customizer rows (Phase 2C.3 + v2 Secondary Stripe & Export) */
enum {
    CUST_ROW_PLAYER = 0,
    CUST_ROW_MODEL,
    CUST_ROW_TARGET,
    CUST_ROW_RGB_EN,
    CUST_ROW_PRESET,
    CUST_ROW_R,
    CUST_ROW_G,
    CUST_ROW_B,
    CUST_ROW_SAVED_SLOT,
    CUST_ROW_SAVE_COLOR,
    CUST_ROW_EXPORT,
    CUST_ROW_RESET,
    CUST_ROW_BACK,
    CUST_ROW_COUNT
};

#define CUST_ROW_Y0 (22.0f + 48.0f)
#define CUST_ROW_H  30.0f

static int s_cust_saved_slot = 0;
static int s_cust_target     = 0; /* 0 = Primary Skin, 1 = Belly / Stripe */
extern void FroggerWin32_CommitSavedColors(void);

/* Cheats tab rows */
enum {
    CH_ROW_INF_LIVES = 0,
    CH_ROW_UNLOCK_ZONES,
    CH_ROW_UNLOCK_LEVELS,
    CH_ROW_FREEZE_TIME,
    CH_ROW_INVINCIBLE,
    CH_ROW_DEBUG_OVL,
    CH_ROW_WIREFRAME,
    CH_ROW_GRID_OVL,
    CH_ROW_BACK,
    CH_ROW_COUNT
};

/* Presets & Reset tab rows */
enum {
    PR_ROW_AUTHENTIC = 0,
    PR_ROW_MODERN_HD,
    PR_ROW_RESTORED_DEF,
    PR_ROW_RESET_ALL,
    PR_ROW_BACK,
    PR_ROW_COUNT
};

/* Audio page rows */
enum {
    AUD_ROW_MUSIC = 0,
    AUD_ROW_SFX,
    AUD_ROW_BACK,
    AUD_ROW_COUNT
};

/* Root Pause rows */
enum {
    PAUSE_ROW_RESUME = 0,
    PAUSE_ROW_RESTART,
    PAUSE_ROW_OPTIONS,
    PAUSE_ROW_LEVEL_SELECT,
    PAUSE_ROW_MAIN_MENU,
    PAUSE_ROW_COUNT
};

/* Pause -> Options selector rows */
enum {
    POPT_ROW_VIDEO = 0,
    POPT_ROW_AUDIO,
    POPT_ROW_CONTROLS,
    POPT_ROW_CUSTOMIZER,
    POPT_ROW_GAMEPLAY,
    POPT_ROW_CHEATS,
    POPT_ROW_PRESETS,
    POPT_ROW_BACK,
    POPT_ROW_COUNT
};

/* Debounced navigation state (wall-clock timed for 25/30/60+ FPS parity) */
enum {
    NAV_UP = 0,
    NAV_DOWN,
    NAV_LEFT,
    NAV_RIGHT,
    NAV_CONFIRM,
    NAV_BACK,
    NAV_TAB_PREV,
    NAV_TAB_NEXT,
    NAV_START,
    NAV_COUNT
};

static MenuUiMode      s_mode                 = MENU_UI_NONE;
static int             s_hub_visible          = 1;
static int             s_hub_lily_idx         = 0;
static int             s_transition_frames    = 0;

static int             s_from_pause           = 0;
static int             s_pause_in_options     = 0;
static int             s_pause_in_controls    = 0;
static int             s_pause_audio_preview  = 0;
static int             s_pause_row            = 0;
static int             s_popt_row             = 0;

static int             s_vid_tab              = 0; /* 0=Hub, 1=Display, 2=Timing & Camera, 3=Graphics FX, 4=PS1 & Disc */
static int             s_vid_row              = 0;
static int             s_vid_monitor          = 0;
static int             s_vid_dispmode         = 0;
static int             s_vid_res_idx          = 3; /* 1280x720 */
static int             s_vid_custom_w         = 1280;
static int             s_vid_custom_h         = 720;

static int             s_gp_tab               = 0; /* 0=Hub, 1=Rules, 2=Saves & Extras, 3=Cheats, 4=Debug, 5=Presets */
static int             s_gp_row               = 0;
static int             s_reset_confirm_armed  = 0;

static int             s_aud_row              = 0;

static int             s_cust_sub             = 0; /* 0=Main, 1=Colors */
static int             s_cust_row             = 0;
static int             s_cust_player          = 0;
static int             s_cust_preset          = 0;
static int             s_cust_net_lock        = 0;
static MenuUiMode      s_cust_return_mode     = MENU_UI_OPTIONS_HUB;

static int             s_qa_close_req         = 0;
static PauseMenuAction s_qa_pause_action      = PAUSE_ACTION_NONE;

static uint64_t        s_perf_freq            = 0;
static int             s_nav_prev[NAV_COUNT];
static double          s_nav_next_repeat[NAV_COUNT];

static void menu_pages_draw(void);

static double now_sec(void) {
    if (!s_perf_freq) s_perf_freq = SDL_GetPerformanceFrequency();
    if (!s_perf_freq) return 0.0;
    return (double)SDL_GetPerformanceCounter() / (double)s_perf_freq;
}

static int key_down(const Uint8* ks, int numkeys, SDL_Scancode sc) {
    return (ks && (int)sc > 0 && (int)sc < numkeys && ks[sc]) ? 1 : 0;
}

static void read_nav_raw(int out[NAV_COUNT], int is_pause_context) {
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
        if ((!alt_held && key_down(ks, numkeys, SDL_SCANCODE_RETURN)) || key_down(ks, numkeys, SDL_SCANCODE_SPACE)) {
            out[NAV_CONFIRM] = 1;
        }
        if (key_down(ks, numkeys, SDL_SCANCODE_ESCAPE) || key_down(ks, numkeys, SDL_SCANCODE_BACKSPACE)) {
            out[NAV_BACK] = 1;
        }
        if (key_down(ks, numkeys, SDL_SCANCODE_Q) || key_down(ks, numkeys, SDL_SCANCODE_PAGEUP)) {
            out[NAV_TAB_PREV] = 1;
        }
        if (key_down(ks, numkeys, SDL_SCANCODE_E) || key_down(ks, numkeys, SDL_SCANCODE_PAGEDOWN) ||
            key_down(ks, numkeys, SDL_SCANCODE_TAB)) {
            out[NAV_TAB_NEXT] = 1;
        }
        if (key_down(ks, numkeys, SDL_SCANCODE_P)) {
            out[NAV_START] = 1;
        }
    }

    /* Poll gamepads: honor forced_pad if set; in local Pause poll all connected pads 0..3; else P1's pad */
    int poll_all = (forced_pad < 0 && is_pause_context) ? 1 : 0;
    for (int p = 0; p < 4; p++) {
        SDL_GameController* gc = NULL;
        if (forced_pad >= 0 && forced_pad <= 3) {
            if (p == 0) gc = FroggerInput_GetGamepadHandle(forced_pad);
        } else if (poll_all) {
            gc = FroggerInput_GetGamepadHandle(p);
        } else if (p == 0) {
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
        if (SDL_GameControllerGetButton(gc, SDL_CONTROLLER_BUTTON_START))         out[NAV_START]    = 1;
    }
}

static void seed_nav_state(int is_pause_context) {
    read_nav_raw(s_nav_prev, is_pause_context);
    double t = now_sec();
    for (int i = 0; i < NAV_COUNT; i++) {
        s_nav_next_repeat[i] = t + 0.40;
    }
}

static void poll_nav_triggers(int trig[NAV_COUNT], int is_pause_context) {
    int raw[NAV_COUNT];
    read_nav_raw(raw, is_pause_context);
    double t = now_sec();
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
}

static void stop_audio_preview_if_active(void) {
    if (s_pause_audio_preview) {
        s_pause_audio_preview = 0;
        if (Game_running && !FroggerNet_IsActive() && (Game_flags & (1u << 8))) {
            FroggerWin32_XAPause();
        }
    }
}

static int s_pending_disc_style = 0;

static void init_video_draft_from_cfg(void) {
    s_pending_disc_style = FroggerWin32_IsPcDisc() ? 1 : 0;
    int mon_count = PsyX_GetMonitorCount();
    if (mon_count < 1) mon_count = 1;
    s_vid_monitor = g_frogger_cfg.display_monitor;
    if (s_vid_monitor < 0) s_vid_monitor = 0;
    if (s_vid_monitor >= mon_count) s_vid_monitor = mon_count - 1;

    s_vid_dispmode = g_frogger_cfg.fullscreen;
    if (s_vid_dispmode < 0) s_vid_dispmode = 0;
    if (s_vid_dispmode > 2) s_vid_dispmode = 2;

    s_vid_custom_w = g_frogger_cfg.window_width;
    s_vid_custom_h = g_frogger_cfg.window_height;
    s_vid_res_idx = -1;
    for (int i = 0; i < NUM_RES_PRESETS; i++) {
        if (s_res_presets[i].w == s_vid_custom_w && s_res_presets[i].h == s_vid_custom_h) {
            s_vid_res_idx = i;
            break;
        }
    }
}

/* ============================================================================
 * Public Lifecycle API
 * ============================================================================ */

void FroggerMenuUI_OpenOptionsHub(void) {
    stop_audio_preview_if_active();
    s_from_pause    = 0;
    s_mode          = MENU_UI_OPTIONS_HUB;
    s_hub_visible   = 1;
    s_qa_close_req  = 0;
    UI_SetActiveDrawCallback(menu_pages_draw);
}

void FroggerMenuUI_SetOptionsHubVisible(int visible) {
    s_hub_visible = visible ? 1 : 0;
}

void FroggerMenuUI_SetOptionsHubIndex(int lily_idx) {
    if (lily_idx < 0) lily_idx = 0;
    if (lily_idx > 6) lily_idx = 6;
    s_hub_lily_idx = lily_idx;
}

void FroggerMenuUI_OpenVideo(void) {
    stop_audio_preview_if_active();
    init_video_draft_from_cfg();
    s_vid_tab      = 0;
    s_vid_row      = 0;
    s_qa_close_req = 0;
    s_mode         = MENU_UI_VIDEO;
    seed_nav_state(s_from_pause);
    UI_SetActiveDrawCallback(menu_pages_draw);
}

void FroggerMenuUI_OpenGameplay(int start_tab) {
    stop_audio_preview_if_active();
    s_gp_tab              = (start_tab == 1) ? 3 : (start_tab == 2 ? 5 : 0);
    s_gp_row              = 0;
    s_reset_confirm_armed = 0;
    s_qa_close_req        = 0;
    s_mode                = MENU_UI_GAMEPLAY;
    seed_nav_state(s_from_pause);
    UI_SetActiveDrawCallback(menu_pages_draw);
}

void FroggerMenuUI_OpenAudio(void) {
    s_aud_row      = 0;
    s_qa_close_req = 0;
    s_mode         = MENU_UI_AUDIO;
    if (s_from_pause && Game_running && !FroggerNet_IsActive() && (Game_flags & (1u << 8))) {
        FroggerWin32_XAResume();
        s_pause_audio_preview = 1;
    }
    seed_nav_state(s_from_pause);
    UI_SetActiveDrawCallback(menu_pages_draw);
}

static int customizer_target_mode(const FroggerFrogCustomCfg* fc) {
    if (!fc || s_cust_target == 0) return 0;
    if (fc->mod_name[0] != '\0') return 0;
    if (!FrogCustom_SupportsStripeColor((int)fc->model_id)) return 0;
    return (s_cust_target == 2) ? 2 : 1;
}

static uint8_t customizer_target_flag(int mode) {
    if (mode == 1) return FROG_CUSTOM_FLAG_STRIPE_RGB;
    if (mode == 2) return FROG_CUSTOM_FLAG_FEET_RGB;
    return FROG_CUSTOM_FLAG_PRIMARY_RGB;
}

static void customizer_target_ptrs(FroggerFrogCustomCfg* fc, int mode,
                                   uint8_t** out_r, uint8_t** out_g, uint8_t** out_b) {
    if (mode == 1) {
        *out_r = &fc->stripe_r; *out_g = &fc->stripe_g; *out_b = &fc->stripe_b;
    } else if (mode == 2) {
        *out_r = &fc->feet_r; *out_g = &fc->feet_g; *out_b = &fc->feet_b;
    } else {
        *out_r = &fc->r; *out_g = &fc->g; *out_b = &fc->b;
    }
}

static void customizer_sync_preset_for_player(void) {
    FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cust_player];
    int mode = customizer_target_mode(fc);
    uint8_t *cr = NULL, *cg = NULL, *cb = NULL;
    customizer_target_ptrs(fc, mode, &cr, &cg, &cb);
    s_cust_preset = 0;
    for (int i = 0; i < FROG_CUSTOM_NUM_PRESETS; i++) {
        uint8_t pr = 0, pg = 0, pb = 0;
        FrogCustom_GetPresetRGB(i, &pr, &pg, &pb);
        if (*cr == pr && *cg == pg && *cb == pb) {
            s_cust_preset = i;
            break;
        }
    }
}

void FroggerMenuUI_OpenCustomizer(int player_idx, int lock_player_net) {
    stop_audio_preview_if_active();
    if (player_idx < 0 || player_idx > 3) player_idx = 0;
    s_cust_player      = player_idx;
    s_cust_net_lock    = lock_player_net ? 1 : 0;
    s_cust_sub         = 0;
    s_cust_row         = lock_player_net ? 1 : 0;
    s_cust_target      = 0;
    customizer_sync_preset_for_player();
    s_qa_close_req     = 0;
    s_cust_return_mode = lock_player_net ? MENU_UI_NONE :
                         (s_mode == MENU_UI_GAMEPLAY ? MENU_UI_GAMEPLAY :
                          (s_from_pause ? MENU_UI_PAUSE : MENU_UI_OPTIONS_HUB));
    FrogCustomGL_RescanMods();
    FrogCustom_MarkPreviewDirty();
    s_mode = MENU_UI_CUSTOMIZER;
    seed_nav_state(s_from_pause);
    UI_SetActiveDrawCallback(menu_pages_draw);
}

void FroggerMenuUI_CloseCustomizer(void) {
    if (s_mode == MENU_UI_CUSTOMIZER) {
        s_mode          = MENU_UI_NONE;
        s_cust_net_lock = 0;
    }
}

int FroggerMenuUI_IsCustomizerActive(void) {
    return (s_mode == MENU_UI_CUSTOMIZER) ? 1 : 0;
}

void FroggerMenuUI_OpenPause(int paused_player_port) {
    (void)paused_player_port;
    stop_audio_preview_if_active();
    s_from_pause        = 1;
    s_pause_in_options  = 0;
    s_pause_in_controls = 0;
    s_pause_row         = 0;
    s_popt_row          = 0;
    s_qa_close_req      = 0;
    s_qa_pause_action   = PAUSE_ACTION_NONE;
    s_mode              = MENU_UI_PAUSE;
    seed_nav_state(1);
    UI_SetActiveDrawCallback(menu_pages_draw);
}

void FroggerMenuUI_BeginTransition(void) {
    if (s_pause_in_controls) {
        FroggerControlsUI_Close();
        s_pause_in_controls = 0;
    }
    s_pause_audio_preview = 0;
    s_from_pause          = 0;
    s_pause_in_options    = 0;
    s_cust_net_lock       = 0;
    s_qa_close_req        = 0;
    s_qa_pause_action     = PAUSE_ACTION_NONE;
    s_mode                = MENU_UI_TRANSITION;
    s_transition_frames   = 2;
    UI_SetActiveDrawCallback(menu_pages_draw);
}

void FroggerMenuUI_OpenMuseum(int start_tab) {
    stop_audio_preview_if_active();
    MuseumUI_Open(start_tab);
    s_mode = MENU_UI_MUSEUM;
    UI_SetActiveDrawCallback(menu_pages_draw);
}

void FroggerMenuUI_CloseAll(void) {
    if (s_pause_in_controls) {
        FroggerControlsUI_Close();
        s_pause_in_controls = 0;
    }
    if (MuseumUI_IsOpen()) {
        MuseumUI_Close();
    }
    stop_audio_preview_if_active();
    s_mode             = MENU_UI_NONE;
    s_from_pause       = 0;
    s_pause_in_options = 0;
    s_cust_net_lock    = 0;
    s_transition_frames = 0;
    s_qa_close_req     = 0;
    s_qa_pause_action  = PAUSE_ACTION_NONE;
    UI_SetActiveDrawCallback(NULL);
}

void FroggerMenuUI_SyncVideoDraft(void) {
    if (s_mode == MENU_UI_VIDEO) {
        init_video_draft_from_cfg();
    }
}

int FroggerMenuUI_IsSubPageOpen(void) {
    return (s_mode == MENU_UI_VIDEO ||
            s_mode == MENU_UI_GAMEPLAY ||
            s_mode == MENU_UI_AUDIO ||
            s_mode == MENU_UI_CUSTOMIZER ||
            s_mode == MENU_UI_MUSEUM ||
            s_mode == MENU_UI_PAUSE) ? 1 : 0;
}

int FroggerMenuUI_BlocksGameInput(void) {
    if (FroggerControlsUI_IsActive() || FroggerInput_IsCapturing() || FroggerNetLobbyUI_IsActive()) return 1;
    if (s_mode == MENU_UI_VIDEO ||
        s_mode == MENU_UI_GAMEPLAY ||
        s_mode == MENU_UI_AUDIO ||
        s_mode == MENU_UI_CUSTOMIZER ||
        s_mode == MENU_UI_MUSEUM ||
        s_mode == MENU_UI_PAUSE) {
        return 1;
    }
    return 0;
}

void FroggerMenuUI_QATriggerPauseAction(PauseMenuAction action) {
    s_qa_pause_action = action;
}

void FroggerMenuUI_QAOpenPauseSubPage(int subpage) {
    if (!s_from_pause) return;
    if (s_pause_in_controls) {
        FroggerControlsUI_Close();
        s_pause_in_controls = 0;
    }
    stop_audio_preview_if_active();
    switch (subpage) {
        case 0:
            s_pause_in_options = 0;
            s_mode = MENU_UI_PAUSE;
            UI_SetActiveDrawCallback(menu_pages_draw);
            break;
        case 1:
            s_pause_in_options = 1;
            s_mode = MENU_UI_PAUSE;
            UI_SetActiveDrawCallback(menu_pages_draw);
            break;
        case 2:
            s_pause_in_options = 1;
            FroggerMenuUI_OpenVideo();
            break;
        case 3:
            s_pause_in_options = 1;
            FroggerMenuUI_OpenAudio();
            break;
        case 4:
            s_pause_in_options  = 1;
            s_pause_in_controls = 1;
            s_mode = MENU_UI_PAUSE;
            FroggerControlsUI_Open();
            break;
        case 5:
            s_pause_in_options = 1;
            FroggerMenuUI_OpenGameplay(0);
            break;
        case 6:
            s_pause_in_options = 1;
            FroggerMenuUI_OpenGameplay(1);
            break;
        case 7:
            s_pause_in_options = 1;
            FroggerMenuUI_OpenVideo();
            s_vid_tab = 1;
            s_vid_row = 0;
            break;
        case 8:
            s_pause_in_options = 1;
            s_mode = MENU_UI_PAUSE;
            FroggerMenuUI_OpenCustomizer(FroggerWin32_GetLocalFrogSlot(), 0);
            break;
        default:
            break;
    }
}

void FroggerMenuUI_QACloseSubPage(void) {
    s_qa_close_req = 1;
}

/* ============================================================================
 * Sub-Page Update Logic
 * ============================================================================ */

static void cycle_render_fps(int delta) {
    static const int s_fps_modes[4] = { 0, 60, 120, 144 }; /* 0 = NATIVE (OFF) */
    int cur = 0;
    if (g_frogger_cfg.interpolate_frames) {
        if (g_frogger_cfg.target_render_fps >= 144) cur = 3;
        else if (g_frogger_cfg.target_render_fps >= 120) cur = 2;
        else cur = 1;
    }
    cur = (cur + delta + 4) % 4;
    if (cur == 0) {
        g_frogger_cfg.interpolate_frames = 0;
        g_frogger_cfg.target_render_fps  = (g_frogger_cfg.logic_hz == 25) ? 25 : 30;
    } else {
        g_frogger_cfg.interpolate_frames = 1;
        g_frogger_cfg.target_render_fps  = s_fps_modes[cur];
    }
    FroggerWin32_ResetInterpolation();
    FroggerWin32_CommitVideoField(VID_FIELD_RENDER_FPS);
}

static int get_gfx_preset_state(void) {
    if (g_frogger_cfg.msaa_samples == 0 &&
        !g_frogger_cfg.water_reflections &&
        !g_frogger_cfg.dynamic_lights &&
        !g_frogger_cfg.bloom &&
        !g_frogger_cfg.soft_shadows &&
        !g_frogger_cfg.hd_textures) {
        return 0; /* CLASSIC PS1 (ALL OFF) */
    }
    if (g_frogger_cfg.msaa_samples == 4 &&
        g_frogger_cfg.water_reflections &&
        g_frogger_cfg.dynamic_lights &&
        g_frogger_cfg.bloom &&
        g_frogger_cfg.soft_shadows &&
        g_frogger_cfg.hd_textures) {
        return 1; /* ENHANCED HD (ALL ON) */
    }
    return 2; /* CUSTOM */
}

static void apply_gfx_preset(int preset_id) {
    if (preset_id == 0) {
        g_frogger_cfg.msaa_samples      = 0;
        g_frogger_cfg.water_reflections = 0;
        g_frogger_cfg.dynamic_lights    = 0;
        g_frogger_cfg.bloom             = 0;
        g_frogger_cfg.soft_shadows      = 0;
        g_frogger_cfg.hd_textures       = 0;
    } else {
        g_frogger_cfg.msaa_samples      = 4;
        g_frogger_cfg.water_reflections = 1;
        g_frogger_cfg.dynamic_lights    = 1;
        g_frogger_cfg.bloom             = 1;
        g_frogger_cfg.soft_shadows      = 1;
        g_frogger_cfg.hd_textures       = 1;
    }
    FroggerWin32_CommitVideoField(VID_FIELD_GFX_PRESET);
}

/* Generic row-list mouse hit test: updates *row on hover/click, returns:
 *   0 = no click, +1 = clicked right half / confirm, -1 = clicked left half of value, -99 = right-click back */
static int mouse_hit_rows(float x, float y, float w, float row_h, float hit_h, int count, int* row, int split_lr) {
    if (UI_MouseRightClicked()) {
        UI_MouseConsumeClick();
        return -99;
    }
    int clicked = UI_MouseLeftClicked();
    for (int i = 0; i < count; i++) {
        float ry = y + (float)i * row_h;
        if (UI_MouseHit(x, ry, w, hit_h)) {
            if (UI_MouseMoved() || clicked) {
                *row = i;
            }
            if (clicked) {
                UI_MouseConsumeClick();
                if (split_lr && UI_MouseX() >= x + w * 0.50f && UI_MouseX() < x + w * 0.76f)
                    return -1;
                return +1;
            }
        }
    }
    return 0;
}

static void apply_global_preset(int preset_id) {
    if (FroggerNet_IsActive()) {
        UI_ShowToast("PRESETS LOCKED DURING NETWORK MATCH", 1.8);
        return;
    }
    /* Preserve controls, disc/save paths, window size/mode, and net nickname across presets/resets */
    FroggerConfig saved = g_frogger_cfg;
    if (preset_id == PR_ROW_RESET_ALL) {
        FroggerConfig_SetDefaults();
        g_frogger_cfg.window_width    = saved.window_width;
        g_frogger_cfg.window_height   = saved.window_height;
        g_frogger_cfg.display_monitor = saved.display_monitor;
        g_frogger_cfg.fullscreen      = saved.fullscreen;
        memcpy(g_frogger_cfg.controls, saved.controls, sizeof(saved.controls));
        memcpy(g_frogger_cfg.frog_saved_colors, saved.frog_saved_colors, sizeof(saved.frog_saved_colors));
        strncpy(g_frogger_cfg.disc_image,    saved.disc_image,    sizeof(g_frogger_cfg.disc_image) - 1);
        strncpy(g_frogger_cfg.pc_disc_image, saved.pc_disc_image, sizeof(g_frogger_cfg.pc_disc_image) - 1);
        strncpy(g_frogger_cfg.ost_dir,       saved.ost_dir,       sizeof(g_frogger_cfg.ost_dir) - 1);
        strncpy(g_frogger_cfg.mods_dir,      saved.mods_dir,      sizeof(g_frogger_cfg.mods_dir) - 1);
        strncpy(g_frogger_cfg.save_file,     saved.save_file,     sizeof(g_frogger_cfg.save_file) - 1);
        strncpy(g_frogger_cfg.net_player_name, saved.net_player_name, sizeof(g_frogger_cfg.net_player_name) - 1);
        strncpy(g_frogger_cfg.net_last_ip,   saved.net_last_ip,   sizeof(g_frogger_cfg.net_last_ip) - 1);
        g_frogger_cfg.net_port = saved.net_port;
    } else if (preset_id == PR_ROW_AUTHENTIC) {
        g_frogger_cfg.widescreen            = 0;
        g_frogger_cfg.logic_hz              = 30;
        g_frogger_cfg.interpolate_frames    = 0;
        g_frogger_cfg.target_render_fps     = 30;
        g_frogger_cfg.bilinear_filter       = 0;
        g_frogger_cfg.pgxp_texcorr          = 0;
        g_frogger_cfg.pgxp_zbuffer          = 0;
        g_frogger_cfg.camera_distance_scale = 1.0f;
        g_frogger_cfg.msaa_samples          = 0;
        g_frogger_cfg.water_reflections     = 0;
        g_frogger_cfg.dynamic_lights        = 0;
        g_frogger_cfg.bloom                 = 0;
        g_frogger_cfg.soft_shadows          = 0;
        g_frogger_cfg.hd_textures           = 0;
        g_frogger_cfg.content_mode          = FROGGER_CONTENT_VANILLA;
        g_frogger_cfg.starting_lives        = 3;
        g_frogger_cfg.difficulty            = 1;
        g_frogger_cfg.skip_fmv              = 0;
        for (int p = 0; p < 4; p++) FrogCustom_SetDefaultCfg(&g_frogger_cfg.frog_custom[p]);
    } else if (preset_id == PR_ROW_MODERN_HD) {
        g_frogger_cfg.widescreen            = 1;
        g_frogger_cfg.interpolate_frames    = 1;
        if (g_frogger_cfg.target_render_fps < 60) g_frogger_cfg.target_render_fps = 60;
        g_frogger_cfg.bilinear_filter       = 1;
        g_frogger_cfg.pgxp_texcorr          = 0;
        g_frogger_cfg.pgxp_zbuffer          = 0;
        g_frogger_cfg.msaa_samples          = 4;
        g_frogger_cfg.water_reflections     = 1;
        g_frogger_cfg.dynamic_lights        = 1;
        g_frogger_cfg.bloom                 = 1;
        g_frogger_cfg.soft_shadows          = 1;
        g_frogger_cfg.hd_textures           = 1;
    } else if (preset_id == PR_ROW_RESTORED_DEF) {
        g_frogger_cfg.widescreen            = 1;
        g_frogger_cfg.logic_hz              = 25;
        g_frogger_cfg.interpolate_frames    = 1;
        if (g_frogger_cfg.target_render_fps < 60) g_frogger_cfg.target_render_fps = 60;
        g_frogger_cfg.bilinear_filter       = 1;
        g_frogger_cfg.pgxp_texcorr          = 0;
        g_frogger_cfg.pgxp_zbuffer          = 0;
        g_frogger_cfg.msaa_samples          = 4;
        g_frogger_cfg.water_reflections     = 1;
        g_frogger_cfg.dynamic_lights        = 1;
        g_frogger_cfg.bloom                 = 1;
        g_frogger_cfg.soft_shadows          = 1;
        g_frogger_cfg.hd_textures           = 1;
        g_frogger_cfg.content_mode          = FROGGER_CONTENT_RESTORED;
        g_frogger_cfg.skip_fmv              = 1;
    }

    /* Commit every live subsystem cleanly (honors --ini / --multi-instance / QA guards) */
    FroggerWin32_CommitVideoField(VID_FIELD_WIDESCREEN);
    FroggerWin32_CommitVideoField(VID_FIELD_VSYNC);
    FroggerWin32_CommitVideoField(VID_FIELD_BILINEAR);
    FroggerWin32_CommitVideoField(VID_FIELD_PGXP_TEXCORR);
    FroggerWin32_CommitVideoField(VID_FIELD_PGXP_ZBUFFER);
    FroggerWin32_CommitVideoField(VID_FIELD_CAMERA_SCALE);
    FroggerWin32_CommitVideoField(VID_FIELD_RENDER_FPS);
    FroggerWin32_CommitVideoField(VID_FIELD_LOGIC_HZ);
    FroggerWin32_CommitVideoField(VID_FIELD_GFX_PRESET);
    FroggerWin32_CommitGameplayField(GAME_FIELD_STARTING_LIVES);
    FroggerWin32_CommitGameplayField(GAME_FIELD_DIFFICULTY);
    FroggerWin32_CommitGameplayField(GAME_FIELD_CONTENT_MODE);
    FroggerWin32_CommitGameplayField(GAME_FIELD_LANGUAGE);
    FroggerWin32_CommitGameplayField(GAME_FIELD_SKIP_FMV);
    FroggerWin32_CommitGameplayField(GAME_FIELD_DEBUG_OVERLAY);
    for (int p = 0; p < 4; p++) {
        FroggerWin32_CommitFrogCustom(p);
    }
    if (preset_id == PR_ROW_RESET_ALL) {
        Music_volume = (unsigned char)g_frogger_cfg.music_volume;
        Sound_volume = (unsigned char)g_frogger_cfg.sfx_volume;
        FroggerWin32_CommitAudio(g_frogger_cfg.music_volume, g_frogger_cfg.sfx_volume);
    }
    FroggerWin32_ResetInterpolation();
    init_video_draft_from_cfg();
    FrogCustom_MarkPreviewDirty();
}

static int vid_page_row_count(int page) {
    switch (page) {
        case 0: return 5; /* Hub: Display, Timing & Camera, Graphics FX, PS1 & Disc, Back */
        case 1: return 6; /* Display: Monitor, Mode, Resolution, Aspect, Apply, Back */
        case 2: return 6; /* Timing & Camera: VSync, Render FPS, Logic Hz, Camera Zoom, Retro Cam, Back */
        case 3: return 7; /* Graphics FX: Preset, AA, Water FX, Lights, Bloom, Shadows, Back */
        case 4: return 7; /* PS1 & Disc: Filtering, PGXP Tex, PGXP Z-Buf, HD Textures, Disc Style, PC Color, Back */
        default: return 5;
    }
}

static int update_video_page(int is_pause) {
    if (s_qa_close_req) {
        s_qa_close_req = 0;
        return 1;
    }
    int trig[NAV_COUNT];
    poll_nav_triggers(trig, is_pause);

    int row_count = vid_page_row_count(s_vid_tab);
    float ry0 = (s_vid_tab == 0) ? 148.0f : (row_count <= 6 ? 126.0f : 112.0f);
    float rh  = (s_vid_tab == 0) ? 62.0f  : (row_count <= 6 ? 56.0f  : 50.0f);
    float lx  = (s_vid_tab == 0) ? 180.0f : 72.0f;
    float lw  = (s_vid_tab == 0) ? (UI_VIRT_W - 360.0f) : (UI_VIRT_W - 144.0f);

    int mact = mouse_hit_rows(lx, ry0, lw, rh, rh - 6.0f, row_count, &s_vid_row, (s_vid_tab != 0));
    if (mact == -99) trig[NAV_BACK] = 1;
    else if (mact < 0) trig[NAV_LEFT] = 1;
    else if (mact > 0) trig[NAV_CONFIRM] = 1;

    if (trig[NAV_BACK]) {
        FroggerWin32_PlayMenuHopSfx();
        if (s_vid_tab != 0) {
            s_vid_row = s_vid_tab - 1;
            s_vid_tab = 0;
            return 0;
        }
        return 1;
    }

    if (trig[NAV_UP]) {
        s_vid_row = (s_vid_row + row_count - 1) % row_count;
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        s_vid_row = (s_vid_row + 1) % row_count;
        FroggerWin32_PlayMenuHopSfx();
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);
    int mon_count = PsyX_GetMonitorCount();
    if (mon_count < 1) mon_count = 1;

    if (s_vid_tab == 0) {
        if (trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuHopSfx();
            if (s_vid_row >= 0 && s_vid_row <= 3) {
                s_vid_tab = s_vid_row + 1;
                s_vid_row = 0;
                return 0;
            }
            return 1;
        }
        return 0;
    }

    if (s_vid_tab == 1) {
        /* Display */
        switch (s_vid_row) {
            case 0: /* Monitor */
                if (delta || trig[NAV_CONFIRM]) {
                    s_vid_monitor = (s_vid_monitor + (delta ? delta : +1) + mon_count) % mon_count;
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 1: /* Mode */
                if (delta || trig[NAV_CONFIRM]) {
                    s_vid_dispmode = (s_vid_dispmode + (delta ? delta : +1) + 3) % 3;
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 2: /* Resolution */
                if (delta || trig[NAV_CONFIRM]) {
                    int d = delta ? delta : +1;
                    if (s_vid_res_idx < 0) s_vid_res_idx = 3;
                    else s_vid_res_idx = (s_vid_res_idx + d + NUM_RES_PRESETS) % NUM_RES_PRESETS;
                    s_vid_custom_w = s_res_presets[s_vid_res_idx].w;
                    s_vid_custom_h = s_res_presets[s_vid_res_idx].h;
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 3: /* Aspect */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.widescreen = !g_frogger_cfg.widescreen;
                    FroggerWin32_CommitVideoField(VID_FIELD_WIDESCREEN);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 4: /* Apply */
                if (trig[NAV_CONFIRM]) {
                    g_frogger_cfg.display_monitor = s_vid_monitor;
                    g_frogger_cfg.fullscreen      = s_vid_dispmode;
                    g_frogger_cfg.window_width    = s_vid_custom_w;
                    g_frogger_cfg.window_height   = s_vid_custom_h;
                    FroggerWin32_ApplyWindowMode();
                    FroggerWin32_CommitDisplayMode();
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("DISPLAY APPLIED", 2.0);
                }
                break;
            case 5: /* Back */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_vid_tab = 0; s_vid_row = 0;
                }
                break;
        }
        return 0;
    }

    if (s_vid_tab == 2) {
        /* Timing & Camera */
        switch (s_vid_row) {
            case 0: /* VSync */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.vsync = !g_frogger_cfg.vsync;
                    FroggerWin32_CommitVideoField(VID_FIELD_VSYNC);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 1: /* Render FPS */
                if (delta || trig[NAV_CONFIRM]) {
                    cycle_render_fps(delta ? delta : +1);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 2: /* Logic Hz */
                if (delta || trig[NAV_CONFIRM]) {
                    if (FroggerNet_IsActive()) {
                        UI_ShowToast("LOGIC RATE LOCKED", 2.0);
                        break;
                    }
                    g_frogger_cfg.logic_hz = (g_frogger_cfg.logic_hz == 30) ? 25 : 30;
                    if (!g_frogger_cfg.interpolate_frames) {
                        g_frogger_cfg.target_render_fps = g_frogger_cfg.logic_hz;
                    }
                    FroggerWin32_ResetInterpolation();
                    FroggerWin32_CommitVideoField(VID_FIELD_LOGIC_HZ);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 3: /* Camera Zoom */
                if (delta || trig[NAV_CONFIRM]) {
                    int dir = delta ? delta : +1;
                    if (FroggerNet_IsActive()) {
                        UI_ShowToast("CAMERA ZOOM LOCKED", 2.0);
                        break;
                    }
                    float cur  = g_frogger_cfg.camera_distance_scale;
                    float step = ((dir > 0 && cur >= 1.799f) || (dir < 0 && cur > 1.801f)) ? 0.10f : 0.05f;
                    cur += (dir > 0) ? step : -step;
                    if (cur > 3.50f) cur = 3.50f;
                    if (cur < 0.80f) cur = 0.80f;
                    g_frogger_cfg.camera_distance_scale = floorf(cur * 20.0f + 0.5f) * 0.05f;
                    FroggerWin32_CommitVideoField(VID_FIELD_CAMERA_SCALE);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 4: /* Retro Camera */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.retro_center_camera = !g_frogger_cfg.retro_center_camera;
                    FroggerWin32_CommitVideoField(VID_FIELD_RETRO_CAM);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 5: /* Back */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_vid_tab = 0; s_vid_row = 1;
                }
                break;
        }
        return 0;
    }

    if (s_vid_tab == 3) {
        /* Graphics FX */
        static const int s_msaa_vals[4] = { 0, 2, 4, 8 };
        switch (s_vid_row) {
            case 0: /* Preset */
                if (delta || trig[NAV_CONFIRM]) {
                    int cur = get_gfx_preset_state();
                    int target = (cur == 2) ? (delta < 0 ? 0 : 1) : !cur;
                    apply_gfx_preset(target);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast(target ? "ENHANCED HD" : "CLASSIC PS1", 1.8);
                }
                break;
            case 1: /* AA */
                if (delta || trig[NAV_CONFIRM]) {
                    int cur = 0;
                    for (int k = 0; k < 4; k++) {
                        if (g_frogger_cfg.msaa_samples == s_msaa_vals[k]) { cur = k; break; }
                    }
                    cur = (cur + (delta ? delta : +1) + 4) % 4;
                    g_frogger_cfg.msaa_samples = s_msaa_vals[cur];
                    FroggerWin32_CommitVideoField(VID_FIELD_MSAA);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 2: /* Water FX */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.water_reflections = !g_frogger_cfg.water_reflections;
                    FroggerWin32_CommitVideoField(VID_FIELD_WATER_FX);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 3: /* Lights */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.dynamic_lights = !g_frogger_cfg.dynamic_lights;
                    FroggerWin32_CommitVideoField(VID_FIELD_DYNAMIC_LIGHTS);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 4: /* Bloom */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.bloom = !g_frogger_cfg.bloom;
                    FroggerWin32_CommitVideoField(VID_FIELD_BLOOM);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 5: /* Shadows */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.soft_shadows = !g_frogger_cfg.soft_shadows;
                    FroggerWin32_CommitVideoField(VID_FIELD_SOFT_SHADOWS);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 6: /* Back */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_vid_tab = 0; s_vid_row = 2;
                }
                break;
        }
        return 0;
    }

    /* s_vid_tab == 4: PS1 & Disc */
    switch (s_vid_row) {
        case 0: /* Filtering */
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.bilinear_filter = !g_frogger_cfg.bilinear_filter;
                FroggerWin32_CommitVideoField(VID_FIELD_BILINEAR);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;
        case 1: /* PGXP Tex */
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.pgxp_texcorr = !g_frogger_cfg.pgxp_texcorr;
                FroggerWin32_CommitVideoField(VID_FIELD_PGXP_TEXCORR);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;
        case 2: /* PGXP Z-Buf */
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.pgxp_zbuffer = !g_frogger_cfg.pgxp_zbuffer;
                FroggerWin32_CommitVideoField(VID_FIELD_PGXP_ZBUFFER);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;
        case 3: /* HD Textures */
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.hd_textures = !g_frogger_cfg.hd_textures;
                FroggerWin32_CommitVideoField(VID_FIELD_HD_TEXTURES);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;
        case 4: /* Disc Style */
            if (delta || trig[NAV_CONFIRM]) {
                if (!FroggerWin32_HasBothDiscs()) {
                    UI_ShowToast("SINGLE DISC MODE", 2.0);
                    FroggerWin32_PlayMenuHopSfx();
                } else {
                    int cur_style = FroggerWin32_IsPcDisc() ? 1 : 0;
                    if (delta) {
                        s_pending_disc_style = !s_pending_disc_style;
                        FroggerWin32_PlayMenuHopSfx();
                    } else if (trig[NAV_CONFIRM]) {
                        if (s_pending_disc_style != cur_style) {
                            FroggerWin32_PlayMenuHopSfx();
                            FroggerWin32_RequestRelaunchWithStyle(s_pending_disc_style);
                        } else {
                            s_pending_disc_style = !s_pending_disc_style;
                            FroggerWin32_PlayMenuHopSfx();
                            UI_ShowToast("PRESS AGAIN TO RELAUNCH", 2.0);
                        }
                    }
                }
            }
            break;
        case 5: /* PC Color */
            if (delta || trig[NAV_CONFIRM]) {
                if (!FroggerWin32_IsPcDisc()) {
                    UI_ShowToast("PC DISC ONLY", 1.8);
                } else {
                    g_frogger_cfg.pc_true_color = !g_frogger_cfg.pc_true_color;
                    FroggerWin32_CommitVideoField(VID_FIELD_PC_TRUE_COLOR);
                    UI_ShowToast(g_frogger_cfg.pc_true_color ? "32-BIT COLOR" : "16-BIT COLOR", 1.8);
                }
                FroggerWin32_PlayMenuHopSfx();
            }
            break;
        case 6: /* Back */
            if (trig[NAV_CONFIRM]) {
                FroggerWin32_PlayMenuHopSfx();
                s_vid_tab = 0; s_vid_row = 3;
            }
            break;
    }
    return 0;
}

static int gp_page_row_count(int page) {
    switch (page) {
        case 0: return 6; /* Hub: Rules, Saves, Cheats, Debug, Presets, Back */
        case 1: return 6; /* Rules: Lives, Difficulty, Content, Language, Skip FMV, Back */
        case 2: return 6; /* Saves: Customizer, Museum, Save, Reload, Reset Progress, Back */
        case 3: return 6; /* Cheats: Infinite Lives, Unlock Zones, Unlock Levels, Freeze Timer, Invincible, Back */
        case 4: return 4; /* Debug: Debug Overlay, Wireframe, Tile Overlay, Back */
        case 5: return 5; /* Presets: Classic 1997 PS1, Modern HD, Restored, Reset Defaults, Back */
        default: return 6;
    }
}

static int gp_row_is_disabled(int row) {
    if (s_gp_tab == 2 && Game_running && (row == 1 || row == 2 || row == 3 || row == 4)) {
        return 1;
    }
    return 0;
}

static int update_gameplay_page(int is_pause) {
    if (s_qa_close_req) {
        s_qa_close_req = 0;
        return 1;
    }
    int trig[NAV_COUNT];
    poll_nav_triggers(trig, is_pause);

    int row_count = gp_page_row_count(s_gp_tab);
    float ry0 = (s_gp_tab == 0 || s_gp_tab == 1 || s_gp_tab == 2 || s_gp_tab == 3) ? 128.0f : 156.0f;
    float rh  = (row_count <= 4) ? 64.0f : 56.0f;
    float lx  = (s_gp_tab == 0 || s_gp_tab == 5) ? 160.0f : 80.0f;
    float lw  = (s_gp_tab == 0 || s_gp_tab == 5) ? (UI_VIRT_W - 320.0f) : (UI_VIRT_W - 160.0f);

    int prev_row = s_gp_row;
    int mact = mouse_hit_rows(lx, ry0, lw, rh, rh - 6.0f, row_count, &s_gp_row, (s_gp_tab != 0 && s_gp_tab != 5));
    if (gp_row_is_disabled(s_gp_row)) {
        s_gp_row = prev_row;
        mact = 0;
    }
    if (mact == -99) trig[NAV_BACK] = 1;
    else if (mact < 0) trig[NAV_LEFT] = 1;
    else if (mact > 0) trig[NAV_CONFIRM] = 1;

    if (trig[NAV_BACK]) {
        s_reset_confirm_armed = 0;
        FroggerWin32_PlayMenuHopSfx();
        if (s_gp_tab != 0) {
            s_gp_row = s_gp_tab - 1;
            s_gp_tab = 0;
            return 0;
        }
        return 1;
    }

    if (trig[NAV_UP]) {
        s_reset_confirm_armed = 0;
        do {
            s_gp_row = (s_gp_row + row_count - 1) % row_count;
        } while (gp_row_is_disabled(s_gp_row));
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        s_reset_confirm_armed = 0;
        do {
            s_gp_row = (s_gp_row + 1) % row_count;
        } while (gp_row_is_disabled(s_gp_row));
        FroggerWin32_PlayMenuHopSfx();
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);

    if (s_gp_tab == 0) {
        if (trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuHopSfx();
            if (s_gp_row >= 0 && s_gp_row <= 4) {
                s_gp_tab = s_gp_row + 1;
                s_gp_row = 0;
                return 0;
            }
            return 1;
        }
        return 0;
    }

    if (s_gp_tab == 1) {
        /* Rules */
        switch (s_gp_row) {
            case 0: /* Lives */
                if (delta || trig[NAV_CONFIRM]) {
                    int idx = (g_frogger_cfg.starting_lives == 5) ? 1 :
                              (g_frogger_cfg.starting_lives == 7) ? 2 : 0;
                    static const int s_lives[3] = { 3, 5, 7 };
                    idx = (idx + (delta ? delta : +1) + 3) % 3;
                    g_frogger_cfg.starting_lives = s_lives[idx];
                    FroggerWin32_CommitGameplayField(GAME_FIELD_STARTING_LIVES);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 1: /* Difficulty */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.difficulty = (g_frogger_cfg.difficulty + (delta ? delta : +1) + 3) % 3;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_DIFFICULTY);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 2: /* Content */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.content_mode = !g_frogger_cfg.content_mode;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_CONTENT_MODE);
                    FroggerWin32_PlayMenuHopSfx();
                    UI_ShowToast(g_frogger_cfg.content_mode ? "RESTORED CONTENT" : "VANILLA CONTENT", 1.8);
                }
                break;
            case 3: /* Language */
                if (delta || trig[NAV_CONFIRM]) {
                    if (FroggerNet_IsActive()) {
                        UI_ShowToast("LANGUAGE LOCKED", 1.8);
                    } else {
                        g_frogger_cfg.language = (g_frogger_cfg.language + (delta ? delta : +1) + 5) % 5;
                        FroggerWin32_CommitGameplayField(GAME_FIELD_LANGUAGE);
                        FroggerWin32_PlayMenuHopSfx();
                    }
                }
                break;
            case 4: /* Skip FMV */
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.skip_fmv = !g_frogger_cfg.skip_fmv;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_SKIP_FMV);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 5: /* Back */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_gp_tab = 0; s_gp_row = 0;
                }
                break;
        }
        return 0;
    }

    if (s_gp_tab == 2) {
        /* Saves & Extras */
        switch (s_gp_row) {
            case 0: /* Frog Customizer */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuConfirmSfx();
                    FroggerMenuUI_OpenCustomizer(FroggerWin32_GetLocalFrogSlot(), 0);
                }
                break;
            case 1: /* Museum */
                if (!Game_running && trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuConfirmSfx();
                    FroggerMenuUI_OpenMuseum(MUSEUM_TAB_MAPS);
                }
                break;
            case 2: /* Save */
                if (!Game_running && trig[NAV_CONFIRM]) {
                    FroggerWin32_AutoSave();
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("SAVED", 1.8);
                }
                break;
            case 3: /* Reload */
                if (!Game_running && trig[NAV_CONFIRM]) {
                    int ok = FroggerWin32_ReloadSave();
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast(ok ? "SAVE RELOADED" : "NO SAVE FOUND", 1.8);
                }
                break;
            case 4: /* Reset Progress */
                if (!Game_running && trig[NAV_CONFIRM]) {
                    if (!s_reset_confirm_armed) {
                        s_reset_confirm_armed = 1;
                        FroggerWin32_PlayMenuHopSfx();
                        UI_ShowToast("PRESS AGAIN TO RESET", 2.0);
                    } else {
                        s_reset_confirm_armed = 0;
                        FroggerWin32_ResetProgress();
                        FroggerWin32_PlayMenuConfirmSfx();
                        UI_ShowToast("PROGRESS RESET", 2.0);
                    }
                }
                break;
            case 5: /* Back */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_gp_tab = 0; s_gp_row = 1;
                }
                break;
        }
        return 0;
    }

    if (s_gp_tab == 3) {
        /* Cheats */
        switch (s_gp_row) {
            case 0:
                if (delta || trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(1);
                    FroggerWin32_PlayMenuConfirmSfx();
                }
                break;
            case 1:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(2);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("ZONES UNLOCKED", 1.8);
                }
                break;
            case 2:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(3);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("LEVELS UNLOCKED", 1.8);
                }
                break;
            case 3:
                if (delta || trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(4);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 4:
                if (delta || trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(5);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 5:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_gp_tab = 0; s_gp_row = 2;
                }
                break;
        }
        return 0;
    }

    if (s_gp_tab == 4) {
        /* Debug */
        switch (s_gp_row) {
            case 0:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.debug_overlay = !g_frogger_cfg.debug_overlay;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_DEBUG_OVERLAY);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 1:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.wireframe_mode = !g_frogger_cfg.wireframe_mode;
                    g_dbg_wireframeMode = g_frogger_cfg.wireframe_mode;
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 2:
                if (delta || trig[NAV_CONFIRM]) {
                    extern void FroggerWin32_ToggleGridOverlay(void);
                    FroggerWin32_ToggleGridOverlay();
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 3:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_gp_tab = 0; s_gp_row = 3;
                }
                break;
        }
        return 0;
    }

    /* s_gp_tab == 5: Presets */
    if (trig[NAV_CONFIRM]) {
        switch (s_gp_row) {
            case 0:
                apply_global_preset(PR_ROW_AUTHENTIC);
                FroggerWin32_PlayMenuConfirmSfx();
                UI_ShowToast("CLASSIC 1997 PS1", 2.0);
                break;
            case 1:
                apply_global_preset(PR_ROW_MODERN_HD);
                FroggerWin32_PlayMenuConfirmSfx();
                UI_ShowToast("MODERN HD", 2.0);
                break;
            case 2:
                apply_global_preset(PR_ROW_RESTORED_DEF);
                FroggerWin32_PlayMenuConfirmSfx();
                UI_ShowToast("RESTORED", 2.0);
                break;
            case 3:
                apply_global_preset(PR_ROW_RESET_ALL);
                FroggerWin32_PlayMenuConfirmSfx();
                UI_ShowToast("DEFAULTS RESTORED", 2.0);
                break;
            case 4:
                FroggerWin32_PlayMenuHopSfx();
                s_gp_tab = 0; s_gp_row = 4;
                break;
        }
    }
    return 0;
}

static int update_audio_page(int is_pause) {
    if (s_qa_close_req) {
        s_qa_close_req = 0;
        stop_audio_preview_if_active();
        return 1;
    }
    int trig[NAV_COUNT];
    poll_nav_triggers(trig, is_pause);

    /* Mouse slider click/drag + Back button on Audio page */
    {
        float px = 190.0f, py = 114.0f, pw = UI_VIRT_W - 380.0f;
        float ry = py + 62.0f;
        if (UI_MouseRightClicked()) {
            UI_MouseConsumeClick();
            trig[NAV_BACK] = 1;
        } else {
            for (int i = 0; i < AUD_ROW_COUNT; i++) {
                if (UI_MouseHit(px + 20.0f, ry + (float)i * 54.0f, pw - 40.0f, 44.0f)) {
                    if (UI_MouseMoved() || UI_MouseLeftClicked()) s_aud_row = i;
                    if (i == AUD_ROW_BACK && UI_MouseLeftClicked()) {
                        UI_MouseConsumeClick();
                        trig[NAV_CONFIRM] = 1;
                    } else if ((i == AUD_ROW_MUSIC || i == AUD_ROW_SFX) && UI_MouseLeftDown()) {
                        float sx = px + 230.0f, sw = 225.0f;
                        if (UI_MouseX() >= sx - 8.0f && UI_MouseX() <= sx + sw + 8.0f) {
                            float t = (UI_MouseX() - sx) / sw;
                            if (t < 0.0f) t = 0.0f; if (t > 1.0f) t = 1.0f;
                            int v = (int)(t * 8.0f + 0.5f);
                            if (i == AUD_ROW_MUSIC && v != (int)Music_volume) {
                                Music_volume = (unsigned char)v;
                                FroggerWin32_CommitAudio(v, (int)Sound_volume);
                                FroggerWin32_PlayMenuHopSfx();
                            } else if (i == AUD_ROW_SFX && v != (int)Sound_volume) {
                                Sound_volume = (unsigned char)v;
                                FroggerWin32_CommitAudio((int)Music_volume, v);
                                FroggerWin32_PlayMenuHopSfx();
                            }
                        }
                    }
                }
            }
        }
    }

    if (trig[NAV_BACK]) {
        stop_audio_preview_if_active();
        FroggerWin32_PlayMenuHopSfx();
        return 1;
    }

    if (trig[NAV_UP]) {
        s_aud_row = (s_aud_row + AUD_ROW_COUNT - 1) % AUD_ROW_COUNT;
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        s_aud_row = (s_aud_row + 1) % AUD_ROW_COUNT;
        FroggerWin32_PlayMenuHopSfx();
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);
    if (s_aud_row == AUD_ROW_MUSIC && delta) {
        int mv = (int)Music_volume + delta;
        if (mv < 0) mv = 0;
        if (mv > 8) mv = 8;
        if (mv != (int)Music_volume) {
            Music_volume = (unsigned char)mv;
            FroggerWin32_CommitAudio(mv, (int)Sound_volume);
            FroggerWin32_PlayMenuHopSfx();
        }
    } else if (s_aud_row == AUD_ROW_SFX && delta) {
        int sv = (int)Sound_volume + delta;
        if (sv < 0) sv = 0;
        if (sv > 8) sv = 8;
        if (sv != (int)Sound_volume) {
            Sound_volume = (unsigned char)sv;
            FroggerWin32_CommitAudio((int)Music_volume, sv);
            FroggerWin32_PlayMenuHopSfx();
        }
    } else if (s_aud_row == AUD_ROW_BACK && trig[NAV_CONFIRM]) {
        stop_audio_preview_if_active();
        FroggerWin32_PlayMenuHopSfx();
        return 1;
    }

    return 0;
}

static int customizer_get_choice_index(const FroggerFrogCustomCfg* fc) {
    int mod_cnt = FrogCustomGL_GetModCount();
    if (fc->mod_name[0] != '\0') {
        for (int i = 0; i < mod_cnt; i++) {
            const FrogModPackInfo* m = FrogCustomGL_GetModInfo(i);
            if (m && strcmp(m->name, fc->mod_name) == 0) {
                return FROG_CUSTOM_NUM_BUILTINS + i;
            }
        }
    }
    if (fc->model_id < FROG_CUSTOM_NUM_BUILTINS) return (int)fc->model_id;
    return 0;
}

static void customizer_apply_choice_index(FroggerFrogCustomCfg* fc, int idx, int step_dir) {
    int mod_cnt = FrogCustomGL_GetModCount();
    int total   = FROG_CUSTOM_NUM_BUILTINS + mod_cnt;
    if (total <= 0) total = FROG_CUSTOM_NUM_BUILTINS;
    int dir = (step_dir < 0) ? -1 : 1;
    for (int tries = 0; tries < total; tries++) {
        idx = ((idx % total) + total) % total;
        if (idx < FROG_CUSTOM_NUM_BUILTINS && FrogCustom_IsBuiltInHidden(idx)) {
            idx += dir;
            continue;
        }
        break;
    }
    if (idx < FROG_CUSTOM_NUM_BUILTINS) {
        fc->model_id    = (uint8_t)idx;
        fc->mod_name[0] = '\0';
    } else {
        const FrogModPackInfo* m = FrogCustomGL_GetModInfo(idx - FROG_CUSTOM_NUM_BUILTINS);
        if (m) {
            fc->model_id = 0xFFu;
            strncpy(fc->mod_name, m->name, FROG_CUSTOM_MOD_NAME_LEN - 1);
            fc->mod_name[FROG_CUSTOM_MOD_NAME_LEN - 1] = '\0';
        } else {
            fc->model_id    = 0;
            fc->mod_name[0] = '\0';
        }
    }
}

static void customizer_commit_change(void) {
    FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cust_player];
    FrogCustom_SanitizeCfg(fc);
    FroggerWin32_CommitFrogCustom(s_cust_player);
    FrogCustom_MarkPreviewDirty();
    if (s_cust_net_lock) {
        FroggerNet_SetLocalAppearance(fc);
    }
}

int FroggerMenuUI_UpdateCustomizer(int is_pause) {
    if (s_qa_close_req) {
        s_qa_close_req = 0;
        return 1;
    }
    int trig[NAV_COUNT];
    poll_nav_triggers(trig, is_pause);

    /* Mouse row hover/click + R/G/B slider dragging on Frog Customizer */
    {
        static int s_cust_slider_dirty = 0;
        float lx = 48.0f, lw = 512.0f;
        int rc = (s_cust_sub == 0) ? 7 : 8;
        float ry0 = (s_cust_sub == 0) ? 98.0f : 92.0f;
        float rh  = (s_cust_sub == 0) ? 54.0f : 48.0f;
        float slx = lx + 170.0f, slw = 240.0f;
        int slider_handled = 0;

        if (s_cust_sub == 1 && UI_MouseLeftDown()) {
            for (int r = 2; r <= 4; r++) {
                float sry = ry0 + (float)r * rh;
                if (UI_MouseHit(slx - 8.0f, sry, slw + 16.0f, rh - 6.0f)) {
                    s_cust_row = r;
                    UI_MouseConsumeClick();
                    float t = (UI_MouseX() - slx) / slw;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    uint8_t nv = (uint8_t)(t * 255.0f + 0.5f);
                    FroggerFrogCustomCfg* fc_m = &g_frogger_cfg.frog_custom[s_cust_player];
                    int mode = customizer_target_mode(fc_m);
                    uint8_t flag = customizer_target_flag(mode);
                    uint8_t *mr = NULL, *mg = NULL, *mb = NULL;
                    customizer_target_ptrs(fc_m, mode, &mr, &mg, &mb);
                    uint8_t* ch = (r == 2) ? mr : (r == 3) ? mg : mb;
                    if (*ch != nv || !(fc_m->rgb_enabled & flag)) {
                        *ch = nv;
                        fc_m->rgb_enabled |= flag;
                        customizer_sync_preset_for_player();
                        FrogCustom_MarkPreviewDirty();
                        s_cust_slider_dirty = 1;
                    }
                    slider_handled = 1;
                    break;
                }
            }
        } else if (s_cust_slider_dirty) {
            s_cust_slider_dirty = 0;
            customizer_commit_change();
        }

        if (!slider_handled) {
            int prev_r = s_cust_row;
            int mact = mouse_hit_rows(lx, ry0, lw, rh, rh - 6.0f, rc, &s_cust_row, 1);
            if (s_cust_sub == 0 && s_cust_net_lock && s_cust_row == 0) {
                s_cust_row = prev_r;
                mact = 0;
            }
            if (mact == -99) trig[NAV_BACK] = 1;
            else if (mact < 0) trig[NAV_LEFT] = 1;
            else if (mact > 0) {
                if (s_cust_sub == 1 && s_cust_row >= 2 && s_cust_row <= 4) trig[NAV_RIGHT] = 1;
                else trig[NAV_CONFIRM] = 1;
            }
        }
    }

    if (trig[NAV_BACK]) {
        FroggerWin32_PlayMenuHopSfx();
        if (s_cust_sub != 0) {
            s_cust_sub = 0;
            s_cust_row = 3;
            return 0;
        }
        return 1;
    }

    int cust_rc = (s_cust_sub == 0) ? 7 : 8;
    if (trig[NAV_UP]) {
        do {
            s_cust_row = (s_cust_row + cust_rc - 1) % cust_rc;
        } while (s_cust_sub == 0 && s_cust_net_lock && s_cust_row == 0);
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        do {
            s_cust_row = (s_cust_row + 1) % cust_rc;
        } while (s_cust_sub == 0 && s_cust_net_lock && s_cust_row == 0);
        FroggerWin32_PlayMenuHopSfx();
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);
    FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cust_player];
    int mode = customizer_target_mode(fc);
    uint8_t active_flag = customizer_target_flag(mode);
    uint8_t *active_r = NULL, *active_g = NULL, *active_b = NULL;
    customizer_target_ptrs(fc, mode, &active_r, &active_g, &active_b);

    if (s_cust_sub == 0) {
        switch (s_cust_row) {
            case 0: /* Player */
                if (!s_cust_net_lock && (delta || trig[NAV_CONFIRM])) {
                    s_cust_player = (s_cust_player + (delta ? delta : +1) + 4) % 4;
                    customizer_sync_preset_for_player();
                    FrogCustom_MarkPreviewDirty();
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 1: /* Model */
                if (delta || trig[NAV_CONFIRM]) {
                    int step = delta ? delta : +1;
                    int cur = customizer_get_choice_index(fc);
                    customizer_apply_choice_index(fc, cur + step, step);
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case 2: /* Target */
                if (delta || trig[NAV_CONFIRM]) {
                    if (fc->mod_name[0] == '\0' && FrogCustom_SupportsStripeColor((int)fc->model_id)) {
                        int step = delta ? delta : +1;
                        s_cust_target = (s_cust_target + step + 3) % 3;
                        customizer_sync_preset_for_player();
                        FroggerWin32_PlayMenuHopSfx();
                    } else {
                        s_cust_target = 0;
                        FroggerWin32_PlayMenuHopSfx();
                        UI_ShowToast("PRIMARY ONLY", 1.6);
                    }
                }
                break;
            case 3: /* Colors sub-menu */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    s_cust_sub = 1;
                    s_cust_row = 0;
                }
                break;
            case 4: /* Export OBJ */
                if (trig[NAV_CONFIRM]) {
                    if (fc->mod_name[0] != '\0') {
                        FroggerWin32_PlayMenuHopSfx();
                        UI_ShowToast("ALREADY A MOD", 1.8);
                    } else {
                        char out_dir[256];
                        if (FrogCustom_ExportModelObj((int)fc->model_id, out_dir, sizeof(out_dir)) == 0) {
                            FroggerWin32_PlayMenuConfirmSfx();
                            UI_ShowToast("EXPORTED OBJ", 2.0);
                        } else {
                            FroggerWin32_PlayMenuHopSfx();
                            UI_ShowToast("USE MAIN MENU", 2.0);
                        }
                    }
                }
                break;
            case 5: /* Reset Frog */
                if (trig[NAV_CONFIRM]) {
                    FrogCustom_SetDefaultCfg(fc);
                    s_cust_target = 0;
                    s_cust_preset = 0;
                    customizer_commit_change();
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("RESET TO CLASSIC", 1.8);
                }
                break;
            case 6: /* Back */
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    return 1;
                }
                break;
            default:
                break;
        }
        return 0;
    }

    /* s_cust_sub == 1: Colors */
    switch (s_cust_row) {
        case 0: /* RGB Tint */
            if (delta || trig[NAV_CONFIRM]) {
                fc->rgb_enabled ^= active_flag;
                customizer_commit_change();
                FroggerWin32_PlayMenuHopSfx();
            }
            break;
        case 1: /* Preset */
            if (delta || trig[NAV_CONFIRM]) {
                s_cust_preset = (s_cust_preset + (delta ? delta : +1) + FROG_CUSTOM_NUM_PRESETS) % FROG_CUSTOM_NUM_PRESETS;
                FrogCustom_GetPresetRGB(s_cust_preset, active_r, active_g, active_b);
                fc->rgb_enabled |= active_flag;
                customizer_commit_change();
                FroggerWin32_PlayMenuHopSfx();
            }
            break;
        case 2: /* Red */
            if (delta) {
                int v = (int)(*active_r) + delta * 8;
                if (v < 0) v = 0; if (v > 255) v = 255;
                if ((uint8_t)v != *active_r || !(fc->rgb_enabled & active_flag)) {
                    *active_r = (uint8_t)v;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuHopSfx();
                }
            }
            break;
        case 3: /* Green */
            if (delta) {
                int v = (int)(*active_g) + delta * 8;
                if (v < 0) v = 0; if (v > 255) v = 255;
                if ((uint8_t)v != *active_g || !(fc->rgb_enabled & active_flag)) {
                    *active_g = (uint8_t)v;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuHopSfx();
                }
            }
            break;
        case 4: /* Blue */
            if (delta) {
                int v = (int)(*active_b) + delta * 8;
                if (v < 0) v = 0; if (v > 255) v = 255;
                if ((uint8_t)v != *active_b || !(fc->rgb_enabled & active_flag)) {
                    *active_b = (uint8_t)v;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuHopSfx();
                }
            }
            break;
        case 5: /* Saved Slot */
            if (delta) {
                s_cust_saved_slot = (s_cust_saved_slot + delta + FROG_CUSTOM_NUM_SAVED_COLORS) % FROG_CUSTOM_NUM_SAVED_COLORS;
                FroggerWin32_PlayMenuHopSfx();
            } else if (trig[NAV_CONFIRM]) {
                const FrogSavedColorSlot* sc = &g_frogger_cfg.frog_saved_colors[s_cust_saved_slot];
                if (sc->used) {
                    *active_r = sc->r; *active_g = sc->g; *active_b = sc->b;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("LOADED SLOT", 1.6);
                } else {
                    FroggerWin32_PlayMenuHopSfx();
                    UI_ShowToast("SLOT EMPTY", 1.6);
                }
            }
            break;
        case 6: /* Save Color */
            if (trig[NAV_CONFIRM]) {
                FrogSavedColorSlot* sc = &g_frogger_cfg.frog_saved_colors[s_cust_saved_slot];
                sc->used = 1; sc->r = *active_r; sc->g = *active_g; sc->b = *active_b;
                FroggerWin32_CommitSavedColors();
                FroggerWin32_PlayMenuConfirmSfx();
                UI_ShowToast("COLOR SAVED", 1.6);
            }
            break;
        case 7: /* Back */
            if (trig[NAV_CONFIRM]) {
                FroggerWin32_PlayMenuHopSfx();
                s_cust_sub = 0;
                s_cust_row = 3;
            }
            break;
        default:
            break;
    }

    return 0;
}

int FroggerMenuUI_Update(void) {
    if (s_mode == MENU_UI_VIDEO) {
        if (update_video_page(0)) {
            s_mode = MENU_UI_OPTIONS_HUB;
            return 1;
        }
    } else if (s_mode == MENU_UI_GAMEPLAY) {
        if (update_gameplay_page(0)) {
            s_mode = MENU_UI_OPTIONS_HUB;
            return 1;
        }
    } else if (s_mode == MENU_UI_AUDIO) {
        if (update_audio_page(0)) {
            s_mode = MENU_UI_OPTIONS_HUB;
            return 1;
        }
    } else if (s_mode == MENU_UI_CUSTOMIZER) {
        if (FroggerMenuUI_UpdateCustomizer(0)) {
            if (s_cust_return_mode == MENU_UI_GAMEPLAY) {
                s_mode = MENU_UI_GAMEPLAY;
                seed_nav_state(0);
                return 0;
            }
            s_mode = MENU_UI_OPTIONS_HUB;
            return 1;
        }
    } else if (s_mode == MENU_UI_MUSEUM) {
        if (MuseumUI_Update()) {
            MuseumUI_Close();
            s_mode = MENU_UI_GAMEPLAY;
            seed_nav_state(0);
            return 0;
        }
    }
    return 0;
}

PauseMenuAction FroggerMenuUI_UpdatePause(void) {
    if (s_qa_pause_action != PAUSE_ACTION_NONE) {
        PauseMenuAction act = s_qa_pause_action;
        s_qa_pause_action = PAUSE_ACTION_NONE;
        stop_audio_preview_if_active();
        return act;
    }

    /* Delegate to nested Controls UI if active from Pause -> Options */
    if (s_pause_in_controls) {
        if (FroggerControlsUI_Update()) {
            FroggerControlsUI_Close();
            s_pause_in_controls = 0;
            s_mode              = MENU_UI_PAUSE;
            s_pause_in_options  = 1;
            UI_SetActiveDrawCallback(menu_pages_draw);
            seed_nav_state(1);
            FroggerWin32_PlayMenuHopSfx();
        }
        return PAUSE_ACTION_NONE;
    }

    /* Delegate to nested Video / Audio / Gameplay sub-pages */
    if (s_mode == MENU_UI_VIDEO) {
        if (update_video_page(1)) {
            s_mode             = MENU_UI_PAUSE;
            s_pause_in_options = 1;
            seed_nav_state(1);
        }
        return PAUSE_ACTION_NONE;
    }
    if (s_mode == MENU_UI_AUDIO) {
        if (update_audio_page(1)) {
            s_mode             = MENU_UI_PAUSE;
            s_pause_in_options = 1;
            seed_nav_state(1);
        }
        return PAUSE_ACTION_NONE;
    }
    if (s_mode == MENU_UI_GAMEPLAY) {
        if (update_gameplay_page(1)) {
            s_mode             = MENU_UI_PAUSE;
            s_pause_in_options = 1;
            seed_nav_state(1);
        }
        return PAUSE_ACTION_NONE;
    }
    if (s_mode == MENU_UI_CUSTOMIZER) {
        if (FroggerMenuUI_UpdateCustomizer(1)) {
            if (s_cust_return_mode == MENU_UI_GAMEPLAY) {
                s_mode = MENU_UI_GAMEPLAY;
            } else {
                s_mode             = MENU_UI_PAUSE;
                s_pause_in_options = 1;
            }
            seed_nav_state(1);
        }
        return PAUSE_ACTION_NONE;
    }

    int trig[NAV_COUNT];
    poll_nav_triggers(trig, 1);

    int net_active = FroggerNet_IsActive();

    int arcade_active = FroggerArcade_IsActive();
    int compact_opts  = (net_active || arcade_active);
    if (s_pause_in_options) {
        int popt_count = compact_opts ? 4 : POPT_ROW_COUNT;
        if (s_popt_row >= popt_count) s_popt_row = 0;
        {
            float px = 260.0f, py = compact_opts ? 104.0f : 56.0f, pw = UI_VIRT_W - 520.0f;
            float ry0 = py + (compact_opts ? 62.0f : 56.0f);
            float rh  = compact_opts ? 50.0f : 40.0f;
            float hh  = compact_opts ? 42.0f : 34.0f;
            int mact = mouse_hit_rows(px + 24.0f, ry0, pw - 48.0f, rh, hh, popt_count, &s_popt_row, 0);
            if (mact == -99) trig[NAV_BACK] = 1;
            else if (mact > 0) trig[NAV_CONFIRM] = 1;
        }
        if (trig[NAV_BACK] || s_qa_close_req) {
            s_qa_close_req     = 0;
            s_pause_in_options = 0;
            FroggerWin32_PlayMenuHopSfx();
            return PAUSE_ACTION_NONE;
        }
        if (trig[NAV_UP]) {
            s_popt_row = (s_popt_row + popt_count - 1) % popt_count;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_DOWN]) {
            s_popt_row = (s_popt_row + 1) % popt_count;
            FroggerWin32_PlayMenuHopSfx();
        } else if (trig[NAV_CONFIRM]) {
            FroggerWin32_PlayMenuConfirmSfx();
            if (compact_opts) {
                switch (s_popt_row) {
                    case 0: FroggerMenuUI_OpenVideo(); break;
                    case 1: FroggerMenuUI_OpenAudio(); break;
                    case 2:
                        s_pause_in_controls = 1;
                        FroggerControlsUI_Open();
                        break;
                    case 3:
                    default:
                        s_pause_in_options = 0;
                        break;
                }
            } else {
                switch (s_popt_row) {
                    case POPT_ROW_VIDEO:
                        FroggerMenuUI_OpenVideo();
                        break;
                    case POPT_ROW_AUDIO:
                        FroggerMenuUI_OpenAudio();
                        break;
                    case POPT_ROW_CONTROLS:
                        s_pause_in_controls = 1;
                        FroggerControlsUI_Open();
                        break;
                    case POPT_ROW_CUSTOMIZER:
                        FroggerMenuUI_OpenCustomizer(FroggerWin32_GetLocalFrogSlot(), 0);
                        break;
                    case POPT_ROW_GAMEPLAY:
                        FroggerMenuUI_OpenGameplay(0);
                        break;
                    case POPT_ROW_CHEATS:
                        FroggerMenuUI_OpenGameplay(1);
                        break;
                    case POPT_ROW_PRESETS:
                        FroggerMenuUI_OpenGameplay(2);
                        break;
                    case POPT_ROW_BACK:
                        s_pause_in_options = 0;
                        break;
                    default:
                        break;
                }
            }
        }
        return PAUSE_ACTION_NONE;
    }

    /* Root Pause menu */
    int root_count = net_active ? 3 : (arcade_active ? 4 : PAUSE_ROW_COUNT);
    if (s_pause_row >= root_count) s_pause_row = 0;
    {
        float px  = net_active ? 250.0f : 270.0f;
        float py  = net_active ? 122.0f : (arcade_active ? 108.0f : 92.0f);
        float pw  = UI_VIRT_W - px * 2.0f;
        float ry0 = py + (net_active ? 62.0f : 68.0f);
        float rh  = net_active ? 52.0f : 50.0f;
        int mact = mouse_hit_rows(px + 24.0f, ry0, pw - 48.0f, rh, 42.0f, root_count, &s_pause_row, 0);
        if (mact == -99) trig[NAV_BACK] = 1;
        else if (mact > 0) trig[NAV_CONFIRM] = 1;
    }
    if (trig[NAV_BACK] || trig[NAV_START]) {
        FroggerWin32_PlayMenuHopSfx();
        return PAUSE_ACTION_RESUME;
    }
    if (trig[NAV_UP]) {
        s_pause_row = (s_pause_row + root_count - 1) % root_count;
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        s_pause_row = (s_pause_row + 1) % root_count;
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_CONFIRM]) {
        FroggerWin32_PlayMenuConfirmSfx();
        if (net_active) {
            switch (s_pause_row) {
                case 0: return PAUSE_ACTION_RESUME;
                case 1:
                    s_pause_in_options = 1;
                    s_popt_row         = 0;
                    return PAUSE_ACTION_NONE;
                case 2: return PAUSE_ACTION_MAIN_MENU;
                default: break;
            }
        } else if (arcade_active) {
            switch (s_pause_row) {
                case 0: return PAUSE_ACTION_RESUME;
                case 1:
                    FroggerArcade_RestartGame();
                    return PAUSE_ACTION_RESUME;
                case 2:
                    s_pause_in_options = 1;
                    s_popt_row         = 0;
                    return PAUSE_ACTION_NONE;
                case 3: return PAUSE_ACTION_MAIN_MENU;
                default: break;
            }
        } else {
            switch (s_pause_row) {
                case PAUSE_ROW_RESUME:       return PAUSE_ACTION_RESUME;
                case PAUSE_ROW_RESTART:      return PAUSE_ACTION_RESTART;
                case PAUSE_ROW_OPTIONS:
                    s_pause_in_options = 1;
                    s_popt_row         = 0;
                    return PAUSE_ACTION_NONE;
                case PAUSE_ROW_LEVEL_SELECT: return PAUSE_ACTION_LEVEL_SELECT;
                case PAUSE_ROW_MAIN_MENU:    return PAUSE_ACTION_MAIN_MENU;
                default:                     break;
            }
        }
    }

    return PAUSE_ACTION_NONE;
}

/* ============================================================================
 * Visual Rendering
 * ============================================================================ */

static void draw_row_highlight(float x, float y, float w, float h, int selected) {
    (void)x; (void)y; (void)w; (void)h; (void)selected;
}

static void draw_menu_footer_tip(float px, float py, float pw, float ph, const char* tip) {
    (void)px; (void)py; (void)pw; (void)ph; (void)tip;
}

static void draw_menu_text(float x, float y, float scale, int selected, int disabled, const char* text) {
    if (disabled) {
        UI_DrawTextOutlined(x, y, scale, UI_COL_DIM, UI_COL_BLACK, text);
    } else if (selected) {
        UI_DrawTextSelected(x, y, scale, text);
    } else {
        UI_DrawTextOutlined(x, y, scale, UI_COL_WHITE, UI_COL_BLACK, text);
    }
}

static void draw_menu_text_centered(float cx, float y, float scale, int selected, int disabled, const char* text) {
    if (disabled) {
        UI_DrawTextCenteredOutlined(cx, y, scale, UI_COL_DIM, UI_COL_BLACK, text);
    } else if (selected) {
        UI_DrawTextCenteredSelected(cx, y, scale, text);
    } else {
        UI_DrawTextCenteredOutlined(cx, y, scale, UI_COL_WHITE, UI_COL_BLACK, text);
    }
}

static void draw_menu_text_right(float rx, float y, float scale, int selected, int disabled, const char* text) {
    if (disabled) {
        UI_DrawTextRightOutlined(rx, y, scale, UI_COL_DIM, UI_COL_BLACK, text);
    } else if (selected) {
        UI_DrawTextRightSelected(rx, y, scale, text);
    } else {
        UI_DrawTextRightOutlined(rx, y, scale, UI_COL_WHITE, UI_COL_BLACK, text);
    }
}

static void draw_options_hub(void) {
    /* Pure 3D Options Pond */
    (void)s_hub_visible;
    (void)s_hub_lily_idx;
}

static void draw_big_row_lr(float lx, float rx, float ry, float scale, int sel, int disabled,
                            const char* label, const char* val) {
    if (sel) {
        UI_DrawTextSelected(lx - 26.0f, ry, scale, ">");
    }
    draw_menu_text(lx, ry, scale, sel, disabled, label);
    if (val && val[0]) {
        draw_menu_text_right(rx, ry, scale, sel, disabled, val);
    }
}

static void draw_big_row_center(float cx, float ry, float scale, int sel, int disabled, const char* label) {
    char buf[64];
    snprintf(buf, sizeof(buf), sel ? "> %s" : "%s", label);
    draw_menu_text_centered(cx, ry, scale, sel, disabled, buf);
}

static void draw_video_page(void) {
    float cx = UI_VIRT_W * 0.5f;

    if (s_vid_tab == 0) {
        static const char* const k_hub[5] = {
            "DISPLAY", "TIMING & CAMERA", "GRAPHICS FX", "PS1 & DISC", "BACK"
        };
        UI_DrawTextCenteredOutlined(cx, 62.0f, 2.50f, UI_COL_WHITE, UI_COL_BLACK, "VIDEO");
        float ry = 152.0f;
        for (int i = 0; i < 5; i++) {
            draw_big_row_center(cx, ry, 2.15f, (i == s_vid_row), 0, k_hub[i]);
            ry += 62.0f;
        }
        return;
    }

    float lx = 96.0f, rx = UI_VIRT_W - 72.0f;

    if (s_vid_tab == 1) {
        /* Display (6 rows) */
        int mon_count = PsyX_GetMonitorCount();
        if (mon_count < 1) mon_count = 1;
        char mon_name[24];
        PsyX_GetMonitorName(s_vid_monitor, mon_name, sizeof(mon_name));
        if (strlen(mon_name) > 12) { mon_name[11] = '.'; mon_name[12] = '\0'; }

        UI_DrawTextCenteredOutlined(cx, 50.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "DISPLAY");
        char v0[48], v2[32];
        snprintf(v0, sizeof(v0), "%d/%d %s", s_vid_monitor + 1, mon_count, mon_name);
        snprintf(v2, sizeof(v2), "%dx%d", s_vid_custom_w, s_vid_custom_h);
        const char* v1 = (s_vid_dispmode == 0) ? "WINDOWED" : (s_vid_dispmode == 1 ? "BORDERLESS" : "FULLSCREEN");
        const char* v3 = g_frogger_cfg.widescreen ? "16:9" : "4:3";

        float ry = 132.0f, rh = 56.0f, sc = 1.95f;
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_vid_row == 0, 0, "MONITOR", v0);
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_vid_row == 1, 0, "MODE", v1);
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_vid_row == 2, 0, "RESOLUTION", v2);
        draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_vid_row == 3, 0, "ASPECT", v3);
        draw_big_row_center(cx, ry + rh * 4, sc, s_vid_row == 4, 0, "APPLY");
        draw_big_row_center(cx, ry + rh * 5, sc, s_vid_row == 5, 0, "BACK");
        return;
    }

    if (s_vid_tab == 2) {
        /* Timing & Camera (6 rows) */
        UI_DrawTextCenteredOutlined(cx, 50.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "TIMING & CAMERA");
        char vfps[24], vhz[24], vcam[24];
        int rfps = g_frogger_cfg.interpolate_frames ? g_frogger_cfg.target_render_fps : (g_frogger_cfg.logic_hz == 25 ? 25 : 30);
        snprintf(vfps, sizeof(vfps), "%d FPS", rfps);
        snprintf(vhz, sizeof(vhz), "%d HZ", FroggerNet_IsActive() ? FroggerNet_GetMatchLogicHz() : g_frogger_cfg.logic_hz);
        snprintf(vcam, sizeof(vcam), "%.2fX", FroggerNet_IsActive() ? 1.0f : g_frogger_cfg.camera_distance_scale);

        float ry = 132.0f, rh = 56.0f, sc = 1.95f;
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_vid_row == 0, 0, "VSYNC", g_frogger_cfg.vsync ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_vid_row == 1, 0, "RENDER FPS", vfps);
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_vid_row == 2, FroggerNet_IsActive(), "LOGIC HZ", vhz);
        draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_vid_row == 3, FroggerNet_IsActive(), "CAMERA ZOOM", vcam);
        if (!FroggerNet_IsActive()) {
            float t = (g_frogger_cfg.camera_distance_scale - 0.80f) / 2.70f;
            UI_DrawSlider(rx - 300.0f, ry + rh * 3 + 2.0f, 165.0f, 18.0f, t,
                          s_vid_row == 3 ? UI_COL_SELECT : UI_RGBA(74, 214, 128, 255), s_vid_row == 3);
        }
        draw_big_row_lr(lx, rx, ry + rh * 4, sc, s_vid_row == 4, 0, "RETRO CAMERA", g_frogger_cfg.retro_center_camera ? "ON" : "OFF");
        draw_big_row_center(cx, ry + rh * 5, sc, s_vid_row == 5, 0, "BACK");
        return;
    }

    if (s_vid_tab == 3) {
        /* Graphics FX (7 rows) */
        UI_DrawTextCenteredOutlined(cx, 44.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "GRAPHICS FX");
        int preset = get_gfx_preset_state();
        const char* pstr = (preset == 0) ? "CLASSIC" : (preset == 1 ? "ENHANCED" : "CUSTOM");
        char aa[16];
        if (g_frogger_cfg.msaa_samples <= 0) snprintf(aa, sizeof(aa), "OFF");
        else snprintf(aa, sizeof(aa), "%dX", g_frogger_cfg.msaa_samples);

        float ry = 116.0f, rh = 50.0f, sc = 1.90f;
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_vid_row == 0, 0, "PRESET", pstr);
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_vid_row == 1, 0, "ANTI-ALIAS", aa);
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_vid_row == 2, 0, "WATER FX", g_frogger_cfg.water_reflections ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_vid_row == 3, 0, "LIGHTS", g_frogger_cfg.dynamic_lights ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 4, sc, s_vid_row == 4, 0, "BLOOM", g_frogger_cfg.bloom ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 5, sc, s_vid_row == 5, 0, "SHADOWS", g_frogger_cfg.soft_shadows ? "ON" : "OFF");
        draw_big_row_center(cx, ry + rh * 6, sc, s_vid_row == 6, 0, "BACK");
        return;
    }

    /* s_vid_tab == 4: PS1 & Disc (7 rows) */
    UI_DrawTextCenteredOutlined(cx, 44.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "PS1 & DISC");
    const char* dstr = !FroggerWin32_HasBothDiscs() ? (FroggerWin32_IsPcDisc() ? "PC ONLY" : "PS1 ONLY")
                                                    : (s_pending_disc_style ? "PC WIN95" : "PS1");
    const char* cstr = !FroggerWin32_IsPcDisc() ? "PS1 ONLY"
                                                : (g_frogger_cfg.pc_true_color ? "32-BIT" : "16-BIT");
    float ry = 116.0f, rh = 50.0f, sc = 1.90f;
    draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_vid_row == 0, 0, "FILTERING", g_frogger_cfg.bilinear_filter ? "BILINEAR" : "SHARP");
    draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_vid_row == 1, 0, "PGXP TEX", g_frogger_cfg.pgxp_texcorr ? "ON" : "OFF");
    draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_vid_row == 2, 0, "PGXP Z-BUF", g_frogger_cfg.pgxp_zbuffer ? "ON" : "OFF");
    draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_vid_row == 3, 0, "HD TEXTURES", g_frogger_cfg.hd_textures ? "ON" : "OFF");
    draw_big_row_lr(lx, rx, ry + rh * 4, sc, s_vid_row == 4, !FroggerWin32_HasBothDiscs(), "DISC STYLE", dstr);
    draw_big_row_lr(lx, rx, ry + rh * 5, sc, s_vid_row == 5, !FroggerWin32_IsPcDisc(), "PC COLOR", cstr);
    draw_big_row_center(cx, ry + rh * 6, sc, s_vid_row == 6, 0, "BACK");
}

static void draw_gameplay_page(void) {
    float cx = UI_VIRT_W * 0.5f;

    if (s_gp_tab == 0) {
        static const char* const k_hub[6] = {
            "RULES", "SAVES & EXTRAS", "CHEATS", "DEBUG", "PRESETS", "BACK"
        };
        UI_DrawTextCenteredOutlined(cx, 52.0f, 2.50f, UI_COL_WHITE, UI_COL_BLACK, "GAMEPLAY");
        float ry = 132.0f;
        for (int i = 0; i < 6; i++) {
            draw_big_row_center(cx, ry, 2.08f, (i == s_gp_row), 0, k_hub[i]);
            ry += 56.0f;
        }
        return;
    }

    float lx = 104.0f, rx = UI_VIRT_W - 80.0f;

    if (s_gp_tab == 1) {
        /* Rules (6 rows) */
        UI_DrawTextCenteredOutlined(cx, 50.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "RULES");
        char lives[16];
        snprintf(lives, sizeof(lives), "%d", g_frogger_cfg.starting_lives);
        const char* diff = (g_frogger_cfg.difficulty == 0) ? "EASY" : (g_frogger_cfg.difficulty == 1 ? "NORMAL" : "HARD");
        static const char* const k_lang[5] = { "ENGLISH", "ITALIAN", "GERMAN", "FRENCH", "SPANISH" };
        int li = (g_frogger_cfg.language >= 0 && g_frogger_cfg.language <= 4) ? g_frogger_cfg.language : 0;

        float ry = 132.0f, rh = 56.0f, sc = 1.95f;
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_gp_row == 0, 0, "LIVES", lives);
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_gp_row == 1, 0, "DIFFICULTY", diff);
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_gp_row == 2, 0, "CONTENT", g_frogger_cfg.content_mode ? "RESTORED" : "VANILLA");
        draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_gp_row == 3, 0, "LANGUAGE", k_lang[li]);
        draw_big_row_lr(lx, rx, ry + rh * 4, sc, s_gp_row == 4, 0, "SKIP FMV", g_frogger_cfg.skip_fmv ? "ON" : "OFF");
        draw_big_row_center(cx, ry + rh * 5, sc, s_gp_row == 5, 0, "BACK");
        return;
    }

    if (s_gp_tab == 2) {
        /* Saves & Extras (6 rows) */
        UI_DrawTextCenteredOutlined(cx, 50.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "SAVES & EXTRAS");
        int dis = Game_running ? 1 : 0;
        float ry = 132.0f, rh = 56.0f, sc = 1.95f;
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_gp_row == 0, 0, "CUSTOMIZER", "OPEN");
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_gp_row == 1, dis, "MUSEUM", dis ? "MENU" : "OPEN");
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_gp_row == 2, dis, "SAVE", dis ? "MENU" : "NOW");
        draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_gp_row == 3, dis, "RELOAD", dis ? "MENU" : "LOAD");
        draw_big_row_lr(lx, rx, ry + rh * 4, sc, s_gp_row == 4, dis, "RESET DATA",
                        dis ? "MENU" : (s_reset_confirm_armed ? "CONFIRM" : "RESET"));
        draw_big_row_center(cx, ry + rh * 5, sc, s_gp_row == 5, 0, "BACK");
        return;
    }

    if (s_gp_tab == 3) {
        /* Cheats (6 rows) */
        UI_DrawTextCenteredOutlined(cx, 50.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "CHEATS");
        float ry = 132.0f, rh = 56.0f, sc = 1.95f;
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_gp_row == 0, 0, "INF LIVES", Cheat_infinite_lives_toggle ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_gp_row == 1, 0, "ALL ZONES", "UNLOCK");
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_gp_row == 2, 0, "ALL LEVELS", "UNLOCK");
        draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_gp_row == 3, 0, "FREEZE TIME", Cheat_time_toggle ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 4, sc, s_gp_row == 4, 0, "INVINCIBLE", Cheat_collision_toggle ? "ON" : "OFF");
        draw_big_row_center(cx, ry + rh * 5, sc, s_gp_row == 5, 0, "BACK");
        return;
    }

    if (s_gp_tab == 4) {
        /* Debug (4 rows) */
        extern int FroggerWin32_IsGridOverlayEnabled(void);
        UI_DrawTextCenteredOutlined(cx, 66.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "DEBUG");
        float ry = 162.0f, rh = 64.0f, sc = 2.02f;
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_gp_row == 0, 0, "STATS HUD", g_frogger_cfg.debug_overlay ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_gp_row == 1, 0, "WIREFRAME", g_frogger_cfg.wireframe_mode ? "ON" : "OFF");
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_gp_row == 2, 0, "TILE GRID", FroggerWin32_IsGridOverlayEnabled() ? "ON" : "OFF");
        draw_big_row_center(cx, ry + rh * 3, sc, s_gp_row == 3, 0, "BACK");
        return;
    }

    /* s_gp_tab == 5: Presets (5 rows) */
    static const char* const k_pr[5] = {
        "CLASSIC 1997 PS1", "MODERN HD", "RESTORED", "RESET DEFAULTS", "BACK"
    };
    UI_DrawTextCenteredOutlined(cx, 62.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "PRESETS");
    float ry = 158.0f;
    for (int i = 0; i < 5; i++) {
        draw_big_row_center(cx, ry, 2.02f, (i == s_gp_row), 0, k_pr[i]);
        ry += 58.0f;
    }
}

static void draw_audio_page(void) {
    float lx = 140.0f, rx = UI_VIRT_W - 140.0f;
    float cx = UI_VIRT_W * 0.5f;
    UI_DrawTextCenteredOutlined(cx, 84.0f, 2.45f, UI_COL_WHITE, UI_COL_BLACK, "AUDIO");

    float ry = 176.0f;
    for (int i = 0; i < AUD_ROW_COUNT; i++) {
        int sel = (i == s_aud_row);
        if (i == AUD_ROW_BACK) {
            draw_big_row_center(cx, ry + 14.0f, 2.05f, sel, 0, "BACK");
        } else {
            int vol = (i == AUD_ROW_MUSIC) ? (int)Music_volume : (int)Sound_volume;
            char vbuf[16];
            snprintf(vbuf, sizeof(vbuf), "%d/8", vol);
            if (sel) UI_DrawTextSelected(lx - 26.0f, ry + 10.0f, 2.00f, ">");
            draw_menu_text(lx, ry + 10.0f, 2.00f, sel, 0, i == AUD_ROW_MUSIC ? "MUSIC" : "SFX");
            UI_DrawSlider(lx + 165.0f, ry + 10.0f, 260.0f, 20.0f, (float)vol / 8.0f,
                          sel ? UI_COL_SELECT : UI_RGBA(74, 214, 128, 255), sel);
            draw_menu_text_right(rx, ry + 10.0f, 1.95f, sel, 0, vbuf);
        }
        ry += 68.0f;
    }
}

void FroggerMenuUI_DrawCustomizer(void) {
    float cx = UI_VIRT_W * 0.5f;
    UI_DrawTextCenteredOutlined(cx, 28.0f, 2.30f, UI_COL_WHITE, UI_COL_BLACK,
                                s_cust_sub == 0 ? "FROG CUSTOMIZER" : "FROG COLORS");

    FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cust_player];
    int mode = customizer_target_mode(fc);
    uint8_t active_flag = customizer_target_flag(mode);
    uint8_t active_on   = (fc->rgb_enabled & active_flag) ? 1 : 0;
    uint8_t *ar_p = NULL, *ag_p = NULL, *ab_p = NULL;
    customizer_target_ptrs(fc, mode, &ar_p, &ag_p, &ab_p);
    uint8_t active_r = *ar_p, active_g = *ag_p, active_b = *ab_p;

    float lx = 64.0f;
    float rx = 556.0f;

    if (s_cust_sub == 0) {
        /* Main Customizer: 7 big rows on left, spinning 3D Frog on right */
        float ry = 104.0f, rh = 54.0f, sc = 1.72f;
        char val[48];

        snprintf(val, sizeof(val), "P%d", s_cust_player + 1);
        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_cust_row == 0 && !s_cust_net_lock, s_cust_net_lock, "PLAYER", val);

        if (fc->mod_name[0] != '\0') snprintf(val, sizeof(val), "%.16s", fc->mod_name);
        else snprintf(val, sizeof(val), "%.16s", FrogCustom_GetBuiltInName((int)fc->model_id));
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_cust_row == 1, 0, "MODEL", val);

        int can_stripe = (fc->mod_name[0] == '\0' && FrogCustom_SupportsStripeColor((int)fc->model_id));
        const char* tname = !can_stripe ? "PRIMARY" : (mode == 1 ? "STRIPE" : (mode == 2 ? "FEET" : "SKIN"));
        draw_big_row_lr(lx, rx, ry + rh * 2, sc, s_cust_row == 2, !can_stripe, "TARGET", tname);

        draw_big_row_lr(lx, rx, ry + rh * 3, sc, s_cust_row == 3, 0, "COLORS", "OPEN");
        draw_big_row_center((lx + rx) * 0.5f, ry + rh * 4, sc, s_cust_row == 4, 0, "EXPORT OBJ");
        draw_big_row_center((lx + rx) * 0.5f, ry + rh * 5, sc, s_cust_row == 5, 0, "RESET FROG");
        draw_big_row_center((lx + rx) * 0.5f, ry + rh * 6, sc, s_cust_row == 6, 0, "BACK");
    } else {
        /* Colors Sub-Menu: 8 clean rows on left, spinning 3D Frog on right */
        float ry = 96.0f, rh = 48.0f, sc = 1.62f;
        char val[48];

        draw_big_row_lr(lx, rx, ry + rh * 0, sc, s_cust_row == 0, 0, "TINT", active_on ? "ON" : "OFF");
        snprintf(val, sizeof(val), "%.12s", FrogCustom_GetPresetName(s_cust_preset));
        draw_big_row_lr(lx, rx, ry + rh * 1, sc, s_cust_row == 1, 0, "PRESET", val);

        const char* cn[3] = { "RED", "GREEN", "BLUE" };
        uint8_t cv[3] = { active_r, active_g, active_b };
        uint32_t cc[3] = { UI_RGBA(238, 72, 72, 255), UI_RGBA(74, 220, 112, 255), UI_RGBA(78, 162, 255, 255) };
        for (int k = 0; k < 3; k++) {
            float yk = ry + rh * (float)(2 + k);
            snprintf(val, sizeof(val), "%u", (unsigned)cv[k]);
            draw_big_row_lr(lx, rx, yk, sc, s_cust_row == 2 + k, 0, cn[k], val);
            UI_DrawSlider(lx + 154.0f, yk + 1.0f, 240.0f, 16.0f, (float)cv[k] / 255.0f, cc[k], s_cust_row == 2 + k);
        }

        const FrogSavedColorSlot* sc_slot = &g_frogger_cfg.frog_saved_colors[s_cust_saved_slot];
        if (sc_slot->used) {
            UI_DrawRect(rx - 196.0f, ry + rh * 5 - 1.0f, 20.0f, 18.0f, UI_RGBA(sc_slot->r, sc_slot->g, sc_slot->b, 255));
            UI_DrawRectOutline(rx - 196.0f, ry + rh * 5 - 1.0f, 20.0f, 18.0f, 2.0f, UI_COL_BLACK);
            UI_DrawRectOutline(rx - 194.0f, ry + rh * 5 + 1.0f, 16.0f, 14.0f, 1.0f, UI_COL_WHITE);
            snprintf(val, sizeof(val), "%d #%02X%02X%02X", s_cust_saved_slot + 1,
                     (unsigned)sc_slot->r, (unsigned)sc_slot->g, (unsigned)sc_slot->b);
        } else {
            snprintf(val, sizeof(val), "%d EMPTY", s_cust_saved_slot + 1);
        }
        draw_big_row_lr(lx, rx, ry + rh * 5, sc, s_cust_row == 5, 0, "SLOT", val);
        snprintf(val, sizeof(val), "SAVE SLOT %d", s_cust_saved_slot + 1);
        draw_big_row_center((lx + rx) * 0.5f, ry + rh * 6, sc, s_cust_row == 6, 0, val);
        draw_big_row_center((lx + rx) * 0.5f, ry + rh * 7, sc, s_cust_row == 7, 0, "BACK");
    }

    /* Right side: Spinning 3D Frog floating directly over live 3D pond */
    float vx = 592.0f, vy = 84.0f, vw = 336.0f, vh = 376.0f;
    UI_Flush();
    FrogCustom_RenderPreview3D(fc, vx, vy, vw, vh, (float)(now_sec() * 1.15));

    if (active_on) {
        char sub[24];
        snprintf(sub, sizeof(sub), "#%02X%02X%02X",
                 (unsigned)active_r, (unsigned)active_g, (unsigned)active_b);
        UI_DrawTextCenteredOutlined(vx + vw * 0.5f, vy + vh + 4.0f, 1.55f, UI_COL_WHITE, UI_COL_BLACK, sub);
    }
}

static void draw_pause_menu(void) {
    int net_active = FroggerNet_IsActive();
    float cx = UI_VIRT_W * 0.5f;
    if (!s_pause_in_options) {
        if (net_active) {
            static const char* s_net_pause_labels[3] = { "RESUME", "OPTIONS", "LEAVE MATCH" };
            UI_DrawTextCenteredOutlined(cx, 128.0f, 2.50f, UI_COL_WHITE, UI_COL_BLACK, "NETWORK PAUSE");
            float ry = 212.0f;
            for (int i = 0; i < 3; i++) {
                draw_big_row_center(cx, ry, 2.05f, i == s_pause_row, 0, s_net_pause_labels[i]);
                ry += 62.0f;
            }
            return;
        }
        if (FroggerArcade_IsActive()) {
            static const char* s_arcade_pause_labels[4] = { "RESUME", "RESTART", "OPTIONS", "MAIN MENU" };
            UI_DrawTextCenteredOutlined(cx, 108.0f, 2.50f, UI_COL_WHITE, UI_COL_BLACK, "ARCADE PAUSED");
            float ry = 192.0f;
            for (int i = 0; i < 4; i++) {
                draw_big_row_center(cx, ry, 2.05f, i == s_pause_row, 0, s_arcade_pause_labels[i]);
                ry += 58.0f;
            }
            return;
        }
        const char* s_pause_labels[PAUSE_ROW_COUNT] = {
            "RESUME",
            "RESTART",
            "OPTIONS",
            FroggerWin32_IsMuseumSession() ? "MUSEUM" : "LEVEL SELECT",
            "MAIN MENU"
        };
        UI_DrawTextCenteredOutlined(cx, 88.0f, 2.55f, UI_COL_WHITE, UI_COL_BLACK, "PAUSED");
        float ry = 172.0f;
        for (int i = 0; i < PAUSE_ROW_COUNT; i++) {
            draw_big_row_center(cx, ry, 2.05f, i == s_pause_row, 0, s_pause_labels[i]);
            ry += 58.0f;
        }
    } else {
        if (net_active || FroggerArcade_IsActive()) {
            static const char* s_net_popt_labels[4] = { "VIDEO", "AUDIO", "CONTROLS", "BACK" };
            UI_DrawTextCenteredOutlined(cx, 110.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK,
                                        net_active ? "NET OPTIONS" : "ARCADE OPTIONS");
            float ry = 192.0f;
            for (int i = 0; i < 4; i++) {
                draw_big_row_center(cx, ry, 2.00f, i == s_popt_row, 0, s_net_popt_labels[i]);
                ry += 58.0f;
            }
            return;
        }
        static const char* s_popt_labels[POPT_ROW_COUNT] = {
            "VIDEO", "AUDIO", "CONTROLS", "CUSTOMIZER", "GAMEPLAY", "CHEATS", "PRESETS", "BACK"
        };
        UI_DrawTextCenteredOutlined(cx, 48.0f, 2.35f, UI_COL_WHITE, UI_COL_BLACK, "OPTIONS");
        float ry = 114.0f;
        for (int i = 0; i < POPT_ROW_COUNT; i++) {
            draw_big_row_center(cx, ry, 1.85f, i == s_popt_row, 0, s_popt_labels[i]);
            ry += 48.0f;
        }
    }
}

static void menu_pages_draw(void) {
    switch (s_mode) {
        case MENU_UI_TRANSITION:
            /* Oversized backdrop covers even ultrawide/4:3 backbuffers cleanly (black_drops = 0) */
            UI_DrawRect(-400.0f, -400.0f, UI_VIRT_W + 800.0f, UI_VIRT_H + 800.0f, UI_RGBA(10, 28, 44, 255));
            UI_DrawTextCenteredOutlined(UI_VIRT_W * 0.5f, 260.0f, 2.2f, UI_COL_WHITE, UI_COL_BLACK, "LOADING...");
            if (s_transition_frames > 0) {
                s_transition_frames--;
                if (s_transition_frames == 0) {
                    s_mode = MENU_UI_NONE;
                    UI_SetActiveDrawCallback(NULL);
                }
            }
            break;

        case MENU_UI_OPTIONS_HUB:
            draw_options_hub();
            break;

        case MENU_UI_VIDEO:
            draw_video_page();
            break;

        case MENU_UI_GAMEPLAY:
            draw_gameplay_page();
            break;

        case MENU_UI_AUDIO:
            draw_audio_page();
            break;

        case MENU_UI_CUSTOMIZER:
            FroggerMenuUI_DrawCustomizer();
            break;

        case MENU_UI_MUSEUM:
            MuseumUI_Draw();
            break;

        case MENU_UI_PAUSE:
            draw_pause_menu();
            break;

        case MENU_UI_NONE:
        default:
            break;
    }
}
