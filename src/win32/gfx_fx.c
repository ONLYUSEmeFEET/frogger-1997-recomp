/*
 * Opt-In OpenGL 3.3 Core Graphical Enhancements for Frogger (1997) Windows 11 Native Port:
 *   1. Hardware MSAA renderbuffer FBO (0 / 2 / 4 / 8x)
 *   2. Planar water reflections + animated ripple shimmer (water themes & Options Pond)
 *   3. Dynamic 3D-projected point lights (Volcano lava, Caves fireflies, headlights, gold/checkpoints)
 *   4. Half-res 2-pass separable Gaussian emissive bloom (strictly viewport-masked)
 *   5. Directional soft contact shadows (half-res shadow mask FBO + 3x3 PCF filter)
 *   6. Optional loose PNG HD texture packs from mods/textures/ (zero PS1 VRAM mutation)
 *
 * When all 6 settings are 0 (Classic PS1 default), zero OpenGL calls are issued per frame.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "gfx_fx.h"
#include "png_load.h"
#include "win32_config.h"
#include "PsyX/common/glad.h"
#include <SDL.h>
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* PsyCross shadow-cache globals (defined in third_party/psycross/src/render/PsyX_render.cpp) */
extern int      g_PreviousBlendMode;
extern int      g_PreviousDepthMode;
extern int      g_PreviousStencilMode;
extern int      g_PreviousScissorState;
extern int      g_PreviousOffscreenState;
extern unsigned g_PreviousShader;
extern unsigned g_lastBoundTexture;

extern int FroggerWin32_IsWidescreen(void);

/* ============================================================================
 * GLSL 3.30 Core Shaders (Attributeless Fullscreen Triangle via gl_VertexID)
 * ============================================================================ */
static const char* s_fs_quad_vs =
    "#version 330 core\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);\n"
    "    vUV = p * 0.5 + 0.5;\n"
    "    gl_Position = vec4(p, 0.0, 1.0);\n"
    "}\n";

static const char* s_bright_fs =
    "#version 330 core\n"
    "in vec2 vUV;\n"
    "out vec4 FragColor;\n"
    "uniform sampler2D uScene;\n"
    "uniform int  uVpCount;\n"
    "uniform vec4 uVps[4];\n"
    "uniform int  uTheme;\n"
    "void main() {\n"
    "    bool inside = false;\n"
    "    for (int i = 0; i < uVpCount; i++) {\n"
    "        if (vUV.x >= uVps[i].x && vUV.x <= uVps[i].z && vUV.y >= uVps[i].y && vUV.y <= uVps[i].w) {\n"
    "            inside = true;\n"
    "            break;\n"
    "        }\n"
    "    }\n"
    "    if (!inside) { FragColor = vec4(0.0); return; }\n"
    "    vec3 c = texture(uScene, vUV).rgb;\n"
    "    float luma = dot(c, vec3(0.2126, 0.7152, 0.0722));\n"
    "    float thresh = (uTheme == 1 || uTheme == 10) ? 0.58 : 0.72;\n"
    "    float warmBoost = (uTheme == 10) ? max(0.0, c.r - c.b * 0.8 - 0.35) * 0.7 : 0.0;\n"
    "    float contrib = smoothstep(thresh, thresh + 0.25, luma + warmBoost);\n"
    "    FragColor = vec4(c * contrib, 1.0);\n"
    "}\n";

static const char* s_blur_fs =
    "#version 330 core\n"
    "in vec2 vUV;\n"
    "out vec4 FragColor;\n"
    "uniform sampler2D uTex;\n"
    "uniform vec2 uDir;\n"
    "void main() {\n"
    "    const float w[5] = float[](0.227027, 0.1945946, 0.1216216, 0.054054, 0.016216);\n"
    "    vec3 sum = texture(uTex, vUV).rgb * w[0];\n"
    "    for (int i = 1; i < 5; i++) {\n"
    "        vec2 off = uDir * float(i);\n"
    "        sum += texture(uTex, clamp(vUV + off, vec2(0.0), vec2(1.0))).rgb * w[i];\n"
    "        sum += texture(uTex, clamp(vUV - off, vec2(0.0), vec2(1.0))).rgb * w[i];\n"
    "    }\n"
    "    FragColor = vec4(sum, 1.0);\n"
    "}\n";

static const char* s_shadow_fs =
    "#version 330 core\n"
    "in vec2 vUV;\n"
    "out vec4 FragColor;\n"
    "uniform int  uVpCount;\n"
    "uniform vec4 uVps[4];\n"
    "uniform int  uShadowCount;\n"
    "uniform vec4 uShadowPosRad[48];\n" /* xy = center UV, zw = rx, ry */
    "uniform vec2 uShadowMeta[48];\n"   /* x = alpha, y = vp_idx */
    "void main() {\n"
    "    int vpIdx = -1;\n"
    "    for (int i = 0; i < uVpCount; i++) {\n"
    "        if (vUV.x >= uVps[i].x && vUV.x <= uVps[i].z && vUV.y >= uVps[i].y && vUV.y <= uVps[i].w) {\n"
    "            vpIdx = i;\n"
    "            break;\n"
    "        }\n"
    "    }\n"
    "    if (vpIdx < 0) { FragColor = vec4(0.0); return; }\n"
    "    float acc = 0.0;\n"
    "    for (int i = 0; i < uShadowCount; i++) {\n"
    "        if (int(uShadowMeta[i].y + 0.5) != vpIdx) continue;\n"
    "        vec2 d = (vUV - uShadowPosRad[i].xy) / max(uShadowPosRad[i].zw, vec2(0.0005));\n"
    "        float d2 = dot(d, d);\n"
    "        if (d2 < 1.0) {\n"
    "            float s = (1.0 - d2);\n"
    "            acc = max(acc, s * s * uShadowMeta[i].x);\n"
    "        }\n"
    "    }\n"
    "    FragColor = vec4(clamp(acc, 0.0, 0.85), 0.0, 0.0, 1.0);\n"
    "}\n";

