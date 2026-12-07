#include "win32_config.h"
#include "PsyX/PsyX_public.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

FroggerConfig g_frogger_cfg;

static const char* const k_action_ini_keys[FROGGER_ACT_COUNT] = {
    "up", "down", "left", "right",
    "superjump", "tongue", "croak",
    "cam_left", "cam_right",
    "pause", "back", "select"
};

static void copy_str_safe(char* dst, size_t dst_sz, const char* src) {
    if (!dst || dst_sz == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    strncpy(dst, src, dst_sz - 1);
    dst[dst_sz - 1] = '\0';
}

void FroggerConfig_SetDefaults(void) {
    memset(&g_frogger_cfg, 0, sizeof(g_frogger_cfg));

    g_frogger_cfg.window_width          = 1280;
    g_frogger_cfg.window_height         = 720;
    g_frogger_cfg.display_monitor       = 0;
    g_frogger_cfg.fullscreen            = 0;
    g_frogger_cfg.vsync                 = 1;
    g_frogger_cfg.widescreen            = 1;
    g_frogger_cfg.pgxp_zbuffer          = 0;
    g_frogger_cfg.pgxp_texcorr          = 0;
    g_frogger_cfg.bilinear_filter       = 1;
    g_frogger_cfg.camera_distance_scale = 1.40f;
    g_frogger_cfg.retro_center_camera   = 0;

    /* Opt-In OpenGL 3.3 Graphics FX (Phase 2C.2) - always default OFF (Classic PS1) */
    g_frogger_cfg.msaa_samples          = 0;
    g_frogger_cfg.water_reflections     = 0;
    g_frogger_cfg.dynamic_lights        = 0;
    g_frogger_cfg.bloom                 = 0;
    g_frogger_cfg.soft_shadows          = 0;
    g_frogger_cfg.hd_textures           = 0;
    g_frogger_cfg.visual_style          = 0;
    g_frogger_cfg.pc_true_color         = 1;

    g_frogger_cfg.music_volume          = 3;
    g_frogger_cfg.sfx_volume            = 5;

    g_frogger_cfg.logic_hz              = 30;
    g_frogger_cfg.interpolate_frames    = 1;
    g_frogger_cfg.target_render_fps     = 60;

    g_frogger_cfg.starting_lives        = 3;
    g_frogger_cfg.difficulty            = FROGGER_DIFF_NORMAL;
    g_frogger_cfg.content_mode          = FROGGER_CONTENT_VANILLA;
    g_frogger_cfg.language              = 0;

    g_frogger_cfg.debug_overlay         = 0;
    g_frogger_cfg.wireframe_mode        = 0;
    g_frogger_cfg.skip_fmv              = 1;

    copy_str_safe(g_frogger_cfg.disc_image,    sizeof(g_frogger_cfg.disc_image),    "resources/discs/Frogger (USA)/Frogger (USA).bin");
    copy_str_safe(g_frogger_cfg.pc_disc_image, sizeof(g_frogger_cfg.pc_disc_image), "resources/discs/Frogger v3.0e [PC]/Frogger.bin");
    copy_str_safe(g_frogger_cfg.ost_dir,       sizeof(g_frogger_cfg.ost_dir),       "resources/discs/FroggerPS1OST");
    copy_str_safe(g_frogger_cfg.mods_dir,      sizeof(g_frogger_cfg.mods_dir),      "mods");
    copy_str_safe(g_frogger_cfg.save_file,     sizeof(g_frogger_cfg.save_file),     "saves/frogger.sav");

    for (int p = 0; p < 4; p++) {
        FroggerInput_SetPlayerDefaults(&g_frogger_cfg.controls[p], p);
        FrogCustom_SetDefaultCfg(&g_frogger_cfg.frog_custom[p]);
    }
    for (int s = 0; s < FROG_CUSTOM_NUM_SAVED_COLORS; s++) {
        g_frogger_cfg.frog_saved_colors[s].used = 0;
        g_frogger_cfg.frog_saved_colors[s].r    = 64;
        g_frogger_cfg.frog_saved_colors[s].g    = 200;
        g_frogger_cfg.frog_saved_colors[s].b    = 48;
    }

    copy_str_safe(g_frogger_cfg.net_player_name, sizeof(g_frogger_cfg.net_player_name), "PLAYER");
    copy_str_safe(g_frogger_cfg.net_last_ip,     sizeof(g_frogger_cfg.net_last_ip),     "127.0.0.1");
    g_frogger_cfg.net_port              = 2302;

    g_frogger_cfg.smoke_test_frames     = 0;
    g_frogger_cfg.boot_map_id           = -1;
}

static char* trim_ws(char* s) {
    while (*s && isspace((unsigned char)*s)) s++;
    char* end = s + strlen(s);
    while (end > s && isspace((unsigned char)end[-1])) *--end = '\0';
    return s;
}

static void clamp_config_struct(FroggerConfig* cfg) {
    if (cfg->window_width < 320)  cfg->window_width = 320;
    if (cfg->window_height < 240) cfg->window_height = 240;
    if (cfg->display_monitor < 0) cfg->display_monitor = 0;
    if (cfg->fullscreen < 0 || cfg->fullscreen > 2) cfg->fullscreen = 0;
    if (!isfinite(cfg->camera_distance_scale) || cfg->camera_distance_scale < 0.80f)
        cfg->camera_distance_scale = 0.80f;
    /* In-game UI & hotkeys cap at 3.50x; allow manual frogger.ini overrides past 3.50x. */
    if (cfg->camera_distance_scale > 10.00f)
        cfg->camera_distance_scale = 10.00f;
    if (cfg->msaa_samples <= 0)      cfg->msaa_samples = 0;
    else if (cfg->msaa_samples <= 2) cfg->msaa_samples = 2;
    else if (cfg->msaa_samples <= 4) cfg->msaa_samples = 4;
    else                             cfg->msaa_samples = 8;
    cfg->water_reflections = cfg->water_reflections ? 1 : 0;
    cfg->dynamic_lights    = cfg->dynamic_lights    ? 1 : 0;
    cfg->bloom             = cfg->bloom             ? 1 : 0;
    cfg->soft_shadows      = cfg->soft_shadows      ? 1 : 0;
    cfg->hd_textures       = cfg->hd_textures       ? 1 : 0;
    cfg->visual_style      = cfg->visual_style      ? 1 : 0;
    cfg->pc_true_color     = cfg->pc_true_color     ? 1 : 0;
    if (cfg->music_volume < 0) cfg->music_volume = 0;
    if (cfg->music_volume > 8) cfg->music_volume = 8;
    if (cfg->sfx_volume < 0)   cfg->sfx_volume = 0;
    if (cfg->sfx_volume > 8)   cfg->sfx_volume = 8;
    if (cfg->logic_hz != 25 && cfg->logic_hz != 30) cfg->logic_hz = 30;
    if (cfg->starting_lives != 3 && cfg->starting_lives != 5 && cfg->starting_lives != 7) {
        cfg->starting_lives = 3;
    }
    if (cfg->difficulty < 0 || cfg->difficulty > 2) cfg->difficulty = FROGGER_DIFF_NORMAL;
    cfg->content_mode = cfg->content_mode ? FROGGER_CONTENT_RESTORED : FROGGER_CONTENT_VANILLA;
    if (cfg->language < 0 || cfg->language > 4) cfg->language = 0;

    for (int p = 0; p < 4; p++) {
        FroggerPlayerInputCfg* c = &cfg->controls[p];
        if (c->device_mode < INPUT_DEV_AUTO || c->device_mode > INPUT_DEV_NONE) {
            c->device_mode = (p <= 1) ? INPUT_DEV_AUTO : (INPUT_DEV_GAMEPAD_0 + p);
        }
        /* Disallow INPUT_DEV_NONE for P1 so menus can never become unreachable across restarts */
        if (p == 0 && c->device_mode == INPUT_DEV_NONE) {
            c->device_mode = INPUT_DEV_AUTO;
        }
        if (c->ps1_preset < 0 || c->ps1_preset > 3) c->ps1_preset = 0;
        for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
            c->kb_keys[a]   = FroggerInput_SanitizeScancode(c->kb_keys[a]);
            c->pad_binds[a] = FroggerInput_SanitizePadBind(c->pad_binds[a]);
        }
        FrogCustom_SanitizeCfg(&cfg->frog_custom[p]);
    }

    if (cfg->net_player_name[0] == '\0') {
        copy_str_safe(cfg->net_player_name, sizeof(cfg->net_player_name), "PLAYER");
    }
    if (cfg->net_last_ip[0] == '\0') {
        copy_str_safe(cfg->net_last_ip, sizeof(cfg->net_last_ip), "127.0.0.1");
    }
    if (cfg->net_port < 1024 || cfg->net_port > 65535) {
        cfg->net_port = 2302;
    }
}

