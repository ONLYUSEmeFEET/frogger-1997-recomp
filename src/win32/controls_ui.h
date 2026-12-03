#ifndef FROGGER_WIN32_CONTROLS_UI_H
#define FROGGER_WIN32_CONTROLS_UI_H

#ifdef __cplusplus
extern "C" {
#endif

void FroggerControlsUI_Open(void);
void FroggerControlsUI_Close(void);
int  FroggerControlsUI_IsActive(void);

/* Returns 1 when user requests Back to Options, 0 otherwise */
int  FroggerControlsUI_Update(void);

/* Programmatic back trigger for automated QA round-trip test */
void FroggerControlsUI_RequestBack(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_CONTROLS_UI_H */