static const char* s_composite_fs =
    "#version 330 core\n"
    "in vec2 vUV;\n"
    "out vec4 FragColor;\n"
    "uniform sampler2D uScene;\n"
    "uniform sampler2D uBloom;\n"
    "uniform sampler2D uShadow;\n"
    "uniform vec2  uInvRes;\n"
    "uniform float uAspect;\n"
    "uniform float uTime;\n"
    "uniform int   uEnableWater;\n"
    "uniform int   uEnableLights;\n"
    "uniform int   uEnableBloom;\n"
    "uniform int   uEnableShadows;\n"
    "uniform int   uWaterMode;\n" /* 0=off, 1=blue water, 2=swamp toxic, 3=volcano magma */
    "uniform int   uVpCount;\n"
    "uniform vec4  uVps[4];\n"
    "uniform int   uLightCount;\n"
    "uniform vec4  uLightPosRad[32];\n" /* xy=UV, z=radius, w=vp_idx */
    "uniform vec4  uLightColInt[32];\n" /* rgb=color, a=intensity */
    "void main() {\n"
    "    vec3 base = texture(uScene, vUV).rgb;\n"
    "    int vpIdx = -1;\n"
    "    vec4 vp = vec4(0.0, 0.0, 1.0, 1.0);\n"
    "    for (int i = 0; i < uVpCount; i++) {\n"
    "        if (vUV.x >= uVps[i].x && vUV.x <= uVps[i].z && vUV.y >= uVps[i].y && vUV.y <= uVps[i].w) {\n"
    "            vpIdx = i;\n"
    "            vp = uVps[i];\n"
    "            break;\n"
    "        }\n"
    "    }\n"
    "    if (vpIdx < 0) {\n"
    "        FragColor = vec4(base, 1.0);\n"
    "        return;\n"
    "    }\n"
    "    float maxCh = max(base.r, max(base.g, base.b));\n"
    "    float lumaGate = smoothstep(0.02, 0.10, maxCh);\n"
    "    vec3 col = base;\n"
    "\n"
    "    /* 1. Soft Directional Contact Shadows (3x3 PCF tap over half-res shadow mask) */\n"
    "    if (uEnableShadows != 0) {\n"
    "        vec2 sStep = uInvRes * 2.0;\n"
    "        float sh = 0.0;\n"
    "        for (int dy = -1; dy <= 1; dy++) {\n"
    "            for (int dx = -1; dx <= 1; dx++) {\n"
    "                vec2 suv = clamp(vUV + vec2(float(dx), float(dy)) * sStep, vp.xy, vp.zw);\n"
    "                sh += texture(uShadow, suv).r;\n"
    "            }\n"
    "        }\n"
    "        sh /= 9.0;\n"
    "        col *= mix(1.0, 0.62, sh * lumaGate);\n"
    "    }\n"
    "\n"
    "    /* 2. Planar Water Reflections & Animated Ripple Shimmer */\n"
    "    if (uEnableWater != 0 && uWaterMode > 0) {\n"
    "        float waterMask = 0.0;\n"
    "        if (uWaterMode == 1) {\n"
    "            float blueDom = base.b - max(base.r * 1.12, base.g * 0.92);\n"
    "            waterMask = smoothstep(0.04, 0.22, blueDom) * smoothstep(0.18, 0.36, base.b);\n"
    "        } else if (uWaterMode == 2) {\n"
    "            float swpDom = (base.g + base.b * 0.5) - base.r * 1.25;\n"
    "            waterMask = smoothstep(0.06, 0.24, swpDom) * smoothstep(0.14, 0.32, base.g + base.b);\n"
    "        } else if (uWaterMode == 3) {\n"
    "            float lavaDom = base.r - base.b * 1.6;\n"
    "            waterMask = smoothstep(0.25, 0.55, lavaDom) * smoothstep(0.45, 0.72, base.r);\n"
    "        }\n"
    "        waterMask *= lumaGate;\n"
    "        if (waterMask > 0.005) {\n"
    "            float waveX = sin(vUV.y * 92.0 + uTime * 3.1) * 0.0032 + cos(vUV.x * 58.0 - uTime * 2.2) * 0.0020;\n"
    "            float waveY = cos(vUV.x * 74.0 + uTime * 2.6) * 0.0022;\n"
    "            vec2 pad = vec2(0.003);\n"
    "            vec2 ruv = clamp(vec2(vUV.x + waveX, vUV.y + 0.055 + waveY), vp.xy + pad, vp.zw - pad);\n"
    "            vec3 refl = texture(uScene, ruv).rgb;\n"
    "            /* Organic multi-directional domain-warped wave caustics (no axis-aligned dot grid) */\n"
    "            vec2 wp = vec2(vUV.x * uAspect, vUV.y) * 26.0;\n"
    "            wp += vec2(sin(wp.y * 0.75 + uTime * 1.6), cos(wp.x * 0.70 - uTime * 1.3)) * 0.85;\n"
    "            float r1 = sin(dot(wp, vec2(0.86, 0.51)) + uTime * 2.1);\n"
    "            float r2 = sin(dot(wp, vec2(-0.42, 0.91)) * 1.27 - uTime * 1.7);\n"
    "            float r3 = sin(dot(wp, vec2(0.24, -0.97)) * 1.63 + uTime * 1.3);\n"
    "            float caustic = smoothstep(0.45, 0.96, (r1 + r2 + r3) * (1.0 / 3.0) * 0.5 + 0.5);\n"
    "            vec3 specCol = (uWaterMode == 3) ? vec3(1.0, 0.65, 0.25) : vec3(0.75, 0.92, 1.0);\n"
    "            col = mix(col, refl * 0.92 + col * 0.25, waterMask * 0.26);\n"
    "            col += specCol * caustic * waterMask * 0.11;\n"
    "        }\n"
    "    }\n"
    "\n"
    "    /* 3. Dynamic 3D-Projected Point Lights */\n"
    "    if (uEnableLights != 0 && uLightCount > 0) {\n"
    "        vec3 lightAcc = vec3(0.0);\n"
    "        for (int i = 0; i < uLightCount; i++) {\n"
    "            if (int(uLightPosRad[i].w + 0.5) != vpIdx) continue;\n"
    "            vec2 diff = vUV - uLightPosRad[i].xy;\n"
    "            diff.x *= uAspect;\n"
    "            float r = max(uLightPosRad[i].z, 0.01);\n"
    "            float d = length(diff) / r;\n"
    "            if (d < 1.0) {\n"
    "                float atten = (1.0 - d) * (1.0 - d);\n"
    "                lightAcc += uLightColInt[i].rgb * (atten * uLightColInt[i].a);\n"
    "            }\n"
    "        }\n"
    "        col += lightAcc * (0.28 + 0.72 * col) * lumaGate;\n"
    "    }\n"
    "\n"
    "    /* 4. Emissive Bloom (strictly viewport-masked) */\n"
    "    if (uEnableBloom != 0) {\n"
    "        vec3 blm = texture(uBloom, vUV).rgb;\n"
    "        col += blm * 0.34 * lumaGate;\n"
    "    }\n"
    "\n"
    "    /* Gentle highlight roll-off only when additive post-FX are active (preserve exact 1.0 whites in MSAA-only) */\n"
    "    if (uEnableWater != 0 || uEnableLights != 0 || uEnableBloom != 0) {\n"
    "        col = col / (vec3(1.0) + max(col - vec3(0.92), vec3(0.0)) * 0.45);\n"
    "    }\n"
    "    FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
    "}\n";

/* ============================================================================
 * GPU Resources & Latched Per-Frame State
 * ============================================================================ */
static int      s_gl_inited        = 0;
static int      s_gl_ready         = 0;
static GLint    s_max_samples      = 0;
static GLuint   s_quad_vao         = 0;
static GLuint   s_prog_bright      = 0;
static GLuint   s_prog_blur        = 0;
static GLuint   s_prog_shadow      = 0;
static GLuint   s_prog_composite   = 0;

/* Cached uniform locations */
static GLint    s_u_br_scene = -1, s_u_br_vpcount = -1, s_u_br_vps = -1, s_u_br_theme = -1;
static GLint    s_u_bl_tex = -1, s_u_bl_dir = -1;
static GLint    s_u_sh_vpcount = -1, s_u_sh_vps = -1, s_u_sh_cnt = -1, s_u_sh_posrad = -1, s_u_sh_meta = -1;
static GLint    s_u_cp_scene = -1, s_u_cp_bloom = -1, s_u_cp_shadow = -1;
static GLint    s_u_cp_invres = -1, s_u_cp_aspect = -1, s_u_cp_time = -1;
static GLint    s_u_cp_en_water = -1, s_u_cp_en_lights = -1, s_u_cp_en_bloom = -1, s_u_cp_en_shadows = -1;
static GLint    s_u_cp_water_mode = -1, s_u_cp_vpcount = -1, s_u_cp_vps = -1;
static GLint    s_u_cp_lcnt = -1, s_u_cp_lposrad = -1, s_u_cp_lcolint = -1;

