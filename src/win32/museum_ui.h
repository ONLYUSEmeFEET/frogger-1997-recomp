#ifndef FROGGER_WIN32_MUSEUM_UI_H
#define FROGGER_WIN32_MUSEUM_UI_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MUSEUM_TAB_GALLERY = 0,
    MUSEUM_TAB_MODELS,
    MUSEUM_TAB_TIMELINE,
    MUSEUM_TAB_COUNT
} MuseumTab;

/* Legacy alias: playable prototype maps are hidden in v1.0, default to Archive Gallery */
#define MUSEUM_TAB_MAPS MUSEUM_TAB_GALLERY

/* Museum UI lifecycle (called from menu_pages.c) */
void MuseumUI_Open(int start_tab);
void MuseumUI_Close(void);
int  MuseumUI_IsOpen(void);
int  MuseumUI_Update(void);   /* returns 1 when user requests back/close */
void MuseumUI_Draw(void);
void MuseumUI_SetTab(int tab);

/* Safe map-launch handshake consumed in OptionsUpdate() -> OPTIONS_PAGE_GAME */
int  FroggerWin32_ConsumeMuseumMapLaunch(int* out_map_id);
int  FroggerWin32_IsMuseumSession(void);
void FroggerWin32_SetMuseumSession(int active);
void FroggerWin32_RequestStartMuseumTab(int tab);

/* OpenGL 3.3 Gallery & 3D Model Viewer helpers (implemented in museum_gl.c) */
void MuseumGL_DrawGallery(const char* rel_png_path, float vx, float vy, float vw, float vh,
                          int* out_img_w, int* out_img_h);
void MuseumGL_DrawModelPreview(const char* rel_xmr_path, float vx, float vy, float vw, float vh,
                               float yaw_rad, float pitch_rad, float zoom_scale,
                               int* out_verts, int* out_tris);
void MuseumGL_Shutdown(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_MUSEUM_UI_H */
