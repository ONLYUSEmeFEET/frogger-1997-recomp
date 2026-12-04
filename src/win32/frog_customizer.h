#ifndef FROGGER_WIN32_FROG_CUSTOMIZER_H
#define FROGGER_WIN32_FROG_CUSTOMIZER_H

/* Strictly <stdint.h> only: safe to include from both src/game/*.C (PS1 SYSTEM.H)
 * and src/win32/*.c (SDL2/GLAD) with zero macro or type collisions. */
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FROG_CUSTOM_MOD_NAME_LEN     24
#define FROG_CUSTOM_MAX_MODS         32
#define FROG_CUSTOM_NUM_BUILTINS     31
#define FROG_CUSTOM_NUM_PRESETS      8
#define FROG_CUSTOM_NUM_SAVED_COLORS 8

#define FROG_CUSTOM_FLAG_PRIMARY_RGB 0x01u
#define FROG_CUSTOM_FLAG_STRIPE_RGB  0x02u
#define FROG_CUSTOM_FLAG_FEET_RGB    0x04u

typedef struct {
    uint8_t used;
    uint8_t r;
    uint8_t g;
    uint8_t b;
} FrogSavedColorSlot;

typedef enum {
    FROG_MODEL_CLASSIC     = 0,  /* Classic Frogger (16-part animated 1P / flipbook MP) */
    FROG_MODEL_MP_2        = 1,  /* MP Frog 2 (Pink) */
    FROG_MODEL_MP_3        = 2,  /* MP Frog 3 (Yellow) */
    FROG_MODEL_MP_4        = 3,  /* MP Frog 4 (Cyan) */
    FROG_MODEL_GOLD_FROG   = 4,  /* Golden Frog (RES_GEN_GOLD_FROG_XMR, 5 real animations) */
    FROG_MODEL_BABY_GREEN  = 5,  /* Baby Frog - Green (RES_GEN_CHECKPOINT_1_XMR, 3 real animations) */
    FROG_MODEL_BABY_ORANGE = 6,  /* Baby Frog - Orange (RES_GEN_CHECKPOINT_2_XMR, 3 real animations) */
    FROG_MODEL_BABY_PURPLE = 7,  /* Baby Frog - Purple (RES_GEN_CHECKPOINT_3_XMR, 3 real animations) */
    FROG_MODEL_BABY_BLUE   = 8,  /* Baby Frog - Blue (RES_GEN_CHECKPOINT_4_XMR, 3 real animations) */
    FROG_MODEL_BABY_RED    = 9,  /* Baby Frog - Red (RES_GEN_CHECKPOINT_5_XMR, 3 real animations) */
    FROG_MODEL_TURTLE      = 10, /* Pond Turtle (RES_OPT_TURTLE_XMR, 2 real animations) */
    FROG_MODEL_LADY_FROG   = 11, /* Lady Frog (RES_ORG_BABY_FROG_XMR, 2 real animations) */
    FROG_MODEL_SQUIRREL    = 12, /* Forest Squirrel (RES_FOR_SQUIRREL_XMR) */
    FROG_MODEL_SWAN        = 13, /* Forest Swan (RES_FOR_SWAN_XAR) */
    FROG_MODEL_OWL         = 14, /* Forest Owl (RES_FOR_OWL_XAR) */
    FROG_MODEL_CROC        = 15, /* Retro Crocodile (RES_ORG_CROCODILE_XAR) */
    FROG_MODEL_BAT         = 16, /* Cave Bat (RES_CAV_BAT_XMR) */
    FROG_MODEL_RAT         = 17, /* Swamp Rat (RES_SWP_RAT_XAR) */
    FROG_MODEL_TRUCK       = 18, /* Frogger Truck (RES_ORG_TRUCK_RED_XMR) */
    FROG_MODEL_MOWER       = 19, /* Lawn Mower (RES_SUB_LAWN_MOWER_XMR) */
    FROG_MODEL_OIL_DRUM    = 20, /* Swamp Oil Drum (RES_SWP_OIL_DRUM_XMR) */
    FROG_MODEL_BALLOON     = 21, /* Sky Rubber Balloon (RES_SKY_RUBBER_BALLOON1_XMR) */
    FROG_MODEL_SCORPION    = 22, /* Ruins Scorpion (Build 06 mods/museum/models/arn_scorpion.xmr) */
    FROG_MODEL_TRUCK_GREEN = 23, /* Stage 1 Green Truck (RES_ORG_TRUCK_GREEN_XMR) */
    FROG_MODEL_LORRY       = 24, /* Stage 1 Retro Lorry (RES_ORG_LORRY_XMR) */
    FROG_MODEL_BULLDOZER   = 25, /* Stage 1 Bulldozer (RES_ORG_BULL_DOZER_XMR) */
    FROG_MODEL_CAR_BLUE    = 26, /* Stage 1 Blue Car (RES_ORG_CAR_BLUE_XMR) */
    FROG_MODEL_CAR_PURPLE  = 27, /* Stage 1 Purple Car (RES_ORG_CAR_PURPLE_XMR) */
    FROG_MODEL_CAR_ORANGE  = 28, /* Stage 1 Orange Car (RES_ORG_CAR_ORANGE_XMR) */
    FROG_MODEL_MONKEY      = 29, /* Jungle Monkey (RES_JUN_MONKEY_XAR) */
    FROG_MODEL_BOW_WOW     = 30  /* Suburbia Bow Wow Dog (RES_SUB_DOG_XAR) */
} FrogBuiltInModelId;