/* FBO attachments */
static int      s_fbo_w            = 0;
static int      s_fbo_h            = 0;
static int      s_fbo_samples      = 0;
static int      s_fbo_req_samples  = -1;
static GLuint   s_msaa_fbo         = 0;
static GLuint   s_msaa_color_rbo   = 0;
static GLuint   s_msaa_ds_rbo      = 0;
static GLuint   s_scene_fbo        = 0;
static GLuint   s_scene_tex        = 0;
static GLuint   s_scene_ds_rbo     = 0;
static GLuint   s_bloom_fbo[2]     = { 0, 0 };
static GLuint   s_bloom_tex[2]     = { 0, 0 };
static GLuint   s_shadow_fbo       = 0;
static GLuint   s_shadow_tex       = 0;

/* Per-frame latched state (prevents mid-frame menu toggles from desyncing Begin/End) */
static int      s_frame_fbo_active  = 0;
static int      s_frame_msaa_active = 0;
static GLuint   s_active_draw_fbo   = 0;
static int      s_frame_w           = 0;
static int      s_frame_h           = 0;
static int      s_frame_water_fx    = 0;
static int      s_frame_lights      = 0;
static int      s_frame_bloom       = 0;
static int      s_frame_shadows     = 0;

/* Animation clock (frozen while locally paused) */
static double   s_anim_time         = 0.0;
static uint64_t s_last_time_ticks   = 0;
static uint64_t s_perf_freq         = 0;

/* ============================================================================
 * Optional HD Texture Pack Registry (mods/textures/<id>.png or tex_<id>.png)
 * ============================================================================ */
#define GFX_MAX_VLO_SLOTS   2048
#define GFX_MAX_HD_TEXTURES 256

typedef struct {
    int      valid;
    uint16_t tpage_key; /* tpage_id & 0x19F (ignores ABR bits 5..6) */
    uint8_t  u0, v0;
    uint16_t w, h;
    int16_t  vx, vy, vw, vh; /* Physical VRAM halfword rect for bit-depth-independent eviction */
} VloSlotEntry;

typedef struct {
    int    ts_id;
    GLuint gl_tex;
    int    img_w;
    int    img_h;
} HdTexEntry;

static VloSlotEntry s_vlo_slots[GFX_MAX_VLO_SLOTS];
static HdTexEntry   s_hd_textures[GFX_MAX_HD_TEXTURES];
static int          s_hd_tex_count  = 0;
static int          s_hd_scan_dirty = 1;
static int          s_hd_id_to_idx[GFX_MAX_VLO_SLOTS]; /* -1 if no HD override for ts_id */
static int          s_hd_lookup_inited = 0;

/* PC 32-bit True-Color GL_RGBA8 textures (indexed by PC ts_id, bucketed by tpage_key & 0x1F) */
static GLuint       s_pc_tc_tex[GFX_MAX_VLO_SLOTS];
static uint8_t      s_pc_tc_bucket[GFX_MAX_VLO_SLOTS];
static int16_t      s_pc_tc_head[32];
static int16_t      s_pc_tc_next[GFX_MAX_VLO_SLOTS];
static int          s_pc_tc_count = 0;
static int          s_pc_tc_inited = 0;

static void ensure_pc_tc_init(void) {
    if (!s_pc_tc_inited) {
        for (int i = 0; i < 32; i++) s_pc_tc_head[i] = -1;
        for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) {
            s_pc_tc_tex[i] = 0;
            s_pc_tc_next[i] = -1;
            s_pc_tc_bucket[i] = 0xFFu;
        }
        s_pc_tc_count = 0;
        s_pc_tc_inited = 1;
    }
}

static void pc_tc_unlink(int ts_id) {
    uint8_t b = s_pc_tc_bucket[ts_id];
    if (b >= 32u) return;
    int16_t prev = -1;
    int16_t cur  = s_pc_tc_head[b];
    while (cur >= 0) {
        if (cur == ts_id) {
            if (prev < 0) s_pc_tc_head[b] = s_pc_tc_next[cur];
            else          s_pc_tc_next[prev] = s_pc_tc_next[cur];
            s_pc_tc_next[cur] = -1;
            s_pc_tc_bucket[cur] = 0xFFu;
            return;
        }
        prev = cur;
        cur  = s_pc_tc_next[cur];
    }
    s_pc_tc_bucket[ts_id] = 0xFFu;
}

static void free_all_pc_tc_textures(int has_gl_ctx) {
    ensure_pc_tc_init();
    if (has_gl_ctx && s_pc_tc_count > 0) {
        GLint prev_tex = 0, prev_active = GL_TEXTURE0;
        glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
        glBindTexture(GL_TEXTURE_2D, 0);
        for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) {
            if (s_pc_tc_tex[i]) {
                glDeleteTextures(1, &s_pc_tc_tex[i]);
                s_pc_tc_tex[i] = 0;
            }
        }
        glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
        glActiveTexture(prev_active);
    } else {
        for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) s_pc_tc_tex[i] = 0;
    }
    for (int i = 0; i < 32; i++) s_pc_tc_head[i] = -1;
    for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) { s_pc_tc_next[i] = -1; s_pc_tc_bucket[i] = 0xFFu; }
    s_pc_tc_count = 0;
}

void GfxFX_UploadPcTrueColor(int ts_id, uint16_t tpage_id, int w, int h, const uint8_t* rgba) {
    if (ts_id < 0 || ts_id >= GFX_MAX_VLO_SLOTS || w <= 0 || h <= 0 || !rgba) return;
    if (SDL_GL_GetCurrentContext() == NULL) return;
    ensure_pc_tc_init();

    GLint prev_tex = 0, prev_unpack = 4, prev_active = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

    if (s_pc_tc_tex[ts_id] == 0) {
        glGenTextures(1, &s_pc_tc_tex[ts_id]);
        s_pc_tc_count++;
    }
    GLint filt = g_frogger_cfg.bilinear_filter ? GL_LINEAR : GL_NEAREST;
    glBindTexture(GL_TEXTURE_2D, s_pc_tc_tex[ts_id]);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);

    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture(prev_active);

    uint8_t b = (uint8_t)(tpage_id & 0x1Fu);
    if (s_pc_tc_bucket[ts_id] != b) {
        pc_tc_unlink(ts_id);
        s_pc_tc_next[ts_id] = s_pc_tc_head[b];
        s_pc_tc_head[b]     = (int16_t)ts_id;
        s_pc_tc_bucket[ts_id] = b;
    }
}

void GfxFX_UpdatePcTrueColorFilter(int bilinear) {
    if (!s_pc_tc_inited || s_pc_tc_count <= 0) return;
    if (SDL_GL_GetCurrentContext() == NULL) return;
    GLint prev_tex = 0, prev_active = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    GLint filt = bilinear ? GL_LINEAR : GL_NEAREST;
    for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) {
        if (s_pc_tc_tex[i]) {
            glBindTexture(GL_TEXTURE_2D, s_pc_tc_tex[i]);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
        }
    }
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture(prev_active);
}

static void ensure_hd_lookup_init(void) {
    if (!s_hd_lookup_inited) {
        for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) s_hd_id_to_idx[i] = -1;
        s_hd_lookup_inited = 1;
    }
}

void GfxFX_MarkHDTexturesDirty(void) {
    s_hd_scan_dirty = 1;
}

int GfxFX_GetLoadedHDTextureCount(void) {
    return s_hd_tex_count;
}

int GfxFX_HasActiveHDTextures(void) {
    if (g_frogger_cfg.hd_textures && s_hd_tex_count > 0) return 1;
    if (g_frogger_cfg.pc_true_color && s_pc_tc_count > 0) return 1;
    return 0;
}

