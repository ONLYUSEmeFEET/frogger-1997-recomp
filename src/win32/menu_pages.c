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

static int             s_vid_tab              = 0; /* 0 = Display & Timing, 1 = Graphics FX (Opt-In) */
static int             s_vid_row              = 0;
static int             s_vid_monitor          = 0;
static int             s_vid_dispmode         = 0;
static int             s_vid_res_idx          = 3; /* 1280x720 */
static int             s_vid_custom_w         = 1280;
static int             s_vid_custom_h         = 720;

static int             s_gp_tab               = 0; /* 0 = Gameplay & Saves, 1 = Cheats & Debug */
static int             s_gp_row               = 0;
static int             s_reset_confirm_armed  = 0;

static int             s_aud_row              = 0;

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
    s_gp_tab              = (start_tab >= 0 && start_tab <= 2) ? start_tab : 0;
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
    s_cust_row         = lock_player_net ? CUST_ROW_MODEL : CUST_ROW_PLAYER;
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

static int update_video_page(int is_pause) {
    if (s_qa_close_req) {
        s_qa_close_req = 0;
        return 1;
    }
    int trig[NAV_COUNT];
    poll_nav_triggers(trig, is_pause);

    /* Mouse tab & row interaction on Video page */
    {
        float px = 68.0f, py = 20.0f, pw = UI_VIRT_W - 136.0f;
        float tab_w = (pw - 44.0f) * 0.5f;
        if (UI_MouseLeftClicked()) {
            for (int t = 0; t < 2; t++) {
                float tx = px + 18.0f + (float)t * (tab_w + 8.0f);
                if (UI_MouseHit(tx, py + 10.0f, tab_w, 30.0f)) {
                    UI_MouseConsumeClick();
                    if (s_vid_tab != t) {
                        s_vid_tab = t;
                        s_vid_row = 0;
                        FroggerWin32_PlayMenuHopSfx();
                    }
                    return 0;
                }
            }
        }
        int row_count_m = (s_vid_tab == 0) ? VID_ROW_COUNT : VFX_ROW_COUNT;
        float ry0   = (s_vid_tab == 0) ? (py + 46.0f) : (py + 48.0f);
        float rh    = (s_vid_tab == 0) ? 27.0f        : 35.0f;
        float hith  = (s_vid_tab == 0) ? 24.0f        : 29.0f;
        int mact = mouse_hit_rows(px + 18.0f, ry0, pw - 36.0f, rh, hith, row_count_m, &s_vid_row, 1);
        if (mact == -99) trig[NAV_BACK] = 1;
        else if (mact < 0) trig[NAV_LEFT] = 1;
        else if (mact > 0) trig[NAV_CONFIRM] = 1;
    }

    if (trig[NAV_BACK]) {
        FroggerWin32_PlayMenuHopSfx();
        return 1;
    }

    if (trig[NAV_TAB_PREV] || trig[NAV_TAB_NEXT]) {
        s_vid_tab = !s_vid_tab;
        s_vid_row = 0;
        FroggerWin32_PlayMenuHopSfx();
        return 0;
    }

    int row_count = (s_vid_tab == 0) ? VID_ROW_COUNT : VFX_ROW_COUNT;
    if (trig[NAV_UP]) {
        s_vid_row = (s_vid_row + row_count - 1) % row_count;
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        s_vid_row = (s_vid_row + 1) % row_count;
        FroggerWin32_PlayMenuHopSfx();
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);

    if (s_vid_tab == 1) {
        static const int s_msaa_vals[4] = { 0, 2, 4, 8 };
        switch (s_vid_row) {
            case VFX_ROW_PRESET:
                if (delta || trig[NAV_CONFIRM]) {
                    int cur = get_gfx_preset_state();
                    int target = (cur == 2) ? (delta < 0 ? 0 : 1) : !cur;
                    apply_gfx_preset(target);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast(target ? "PRESET: ENHANCED HD" : "PRESET: CLASSIC PS1", 2.0);
                }
                break;
            case VFX_ROW_MSAA:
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
            case VFX_ROW_WATER:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.water_reflections = !g_frogger_cfg.water_reflections;
                    FroggerWin32_CommitVideoField(VID_FIELD_WATER_FX);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case VFX_ROW_LIGHTS:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.dynamic_lights = !g_frogger_cfg.dynamic_lights;
                    FroggerWin32_CommitVideoField(VID_FIELD_DYNAMIC_LIGHTS);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case VFX_ROW_BLOOM:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.bloom = !g_frogger_cfg.bloom;
                    FroggerWin32_CommitVideoField(VID_FIELD_BLOOM);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case VFX_ROW_SHADOWS:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.soft_shadows = !g_frogger_cfg.soft_shadows;
                    FroggerWin32_CommitVideoField(VID_FIELD_SOFT_SHADOWS);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case VFX_ROW_HD_TEX:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.hd_textures = !g_frogger_cfg.hd_textures;
                    FroggerWin32_CommitVideoField(VID_FIELD_HD_TEXTURES);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case VFX_ROW_DISC_STYLE:
                if (delta || trig[NAV_CONFIRM]) {
                    if (!FroggerWin32_HasBothDiscs()) {
                        UI_ShowToast("PROVIDE BOTH PS1 & PC DISCS IN FROGGER.INI TO TOGGLE", 2.5);
                        FroggerWin32_PlayMenuHopSfx();
                    } else {
                        int cur_style = FroggerWin32_IsPcDisc() ? 1 : 0;
                        if (delta) {
                            s_pending_disc_style = !s_pending_disc_style;
                            FroggerWin32_PlayMenuHopSfx();
                            if (s_pending_disc_style != cur_style) {
                                UI_ShowToast("PRESS ENTER TO SWITCH DISC STYLE & RELAUNCH", 2.5);
                            }
                        } else if (trig[NAV_CONFIRM]) {
                            if (s_pending_disc_style != cur_style) {
                                FroggerWin32_PlayMenuHopSfx();
                                FroggerWin32_RequestRelaunchWithStyle(s_pending_disc_style);
                            } else {
                                s_pending_disc_style = !s_pending_disc_style;
                                FroggerWin32_PlayMenuHopSfx();
                                UI_ShowToast("PRESS ENTER AGAIN TO SWITCH & RELAUNCH", 2.5);
                            }
                        }
                    }
                }
                break;
            case VFX_ROW_PC_COLOR:
                if (delta || trig[NAV_CONFIRM]) {
                    if (!FroggerWin32_IsPcDisc()) {
                        UI_ShowToast("PC COLOR DEPTH APPLIES IN PC (WIN95) DISC MODE", 2.0);
                    } else {
                        g_frogger_cfg.pc_true_color = !g_frogger_cfg.pc_true_color;
                        FroggerWin32_CommitVideoField(VID_FIELD_PC_TRUE_COLOR);
                        UI_ShowToast(g_frogger_cfg.pc_true_color ?
                                     "PC TEXTURES: 32-BIT TRUE COLOR" : "PC TEXTURES: 16-BIT RETRO", 1.8);
                    }
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case VFX_ROW_BACK:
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

    int mon_count = PsyX_GetMonitorCount();
    if (mon_count < 1) mon_count = 1;

    switch (s_vid_row) {
        case VID_ROW_MONITOR:
            if (delta || trig[NAV_CONFIRM]) {
                int d = delta ? delta : +1;
                s_vid_monitor = (s_vid_monitor + d + mon_count) % mon_count;
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_DISPMODE:
            if (delta || trig[NAV_CONFIRM]) {
                int d = delta ? delta : +1;
                s_vid_dispmode = (s_vid_dispmode + d + 3) % 3;
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_RES:
            if (delta || trig[NAV_CONFIRM]) {
                int d = delta ? delta : +1;
                if (s_vid_res_idx < 0) s_vid_res_idx = 3;
                else s_vid_res_idx = (s_vid_res_idx + d + NUM_RES_PRESETS) % NUM_RES_PRESETS;
                s_vid_custom_w = s_res_presets[s_vid_res_idx].w;
                s_vid_custom_h = s_res_presets[s_vid_res_idx].h;
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_APPLY:
            if (trig[NAV_CONFIRM]) {
                g_frogger_cfg.display_monitor = s_vid_monitor;
                g_frogger_cfg.fullscreen      = s_vid_dispmode;
                g_frogger_cfg.window_width    = s_vid_custom_w;
                g_frogger_cfg.window_height   = s_vid_custom_h;
                FroggerWin32_ApplyWindowMode();
                FroggerWin32_CommitDisplayMode();
                FroggerWin32_PlayMenuConfirmSfx();
                UI_ShowToast("DISPLAY MODE APPLIED", 2.0);
            }
            break;

        case VID_ROW_ASPECT:
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.widescreen = !g_frogger_cfg.widescreen;
                FroggerWin32_CommitVideoField(VID_FIELD_WIDESCREEN);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_VSYNC:
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.vsync = !g_frogger_cfg.vsync;
                FroggerWin32_CommitVideoField(VID_FIELD_VSYNC);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_FILTER:
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.bilinear_filter = !g_frogger_cfg.bilinear_filter;
                FroggerWin32_CommitVideoField(VID_FIELD_BILINEAR);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_PGXP_TEX:
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.pgxp_texcorr = !g_frogger_cfg.pgxp_texcorr;
                FroggerWin32_CommitVideoField(VID_FIELD_PGXP_TEXCORR);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_PGXP_Z:
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.pgxp_zbuffer = !g_frogger_cfg.pgxp_zbuffer;
                FroggerWin32_CommitVideoField(VID_FIELD_PGXP_ZBUFFER);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_CAM_DIST:
            if (delta || trig[NAV_CONFIRM]) {
                int dir = delta ? delta : +1;
                if (FroggerNet_IsActive()) {
                    UI_ShowToast("CAMERA ZOOM LOCKED IN NETWORK MATCH", 2.0);
                    break;
                }
                float cur  = g_frogger_cfg.camera_distance_scale;
                float step = ((dir > 0 && cur >= 1.799f) || (dir < 0 && cur > 1.801f)) ? 0.10f : 0.05f;
                if (dir > 0) {
                    if (cur < 3.50f) {
                        cur += step;
                        if (cur > 3.50f) cur = 3.50f;
                    }
                } else {
                    cur -= step;
                    if (cur < 0.80f) cur = 0.80f;
                }
                g_frogger_cfg.camera_distance_scale = floorf(cur * 20.0f + 0.5f) * 0.05f;
                FroggerWin32_CommitVideoField(VID_FIELD_CAMERA_SCALE);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_RETRO_CAM:
            if (delta || trig[NAV_CONFIRM]) {
                g_frogger_cfg.retro_center_camera = !g_frogger_cfg.retro_center_camera;
                FroggerWin32_CommitVideoField(VID_FIELD_RETRO_CAM);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_RENDER_FPS:
            if (delta || trig[NAV_CONFIRM]) {
                cycle_render_fps(delta ? delta : +1);
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case VID_ROW_LOGIC_HZ:
            if (delta || trig[NAV_CONFIRM]) {
                if (FroggerNet_IsActive()) {
                    UI_ShowToast("LOGIC RATE LOCKED IN NETWORK MATCH", 2.0);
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

        case VID_ROW_BACK:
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

static int gp_row_is_disabled(int row) {
    if (Game_running && (row == GP_ROW_MUSEUM || row == GP_ROW_SAVE_NOW || row == GP_ROW_RELOAD_SAVE || row == GP_ROW_RESET_PROG)) {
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

    /* Mouse 3-tab & row interaction on Gameplay / Cheats / Presets page */
    {
        float px = 88.0f, py = 24.0f, pw = UI_VIRT_W - 176.0f;
        float tab_w = (pw - 56.0f) / 3.0f;
        if (UI_MouseLeftClicked()) {
            for (int t = 0; t < 3; t++) {
                float tx = px + 20.0f + (float)t * (tab_w + 8.0f);
                if (UI_MouseHit(tx, py + 14.0f, tab_w, 34.0f)) {
                    UI_MouseConsumeClick();
                    if (s_gp_tab != t) {
                        s_gp_tab = t;
                        s_gp_row = 0;
                        s_reset_confirm_armed = 0;
                        FroggerWin32_PlayMenuHopSfx();
                    }
                    return 0;
                }
            }
        }
        int row_count_m = (s_gp_tab == 0) ? GP_ROW_COUNT : (s_gp_tab == 1 ? CH_ROW_COUNT : PR_ROW_COUNT);
        float rh_m      = (s_gp_tab == 0) ? 31.0f : (s_gp_tab == 1 ? 38.0f : 62.0f);
        float hith_m    = rh_m - 5.0f;
        int prev_row = s_gp_row;
        int mact = mouse_hit_rows(px + 20.0f, py + 58.0f, pw - 40.0f, rh_m, hith_m, row_count_m, &s_gp_row, (s_gp_tab != 2));
        if (s_gp_tab == 0 && gp_row_is_disabled(s_gp_row)) {
            s_gp_row = prev_row;
            mact = 0;
        }
        if (mact == -99) trig[NAV_BACK] = 1;
        else if (mact < 0) trig[NAV_LEFT] = 1;
        else if (mact > 0) trig[NAV_CONFIRM] = 1;
    }

    if (trig[NAV_BACK]) {
        s_reset_confirm_armed = 0;
        FroggerWin32_PlayMenuHopSfx();
        return 1;
    }

    if (trig[NAV_TAB_PREV]) {
        s_gp_tab = (s_gp_tab + 2) % 3;
        s_gp_row = 0;
        s_reset_confirm_armed = 0;
        FroggerWin32_PlayMenuHopSfx();
        return 0;
    }
    if (trig[NAV_TAB_NEXT]) {
        s_gp_tab = (s_gp_tab + 1) % 3;
        s_gp_row = 0;
        s_reset_confirm_armed = 0;
        FroggerWin32_PlayMenuHopSfx();
        return 0;
    }

    int row_count = (s_gp_tab == 0) ? GP_ROW_COUNT : (s_gp_tab == 1 ? CH_ROW_COUNT : PR_ROW_COUNT);
    if (trig[NAV_UP]) {
        s_reset_confirm_armed = 0;
        do {
            s_gp_row = (s_gp_row + row_count - 1) % row_count;
        } while (s_gp_tab == 0 && gp_row_is_disabled(s_gp_row));
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        s_reset_confirm_armed = 0;
        do {
            s_gp_row = (s_gp_row + 1) % row_count;
        } while (s_gp_tab == 0 && gp_row_is_disabled(s_gp_row));
        FroggerWin32_PlayMenuHopSfx();
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);

    if (s_gp_tab == 0) {
        switch (s_gp_row) {
            case GP_ROW_LIVES:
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

            case GP_ROW_DIFF:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.difficulty = (g_frogger_cfg.difficulty + (delta ? delta : +1) + 3) % 3;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_DIFFICULTY);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;

            case GP_ROW_CONTENT:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.content_mode = !g_frogger_cfg.content_mode;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_CONTENT_MODE);
                    FroggerWin32_PlayMenuHopSfx();
                    UI_ShowToast(g_frogger_cfg.content_mode ? "CONTENT: RESTORED (NEXT LOAD)" : "CONTENT: VANILLA (NEXT LOAD)", 2.0);
                }
                break;

            case GP_ROW_LANGUAGE:
                if (delta || trig[NAV_CONFIRM]) {
                    if (FroggerNet_IsActive()) {
                        UI_ShowToast("LANGUAGE LOCKED IN NETWORK MATCH", 2.0);
                    } else {
                        g_frogger_cfg.language = (g_frogger_cfg.language + (delta ? delta : +1) + 5) % 5;
                        FroggerWin32_CommitGameplayField(GAME_FIELD_LANGUAGE);
                        FroggerWin32_PlayMenuHopSfx();
                        UI_ShowToast("LANGUAGE APPLIED ON RETURN TO MAIN MENU", 2.0);
                    }
                }
                break;

            case GP_ROW_SKIP_FMV:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.skip_fmv = !g_frogger_cfg.skip_fmv;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_SKIP_FMV);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;

            case GP_ROW_CUSTOMIZER:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuConfirmSfx();
                    FroggerMenuUI_OpenCustomizer(FroggerWin32_GetLocalFrogSlot(), 0);
                    return 0;
                }
                break;

            case GP_ROW_MUSEUM:
                if (!Game_running && trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuConfirmSfx();
                    FroggerMenuUI_OpenMuseum(MUSEUM_TAB_MAPS);
                    return 0;
                }
                break;

            case GP_ROW_SAVE_NOW:
                if (!Game_running && trig[NAV_CONFIRM]) {
                    FroggerWin32_AutoSave();
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("NATIVE SAVE WRITTEN", 2.0);
                }
                break;

            case GP_ROW_RELOAD_SAVE:
                if (!Game_running && trig[NAV_CONFIRM]) {
                    int ok = FroggerWin32_ReloadSave();
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast(ok ? "SAVED PROGRESS RELOADED" : "NO SAVE FILE FOUND", 2.0);
                }
                break;

            case GP_ROW_RESET_PROG:
                if (!Game_running && trig[NAV_CONFIRM]) {
                    if (!s_reset_confirm_armed) {
                        s_reset_confirm_armed = 1;
                        FroggerWin32_PlayMenuHopSfx();
                        UI_ShowToast("PRESS ENTER AGAIN TO CONFIRM RESET", 2.5);
                    } else {
                        s_reset_confirm_armed = 0;
                        FroggerWin32_ResetProgress();
                        FroggerWin32_PlayMenuConfirmSfx();
                        UI_ShowToast("PROGRESS & HIGH SCORES RESET", 2.2);
                    }
                }
                break;

            case GP_ROW_BACK:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    return 1;
                }
                break;
            default:
                break;
        }
    } else if (s_gp_tab == 1) {
        switch (s_gp_row) {
            case CH_ROW_INF_LIVES:
                if (delta || trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(1);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast(Cheat_infinite_lives_toggle ? "CHEAT: INFINITE LIVES ON" : "CHEAT: INFINITE LIVES OFF", 2.0);
                }
                break;
            case CH_ROW_UNLOCK_ZONES:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(2);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("CHEAT: ALL ZONES UNLOCKED", 2.0);
                }
                break;
            case CH_ROW_UNLOCK_LEVELS:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(3);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("CHEAT: ALL LEVELS UNLOCKED", 2.0);
                }
                break;
            case CH_ROW_FREEZE_TIME:
                if (delta || trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(4);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case CH_ROW_INVINCIBLE:
                if (delta || trig[NAV_CONFIRM]) {
                    FroggerWin32_TriggerCheat(5);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case CH_ROW_DEBUG_OVL:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.debug_overlay = !g_frogger_cfg.debug_overlay;
                    FroggerWin32_CommitGameplayField(GAME_FIELD_DEBUG_OVERLAY);
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case CH_ROW_WIREFRAME:
                if (delta || trig[NAV_CONFIRM]) {
                    g_frogger_cfg.wireframe_mode = !g_frogger_cfg.wireframe_mode;
                    g_dbg_wireframeMode = g_frogger_cfg.wireframe_mode;
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case CH_ROW_GRID_OVL:
                if (delta || trig[NAV_CONFIRM]) {
                    extern void FroggerWin32_ToggleGridOverlay(void);
                    FroggerWin32_ToggleGridOverlay();
                    FroggerWin32_PlayMenuHopSfx();
                }
                break;
            case CH_ROW_BACK:
                if (trig[NAV_CONFIRM]) {
                    FroggerWin32_PlayMenuHopSfx();
                    return 1;
                }
                break;
            default:
                break;
        }
    } else if (s_gp_tab == 2) {
        if (trig[NAV_CONFIRM]) {
            switch (s_gp_row) {
                case PR_ROW_AUTHENTIC:
                    apply_global_preset(PR_ROW_AUTHENTIC);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("PRESET APPLIED: AUTHENTIC 1997 PS1", 2.4);
                    break;
                case PR_ROW_MODERN_HD:
                    apply_global_preset(PR_ROW_MODERN_HD);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("PRESET APPLIED: MODERN HD", 2.4);
                    break;
                case PR_ROW_RESTORED_DEF:
                    apply_global_preset(PR_ROW_RESTORED_DEF);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("PRESET APPLIED: RESTORED DEFINITIVE", 2.4);
                    break;
                case PR_ROW_RESET_ALL:
                    apply_global_preset(PR_ROW_RESET_ALL);
                    FroggerWin32_PlayMenuConfirmSfx();
                    UI_ShowToast("ALL SETTINGS RESET TO DEFAULTS", 2.4);
                    break;
                case PR_ROW_BACK:
                    FroggerWin32_PlayMenuHopSfx();
                    return 1;
                default:
                    break;
            }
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
        float lx = 44.0f + 18.0f, lw = 516.0f, ry0 = CUST_ROW_Y0, rh = CUST_ROW_H;
        float slx = lx + 178.0f, slw = 248.0f;
        int slider_handled = 0;

        /* Check direct click/drag on R/G/B slider bars BEFORE mouse_hit_rows to avoid double-decrement */
        if (UI_MouseLeftDown()) {
            for (int r = CUST_ROW_R; r <= CUST_ROW_B; r++) {
                float sry = ry0 + (float)r * rh;
                if (UI_MouseHit(slx - 8.0f, sry, slw + 16.0f, rh - 5.0f)) {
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
                    uint8_t* ch = (r == CUST_ROW_R) ? mr : (r == CUST_ROW_G) ? mg : mb;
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
            int mact = mouse_hit_rows(lx, ry0, lw, rh, rh - 5.0f, CUST_ROW_COUNT, &s_cust_row, 1);
            if (s_cust_net_lock && s_cust_row == CUST_ROW_PLAYER) {
                s_cust_row = prev_r;
                mact = 0;
            }
            if (mact == -99) trig[NAV_BACK] = 1;
            else if (mact < 0) trig[NAV_LEFT] = 1;
            else if (mact > 0) {
                if (s_cust_row >= CUST_ROW_R && s_cust_row <= CUST_ROW_B) trig[NAV_RIGHT] = 1;
                else trig[NAV_CONFIRM] = 1;
            }
        }
    }

    if (trig[NAV_BACK]) {
        FroggerWin32_PlayMenuHopSfx();
        return 1;
    }

    if (trig[NAV_UP]) {
        do {
            s_cust_row = (s_cust_row + CUST_ROW_COUNT - 1) % CUST_ROW_COUNT;
        } while (s_cust_net_lock && s_cust_row == CUST_ROW_PLAYER);
        FroggerWin32_PlayMenuHopSfx();
    } else if (trig[NAV_DOWN]) {
        do {
            s_cust_row = (s_cust_row + 1) % CUST_ROW_COUNT;
        } while (s_cust_net_lock && s_cust_row == CUST_ROW_PLAYER);
        FroggerWin32_PlayMenuHopSfx();
    }

    int delta = trig[NAV_RIGHT] ? +1 : (trig[NAV_LEFT] ? -1 : 0);
    FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cust_player];
    int mode = customizer_target_mode(fc);
    uint8_t active_flag = customizer_target_flag(mode);
    uint8_t *active_r = NULL, *active_g = NULL, *active_b = NULL;
    customizer_target_ptrs(fc, mode, &active_r, &active_g, &active_b);

    switch (s_cust_row) {
        case CUST_ROW_PLAYER:
            if (!s_cust_net_lock && (delta || trig[NAV_CONFIRM])) {
                s_cust_player = (s_cust_player + (delta ? delta : +1) + 4) % 4;
                customizer_sync_preset_for_player();
                FrogCustom_MarkPreviewDirty();
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case CUST_ROW_MODEL:
            if (delta || trig[NAV_CONFIRM]) {
                int step = delta ? delta : +1;
                int cur = customizer_get_choice_index(fc);
                customizer_apply_choice_index(fc, cur + step, step);
                customizer_sync_preset_for_player();
                customizer_commit_change();
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case CUST_ROW_TARGET:
            if (delta || trig[NAV_CONFIRM]) {
                if (fc->mod_name[0] == '\0' && FrogCustom_SupportsStripeColor((int)fc->model_id)) {
                    int step = delta ? delta : +1;
                    s_cust_target = (s_cust_target + step + 3) % 3;
                    customizer_sync_preset_for_player();
                    FroggerWin32_PlayMenuHopSfx();
                } else {
                    s_cust_target = 0;
                    FroggerWin32_PlayMenuHopSfx();
                    UI_ShowToast("STRIPE / FEET COLORS ONLY APPLY TO FROG MODELS", 1.8);
                }
            }
            break;

        case CUST_ROW_RGB_EN:
            if (delta || trig[NAV_CONFIRM]) {
                fc->rgb_enabled ^= active_flag;
                customizer_commit_change();
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case CUST_ROW_PRESET:
            if (delta || trig[NAV_CONFIRM]) {
                s_cust_preset = (s_cust_preset + (delta ? delta : +1) + FROG_CUSTOM_NUM_PRESETS) % FROG_CUSTOM_NUM_PRESETS;
                FrogCustom_GetPresetRGB(s_cust_preset, active_r, active_g, active_b);
                fc->rgb_enabled |= active_flag;
                customizer_commit_change();
                FroggerWin32_PlayMenuHopSfx();
            }
            break;

        case CUST_ROW_R:
            if (delta) {
                int v = (int)(*active_r) + delta * 8;
                if (v < 0) v = 0;
                if (v > 255) v = 255;
                if ((uint8_t)v != *active_r || !(fc->rgb_enabled & active_flag)) {
                    *active_r = (uint8_t)v;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuHopSfx();
                }
            }
            break;

        case CUST_ROW_G:
            if (delta) {
                int v = (int)(*active_g) + delta * 8;
                if (v < 0) v = 0;
                if (v > 255) v = 255;
                if ((uint8_t)v != *active_g || !(fc->rgb_enabled & active_flag)) {
                    *active_g = (uint8_t)v;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuHopSfx();
                }
            }
            break;

        case CUST_ROW_B:
            if (delta) {
                int v = (int)(*active_b) + delta * 8;
                if (v < 0) v = 0;
                if (v > 255) v = 255;
                if ((uint8_t)v != *active_b || !(fc->rgb_enabled & active_flag)) {
                    *active_b = (uint8_t)v;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuHopSfx();
                }
            }
            break;

        case CUST_ROW_SAVED_SLOT:
            if (delta) {
                s_cust_saved_slot = (s_cust_saved_slot + delta + FROG_CUSTOM_NUM_SAVED_COLORS) % FROG_CUSTOM_NUM_SAVED_COLORS;
                FroggerWin32_PlayMenuHopSfx();
            } else if (trig[NAV_CONFIRM]) {
                const FrogSavedColorSlot* sc = &g_frogger_cfg.frog_saved_colors[s_cust_saved_slot];
                if (sc->used) {
                    *active_r = sc->r;
                    *active_g = sc->g;
                    *active_b = sc->b;
                    fc->rgb_enabled |= active_flag;
                    customizer_sync_preset_for_player();
                    customizer_commit_change();
                    FroggerWin32_PlayMenuConfirmSfx();
                    char msg[64];
                    snprintf(msg, sizeof(msg), "LOADED COLOR SLOT %d", s_cust_saved_slot + 1);
                    UI_ShowToast(msg, 1.8);
                } else {
                    FroggerWin32_PlayMenuHopSfx();
                    UI_ShowToast("SLOT IS EMPTY - SAVE A COLOR FIRST", 1.8);
                }
            }
            break;

        case CUST_ROW_SAVE_COLOR:
            if (trig[NAV_CONFIRM]) {
                FrogSavedColorSlot* sc = &g_frogger_cfg.frog_saved_colors[s_cust_saved_slot];
                sc->used = 1;
                sc->r    = *active_r;
                sc->g    = *active_g;
                sc->b    = *active_b;
                FroggerWin32_CommitSavedColors();
                FroggerWin32_PlayMenuConfirmSfx();
                char msg[64];
                snprintf(msg, sizeof(msg), "SAVED #%02X%02X%02X TO SLOT %d",
                         (unsigned)(*active_r), (unsigned)(*active_g), (unsigned)(*active_b), s_cust_saved_slot + 1);
                UI_ShowToast(msg, 2.0);
            }
            break;

        case CUST_ROW_EXPORT:
            if (trig[NAV_CONFIRM]) {
                if (fc->mod_name[0] != '\0') {
                    FroggerWin32_PlayMenuHopSfx();
                    UI_ShowToast("ALREADY A CUSTOM MOD IN mods/frogs/", 2.0);
                } else {
                    char out_dir[256];
                    if (FrogCustom_ExportModelObj((int)fc->model_id, out_dir, sizeof(out_dir)) == 0) {
                        FroggerWin32_PlayMenuConfirmSfx();
                        char msg[300];
                        snprintf(msg, sizeof(msg), "EXPORTED TO %s/", out_dir);
                        UI_ShowToast(msg, 2.6);
                    } else {
                        FroggerWin32_PlayMenuHopSfx();
                        UI_ShowToast("EXPORT UNAVAILABLE MID-LEVEL - USE MAIN MENU", 2.2);
                    }
                }
            }
            break;

        case CUST_ROW_RESET:
            if (trig[NAV_CONFIRM]) {
                FrogCustom_SetDefaultCfg(fc);
                s_cust_target = 0;
                s_cust_preset = 0;
                customizer_commit_change();
                FroggerWin32_PlayMenuConfirmSfx();
                UI_ShowToast("RESET TO CLASSIC FROGGER", 1.8);
            }
            break;

        case CUST_ROW_BACK:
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
    if (selected) {
        UI_DrawRect(x, y, w, h, UI_RGBA(32, 108, 68, 228));
        UI_DrawRect(x, y, 4.0f, h, UI_RGBA(255, 224, 68, 255));
        UI_DrawRectOutline(x, y, w, h, 1.5f, UI_RGBA(255, 228, 72, 245));
    } else {
        UI_DrawRect(x, y, w, h, UI_RGBA(10, 26, 40, 145));
    }
}

static void draw_menu_footer_tip(float px, float py, float pw, float ph, const char* tip) {
    if (!tip || !tip[0]) return;
    UI_DrawRect(px + 18.0f, py + ph - 36.0f, pw - 36.0f, 1.5f, UI_RGBA(66, 134, 118, 190));
    UI_DrawTextCentered(px + pw * 0.5f, py + ph - 24.0f, 1.12f, UI_RGBA(158, 224, 198, 238), tip);
}

static void draw_options_hub(void) {
    /* Pure 3D Options Pond – all 5 lily-pad titles (including native VRAM-composited
     * VIDEO OPTIONS and GAMEPLAY OPTIONS), water reflections, 3D volume logs, and
     * rotating 3D Music/SFX models render directly in the 3D pond with zero overlay box. */
    (void)s_hub_visible;
    (void)s_hub_lily_idx;
}

static void draw_video_page(void) {
    float px = 68.0f, py = 20.0f, pw = UI_VIRT_W - 136.0f, ph = 468.0f;
    UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 236), UI_RGBA(246, 210, 62, 240));

    /* Two tabs at top (matching Gameplay & Cheats layout) */
    float tab_w = (pw - 44.0f) * 0.5f;
    for (int t = 0; t < 2; t++) {
        float tx = px + 18.0f + (float)t * (tab_w + 8.0f);
        int sel = (t == s_vid_tab);
        UI_DrawRect(tx, py + 10.0f, tab_w, 30.0f,
                    sel ? UI_RGBA(34, 114, 72, 245) : UI_RGBA(12, 34, 52, 200));
        UI_DrawRectOutline(tx, py + 10.0f, tab_w, 30.0f, sel ? 2.0f : 1.0f,
                           sel ? UI_RGBA(255, 234, 92, 255) : UI_RGBA(64, 120, 112, 180));
        if (sel) {
            UI_DrawRect(tx, py + 37.5f, tab_w, 2.5f, UI_RGBA(255, 224, 68, 255));
        }
        UI_DrawTextCentered(tx + tab_w * 0.5f, py + 18.0f, 1.45f,
                            sel ? UI_RGBA(255, 244, 150, 255) : UI_RGBA(175, 205, 200, 215),
                            t == 0 ? "DISPLAY & TIMING" : "GRAPHICS FX (OPT-IN)");
    }

    if (s_vid_tab == 1) {
        const char* fx_labels[VFX_ROW_COUNT] = {
            "GRAPHICS PRESET",
            "ANTI-ALIASING (MSAA)",
            "WATER REFLECTIONS & RIPPLES",
            "DYNAMIC POINT LIGHTS",
            "SOFT BLOOM GLOW",
            "SOFT CONTACT SHADOWS",
            "HD TEXTURE PACKS (MODS/TEXTURES/)",
            "DISC VISUAL STYLE (PS1 / PC)",
            "PC TEXTURE COLOR DEPTH",
            "BACK"
        };
        char val[64];
        float ry = py + 48.0f;
        float row_h = 35.0f;
        int preset = get_gfx_preset_state();
        for (int i = 0; i < VFX_ROW_COUNT; i++) {
            int sel = (i == s_vid_row);
            draw_row_highlight(px + 18.0f, ry, pw - 36.0f, row_h - 6.0f, sel);
            uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
            uint32_t vcol = sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235);

            if (i == VFX_ROW_BACK) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 11.0f, 1.50f, lcol, "< BACK >");
                ry += row_h;
                continue;
            }
            UI_DrawText(px + 34.0f, ry + 11.0f, 1.40f, lcol, fx_labels[i]);
            val[0] = '\0';
            switch (i) {
                case VFX_ROW_PRESET:
                    snprintf(val, sizeof(val), "< %s >",
                             preset == 0 ? "CLASSIC PS1 (ALL OFF)" :
                             preset == 1 ? "ENHANCED HD (ALL ON)" : "CUSTOM");
                    break;
                case VFX_ROW_MSAA:
                    if (g_frogger_cfg.msaa_samples <= 0) snprintf(val, sizeof(val), "< OFF >");
                    else snprintf(val, sizeof(val), "< %dX MSAA >", g_frogger_cfg.msaa_samples);
                    break;
                case VFX_ROW_WATER:
                    snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.water_reflections ? "ON" : "OFF");
                    break;
                case VFX_ROW_LIGHTS:
                    snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.dynamic_lights ? "ON" : "OFF");
                    break;
                case VFX_ROW_BLOOM:
                    snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.bloom ? "ON" : "OFF");
                    break;
                case VFX_ROW_SHADOWS:
                    snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.soft_shadows ? "ON" : "OFF");
                    break;
                case VFX_ROW_HD_TEX:
                    if (!g_frogger_cfg.hd_textures) {
                        snprintf(val, sizeof(val), "< OFF >");
                    } else {
                        int cnt = GfxFX_GetLoadedHDTextureCount();
                        if (cnt > 0) snprintf(val, sizeof(val), "< ON (%d LOADED) >", cnt);
                        else snprintf(val, sizeof(val), "< ON (0 FOUND) >");
                    }
                    break;
                case VFX_ROW_DISC_STYLE:
                    if (!FroggerWin32_HasBothDiscs()) {
                        vcol = UI_RGBA(130, 175, 170, 195);
                        snprintf(val, sizeof(val), "%s ONLY (SINGLE DISC)",
                                 FroggerWin32_IsPcDisc() ? "PC" : "PS1");
                    } else {
                        int cur_style = FroggerWin32_IsPcDisc() ? 1 : 0;
                        if (s_pending_disc_style != cur_style) {
                            vcol = UI_RGBA(255, 236, 96, 255);
                            snprintf(val, sizeof(val), "< %s (ENTER TO APPLY) >",
                                     s_pending_disc_style ? "PC WIN95" : "PS1");
                        } else {
                            snprintf(val, sizeof(val), "< %s >",
                                     s_pending_disc_style ? "PC WIN95" : "PS1");
                        }
                    }
                    break;
                case VFX_ROW_PC_COLOR:
                    if (!FroggerWin32_IsPcDisc()) {
                        vcol = UI_RGBA(130, 175, 170, 195);
                        snprintf(val, sizeof(val), "N/A (PS1 MODE)");
                    } else {
                        snprintf(val, sizeof(val), "< %s >",
                                 g_frogger_cfg.pc_true_color ? "32-BIT TRUE COLOR" : "16-BIT RETRO");
                    }
                    break;
                default:
                    break;
            }
            UI_DrawTextRight(px + pw - 34.0f, ry + 11.0f, 1.38f, vcol, val);
            ry += row_h;
        }
        static const char* const k_fx_tips[VFX_ROW_COUNT] = {
            "QUICKLY SWITCH BETWEEN CLASSIC 1997 PS1 AND ENHANCED HD GRAPHICS",
            "SMOOTHES JAGGED 3D POLYGON EDGES WHILE KEEPING PIXEL ART CRISP",
            "ADDS PLANAR WATER REFLECTIONS & ANIMATED RIPPLES ON WATER LEVELS",
            "DYNAMIC POINT GLOW FROM FIREFLIES, EXPLOSIONS & PICKUPS",
            "SOFT GAUSSIAN BLOOM GLOW ON HIGHLIGHTS (APPLIED BEFORE 2D HUD)",
            "SOFT GROUNDED CONTACT SHADOWS UNDER FROGGER & ENTITIES",
            "LOADS OPTIONAL HIGH-RES PNG TEXTURE OVERRIDES FROM mods/textures/",
            "SWITCH BETWEEN PS1 AND 1997 PC (WIN95) DISC ASSETS (RELAUNCHES)",
            "32-BIT FULL COLOR PC TEXTURES VS CLASSIC 16-BIT PS1-VRAM LOOK",
            "RETURN TO PREVIOUS MENU"
        };
        draw_menu_footer_tip(px, py, pw, ph, k_fx_tips[(s_vid_row >= 0 && s_vid_row < VFX_ROW_COUNT) ? s_vid_row : 0]);
        UI_DrawHintBar("Q/E/TAB/LB/RB: SWITCH TAB   UP/DOWN: SELECT   LEFT/RIGHT: ADJUST   ENTER/A: TOGGLE   ESC/B: BACK");
        return;
    }

    int mon_count = PsyX_GetMonitorCount();
    if (mon_count < 1) mon_count = 1;
    char mon_name[32];
    PsyX_GetMonitorName(s_vid_monitor, mon_name, sizeof(mon_name));
    if (strlen(mon_name) > 18) {
        mon_name[17] = '.';
        mon_name[18] = '\0';
    }

    const char* labels[VID_ROW_COUNT] = {
        "TARGET MONITOR",
        "DISPLAY MODE",
        "WINDOW RESOLUTION",
        "APPLY DISPLAY MODE",
        "ASPECT RATIO",
        "VSYNC",
        "TEXTURE FILTERING",
        "PGXP PERSPECTIVE",
        "PGXP Z-BUFFER",
        "CAMERA DISTANCE",
        "RETRO CENTER CAMERA",
        "RENDER FPS",
        "LOGIC TICK RATE",
        "BACK"
    };

    char val[64];
    float ry = py + 46.0f;
    float row_h = 27.0f;
    for (int i = 0; i < VID_ROW_COUNT; i++) {
        int sel = (i == s_vid_row);
        draw_row_highlight(px + 18.0f, ry, pw - 36.0f, row_h - 3.0f, sel);
        uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
        uint32_t vcol = sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235);

        if (i == VID_ROW_APPLY) {
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 7.0f, 1.45f,
                                sel ? UI_RGBA(255, 236, 96, 255) : UI_RGBA(146, 235, 174, 245),
                                "[ APPLY DISPLAY MODE NOW ]");
            ry += row_h;
            continue;
        }
        if (i == VID_ROW_BACK) {
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 7.0f, 1.45f, lcol, "< BACK >");
            ry += row_h;
            continue;
        }

        UI_DrawText(px + 34.0f, ry + 7.0f, 1.38f, lcol, labels[i]);
        val[0] = '\0';
        switch (i) {
            case VID_ROW_MONITOR:
                snprintf(val, sizeof(val), "< %d/%d: %s >", s_vid_monitor + 1, mon_count, mon_name);
                break;
            case VID_ROW_DISPMODE:
                snprintf(val, sizeof(val), "< %s >",
                         s_vid_dispmode == 0 ? "WINDOWED" :
                         s_vid_dispmode == 1 ? "BORDERLESS" : "FULLSCREEN");
                break;
            case VID_ROW_RES:
                snprintf(val, sizeof(val), "< %dx%d%s >",
                         s_vid_custom_w, s_vid_custom_h, (s_vid_res_idx < 0) ? " (CUSTOM)" : "");
                break;
            case VID_ROW_ASPECT:
                snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.widescreen ? "16:9 HOR+" : "CLASSIC 4:3");
                break;
            case VID_ROW_VSYNC:
                snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.vsync ? "ON" : "OFF");
                break;
            case VID_ROW_FILTER:
                snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.bilinear_filter ? "BILINEAR" : "SHARP PS1");
                break;
            case VID_ROW_PGXP_TEX:
                snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.pgxp_texcorr ? "ON" : "OFF");
                break;
            case VID_ROW_PGXP_Z:
                snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.pgxp_zbuffer ? "ON" : "OFF (PS1 OT)");
                break;
            case VID_ROW_CAM_DIST: {
                if (FroggerNet_IsActive()) {
                    snprintf(val, sizeof(val), "LOCKED (1.00X NET)");
                } else {
                    float t = (g_frogger_cfg.camera_distance_scale - 0.80f) / 2.70f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    UI_DrawSlider(px + pw - 300.0f, ry + 6.0f, 175.0f, 14.0f, t, UI_RGBA(74, 214, 128, 255), sel);
                    snprintf(val, sizeof(val), "%.2fX", g_frogger_cfg.camera_distance_scale);
                }
                break;
            }
            case VID_ROW_RETRO_CAM:
                snprintf(val, sizeof(val), "< %s >",
                         g_frogger_cfg.retro_center_camera ? "ON (CENTER BOARD)" : "OFF (FOLLOW FROG)");
                break;
            case VID_ROW_RENDER_FPS:
                if (!g_frogger_cfg.interpolate_frames) {
                    snprintf(val, sizeof(val), "< %d (NATIVE) >", g_frogger_cfg.logic_hz == 25 ? 25 : 30);
                } else {
                    snprintf(val, sizeof(val), "< %d FPS >", g_frogger_cfg.target_render_fps);
                }
                break;
            case VID_ROW_LOGIC_HZ:
                if (FroggerNet_IsActive()) {
                    snprintf(val, sizeof(val), "LOCKED (%d HZ)", FroggerNet_GetMatchLogicHz());
                } else {
                    snprintf(val, sizeof(val), "< %s >",
                             g_frogger_cfg.logic_hz == 25 ? "25 HZ (PAL/PC)" : "30 HZ (NA PS1)");
                }
                break;
            default:
                break;
        }
        UI_DrawTextRight(px + pw - 34.0f, ry + 7.0f, 1.35f, vcol, val);
        ry += row_h;
    }

    static const char* const k_vid_tips[VID_ROW_COUNT] = {
        "CHOOSE WHICH DISPLAY MONITOR THE GAME WINDOW OPENS ON",
        "WINDOWED, BORDERLESS FULLSCREEN, OR EXCLUSIVE FULLSCREEN",
        "WINDOWED RESOLUTION PRESET (PRESS APPLY DISPLAY MODE BELOW)",
        "APPLY MONITOR, DISPLAY MODE & RESOLUTION IMMEDIATELY",
        "16:9 HOR+ EXPANDS VIEW WITHOUT STRETCHING; 4:3 IS CLASSIC PS1",
        "SYNCHRONIZES FRAMES TO MONITOR REFRESH TO PREVENT TEARING",
        "BILINEAR SMOOTHS TEXTURES; SHARP PS1 KEEPS CRISP RETRO PIXELS",
        "REDUCES PS1 TEXTURE WARPING ON ANGLED 3D POLYGONS",
        "USES HARDWARE DEPTH BUFFER INSTEAD OF PS1 ORDERING TABLE",
        "ADJUSTS GAMEPLAY CAMERA ZOOM (DRAG SLIDER OR LEFT/RIGHT)",
        "LOCKS RETRO STAGES TO A CENTERED FULL-BOARD ARCADE CAMERA",
        "DECOUPLED HIGH-FPS INTERPOLATION WITH AUTHENTIC 1997 PHYSICS",
        "30 HZ MATCHES NTSC PS1; 25 HZ MATCHES PAL PS1 & 1997 PC TIMING",
        "RETURN TO PREVIOUS MENU"
    };
    draw_menu_footer_tip(px, py, pw, ph, k_vid_tips[(s_vid_row >= 0 && s_vid_row < VID_ROW_COUNT) ? s_vid_row : 0]);
    UI_DrawHintBar("Q/E/TAB/LB/RB: SWITCH TAB   UP/DOWN: SELECT   LEFT/RIGHT: ADJUST   ENTER/A: APPLY   ALT+ENTER: FULLSCREEN   ESC/B: BACK");
}

