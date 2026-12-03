#ifndef FROGGER_WIN32_GFX_FX_H
#define FROGGER_WIN32_GFX_FX_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GFX_MAX_LIGHTS    32
#define GFX_MAX_SHADOWS   48
#define GFX_MAX_VIEWPORTS 4

typedef struct {
    float x0, y0, x1, y1; /* Normalized OpenGL UV [0..1] (y=0 bottom, y=1 top) */
} GfxViewportRect;

typedef struct {
    float x, y;           /* Normalized OpenGL UV [0..1] */
    float radius;         /* Normalized screen-height radius */
    float intensity;
    float r, g, b;
    int   vp_idx;
} GfxLight2D;

typedef struct {
    float x, y;           /* Normalized OpenGL UV [0..1] */
    float rx, ry;         /* Normalized ellipse radii */
    float alpha;          /* 0..1 */
    int   vp_idx;
} GfxShadow2D;

typedef struct {
    int             is_gameplay;
    int             is_options_pond;
    int             is_locally_paused;
    int             map_theme;        /* Frogger THEME_* enum */
    int             viewport_count;
    GfxViewportRect vps[GFX_MAX_VIEWPORTS];
    int             light_count;
    GfxLight2D      lights[GFX_MAX_LIGHTS];
    int             shadow_count;
    GfxShadow2D     shadows[GFX_MAX_SHADOWS];
} GfxSceneData;

/* Lifecycle & frame hooks called from PsyCross / win32_main */
void     GfxFX_BeginScene(int win_w, int win_h);
unsigned GfxFX_GetActiveDrawFBO(void);
int      GfxFX_IsSceneFBOActive(void);
void     GfxFX_EndSceneAndComposite(void);
void     GfxFX_CompositeBeforeHUD(void);
void     GfxFX_Shutdown(void);

/* Game-side read-only bridge (implemented in src/game/gamesys.C) */
void     FroggerGame_FillGfxSceneData(GfxSceneData* out, int win_w, int win_h, int is_widescreen);

/* Optional HD Texture Pack Registry (Phase 2C.2) */
void     GfxFX_MarkHDTexturesDirty(void);
int      GfxFX_GetLoadedHDTextureCount(void);
int      GfxFX_HasActiveHDTextures(void);
void     GfxFX_OnVloTextureLoaded(int ts_id, uint16_t tpage_id, uint8_t u0, uint8_t v0,
                                  uint16_t w, uint16_t h, int16_t vx, int16_t vy, int16_t vw, int16_t vh);
void     GfxFX_OnVloTextureFreed(int ts_id);
int      GfxFX_LookupHDTexture(uint16_t tpage_id, uint8_t minU, uint8_t minV, uint8_t maxU, uint8_t maxV,
                               unsigned* out_gl_tex, uint16_t* out_u0, uint16_t* out_v0,
                               uint16_t* out_w, uint16_t* out_h);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_GFX_FX_H */
