#ifndef FROGGER_WIN32_MENU_PAGES_H
#define FROGGER_WIN32_MENU_PAGES_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MENU_UI_NONE = 0,
    MENU_UI_TRANSITION,
    MENU_UI_OPTIONS_HUB,
    MENU_UI_VIDEO,
    MENU_UI_GAMEPLAY,
    MENU_UI_AUDIO,
    MENU_UI_CUSTOMIZER,
    MENU_UI_MUSEUM,
    MENU_UI_PAUSE
} MenuUiMode;

typedef enum {
    PAUSE_ACTION_NONE = 0,
    PAUSE_ACTION_RESUME,
    PAUSE_ACTION_RESTART,
    PAUSE_ACTION_LEVEL_SELECT,
    PAUSE_ACTION_MAIN_MENU
} PauseMenuAction;

/* Field-scoped video & gameplay commit IDs (keep CLI flags isolated from frogger.ini) */
typedef enum {
    VID_FIELD_WIDESCREEN = 0,
    VID_FIELD_VSYNC,
    VID_FIELD_BILINEAR,
    VID_FIELD_PGXP_TEXCORR,
    VID_FIELD_PGXP_ZBUFFER,
    VID_FIELD_CAMERA_SCALE,
    VID_FIELD_RETRO_CAM,
    VID_FIELD_RENDER_FPS,
    VID_FIELD_LOGIC_HZ,
    VID_FIELD_MSAA,
    VID_FIELD_WATER_FX,
    VID_FIELD_DYNAMIC_LIGHTS,
    VID_FIELD_BLOOM,
    VID_FIELD_SOFT_SHADOWS,
    VID_FIELD_HD_TEXTURES,
    VID_FIELD_PC_TRUE_COLOR,
    VID_FIELD_GFX_PRESET
} VideoCommitField;

typedef enum {
    GAME_FIELD_STARTING_LIVES = 0,
    GAME_FIELD_DIFFICULTY,
    GAME_FIELD_CONTENT_MODE,
    GAME_FIELD_LANGUAGE,
    GAME_FIELD_SKIP_FMV,
    GAME_FIELD_DEBUG_OVERLAY
} GameplayCommitField;

/* Options Pond Hub & Sub-Pages */
void FroggerMenuUI_OpenOptionsHub(void);
void FroggerMenuUI_SetOptionsHubVisible(int visible);
void FroggerMenuUI_SetOptionsHubIndex(int lily_idx);
void FroggerMenuUI_OpenVideo(void);
void FroggerMenuUI_OpenGameplay(int start_tab);
void FroggerMenuUI_OpenAudio(void);
void FroggerMenuUI_OpenCustomizer(int player_idx, int lock_player_net);
void FroggerMenuUI_OpenMuseum(int start_tab);
void FroggerMenuUI_CloseCustomizer(void);
int  FroggerMenuUI_UpdateCustomizer(int is_pause);
void FroggerMenuUI_DrawCustomizer(void);
int  FroggerMenuUI_IsCustomizerActive(void);

/* Immediate Upgraded In-Game Pause Menu */
void FroggerMenuUI_OpenPause(int paused_player_port);
PauseMenuAction FroggerMenuUI_UpdatePause(void);

/* Transition backdrop (2-frame pond-tinted LOADING screen across GameEnd -> Menu/Restart) */
void FroggerMenuUI_BeginTransition(void);

/* Teardown & queries */
void FroggerMenuUI_CloseAll(void);
void FroggerMenuUI_SyncVideoDraft(void);
int  FroggerMenuUI_IsSubPageOpen(void);
int  FroggerMenuUI_BlocksGameInput(void);
int  FroggerMenuUI_Update(void);

/* Automated QA triggers */
void FroggerMenuUI_QATriggerPauseAction(PauseMenuAction action);
void FroggerMenuUI_QAOpenPauseSubPage(int subpage);
void FroggerMenuUI_QACloseSubPage(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_MENU_PAGES_H */