static void draw_gameplay_page(void) {
    float px = 88.0f, py = 24.0f, pw = UI_VIRT_W - 176.0f, ph = 456.0f;
    UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 236), UI_RGBA(246, 210, 62, 240));

    /* Three tabs at top */
    float tab_w = (pw - 56.0f) / 3.0f;
    static const char* const s_gp_tab_names[3] = {
        "GAMEPLAY & SAVES",
        "CHEATS & DEBUG",
        "PRESETS & RESET"
    };
    for (int t = 0; t < 3; t++) {
        float tx = px + 20.0f + (float)t * (tab_w + 8.0f);
        int sel = (t == s_gp_tab);
        UI_DrawRect(tx, py + 14.0f, tab_w, 34.0f,
                    sel ? UI_RGBA(34, 114, 72, 245) : UI_RGBA(12, 34, 52, 200));
        UI_DrawRectOutline(tx, py + 14.0f, tab_w, 34.0f, sel ? 2.0f : 1.0f,
                           sel ? UI_RGBA(255, 234, 92, 255) : UI_RGBA(64, 120, 112, 180));
        if (sel) {
            UI_DrawRect(tx, py + 45.5f, tab_w, 2.5f, UI_RGBA(255, 224, 68, 255));
        }
        UI_DrawTextCentered(tx + tab_w * 0.5f, py + 25.0f, 1.35f,
                            sel ? UI_RGBA(255, 244, 150, 255) : UI_RGBA(175, 205, 200, 215),
                            s_gp_tab_names[t]);
    }

    float ry = py + 58.0f;
    float row_h = (s_gp_tab == 0) ? 31.0f : (s_gp_tab == 1 ? 38.0f : 62.0f);

    if (s_gp_tab == 0) {
        const char* labels[GP_ROW_COUNT] = {
            "STARTING LIVES (JP QOL)",
            "DIFFICULTY",
            "CONTENT MODE",
            "LANGUAGE",
            "SKIP INTRO / OUTRO FMV",
            "FROG CUSTOMIZER (P1-P4)",
            "BONUS & ARCHIVE MUSEUM",
            "SAVE PROGRESS NOW",
            "RELOAD SAVED PROGRESS",
            "RESET ALL PROGRESS",
            "BACK"
        };
        char val[64];
        for (int i = 0; i < GP_ROW_COUNT; i++) {
            int disabled = gp_row_is_disabled(i);
            int sel = (!disabled && i == s_gp_row);
            draw_row_highlight(px + 20.0f, ry, pw - 40.0f, row_h - 5.0f, sel);
            uint32_t lcol = disabled ? UI_RGBA(110, 130, 136, 170) :
                            (sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240));
            uint32_t vcol = disabled ? UI_RGBA(110, 130, 136, 170) :
                            (sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235));

            if (i == GP_ROW_BACK) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 9.0f, 1.48f, lcol, "< BACK >");
                ry += row_h;
                continue;
            }

            UI_DrawText(px + 36.0f, ry + 9.0f, 1.38f, lcol, labels[i]);
            val[0] = '\0';
            switch (i) {
                case GP_ROW_LIVES:
                    snprintf(val, sizeof(val), "< %d LIVES >", g_frogger_cfg.starting_lives);
                    break;
                case GP_ROW_DIFF:
                    snprintf(val, sizeof(val), "< %s >",
                             g_frogger_cfg.difficulty == 0 ? "EASY (NO TIMEOUT)" :
                             g_frogger_cfg.difficulty == 1 ? "NORMAL" : "HARD");
                    break;
                case GP_ROW_CONTENT:
                    snprintf(val, sizeof(val), "< %s >",
                             g_frogger_cfg.content_mode ? "RESTORED CONTENT" : "VANILLA (PURIST)");
                    break;
                case GP_ROW_LANGUAGE: {
                    static const char* const k_lang_names[5] = {
                        "ENGLISH", "ITALIAN", "GERMAN", "FRENCH", "SPANISH"
                    };
                    int li = g_frogger_cfg.language;
                    if (li < 0 || li > 4) li = 0;
                    snprintf(val, sizeof(val), "< %s (%s) >", k_lang_names[li], FroggerWin32_GetDiscRegionName());
                    break;
                }
                case GP_ROW_SKIP_FMV:
                    snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.skip_fmv ? "ON" : "OFF");
                    break;
                case GP_ROW_CUSTOMIZER:
                    snprintf(val, sizeof(val), "[ OPEN 3D STUDIO ]");
                    vcol = sel ? UI_RGBA(255, 236, 96, 255) : UI_RGBA(140, 230, 255, 240);
                    break;
                case GP_ROW_MUSEUM:
                    snprintf(val, sizeof(val), "%s", disabled ? "OPTIONS MENU ONLY" : "[ OPEN MUSEUM ]");
                    if (!disabled) vcol = sel ? UI_RGBA(255, 236, 96, 255) : UI_RGBA(160, 245, 195, 240);
                    break;
                case GP_ROW_SAVE_NOW:
                    snprintf(val, sizeof(val), "%s", disabled ? "OPTIONS MENU ONLY" : "[ WRITE SAVE ]");
                    break;
                case GP_ROW_RELOAD_SAVE:
                    snprintf(val, sizeof(val), "%s", disabled ? "OPTIONS MENU ONLY" : "[ RELOAD ]");
                    break;
                case GP_ROW_RESET_PROG:
                    if (disabled) {
                        snprintf(val, sizeof(val), "OPTIONS MENU ONLY");
                    } else if (s_reset_confirm_armed) {
                        vcol = UI_RGBA(255, 110, 100, 255);
                        snprintf(val, sizeof(val), "PRESS AGAIN TO CONFIRM!");
                    } else {
                        snprintf(val, sizeof(val), "[ RESET ALL ]");
                    }
                    break;
                default:
                    break;
            }
            UI_DrawTextRight(px + pw - 36.0f, ry + 9.0f, 1.34f, vcol, val);
            ry += row_h;
        }
        static const char* const k_gp_tips[GP_ROW_COUNT] = {
            "SETS STARTING LIVES FOR NEW LEVELS (3, 5, OR 7 LIVES)",
            "EASY DISABLES TIMEOUT DEATHS; NORMAL & HARD MATCH RETAIL TIMERS",
            "VANILLA IS RETAIL 1997; RESTORED ADDS BONUS SP ARENAS & FIXES",
            "CHANGES IN-GAME TEXT LANGUAGE (RELOADS LANGUAGE VRAM ASSETS)",
            "SKIP OR PLAY INTRO, HASBRO LOGO, OUTRO & CREDITS FMV CUTSCENES",
            "CUSTOMIZE FROG MODELS, DUAL-TONE COLORS & EXPORT .OBJ MESHES",
            "BROWSE OPTIONAL ARCHIVE GALLERY, 3D MODEL VIEWER & TIMELINE",
            "WRITE CURRENT UNLOCKS & HIGH SCORES TO saves/frogger.sav",
            "RELOAD SAVED PROGRESS FROM saves/frogger.sav",
            "CLEAR ALL SAVED LEVEL UNLOCKS & HIGH SCORES (DOUBLE CONFIRM)",
            "RETURN TO PREVIOUS MENU"
        };
        if (Game_running && (s_gp_row >= GP_ROW_MUSEUM && s_gp_row <= GP_ROW_RESET_PROG)) {
            draw_menu_footer_tip(px, py, pw, ph, "SAVE / RELOAD / RESET & MUSEUM ARE AVAILABLE FROM THE OPTIONS MENU");
        } else {
            draw_menu_footer_tip(px, py, pw, ph, k_gp_tips[(s_gp_row >= 0 && s_gp_row < GP_ROW_COUNT) ? s_gp_row : 0]);
        }
    } else if (s_gp_tab == 1) {
        const char* labels[CH_ROW_COUNT] = {
            "INFINITE LIVES (PS1 CODE)",
            "UNLOCK ALL ZONES (PS1 CODE)",
            "UNLOCK ALL LEVELS (PS1 CODE)",
            "FREEZE LEVEL TIMER",
            "INVINCIBILITY (NO COLLISION)",
            "DEBUG OVERLAY (F1)",
            "WIREFRAME MODE (F2)",
            "WALKABLE TILE OVERLAY (SHIFT+F6)",
            "BACK"
        };
        char val[48];
        for (int i = 0; i < CH_ROW_COUNT; i++) {
            int sel = (i == s_gp_row);
            draw_row_highlight(px + 20.0f, ry, pw - 40.0f, row_h - 6.0f, sel);
            uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
            uint32_t vcol = sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235);

            if (i == CH_ROW_BACK) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 11.0f, 1.5f, lcol, "< BACK >");
                ry += row_h;
                continue;
            }

            UI_DrawText(px + 36.0f, ry + 11.0f, 1.42f, lcol, labels[i]);
            switch (i) {
                case CH_ROW_INF_LIVES:
                    snprintf(val, sizeof(val), "< %s >", Cheat_infinite_lives_toggle ? "ON" : "OFF");
                    break;
                case CH_ROW_UNLOCK_ZONES:
                case CH_ROW_UNLOCK_LEVELS:
                    snprintf(val, sizeof(val), "[ ACTIVATE ]");
                    break;
                case CH_ROW_FREEZE_TIME:
                    snprintf(val, sizeof(val), "< %s >", Cheat_time_toggle ? "ON" : "OFF");
                    break;
                case CH_ROW_INVINCIBLE:
                    snprintf(val, sizeof(val), "< %s >", Cheat_collision_toggle ? "ON" : "OFF");
                    break;
                case CH_ROW_DEBUG_OVL:
                    snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.debug_overlay ? "ON" : "OFF");
                    break;
                case CH_ROW_WIREFRAME:
                    snprintf(val, sizeof(val), "< %s >", g_frogger_cfg.wireframe_mode ? "ON" : "OFF");
                    break;
                case CH_ROW_GRID_OVL: {
                    extern int FroggerWin32_IsGridOverlayEnabled(void);
                    snprintf(val, sizeof(val), "< %s >", FroggerWin32_IsGridOverlayEnabled() ? "ON" : "OFF");
                    break;
                }
                default:
                    val[0] = '\0';
                    break;
            }
            UI_DrawTextRight(px + pw - 36.0f, ry + 11.0f, 1.38f, vcol, val);
            ry += row_h;
        }
        static const char* const k_ch_tips[CH_ROW_COUNT] = {
            "TOGGLE INFINITE LIVES (PC PAUSE CODE: NO MORE ROAD SPLATS)",
            "UNLOCK ALL ZONES (PC PAUSE CODE: SHOW ME MORE ZONES PLEASE)",
            "UNLOCK ALL LEVELS (PC PAUSE CODE: WAY TOO HARD FOR THE LIKES OF ME)",
            "FREEZE LEVEL TIMER (PC PAUSE CODE: NO MORE TIMEOUT DEATHS PLEASE)",
            "DISABLES HAZARD & ENEMY COLLISION DEATHS FOR TESTING",
            "TOGGLE FPS, MAP ID, FROG COORDS & PERFORMANCE HUD (F1)",
            "TOGGLE 3D POLYGON WIREFRAME RENDERING (F2)",
            "HIGHLIGHT WALKABLE GRID TILES IN 3D (SHIFT+F6)",
            "RETURN TO PREVIOUS MENU"
        };
        draw_menu_footer_tip(px, py, pw, ph, k_ch_tips[(s_gp_row >= 0 && s_gp_row < CH_ROW_COUNT) ? s_gp_row : 0]);
    } else if (s_gp_tab == 2) {
        static const char* const pr_titles[PR_ROW_COUNT] = {
            "PRESET: AUTHENTIC 1997 PS1",
            "PRESET: MODERN HD",
            "PRESET: RESTORED DEFINITIVE",
            "RESET ALL SETTINGS TO DEFAULTS",
            "BACK"
        };
        static const char* const pr_descs[PR_ROW_COUNT] = {
            "VANILLA, 4:3, 30 HZ NATIVE, SHARP PS1, ALL GRAPHICS FX OFF, CLASSIC FROG",
            "16:9 WIDESCREEN, 60+ FPS INTERP, BILINEAR, 4X MSAA + ALL GRAPHICS FX ON",
            "MODERN HD + RESTORED CONTENT (MP & SP ARENAS) + 25 HZ / 60+ FPS",
            "RESTORE FACTORY DEFAULTS (KEEPS YOUR KEYBINDINGS & SAVE PROGRESS)",
            ""
        };
        for (int i = 0; i < PR_ROW_COUNT; i++) {
            int sel = (i == s_gp_row);
            draw_row_highlight(px + 20.0f, ry, pw - 40.0f, row_h - 6.0f, sel);
            uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
            uint32_t dcol = sel ? UI_RGBA(175, 238, 212, 245) : UI_RGBA(140, 186, 182, 215);
            uint32_t vcol = sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235);
            if (i == PR_ROW_BACK) {
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 18.0f, 1.55f, lcol, "< BACK >");
            } else {
                UI_DrawText(px + 36.0f, ry + 11.0f, 1.48f, lcol, pr_titles[i]);
                UI_DrawText(px + 36.0f, ry + 34.0f, 1.02f, dcol, pr_descs[i]);
                UI_DrawTextRight(px + pw - 36.0f, ry + 19.0f, 1.38f, vcol,
                                 i == PR_ROW_RESET_ALL ? "[ RESET ]" : "[ APPLY ]");
            }
            ry += row_h;
        }
    }

    UI_DrawHintBar("CLICK / TAB / Q / E: SWITCH TAB   UP/DOWN: SELECT   ENTER/CLICK: APPLY   ESC/RIGHT-CLICK: BACK");
}