static void free_all_hd_textures(int has_gl_ctx) {
    ensure_hd_lookup_init();
    if (has_gl_ctx) {
        for (int i = 0; i < s_hd_tex_count; i++) {
            if (s_hd_textures[i].gl_tex) {
                glDeleteTextures(1, &s_hd_textures[i].gl_tex);
            }
        }
    }
    s_hd_tex_count = 0;
    for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) s_hd_id_to_idx[i] = -1;
}

static int parse_hd_filename_ts_id(const char* fname) {
    if (!fname) return -1;
    size_t len = strlen(fname);
    if (len < 5) return -1;
    if (_stricmp(fname + len - 4, ".png") != 0) return -1;

    const char* p = fname;
    if (_strnicmp(p, "tex_", 4) == 0) p += 4;
    if (!isdigit((unsigned char)*p)) return -1;
    long val = 0;
    while (isdigit((unsigned char)*p)) {
        val = val * 10 + (*p - '0');
        if (val >= GFX_MAX_VLO_SLOTS) return -1;
        p++;
    }
    if (_stricmp(p, ".png") != 0) return -1;
    return (int)val;
}

static void scan_hd_dir_win32(const char* dir_path) {
    char pattern[600];
    snprintf(pattern, sizeof(pattern), "%s/*.png", dir_path);
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return;

    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (s_hd_tex_count >= GFX_MAX_HD_TEXTURES) break;
        int ts_id = parse_hd_filename_ts_id(fd.cFileName);
        if (ts_id < 0 || ts_id >= GFX_MAX_VLO_SLOTS) continue;
        if (s_hd_id_to_idx[ts_id] >= 0) continue; /* already loaded (deduplicated) */

        char full_path[640];
        snprintf(full_path, sizeof(full_path), "%s/%s", dir_path, fd.cFileName);
        int w = 0, h_px = 0;
        uint8_t* rgba = FroggerPng_LoadRGBA(full_path, &w, &h_px);
        if (!rgba || w <= 0 || h_px <= 0) {
            free(rgba);
            continue;
        }

        GLuint tex = 0;
        glGenTextures(1, &tex);
        glBindTexture(GL_TEXTURE_2D, tex);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h_px, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        free(rgba);

        int slot = s_hd_tex_count++;
        s_hd_textures[slot].ts_id  = ts_id;
        s_hd_textures[slot].gl_tex = tex;
        s_hd_textures[slot].img_w  = w;
        s_hd_textures[slot].img_h  = h_px;
        s_hd_id_to_idx[ts_id]      = slot;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
}

static void refresh_hd_textures_deferred(void) {
    ensure_hd_lookup_init();
    s_hd_scan_dirty = 0;
    if (!g_frogger_cfg.hd_textures) {
        return;
    }

    GLint prev_tex = 0, prev_unpack = 4, prev_active = GL_TEXTURE0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);

    free_all_hd_textures(1);

    char dir1[560] = { 0 };
    if (g_frogger_cfg.mods_dir[0]) {
        snprintf(dir1, sizeof(dir1), "%s/textures", g_frogger_cfg.mods_dir);
        scan_hd_dir_win32(dir1);
    }
    if (_stricmp(dir1, "mods/textures") != 0) {
        scan_hd_dir_win32("mods/textures");
    }
    if (s_hd_tex_count == 0) {
        scan_hd_dir_win32("../mods/textures");
    }

    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture((GLenum)prev_active);

    if (s_hd_tex_count > 0) {
        printf("[GfxFX] Loaded %d HD texture override(s) from mods/textures/.\n", s_hd_tex_count);
    }
}

void GfxFX_OnVloTextureLoaded(int ts_id, uint16_t tpage_id, uint8_t u0, uint8_t v0,
                              uint16_t w, uint16_t h, int16_t vx, int16_t vy, int16_t vw, int16_t vh) {
    /* Bit-depth-independent VRAM halfword rect overlap eviction (runs even if ts_id >= GFX_MAX_VLO_SLOTS) */
    if (vw > 0 && vh > 0) {
        int nx0 = vx, ny0 = vy, nx1 = vx + vw, ny1 = vy + vh;
        for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) {
            if (i == ts_id || !s_vlo_slots[i].valid) continue;
            int ox0 = s_vlo_slots[i].vx, oy0 = s_vlo_slots[i].vy;
            int ox1 = ox0 + s_vlo_slots[i].vw, oy1 = oy0 + s_vlo_slots[i].vh;
            if (nx0 < ox1 && nx1 > ox0 && ny0 < oy1 && ny1 > oy0) {
                s_vlo_slots[i].valid = 0;
            }
        }
    }
    if (ts_id < 0 || ts_id >= GFX_MAX_VLO_SLOTS) return;
    VloSlotEntry* e = &s_vlo_slots[ts_id];
    e->valid     = (w > 0 && h > 0) ? 1 : 0;
    e->tpage_key = (uint16_t)(tpage_id & 0x19Fu);
    e->u0        = u0;
    e->v0        = v0;
    e->w         = w;
    e->h         = h;
    e->vx        = vx;
    e->vy        = vy;
    e->vw        = vw;
    e->vh        = vh;
}

void GfxFX_OnVloTextureFreed(int ts_id) {
    if (ts_id >= 0 && ts_id < GFX_MAX_VLO_SLOTS) {
        s_vlo_slots[ts_id].valid = 0;
    }
}

void GfxFX_InvalidateVramRect(int16_t vx, int16_t vy, int16_t vw, int16_t vh) {
    if (vw <= 0 || vh <= 0) return;
    int nx0 = vx, ny0 = vy, nx1 = vx + vw, ny1 = vy + vh;
    for (int i = 0; i < GFX_MAX_VLO_SLOTS; i++) {
        if (!s_vlo_slots[i].valid) continue;
        int ox0 = s_vlo_slots[i].vx, oy0 = s_vlo_slots[i].vy;
        int ox1 = ox0 + s_vlo_slots[i].vw, oy1 = oy0 + s_vlo_slots[i].vh;
        if (nx0 < ox1 && nx1 > ox0 && ny0 < oy1 && ny1 > oy0) {
            s_vlo_slots[i].valid = 0;
        }
    }
}

int GfxFX_LookupHDTexture(uint16_t tpage_id, uint8_t minU, uint8_t minV, uint8_t maxU, uint8_t maxV,
                          unsigned* out_gl_tex, uint16_t* out_u0, uint16_t* out_v0,
                          uint16_t* out_w, uint16_t* out_h) {
    uint16_t tp_key = (uint16_t)(tpage_id & 0x19Fu);
    int qminU = (int)minU, qminV = (int)minV;
    int qmaxU = (int)maxU, qmaxV = (int)maxV;

    /* 1. Custom PNG HD texture packs take highest priority when enabled */
    if (g_frogger_cfg.hd_textures && s_hd_tex_count > 0) {
        for (int i = 0; i < s_hd_tex_count; i++) {
            int tid = s_hd_textures[i].ts_id;
            const VloSlotEntry* s = &s_vlo_slots[tid];
            if (!s->valid || s->tpage_key != tp_key) continue;
            int su0 = (int)s->u0, sv0 = (int)s->v0;
            int su1 = su0 + (int)s->w, sv1 = sv0 + (int)s->h;
            if (qminU >= su0 && qmaxU <= su1 && qminV >= sv0 && qmaxV <= sv1) {
                if (out_gl_tex) *out_gl_tex = (unsigned)s_hd_textures[i].gl_tex;
                if (out_u0)     *out_u0     = (uint16_t)su0;
                if (out_v0)     *out_v0     = (uint16_t)sv0;
                if (out_w)      *out_w      = s->w;
                if (out_h)      *out_h      = s->h;
                return 1;
            }
        }
    }

    /* 2. Native 32-bit PC True-Color textures (bucketed by tpage_id & 0x1F) */
    if (g_frogger_cfg.pc_true_color && s_pc_tc_count > 0 && s_pc_tc_inited) {
        uint8_t b = (uint8_t)(tpage_id & 0x1Fu);
        for (int16_t tid = s_pc_tc_head[b]; tid >= 0; tid = s_pc_tc_next[tid]) {
            const VloSlotEntry* s = &s_vlo_slots[tid];
            if (!s->valid || s->tpage_key != tp_key || !s_pc_tc_tex[tid]) continue;
            int su0 = (int)s->u0, sv0 = (int)s->v0;
            int su1 = su0 + (int)s->w, sv1 = sv0 + (int)s->h;
            if (qminU >= su0 && qmaxU <= su1 && qminV >= sv0 && qmaxV <= sv1) {
                if (out_gl_tex) *out_gl_tex = (unsigned)s_pc_tc_tex[tid];
                if (out_u0)     *out_u0     = (uint16_t)su0;
                if (out_v0)     *out_v0     = (uint16_t)sv0;
                if (out_w)      *out_w      = s->w;
                if (out_h)      *out_h      = s->h;
                return 1;
            }
        }
    }
    return 0;
}

