#ifndef FROGGER_WIN32_PNG_LOAD_H
#define FROGGER_WIN32_PNG_LOAD_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Pure-C hardened PNG loader (non-interlaced 8-bit RGB, RGBA, Indexed+tRNS, Gray, Gray+Alpha).
 * Enforces max 8 MB compressed file, max 2048x2048 dimensions, and exact inflate output cap.
 * Returns a malloc'd top-down RGBA8888 buffer (caller must free()), or NULL on failure.
 */
uint8_t* FroggerPng_LoadRGBA(const char* path, int* out_w, int* out_h);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_WIN32_PNG_LOAD_H */