static void draw_audio_page(void) {
    float px = 190.0f, py = 114.0f, pw = UI_VIRT_W - 380.0f, ph = 286.0f;
    UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 240), UI_RGBA(246, 210, 62, 245));
    UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 16.0f, 2.0f, UI_RGBA(255, 228, 72, 255), "AUDIO SETTINGS");
    UI_DrawRect(px + 20.0f, py + 46.0f, pw - 40.0f, 2.0f, UI_RGBA(66, 134, 118, 210));

    float ry = py + 62.0f;
    for (int i = 0; i < AUD_ROW_COUNT; i++) {
        int sel = (i == s_aud_row);
        draw_row_highlight(px + 20.0f, ry, pw - 40.0f, 44.0f, sel);
        uint32_t lcol = sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240);
        if (i == AUD_ROW_BACK) {
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 14.0f, 1.55f, lcol, "< BACK >");
        } else {
            int vol = (i == AUD_ROW_MUSIC) ? (int)Music_volume : (int)Sound_volume;
            char vbuf[16];
            snprintf(vbuf, sizeof(vbuf), "%d / 8", vol);
            UI_DrawText(px + 36.0f, ry + 14.0f, 1.48f, lcol, i == AUD_ROW_MUSIC ? "MUSIC VOLUME" : "SFX VOLUME");
            UI_DrawSlider(px + 230.0f, ry + 13.0f, 225.0f, 16.0f, (float)vol / 8.0f, UI_RGBA(74, 214, 128, 255), sel);
            UI_DrawTextRight(px + pw - 36.0f, ry + 14.0f, 1.45f,
                             sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235), vbuf);
        }
        ry += 54.0f;
    }

    draw_menu_footer_tip(px, py, pw, ph,
                         FroggerWin32_IsPcDisc()
                             ? "ACTIVE AUDIO: PC RED BOOK CD-DA + 16-BIT PCM SFX"
                             : "ACTIVE AUDIO: PS1 XA-ADPCM MUSIC + SPU VAB SFX");
    UI_DrawHintBar("UP/DOWN: SELECT   LEFT/RIGHT OR DRAG SLIDER: ADJUST VOLUME   ESC/B: BACK");
}

