#ifndef FROGGER_VFS_MODS_H
#define FROGGER_VFS_MODS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Checks mods/ for an override matching resource_id (e.g. mods/res_123.bin or named alias).
 * Returns allocated buffer (caller frees via free()) and sets *out_size, or NULL if no override exists. */
uint8_t* FroggerVFS_LoadOverride(uint32_t resource_id, const char* hint_name, size_t* out_size);

/* Register an explicit resource_id -> relative path inside mods/ (used for Restored Content assets) */
void FroggerVFS_RegisterModAlias(uint32_t resource_id, const char* rel_path);

/* Native Windows save file I/O (replaces PS1 memory card slots) */
int FroggerSave_Write(const void* data, size_t size);
int FroggerSave_Read(void* data, size_t max_size, size_t* out_read);
int FroggerSave_Exists(void);

#ifdef __cplusplus
}
#endif

#endif /* FROGGER_VFS_MODS_H */
