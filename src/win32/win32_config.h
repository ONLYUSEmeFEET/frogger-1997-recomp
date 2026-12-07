#ifndef FROGGER_WIN32_CONFIG_H
#define FROGGER_WIN32_CONFIG_H

#include "input_remap.h"
#include "frog_customizer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FROGGER_DIFF_EASY   = 0, /* Japanese Easy: no timeout deaths */
    FROGGER_DIFF_NORMAL = 1, /* Retail standard */
    FROGGER_DIFF_HARD   = 2  /* Tighter timer / faster pressure */
} FroggerDifficulty;

typedef enum {
    FROGGER_DISC_REGION_USA = 0, /* NTSC-U SLUS_005.06 (Build 71) */
    FROGGER_DISC_REGION_PAL = 1, /* EUR    SLES_007.04 (Build 75) */
    FROGGER_DISC_REGION_JPN = 2, /* NTSC-J SLPS_013.99 (Build 80) */
    FROGGER_DISC_REGION_PC  = 3  /* Windows 95 Retail CD (FROGGER.EXE + FROGPSX.MWD) */
} FroggerDiscRegion;

typedef enum {
    FROGGER_CONTENT_VANILLA  = 0, /* Purist retail progression & entities */
    FROGGER_CONTENT_RESTORED = 1  /* Restored fixes, backgrounds, bonus nodes, ARN zone */
} FroggerContentMode;

typedef struct {
    /* Display & Rendering */
    int   window_width;
    int   window_height;
    int   display_monitor;       /* 0..N-1 target display index */
    int   fullscreen;            /* 0 = Windowed, 1 = Borderless Fullscreen, 2 = Exclusive Fullscreen */
    int   vsync;
    int   widescreen;            /* 1 = Hor+ widescreen, 0 = classic 4:3 */
    int   pgxp_zbuffer;          /* 0 = disabled (default; preserves PS1 OT layering), 1 = enabled */
    int   pgxp_texcorr;          /* 1 = perspective-correct textures */
    int   bilinear_filter;       /* 1 = bilinear (default), 0 = sharp PS1 pixels */
    float camera_distance_scale; /* 0.80..3.50 in-game (editable higher in frogger.ini; default 1.40) */
    int   retro_center_camera;   /* 0 = follow frog (default), 1 = center full board on Retro (ORG) stages */

    /* Opt-In OpenGL 3.3 Graphical Enhancements (Phase 2C.2 - all default 0 / OFF) */
    int   msaa_samples;          /* 0 = Off, 2 = 2x, 4 = 4x, 8 = 8x MSAA */
    int   water_reflections;     /* 0 = Off, 1 = Planar water reflections + ripple shimmer */
    int   dynamic_lights;        /* 0 = Off, 1 = Dynamic 3D-projected point lights */
    int   bloom;                 /* 0 = Off, 1 = Half-res separable Gaussian bloom */
    int   soft_shadows;          /* 0 = Off, 1 = Soft 3x3 PCF contact shadows */
    int   hd_textures;           /* 0 = Off, 1 = Load optional PNG overrides from mods/textures/ */
    int   visual_style;          /* 0 = PS1 (default), 1 = PC (Win95) when both discs are available */
    int   pc_true_color;         /* 1 = 32-bit True Color PC textures (default in PC mode), 0 = 16-bit PS1 VRAM */

    /* Audio */
    int   music_volume;          /* 0..8 (default 3) */
    int   sfx_volume;            /* 0..8 (default 5) */

    /* Timing & Framerate */
    int   logic_hz;              /* 25 (PAL/PC/JP) or 30 (NA PS1) */
    int   interpolate_frames;    /* 1 = smooth interpolated rendering between logic ticks */
    int   target_render_fps;     /* 0 = monitor VSync, or 60/120/144 */

    /* Japanese QOL & Gameplay */
    int   starting_lives;        /* 3, 5, or 7 */
    int   difficulty;            /* FroggerDifficulty */
    int   content_mode;          /* FroggerContentMode */
    int   language;              /* 0=English, 1=Italian, 2=German, 3=French, 4=Spanish */

    /* Debug / Dev Tools */
    int   debug_overlay;         /* F1 toggles mapdebug overlay */
    int   wireframe_mode;        /* F2 toggles wireframe rendering */
    int   skip_fmv;              /* 1 = skip PS1 MDEC .STR intro/outro movies cleanly */

    /* Asset Paths */
    char  disc_image[512];
    char  pc_disc_image[512];    /* Optional 1997 PC disc image for OPT_VRAM.VLO device icons */
    char  ost_dir[512];
    char  mods_dir[512];
    char  save_file[512];

    /* Unified 1P-4P Controls */
    FroggerPlayerInputCfg controls[4];

    /* Per-Player Frog Customizer (active appearance resets to Classic Green Frogger on reload;
     * saved RGB color slots persist in frogger.ini) */
    FroggerFrogCustomCfg frog_custom[4];
    FrogSavedColorSlot   frog_saved_colors[FROG_CUSTOM_NUM_SAVED_COLORS];

    /* Network Multiplayer (Phase 2B.3) */
    char  net_player_name[24];
    char  net_last_ip[64];
    int   net_port;

    /* Smoke-test CLI flag */
    int   smoke_test_frames;     /* >0: run N frames and exit cleanly with code 0 */
    int   boot_map_id;           /* >=0: boot straight into a specific map ID */
} FroggerConfig;

extern FroggerConfig g_frogger_cfg;

void FroggerConfig_SetDefaults(void);
void FroggerConfig_Load(const char* ini_path);
void FroggerConfig_Save(const char* ini_path);
void FroggerConfig_SaveFrom(const char* ini_path, const FroggerConfig* src);
void FroggerConfig_ApplyRuntime(void);

int         FroggerWin32_GetDiscRegion(void);
const char* FroggerWin32_GetDiscRegionName(void);
int         FroggerWin32_IsPcDisc(void);
int         FroggerWin32_HasBothDiscs(void);
void        FroggerWin32_RequestRelaunchWithStyle(int new_style);
int         FroggerWin32_GetConfiguredLanguage(void);
unsigned long FroggerWin32_RemapDiscResourceId(unsigned long raw_id);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_CONFIG_H */