/* ============================================================================
 * Shader Compilation & FBO Lifecycle
 * ============================================================================ */
static GLuint compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetShaderInfoLog(sh, sizeof(log), NULL, log);
        printf("[GfxFX] Shader compile error: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static GLuint link_program(const char* vs_src, const char* fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[512];
        glGetProgramInfoLog(prog, sizeof(log), NULL, log);
        printf("[GfxFX] Program link error: %s\n", log);
        glDeleteProgram(prog);
        return 0;
    }
    return prog;
}

static int init_gl_resources(void) {
    if (s_gl_inited) return s_gl_ready;
    s_gl_inited = 1;
    s_gl_ready  = 0;

    glGetIntegerv(GL_MAX_SAMPLES, &s_max_samples);
    if (s_max_samples < 0) s_max_samples = 0;

    glGenVertexArrays(1, &s_quad_vao);
    s_prog_bright    = link_program(s_fs_quad_vs, s_bright_fs);
    s_prog_blur      = link_program(s_fs_quad_vs, s_blur_fs);
    s_prog_shadow    = link_program(s_fs_quad_vs, s_shadow_fs);
    s_prog_composite = link_program(s_fs_quad_vs, s_composite_fs);

    if (!s_quad_vao || !s_prog_bright || !s_prog_blur || !s_prog_shadow || !s_prog_composite) {
        if (s_prog_bright)    { glDeleteProgram(s_prog_bright);    s_prog_bright    = 0; }
        if (s_prog_blur)      { glDeleteProgram(s_prog_blur);      s_prog_blur      = 0; }
        if (s_prog_shadow)    { glDeleteProgram(s_prog_shadow);    s_prog_shadow    = 0; }
        if (s_prog_composite) { glDeleteProgram(s_prog_composite); s_prog_composite = 0; }
        if (s_quad_vao)       { glDeleteVertexArrays(1, &s_quad_vao); s_quad_vao    = 0; }
        return 0;
    }

    s_u_br_scene   = glGetUniformLocation(s_prog_bright, "uScene");
    s_u_br_vpcount = glGetUniformLocation(s_prog_bright, "uVpCount");
    s_u_br_vps     = glGetUniformLocation(s_prog_bright, "uVps");
    s_u_br_theme   = glGetUniformLocation(s_prog_bright, "uTheme");

    s_u_bl_tex = glGetUniformLocation(s_prog_blur, "uTex");
    s_u_bl_dir = glGetUniformLocation(s_prog_blur, "uDir");

    s_u_sh_vpcount = glGetUniformLocation(s_prog_shadow, "uVpCount");
    s_u_sh_vps     = glGetUniformLocation(s_prog_shadow, "uVps");
    s_u_sh_cnt     = glGetUniformLocation(s_prog_shadow, "uShadowCount");
    s_u_sh_posrad  = glGetUniformLocation(s_prog_shadow, "uShadowPosRad");
    s_u_sh_meta    = glGetUniformLocation(s_prog_shadow, "uShadowMeta");

    s_u_cp_scene      = glGetUniformLocation(s_prog_composite, "uScene");
    s_u_cp_bloom      = glGetUniformLocation(s_prog_composite, "uBloom");
    s_u_cp_shadow     = glGetUniformLocation(s_prog_composite, "uShadow");
    s_u_cp_invres     = glGetUniformLocation(s_prog_composite, "uInvRes");
    s_u_cp_aspect     = glGetUniformLocation(s_prog_composite, "uAspect");
    s_u_cp_time       = glGetUniformLocation(s_prog_composite, "uTime");
    s_u_cp_en_water   = glGetUniformLocation(s_prog_composite, "uEnableWater");
    s_u_cp_en_lights  = glGetUniformLocation(s_prog_composite, "uEnableLights");
    s_u_cp_en_bloom   = glGetUniformLocation(s_prog_composite, "uEnableBloom");
    s_u_cp_en_shadows = glGetUniformLocation(s_prog_composite, "uEnableShadows");
    s_u_cp_water_mode = glGetUniformLocation(s_prog_composite, "uWaterMode");
    s_u_cp_vpcount    = glGetUniformLocation(s_prog_composite, "uVpCount");
    s_u_cp_vps        = glGetUniformLocation(s_prog_composite, "uVps");
    s_u_cp_lcnt       = glGetUniformLocation(s_prog_composite, "uLightCount");
    s_u_cp_lposrad    = glGetUniformLocation(s_prog_composite, "uLightPosRad");
    s_u_cp_lcolint    = glGetUniformLocation(s_prog_composite, "uLightColInt");

    s_gl_ready = 1;
    return 1;
}

static void destroy_fbos(void) {
    if (s_msaa_fbo)       { glDeleteFramebuffers(1, &s_msaa_fbo); s_msaa_fbo = 0; }
    if (s_msaa_color_rbo) { glDeleteRenderbuffers(1, &s_msaa_color_rbo); s_msaa_color_rbo = 0; }
    if (s_msaa_ds_rbo)    { glDeleteRenderbuffers(1, &s_msaa_ds_rbo); s_msaa_ds_rbo = 0; }
    if (s_scene_fbo)      { glDeleteFramebuffers(1, &s_scene_fbo); s_scene_fbo = 0; }
    if (s_scene_tex)      { glDeleteTextures(1, &s_scene_tex); s_scene_tex = 0; }
    if (s_scene_ds_rbo)   { glDeleteRenderbuffers(1, &s_scene_ds_rbo); s_scene_ds_rbo = 0; }
    for (int i = 0; i < 2; i++) {
        if (s_bloom_fbo[i]) { glDeleteFramebuffers(1, &s_bloom_fbo[i]); s_bloom_fbo[i] = 0; }
        if (s_bloom_tex[i]) { glDeleteTextures(1, &s_bloom_tex[i]); s_bloom_tex[i] = 0; }
    }
    if (s_shadow_fbo) { glDeleteFramebuffers(1, &s_shadow_fbo); s_shadow_fbo = 0; }
    if (s_shadow_tex) { glDeleteTextures(1, &s_shadow_tex); s_shadow_tex = 0; }
    s_fbo_w = 0;
    s_fbo_h = 0;
    s_fbo_samples = 0;
    s_fbo_req_samples = -1;
}