void FroggerMenuUI_DrawCustomizer(void) {
    float px = 44.0f, py = 22.0f, pw = UI_VIRT_W - 88.0f, ph = 466.0f;
    UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 242), UI_RGBA(246, 210, 62, 245));
    UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 12.0f, 2.0f, UI_RGBA(255, 228, 72, 255), "FROG CUSTOMIZER");
    UI_DrawRect(px + 20.0f, py + 42.0f, pw - 40.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

    FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cust_player];
    int mode = customizer_target_mode(fc);
    uint8_t active_flag = customizer_target_flag(mode);
    uint8_t active_on   = (fc->rgb_enabled & active_flag) ? 1 : 0;
    uint8_t *ar_p = NULL, *ag_p = NULL, *ab_p = NULL;
    customizer_target_ptrs(fc, mode, &ar_p, &ag_p, &ab_p);
    uint8_t active_r = *ar_p, active_g = *ag_p, active_b = *ab_p;

    float lx = px + 18.0f;
    float lw = 516.0f;
    float ry = CUST_ROW_Y0;
    float rh = CUST_ROW_H;

    for (int i = 0; i < CUST_ROW_COUNT; i++) {
        int locked = (s_cust_net_lock && i == CUST_ROW_PLAYER);
        int sel    = (!locked && i == s_cust_row);
        draw_row_highlight(lx, ry, lw, rh - 5.0f, sel);
        uint32_t lcol = locked ? UI_RGBA(126, 152, 158, 195) :
                        (sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240));
        uint32_t vcol = locked ? UI_RGBA(126, 152, 158, 195) :
                        (sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(170, 220, 206, 235));
        char val[64];

        if (i == CUST_ROW_PLAYER) {
            UI_DrawText(lx + 14.0f, ry + 5.0f, 1.20f, lcol, "PLAYER PROFILE");
            if (s_cust_net_lock) {
                snprintf(val, sizeof(val), "LOCAL PLAYER (P%d)", s_cust_player + 1);
            } else {
                snprintf(val, sizeof(val), "< PLAYER %d >", s_cust_player + 1);
            }
            UI_DrawTextRight(lx + lw - 14.0f, ry + 5.0f, 1.18f, vcol, val);
        } else if (i == CUST_ROW_MODEL) {
            UI_DrawText(lx + 14.0f, ry + 5.0f, 1.20f, lcol, "MODEL / MOD");
            if (fc->mod_name[0] != '\0') {
                snprintf(val, sizeof(val), "< MOD: %s >", fc->mod_name);
                vcol = sel ? UI_RGBA(255, 236, 96, 255) : UI_RGBA(140, 230, 255, 240);
            } else {
                snprintf(val, sizeof(val), "< %s >", FrogCustom_GetBuiltInName((int)fc->model_id));
            }
            UI_DrawTextRight(lx + lw - 14.0f, ry + 5.0f, 1.14f, vcol, val);
        } else if (i == CUST_ROW_TARGET) {
            int can_stripe = (fc->mod_name[0] == '\0' && FrogCustom_SupportsStripeColor((int)fc->model_id));
            UI_DrawText(lx + 14.0f, ry + 5.0f, 1.20f, lcol, "COLOR TARGET");
            if (!can_stripe) {
                snprintf(val, sizeof(val), "PRIMARY ONLY");
                vcol = UI_RGBA(136, 170, 176, 210);
            } else {
                const char* tname = (mode == 1) ? "BACK STRIPE" : (mode == 2) ? "FEET SOLES" : "PRIMARY SKIN";
                snprintf(val, sizeof(val), "< %s >", tname);
            }
            UI_DrawTextRight(lx + lw - 14.0f, ry + 5.0f, 1.16f, vcol, val);
        } else if (i == CUST_ROW_RGB_EN) {
            const char* rname = (mode == 1) ? "STRIPE RGB TINT" : (mode == 2) ? "FEET RGB TINT" : "CUSTOM RGB TINT";
            UI_DrawText(lx + 14.0f, ry + 5.0f, 1.20f, lcol, rname);
            if (active_on) {
                UI_DrawRect(lx + lw - 118.0f, ry + 4.0f, 22.0f, 15.0f, UI_RGBA(active_r, active_g, active_b, 255));
                UI_DrawRectOutline(lx + lw - 118.0f, ry + 4.0f, 22.0f, 15.0f, 1.5f, UI_RGBA(255, 255, 255, 230));
            }
            snprintf(val, sizeof(val), "< %s >", active_on ? "ON" : "OFF");
            UI_DrawTextRight(lx + lw - 14.0f, ry + 5.0f, 1.18f, vcol, val);
        } else if (i == CUST_ROW_PRESET) {
            UI_DrawText(lx + 14.0f, ry + 5.0f, 1.20f, lcol, "COLOR PRESET");
            snprintf(val, sizeof(val), "< %s >", FrogCustom_GetPresetName(s_cust_preset));
            UI_DrawTextRight(lx + lw - 14.0f, ry + 5.0f, 1.14f, vcol, val);
        } else if (i == CUST_ROW_R || i == CUST_ROW_G || i == CUST_ROW_B) {
            uint8_t ch = (i == CUST_ROW_R) ? active_r : (i == CUST_ROW_G) ? active_g : active_b;
            const char* cname = (i == CUST_ROW_R) ? "RED (R)" : (i == CUST_ROW_G) ? "GREEN (G)" : "BLUE (B)";
            uint32_t scol = (i == CUST_ROW_R) ? UI_RGBA(238, 72, 72, 255) :
                            (i == CUST_ROW_G) ? UI_RGBA(74, 220, 112, 255) :
                                                UI_RGBA(78, 162, 255, 255);
            UI_DrawText(lx + 14.0f, ry + 5.0f, 1.20f, lcol, cname);
            UI_DrawSlider(lx + 178.0f, ry + 6.0f, 248.0f, 12.0f, (float)ch / 255.0f, scol, sel);
            snprintf(val, sizeof(val), "%3u", (unsigned)ch);
            UI_DrawTextRight(lx + lw - 14.0f, ry + 5.0f, 1.18f, vcol, val);
        } else if (i == CUST_ROW_SAVED_SLOT) {
            const FrogSavedColorSlot* sc = &g_frogger_cfg.frog_saved_colors[s_cust_saved_slot];
            UI_DrawText(lx + 14.0f, ry + 5.0f, 1.20f, lcol, "SAVED COLOR (LOAD)");
            if (sc->used) {
                UI_DrawRect(lx + lw - 222.0f, ry + 4.0f, 20.0f, 15.0f, UI_RGBA(sc->r, sc->g, sc->b, 255));
                UI_DrawRectOutline(lx + lw - 222.0f, ry + 4.0f, 20.0f, 15.0f, 1.5f, UI_RGBA(255, 255, 255, 230));
                snprintf(val, sizeof(val), "< SLOT %d #%02X%02X%02X >",
                         s_cust_saved_slot + 1, (unsigned)sc->r, (unsigned)sc->g, (unsigned)sc->b);
            } else {
                snprintf(val, sizeof(val), "< SLOT %d (EMPTY) >", s_cust_saved_slot + 1);
            }
            UI_DrawTextRight(lx + lw - 14.0f, ry + 5.0f, 1.12f, vcol, val);
        } else if (i == CUST_ROW_SAVE_COLOR) {
            snprintf(val, sizeof(val), "[ SAVE COLOR TO SLOT %d ]", s_cust_saved_slot + 1);
            UI_DrawTextCentered(lx + lw * 0.5f, ry + 5.0f, 1.18f,
                                sel ? UI_RGBA(140, 255, 178, 255) : UI_RGBA(164, 224, 206, 235),
                                val);
        } else if (i == CUST_ROW_EXPORT) {
            UI_DrawTextCentered(lx + lw * 0.5f, ry + 5.0f, 1.18f,
                                sel ? UI_RGBA(140, 230, 255, 255) : UI_RGBA(154, 206, 228, 235),
                                "[ EXPORT MODEL (.OBJ) ]");
        } else if (i == CUST_ROW_RESET) {
            UI_DrawTextCentered(lx + lw * 0.5f, ry + 5.0f, 1.18f,
                                sel ? UI_RGBA(255, 232, 96, 255) : UI_RGBA(224, 200, 154, 235),
                                "[ RESET TO CLASSIC FROGGER ]");
        } else {
            UI_DrawTextCentered(lx + lw * 0.5f, ry + 5.0f, 1.22f, lcol, "< BACK >");
        }
        ry += rh;
    }

    /* Footer note under left column */
    if (s_from_pause) {
        UI_DrawTextCentered(lx + lw * 0.5f, py + ph - 26.0f, 1.12f,
                            UI_RGBA(255, 224, 96, 240),
                            "CHANGES APPLY ON NEXT LEVEL / RESTART");
    } else if (s_cust_net_lock) {
        UI_DrawTextCentered(lx + lw * 0.5f, py + ph - 26.0f, 1.12f,
                            UI_RGBA(136, 250, 184, 240),
                            "APPEARANCE SYNCED LIVE WITH NETWORK LOBBY");
    } else {
        UI_DrawTextCentered(lx + lw * 0.5f, py + ph - 26.0f, 1.06f,
                            UI_RGBA(154, 214, 212, 220),
                            "CUSTOM PACKS: DROP PNG / OBJ / MOF IN mods/frogs/<name>/");
    }

    /* Right column: Live Spinning 3D Preview Box */
    float vx = lx + lw + 16.0f;
    float vy = py + 54.0f;
    float vw = (px + pw - 18.0f) - vx;
    float vh = ph - 74.0f;
    UI_DrawPanel(vx, vy, vw, vh, UI_RGBA(10, 28, 46, 248), UI_RGBA(78, 194, 152, 235));
    UI_DrawTextCentered(vx + vw * 0.5f, vy + 10.0f, 1.38f, UI_RGBA(255, 232, 96, 255), "LIVE 3D PREVIEW");
    {
        char sub[64];
        uint32_t sub_col = UI_RGBA(164, 224, 206, 225);
        if (active_on) {
            const char* pfx = (mode == 1) ? "STRIPE" : (mode == 2) ? "FEET" : "RGB";
            snprintf(sub, sizeof(sub), "%s #%02X%02X%02X", pfx,
                     (unsigned)active_r, (unsigned)active_g, (unsigned)active_b);
            sub_col = UI_RGBA(active_r, active_g, active_b, 255);
        } else if (fc->rgb_enabled & FROG_CUSTOM_FLAG_STRIPE_RGB) {
            snprintf(sub, sizeof(sub), "STRIPE #%02X%02X%02X",
                     (unsigned)fc->stripe_r, (unsigned)fc->stripe_g, (unsigned)fc->stripe_b);
            sub_col = UI_RGBA(fc->stripe_r, fc->stripe_g, fc->stripe_b, 255);
        } else if (fc->rgb_enabled & FROG_CUSTOM_FLAG_FEET_RGB) {
            snprintf(sub, sizeof(sub), "FEET #%02X%02X%02X",
                     (unsigned)fc->feet_r, (unsigned)fc->feet_g, (unsigned)fc->feet_b);
            sub_col = UI_RGBA(fc->feet_r, fc->feet_g, fc->feet_b, 255);
        } else if (fc->rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB) {
            snprintf(sub, sizeof(sub), "RGB #%02X%02X%02X",
                     (unsigned)fc->r, (unsigned)fc->g, (unsigned)fc->b);
            sub_col = UI_RGBA(fc->r, fc->g, fc->b, 255);
        } else {
            snprintf(sub, sizeof(sub), "DEFAULT COLORS");
        }
        UI_DrawTextCentered(vx + vw * 0.5f, vy + 31.0f, 1.05f, sub_col, sub);
    }

    /* Flush all 2D panel quads BEFORE drawing the live OpenGL 3.3 spinning 3D model on top! */
    UI_Flush();
    FrogCustom_RenderPreview3D(fc, vx + 8.0f, vy + 48.0f, vw - 16.0f, vh - 96.0f,
                               (float)(now_sec() * 1.15));

    UI_DrawTextCentered(vx + vw * 0.5f, vy + vh - 38.0f, 1.0f, UI_RGBA(158, 228, 206, 230),
                        FrogCustom_GetAnimStatusText(fc));
    UI_DrawTextCentered(vx + vw * 0.5f, vy + vh - 20.0f, 0.96f, UI_RGBA(136, 190, 186, 215), "100% RETAIL COLLISION HITBOX");

    UI_DrawHintBar("UP/DOWN: SELECT   LEFT/RIGHT: ADJUST   ENTER/A: TOGGLE / RESET   ESC/B: BACK");
}

