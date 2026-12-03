#include "vfs_mods.h"
#include "win32_config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <direct.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#define MAX_MOD_ALIASES 256

typedef struct {
    uint32_t res_id;
    char     rel_path[256];
} ModAlias;

static ModAlias s_aliases[MAX_MOD_ALIASES];
static int      s_alias_count = 0;

void FroggerVFS_RegisterModAlias(uint32_t resource_id, const char* rel_path) {
    if (!rel_path || !rel_path[0]) return;
    for (int i = 0; i < s_alias_count; i++) {
        if (s_aliases[i].res_id == resource_id) {
            strncpy(s_aliases[i].rel_path, rel_path, sizeof(s_aliases[i].rel_path) - 1);
            return;
        }
    }
    if (s_alias_count < MAX_MOD_ALIASES) {
        s_aliases[s_alias_count].res_id = resource_id;
        strncpy(s_aliases[s_alias_count].rel_path, rel_path, sizeof(s_aliases[s_alias_count].rel_path) - 1);
        s_alias_count++;
    }
}

static uint8_t* read_entire_file(const char* path, size_t* out_size) {
    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return NULL; }
    uint8_t* buf = (uint8_t*)malloc((size_t)sz + 64);
    if (!buf) { fclose(f); return NULL; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) { free(buf); return NULL; }
    memset(buf + sz, 0, 64);
    if (out_size) *out_size = (size_t)sz;
    return buf;
}

uint8_t* FroggerVFS_LoadOverride(uint32_t resource_id, const char* hint_name, size_t* out_size) {
    char path[640];

    /* 1. Registered alias (only active in Restored Content mode if under mods/arn or mods/bonus) */
    for (int i = 0; i < s_alias_count; i++) {
        if (s_aliases[i].res_id == resource_id) {
            snprintf(path, sizeof(path), "%s/%s", g_frogger_cfg.mods_dir, s_aliases[i].rel_path);
            uint8_t* data = read_entire_file(path, out_size);
            if (data) return data;
        }
    }

    /* 2. Named override file if hint_name provided */
    if (hint_name && hint_name[0]) {
        snprintf(path, sizeof(path), "%s/%s", g_frogger_cfg.mods_dir, hint_name);
        uint8_t* data = read_entire_file(path, out_size);
        if (data) return data;
    }

    /* 3. Direct resource-ID override (mods/res_<id>.bin) */
    snprintf(path, sizeof(path), "%s/res_%u.bin", g_frogger_cfg.mods_dir, (unsigned)resource_id);
    return read_entire_file(path, out_size);
}

static void ensure_parent_dir(const char* filepath) {
    char tmp[512];
    strncpy(tmp, filepath, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    for (char* p = tmp; *p; p++) {
        if (*p == '/' || *p == '\\') {
            char c = *p;
            *p = '\0';
            if (tmp[0]) {
#ifdef _WIN32
                _mkdir(tmp);
#endif
            }
            *p = c;
        }
    }
}

int FroggerSave_Write(const void* data, size_t size) {
    if (!data || size == 0) return 0;
    ensure_parent_dir(g_frogger_cfg.save_file);
    char tmp_path[560];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", g_frogger_cfg.save_file);
    FILE* f = fopen(tmp_path, "wb");
    if (!f) return 0;
    size_t wr = fwrite(data, 1, size, f);
    fflush(f);
    fclose(f);
    if (wr != size) { remove(tmp_path); return 0; }
#ifdef _WIN32
    if (MoveFileExA(tmp_path, g_frogger_cfg.save_file,
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return 1;
    }
    remove(tmp_path);
    return 0;
#else
    remove(g_frogger_cfg.save_file);
    return (rename(tmp_path, g_frogger_cfg.save_file) == 0) ? 1 : 0;
#endif
}

int FroggerSave_Read(void* data, size_t max_size, size_t* out_read) {
    if (!data || max_size == 0) return 0;
    FILE* f = fopen(g_frogger_cfg.save_file, "rb");
    if (!f) return 0;
    size_t rd = fread(data, 1, max_size, f);
    fclose(f);
    if (out_read) *out_read = rd;
    return (rd > 0) ? 1 : 0;
}

int FroggerSave_Exists(void) {
    FILE* f = fopen(g_frogger_cfg.save_file, "rb");
    if (!f) return 0;
    fclose(f);
    return 1;
}
