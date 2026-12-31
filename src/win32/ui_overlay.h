#ifndef FROGGER_WIN32_UI_OVERLAY_H
#define FROGGER_WIN32_UI_OVERLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Virtual UI coordinate system (aspect-preserved onto live window size) */
#define UI_VIRT_W 960.0f
#define UI_VIRT_H 540.0f

/* RGBA helper: 0xRRGGBBAA */
#define UI_RGBA(r, g, b, a) \
    ((((uint32_t)(r) & 0xFFu) << 24) | (((uint32_t)(g) & 0xFFu) << 16) | \
     (((uint32_t)(b) & 0xFFu) << 8)  | ((uint32_t)(a) & 0xFFu))

/* Standard high-contrast accessible palette */
#define UI_COL_WHITE  UI_RGBA(255, 255, 255, 255)
#define UI_COL_BLACK  UI_RGBA(0, 0, 0, 255)
#define UI_COL_SELECT UI_RGBA(255, 232, 72, 255)
#define UI_COL_DIM    UI_RGBA(190, 190, 190, 255)

typedef enum {
    UI_ICON_KEYBOARD = 0,
    UI_ICON_GAMEPAD  = 1,
    UI_ICON_NONE     = 2,
    UI_ICON_1UP      = 3,
    UI_ICON_2UP      = 4,
    UI_ICON_3UP      = 5,
    UI_ICON_4UP      = 6,
    UI_ICON_COUNT    = 7
} UiIconId;

typedef void (*UiOverlayDrawFn)(void);

void UI_Init(void);
void UI_Shutdown(void);

/* Register/clear an active full-frame overlay callback (e.g. Controls / Options / Pause / Lobby) */
void UI_SetActiveDrawCallback(UiOverlayDrawFn fn);
void UI_SetHudDrawCallback(UiOverlayDrawFn fn);
int  UI_HasActiveOverlay(void);

/* Non-intrusive top-center toast notification (e.g. F1-F12 hotkeys) */
void UI_ShowToast(const char* text, double duration_sec);

/* Immediate-mode drawing primitives (valid inside UiOverlayDrawFn / UI_RenderFrame) */
void UI_DrawRect(float x, float y, float w, float h, uint32_t rgba);
void UI_DrawRectOutline(float x, float y, float w, float h, float thickness, uint32_t rgba);
void UI_DrawPanel(float x, float y, float w, float h, uint32_t bg_rgba, uint32_t border_rgba);
void UI_DrawText(float x, float y, float scale, uint32_t rgba, const char* text);
void UI_DrawTextCentered(float cx, float y, float scale, uint32_t rgba, const char* text);
void UI_DrawTextRight(float rx, float y, float scale, uint32_t rgba, const char* text);
void UI_DrawTextOutlined(float x, float y, float scale, uint32_t fill_rgba, uint32_t outline_rgba, const char* text);
void UI_DrawTextCenteredOutlined(float cx, float y, float scale, uint32_t fill_rgba, uint32_t outline_rgba, const char* text);
void UI_DrawTextRightOutlined(float rx, float y, float scale, uint32_t fill_rgba, uint32_t outline_rgba, const char* text);
void UI_DrawTextSelected(float x, float y, float scale, const char* text);
void UI_DrawTextCenteredSelected(float cx, float y, float scale, const char* text);
void UI_DrawTextRightSelected(float rx, float y, float scale, const char* text);
float UI_MeasureTextWidth(float scale, const char* text);
void UI_DrawIcon(UiIconId id, float x, float y, float w, float h, uint32_t tint_rgba);
void UI_DrawSlider(float x, float y, float w, float h, float t, uint32_t fill_rgba, int selected);
void UI_DrawKeyBadge(float x, float y, float w, float h, const char* label, int selected, int capturing);
void UI_DrawHintBar(const char* text);
void UI_Flush(void);

/* Called once per frame from FroggerWin32_PreSwapHook() before screenshot/luma capture */
void UI_RenderFrame(void);

/* Query whether authentic 1997 PC OPT_VRAM.VLO art loaded cleanly (1) or procedural fallback is active (0) */
int  UI_ArePCIconsLoaded(void);

/* Unified Mouse Cursor API (aspect-exact 960x540 virtual UI coordinates) */
void  UI_MousePoll(int cursor_visible);
float UI_MouseX(void);
float UI_MouseY(void);
float UI_MouseDX(void);
float UI_MouseDY(void);
int   UI_MouseMoved(void);
int   UI_MouseLeftDown(void);
int   UI_MouseLeftClicked(void);
int   UI_MouseRightClicked(void);
void  UI_MouseConsumeClick(void);
int   UI_MouseHit(float x, float y, float w, float h);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_UI_OVERLAY_H */
