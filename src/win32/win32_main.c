/*
 * Native Windows 11 Entry Point & Platform Glue for Frogger (1997)
 * Ties PsyCross (SDL2 + OpenGL + PGXP-Z + OpenAL-soft) to Frogger's PSX C codebase.
 */
#include "win32_config.h"
#include "ui_overlay.h"
#include "input_remap.h"
#include "controls_ui.h"
#include "menu_pages.h"
#include "arcade_mode.h"
#include "net_tcp.h"
#include "net_lobby_ui.h"
#include "audio_xa_wav.h"
#include "libsnd.h"
#include "vfs_mods.h"
#include "gfx_fx.h"
#include "frog_customizer.h"
#include "PsyX/PsyX_public.h"
#include "PsyX/common/glad.h"
#include <SDL.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <commdlg.h>
#endif

/* Provided by PsyCross LIBCD.C, PsyX_main.cpp & PsyX_pad.cpp */
extern void PsyX_CDFS_Init(const char* imageFileName, int track, int sectorSize);
extern void PsyX_SetWindowMode(int monitor_idx, int x, int y, int w, int h, int display_mode);
extern int  g_dbg_wireframeMode;
extern int  g_psyx_external_input_override;

/* Provided by Frogger gameplay globals */
extern unsigned long Cheat_time_toggle;
extern unsigned long Cheat_collision_toggle;
extern long          Option_page_current;
extern unsigned long Game_running;
extern unsigned long Game_flags;
extern unsigned char Music_volume;
extern unsigned char Sound_volume;
extern void          FroggerWin32_ApplyAudioVolumesToEngine(int music_vol, int sfx_vol);
extern void          FroggerWin32_AutoSave(void);
extern void          FroggerWin32_InstallCrashHandler(void);
extern void          FroggerWin32_TriggerCheat(int cheat_id);
extern int           FroggerWin32_IsInterpBalanced(void);
extern void          FroggerWin32_QAScriptStep(const char* script_name, unsigned long long frame_num);
extern unsigned long FroggerWin32_GetQAPauseMode(void);
extern unsigned long FroggerWin32_GetQAGameMode(void);
extern unsigned long FroggerWin32_GetQAGameStartTimer(void);
extern int           FroggerWin32_GetQAPlayableReached(void);
extern unsigned long FroggerWin32_GetQACheckpoints(void);
extern unsigned long FroggerWin32_GetQAScore(void);
extern unsigned long FroggerWin32_GetQALives(void);
extern void          FroggerWin32_GetQAFrogPos(int idx, long* out_x, long* out_z);
extern void          FroggerInput_Shutdown(void);

int   FroggerWin32_IsWidescreen(void)     { return g_frogger_cfg.widescreen; }
float FroggerWin32_GetCameraScale(void)   { return g_frogger_cfg.camera_distance_scale; }
int   FroggerWin32_IsRetroCenterCamera(void) { return g_frogger_cfg.retro_center_camera ? 1 : 0; }
int   FroggerWin32_GetStartingLives(void) { return g_frogger_cfg.starting_lives; }
int   FroggerWin32_GetDifficulty(void)    { return g_frogger_cfg.difficulty; }
int   FroggerWin32_GetBootMapId(void)     { return g_frogger_cfg.boot_map_id; }
int   FroggerWin32_IsRestoredMode(void)   {
    if (FroggerNet_IsActive()) return FroggerNet_GetMatchContentMode() == FROGGER_CONTENT_RESTORED;
    return g_frogger_cfg.content_mode == FROGGER_CONTENT_RESTORED;
}
int   FroggerWin32_IsDebugOverlay(void)   { return g_frogger_cfg.debug_overlay; }
int   FroggerWin32_SkipFMV(void)          { return g_frogger_cfg.skip_fmv ? 1 : 0; }
int   FroggerWin32_GetLogicHz(void)       {
    if (FroggerNet_IsActive()) return FroggerNet_GetMatchLogicHz() == 25 ? 25 : 30;
    return g_frogger_cfg.logic_hz == 25 ? 25 : 30;
}
int   FroggerWin32_GetRenderFps(void)     {
    int logic = FroggerWin32_GetLogicHz();
    if (!g_frogger_cfg.interpolate_frames || g_frogger_cfg.target_render_fps <= logic) return logic;
    if (g_frogger_cfg.target_render_fps > 240) return 240;
    return g_frogger_cfg.target_render_fps;
}
int   FroggerWin32_IsInterpEnabled(void)  {
    return (g_frogger_cfg.interpolate_frames &&
            FroggerWin32_GetRenderFps() > FroggerWin32_GetLogicHz()) ? 1 : 0;
}
int   FroggerWin32_GetWidescreenHudPad(void) {
    if (!g_frogger_cfg.widescreen) return 0;
    int w = 0, h = 0;
    PsyX_GetScreenSize(&w, &h);
    if (w <= 0 || h <= 0) { w = g_frogger_cfg.window_width; h = g_frogger_cfg.window_height; }
    if (h <= 0) return 0;
    float virt_w = ((float)w / (float)h) * 240.0f;
    int pad = (int)((virt_w - 320.0f) * 0.5f) - 4;
    if (pad < 0) pad = 0;
    if (pad > 120) pad = 120;
    return pad;
}

const char* FroggerWin32_GetModsDir(void) {
    return g_frogger_cfg.mods_dir;
}

/* Frogger's renamed entry point (src/game/MAIN.C) */
extern void frogger_main(void);

/* 16 MB aligned heap passed to MRInitMem() instead of PS1 2 MB RAM */
#define FROGGER_HEAP_BYTES (16 * 1024 * 1024)
static uint8_t* s_frogger_heap = NULL;
static int      s_psyx_inited  = 0;
static int      s_shutdown_done = 0;
static int      s_cli_size_override    = 0;
static int      s_cli_disp_override    = 0;
static int      s_cli_has_pos          = 0;
static int      s_cli_pos_x            = 0;
static int      s_cli_pos_y            = 0;
static int      s_cli_multi_instance   = 0;
static int      s_cli_mute_bgm         = 0;
static int      s_cli_ini_override     = 0;
static int      s_cli_disc_override    = 0;
static int      s_cli_boot_players     = 0;
int FroggerWin32_GetCliBootPlayers(void) { return s_cli_boot_players; }
static int      s_cli_pc_disc_override = 0;
static int      s_cli_frog_slot        = 0;
static int      s_export_models        = 0;

int FroggerWin32_HasExportModelsFlag(void) {
    return s_export_models;
}
static int      s_net_auto_tiled       = 0;
static FroggerConfig s_persisted_cfg;

static void frogger_atexit_cleanup(void) {
    if (s_shutdown_done) return;
    s_shutdown_done = 1;
    FroggerNetLobbyUI_Close();
    FroggerNet_Shutdown();
    FroggerMenuUI_CloseAll();
    FroggerControlsUI_Close();
    FroggerXA_Shutdown();
    FroggerSnd_Shutdown();
    FrogCustom_Shutdown();
    GfxFX_Shutdown();
    UI_Shutdown();
    FroggerInput_Shutdown();
    if (s_psyx_inited) {
        s_psyx_inited = 0;
        PsyX_Shutdown();
    }
    if (s_frogger_heap) {
        free(s_frogger_heap);
        s_frogger_heap = NULL;
    }
}

static void save_persisted_config_if_allowed(void);

void FroggerWin32_RequestCleanExit(void) {
    FroggerArcade_ShutdownSession();
    save_persisted_config_if_allowed();
    frogger_atexit_cleanup();
    exit(0);
}

uint32_t* FroggerWin32_GetHeapBase(void) {
    if (!s_frogger_heap) {
        s_frogger_heap = (uint8_t*)calloc(1, FROGGER_HEAP_BYTES + 4096);
        if (!s_frogger_heap) {
            fprintf(stderr, "[FroggerWin32] FATAL: Failed to allocate %u-byte game heap.\n",
                    (unsigned)FROGGER_HEAP_BYTES);
            fflush(stderr);
            exit(1);
        }
    }
    uintptr_t aligned = ((uintptr_t)s_frogger_heap + 15u) & ~(uintptr_t)15u;
    return (uint32_t*)aligned;
}

uint32_t FroggerWin32_GetHeapSize(void) {
    return FROGGER_HEAP_BYTES;
}

/* Frame pacing & decoupled interpolation accumulator (25/30 Hz logic, 60/120+ fps render) */
static uint64_t s_perf_freq        = 0;
static uint64_t s_last_tick        = 0;
static uint64_t s_next_deadline    = 0;
static int      s_last_pace_hz     = 0;
static uint64_t s_last_interp_tick = 0;
static double   s_logic_accum      = 0.0;
static double   s_interp_alpha     = 1.0;
static int      s_interp_active    = 0;
static int      s_is_logic_tick    = 1;
static int      s_interp_reset_req = 1;
static int      s_cached_disp_hz   = 60;
static uint64_t s_disp_hz_frame    = 0;
static int      s_net_tick_pending = 0;
static int      s_net_pause_edge   = 0;
static int      s_net_disconnect_flag = 0;
static uint64_t s_frame_num        = 0;
static char     s_screenshot_path[512] = { 0 };
static char     s_ini_path[512] = "frogger.ini";
static int      s_verify_frames    = 0;
static int      s_verify_warmup    = 20;
static int      s_verify_black     = 0;
static int      s_verify_checked   = 0;
static double   s_verify_min_luma  = 255.0;
static double   s_verify_max_luma  = 0.0;
static uint64_t s_qa_logic_ticks   = 0;
static int      s_qa_duration_ms   = 0;
static uint64_t s_qa_start_tick    = 0;
static int      s_qa_bgm_seen      = 0;
static char     s_qa_pair_prefix[512] = { 0 };
static char     s_qa_report_path[512] = { 0 };
static char     s_qa_script[64]       = { 0 };

int FroggerWin32_IsAutomatedQA(void) {
    return (g_frogger_cfg.smoke_test_frames > 0 ||
            s_verify_frames > 0 ||
            s_qa_script[0] != '\0' ||
            s_qa_duration_ms > 0) ? 1 : 0;
}

static void save_persisted_config_if_allowed(void) {
    if (s_cli_multi_instance) return;
    FroggerConfig_SaveFrom(s_ini_path, &s_persisted_cfg);
}

const char* FroggerWin32_GetCliIniPath(void)         { return s_ini_path; }
int         FroggerWin32_HasCliIniOverride(void)     { return s_cli_ini_override; }
int         FroggerWin32_HasCliDiscOverride(void)    { return s_cli_disc_override; }
int         FroggerWin32_HasCliPcDiscOverride(void)  { return s_cli_pc_disc_override; }

void FroggerWin32_SaveConfig(void) {
    memcpy(s_persisted_cfg.controls, g_frogger_cfg.controls, sizeof(s_persisted_cfg.controls));
    save_persisted_config_if_allowed();
}

void FroggerWin32_CommitNetworkConfig(void) {
    memcpy(s_persisted_cfg.net_player_name, g_frogger_cfg.net_player_name, sizeof(s_persisted_cfg.net_player_name));
    memcpy(s_persisted_cfg.net_last_ip,     g_frogger_cfg.net_last_ip,     sizeof(s_persisted_cfg.net_last_ip));
    s_persisted_cfg.net_port = g_frogger_cfg.net_port;
    save_persisted_config_if_allowed();
}

int FroggerWin32_GetLocalFrogSlot(void) {
    if (s_cli_frog_slot < 0 || s_cli_frog_slot > 3) return 0;
    return s_cli_frog_slot;
}

void FroggerWin32_GetFrogCustomCfg(int player_idx, FroggerFrogCustomCfg* out) {
    if (!out) return;
    if (player_idx < 0 || player_idx > 3) player_idx = 0;
    *out = g_frogger_cfg.frog_custom[player_idx];
    FrogCustom_SanitizeCfg(out);
}

void FroggerWin32_CommitFrogCustom(int player_idx) {
    if (player_idx < 0 || player_idx > 3) return;
    FrogCustom_SanitizeCfg(&g_frogger_cfg.frog_custom[player_idx]);
    /* Active player appearance is session-only; always defaults to Classic Green Frogger on reload. */
}

void FroggerWin32_CommitSavedColors(void) {
    memcpy(s_persisted_cfg.frog_saved_colors,
           g_frogger_cfg.frog_saved_colors,
           sizeof(s_persisted_cfg.frog_saved_colors));
    save_persisted_config_if_allowed();
}

void FroggerWin32_ApplyWindowMode(void) {
    PsyX_SetWindowMode(g_frogger_cfg.display_monitor,
                       INT_MIN, INT_MIN,
                       g_frogger_cfg.window_width,
                       g_frogger_cfg.window_height,
                       g_frogger_cfg.fullscreen);
}

void FroggerWin32_CommitDisplayMode(void) {
    s_net_auto_tiled                = 0;
    s_persisted_cfg.display_monitor = g_frogger_cfg.display_monitor;
    s_persisted_cfg.fullscreen      = g_frogger_cfg.fullscreen;
    s_persisted_cfg.window_width    = g_frogger_cfg.window_width;
    s_persisted_cfg.window_height   = g_frogger_cfg.window_height;
    save_persisted_config_if_allowed();
}