static void clamp_config(void) {
    clamp_config_struct(&g_frogger_cfg);
}

static void parse_control_key(FroggerPlayerInputCfg* c, const char* k, const char* v) {
    if (strcmp(k, "device") == 0) {
        c->device_mode = atoi(v);
        return;
    }
    if (strcmp(k, "preset") == 0) {
        c->ps1_preset = atoi(v);
        return;
    }
    if (strncmp(k, "kb_", 3) == 0) {
        const char* act = k + 3;
        for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
            if (strcmp(act, k_action_ini_keys[a]) == 0) {
                c->kb_keys[a] = atoi(v);
                return;
            }
        }
    }
    if (strncmp(k, "pad_", 4) == 0) {
        const char* act = k + 4;
        for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
            if (strcmp(act, k_action_ini_keys[a]) == 0) {
                c->pad_binds[a] = (int)strtol(v, NULL, 0);
                return;
            }
        }
    }
}

static void parse_frog_custom_key(const char* k, const char* v) {
    if (!k || !v) return;
    /* Only load reusable saved RGB color slots; active player appearance always starts
     * as Classic Green Frogger upon launch/reload. */
    if (strncmp(k, "saved_color_", 12) == 0 && k[12] >= '1' && k[12] <= '8' && k[13] == '\0') {
        int s = k[12] - '1';
        int used = 0, rr = 64, gg = 200, bb = 48;
        if (sscanf(v, "%d,%d,%d,%d", &used, &rr, &gg, &bb) == 4) {
            if (rr < 0) rr = 0;
            if (rr > 255) rr = 255;
            if (gg < 0) gg = 0;
            if (gg > 255) gg = 255;
            if (bb < 0) bb = 0;
            if (bb > 255) bb = 255;
            g_frogger_cfg.frog_saved_colors[s].used = used ? 1 : 0;
            g_frogger_cfg.frog_saved_colors[s].r    = (uint8_t)rr;
            g_frogger_cfg.frog_saved_colors[s].g    = (uint8_t)gg;
            g_frogger_cfg.frog_saved_colors[s].b    = (uint8_t)bb;
        }
    }
}