static void draw_pause_menu(void) {
    int net_active = FroggerNet_IsActive();
    if (!s_pause_in_options) {
        if (net_active) {
            static const char* s_net_pause_labels[3] = {
                "RESUME GAME",
                "OPTIONS",
                "LEAVE NETWORK MATCH"
            };
            float px = 250.0f, py = 122.0f, pw = UI_VIRT_W - 500.0f, ph = 248.0f;
            UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 224), UI_RGBA(246, 210, 62, 245));
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 16.0f, 1.95f, UI_RGBA(255, 228, 72, 255), "NETWORK PAUSE (LIVE)");
            UI_DrawRect(px + 24.0f, py + 48.0f, pw - 48.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

            float ry = py + 62.0f;
            for (int i = 0; i < 3; i++) {
                int sel = (i == s_pause_row);
                draw_row_highlight(px + 24.0f, ry, pw - 48.0f, 42.0f, sel);
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 13.0f, 1.6f,
                                    sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240),
                                    s_net_pause_labels[i]);
                ry += 52.0f;
            }
            UI_DrawHintBar("MATCH CONTINUES LIVE   UP/DOWN: SELECT   ENTER/A: CONFIRM   ESC/START/B: RESUME");
            return;
        }
        if (FroggerArcade_IsActive()) {
            static const char* s_arcade_pause_labels[4] = {
                "RESUME GAME",
                "RESTART ARCADE",
                "OPTIONS",
                "QUIT TO MAIN MENU"
            };
            float px = 270.0f, py = 108.0f, pw = UI_VIRT_W - 540.0f, ph = 286.0f;
            UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 234), UI_RGBA(246, 210, 62, 245));
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 18.0f, 2.35f, UI_RGBA(255, 228, 72, 255), "ARCADE PAUSED");
            UI_DrawRect(px + 24.0f, py + 54.0f, pw - 48.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

            float ry = py + 68.0f;
            for (int i = 0; i < 4; i++) {
                int sel = (i == s_pause_row);
                draw_row_highlight(px + 24.0f, ry, pw - 48.0f, 42.0f, sel);
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 13.0f, 1.6f,
                                    sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240),
                                    s_arcade_pause_labels[i]);
                ry += 50.0f;
            }
            UI_DrawHintBar("UP/DOWN: SELECT   ENTER/SPACE/A: CONFIRM   ESC/START/B: RESUME");
            return;
        }
        const char* s_pause_labels[PAUSE_ROW_COUNT] = {
            "RESUME GAME",
            "RESTART LEVEL",
            "OPTIONS",
            FroggerWin32_IsMuseumSession() ? "QUIT TO MUSEUM" : "QUIT TO LEVEL SELECT",
            "QUIT TO MAIN MENU"
        };
        float px = 270.0f, py = 92.0f, pw = UI_VIRT_W - 540.0f, ph = 336.0f;
        UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 234), UI_RGBA(246, 210, 62, 245));
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 18.0f, 2.35f, UI_RGBA(255, 228, 72, 255), "PAUSED");
        UI_DrawRect(px + 24.0f, py + 54.0f, pw - 48.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

        float ry = py + 68.0f;
        for (int i = 0; i < PAUSE_ROW_COUNT; i++) {
            int sel = (i == s_pause_row);
            draw_row_highlight(px + 24.0f, ry, pw - 48.0f, 42.0f, sel);
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 13.0f, 1.6f,
                                sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240),
                                s_pause_labels[i]);
            ry += 50.0f;
        }
        UI_DrawHintBar("UP/DOWN: SELECT   ENTER/SPACE/A: CONFIRM   ESC/START/B: RESUME");
    } else {
        if (net_active || FroggerArcade_IsActive()) {
            static const char* s_net_popt_labels[4] = {
                "VIDEO & DISPLAY",
                "AUDIO VOLUME",
                "CONTROLS (1P-4P)",
                "BACK TO PAUSE"
            };
            float px = 260.0f, py = 104.0f, pw = UI_VIRT_W - 520.0f, ph = 282.0f;
            UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 234), UI_RGBA(246, 210, 62, 245));
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 16.0f, 2.0f, UI_RGBA(255, 228, 72, 255),
                                net_active ? "NETWORK OPTIONS" : "ARCADE OPTIONS");
            UI_DrawRect(px + 24.0f, py + 48.0f, pw - 48.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

            float ry = py + 62.0f;
            for (int i = 0; i < 4; i++) {
                int sel = (i == s_popt_row);
                draw_row_highlight(px + 24.0f, ry, pw - 48.0f, 42.0f, sel);
                UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 13.0f, 1.55f,
                                    sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240),
                                    s_net_popt_labels[i]);
                ry += 50.0f;
            }
            UI_DrawHintBar("UP/DOWN: SELECT   ENTER/SPACE/A: OPEN   ESC/B: BACK TO PAUSE");
            return;
        }
        static const char* s_popt_labels[POPT_ROW_COUNT] = {
            "VIDEO & DISPLAY",
            "AUDIO (LIVE PREVIEW)",
            "CONTROLS (1P-4P)",
            "FROG CUSTOMIZER",
            "GAMEPLAY SETTINGS",
            "CHEATS & DEBUG",
            "PRESETS & RESET DEFAULTS",
            "BACK TO PAUSE"
        };
        float px = 260.0f, py = 56.0f, pw = UI_VIRT_W - 520.0f, ph = 396.0f;
        UI_DrawPanel(px, py, pw, ph, UI_RGBA(8, 22, 36, 238), UI_RGBA(246, 210, 62, 245));
        UI_DrawTextCentered(UI_VIRT_W * 0.5f, py + 14.0f, 2.05f, UI_RGBA(255, 228, 72, 255), "PAUSE OPTIONS");
        UI_DrawRect(px + 24.0f, py + 44.0f, pw - 48.0f, 2.0f, UI_RGBA(66, 134, 118, 215));

        float ry = py + 56.0f;
        for (int i = 0; i < POPT_ROW_COUNT; i++) {
            int sel = (i == s_popt_row);
            draw_row_highlight(px + 24.0f, ry, pw - 48.0f, 34.0f, sel);
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, ry + 9.0f, 1.45f,
                                sel ? UI_RGBA(255, 248, 175, 255) : UI_RGBA(205, 228, 222, 240),
                                s_popt_labels[i]);
            ry += 40.0f;
        }
        UI_DrawHintBar("CLICK / UP/DOWN: SELECT   ENTER/CLICK: OPEN   ESC/RIGHT-CLICK: BACK TO PAUSE");
    }
}

static void menu_pages_draw(void) {
    switch (s_mode) {
        case MENU_UI_TRANSITION:
            /* Oversized pond-tinted backdrop covers even ultrawide/4:3 backbuffers cleanly (black_drops = 0) */
            UI_DrawRect(-400.0f, -400.0f, UI_VIRT_W + 800.0f, UI_VIRT_H + 800.0f, UI_RGBA(10, 28, 44, 255));
            UI_DrawPanel(310.0f, 228.0f, 340.0f, 84.0f, UI_RGBA(12, 36, 56, 245), UI_RGBA(246, 210, 62, 240));
            UI_DrawTextCentered(UI_VIRT_W * 0.5f, 260.0f, 2.2f, UI_RGBA(255, 232, 86, 255), "LOADING...");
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