void FroggerWin32_CommitVideoField(VideoCommitField field) {
    switch (field) {
        case VID_FIELD_WIDESCREEN:   s_persisted_cfg.widescreen = g_frogger_cfg.widescreen; break;
        case VID_FIELD_VSYNC:        s_persisted_cfg.vsync = g_frogger_cfg.vsync; break;
        case VID_FIELD_BILINEAR:
            s_persisted_cfg.bilinear_filter = g_frogger_cfg.bilinear_filter;
            {
                extern void GfxFX_UpdatePcTrueColorFilter(int bilinear);
                GfxFX_UpdatePcTrueColorFilter(g_frogger_cfg.bilinear_filter);
            }
            break;
        case VID_FIELD_PGXP_TEXCORR: s_persisted_cfg.pgxp_texcorr = g_frogger_cfg.pgxp_texcorr; break;
        case VID_FIELD_PGXP_ZBUFFER: s_persisted_cfg.pgxp_zbuffer = g_frogger_cfg.pgxp_zbuffer; break;
        case VID_FIELD_CAMERA_SCALE: s_persisted_cfg.camera_distance_scale = g_frogger_cfg.camera_distance_scale; break;
        case VID_FIELD_RETRO_CAM:    s_persisted_cfg.retro_center_camera = g_frogger_cfg.retro_center_camera; break;
        case VID_FIELD_RENDER_FPS:
            s_persisted_cfg.interpolate_frames = g_frogger_cfg.interpolate_frames;
            s_persisted_cfg.target_render_fps  = g_frogger_cfg.target_render_fps;
            break;
        case VID_FIELD_LOGIC_HZ:
            s_persisted_cfg.logic_hz = g_frogger_cfg.logic_hz;
            if (!g_frogger_cfg.interpolate_frames) {
                s_persisted_cfg.target_render_fps = g_frogger_cfg.target_render_fps;
            }
            break;
        case VID_FIELD_MSAA:
            s_persisted_cfg.msaa_samples = g_frogger_cfg.msaa_samples;
            break;
        case VID_FIELD_WATER_FX:
            s_persisted_cfg.water_reflections = g_frogger_cfg.water_reflections;
            break;
        case VID_FIELD_DYNAMIC_LIGHTS:
            s_persisted_cfg.dynamic_lights = g_frogger_cfg.dynamic_lights;
            break;
        case VID_FIELD_BLOOM:
            s_persisted_cfg.bloom = g_frogger_cfg.bloom;
            break;
        case VID_FIELD_SOFT_SHADOWS:
            s_persisted_cfg.soft_shadows = g_frogger_cfg.soft_shadows;
            break;
        case VID_FIELD_HD_TEXTURES:
            s_persisted_cfg.hd_textures = g_frogger_cfg.hd_textures;
            GfxFX_MarkHDTexturesDirty();
            break;
        case VID_FIELD_PC_TRUE_COLOR:
            s_persisted_cfg.pc_true_color = g_frogger_cfg.pc_true_color;
            break;
        case VID_FIELD_GFX_PRESET:
            s_persisted_cfg.msaa_samples      = g_frogger_cfg.msaa_samples;
            s_persisted_cfg.water_reflections = g_frogger_cfg.water_reflections;
            s_persisted_cfg.dynamic_lights    = g_frogger_cfg.dynamic_lights;
            s_persisted_cfg.bloom             = g_frogger_cfg.bloom;
            s_persisted_cfg.soft_shadows      = g_frogger_cfg.soft_shadows;
            s_persisted_cfg.hd_textures       = g_frogger_cfg.hd_textures;
            GfxFX_MarkHDTexturesDirty();
            break;
        default:
            break;
    }
    FroggerConfig_ApplyRuntime();
    save_persisted_config_if_allowed();
}

void FroggerWin32_CommitGameplayField(GameplayCommitField field) {
    switch (field) {
        case GAME_FIELD_STARTING_LIVES: s_persisted_cfg.starting_lives = g_frogger_cfg.starting_lives; break;
        case GAME_FIELD_DIFFICULTY:     s_persisted_cfg.difficulty     = g_frogger_cfg.difficulty; break;
        case GAME_FIELD_CONTENT_MODE:   s_persisted_cfg.content_mode   = g_frogger_cfg.content_mode; break;
        case GAME_FIELD_LANGUAGE:       s_persisted_cfg.language       = g_frogger_cfg.language; break;
        case GAME_FIELD_SKIP_FMV:       s_persisted_cfg.skip_fmv       = g_frogger_cfg.skip_fmv; break;
        case GAME_FIELD_DEBUG_OVERLAY:  s_persisted_cfg.debug_overlay  = g_frogger_cfg.debug_overlay; break;
        default:
            break;
    }
    save_persisted_config_if_allowed();
}

static int s_disc_region   = FROGGER_DISC_REGION_USA;
static int s_is_pc_disc    = 0;
static int s_disc_sec_sz   = 2352;
static int s_disc_data_off = 24;
static uint32_t s_pc_to_ps1_res_id[746];
static int s_pc_mwi_ready  = 0;
static int  s_has_both_discs = 0;
static char s_active_disc_path[512] = "";

int FroggerWin32_IsPcDisc(void) {
    return s_is_pc_disc;
}

int FroggerWin32_HasBothDiscs(void) {
    return s_has_both_discs;
}

const char* FroggerWin32_GetActiveDiscPath(void) {
    return s_active_disc_path[0] ? s_active_disc_path : g_frogger_cfg.disc_image;
}