void FroggerConfig_Load(const char* ini_path) {
    FroggerConfig_SetDefaults();
    FILE* f = fopen(ini_path, "r");
    if (!f) {
        FroggerConfig_Save(ini_path);
        return;
    }
    char section[64] = { 0 };
    char line[768];
    while (fgets(line, sizeof(line), f)) {
        char* s = trim_ws(line);
        if (!*s || *s == '#' || *s == ';') continue;
        if (*s == '[') {
            char* rb = strchr(s, ']');
            if (rb) {
                *rb = '\0';
                copy_str_safe(section, sizeof(section), trim_ws(s + 1));
            }
            continue;
        }
        char* eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';
        char* k = trim_ws(s);
        char* v = trim_ws(eq + 1);

        if (strncmp(section, "Controls.P", 10) == 0 && section[10] >= '1' && section[10] <= '4' && section[11] == '\0') {
            int player = section[10] - '1';
            parse_control_key(&g_frogger_cfg.controls[player], k, v);
            continue;
        }
        if (strcmp(section, "FrogCustomizer") == 0) {
            parse_frog_custom_key(k, v);
            continue;
        }

        if      (strcmp(k, "window_width") == 0)          g_frogger_cfg.window_width = atoi(v);
        else if (strcmp(k, "window_height") == 0)         g_frogger_cfg.window_height = atoi(v);
        else if (strcmp(k, "display_monitor") == 0)       g_frogger_cfg.display_monitor = atoi(v);
        else if (strcmp(k, "fullscreen") == 0)            g_frogger_cfg.fullscreen = atoi(v);
        else if (strcmp(k, "vsync") == 0)                 g_frogger_cfg.vsync = atoi(v);
        else if (strcmp(k, "widescreen") == 0)            g_frogger_cfg.widescreen = atoi(v);
        else if (strcmp(k, "pgxp_zbuffer") == 0)          g_frogger_cfg.pgxp_zbuffer = atoi(v);
        else if (strcmp(k, "pgxp_texcorr") == 0)          g_frogger_cfg.pgxp_texcorr = atoi(v);
        else if (strcmp(k, "bilinear_filter") == 0)       g_frogger_cfg.bilinear_filter = atoi(v);
        else if (strcmp(k, "camera_distance_scale") == 0) g_frogger_cfg.camera_distance_scale = (float)atof(v);
        else if (strcmp(k, "retro_center_camera") == 0)   g_frogger_cfg.retro_center_camera = atoi(v) ? 1 : 0;
        else if (strcmp(k, "msaa_samples") == 0)          g_frogger_cfg.msaa_samples = atoi(v);
        else if (strcmp(k, "water_reflections") == 0)     g_frogger_cfg.water_reflections = atoi(v);
        else if (strcmp(k, "dynamic_lights") == 0)        g_frogger_cfg.dynamic_lights = atoi(v);
        else if (strcmp(k, "bloom") == 0)                 g_frogger_cfg.bloom = atoi(v);
        else if (strcmp(k, "soft_shadows") == 0)          g_frogger_cfg.soft_shadows = atoi(v);
        else if (strcmp(k, "hd_textures") == 0)           g_frogger_cfg.hd_textures = atoi(v);
        else if (strcmp(k, "visual_style") == 0)          g_frogger_cfg.visual_style = atoi(v) ? 1 : 0;
        else if (strcmp(k, "pc_true_color") == 0)         g_frogger_cfg.pc_true_color = atoi(v) ? 1 : 0;
        else if (strcmp(k, "music_volume") == 0)          g_frogger_cfg.music_volume = atoi(v);
        else if (strcmp(k, "sfx_volume") == 0)            g_frogger_cfg.sfx_volume = atoi(v);
        else if (strcmp(k, "logic_hz") == 0)              g_frogger_cfg.logic_hz = atoi(v);
        else if (strcmp(k, "interpolate_frames") == 0)    g_frogger_cfg.interpolate_frames = atoi(v);
        else if (strcmp(k, "target_render_fps") == 0)     g_frogger_cfg.target_render_fps = atoi(v);
        else if (strcmp(k, "starting_lives") == 0)        g_frogger_cfg.starting_lives = atoi(v);
        else if (strcmp(k, "difficulty") == 0)            g_frogger_cfg.difficulty = atoi(v);
        else if (strcmp(k, "content_mode") == 0)          g_frogger_cfg.content_mode = atoi(v);
        else if (strcmp(k, "language") == 0)              g_frogger_cfg.language = atoi(v);
        else if (strcmp(k, "debug_overlay") == 0)         g_frogger_cfg.debug_overlay = atoi(v);
        else if (strcmp(k, "skip_fmv") == 0)              g_frogger_cfg.skip_fmv = atoi(v);
        else if (strcmp(k, "disc_image") == 0)            copy_str_safe(g_frogger_cfg.disc_image,    sizeof(g_frogger_cfg.disc_image), v);
        else if (strcmp(k, "pc_disc_image") == 0)         copy_str_safe(g_frogger_cfg.pc_disc_image, sizeof(g_frogger_cfg.pc_disc_image), v);
        else if (strcmp(k, "ost_dir") == 0)               copy_str_safe(g_frogger_cfg.ost_dir,       sizeof(g_frogger_cfg.ost_dir), v);
        else if (strcmp(k, "mods_dir") == 0)              copy_str_safe(g_frogger_cfg.mods_dir,      sizeof(g_frogger_cfg.mods_dir), v);
        else if (strcmp(k, "save_file") == 0)             copy_str_safe(g_frogger_cfg.save_file,     sizeof(g_frogger_cfg.save_file), v);
        else if (strcmp(k, "net_player_name") == 0)       copy_str_safe(g_frogger_cfg.net_player_name, sizeof(g_frogger_cfg.net_player_name), v);
        else if (strcmp(k, "net_last_ip") == 0)           copy_str_safe(g_frogger_cfg.net_last_ip,   sizeof(g_frogger_cfg.net_last_ip), v);
        else if (strcmp(k, "net_port") == 0)              g_frogger_cfg.net_port = atoi(v);
    }
    fclose(f);
    clamp_config();
}