static int ensure_fbos(int w, int h, int req_samples) {
    int clamped_req = req_samples;
    if (clamped_req > (int)s_max_samples) clamped_req = (int)s_max_samples;
    if (clamped_req < 2) clamped_req = 0;
    int eff_samples = clamped_req;

    if (s_scene_fbo && s_fbo_w == w && s_fbo_h == h && s_fbo_req_samples == clamped_req) {
        return 1;
    }

    destroy_fbos();

    /* 1. Single-sampled Scene FBO (always required when any screen-space FX or MSAA is active) */
    glGenTextures(1, &s_scene_tex);
    glBindTexture(GL_TEXTURE_2D, s_scene_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

    glGenRenderbuffers(1, &s_scene_ds_rbo);
    glBindRenderbuffer(GL_RENDERBUFFER, s_scene_ds_rbo);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, w, h);

    glGenFramebuffers(1, &s_scene_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_scene_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_scene_tex, 0);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, s_scene_ds_rbo);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        printf("[GfxFX] WARNING: Scene FBO incomplete – falling back to Classic PS1 framebuffer.\n");
        destroy_fbos();
        return 0;
    }

    /* 2. Optional Hardware MSAA Renderbuffer FBO (falls back gracefully to s_scene_fbo if unsupported) */
    if (eff_samples >= 2) {
        glGenRenderbuffers(1, &s_msaa_color_rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, s_msaa_color_rbo);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, eff_samples, GL_RGBA8, w, h);

        glGenRenderbuffers(1, &s_msaa_ds_rbo);
        glBindRenderbuffer(GL_RENDERBUFFER, s_msaa_ds_rbo);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, eff_samples, GL_DEPTH24_STENCIL8, w, h);

        glGenFramebuffers(1, &s_msaa_fbo);
        glBindFramebuffer(GL_FRAMEBUFFER, s_msaa_fbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, s_msaa_color_rbo);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, s_msaa_ds_rbo);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            printf("[GfxFX] WARNING: MSAA %dx FBO incomplete – disabling MSAA.\n", eff_samples);
            glDeleteFramebuffers(1, &s_msaa_fbo); s_msaa_fbo = 0;
            glDeleteRenderbuffers(1, &s_msaa_color_rbo); s_msaa_color_rbo = 0;
            glDeleteRenderbuffers(1, &s_msaa_ds_rbo); s_msaa_ds_rbo = 0;
            eff_samples = 0;
        }
    }

    /* 3. Half-res Bloom ping-pong FBOs & Soft Shadow Mask FBO */
    int bw = (w / 2 > 1) ? (w / 2) : 1;
    int bh = (h / 2 > 1) ? (h / 2) : 1;
    for (int i = 0; i < 2; i++) {
        glGenTextures(1, &s_bloom_tex[i]);
        glBindTexture(GL_TEXTURE_2D, s_bloom_tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, bw, bh, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);

        glGenFramebuffers(1, &s_bloom_fbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, s_bloom_fbo[i]);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_bloom_tex[i], 0);
        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            destroy_fbos();
            return 0;
        }
    }

    glGenTextures(1, &s_shadow_tex);
    glBindTexture(GL_TEXTURE_2D, s_shadow_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, bw, bh, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);

    glGenFramebuffers(1, &s_shadow_fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, s_shadow_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, s_shadow_tex, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        destroy_fbos();
        return 0;
    }

    /* Clear freshly allocated scene & MSAA FBOs once to black so uninitialized VRAM never leaks into 4:3 pillarboxes */
    {
        GLfloat prev_cc[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        glGetFloatv(GL_COLOR_CLEAR_VALUE, prev_cc);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glBindFramebuffer(GL_FRAMEBUFFER, s_scene_fbo);
        glClear(GL_COLOR_BUFFER_BIT);
        if (s_msaa_fbo) {
            glBindFramebuffer(GL_FRAMEBUFFER, s_msaa_fbo);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        glClearColor(prev_cc[0], prev_cc[1], prev_cc[2], prev_cc[3]);
    }

    s_fbo_w           = w;
    s_fbo_h           = h;
    s_fbo_samples     = eff_samples;
    s_fbo_req_samples = clamped_req;
    return 1;
}

/* ============================================================================
 * Public Frame Lifecycle Hooks
 * ============================================================================ */
static int needs_scene_fbo(void) {
    return (g_frogger_cfg.msaa_samples >= 2 ||
            g_frogger_cfg.water_reflections ||
            g_frogger_cfg.dynamic_lights ||
            g_frogger_cfg.bloom ||
            g_frogger_cfg.soft_shadows) ? 1 : 0;
}

void GfxFX_BeginScene(int win_w, int win_h) {
    /* Deferred HD texture pack scan/upload (strictly before rendering, state-safe) */
    if (s_hd_scan_dirty && g_frogger_cfg.hd_textures) {
        refresh_hd_textures_deferred();
    }

    /* Zero-impact Classic PS1 fast path */
    if (!needs_scene_fbo() || win_w <= 0 || win_h <= 0) {
        s_frame_fbo_active  = 0;
        s_frame_msaa_active = 0;
        s_active_draw_fbo   = 0;
        return;
    }

    /* Save all GL state that lazy init / FBO creation might touch */
    GLint prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_active = GL_TEXTURE0;
    GLint prev_tex = 0, prev_rbo = 0, prev_unpack = 4;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &prev_rbo);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);

    int ok = init_gl_resources() && ensure_fbos(win_w, win_h, g_frogger_cfg.msaa_samples);

    /* Restore saved non-FBO bindings before returning into GR_BeginScene() */
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prev_rbo);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture((GLenum)prev_active);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindVertexArray((GLuint)prev_vao);
    glUseProgram((GLuint)prev_prog);

    if (!ok) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        s_frame_fbo_active  = 0;
        s_frame_msaa_active = 0;
        s_active_draw_fbo   = 0;
        return;
    }

    /* Latch per-frame state */
    s_frame_fbo_active  = 1;
    s_frame_msaa_active = (s_fbo_samples >= 2 && s_msaa_fbo != 0) ? 1 : 0;
    s_active_draw_fbo   = s_frame_msaa_active ? s_msaa_fbo : s_scene_fbo;
    s_frame_w           = win_w;
    s_frame_h           = win_h;
    s_frame_water_fx    = g_frogger_cfg.water_reflections ? 1 : 0;
    s_frame_lights      = g_frogger_cfg.dynamic_lights ? 1 : 0;
    s_frame_bloom       = g_frogger_cfg.bloom ? 1 : 0;
    s_frame_shadows     = g_frogger_cfg.soft_shadows ? 1 : 0;

    glBindFramebuffer(GL_FRAMEBUFFER, s_active_draw_fbo);
    if (s_frame_msaa_active) {
        glEnable(GL_MULTISAMPLE);
    }

    /* Guarantee pure-black 4:3 pillarbox bars even on live F8 16:9 -> 4:3 toggle */
    if (!g_frogger_cfg.widescreen && win_w * 3 > win_h * 4) {
        int vpW = (win_h * 4) / 3;
        int vpX = (win_w - vpW) / 2;
        if (vpX > 0) {
            GLfloat prev_cc[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
            glGetFloatv(GL_COLOR_CLEAR_VALUE, prev_cc);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glEnable(GL_SCISSOR_TEST);
            glScissor(0, 0, vpX, win_h);
            glClear(GL_COLOR_BUFFER_BIT);
            glScissor(vpX + vpW, 0, win_w - (vpX + vpW), win_h);
            glClear(GL_COLOR_BUFFER_BIT);
            glDisable(GL_SCISSOR_TEST);
            glClearColor(prev_cc[0], prev_cc[1], prev_cc[2], prev_cc[3]);
        }
    }
}