void FroggerWin32_RequestRelaunchWithStyle(int new_style) {
    int style = new_style ? 1 : 0;
    g_frogger_cfg.visual_style = style;
    s_persisted_cfg.visual_style = style;
    FroggerArcade_ShutdownSession();
    save_persisted_config_if_allowed();
    frogger_atexit_cleanup();
#ifdef _WIN32
    {
        char exe_path[MAX_PATH];
        DWORD len = GetModuleFileNameA(NULL, exe_path, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            STARTUPINFOA si;
            PROCESS_INFORMATION pi;
            memset(&si, 0, sizeof(si));
            memset(&pi, 0, sizeof(pi));
            si.cb = sizeof(si);
            if (CreateProcessA(exe_path, NULL, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }
#endif
    exit(0);
}

void FroggerWin32_GetDiscSectorLayout(int* sec_sz, int* data_off) {
    if (sec_sz)   *sec_sz   = s_disc_sec_sz;
    if (data_off) *data_off = s_disc_data_off;
}

int FroggerWin32_GetDiscRegion(void) {
    return s_disc_region;
}

const char* FroggerWin32_GetDiscRegionName(void) {
    switch (s_disc_region) {
        case FROGGER_DISC_REGION_PAL: return "PAL";
        case FROGGER_DISC_REGION_JPN: return "JPN";
        case FROGGER_DISC_REGION_PC:  return "PC";
        default:                      return "USA";
    }
}

int FroggerWin32_GetConfiguredLanguage(void) {
    int lang = g_frogger_cfg.language;
    if (lang < 0 || lang > 4) lang = 0;
    return lang;
}

unsigned long FroggerWin32_RemapDiscResourceId(unsigned long raw_id) {
    if (s_is_pc_disc && s_pc_mwi_ready) {
        if (raw_id < 746u) return s_pc_to_ps1_res_id[raw_id];
        return 0xFFFFFFFFu;
    }
    if (s_disc_region != FROGGER_DISC_REGION_JPN)
        return raw_id;
    /* Exact inverse of JPN MWI normalization (psx-retail-jpn.cfg -> frogpsx.h):
     * JPN adds FIXJ_VRAM (5) & OPTJ_RAM (12) and omits LS_ARN (94) & ARN_VRAM (500). */
    if (raw_id <= 4u)   return raw_id;
    if (raw_id == 5u || raw_id == 12u) return 0xFFFFFFFFu;
    if (raw_id <= 11u)  return raw_id - 1u;
    if (raw_id <= 95u)  return raw_id - 2u;
    if (raw_id <= 500u) return raw_id - 1u;
    if (raw_id <= 573u) return raw_id;
    return 0xFFFFFFFFu;
}

static uint32_t mwi_u32le(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void mwi_wr_u32le(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static int mwi_read_sector_ex(FILE* f, int64_t file_size, int sec_sz, int data_off, int64_t lba, uint8_t out2048[2048]) {
    if (lba < 0 || sec_sz < 2048 || data_off < 0 || data_off + 2048 > sec_sz) return 0;
    int64_t off = lba * (int64_t)sec_sz + (int64_t)data_off;
    if (off < 0 || off + 2048LL > file_size) return 0;
    if (_fseeki64(f, off, SEEK_SET) != 0) return 0;
    return fread(out2048, 1, 2048, f) == 2048;
}

static int mwi_read_mode2_sector(FILE* f, int64_t file_size, int64_t lba, uint8_t out2048[2048]) {
    return mwi_read_sector_ex(f, file_size, 2352, 24, lba, out2048);
}

static int iso_find_entry_ex(FILE* f, int64_t file_size, int sec_sz, int data_off,
                             uint32_t dir_lba, uint32_t dir_size,
                             const char* target, uint32_t* out_lba, uint32_t* out_size, int* out_is_dir) {
    if (dir_size == 0 || dir_size > 1024u * 1024u) dir_size = 65536u;
    uint32_t nsec = (dir_size + 2047u) / 2048u;
    uint8_t sec[2048];
    size_t tlen = strlen(target);
    for (uint32_t s = 0; s < nsec; s++) {
        if (!mwi_read_sector_ex(f, file_size, sec_sz, data_off, (int64_t)dir_lba + (int64_t)s, sec)) break;
        uint32_t pos = 0;
        while (pos + 33u <= 2048u) {
            uint8_t rl = sec[pos];
            if (rl == 0) break;
            if (pos + rl > 2048u || rl < 34u) break;
            uint8_t flags = sec[pos + 25];
            uint8_t nlen  = sec[pos + 32];
            if (pos + 33u + nlen <= 2048u) {
                const char* nm = (const char*)(sec + pos + 33);
                size_t cmp_len = nlen;
                if (cmp_len >= 2 && nm[cmp_len - 2] == ';' && nm[cmp_len - 1] == '1') cmp_len -= 2;
                if (cmp_len == tlen && _strnicmp(nm, target, tlen) == 0) {
                    if (out_lba)    *out_lba    = mwi_u32le(sec + pos + 2);
                    if (out_size)   *out_size   = mwi_u32le(sec + pos + 10);
                    if (out_is_dir) *out_is_dir = (flags & 2) ? 1 : 0;
                    return 1;
                }
            }
            pos += rl;
        }
    }
    return 0;
}

static void pc_normalize_basename(const char* raw_path, char* out_buf, size_t out_sz, int strip_win95) {
    const char* base = raw_path;
    for (const char* p = raw_path; *p; p++) {
        if (*p == '\\' || *p == '/') base = p + 1;
    }
    size_t j = 0;
    for (const char* p = base; *p && j + 1 < out_sz; p++) {
        if (strip_win95 && _strnicmp(p, "_WIN95.", 7) == 0) {
            out_buf[j++] = '.';
            p += 6;
            continue;
        }
        char c = *p;
        if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        out_buf[j++] = c;
    }
    out_buf[j] = '\0';
}

static const char* pc_alias_for_ps1_name(const char* ps1_name) {
    static const struct { const char* ps1; const char* pc; } k_aliases[] = {
        { "START_VRAM.VLO", "STARTNTSC.VLO" },
        { "OPTIONS.WAD",    "OPTIONSL.WAD"  },
        { "SELECT.VH",      "GENERIC.VH"    },
        { "SELECT.VB",      "GENERIC.VB"    },
        { "LS_CAV.VLO",     "LS_ALL.VLO"    },
        { "LS_DES.VLO",     "LS_ALL.VLO"    },
        { "LS_FOR.VLO",     "LS_ALL.VLO"    },
        { "LS_JUN.VLO",     "LS_ALL.VLO"    },
        { "LS_ORG.VLO",     "LS_ALL.VLO"    },
        { "LS_ARN.VLO",     "LS_ALL.VLO"    },
        { "LS_SWP.VLO",     "LS_ALL.VLO"    },
        { "LS_SKY.VLO",     "LS_ALL.VLO"    },
        { "LS_SUB.VLO",     "LS_ALL.VLO"    },
        { "LS_VOL.VLO",     "LS_ALL.VLO"    },
        { "THEME_CAV.WAD",  "THEME_CAV1.WAD"},
        { "THEME_DES.WAD",  "THEME_DES1.WAD"},
        { "THEME_FOR.WAD",  "THEME_FOR1.WAD"},
        { "THEME_JUN.WAD",  "THEME_JUN1.WAD"},
        { "THEME_ORG.WAD",  "THEME_ORG1.WAD"},
        { "THEME_SWP.WAD",  "THEME_SWP1.WAD"},
        { "THEME_SKY.WAD",  "THEME_SKY1.WAD"},
        { "THEME_SUB.WAD",  "THEME_SUB1.WAD"},
        { "THEME_VOL.WAD",  "THEME_VOL1.WAD"},
        { "ISLAND.MAP",     "SUB1.MAP"      },
        { "QB.MAP",         "ORG1.MAP"      },
        { "ARN_VRAM.VLO",   "DES_VRAM.VLO"  },
    };
    for (size_t i = 0; i < sizeof(k_aliases) / sizeof(k_aliases[0]); i++) {
        if (_stricmp(ps1_name, k_aliases[i].ps1) == 0) return k_aliases[i].pc;
    }
    return ps1_name;
}

static uint8_t*        s_pc_exe_txl_blob = NULL;
static uint32_t        s_pc_exe_txl_blob_len = 0;
static const uint16_t* s_pc_map_txl[64];
static int             s_pc_map_txl_max[64];

const uint16_t* FroggerWin32_GetPcMapTxl(int map_id, int* out_max_len) {
    if (map_id < 0 || map_id >= 64 || !s_pc_map_txl[map_id]) {
        if (out_max_len) *out_max_len = 0;
        return NULL;
    }
    if (out_max_len) *out_max_len = s_pc_map_txl_max[map_id];
    return s_pc_map_txl[map_id];
}

static int win32_load_pc_disc_mwi(FILE* f, int64_t file_size, uint32_t root_lba, uint32_t root_size) {
    #include "ps1_res_names.h"
    extern unsigned char frogpsx_mwi[18368];

    uint32_t frog_lba = 0, frog_size = 0;
    uint32_t exe_lba = 0, exe_size = 0;
    int is_dir = 0;
    if (!iso_find_entry_ex(f, file_size, s_disc_sec_sz, s_disc_data_off,
                           root_lba, root_size, "FROGGER", &frog_lba, &frog_size, &is_dir) || !is_dir) {
        return 0;
    }
    if (!iso_find_entry_ex(f, file_size, s_disc_sec_sz, s_disc_data_off,
                           frog_lba, frog_size, "FROGGER.EXE", &exe_lba, &exe_size, &is_dir) || is_dir) {
        return 0;
    }
    if (exe_size < 0x90B60u + 2048u || exe_size > 4u * 1024u * 1024u) {
        return 0;
    }

    uint32_t mwi_off = 0x8AE20u;
    uint32_t read_len = exe_size - mwi_off;
    if (read_len > 128u * 1024u) read_len = 128u * 1024u;
    uint8_t* exe_slice = (uint8_t*)malloc(read_len + 1u);
    if (!exe_slice) return 0;
    exe_slice[read_len] = '\0';

    uint32_t copied = 0;
    uint8_t sec[2048];
    while (copied < read_len) {
        uint32_t cur_off = mwi_off + copied;
        int64_t  sec_idx = (int64_t)(cur_off / 2048u);
        uint32_t in_sec  = cur_off % 2048u;
        uint32_t chunk   = 2048u - in_sec;
        if (chunk > read_len - copied) chunk = read_len - copied;
        if (!mwi_read_sector_ex(f, file_size, s_disc_sec_sz, s_disc_data_off,
                                (int64_t)exe_lba + sec_idx, sec)) {
            free(exe_slice);
            return 0;
        }
        memcpy(exe_slice + copied, sec + in_sec, chunk);
        copied += chunk;
    }

    /* Validate PC MWI entry 0 filename offset -> "FIXE_VRAM.VLO" */
    uint32_t fn0_off = mwi_u32le(exe_slice + 0);
    if (fn0_off < 746u * 32u || fn0_off + 24u >= read_len ||
        strstr((const char*)(exe_slice + fn0_off), "FIXE_VRAM.VLO") == NULL) {
        free(exe_slice);
        return 0;
    }

    /* Build reverse table: PC index (0..745) -> PS1 RES_* (0..573) */
    for (int i = 0; i < 746; i++) s_pc_to_ps1_res_id[i] = 0xFFFFFFFFu;

    char pc_base_exact[746][64];
    char pc_base_norm[746][64];
    for (int i = 0; i < 746; i++) {
        uint32_t foff = mwi_u32le(exe_slice + (size_t)i * 32u);
        if (foff >= 746u * 32u && foff < read_len) {
            /* Safely bound NUL-terminated string inside exe_slice */
            size_t max_len = read_len - foff;
            char tmp[128];
            size_t copy_n = (max_len < sizeof(tmp) - 1) ? max_len : sizeof(tmp) - 1;
            memcpy(tmp, exe_slice + foff, copy_n);
            tmp[copy_n] = '\0';
            pc_normalize_basename(tmp, pc_base_exact[i], sizeof(pc_base_exact[i]), 0);
            pc_normalize_basename(tmp, pc_base_norm[i],  sizeof(pc_base_norm[i]),  1);
        } else {
            pc_base_exact[i][0] = '\0';
            pc_base_norm[i][0]  = '\0';
        }
        for (int p = 0; p < 574; p++) {
            if (_stricmp(pc_base_norm[i], k_ps1_res_names[p]) == 0) {
                s_pc_to_ps1_res_id[i] = (uint32_t)p;
                break;
            }
        }
    }

    /* Map all 574 PS1 RES_* slots into frogpsx_mwi[] */
    int mapped = 0;
    for (int p = 0; p < 574; p++) {
        const char* want = pc_alias_for_ps1_name(k_ps1_res_names[p]);
        int found_pc = -1;
        /* Pass 1: exact match (prefers non-_WIN95. assets when both exist) */
        for (int i = 0; i < 746; i++) {
            if (_stricmp(pc_base_exact[i], want) == 0) {
                found_pc = i;
                break;
            }
        }
        /* Pass 2: normalized match (matches _WIN95. when only _WIN95. exists, e.g. OPTIONSL children) */
        if (found_pc < 0) {
            for (int i = 0; i < 746; i++) {
                if (_stricmp(pc_base_norm[i], want) == 0) {
                    found_pc = i;
                    break;
                }
            }
        }
        if (found_pc >= 0) {
            const uint8_t* src = exe_slice + (size_t)found_pc * 32u;
            uint8_t* dst = frogpsx_mwi + (size_t)p * 32u;
            memcpy(dst, src, 32);
            mwi_wr_u32le(dst + 0,  0xFFFFFFFFu); /* no filename table */
            mwi_wr_u32le(dst + 16, 0u);          /* ri_address = NULL */
            mwi_wr_u32le(dst + 20, 0u);          /* ri_depacked_address = NULL */
            mapped++;
        } else {
            uint8_t* dst = frogpsx_mwi + (size_t)p * 32u;
            memset(dst, 0, 32);
            mwi_wr_u32le(dst + 0, 0xFFFFFFFFu);
        }
    }

    free(exe_slice);

    /* Extract exact PC Map_library[0..59].mb_texture_remap (txl_*[]) tables from FROGGER.EXE .data
     * (.data raw 0x06E000..0x089600, VA = raw + 0x401000; Map_library[0] at raw 0x700F0, stride 36, +24 = txl ptr). */
    memset((void*)s_pc_map_txl, 0, sizeof(s_pc_map_txl));
    memset(s_pc_map_txl_max, 0, sizeof(s_pc_map_txl_max));
    if (s_pc_exe_txl_blob) { free(s_pc_exe_txl_blob); s_pc_exe_txl_blob = NULL; s_pc_exe_txl_blob_len = 0; }
    {
        const uint32_t blob_base = 0x70000u;
        const uint32_t blob_len  = 0x0D000u; /* 0x70000..0x7D000 (52 KB) */
        if (exe_size >= blob_base + blob_len) {
            uint8_t* blob = (uint8_t*)malloc(blob_len);
            if (blob) {
                uint32_t got = 0;
                int ok = 1;
                while (got < blob_len) {
                    uint32_t cur = blob_base + got;
                    int64_t  si  = (int64_t)(cur / 2048u);
                    uint32_t ins = cur % 2048u;
                    uint32_t ch  = 2048u - ins;
                    if (ch > blob_len - got) ch = blob_len - got;
                    if (!mwi_read_sector_ex(f, file_size, s_disc_sec_sz, s_disc_data_off,
                                            (int64_t)exe_lba + si, sec)) {
                        ok = 0;
                        break;
                    }
                    memcpy(blob + got, sec + ins, ch);
                    got += ch;
                }
                if (ok) {
                    int txl_loaded = 0;
                    for (int m = 0; m < 60; m++) {
                        uint32_t ent_off = (0x700F0u - blob_base) + (uint32_t)m * 36u;
                        if (ent_off + 28u > blob_len) break;
                        uint32_t va = mwi_u32le(blob + ent_off + 24u);
                        if (va >= 0x471000u && va < 0x47E000u) {
                            uint32_t raw = va - 0x401000u;
                            if (raw >= blob_base && raw + 2u <= blob_base + blob_len) {
                                uint32_t rel = raw - blob_base;
                                s_pc_map_txl[m]     = (const uint16_t*)(blob + rel);
                                s_pc_map_txl_max[m] = (int)((blob_len - rel) / 2u);
                                txl_loaded++;
                            }
                        }
                    }
                    if (txl_loaded > 0) {
                        s_pc_exe_txl_blob     = blob;
                        s_pc_exe_txl_blob_len = blob_len;
                    } else {
                        free(blob);
                    }
                } else {
                    free(blob);
                }
            }
        }
    }

    s_disc_region  = FROGGER_DISC_REGION_PC;
    s_pc_mwi_ready = 1;
    printf("[FroggerWin32] Loaded PC retail MWI from FROGGER/FROGGER.EXE (%d/574 RES_* slots mapped).\n", mapped);
    fflush(stdout);
    return 1;
}

static void win32_load_disc_mwi(const char* bin_path) {
    extern unsigned char frogpsx_mwi[18368];
    s_disc_region = FROGGER_DISC_REGION_USA;
    if (!bin_path || !bin_path[0]) return;

    FILE* f = fopen(bin_path, "rb");
    if (!f) return;

    if (_fseeki64(f, 0, SEEK_END) != 0) { fclose(f); return; }
    int64_t file_size = _ftelli64(f);
    if (file_size < 17LL * 2352LL) { fclose(f); return; }

    uint8_t pvd[2048];
    if (!mwi_read_sector_ex(f, file_size, s_disc_sec_sz, s_disc_data_off, 16, pvd) ||
        memcmp(pvd + 1, "CD001", 5) != 0) {
        fclose(f);
        return;
    }

    uint32_t root_lba  = mwi_u32le(pvd + 156 + 2);
    uint32_t root_size = mwi_u32le(pvd + 156 + 10);
    if (root_size == 0 || root_size > 65536u) root_size = 65536u;

    if (s_is_pc_disc) {
        if (!win32_load_pc_disc_mwi(f, file_size, root_lba, root_size)) {
            fprintf(stderr, "[FroggerWin32] Warning: Failed to extract PC MWI from FROGGER/FROGGER.EXE.\n");
        }
        fclose(f);
        return;
    }

    static const struct {
        const char* exe_name;
        int         region;
        uint32_t    mwi_offset;
        const char* region_tag;
    } k_retail_exes[] = {
        { "SLUS_005.06", FROGGER_DISC_REGION_USA, 0x86FA0u, "USA" },
        { "SLES_007.04", FROGGER_DISC_REGION_PAL, 0x86F30u, "PAL" },
        { "SLPS_013.99", FROGGER_DISC_REGION_JPN, 0x833E8u, "JPN" }
    };

    int      found_idx = -1;
    uint32_t exe_lba   = 0;
    uint32_t exe_size  = 0;
    uint32_t root_secs = (root_size + 2047u) / 2048u;
    uint8_t  sec[2048];

    for (uint32_t s = 0; s < root_secs && found_idx < 0; s++) {
        if (!mwi_read_mode2_sector(f, file_size, (int64_t)root_lba + (int64_t)s, sec)) break;
        uint32_t pos = 0;
        while (pos < 2048u) {
            uint8_t rl = sec[pos];
            if (rl == 0) break;
            if (pos + rl > 2048u || rl < 34u) break;
            uint8_t nlen = sec[pos + 32];
            if (pos + 33u + nlen <= 2048u && nlen >= 11u) {
                char name[64];
                uint8_t copy_n = (nlen < 63u) ? nlen : 63u;
                memcpy(name, sec + pos + 33, copy_n);
                name[copy_n] = '\0';
                for (int k = 0; k < 3; k++) {
                    if (_strnicmp(name, k_retail_exes[k].exe_name, 11) == 0) {
                        found_idx = k;
                        exe_lba   = mwi_u32le(sec + pos + 2);
                        exe_size  = mwi_u32le(sec + pos + 10);
                        break;
                    }
                }
            }
            if (found_idx >= 0) break;
            pos += rl;
        }
    }

    if (found_idx < 0) {
        fprintf(stderr, "[FroggerWin32] Warning: No retail PSX executable found on disc; using embedded USA MWI.\n");
        fclose(f);
        return;
    }

    uint32_t mwi_off = k_retail_exes[found_idx].mwi_offset;
    if ((uint64_t)exe_size < (uint64_t)mwi_off + 18368ULL) {
        fprintf(stderr, "[FroggerWin32] Warning: %s too small (%u B) for MWI; using embedded USA MWI.\n",
                k_retail_exes[found_idx].exe_name, exe_size);
        fclose(f);
        return;
    }

    uint8_t raw[18368];
    uint32_t copied = 0;
    while (copied < 18368u) {
        uint32_t cur_off = mwi_off + copied;
        int64_t  sec_idx = (int64_t)(cur_off / 2048u);
        uint32_t in_sec  = cur_off % 2048u;
        uint32_t chunk   = 2048u - in_sec;
        if (chunk > 18368u - copied) chunk = 18368u - copied;
        if (!mwi_read_mode2_sector(f, file_size, (int64_t)exe_lba + sec_idx, sec)) {
            fprintf(stderr, "[FroggerWin32] Warning: Failed reading MWI from %s; using embedded USA MWI.\n",
                    k_retail_exes[found_idx].exe_name);
            fclose(f);
            return;
        }
        memcpy(raw + copied, sec + in_sec, chunk);
        copied += chunk;
    }
    fclose(f);

    /* Validate MR_RESINFO (src/api/MR_FILE.H:83-94) entry 0 and demo slot */
    uint32_t e0_flags  = mwi_u32le(raw + 4);
    uint32_t e0_sector = mwi_u32le(raw + 12);
    uint32_t e0_addr   = mwi_u32le(raw + 16);
    uint32_t e0_depack = mwi_u32le(raw + 20);
    uint32_t e0_fsize  = mwi_u32le(raw + 24);
    uint32_t e0_rsize  = mwi_u32le(raw + 28);
    int      demo_slot = (k_retail_exes[found_idx].region == FROGGER_DISC_REGION_JPN) ? 15 : 13;
    uint32_t d_sector  = mwi_u32le(raw + demo_slot * 32 + 12);
    uint32_t d_fsize   = mwi_u32le(raw + demo_slot * 32 + 24);

    if (e0_flags != 1u || e0_sector != 1u || e0_addr != 0u || e0_depack != 0u ||
        e0_fsize == 0u || e0_fsize >= 512u * 1024u || e0_rsize < e0_fsize ||
        d_sector == 0u || d_fsize == 0u) {
        fprintf(stderr, "[FroggerWin32] Warning: MWI sanity check failed for %s; using embedded USA MWI.\n",
                k_retail_exes[found_idx].exe_name);
        return;
    }

    if (k_retail_exes[found_idx].region == FROGGER_DISC_REGION_JPN) {
        /* Compact out JPN-only FIXJ_VRAM (5) & OPTJ_RAM (12) -> 572 entries,
         * then insert zeroed placeholders at USA slots 94 (LS_ARN) & 500 (ARN_VRAM). */
        uint8_t norm[18368];
        memset(norm, 0, sizeof(norm));
        int src_i = 0;
        for (int dst_i = 0; dst_i < 574; dst_i++) {
            if (dst_i == 94 || dst_i == 500) continue;
            while (src_i == 5 || src_i == 12) src_i++;
            if (src_i < 574) {
                memcpy(norm + dst_i * 32, raw + src_i * 32, 32);
                src_i++;
            }
        }
        memcpy(frogpsx_mwi, norm, 18368);
        s_disc_region = FROGGER_DISC_REGION_JPN;
        printf("[FroggerWin32] Loaded live MWI from %s (%s, 18368 bytes; JPN +2 VLO shift normalized)\n",
               k_retail_exes[found_idx].exe_name, k_retail_exes[found_idx].region_tag);
    } else {
        memcpy(frogpsx_mwi, raw, 18368);
        s_disc_region = k_retail_exes[found_idx].region;
        printf("[FroggerWin32] Loaded live MWI from %s (%s, 18368 bytes)\n",
               k_retail_exes[found_idx].exe_name, k_retail_exes[found_idx].region_tag);
    }
    fflush(stdout);
}

void FroggerWin32_CommitAudio(int music_vol, int sfx_vol) {
    if (music_vol < 0) music_vol = 0;
    if (music_vol > 8) music_vol = 8;
    if (sfx_vol < 0)   sfx_vol = 0;
    if (sfx_vol > 8)   sfx_vol = 8;
    g_frogger_cfg.music_volume   = music_vol;
    g_frogger_cfg.sfx_volume     = sfx_vol;
    s_persisted_cfg.music_volume = music_vol;
    s_persisted_cfg.sfx_volume   = sfx_vol;
    Music_volume = (unsigned char)music_vol;
    Sound_volume = (unsigned char)sfx_vol;
    FroggerWin32_ApplyAudioVolumesToEngine(music_vol, sfx_vol);
    save_persisted_config_if_allowed();
}

void FroggerWin32_ApplyAudioVolumes(void) {
    int mv = g_frogger_cfg.music_volume;
    int sv = g_frogger_cfg.sfx_volume;
    if (mv < 0) mv = 0;
    if (mv > 8) mv = 8;
    if (sv < 0) sv = 0;
    if (sv > 8) sv = 8;
    Music_volume = (unsigned char)mv;
    Sound_volume = (unsigned char)sv;
    FroggerWin32_ApplyAudioVolumesToEngine(mv, sv);
}

void FroggerWin32_SetAutoTileSuppressSave(int suppress) {
    s_net_auto_tiled = suppress ? 1 : 0;
}

void FroggerWin32_OnWindowModeChanged(int fullscreen_mode, int w, int h) {
    if (fullscreen_mode < 0) fullscreen_mode = 0;
    if (fullscreen_mode > 2) fullscreen_mode = 2;
    g_frogger_cfg.fullscreen = fullscreen_mode;
    if (fullscreen_mode == 0 && w >= 320 && h >= 240) {
        g_frogger_cfg.window_width  = w;
        g_frogger_cfg.window_height = h;
    }
    if (!FroggerWin32_IsAutomatedQA() && !s_cli_multi_instance && !s_net_auto_tiled) {
        if (!s_cli_disp_override) {
            s_persisted_cfg.fullscreen = fullscreen_mode;
        }
        if (fullscreen_mode == 0 && !s_cli_size_override && w >= 320 && h >= 240) {
            s_persisted_cfg.window_width  = w;
            s_persisted_cfg.window_height = h;
        }
    }
    FroggerMenuUI_SyncVideoDraft();
}

static void write_qa_report_json(const char* reason, int active_voices_after_stop) {
    if (!s_qa_report_path[0]) return;
    FILE* f = fopen(s_qa_report_path, "w");
    if (!f) return;
    long f0x = 0, f0z = 0, f1x = 0, f1z = 0;
    FroggerWin32_GetQAFrogPos(0, &f0x, &f0z);
    FroggerWin32_GetQAFrogPos(1, &f1x, &f1z);
    fprintf(f,
            "{\n"
            "  \"exit_reason\": \"%s\",\n"
            "  \"frames_rendered\": %llu,\n"
            "  \"logic_ticks\": %llu,\n"
            "  \"frames_checked\": %d,\n"
            "  \"black_drops\": %d,\n"
            "  \"min_luma\": %.2f,\n"
            "  \"max_luma\": %.2f,\n"
            "  \"heap_ok\": true,\n"
            "  \"interp_balanced\": %s,\n"
            "  \"bgm_started\": %s,\n"
            "  \"active_voices_after_stop\": %d,\n"
            "  \"pause_mode\": %lu,\n"
            "  \"game_mode\": %lu,\n"
            "  \"game_start_timer\": %lu,\n"
            "  \"playable_reached\": %s,\n"
            "  \"option_page\": %lu,\n"
            "  \"checkpoints\": %lu,\n"
            "  \"score\": %lu,\n"
            "  \"lives\": %lu,\n"
            "  \"desync_count\": %d,\n"
            "  \"net_ticks\": %u,\n"
            "  \"frog0_x\": %ld,\n"
            "  \"frog0_z\": %ld,\n"
            "  \"frog1_x\": %ld,\n"
            "  \"frog1_z\": %ld\n"
            "}\n",
            reason ? reason : "ok",
            (unsigned long long)s_frame_num,
            (unsigned long long)s_qa_logic_ticks,
            s_verify_checked,
            s_verify_black,
            s_verify_checked > 0 ? s_verify_min_luma : 0.0,
            s_verify_checked > 0 ? s_verify_max_luma : 0.0,
            FroggerWin32_IsInterpBalanced() ? "true" : "false",
            s_qa_bgm_seen ? "true" : "false",
            active_voices_after_stop,
            FroggerWin32_GetQAPauseMode(),
            FroggerWin32_GetQAGameMode(),
            FroggerWin32_GetQAGameStartTimer(),
            FroggerWin32_GetQAPlayableReached() ? "true" : "false",
            (unsigned long)Option_page_current,
            FroggerWin32_GetQACheckpoints(),
            FroggerWin32_GetQAScore(),
            FroggerWin32_GetQALives(),
            FroggerNet_GetDesyncCount(),
            (unsigned)FroggerNet_GetCurrentTick(),
            f0x, f0z, f1x, f1z);
    fclose(f);
}

void FroggerWin32_NoteLogicTick(void) {
    s_qa_logic_ticks++;
}

int FroggerWin32_IsAutomatedTestMode(void) {
    return (g_frogger_cfg.smoke_test_frames > 0 || s_verify_frames > 0 ||
            s_qa_script[0] != '\0' || s_cli_multi_instance) ? 1 : 0;
}

void FroggerWin32_ResetInterpolation(void) {
    s_logic_accum      = 0.0;
    s_last_interp_tick = 0;
    s_interp_alpha     = 1.0;
    s_is_logic_tick    = 1;
    s_interp_reset_req = 1;
}

int FroggerWin32_IsLogicTick(void) {
    return s_is_logic_tick;
}

double FroggerWin32_GetInterpAlpha(void) {
    return s_interp_alpha;
}

int FroggerWin32_ConsumeInterpReset(void) {
    int r = s_interp_reset_req;
    s_interp_reset_req = 0;
    return r;
}

static int get_window_display_refresh_hz(void) {
    if (s_disp_hz_frame == 0 || (s_frame_num - s_disp_hz_frame) >= 60) {
        int disp_idx = 0;
        SDL_Window* win = SDL_GL_GetCurrentWindow();
        if (win) {
            int idx = SDL_GetWindowDisplayIndex(win);
            if (idx >= 0) disp_idx = idx;
        }
        SDL_DisplayMode mode;
        if (SDL_GetCurrentDisplayMode(disp_idx, &mode) == 0 &&
            mode.refresh_rate >= 24 && mode.refresh_rate <= 500) {
            s_cached_disp_hz = mode.refresh_rate;
        } else if (SDL_GetCurrentDisplayMode(0, &mode) == 0 &&
                   mode.refresh_rate >= 24 && mode.refresh_rate <= 500) {
            s_cached_disp_hz = mode.refresh_rate;
        } else {
            s_cached_disp_hz = 60;
        }
        s_disp_hz_frame = s_frame_num ? s_frame_num : 1;
    }
    return s_cached_disp_hz;
}

void FroggerWin32_BeginLogicFrame(int game_running) {
    int logic_hz   = FroggerWin32_GetLogicHz();
    int render_fps = FroggerWin32_GetRenderFps();

    int fast_qa_script = (strcmp(s_qa_script, "playable_hop") == 0);
    if (!game_running ||
        (g_frogger_cfg.smoke_test_frames > 0 && (!s_qa_script[0] || fast_qa_script)) ||
        !g_frogger_cfg.interpolate_frames || render_fps <= logic_hz) {
        s_interp_active    = 0;
        s_is_logic_tick    = 1;
        s_interp_alpha     = 1.0;
        s_last_interp_tick = 0;
        s_logic_accum      = 0.0;
        return;
    }

    s_interp_active = 1;
    if (!s_perf_freq) s_perf_freq = SDL_GetPerformanceFrequency();
    uint64_t now = SDL_GetPerformanceCounter();
    double logic_dt = 1.0 / (double)logic_hz;

    if (s_last_interp_tick == 0) {
        s_last_interp_tick = now;
        s_logic_accum = 0.0;
        s_is_logic_tick = 1;
        s_interp_alpha = 1.0;
        return;
    }

    double dt = (double)(now - s_last_interp_tick) / (double)s_perf_freq;
    s_last_interp_tick = now;
    if (dt < 0.0) dt = 0.0;
    if (dt > logic_dt * 2.0) dt = logic_dt * 2.0;

    /* Snap minor Windows DWM VSync wakeup jitter (+/-0.3..0.8 ms) to the exact
       nominal cadence so steady linear motion (e.g. Retro logs) never suffers
       accumulator phase-beat stutter. */
    if (g_frogger_cfg.vsync) {
        int disp_hz = get_window_display_refresh_hz();
        double nominal_hz = (render_fps >= disp_hz - 1) ? (double)disp_hz : (double)render_fps;
        double nominal_dt = 1.0 / nominal_hz;
        if (dt >= nominal_dt * 0.85 && dt <= nominal_dt * 1.15) {
            dt = nominal_dt;
        }
    }

    s_logic_accum += dt;
    /* Small epsilon avoids IEEE-754 miss when render_fps is an exact multiple of logic_hz */
    if (s_logic_accum >= logic_dt - (logic_dt * 1e-4)) {
        s_logic_accum -= logic_dt;
        if (s_logic_accum < 0.0) s_logic_accum = 0.0;
        if (s_logic_accum > logic_dt) s_logic_accum = logic_dt;
        s_is_logic_tick = 1;
        s_interp_alpha = s_logic_accum / logic_dt;
        return;
    }

    s_is_logic_tick = 0;
    {
        double a = s_logic_accum / logic_dt;
        if (a < 0.0) a = 0.0;
        if (a > 1.0) a = 1.0;
        s_interp_alpha = a;
    }
}

int FroggerWin32_ShouldStepLogic(double* out_alpha) {
    if (out_alpha) *out_alpha = s_interp_alpha;
    return s_is_logic_tick;
}

void FroggerWin32_ResetNetFrameState(void) {
    s_net_tick_pending    = 0;
    s_net_pause_edge      = 0;
    s_net_disconnect_flag = 0;
}

void FroggerWin32_DeferLogicTick(void) {
    s_is_logic_tick    = 0;
    s_interp_alpha     = 1.0;
    s_net_tick_pending = 1;
}

void FroggerWin32_PollNetworkTick(void) {
    if (!Game_running || !FroggerNet_IsActive()) {
        s_net_tick_pending = 0;
        return;
    }

    int pause_edge = 0;
    FroggerInput_PollLocalNetworkRaw(&pause_edge);
    if (pause_edge) {
        s_net_pause_edge = 1;
    }

    if (s_is_logic_tick || s_net_tick_pending) {
        uint16_t local_raw = FroggerNet_NeedsLocalInput() ? FroggerInput_ConsumeLocalNetworkLatch() : 0;
        uint16_t out_raw[FROGGER_NET_MAX_PLAYERS] = { 0, 0, 0, 0 };
        int res = FroggerNet_StepLockstep(local_raw, out_raw);
        if (res == 1) {
            s_net_tick_pending = 0;
            s_is_logic_tick    = 1;
            FroggerInput_ApplyNetworkFrame(out_raw, FroggerNet_GetPlayerCount());
        } else if (res == 0) {
            FroggerWin32_DeferLogicTick();
        } else {
            s_net_tick_pending    = 0;
            s_net_disconnect_flag = 1;
            s_is_logic_tick       = 0;
            s_interp_alpha        = 1.0;
        }
    }
}

int FroggerWin32_ConsumeNetPauseEdge(void) {
    int e = s_net_pause_edge;
    s_net_pause_edge = 0;
    return e;
}

int FroggerWin32_ConsumeNetDisconnect(void) {
    int d = s_net_disconnect_flag;
    s_net_disconnect_flag = 0;
    return d;
}

static void save_gl_screenshot_bmp(const char* path) {
    int w = 0, h = 0;
    PsyX_GetScreenSize(&w, &h);
    if (w <= 0 || h <= 0) return;
    uint8_t* rgb = (uint8_t*)malloc((size_t)w * (size_t)h * 3);
    if (!rgb) return;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_BGR, GL_UNSIGNED_BYTE, rgb);

    FILE* f = fopen(path, "wb");
    if (f) {
        uint32_t row_bytes = ((uint32_t)w * 3u + 3u) & ~3u;
        uint32_t img_bytes = row_bytes * (uint32_t)h;
        uint8_t hdr[54] = {0};
        hdr[0] = 'B'; hdr[1] = 'M';
        uint32_t fsz = 54u + img_bytes;
        memcpy(hdr + 2, &fsz, 4);
        hdr[10] = 54; hdr[14] = 40;
        memcpy(hdr + 18, &w, 4);
        memcpy(hdr + 22, &h, 4);
        hdr[26] = 1; hdr[28] = 24;
        memcpy(hdr + 34, &img_bytes, 4);
        fwrite(hdr, 1, 54, f);
        uint8_t pad[3] = {0, 0, 0};
        uint32_t pad_len = row_bytes - (uint32_t)w * 3u;
        for (int y = 0; y < h; y++) {
            fwrite(rgb + (size_t)y * (size_t)w * 3u, 1, (size_t)w * 3u, f);
            if (pad_len) fwrite(pad, 1, pad_len, f);
        }
        fclose(f);
        printf("[FroggerWin32] Saved screenshot %dx%d to %s\n", w, h, path);
    }
    free(rgb);
}

void FroggerWin32_SyncPgxpZBuffer(int allow_zbuffer) {
    extern int g_cfg_pgxpZBuffer;
    extern int g_PreviousDepthMode;
    extern int g_PreviousBlendMode;
    int target = (allow_zbuffer && g_frogger_cfg.pgxp_zbuffer) ? 1 : 0;
    if (g_cfg_pgxpZBuffer != target) {
        g_cfg_pgxpZBuffer   = target;
        g_PreviousDepthMode = -1;
        g_PreviousBlendMode = -1;
        if (!target && SDL_GL_GetCurrentContext() != NULL) {
            glDisable(GL_DEPTH_TEST);
        }
    }
}

void FroggerWin32_BeginFrame(void) {
    FroggerWin32_SyncPgxpZBuffer(Game_running ? 1 : 0);
    PsyX_BeginScene();
}

static double measure_gl_backbuffer_luma(void) {
    int w = 0, h = 0;
    PsyX_GetScreenSize(&w, &h);
    if (w <= 0 || h <= 0) return 0.0;
    uint8_t* rgb = (uint8_t*)malloc((size_t)w * (size_t)h * 3);
    if (!rgb) return 0.0;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    double sum = 0.0;
    size_t samples = 0;
    for (int y = h / 8; y < (h * 7) / 8; y += 8) {
        const uint8_t* row = rgb + (size_t)y * (size_t)w * 3u;
        for (int x = w / 8; x < (w * 7) / 8; x += 8) {
            const uint8_t* px = row + (size_t)x * 3u;
            sum += 0.299 * px[0] + 0.587 * px[1] + 0.114 * px[2];
            samples++;
        }
    }
    free(rgb);
    return samples ? (sum / (double)samples) : 0.0;
}

static int  s_user_screenshot_req = 0;
static char s_periodic_ss_dir[512] = "";
static int  s_periodic_ss_every = 0;
static int  s_periodic_ss_start = 1;
static int  s_periodic_ss_max   = 120;
static int  s_periodic_ss_saved = 0;

static void ensure_dir_recursive(const char* path) {
#ifdef _WIN32
    char buf[512];
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(buf)) return;
    memcpy(buf, path, len + 1);
    for (size_t i = 0; i < len; i++) {
        if (buf[i] == '/') buf[i] = '\\';
    }
    for (size_t i = 1; i < len; i++) {
        if (buf[i] == '\\') {
            if (i == 2 && buf[1] == ':') continue;
            buf[i] = '\0';
            CreateDirectoryA(buf, NULL);
            buf[i] = '\\';
        }
    }
    CreateDirectoryA(buf, NULL);
#else
    (void)path;
#endif
}

static void png_write_be32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)(v);
}

static uint32_t png_crc32_update(uint32_t crc, const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1u)));
    }
    return crc;
}