/* Per-player customizer config (persisted in frogger.ini [FrogCustomizer] and synced over TCP) */
typedef struct {
    uint8_t rgb_enabled;                     /* bit 0: primary RGB, bit 1: back stripe RGB, bit 2: feet soles RGB */
    uint8_t r;                               /* 0..255 */
    uint8_t g;                               /* 0..255 */
    uint8_t b;                               /* 0..255 */
    uint8_t model_id;                        /* 0..30 built-in, or 0xFF when mod_name is active */
    uint8_t stripe_r;                        /* Secondary / Back Stripe R (0..255) */
    uint8_t stripe_g;                        /* Secondary / Back Stripe G (0..255) */
    uint8_t stripe_b;                        /* Secondary / Back Stripe B (0..255) */
    uint8_t feet_r;                          /* Feet Soles R (0..255) */
    uint8_t feet_g;                          /* Feet Soles G (0..255) */
    uint8_t feet_b;                          /* Feet Soles B (0..255) */
    uint8_t pad;
    char    mod_name[FROG_CUSTOM_MOD_NAME_LEN]; /* Sanitized [A-Za-z0-9_-] folder under mods/frogs/ */
} FroggerFrogCustomCfg;

/* Textured or flat triangle exported to frog_customizer_gl.c for the OpenGL 3.3 live spinning 3D preview */
typedef struct {
    float p0[3], p1[3], p2[3];
    float n[3];
    float r, g, b;
    float uv0[2], uv1[2], uv2[2];
    float textured; /* 0.0 = flat/vertex color, 1.0 = sample preview PS1 VRAM atlas */
} FrogPreviewTri;

/* Discovered mod pack info under mods/frogs/<name>/ */
typedef struct {
    char name[FROG_CUSTOM_MOD_NAME_LEN];
    int  has_obj;
    int  has_mof;
    int  has_png;
    char obj_path[512];
    char mof_path[512];
    char png_path[512];
} FrogModPackInfo;

/* Config defaults, sanitization & UI helpers */
void        FrogCustom_SetDefaultCfg(FroggerFrogCustomCfg* cfg);
void        FrogCustom_SanitizeCfg(FroggerFrogCustomCfg* cfg);
void        FrogCustom_SanitizeModName(const char* src, char dst[FROG_CUSTOM_MOD_NAME_LEN]);
const char* FrogCustom_GetBuiltInName(int model_id);
const char* FrogCustom_GetAnimStatusText(const FroggerFrogCustomCfg* cfg);
const char* FrogCustom_GetPresetName(int preset_idx);
void        FrogCustom_GetPresetRGB(int preset_idx, uint8_t* r, uint8_t* g, uint8_t* b);
int         FrogCustom_SupportsStripeColor(int model_id);
int         FrogCustom_IsBuiltInHidden(int model_id);
int         FrogCustom_ExportModelObj(int model_id, char* out_dir, size_t out_dir_sz);
int         FrogCustom_ExportAllBuiltins(void);

/* WAD model template caching & gameplay hooks (called from src/game/*.C) */
int         FrogCustom_IsPeekingWad(void);
void        FrogCustom_CacheWadModels(int mode);       /* 0 = GEN.WAD, 1 = GENM.WAD, 2 = OPTIONS.WAD, 3 = ORG.WAD */
void        FrogCustom_EnsureBuiltinsCachedForGame(void);
int         FrogCustom_IsAnimatedBuiltinFlipbook(int frog_id);
int         FrogCustom_MapFlipbookAction(int frog_id, int raw_action, int anim_equate,
                                         int num_actions, int* out_force_loop);
void*       FrogCustom_GetPlayerModel(int frog_id, int want_high_poly, int default_skin_idx,
                                      int* out_is_flipbook, int* out_is_standard_mp_frog);
void        FrogCustom_ReleaseLivePlayerModels(void);  /* Called in GameEnd() after GameKillViewports() */

/* Mod discovery & PNG helper (implemented in frog_customizer_gl.c) */
void        FrogCustomGL_RescanMods(void);
int         FrogCustomGL_GetModCount(void);
const FrogModPackInfo* FrogCustomGL_GetModInfo(int idx);
const FrogModPackInfo* FrogCustomGL_FindModByName(const char* name);
uint8_t*    FrogCustomGL_LoadPngRGBA(const char* path, int* out_w, int* out_h);

/* Live spinning 3D preview (separate s_preview_mof, never touches live gameplay MOFs) */
void        FrogCustom_MarkPreviewDirty(void);
void        FrogCustom_RenderPreview3D(const FroggerFrogCustomCfg* cfg,
                                       float vx, float vy, float vw, float vh,
                                       float yaw_rad);
void        FrogCustomGL_DrawTriangles3D(const FrogPreviewTri* tris, int tri_count,
                                         const uint8_t* atlas_rgba, int atlas_w, int atlas_h,
                                         uint32_t atlas_gen,
                                         float vx, float vy, float vw, float vh,
                                         float yaw_rad);

/* Arcade Mode Player 2 Cyan MP4 frog anim header */
void*       FrogCustom_CreateCyanFrogAnimHeader(void);
void        FrogCustom_DestroyCyanFrogAnimHeader(void);

/* Full teardown (called in frogger_atexit_cleanup() before PsyX_Shutdown()) */
void        FrogCustom_Shutdown(void);
void        FrogCustomGL_Shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_FROG_CUSTOMIZER_H */