unsigned GfxFX_GetActiveDrawFBO(void) {
    return s_frame_fbo_active ? (unsigned)s_active_draw_fbo : 0u;
}

int GfxFX_IsSceneFBOActive(void) {
    return s_frame_fbo_active;
}

void GfxFX_EndSceneAndComposite(void) {
    if (!s_frame_fbo_active) return;

    const int w = s_frame_w;
    const int h = s_frame_h;
    const int bw = (w / 2 > 1) ? (w / 2) : 1;
    const int bh = (h / 2 > 1) ? (h / 2) : 1;

    /* Gather read-only game state for lights/shadows/water/viewports */
    GfxSceneData scene;
    memset(&scene, 0, sizeof(scene));
    FroggerGame_FillGfxSceneData(&scene, w, h, FroggerWin32_IsWidescreen());

    /* Update animation clock only when NOT locally paused */
    if (!s_perf_freq) s_perf_freq = SDL_GetPerformanceFrequency();
    uint64_t now_t = SDL_GetPerformanceCounter();
    if (s_last_time_ticks > 0 && s_perf_freq > 0) {
        double dt = (double)(now_t - s_last_time_ticks) / (double)s_perf_freq;
        if (dt > 0.0 && dt < 0.1 && !scene.is_locally_paused) {
            s_anim_time += dt;
        }
    }
    s_last_time_ticks = now_t;

    /* Save full OpenGL state */
    GLint prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_active = GL_TEXTURE0;
    GLint prev_tex[4] = { 0, 0, 0, 0 };
    GLint prev_vp[4] = { 0, 0, w, h };
    GLint prev_poly[2] = { GL_FILL, GL_FILL };
    GLint prev_unpack = 4;
    GLint prev_b_srgb = 0, prev_b_drgb = 0, prev_b_sa = 0, prev_b_da = 0;
    GLint prev_b_eq_rgb = 0, prev_b_eq_a = 0;
    GLboolean prev_depth   = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prev_stencil = glIsEnabled(GL_STENCIL_TEST);
    GLboolean prev_cull    = glIsEnabled(GL_CULL_FACE);
    GLboolean prev_blend   = glIsEnabled(GL_BLEND);
    GLboolean prev_msaa    = glIsEnabled(GL_MULTISAMPLE);

    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active);
    for (int u = 0; u < 4; u++) {
        glActiveTexture(GL_TEXTURE0 + u);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex[u]);
    }
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_POLYGON_MODE, prev_poly);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_b_srgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_b_drgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_b_sa);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_b_da);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_b_eq_rgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prev_b_eq_a);

    /* Force clean state for ALL post-FX passes */
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glDisable(GL_MULTISAMPLE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);

    /* Step 1: Resolve MSAA renderbuffer -> s_scene_fbo */
    if (s_frame_msaa_active && s_msaa_fbo) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, s_msaa_fbo);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, s_scene_fbo);
        glBlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }

    float vp_flat[GFX_MAX_VIEWPORTS * 4];
    int vp_count = scene.viewport_count;
    if (vp_count < 1 || vp_count > GFX_MAX_VIEWPORTS) {
        vp_count = 1;
        vp_flat[0] = 0.0f; vp_flat[1] = 0.0f; vp_flat[2] = 1.0f; vp_flat[3] = 1.0f;
    } else {
        for (int i = 0; i < vp_count; i++) {
            vp_flat[i * 4 + 0] = scene.vps[i].x0;
            vp_flat[i * 4 + 1] = scene.vps[i].y0;
            vp_flat[i * 4 + 2] = scene.vps[i].x1;
            vp_flat[i * 4 + 3] = scene.vps[i].y1;
        }
    }

    glBindVertexArray(s_quad_vao);

    /* Step 2: Optional Soft Directional Shadows -> half-res s_shadow_fbo */
    int use_shadows = (s_frame_shadows && scene.is_gameplay && scene.shadow_count > 0) ? 1 : 0;
    if (use_shadows) {
        float sh_posrad[GFX_MAX_SHADOWS * 4];
        float sh_meta[GFX_MAX_SHADOWS * 2];
        int sc = scene.shadow_count;
        if (sc > GFX_MAX_SHADOWS) sc = GFX_MAX_SHADOWS;
        for (int i = 0; i < sc; i++) {
            sh_posrad[i * 4 + 0] = scene.shadows[i].x;
            sh_posrad[i * 4 + 1] = scene.shadows[i].y;
            sh_posrad[i * 4 + 2] = scene.shadows[i].rx;
            sh_posrad[i * 4 + 3] = scene.shadows[i].ry;
            sh_meta[i * 2 + 0]   = scene.shadows[i].alpha;
            sh_meta[i * 2 + 1]   = (float)scene.shadows[i].vp_idx;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, s_shadow_fbo);
        glViewport(0, 0, bw, bh);
        glUseProgram(s_prog_shadow);
        glUniform1i(s_u_sh_vpcount, vp_count);
        glUniform4fv(s_u_sh_vps, vp_count, vp_flat);
        glUniform1i(s_u_sh_cnt, sc);
        glUniform4fv(s_u_sh_posrad, sc, sh_posrad);
        glUniform2fv(s_u_sh_meta, sc, sh_meta);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    /* Step 3: Optional Half-Res 2-Pass Separable Gaussian Bloom (gameplay & Options Pond only) */
    int use_bloom = (s_frame_bloom && (scene.is_gameplay || scene.is_options_pond)) ? 1 : 0;
    if (use_bloom) {
        /* Bright-pass */
        glBindFramebuffer(GL_FRAMEBUFFER, s_bloom_fbo[0]);
        glViewport(0, 0, bw, bh);
        glUseProgram(s_prog_bright);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, s_scene_tex);
        glUniform1i(s_u_br_scene, 0);
        glUniform1i(s_u_br_vpcount, vp_count);
        glUniform4fv(s_u_br_vps, vp_count, vp_flat);
        glUniform1i(s_u_br_theme, scene.is_gameplay ? scene.map_theme : 0);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        /* Horizontal blur */
        glBindFramebuffer(GL_FRAMEBUFFER, s_bloom_fbo[1]);
        glUseProgram(s_prog_blur);
        glBindTexture(GL_TEXTURE_2D, s_bloom_tex[0]);
        glUniform1i(s_u_bl_tex, 0);
        glUniform2f(s_u_bl_dir, 1.0f / (float)bw, 0.0f);
        glDrawArrays(GL_TRIANGLES, 0, 3);

        /* Vertical blur */
        glBindFramebuffer(GL_FRAMEBUFFER, s_bloom_fbo[0]);
        glBindTexture(GL_TEXTURE_2D, s_bloom_tex[1]);
        glUniform2f(s_u_bl_dir, 0.0f, 1.0f / (float)bh);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

    /* Step 4: Determine Water Mode strictly from active gameplay water themes or Options Pond */
    int water_mode = 0;
    if (s_frame_water_fx) {
        if (scene.is_options_pond) {
            water_mode = 1;
        } else if (scene.is_gameplay) {
            /* THEME_CAV=1, THEME_FOR=3, THEME_JUN=4, THEME_ORG=5, THEME_SWP=7, THEME_SUB=9, THEME_VOL=10 */
            switch (scene.map_theme) {
                case 1: case 3: case 4: case 5: case 9: water_mode = 1; break;
                case 7:  water_mode = 2; break;
                case 10: water_mode = 3; break;
                default: water_mode = 0; break; /* DES(2), SKY(8), etc. disabled */
            }
        }
    }

    /* Step 5: Final Composite onto Default Framebuffer 0 */
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, w, h);
    glUseProgram(s_prog_composite);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_scene_tex);
    glUniform1i(s_u_cp_scene, 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, s_bloom_tex[0]);
    glUniform1i(s_u_cp_bloom, 1);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, s_shadow_tex);
    glUniform1i(s_u_cp_shadow, 2);

    glUniform2f(s_u_cp_invres, 1.0f / (float)w, 1.0f / (float)h);
    glUniform1f(s_u_cp_aspect, (float)w / (float)h);
    glUniform1f(s_u_cp_time, (float)s_anim_time);
    glUniform1i(s_u_cp_en_water, water_mode > 0 ? 1 : 0);
    glUniform1i(s_u_cp_en_lights, (s_frame_lights && scene.is_gameplay && scene.light_count > 0) ? 1 : 0);
    glUniform1i(s_u_cp_en_bloom, use_bloom);
    glUniform1i(s_u_cp_en_shadows, use_shadows);
    glUniform1i(s_u_cp_water_mode, water_mode);
    glUniform1i(s_u_cp_vpcount, vp_count);
    glUniform4fv(s_u_cp_vps, vp_count, vp_flat);

    int lcnt = (s_frame_lights && scene.is_gameplay) ? scene.light_count : 0;
    if (lcnt > GFX_MAX_LIGHTS) lcnt = GFX_MAX_LIGHTS;
    glUniform1i(s_u_cp_lcnt, lcnt);
    if (lcnt > 0) {
        float lpos[GFX_MAX_LIGHTS * 4];
        float lcol[GFX_MAX_LIGHTS * 4];
        for (int i = 0; i < lcnt; i++) {
            lpos[i * 4 + 0] = scene.lights[i].x;
            lpos[i * 4 + 1] = scene.lights[i].y;
            lpos[i * 4 + 2] = scene.lights[i].radius;
            lpos[i * 4 + 3] = (float)scene.lights[i].vp_idx;
            lcol[i * 4 + 0] = scene.lights[i].r;
            lcol[i * 4 + 1] = scene.lights[i].g;
            lcol[i * 4 + 2] = scene.lights[i].b;
            lcol[i * 4 + 3] = scene.lights[i].intensity;
        }
        glUniform4fv(s_u_cp_lposrad, lcnt, lpos);
        glUniform4fv(s_u_cp_lcolint, lcnt, lcol);
    }

    glDrawArrays(GL_TRIANGLES, 0, 3);

    /* Leave FBO 0 (READ & DRAW) and GL_SCISSOR_TEST disabled for GR_StoreFrameBuffer & UI_RenderFrame */
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);

    /* Restore all saved GL states */
    glPolygonMode(GL_FRONT_AND_BACK, (GLenum)prev_poly[0]);
    if (prev_depth)   glEnable(GL_DEPTH_TEST);   else glDisable(GL_DEPTH_TEST);
    if (prev_stencil) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
    if (prev_cull)    glEnable(GL_CULL_FACE);    else glDisable(GL_CULL_FACE);
    if (prev_blend)   glEnable(GL_BLEND);        else glDisable(GL_BLEND);
    if (prev_msaa)    glEnable(GL_MULTISAMPLE);  else glDisable(GL_MULTISAMPLE);
    glBlendFuncSeparate((GLenum)prev_b_srgb, (GLenum)prev_b_drgb, (GLenum)prev_b_sa, (GLenum)prev_b_da);
    glBlendEquationSeparate((GLenum)prev_b_eq_rgb, (GLenum)prev_b_eq_a);
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    for (int u = 3; u >= 0; u--) {
        glActiveTexture(GL_TEXTURE0 + u);
        glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex[u]);
    }
    glActiveTexture((GLenum)prev_active);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindVertexArray((GLuint)prev_vao);
    glUseProgram((GLuint)prev_prog);

    /* Synchronize PsyCross shadow caches using -1 sentinels so next frame re-applies cleanly */
    g_PreviousScissorState   = 0;
    g_PreviousOffscreenState = 0;
    g_PreviousShader         = (unsigned)-1;
    g_lastBoundTexture       = (unsigned)-1;
    g_PreviousBlendMode      = -1;
    g_PreviousDepthMode      = -1;
    g_PreviousStencilMode    = -1;

    s_frame_fbo_active  = 0;
    s_frame_msaa_active = 0;
    s_active_draw_fbo   = 0;
}