static int png_write_chunk(FILE* f, const char type[4], const uint8_t* data, uint32_t len) {
    uint8_t hdr[8];
    png_write_be32(hdr, len);
    memcpy(hdr + 4, type, 4);
    if (fwrite(hdr, 1, 8, f) != 8) return 0;
    if (len > 0 && fwrite(data, 1, len, f) != len) return 0;
    uint32_t crc = 0xFFFFFFFFu;
    crc = png_crc32_update(crc, (const uint8_t*)type, 4);
    if (len > 0) crc = png_crc32_update(crc, data, len);
    crc ^= 0xFFFFFFFFu;
    uint8_t crc_be[4];
    png_write_be32(crc_be, crc);
    return fwrite(crc_be, 1, 4, f) == 4;
}

static int save_gl_screenshot_png(const char* path) {
    int w = 0, h = 0;
    PsyX_GetScreenSize(&w, &h);
    if (w <= 0 || h <= 0) return 0;
    size_t row_rgb = (size_t)w * 3u;
    uint8_t* rgb = (uint8_t*)malloc(row_rgb * (size_t)h);
    if (!rgb) return 0;
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadBuffer(GL_BACK);
    glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb);

    /* Raw PNG filtered scanlines: each row prefixed by filter byte 0x00, top-to-bottom */
    size_t raw_row = 1u + row_rgb;
    size_t raw_len = raw_row * (size_t)h;
    size_t num_blocks = (raw_len + 65534u) / 65535u;
    if (num_blocks == 0) num_blocks = 1;
    size_t zlib_len = 2u + num_blocks * 5u + raw_len + 4u;
    uint8_t* zbuf = (uint8_t*)malloc(zlib_len);
    if (!zbuf) { free(rgb); return 0; }

    size_t zp = 0;
    zbuf[zp++] = 0x78; /* zlib CMF: deflate, 32K window */
    zbuf[zp++] = 0x01; /* zlib FLG: no dict, check bits valid */

    /* Build stored-DEFLATE blocks while computing Adler-32 over the raw filtered stream */
    uint32_t s1 = 1u, s2 = 0u;
    size_t src_pos = 0;
    while (src_pos < raw_len) {
        size_t chunk = raw_len - src_pos;
        if (chunk > 65535u) chunk = 65535u;
        uint8_t bfinal = (src_pos + chunk >= raw_len) ? 1u : 0u;
        zbuf[zp++] = bfinal;
        zbuf[zp++] = (uint8_t)(chunk & 0xFFu);
        zbuf[zp++] = (uint8_t)((chunk >> 8) & 0xFFu);
        zbuf[zp++] = (uint8_t)((~chunk) & 0xFFu);
        zbuf[zp++] = (uint8_t)(((~chunk) >> 8) & 0xFFu);

        size_t rem = chunk;
        while (rem > 0) {
            size_t y_top = src_pos / raw_row;
            size_t col   = src_pos % raw_row;
            if (col == 0) {
                zbuf[zp++] = 0x00; /* filter = None */
                s2 = (s2 + s1) % 65521u;
                src_pos++;
                rem--;
            } else {
                size_t avail = raw_row - col;
                size_t take  = (rem < avail) ? rem : avail;
                /* Flip vertical row index from OpenGL bottom-up to PNG top-down */
                const uint8_t* src_row = rgb + (size_t)(h - 1 - (int)y_top) * row_rgb + (col - 1u);
                memcpy(zbuf + zp, src_row, take);
                for (size_t i = 0; i < take; i++) {
                    s1 += src_row[i];
                    if (s1 >= 65521u) s1 -= 65521u;
                    s2 += s1;
                    if (s2 >= 65521u) s2 -= 65521u;
                }
                zp      += take;
                src_pos += take;
                rem     -= take;
            }
        }
    }
    png_write_be32(zbuf + zp, (s2 << 16) | s1);
    zp += 4u;

    int ok = 0;
    FILE* f = fopen(path, "wb");
    if (f) {
        static const uint8_t k_png_sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
        uint8_t ihdr[13];
        png_write_be32(ihdr + 0, (uint32_t)w);
        png_write_be32(ihdr + 4, (uint32_t)h);
        ihdr[8] = 8; ihdr[9] = 2; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
        if (fwrite(k_png_sig, 1, 8, f) == 8 &&
            png_write_chunk(f, "IHDR", ihdr, 13) &&
            png_write_chunk(f, "IDAT", zbuf, (uint32_t)zp) &&
            png_write_chunk(f, "IEND", NULL, 0)) {
            ok = 1;
            printf("[FroggerWin32] Saved native PNG screenshot %dx%d to %s\n", w, h, path);
            fflush(stdout);
        }
        fclose(f);
    }
    free(zbuf);
    free(rgb);
    return ok;
}