void FroggerConfig_SaveFrom(const char* ini_path, const FroggerConfig* src) {
    FroggerConfig cfg = src ? *src : g_frogger_cfg;
    clamp_config_struct(&cfg);
    FILE* f = fopen(ini_path, "w");
    if (!f) return;
    fprintf(f, "# Frogger (1997) Windows 11 Native Port Configuration\n\n");
    fprintf(f, "[Display]\n");
    fprintf(f, "window_width = %d\n", cfg.window_width);
    fprintf(f, "window_height = %d\n", cfg.window_height);
    fprintf(f, "display_monitor = %d\n", cfg.display_monitor);
    fprintf(f, "# fullscreen: 0 = Windowed, 1 = Borderless Fullscreen, 2 = Exclusive Fullscreen\n");
    fprintf(f, "fullscreen = %d\n", cfg.fullscreen);
    fprintf(f, "vsync = %d\n", cfg.vsync);
    fprintf(f, "widescreen = %d\n", cfg.widescreen);
    fprintf(f, "pgxp_zbuffer = %d\n", cfg.pgxp_zbuffer);
    fprintf(f, "pgxp_texcorr = %d\n", cfg.pgxp_texcorr);
    fprintf(f, "bilinear_filter = %d\n", cfg.bilinear_filter);
    fprintf(f, "camera_distance_scale = %.2f\n", cfg.camera_distance_scale);
    fprintf(f, "retro_center_camera = %d\n\n", cfg.retro_center_camera ? 1 : 0);

    fprintf(f, "[Graphics]\n");
    fprintf(f, "# Opt-in OpenGL 3.3 visual enhancements (all 0 / OFF by default for authentic 1997 PS1 visuals)\n");
    fprintf(f, "# msaa_samples: 0 = Off, 2 = 2x, 4 = 4x, 8 = 8x\n");
    fprintf(f, "msaa_samples = %d\n", cfg.msaa_samples);
    fprintf(f, "water_reflections = %d\n", cfg.water_reflections);
    fprintf(f, "dynamic_lights = %d\n", cfg.dynamic_lights);
    fprintf(f, "bloom = %d\n", cfg.bloom);
    fprintf(f, "soft_shadows = %d\n", cfg.soft_shadows);
    fprintf(f, "hd_textures = %d\n", cfg.hd_textures);
    fprintf(f, "visual_style = %d\n", cfg.visual_style ? 1 : 0);
    fprintf(f, "pc_true_color = %d\n\n", cfg.pc_true_color ? 1 : 0);

    fprintf(f, "[Audio]\n");
    fprintf(f, "music_volume = %d\n", cfg.music_volume);
    fprintf(f, "sfx_volume = %d\n\n", cfg.sfx_volume);

    fprintf(f, "[Gameplay]\n");
    fprintf(f, "# logic_hz: 25 = PAL/PC/JP timing, 30 = NA PS1 timing\n");
    fprintf(f, "logic_hz = %d\n", cfg.logic_hz);
    fprintf(f, "interpolate_frames = %d\n", cfg.interpolate_frames);
    fprintf(f, "target_render_fps = %d\n", cfg.target_render_fps);
    fprintf(f, "# starting_lives: 3, 5, or 7 (Japanese QOL option)\n");
    fprintf(f, "starting_lives = %d\n", cfg.starting_lives);
    fprintf(f, "# difficulty: 0 = Easy (no timeout deaths), 1 = Normal, 2 = Hard\n");
    fprintf(f, "difficulty = %d\n", cfg.difficulty);
    fprintf(f, "# content_mode: 0 = Vanilla / Purist (SP arcade), 1 = Restored Content (all 9 MP arenas are always available in Race)\n");
    fprintf(f, "content_mode = %d\n", cfg.content_mode);
    fprintf(f, "# language: 0 = English, 1 = Italian, 2 = German, 3 = French, 4 = Spanish\n");
    fprintf(f, "language = %d\n", cfg.language);
    fprintf(f, "debug_overlay = %d\n", cfg.debug_overlay);
    fprintf(f, "skip_fmv = %d\n\n", cfg.skip_fmv);

    fprintf(f, "[Paths]\n");
    fprintf(f, "disc_image = %s\n", cfg.disc_image);
    fprintf(f, "pc_disc_image = %s\n", cfg.pc_disc_image);
    fprintf(f, "ost_dir = %s\n", cfg.ost_dir);
    fprintf(f, "mods_dir = %s\n", cfg.mods_dir);
    fprintf(f, "save_file = %s\n\n", cfg.save_file);

    fprintf(f, "[Network]\n");
    fprintf(f, "net_player_name = %s\n", cfg.net_player_name);
    fprintf(f, "net_last_ip = %s\n", cfg.net_last_ip);
    fprintf(f, "net_port = %d\n\n", cfg.net_port);

    fprintf(f, "[FrogCustomizer]\n");
    fprintf(f, "# Active player appearance always resets to Classic Green Frogger on startup.\n");
    fprintf(f, "# Reusable saved custom RGB color slots (format: used,r,g,b)\n");
    for (int s = 0; s < FROG_CUSTOM_NUM_SAVED_COLORS; s++) {
        const FrogSavedColorSlot* sc = &cfg.frog_saved_colors[s];
        fprintf(f, "saved_color_%d = %d,%u,%u,%u\n",
                s + 1, sc->used ? 1 : 0, (unsigned)sc->r, (unsigned)sc->g, (unsigned)sc->b);
    }
    fprintf(f, "\n");

    for (int p = 0; p < 4; p++) {
        const FroggerPlayerInputCfg* c = &cfg.controls[p];
        fprintf(f, "[Controls.P%d]\n", p + 1);
        fprintf(f, "device = %d\n", c->device_mode);
        fprintf(f, "preset = %d\n", c->ps1_preset);
        for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
            fprintf(f, "kb_%s = %d\n", k_action_ini_keys[a], c->kb_keys[a]);
        }
        for (int a = 0; a < FROGGER_ACT_COUNT; a++) {
            fprintf(f, "pad_%s = %d\n", k_action_ini_keys[a], c->pad_binds[a]);
        }
        fprintf(f, "\n");
    }
    fclose(f);
}

void FroggerConfig_Save(const char* ini_path) {
    FroggerConfig_SaveFrom(ini_path, &g_frogger_cfg);
}

void FroggerConfig_ApplyRuntime(void) {
    clamp_config();
    g_cfg_pgxpZBuffer           = g_frogger_cfg.pgxp_zbuffer;
    g_cfg_pgxpTextureCorrection = g_frogger_cfg.pgxp_texcorr;
    g_cfg_bilinearFiltering     = g_frogger_cfg.bilinear_filter;
    g_cfg_swapInterval          = g_frogger_cfg.vsync ? 1 : 0;
}