void GfxFX_CompositeBeforeHUD(void) {
    if (!s_frame_fbo_active) return;
    /* Resolve MSAA and run all 3D post-FX (shadows, water reflections, lights, bloom)
     * into Default Framebuffer 0 BEFORE 2D HUD viewports draw, so HUD sprites never
     * reflect on water, bloom, or receive world shadows. */
    GfxFX_EndSceneAndComposite();
    /* Clear FBO 0 depth AND stencil buffers so subsequent 2D HUD DrawOTag passes cleanly
     * under PsyCross's permanent GL_STENCIL_TEST (GL_NOTEQUAL, 1). */
    GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean prev_dmask   = GL_TRUE;
    GLint     prev_smask   = 0xFF;
    GLint     prev_sclear  = 0;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prev_dmask);
    glGetIntegerv(GL_STENCIL_WRITEMASK, &prev_smask);
    glGetIntegerv(GL_STENCIL_CLEAR_VALUE, &prev_sclear);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glStencilMask(0xFFu);
    glClearDepth(1.0);
    glClearStencil(0);
    glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glClearStencil(prev_sclear);
    glStencilMask((GLuint)prev_smask);
    glDepthMask(prev_dmask);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST);
    g_PreviousScissorState = prev_scissor ? 1 : 0;
}

void GfxFX_Shutdown(void) {
    int has_ctx = (SDL_GL_GetCurrentContext() != NULL) ? 1 : 0;
    free_all_hd_textures(has_ctx);
    free_all_pc_tc_textures(has_ctx);
    if (has_ctx) {
        destroy_fbos();
        if (s_prog_bright)    { glDeleteProgram(s_prog_bright);    s_prog_bright    = 0; }
        if (s_prog_blur)      { glDeleteProgram(s_prog_blur);      s_prog_blur      = 0; }
        if (s_prog_shadow)    { glDeleteProgram(s_prog_shadow);    s_prog_shadow    = 0; }
        if (s_prog_composite) { glDeleteProgram(s_prog_composite); s_prog_composite = 0; }
        if (s_quad_vao)       { glDeleteVertexArrays(1, &s_quad_vao); s_quad_vao    = 0; }
    } else {
        s_msaa_fbo = s_msaa_color_rbo = s_msaa_ds_rbo = 0;
        s_scene_fbo = s_scene_tex = s_scene_ds_rbo = 0;
        s_bloom_fbo[0] = s_bloom_fbo[1] = s_bloom_tex[0] = s_bloom_tex[1] = 0;
        s_shadow_fbo = s_shadow_tex = 0;
        s_prog_bright = s_prog_blur = s_prog_shadow = s_prog_composite = s_quad_vao = 0;
        s_fbo_w = s_fbo_h = s_fbo_samples = 0;
        s_fbo_req_samples = -1;
        s_hd_scan_dirty = 1;
    }
    s_gl_inited        = 0;
    s_gl_ready         = 0;
    s_frame_fbo_active = 0;
    s_active_draw_fbo  = 0;
    memset(s_vlo_slots, 0, sizeof(s_vlo_slots));
}