static void save_user_screenshot_now(void) {
#ifdef _WIN32
    CreateDirectoryA("screenshot", NULL);
    SYSTEMTIME st;
    GetLocalTime(&st);
    char path[256];
    snprintf(path, sizeof(path), "screenshot/frogger_%04u%02u%02u_%02u%02u%02u_%03u.png",
             (unsigned)st.wYear, (unsigned)st.wMonth, (unsigned)st.wDay,
             (unsigned)st.wHour, (unsigned)st.wMinute, (unsigned)st.wSecond,
             (unsigned)st.wMilliseconds);
#else
    char path[256];
    snprintf(path, sizeof(path), "screenshot/frogger_%llu.png", (unsigned long long)s_frame_num);
#endif
    if (save_gl_screenshot_png(path)) {
        UI_ShowToast("SCREENSHOT SAVED", 2.0);
    } else {
        UI_ShowToast("SCREENSHOT FAILED", 2.0);
    }
}

void FroggerWin32_PreSwapHook(void) {
    UI_RenderFrame();

    if (s_user_screenshot_req) {
        s_user_screenshot_req = 0;
        save_user_screenshot_now();
    }

    int next_frame = (int)(s_frame_num + 1);

    if (s_periodic_ss_every > 0 && s_periodic_ss_dir[0] &&
        next_frame >= s_periodic_ss_start &&
        s_periodic_ss_saved < s_periodic_ss_max &&
        ((next_frame - s_periodic_ss_start) % s_periodic_ss_every) == 0) {
        if (s_periodic_ss_saved == 0) {
            ensure_dir_recursive(s_periodic_ss_dir);
        }
        char ppath[640];
        snprintf(ppath, sizeof(ppath), "%s/frame_%06d.png", s_periodic_ss_dir, next_frame);
        if (save_gl_screenshot_png(ppath)) {
            s_periodic_ss_saved++;
        }
    }
    if (FroggerXA_IsPlaying()) s_qa_bgm_seen = 1;
    if (s_verify_frames > 0 && next_frame > s_verify_warmup && next_frame <= s_verify_warmup + s_verify_frames) {
        double luma = measure_gl_backbuffer_luma();
        s_verify_checked++;
        if (luma < s_verify_min_luma) s_verify_min_luma = luma;
        if (luma > s_verify_max_luma) s_verify_max_luma = luma;
        if (luma < 2.0) {
            s_verify_black++;
            printf("[FroggerWin32] BLACK FRAME DETECTED at frame %d (luma=%.2f)\n", next_frame, luma);
            fflush(stdout);
        }
    }
    int target_cap = 0;
    if (s_verify_frames > 0) target_cap = s_verify_warmup + s_verify_frames;
    else if (g_frogger_cfg.smoke_test_frames > 0) target_cap = g_frogger_cfg.smoke_test_frames;

    if (s_qa_pair_prefix[0] && target_cap >= 2) {
        char pair_path[600];
        if (next_frame == target_cap - 1) {
            snprintf(pair_path, sizeof(pair_path), "%s_f0.bmp", s_qa_pair_prefix);
            save_gl_screenshot_bmp(pair_path);
        } else if (next_frame == target_cap) {
            snprintf(pair_path, sizeof(pair_path), "%s_f1.bmp", s_qa_pair_prefix);
            save_gl_screenshot_bmp(pair_path);
        }
    }
    if (target_cap > 0 && next_frame == target_cap && s_screenshot_path[0]) {
        save_gl_screenshot_bmp(s_screenshot_path);
        s_screenshot_path[0] = '\0';
    }
}

void FroggerWin32_EndFrame(void) {
    /* VSync-aware pre-swap deadline pacing:
       Sleep BEFORE PsyX_EndScene() (SDL_GL_SwapWindow) instead of after, so VSync
       never misses its target VBlank (fixing sub-25 FPS 25 Hz menus and high-refresh
       2:1 sawtooth jitter). When VSync is enabled and target FPS >= display refresh,
       let VSync pace directly with zero artificial sleep. */
    if (!s_perf_freq) {
        s_perf_freq = SDL_GetPerformanceFrequency();
        s_last_tick = SDL_GetPerformanceCounter();
    }
    if (s_qa_duration_ms > 0 && s_qa_start_tick == 0) {
        s_qa_start_tick = SDL_GetPerformanceCounter();
    }

    int pace_hz;
    if (s_interp_active) {
        pace_hz = FroggerWin32_GetRenderFps();
    } else if (!Game_running &&
               g_frogger_cfg.interpolate_frames &&
               FroggerWin32_GetRenderFps() > 25 &&
               FroggerWin32_GetLogicHz() == 25) {
        /* In 25 Hz mode with high-FPS interpolation enabled, pace menus at 30 Hz
           (exact 1:2 on 60 Hz / 1:4 on 120 Hz, matching NTSC retail menu cadence)
           while keeping gameplay logic strictly at 25.000 Hz. */
        pace_hz = 30;
    } else {
        pace_hz = FroggerWin32_GetLogicHz();
    }
    s_interp_active = 0;

    int fast_qa_script = (strcmp(s_qa_script, "playable_hop") == 0);
    int should_pace = (g_frogger_cfg.smoke_test_frames == 0 ||
                       (s_qa_script[0] != '\0' && !fast_qa_script) ||
                       s_qa_duration_ms > 0);
    if (should_pace) {
        int disp_hz = get_window_display_refresh_hz();
        if (g_frogger_cfg.vsync && pace_hz >= disp_hz - 1) {
            /* Display VSync is already at or below our target FPS: do not sleep. */
            s_next_deadline = 0;
            s_last_pace_hz  = pace_hz;
        } else {
            uint64_t target_ticks = (uint64_t)((double)s_perf_freq / (double)pace_hz + 0.5);
            uint64_t now = SDL_GetPerformanceCounter();
            if (s_next_deadline == 0 || s_last_pace_hz != pace_hz ||
                now > s_next_deadline + target_ticks * 2) {
                s_next_deadline = now + target_ticks;
                s_last_pace_hz  = pace_hz;
            }
            /* When VSync is active at a sub-refresh rate (e.g. 25/30 Hz on 60 Hz),
               wake up slightly before the deadline so SwapWindow lands inside the
               intended VBlank window instead of slipping to the next refresh. */
            uint64_t vsync_lead = g_frogger_cfg.vsync
                                ? (uint64_t)((double)s_perf_freq * 0.0015)
                                : 0;
            uint64_t wake_target = (s_next_deadline > vsync_lead)
                                 ? (s_next_deadline - vsync_lead)
                                 : s_next_deadline;
            if (now < wake_target) {
                double rem_sec = (double)(wake_target - now) / (double)s_perf_freq;
                if (rem_sec > 0.002) {
                    SDL_Delay((uint32_t)((rem_sec - 0.0015) * 1000.0));
                }
                while (SDL_GetPerformanceCounter() < wake_target) {
                    /* spin final sub-millisecond for jitter-free pacing */
                }
            }
            s_next_deadline += target_ticks;
        }
    }

    PsyX_EndScene();
    PsyX_UpdateInput();
    UI_MousePoll((!Game_running || UI_HasActiveOverlay() || FroggerArcade_WantsMouseCursor()) ? 1 : 0);
    if (s_qa_script[0]) {
        FroggerWin32_QAScriptStep(s_qa_script, s_frame_num + 1);
    }
    s_last_tick = SDL_GetPerformanceCounter();

    s_frame_num++;
    if (s_qa_duration_ms > 0 && s_qa_start_tick > 0) {
        double elapsed_ms = ((double)(SDL_GetPerformanceCounter() - s_qa_start_tick) * 1000.0) / (double)s_perf_freq;
        if (elapsed_ms >= (double)s_qa_duration_ms) {
            FroggerXA_Shutdown();
            FroggerSnd_Shutdown();
            write_qa_report_json("qa_duration_done", FroggerSnd_GetActiveVoiceCount());
            exit(0);
        }
    }
    if (s_verify_frames > 0 && (int)s_frame_num >= (s_verify_warmup + s_verify_frames)) {
        printf("[FroggerWin32] Consecutive-frame check: checked=%d black_drops=%d min_luma=%.2f max_luma=%.2f\n",
               s_verify_checked, s_verify_black, s_verify_min_luma, s_verify_max_luma);
        fflush(stdout);
        FroggerXA_Shutdown();
        FroggerSnd_Shutdown();
        write_qa_report_json("verify_frames_done", FroggerSnd_GetActiveVoiceCount());
        exit(s_verify_black == 0 ? 0 : 2);
    }
    if (g_frogger_cfg.smoke_test_frames > 0 && (int)s_frame_num >= g_frogger_cfg.smoke_test_frames) {
        if (s_screenshot_path[0]) {
            save_gl_screenshot_bmp(s_screenshot_path);
        }
        printf("[FroggerWin32] Smoke test passed (%llu frames rendered cleanly).\n",
               (unsigned long long)s_frame_num);
        fflush(stdout);
        FroggerXA_Shutdown();
        FroggerSnd_Shutdown();
        write_qa_report_json("smoke_test_done", FroggerSnd_GetActiveVoiceCount());
        exit(0);
    }
}

