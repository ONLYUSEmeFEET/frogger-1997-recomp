#ifndef FROGGER_WIN32_ARCADE_MODE_H
#define FROGGER_WIN32_ARCADE_MODE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Session & lifecycle */
void FroggerArcade_RequestStart(void);
void FroggerArcade_ShutdownSession(void);
int  FroggerArcade_IsActive(void);
int  FroggerArcade_ConsumeExitRequest(void);
void FroggerArcade_SetBootFlag(int enabled);
int  FroggerArcade_HasBootFlag(void);
void FroggerArcade_SetBootStage(int stage);
int  FroggerArcade_GetActivePlayerIndex(void);

/* Map lifecycle hooks (called from gamesys.C and HUD.C) */
void FroggerArcade_OnMapLoaded(void);
void FroggerArcade_OnMapUnload(void);
void FroggerArcade_Tick(void);
void FroggerArcade_RestartGame(void);
void FroggerArcade_UpdateNativeHud(void);

/* 60/144 FPS interpolation hooks (called from Win32Interp* in gamesys.C) */
void FroggerArcade_InterpCapture(int is_first);
void FroggerArcade_InterpApply(double alpha);
void FroggerArcade_InterpRestore(void);
void FroggerArcade_InterpInvalidate(void);

/* Camera framing query (called from CAMERA.C) */
int  FroggerArcade_GetCameraBounds(int* out_cx, int* out_cz, int* out_hx, int* out_hz);

/* UI & input hooks (called from ui_overlay.c and win32_main.c) */
int  FroggerArcade_WantsOverlayDraw(void);
int  FroggerArcade_WantsMouseCursor(void);
int  FroggerArcade_IsTextEntryActive(void);
void FroggerArcade_DrawOverlay(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_ARCADE_MODE_H */