/* Global runtime hotkeys (F1..F12, Shift/Ctrl+F1..F5 cheats, Ctrl/Shift+F12 or PrintScreen screenshot) */
static void on_debug_key(int nKey, char down) {
    static int s_ss_key_held = 0;
    if (!down) {
        if (nKey == SDL_SCANCODE_PRINTSCREEN || nKey == SDL_SCANCODE_F12)
            s_ss_key_held = 0;
        return;
    }
    if (FroggerInput_IsCapturing()) return;

    SDL_Keymod mods = SDL_GetModState();
    /* Native PNG screenshot hotkey works everywhere (gameplay, menus, Controls UI, Lobby, Network Mode) */
    if (nKey == SDL_SCANCODE_PRINTSCREEN ||
        ((mods & (KMOD_CTRL | KMOD_SHIFT)) && nKey == SDL_SCANCODE_F12)) {
        if (!s_ss_key_held) {
            s_ss_key_held = 1;
            s_user_screenshot_req = 1;
        }
        return;
    }

    if (FroggerControlsUI_IsActive() || FroggerNetLobbyUI_IsActive() ||
        FroggerMenuUI_IsCustomizerActive() || FroggerArcade_IsTextEntryActive()) return;

    int net_active = FroggerNet_IsActive();
    int arcade_active = FroggerArcade_IsActive();
    char toast[128];

    /* Authentic 1997 Windows PC retail pause-screen keyboard cheat phrases
     * (verified against frogger-pc-decomp/u42f060.c:567-671 GameCheatModeCheck_42fda0). */
    if (!net_active && !arcade_active && !(mods & (KMOD_CTRL | KMOD_ALT)) &&
        FroggerWin32_GetQAPauseMode() != 0) {
        char ch = 0;
        if (nKey >= SDL_SCANCODE_A && nKey <= SDL_SCANCODE_Z) {
            ch = (char)('A' + (nKey - SDL_SCANCODE_A));
        } else if (nKey == SDL_SCANCODE_SPACE) {
            ch = ' ';
        }
        if (ch != 0) {
            static char s_pc_cheat_buf[40] = { 0 };
            static int  s_pc_cheat_len = 0;
            if (s_pc_cheat_len >= (int)sizeof(s_pc_cheat_buf) - 1) {
                memmove(s_pc_cheat_buf, s_pc_cheat_buf + 1, sizeof(s_pc_cheat_buf) - 2);
                s_pc_cheat_len = (int)sizeof(s_pc_cheat_buf) - 2;
            }
            s_pc_cheat_buf[s_pc_cheat_len++] = ch;
            s_pc_cheat_buf[s_pc_cheat_len]   = '\0';
            static const struct { const char* phrase; int id; const char* msg; } k_pc_cheats[4] = {
                { "NO MORE ROAD SPLATS",              1, "CHEAT: INFINITE LIVES" },
                { "SHOW ME MORE ZONES PLEASE",        2, "CHEAT: ALL ZONES UNLOCKED" },
                { "WAY TOO HARD FOR THE LIKES OF ME", 3, "CHEAT: ALL LEVELS UNLOCKED" },
                { "NO MORE TIMEOUT DEATHS PLEASE",    4, "CHEAT: INFINITE TIME TOGGLED" },
            };
            for (int ci = 0; ci < 4; ci++) {
                int plen = (int)strlen(k_pc_cheats[ci].phrase);
                if (s_pc_cheat_len >= plen &&
                    strcmp(s_pc_cheat_buf + (s_pc_cheat_len - plen), k_pc_cheats[ci].phrase) == 0) {
                    FroggerWin32_TriggerCheat(k_pc_cheats[ci].id);
                    UI_ShowToast(k_pc_cheats[ci].msg, 2.2);
                    s_pc_cheat_len = 0;
                    s_pc_cheat_buf[0] = '\0';
                    break;
                }
            }
        }
    }
    if (mods & (KMOD_SHIFT | KMOD_CTRL)) {
        if (net_active || arcade_active) {
            UI_ShowToast(net_active ? "CHEATS DISABLED IN NETWORK MATCH" : "CHEATS DISABLED IN ARCADE MODE", 1.8);
            return;
        }
        switch (nKey) {
            case SDL_SCANCODE_F1: FroggerWin32_TriggerCheat(1); UI_ShowToast("CHEAT: INFINITE LIVES", 2.0); return;
            case SDL_SCANCODE_F2: FroggerWin32_TriggerCheat(2); UI_ShowToast("CHEAT: ALL ZONES UNLOCKED", 2.0); return;
            case SDL_SCANCODE_F3: FroggerWin32_TriggerCheat(3); UI_ShowToast("CHEAT: ALL LEVELS UNLOCKED", 2.0); return;
            case SDL_SCANCODE_F4: FroggerWin32_TriggerCheat(4); UI_ShowToast("CHEAT: FREEZE TIMER TOGGLED", 2.0); return;
            case SDL_SCANCODE_F5: FroggerWin32_TriggerCheat(5); UI_ShowToast("CHEAT: INVINCIBILITY TOGGLED", 2.0); return;
            case SDL_SCANCODE_F6: {
                extern void FroggerWin32_ToggleGridOverlay(void);
                extern int  FroggerWin32_IsGridOverlayEnabled(void);
                FroggerWin32_ToggleGridOverlay();
                UI_ShowToast(FroggerWin32_IsGridOverlayEnabled()
                             ? "WALKABLE TILE OVERLAY: ON"
                             : "WALKABLE TILE OVERLAY: OFF", 2.0);
                return;
            }
            default: break;
        }
    }
    switch (nKey) {
        case SDL_SCANCODE_F1:
            g_frogger_cfg.debug_overlay = !g_frogger_cfg.debug_overlay;
            s_persisted_cfg.debug_overlay = g_frogger_cfg.debug_overlay;
            printf("[Frogger] Debug overlay: %s\n", g_frogger_cfg.debug_overlay ? "ON" : "OFF");
            snprintf(toast, sizeof(toast), "%s: %s",
                     net_active ? "NET TELEMETRY" : "DEBUG OVERLAY",
                     g_frogger_cfg.debug_overlay ? "ON" : "OFF");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F2:
            g_frogger_cfg.wireframe_mode = !g_frogger_cfg.wireframe_mode;
            g_dbg_wireframeMode = g_frogger_cfg.wireframe_mode;
            printf("[Frogger] Wireframe: %s\n", g_frogger_cfg.wireframe_mode ? "ON" : "OFF");
            snprintf(toast, sizeof(toast), "WIREFRAME: %s", g_frogger_cfg.wireframe_mode ? "ON" : "OFF");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F3:
            if (net_active || arcade_active) {
                UI_ShowToast(net_active ? "DISABLED IN NETWORK MATCH" : "CHEATS DISABLED IN ARCADE MODE", 1.8);
                break;
            }
            Cheat_time_toggle = Cheat_time_toggle ? 0 : 0xFFFFFFFFu;
            Cheat_collision_toggle = Cheat_collision_toggle ? 0 : 0xFFFFFFFFu;
            printf("[Frogger] Debug Cheats (Timer Freeze + No-Collision): %s\n",
                   Cheat_time_toggle ? "ON" : "OFF");
            snprintf(toast, sizeof(toast), "DEBUG CHEATS: %s", Cheat_time_toggle ? "ON" : "OFF");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F4:
            if (net_active) { UI_ShowToast("LOGIC RATE LOCKED IN NETWORK MATCH", 1.8); break; }
            g_frogger_cfg.logic_hz = (g_frogger_cfg.logic_hz == 30) ? 25 : 30;
            s_persisted_cfg.logic_hz = g_frogger_cfg.logic_hz;
            if (!g_frogger_cfg.interpolate_frames) {
                g_frogger_cfg.target_render_fps = g_frogger_cfg.logic_hz;
                s_persisted_cfg.target_render_fps = g_frogger_cfg.logic_hz;
            }
            FroggerWin32_ResetInterpolation();
            printf("[Frogger] Logic tick rate: %d Hz (%s)\n",
                   g_frogger_cfg.logic_hz, g_frogger_cfg.logic_hz == 25 ? "PAL/PC/JP" : "NA PS1");
            snprintf(toast, sizeof(toast), "LOGIC RATE: %d HZ (%s)",
                     g_frogger_cfg.logic_hz, g_frogger_cfg.logic_hz == 25 ? "PAL/PC" : "NA PS1");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F5:
            g_frogger_cfg.bilinear_filter = !g_frogger_cfg.bilinear_filter;
            s_persisted_cfg.bilinear_filter = g_frogger_cfg.bilinear_filter;
            g_cfg_bilinearFiltering = g_frogger_cfg.bilinear_filter;
            printf("[Frogger] Texture filtering: %s\n", g_frogger_cfg.bilinear_filter ? "Bilinear" : "Sharp PS1");
            snprintf(toast, sizeof(toast), "FILTER: %s", g_frogger_cfg.bilinear_filter ? "BILINEAR" : "SHARP PS1");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F6: {
            if (net_active || arcade_active) {
                UI_ShowToast(net_active ? "CAMERA ZOOM LOCKED IN NETWORK MATCH" : "CAMERA LOCKED IN ARCADE MODE", 1.8);
                break;
            }
            float step = (g_frogger_cfg.camera_distance_scale > 1.801f) ? 0.10f : 0.05f;
            g_frogger_cfg.camera_distance_scale -= step;
            if (g_frogger_cfg.camera_distance_scale < 0.80f) g_frogger_cfg.camera_distance_scale = 0.80f;
            g_frogger_cfg.camera_distance_scale = floorf(g_frogger_cfg.camera_distance_scale * 20.0f + 0.5f) * 0.05f;
            s_persisted_cfg.camera_distance_scale = g_frogger_cfg.camera_distance_scale;
            printf("[Frogger] Camera distance scale: %.2fx\n", g_frogger_cfg.camera_distance_scale);
            snprintf(toast, sizeof(toast), "CAMERA ZOOM: %.2fX", g_frogger_cfg.camera_distance_scale);
            UI_ShowToast(toast, 2.0);
            break;
        }
        case SDL_SCANCODE_F7: {
            if (net_active || arcade_active) {
                UI_ShowToast(net_active ? "CAMERA ZOOM LOCKED IN NETWORK MATCH" : "CAMERA LOCKED IN ARCADE MODE", 1.8);
                break;
            }
            float cur = g_frogger_cfg.camera_distance_scale;
            if (cur < 3.50f) {
                float step = (cur >= 1.799f) ? 0.10f : 0.05f;
                cur += step;
                if (cur > 3.50f) cur = 3.50f;
                g_frogger_cfg.camera_distance_scale = floorf(cur * 20.0f + 0.5f) * 0.05f;
                s_persisted_cfg.camera_distance_scale = g_frogger_cfg.camera_distance_scale;
            }
            printf("[Frogger] Camera distance scale: %.2fx\n", g_frogger_cfg.camera_distance_scale);
            snprintf(toast, sizeof(toast), "CAMERA ZOOM: %.2fX", g_frogger_cfg.camera_distance_scale);
            UI_ShowToast(toast, 2.0);
            break;
        }
        case SDL_SCANCODE_F8:
            g_frogger_cfg.widescreen = !g_frogger_cfg.widescreen;
            s_persisted_cfg.widescreen = g_frogger_cfg.widescreen;
            printf("[Frogger] Aspect mode: %s\n", g_frogger_cfg.widescreen ? "Widescreen Hor+" : "Classic 4:3");
            snprintf(toast, sizeof(toast), "ASPECT: %s", g_frogger_cfg.widescreen ? "16:9 HOR+" : "CLASSIC 4:3");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F9:
            if (net_active) { UI_ShowToast("DISABLED IN NETWORK MATCH", 1.8); break; }
            g_frogger_cfg.content_mode = !g_frogger_cfg.content_mode;
            s_persisted_cfg.content_mode = g_frogger_cfg.content_mode;
            printf("[Frogger] Content mode: %s (applies on next level select/load)\n",
                   g_frogger_cfg.content_mode ? "Restored Content" : "Vanilla / Purist");
            save_persisted_config_if_allowed();
            snprintf(toast, sizeof(toast), "CONTENT MODE: %s", g_frogger_cfg.content_mode ? "RESTORED" : "VANILLA");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F10:
            if (net_active) { UI_ShowToast("DISABLED IN NETWORK MATCH", 1.8); break; }
            g_frogger_cfg.starting_lives = (g_frogger_cfg.starting_lives == 3) ? 5 :
                                           (g_frogger_cfg.starting_lives == 5) ? 7 : 3;
            s_persisted_cfg.starting_lives = g_frogger_cfg.starting_lives;
            printf("[Frogger] Starting lives (JP QOL): %d\n", g_frogger_cfg.starting_lives);
            save_persisted_config_if_allowed();
            snprintf(toast, sizeof(toast), "STARTING LIVES: %d", g_frogger_cfg.starting_lives);
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F11:
            if (net_active) { UI_ShowToast("DISABLED IN NETWORK MATCH", 1.8); break; }
            g_frogger_cfg.difficulty = (g_frogger_cfg.difficulty + 1) % 3;
            s_persisted_cfg.difficulty = g_frogger_cfg.difficulty;
            printf("[Frogger] Difficulty: %s\n",
                   g_frogger_cfg.difficulty == 0 ? "Easy (No Timeout Deaths)" :
                   g_frogger_cfg.difficulty == 1 ? "Normal" : "Hard");
            save_persisted_config_if_allowed();
            snprintf(toast, sizeof(toast), "DIFFICULTY: %s",
                     g_frogger_cfg.difficulty == 0 ? "EASY" :
                     g_frogger_cfg.difficulty == 1 ? "NORMAL" : "HARD");
            UI_ShowToast(toast, 2.0);
            break;
        case SDL_SCANCODE_F12:
            if (net_active) { UI_ShowToast("DISABLED IN NETWORK MATCH", 1.8); break; }
            if (Game_flags & (1u << 8)) {
                UI_ShowToast("UNPAUSE TO QUICK-SAVE", 1.8);
                break;
            }
            FroggerWin32_AutoSave();
            FroggerWin32_SaveConfig();
            printf("[Frogger] Saved native progress & %s.\n", s_ini_path);
            UI_ShowToast("PROGRESS & CONFIG SAVED", 2.0);
            break;
        default:
            break;
    }
    fflush(stdout);
}

static void setup_default_controls(void) {
    g_psyx_external_input_override = 1;
    g_dbg_gameDebugKeys = on_debug_key;
}

int main(int argc, char** argv) {
    FroggerWin32_InstallCrashHandler();

    /* If launched from build/, switch working directory to repo root so frogger.ini & relative paths stay clean */
    {
        FILE* fi = fopen("frogger.ini", "r");
        if (fi) {
            fclose(fi);
            strcpy(s_ini_path, "frogger.ini");
        } else {
            fi = fopen("../frogger.ini", "r");
            if (fi) {
                fclose(fi);
#ifdef _WIN32
                if (SetCurrentDirectoryA("..")) {
                    strcpy(s_ini_path, "frogger.ini");
                } else {
                    strcpy(s_ini_path, "../frogger.ini");
                }
#else
                strcpy(s_ini_path, "../frogger.ini");
#endif
            }
        }
    }
    /* Allow --ini <path>, --multi-instance, and --frog-slot <0..3> before loading config */
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--ini") == 0 && i + 1 < argc) {
            strncpy(s_ini_path, argv[++i], sizeof(s_ini_path) - 1);
            s_ini_path[sizeof(s_ini_path) - 1] = '\0';
            s_cli_ini_override = 1;
        } else if (strcmp(argv[i], "--multi-instance") == 0) {
            s_cli_multi_instance = 1;
        } else if (strcmp(argv[i], "--frog-slot") == 0 && i + 1 < argc) {
            int slot = atoi(argv[++i]);
            if (slot < 0) slot = 0;
            if (slot > 3) slot = 3;
            s_cli_frog_slot = slot;
        }
    }
    if (s_cli_multi_instance) {
        FILE* f_chk = fopen(s_ini_path, "r");
        if (f_chk) {
            fclose(f_chk);
            FroggerConfig_Load(s_ini_path);
        } else {
            FroggerConfig_SetDefaults();
        }
    } else {
        FroggerConfig_Load(s_ini_path);
    }
    s_persisted_cfg = g_frogger_cfg;

    int cli_host_req = 0;
    int cli_host_port = g_frogger_cfg.net_port;
    int cli_expected_players = 2;
    int cli_auto_start = 0;
    int cli_join_req = 0;
    char cli_join_ip[64] = "127.0.0.1";
    int cli_join_port = g_frogger_cfg.net_port;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--ini") == 0 && i + 1 < argc) {
            i++; /* already handled */
        } else if (strcmp(argv[i], "--smoke-test") == 0 && i + 1 < argc) {
            g_frogger_cfg.smoke_test_frames = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--25hz") == 0) {
            g_frogger_cfg.logic_hz = 25;
        } else if (strcmp(argv[i], "--30hz") == 0) {
            g_frogger_cfg.logic_hz = 30;
        } else if (strcmp(argv[i], "--vanilla") == 0) {
            g_frogger_cfg.content_mode = FROGGER_CONTENT_VANILLA;
        } else if (strcmp(argv[i], "--restored") == 0) {
            g_frogger_cfg.content_mode = FROGGER_CONTENT_RESTORED;
        } else if (strcmp(argv[i], "--museum") == 0) {
            extern void FroggerWin32_RequestStartMuseumTab(int tab);
            int tab = 0;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '3' && argv[i + 1][1] == '\0') {
                tab = atoi(argv[++i]);
            }
            FroggerWin32_RequestStartMuseumTab(tab);
        } else if (strcmp(argv[i], "--4x3") == 0) {
            g_frogger_cfg.widescreen = 0;
        } else if (strcmp(argv[i], "--widescreen") == 0) {
            g_frogger_cfg.widescreen = 1;
        } else if (strcmp(argv[i], "--map") == 0 && i + 1 < argc) {
            g_frogger_cfg.boot_map_id = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--disc") == 0 && i + 1 < argc) {
            strncpy(g_frogger_cfg.disc_image, argv[++i], sizeof(g_frogger_cfg.disc_image) - 1);
            g_frogger_cfg.disc_image[sizeof(g_frogger_cfg.disc_image) - 1] = '\0';
            s_cli_disc_override = 1;
        } else if (strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
            strncpy(s_screenshot_path, argv[++i], sizeof(s_screenshot_path) - 1);
            s_screenshot_path[sizeof(s_screenshot_path) - 1] = '\0';
        } else if (strcmp(argv[i], "--screenshot-dir") == 0 && i + 1 < argc) {
            strncpy(s_periodic_ss_dir, argv[++i], sizeof(s_periodic_ss_dir) - 1);
            s_periodic_ss_dir[sizeof(s_periodic_ss_dir) - 1] = '\0';
        } else if (strcmp(argv[i], "--screenshot-every") == 0 && i + 1 < argc) {
            s_periodic_ss_every = atoi(argv[++i]);
            if (s_periodic_ss_every < 0) s_periodic_ss_every = 0;
        } else if (strcmp(argv[i], "--screenshot-start") == 0 && i + 1 < argc) {
            s_periodic_ss_start = atoi(argv[++i]);
            if (s_periodic_ss_start < 1) s_periodic_ss_start = 1;
        } else if (strcmp(argv[i], "--screenshot-max") == 0 && i + 1 < argc) {
            s_periodic_ss_max = atoi(argv[++i]);
            if (s_periodic_ss_max < 1) s_periodic_ss_max = 1;
        } else if (strcmp(argv[i], "--pgxp-texcorr") == 0 && i + 1 < argc) {
            g_frogger_cfg.pgxp_texcorr = atoi(argv[++i]) ? 1 : 0;
        } else if (strcmp(argv[i], "--debug-overlay") == 0) {
            g_frogger_cfg.debug_overlay = 1;
        } else if (strcmp(argv[i], "--level-select") == 0) {
            g_frogger_cfg.boot_map_id = -2;
        } else if (strcmp(argv[i], "--boot-arcade") == 0) {
            FroggerArcade_SetBootFlag(1);
        } else if (strcmp(argv[i], "--boot-arcade-stage") == 0 && i + 1 < argc) {
            FroggerArcade_SetBootFlag(1);
            FroggerArcade_SetBootStage(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--verify-frames") == 0 && i + 1 < argc) {
            s_verify_frames = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--interp") == 0 && i + 1 < argc) {
            g_frogger_cfg.interpolate_frames = atoi(argv[++i]) ? 1 : 0;
            if (g_frogger_cfg.interpolate_frames && g_frogger_cfg.target_render_fps <= g_frogger_cfg.logic_hz) {
                g_frogger_cfg.target_render_fps = 60;
            }
        } else if (strcmp(argv[i], "--qa-pair-diff") == 0 && i + 1 < argc) {
            strncpy(s_qa_pair_prefix, argv[++i], sizeof(s_qa_pair_prefix) - 1);
            s_qa_pair_prefix[sizeof(s_qa_pair_prefix) - 1] = '\0';
        } else if (strcmp(argv[i], "--qa-report") == 0 && i + 1 < argc) {
            strncpy(s_qa_report_path, argv[++i], sizeof(s_qa_report_path) - 1);
            s_qa_report_path[sizeof(s_qa_report_path) - 1] = '\0';
        } else if (strcmp(argv[i], "--qa-duration-ms") == 0 && i + 1 < argc) {
            s_qa_duration_ms = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--qa-script") == 0 && i + 1 < argc) {
            strncpy(s_qa_script, argv[++i], sizeof(s_qa_script) - 1);
            s_qa_script[sizeof(s_qa_script) - 1] = '\0';
        } else if (strcmp(argv[i], "--size") == 0 && i + 2 < argc) {
            g_frogger_cfg.window_width  = atoi(argv[++i]);
            g_frogger_cfg.window_height = atoi(argv[++i]);
            s_cli_size_override = 1;
        } else if (strcmp(argv[i], "--pos") == 0 && i + 2 < argc) {
            s_cli_pos_x   = atoi(argv[++i]);
            s_cli_pos_y   = atoi(argv[++i]);
            s_cli_has_pos = 1;
        } else if (strcmp(argv[i], "--monitor") == 0 && i + 1 < argc) {
            g_frogger_cfg.display_monitor = atoi(argv[++i]);
            s_cli_disp_override = 1;
        } else if (strcmp(argv[i], "--windowed") == 0) {
            g_frogger_cfg.fullscreen = 0;
            s_cli_disp_override = 1;
        } else if (strcmp(argv[i], "--borderless") == 0) {
            g_frogger_cfg.fullscreen = 1;
            s_cli_disp_override = 1;
        } else if (strcmp(argv[i], "--fullscreen") == 0) {
            g_frogger_cfg.fullscreen = 2;
            s_cli_disp_override = 1;
        } else if (strcmp(argv[i], "--pad") == 0 && i + 1 < argc) {
            FroggerInput_SetForcedPad(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--mute-bgm") == 0) {
            s_cli_mute_bgm = 1;
        } else if (strcmp(argv[i], "--multi-instance") == 0) {
            s_cli_multi_instance = 1;
        } else if (strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
            strncpy(g_frogger_cfg.net_player_name, argv[++i], sizeof(g_frogger_cfg.net_player_name) - 1);
            g_frogger_cfg.net_player_name[sizeof(g_frogger_cfg.net_player_name) - 1] = '\0';
        } else if (strcmp(argv[i], "--players") == 0 && i + 1 < argc) {
            cli_expected_players = atoi(argv[++i]);
            if (cli_expected_players >= 1 && cli_expected_players <= 4) {
                s_cli_boot_players = cli_expected_players;
            }
        } else if (strcmp(argv[i], "--auto-start") == 0) {
            cli_auto_start = 1;
        } else if (strcmp(argv[i], "--host") == 0) {
            cli_host_req = 1;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9') {
                cli_host_port = atoi(argv[++i]);
            }
        } else if (strcmp(argv[i], "--join") == 0 && i + 1 < argc) {
            cli_join_req = 1;
            const char* arg = argv[++i];
            const char* colon = strchr(arg, ':');
            if (colon) {
                size_t ilen = (size_t)(colon - arg);
                if (ilen >= sizeof(cli_join_ip)) ilen = sizeof(cli_join_ip) - 1;
                memcpy(cli_join_ip, arg, ilen);
                cli_join_ip[ilen] = '\0';
                cli_join_port = atoi(colon + 1);
            } else {
                strncpy(cli_join_ip, arg, sizeof(cli_join_ip) - 1);
                cli_join_ip[sizeof(cli_join_ip) - 1] = '\0';
                cli_join_port = g_frogger_cfg.net_port;
            }
        } else if (strcmp(argv[i], "--bilinear") == 0 && i + 1 < argc) {
            g_frogger_cfg.bilinear_filter = atoi(argv[++i]) ? 1 : 0;
        } else if (strcmp(argv[i], "--msaa") == 0 && i + 1 < argc) {
            g_frogger_cfg.msaa_samples = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--water-fx") == 0 && i + 1 < argc) {
            g_frogger_cfg.water_reflections = atoi(argv[++i]) ? 1 : 0;
        } else if (strcmp(argv[i], "--lights") == 0 && i + 1 < argc) {
            g_frogger_cfg.dynamic_lights = atoi(argv[++i]) ? 1 : 0;
        } else if (strcmp(argv[i], "--bloom") == 0 && i + 1 < argc) {
            g_frogger_cfg.bloom = atoi(argv[++i]) ? 1 : 0;
        } else if (strcmp(argv[i], "--shadows") == 0 && i + 1 < argc) {
            g_frogger_cfg.soft_shadows = atoi(argv[++i]) ? 1 : 0;
        } else if (strcmp(argv[i], "--hd-textures") == 0 && i + 1 < argc) {
            g_frogger_cfg.hd_textures = atoi(argv[++i]) ? 1 : 0;
        } else if (strcmp(argv[i], "--enhanced") == 0) {
            g_frogger_cfg.msaa_samples      = 4;
            g_frogger_cfg.water_reflections = 1;
            g_frogger_cfg.dynamic_lights    = 1;
            g_frogger_cfg.bloom             = 1;
            g_frogger_cfg.soft_shadows      = 1;
            g_frogger_cfg.hd_textures       = 1;
        } else if (strcmp(argv[i], "--frog-slot") == 0 && i + 1 < argc) {
            i++; /* already handled in pre-pass */
        } else if (strcmp(argv[i], "--frog-rgb") == 0 && i + 1 < argc) {
            int rr = 64, gg = 200, bb = 48;
            if (sscanf(argv[++i], "%d,%d,%d", &rr, &gg, &bb) == 3) {
                if (rr < 0) rr = 0;
                if (rr > 255) rr = 255;
                if (gg < 0) gg = 0;
                if (gg > 255) gg = 255;
                if (bb < 0) bb = 0;
                if (bb > 255) bb = 255;
                FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cli_frog_slot];
                fc->rgb_enabled |= FROG_CUSTOM_FLAG_PRIMARY_RGB;
                fc->r = (uint8_t)rr;
                fc->g = (uint8_t)gg;
                fc->b = (uint8_t)bb;
            }
        } else if (strcmp(argv[i], "--frog-stripe") == 0 && i + 1 < argc) {
            int rr = 255, gg = 96, bb = 0;
            if (sscanf(argv[++i], "%d,%d,%d", &rr, &gg, &bb) == 3) {
                if (rr < 0) rr = 0;
                if (rr > 255) rr = 255;
                if (gg < 0) gg = 0;
                if (gg > 255) gg = 255;
                if (bb < 0) bb = 0;
                if (bb > 255) bb = 255;
                FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cli_frog_slot];
                fc->rgb_enabled |= FROG_CUSTOM_FLAG_STRIPE_RGB;
                fc->stripe_r = (uint8_t)rr;
                fc->stripe_g = (uint8_t)gg;
                fc->stripe_b = (uint8_t)bb;
            }
        } else if (strcmp(argv[i], "--frog-feet") == 0 && i + 1 < argc) {
            int rr = 200, gg = 164, bb = 94;
            if (sscanf(argv[++i], "%d,%d,%d", &rr, &gg, &bb) == 3) {
                if (rr < 0) rr = 0;
                if (rr > 255) rr = 255;
                if (gg < 0) gg = 0;
                if (gg > 255) gg = 255;
                if (bb < 0) bb = 0;
                if (bb > 255) bb = 255;
                FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cli_frog_slot];
                fc->rgb_enabled |= FROG_CUSTOM_FLAG_FEET_RGB;
                fc->feet_r = (uint8_t)rr;
                fc->feet_g = (uint8_t)gg;
                fc->feet_b = (uint8_t)bb;
            }
        } else if (strcmp(argv[i], "--export-models") == 0) {
            s_export_models = 1;
        } else if (strcmp(argv[i], "--frog-model") == 0 && i + 1 < argc) {
            int m = atoi(argv[++i]);
            if (m < 0 || m >= FROG_CUSTOM_NUM_BUILTINS || FrogCustom_IsBuiltInHidden(m)) m = 0;
            FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cli_frog_slot];
            fc->model_id    = (uint8_t)m;
            fc->mod_name[0] = '\0';
        } else if (strcmp(argv[i], "--frog-mod") == 0 && i + 1 < argc) {
            FroggerFrogCustomCfg* fc = &g_frogger_cfg.frog_custom[s_cli_frog_slot];
            FrogCustom_SanitizeModName(argv[++i], fc->mod_name);
            if (fc->mod_name[0] != '\0') {
                fc->model_id = 0xFFu;
            }
        } else if (strcmp(argv[i], "--pc-disc") == 0 && i + 1 < argc) {
            strncpy(g_frogger_cfg.pc_disc_image, argv[++i], sizeof(g_frogger_cfg.pc_disc_image) - 1);
            g_frogger_cfg.pc_disc_image[sizeof(g_frogger_cfg.pc_disc_image) - 1] = '\0';
            s_cli_pc_disc_override = 1;
        } else if (strcmp(argv[i], "--visual-style") == 0 && i + 1 < argc) {
            const char* vs = argv[++i];
            if (_stricmp(vs, "pc") == 0 || strcmp(vs, "1") == 0) g_frogger_cfg.visual_style = 1;
            else g_frogger_cfg.visual_style = 0;
        } else if (strcmp(argv[i], "--pc-color") == 0 && i + 1 < argc) {
            int bits = atoi(argv[++i]);
            g_frogger_cfg.pc_true_color = (bits == 16) ? 0 : 1;
        } else if (strcmp(argv[i], "--save") == 0 && i + 1 < argc) {
            strncpy(g_frogger_cfg.save_file, argv[++i], sizeof(g_frogger_cfg.save_file) - 1);
            g_frogger_cfg.save_file[sizeof(g_frogger_cfg.save_file) - 1] = '\0';
        } else if (strcmp(argv[i], "--test-fmv") == 0 && i + 3 < argc) {
            extern int FroggerFMV_DumpFrameBMP(const char* filename, int target_frame, const char* out_bmp_path);
            const char* fmv_name = argv[++i];
            int fmv_frame = atoi(argv[++i]);
            const char* out_bmp = argv[++i];
            return FroggerFMV_DumpFrameBMP(fmv_name, fmv_frame, out_bmp);
        }
    }

    /* RecompLauncher Big Picture mode: auto-launch in Borderless Fullscreen unless CLI overrode */
    if (!s_cli_disp_override && !FroggerWin32_IsAutomatedQA()) {
        const char* rl_mode = getenv("RECOMPLAUNCHER_MODE");
        if (rl_mode && strcmp(rl_mode, "bigpicture") == 0) {
            g_frogger_cfg.fullscreen = 1;
        }
    }

    if (cli_host_req) {
        FroggerNet_ConfigureCliHost(cli_host_port, cli_expected_players, cli_auto_start);
    } else if (cli_join_req) {
        FroggerNet_ConfigureCliJoin(cli_join_ip, cli_join_port);
    }

    /* Verify user-supplied Frogger (1997) PS1 disc image exists & is valid */
    {
        int disc_ok = 0;
        FILE* ftest = fopen(g_frogger_cfg.disc_image, "rb");
        if (!ftest) {
            /* Strip accidental leading "../" from older saved configs */
            if (strncmp(g_frogger_cfg.disc_image, "../", 3) == 0) {
                const char* stripped = g_frogger_cfg.disc_image + 3;
                ftest = fopen(stripped, "rb");
                if (ftest) {
                    memmove(g_frogger_cfg.disc_image, stripped, strlen(stripped) + 1);
                    if (strncmp(g_frogger_cfg.ost_dir, "../", 3) == 0)
                        memmove(g_frogger_cfg.ost_dir, g_frogger_cfg.ost_dir + 3, strlen(g_frogger_cfg.ost_dir + 3) + 1);
                    if (strncmp(g_frogger_cfg.mods_dir, "../", 3) == 0)
                        memmove(g_frogger_cfg.mods_dir, g_frogger_cfg.mods_dir + 3, strlen(g_frogger_cfg.mods_dir + 3) + 1);
                    if (strncmp(g_frogger_cfg.save_file, "../", 3) == 0)
                        memmove(g_frogger_cfg.save_file, g_frogger_cfg.save_file + 3, strlen(g_frogger_cfg.save_file + 3) + 1);
                }
            }
        }

        /* Validate either PS1 Mode2/2352 (CD001 + PLAYSTATION + FROGPSX)
         * or PC retail disc (Mode2/2352, Mode1/2352, or ISO/2048 with FROGGER/FROGPSX.MWD + FROGGER/FROGGER.EXE). */
        int check_attempts = 0;
        while (check_attempts < 2) {
            check_attempts++;
            if (ftest) {
                int is_pc = 0, sec_sz = 2352, data_off = 24;
                int valid = 0;
                if (_fseeki64(ftest, 0, SEEK_END) == 0) {
                    int64_t fsz = _ftelli64(ftest);
                    uint8_t pvd[2048];
                    /* 1. Check PS1 Mode2/2352 */
                    if (mwi_read_sector_ex(ftest, fsz, 2352, 24, 16, pvd) &&
                        memcmp(pvd, "\x01""CD001", 6) == 0 &&
                        memcmp(pvd + 8, "PLAYSTATION", 11) == 0) {
                        if (_fseeki64(ftest, 0, SEEK_SET) == 0) {
                            unsigned char* buf = (unsigned char*)malloc(131072);
                            if (buf) {
                                size_t n = fread(buf, 1, 131072, ftest);
                                for (size_t k = 0; k + 7 <= n; k++) {
                                    if (memcmp(buf + k, "FROGPSX", 7) == 0) {
                                        valid = 1;
                                        is_pc = 0;
                                        sec_sz = 2352;
                                        data_off = 24;
                                        break;
                                    }
                                }
                                free(buf);
                            }
                        }
                    }
                    /* 2. Check PC retail disc (Mode2/2352, ISO/2048, or Mode1/2352) */
                    if (!valid) {
                        static const int k_layouts[3][2] = {
                            { 2352, 24 },
                            { 2048,  0 },
                            { 2352, 16 }
                        };
                        for (int li = 0; li < 3 && !valid; li++) {
                            int l_sz  = k_layouts[li][0];
                            int l_off = k_layouts[li][1];
                            if (mwi_read_sector_ex(ftest, fsz, l_sz, l_off, 16, pvd) &&
                                memcmp(pvd, "\x01""CD001", 6) == 0) {
                                uint32_t rlba = mwi_u32le(pvd + 156 + 2);
                                uint32_t rsz  = mwi_u32le(pvd + 156 + 10);
                                uint32_t flba = 0, fsz_dir = 0, dummy_lba = 0, dummy_sz = 0;
                                int is_dir = 0;
                                if (iso_find_entry_ex(ftest, fsz, l_sz, l_off, rlba, rsz, "FROGGER", &flba, &fsz_dir, &is_dir) && is_dir &&
                                    iso_find_entry_ex(ftest, fsz, l_sz, l_off, flba, fsz_dir, "FROGPSX.MWD", &dummy_lba, &dummy_sz, &is_dir) && !is_dir &&
                                    iso_find_entry_ex(ftest, fsz, l_sz, l_off, flba, fsz_dir, "FROGGER.EXE", &dummy_lba, &dummy_sz, &is_dir) && !is_dir) {
                                    valid = 1;
                                    is_pc = 1;
                                    sec_sz = l_sz;
                                    data_off = l_off;
                                }
                            }
                        }
                    }
                }
                fclose(ftest);
                ftest = NULL;
                if (valid) {
                    s_is_pc_disc    = is_pc;
                    s_disc_sec_sz   = sec_sz;
                    s_disc_data_off = data_off;
                    disc_ok = 1;
                    break;
                }
            }

            if (check_attempts >= 2 || FroggerWin32_IsAutomatedTestMode()) {
                break;
            }

#ifdef _WIN32
            {
                int resp = MessageBoxA(
                    NULL,
                    "Frogger (1997) Native Recomp requires your own legally owned Frogger (1997) disc image\n"
                    "(PlayStation 1 Mode2/2352 .bin OR Windows PC retail .bin/.iso) to launch.\n\n"
                    "No copyrighted game assets are included with this release.\n"
                    "Click OK to browse for your Frogger (1997) disc image.",
                    "Frogger (1997) - Select Disc Image (PS1 or PC)",
                    MB_OKCANCEL | MB_ICONINFORMATION
                );
                if (resp != IDOK) {
                    break;
                }
                char picked[512] = { 0 };
                OPENFILENAMEA ofn;
                memset(&ofn, 0, sizeof(ofn));
                ofn.lStructSize = sizeof(ofn);
                ofn.lpstrFilter = "Frogger Disc Images (*.bin;*.iso)\0*.bin;*.iso\0All Files (*.*)\0*.*\0";
                ofn.lpstrFile   = picked;
                ofn.nMaxFile    = sizeof(picked);
                ofn.lpstrTitle  = "Select Frogger (1997) Disc Image (PS1 .bin or PC .bin/.iso)";
                ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                if (!GetOpenFileNameA(&ofn) || !picked[0]) {
                    break;
                }
                /* Normalize backslashes to forward slashes for clean frogger.ini storage */
                for (char* p = picked; *p; p++) {
                    if (*p == '\\') *p = '/';
                }
                strncpy(g_frogger_cfg.disc_image, picked, sizeof(g_frogger_cfg.disc_image) - 1);
                g_frogger_cfg.disc_image[sizeof(g_frogger_cfg.disc_image) - 1] = '\0';
                ftest = fopen(g_frogger_cfg.disc_image, "rb");
            }
#else
            break;
#endif
        }

        if (!disc_ok) {
            fprintf(stderr,
                    "[FroggerWin32] ERROR: Valid Frogger (1997) PS1 or PC disc image not found at '%s'.\n"
                    "  Provide your own Frogger PS1 (.bin) or PC (.bin/.iso) disc via frogger.ini or --disc <path>.\n",
                    g_frogger_cfg.disc_image);
#ifdef _WIN32
            if (!FroggerWin32_IsAutomatedTestMode() && check_attempts >= 2) {
                MessageBoxA(
                    NULL,
                    "The selected file is not a valid Frogger (1997) PS1 or PC disc image\n"
                    "(missing ISO9660 PLAYSTATION + FROGPSX.MWD or PC FROGGER/FROGPSX.MWD + FROGGER.EXE).\n\n"
                    "Please dump your own retail Frogger (1997) PS1 or PC disc and try again.",
                    "Frogger (1997) - Invalid Disc Image",
                    MB_OK | MB_ICONERROR
                );
            }
#endif
            return 1;
        }

        /* If the user picked a new valid disc via the Windows dialog, persist it to frogger.ini */
        if (check_attempts == 2 && !s_cli_multi_instance) {
            strncpy(s_persisted_cfg.disc_image, g_frogger_cfg.disc_image, sizeof(s_persisted_cfg.disc_image) - 1);
            s_persisted_cfg.disc_image[sizeof(s_persisted_cfg.disc_image) - 1] = '\0';
            save_persisted_config_if_allowed();
        }
    }

    /* Dual-disc visual style detection: if the primary disc is PS1 and a valid PC disc is also
     * configured (pc_disc_image != "none"), allow toggling between PS1 and PC visual styles. */
    char active_disc_path[512];
    strncpy(active_disc_path, g_frogger_cfg.disc_image, sizeof(active_disc_path) - 1);
    active_disc_path[sizeof(active_disc_path) - 1] = '\0';
    s_has_both_discs = 0;

    if (!s_is_pc_disc && g_frogger_cfg.pc_disc_image[0] &&
        _stricmp(g_frogger_cfg.pc_disc_image, "none") != 0) {
        FILE* fpc = fopen(g_frogger_cfg.pc_disc_image, "rb");
        if (fpc) {
            if (_fseeki64(fpc, 0, SEEK_END) == 0) {
                int64_t fsz = _ftelli64(fpc);
                uint8_t pvd[2048];
                static const int k_pc_layouts[3][2] = { { 2352, 24 }, { 2048, 0 }, { 2352, 16 } };
                for (int li = 0; li < 3; li++) {
                    int l_sz  = k_pc_layouts[li][0];
                    int l_off = k_pc_layouts[li][1];
                    if (mwi_read_sector_ex(fpc, fsz, l_sz, l_off, 16, pvd) &&
                        memcmp(pvd, "\x01""CD001", 6) == 0) {
                        uint32_t rlba = mwi_u32le(pvd + 156 + 2);
                        uint32_t rsz  = mwi_u32le(pvd + 156 + 10);
                        uint32_t flba = 0, fsz_dir = 0, dlba = 0, dsz = 0;
                        int is_dir = 0;
                        if (iso_find_entry_ex(fpc, fsz, l_sz, l_off, rlba, rsz, "FROGGER", &flba, &fsz_dir, &is_dir) && is_dir &&
                            iso_find_entry_ex(fpc, fsz, l_sz, l_off, flba, fsz_dir, "FROGPSX.MWD", &dlba, &dsz, &is_dir) && !is_dir &&
                            iso_find_entry_ex(fpc, fsz, l_sz, l_off, flba, fsz_dir, "FROGGER.EXE", &dlba, &dsz, &is_dir) && !is_dir) {
                            s_has_both_discs = 1;
                            if (!s_cli_disc_override && g_frogger_cfg.visual_style == 1) {
                                strncpy(active_disc_path, g_frogger_cfg.pc_disc_image, sizeof(active_disc_path) - 1);
                                active_disc_path[sizeof(active_disc_path) - 1] = '\0';
                                s_is_pc_disc    = 1;
                                s_disc_sec_sz   = l_sz;
                                s_disc_data_off = l_off;
                            }
                            break;
                        }
                    }
                }
            }
            fclose(fpc);
        }
    }

    strncpy(s_active_disc_path, active_disc_path, sizeof(s_active_disc_path) - 1);
    s_active_disc_path[sizeof(s_active_disc_path) - 1] = '\0';

    FroggerConfig_ApplyRuntime();
    setup_default_controls();

    printf("=== Frogger (1997) Windows 11 Native Port ===\n");
    printf("Resolution: %dx%d | Mode: %s | Logic: %d Hz (Render: %d FPS) | Content: %s\n",
           g_frogger_cfg.window_width, g_frogger_cfg.window_height,
           g_frogger_cfg.widescreen ? "Widescreen Hor+" : "Classic 4:3",
           g_frogger_cfg.logic_hz,
           FroggerWin32_GetRenderFps(),
           g_frogger_cfg.content_mode ? "Restored" : "Vanilla");
    printf("Disc: %s (%s%s)\n", active_disc_path, s_is_pc_disc ? "PC" : "PS1",
           s_has_both_discs ? ", dual-disc toggle available" : "");
    fflush(stdout);

    win32_load_disc_mwi(active_disc_path);
    {
        extern void PsyX_CDFS_SetSectorDataOffset(int dataOffset);
        PsyX_CDFS_Init(active_disc_path, 1, s_disc_sec_sz);
        PsyX_CDFS_SetSectorDataOffset(s_disc_data_off);
    }
    PsyX_Initialise("Frogger (1997) - Windows 11 Native",
                    g_frogger_cfg.window_width,
                    g_frogger_cfg.window_height,
                    0);
    s_psyx_inited = 1;
    {
        #include "frogger_icon_data.h"
        PsyX_SetWindowIconRGBA(g_frogger_icon_rgba, FROGGER_ICON_WIDTH, FROGGER_ICON_HEIGHT);
    }
    if (g_frogger_cfg.display_monitor > 0 || g_frogger_cfg.fullscreen != 0 ||
        s_cli_has_pos || s_cli_disp_override) {
        PsyX_SetWindowMode(g_frogger_cfg.display_monitor,
                           s_cli_has_pos ? s_cli_pos_x : INT_MIN,
                           s_cli_has_pos ? s_cli_pos_y : INT_MIN,
                           g_frogger_cfg.window_width,
                           g_frogger_cfg.window_height,
                           g_frogger_cfg.fullscreen);
    }
    /* Register AFTER PsyX_Initialise() so LIFO runs UI_Shutdown & FroggerInput_Shutdown BEFORE PsyX_Shutdown */
    atexit(frogger_atexit_cleanup);
    FroggerConfig_ApplyRuntime();
    setup_default_controls();
    FroggerInput_Init();
    FroggerNet_Init();
    FroggerXA_SetDiscImage(active_disc_path);
    FroggerXA_SetRootDir(g_frogger_cfg.ost_dir);
    if (s_cli_mute_bgm) {
        FroggerXA_SetMuteOverride(1);
    }

    frogger_main();

    save_persisted_config_if_allowed();
    frogger_atexit_cleanup();
    return 0;
}
