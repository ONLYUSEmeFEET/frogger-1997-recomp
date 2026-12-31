/*
 * Phase 2C.3 Frog Customizer - OpenGL 3.3 Core Live 3D Spinning Preview,
 * mods/frogs/<pack>/ Directory Discovery (<dirent.h>), and PNG Skin Loading.
 *
 * Kept strictly separate from PS1 mr_all.h / SYSTEM.H so GLAD, SDL2, and <dirent.h>
 * compile cleanly with zero macro or type collisions.
 */
#include "frog_customizer.h"
#include "png_load.h"
#include "ui_overlay.h"
#include "win32_config.h"
#include "PsyX/PsyX_public.h"
#include "PsyX/common/glad.h"
#include <SDL.h>
#include <ctype.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char* FroggerWin32_GetModsDir(void);

/* ============================================================================
 * Mod Pack Discovery (<mods_dir>/frogs/<pack>/)
 * ============================================================================ */
static FrogModPackInfo s_mod_packs[FROG_CUSTOM_MAX_MODS];
static int             s_mod_count   = 0;
static int             s_mods_scanned = 0;

static int ends_with_ci(const char* s, const char* suf) {
    size_t sl = strlen(s), sufl = strlen(suf);
    if (sl < sufl) return 0;
    const char* p = s + (sl - sufl);
    for (size_t i = 0; i < sufl; i++) {
        if (tolower((unsigned char)p[i]) != tolower((unsigned char)suf[i])) return 0;
    }
    return 1;
}

static int is_valid_pack_dirname(const char* name) {
    if (!name || !name[0] || name[0] == '.') return 0;
    size_t len = strlen(name);
    if (len >= FROG_CUSTOM_MOD_NAME_LEN) return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)name[i];
        if (!(isalnum(c) || c == '_' || c == '-')) return 0;
    }
    return 1;
}

static int cmp_mod_pack(const void* a, const void* b) {
    const FrogModPackInfo* pa = (const FrogModPackInfo*)a;
    const FrogModPackInfo* pb = (const FrogModPackInfo*)b;
    return strcmp(pa->name, pb->name);
}

void FrogCustomGL_RescanMods(void) {
    s_mod_count    = 0;
    s_mods_scanned = 1;
    memset(s_mod_packs, 0, sizeof(s_mod_packs));

    const char* mods_root = FroggerWin32_GetModsDir();
    if (!mods_root || !mods_root[0]) mods_root = "mods";

    char frogs_dir[512];
    snprintf(frogs_dir, sizeof(frogs_dir), "%s/frogs", mods_root);

#ifdef _WIN32
    char search_root[560];
    snprintf(search_root, sizeof(search_root), "%s/*", frogs_dir);
    WIN32_FIND_DATAA ffd;
    HANDLE hFind = FindFirstFileA(search_root, &ffd);
    if (hFind == INVALID_HANDLE_VALUE) return;

    do {
        if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (!is_valid_pack_dirname(ffd.cFileName)) continue;

        char pack_dir[512];
        snprintf(pack_dir, sizeof(pack_dir), "%s/%s", frogs_dir, ffd.cFileName);

        FrogModPackInfo info;
        memset(&info, 0, sizeof(info));
        strncpy(info.name, ffd.cFileName, sizeof(info.name) - 1);
        info.name[sizeof(info.name) - 1] = '\0';

        char pack_search[560];
        snprintf(pack_search, sizeof(pack_search), "%s/*", pack_dir);
        WIN32_FIND_DATAA pfd;
        HANDLE hPack = FindFirstFileA(pack_search, &pfd);
        if (hPack == INVALID_HANDLE_VALUE) continue;

        do {
            if (pfd.cFileName[0] == '.') continue;
            if (pfd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;

            char fpath[512];
            snprintf(fpath, sizeof(fpath), "%s/%s", pack_dir, pfd.cFileName);

            if (ends_with_ci(pfd.cFileName, ".obj")) {
                if (!info.has_obj || strcmp(pfd.cFileName, "model.obj") == 0) {
                    info.has_obj = 1;
                    strncpy(info.obj_path, fpath, sizeof(info.obj_path) - 1);
                }
            } else if (ends_with_ci(pfd.cFileName, ".mof") || ends_with_ci(pfd.cFileName, ".xmr")) {
                if (!info.has_mof || strcmp(pfd.cFileName, "model.mof") == 0 || strcmp(pfd.cFileName, "model.xmr") == 0) {
                    info.has_mof = 1;
                    strncpy(info.mof_path, fpath, sizeof(info.mof_path) - 1);
                }
            } else if (ends_with_ci(pfd.cFileName, ".png")) {
                if (!info.has_png || strcmp(pfd.cFileName, "skin.png") == 0) {
                    info.has_png = 1;
                    strncpy(info.png_path, fpath, sizeof(info.png_path) - 1);
                }
            }
        } while (FindNextFileA(hPack, &pfd) != 0);
        FindClose(hPack);

        if (info.has_obj || info.has_mof || info.has_png) {
            s_mod_packs[s_mod_count++] = info;
        }
    } while (FindNextFileA(hFind, &ffd) != 0 && s_mod_count < FROG_CUSTOM_MAX_MODS);
    FindClose(hFind);
#else
    DIR* d = opendir(frogs_dir);
    if (!d) return;

    struct dirent* ent;
    while ((ent = readdir(d)) != NULL && s_mod_count < FROG_CUSTOM_MAX_MODS) {
        if (!is_valid_pack_dirname(ent->d_name)) continue;

        char pack_dir[512];
        snprintf(pack_dir, sizeof(pack_dir), "%s/%s", frogs_dir, ent->d_name);
        struct stat st;
        if (stat(pack_dir, &st) != 0 || !S_ISDIR(st.st_mode)) continue;

        FrogModPackInfo info;
        memset(&info, 0, sizeof(info));
        strncpy(info.name, ent->d_name, sizeof(info.name) - 1);
        info.name[sizeof(info.name) - 1] = '\0';

        DIR* pd = opendir(pack_dir);
        if (!pd) continue;
        struct dirent* fe;
        while ((fe = readdir(pd)) != NULL) {
            if (fe->d_name[0] == '.') continue;
            char fpath[512];
            snprintf(fpath, sizeof(fpath), "%s/%s", pack_dir, fe->d_name);
            struct stat fst;
            if (stat(fpath, &fst) != 0 || S_ISDIR(fst.st_mode)) continue;

            if (ends_with_ci(fe->d_name, ".obj")) {
                if (!info.has_obj || strcmp(fe->d_name, "model.obj") == 0) {
                    info.has_obj = 1;
                    strncpy(info.obj_path, fpath, sizeof(info.obj_path) - 1);
                }
            } else if (ends_with_ci(fe->d_name, ".mof") || ends_with_ci(fe->d_name, ".xmr")) {
                if (!info.has_mof || strcmp(fe->d_name, "model.mof") == 0 || strcmp(fe->d_name, "model.xmr") == 0) {
                    info.has_mof = 1;
                    strncpy(info.mof_path, fpath, sizeof(info.mof_path) - 1);
                }
            } else if (ends_with_ci(fe->d_name, ".png")) {
                if (!info.has_png || strcmp(fe->d_name, "skin.png") == 0) {
                    info.has_png = 1;
                    strncpy(info.png_path, fpath, sizeof(info.png_path) - 1);
                }
            }
        }
        closedir(pd);

        if (info.has_obj || info.has_mof || info.has_png) {
            s_mod_packs[s_mod_count++] = info;
        }
    }
    closedir(d);
#endif

    if (s_mod_count > 1) {
        qsort(s_mod_packs, (size_t)s_mod_count, sizeof(FrogModPackInfo), cmp_mod_pack);
    }
}

int FrogCustomGL_GetModCount(void) {
    if (!s_mods_scanned) FrogCustomGL_RescanMods();
    return s_mod_count;
}

const FrogModPackInfo* FrogCustomGL_GetModInfo(int idx) {
    if (!s_mods_scanned) FrogCustomGL_RescanMods();
    if (idx < 0 || idx >= s_mod_count) return NULL;
    return &s_mod_packs[idx];
}

const FrogModPackInfo* FrogCustomGL_FindModByName(const char* name) {
    if (!name || !name[0]) return NULL;
    if (!s_mods_scanned) FrogCustomGL_RescanMods();
    for (int i = 0; i < s_mod_count; i++) {
        if (strcmp(s_mod_packs[i].name, name) == 0) return &s_mod_packs[i];
    }
    return NULL;
}

uint8_t* FrogCustomGL_LoadPngRGBA(const char* path, int* out_w, int* out_h) {
    return FroggerPng_LoadRGBA(path, out_w, out_h);
}

/* ============================================================================
 * OpenGL 3.3 Core Live Spinning 3D Preview Renderer
 * ============================================================================ */
typedef struct {
    float x, y, z;
    float r, g, b;
    float u, v;
    float tex_flag;
} PreviewGlVert;

typedef struct {
    float z_depth;
    int   tri_idx;
} PreviewSortItem;

static const char* s_prev_vs =
    "#version 330 core\n"
    "layout(location = 0) in vec3 aPos;\n"
    "layout(location = 1) in vec3 aCol;\n"
    "layout(location = 2) in vec2 aUV;\n"
    "layout(location = 3) in float aTexFlag;\n"
    "uniform mat4 uMVP;\n"
    "out vec3 vCol;\n"
    "out vec2 vUV;\n"
    "out float vTexFlag;\n"
    "void main() {\n"
    "    vCol = aCol;\n"
    "    vUV  = aUV;\n"
    "    vTexFlag = aTexFlag;\n"
    "    gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "}\n";

static const char* s_prev_fs =
    "#version 330 core\n"
    "in vec3 vCol;\n"
    "in vec2 vUV;\n"
    "in float vTexFlag;\n"
    "uniform sampler2D uAtlas;\n"
    "out vec4 FragColor;\n"
    "void main() {\n"
    "    vec3 col = (vTexFlag > 0.5) ? (texture(uAtlas, vUV).rgb * vCol) : vCol;\n"
    "    FragColor = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
    "}\n";

static int      s_prev_gl_inited  = 0;
static int      s_prev_gl_ready   = 0;
static GLuint   s_prev_prog       = 0;
static GLuint   s_prev_vao        = 0;
static GLuint   s_prev_vbo        = 0;
static GLuint   s_prev_tex        = 0;
static uint32_t s_prev_tex_gen    = 0;
static GLint    s_prev_u_mvp      = -1;
static GLint    s_prev_u_atlas    = -1;

#define PREV_MAX_VERTS 16384
static PreviewGlVert   s_gl_verts[PREV_MAX_VERTS];
static PreviewSortItem s_sort_items[PREV_MAX_VERTS / 3];

static GLuint compile_prev_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    if (!sh) return 0;
    glShaderSource(sh, 1, &src, NULL);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static int ensure_prev_gl(void) {
    if (s_prev_gl_inited) return s_prev_gl_ready;
    s_prev_gl_inited = 1;
    s_prev_gl_ready  = 0;

    GLuint vs = compile_prev_shader(GL_VERTEX_SHADER, s_prev_vs);
    GLuint fs = compile_prev_shader(GL_FRAGMENT_SHADER, s_prev_fs);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    s_prev_prog = glCreateProgram();
    glAttachShader(s_prev_prog, vs);
    glAttachShader(s_prev_prog, fs);
    glLinkProgram(s_prev_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(s_prev_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(s_prev_prog);
        s_prev_prog = 0;
        return 0;
    }
    s_prev_u_mvp   = glGetUniformLocation(s_prev_prog, "uMVP");
    s_prev_u_atlas = glGetUniformLocation(s_prev_prog, "uAtlas");

    glGenVertexArrays(1, &s_prev_vao);
    glGenBuffers(1, &s_prev_vbo);
    glGenTextures(1, &s_prev_tex);
    if (!s_prev_vao || !s_prev_vbo || !s_prev_tex) {
        if (s_prev_tex) { glDeleteTextures(1, &s_prev_tex); s_prev_tex = 0; }
        if (s_prev_vbo) { glDeleteBuffers(1, &s_prev_vbo); s_prev_vbo = 0; }
        if (s_prev_vao) { glDeleteVertexArrays(1, &s_prev_vao); s_prev_vao = 0; }
        glDeleteProgram(s_prev_prog);
        s_prev_prog = 0;
        return 0;
    }
    glBindTexture(GL_TEXTURE_2D, s_prev_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    s_prev_tex_gen = 0;

    glBindVertexArray(s_prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_prev_vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sizeof(s_gl_verts), NULL, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewGlVert), (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(PreviewGlVert), (const void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(PreviewGlVert), (const void*)(6 * sizeof(float)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(PreviewGlVert), (const void*)(8 * sizeof(float)));

    s_prev_gl_ready = 1;
    return 1;
}

static int cmp_sort_desc(const void* a, const void* b) {
    float za = ((const PreviewSortItem*)a)->z_depth;
    float zb = ((const PreviewSortItem*)b)->z_depth;
    if (za > zb) return -1; /* further away drawn first (larger distance) */
    if (za < zb) return  1;
    return 0;
}

static void mat4_mul(float out[16], const float a[16], const float b[16]) {
    float r[16];
    for (int col = 0; col < 4; col++) {
        for (int row = 0; row < 4; row++) {
            r[col * 4 + row] =
                a[0 * 4 + row] * b[col * 4 + 0] +
                a[1 * 4 + row] * b[col * 4 + 1] +
                a[2 * 4 + row] * b[col * 4 + 2] +
                a[3 * 4 + row] * b[col * 4 + 3];
        }
    }
    memcpy(out, r, sizeof(r));
}

void FrogCustomGL_DrawTriangles3D(const FrogPreviewTri* tris, int tri_count,
                                  const uint8_t* atlas_rgba, int atlas_w, int atlas_h,
                                  uint32_t atlas_gen,
                                  float vx, float vy, float vw, float vh,
                                  float yaw_rad) {
    if (!tris || tri_count <= 0 || vw <= 4.0f || vh <= 4.0f) return;

    int win_w = 0, win_h = 0;
    PsyX_GetScreenSize(&win_w, &win_h);
    if (win_w <= 0 || win_h <= 0) return;

    /* Flush all pending 2D UI quads BEFORE rendering 3D so background panel stays underneath */
    UI_Flush();

    /* Save ALL GL states modified by the 3D preview pass */
    GLint     prev_prog = 0, prev_vao = 0, prev_vbo = 0;
    GLint     prev_active_tex = GL_TEXTURE0, prev_tex0 = 0;
    GLint     prev_vp[4] = { 0, 0, win_w, win_h };
    GLint     prev_sc[4] = { 0, 0, win_w, win_h };
    GLboolean prev_scissor = GL_FALSE, prev_depth = GL_FALSE, prev_cull = GL_FALSE, prev_blend = GL_FALSE;
    GLboolean prev_depth_mask = GL_TRUE;
    GLboolean prev_col_mask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
    GLint     prev_depth_func = GL_LESS, prev_cull_mode = GL_BACK, prev_front_face = GL_CCW;
    GLfloat   prev_depth_clear = 1.0f;

    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex0);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_SCISSOR_BOX, prev_sc);
    prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    prev_depth   = glIsEnabled(GL_DEPTH_TEST);
    prev_cull    = glIsEnabled(GL_CULL_FACE);
    prev_blend   = glIsEnabled(GL_BLEND);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &prev_depth_mask);
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_col_mask);
    glGetIntegerv(GL_DEPTH_FUNC, &prev_depth_func);
    glGetFloatv(GL_DEPTH_CLEAR_VALUE, &prev_depth_clear);
    glGetIntegerv(GL_CULL_FACE_MODE, &prev_cull_mode);
    glGetIntegerv(GL_FRONT_FACE, &prev_front_face);

    if (!ensure_prev_gl()) {
        goto restore_state;
    }

    /* Map virtual UI 960x540 rect to exact OpenGL window pixel rect */
    float sx = (float)win_w / UI_VIRT_W;
    float sy = (float)win_h / UI_VIRT_H;
    float s  = (sx < sy) ? sx : sy;
    float ox = ((float)win_w - UI_VIRT_W * s) * 0.5f;
    float oy = ((float)win_h - UI_VIRT_H * s) * 0.5f;

    int px     = (int)(ox + vx * s);
    int py_top = (int)(oy + vy * s);
    int pw     = (int)(vw * s);
    int ph     = (int)(vh * s);
    int gl_y   = win_h - (py_top + ph);
    if (pw <= 4 || ph <= 4) goto restore_state;

    /* Check depth buffer availability on default framebuffer */
    GLint depth_bits = 0;
    glGetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_DEPTH,
                                          GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE, &depth_bits);

    /* Build camera/model matrices: rotate model by yaw_rad + gentle pitch down 22 deg */
    float cy = cosf(yaw_rad), sy_a = sinf(yaw_rad);
    float pitch = 0.36f; /* slight overhead 3/4 view matching Frogger camera angle */
    float cp = cosf(pitch), sp = sinf(pitch);

    /* Model-View matrix (column-major): R_x(pitch) * R_y(yaw), translated to z = -340 */
    float mv[16] = {
         cy,        sp * sy_a,   cp * sy_a,  0.0f,
         0.0f,      cp,         -sp,         0.0f,
        -sy_a,      sp * cy,     cp * cy,    0.0f,
         0.0f,     -12.0f,      -340.0f,     1.0f
    };

    /* Tight perspective projection (near=80, far=900 for crisp 16-bit/24-bit depth precision) */
    float aspect = (float)pw / (float)ph;
    float fov_rad = 0.68f; /* ~39 deg vertical FOV */
    float f = 1.0f / tanf(fov_rad * 0.5f);
    float zn = 80.0f, zf = 900.0f;
    float proj[16] = {
        f / aspect, 0.0f, 0.0f, 0.0f,
        0.0f,       f,    0.0f, 0.0f,
        0.0f,       0.0f, (zf + zn) / (zn - zf), -1.0f,
        0.0f,       0.0f, (2.0f * zf * zn) / (zn - zf), 0.0f
    };
    float mvp[16];
    mat4_mul(mvp, proj, mv);

    /* Key + fill directional light in view space */
    const float lx = 0.45f, ly = 0.72f, lz = 0.52f;
    int max_tris = PREV_MAX_VERTS / 3;
    int use_tris = (tri_count < max_tris) ? tri_count : max_tris;

    /* If depth_bits == 0, painter-sort triangles back-to-front by view-space centroid Z */
    if (depth_bits <= 0) {
        for (int i = 0; i < use_tris; i++) {
            float mx = (tris[i].p0[0] + tris[i].p1[0] + tris[i].p2[0]) * (1.0f / 3.0f);
            float my = (tris[i].p0[1] + tris[i].p1[1] + tris[i].p2[1]) * (1.0f / 3.0f);
            float mz = (tris[i].p0[2] + tris[i].p1[2] + tris[i].p2[2]) * (1.0f / 3.0f);
            float vz = mv[2] * mx + mv[6] * my + mv[10] * mz + mv[14];
            s_sort_items[i].z_depth = -vz; /* positive distance from camera */
            s_sort_items[i].tri_idx = i;
        }
        qsort(s_sort_items, (size_t)use_tris, sizeof(PreviewSortItem), cmp_sort_desc);
    }

    int vcount = 0;
    for (int i = 0; i < use_tris; i++) {
        const FrogPreviewTri* t = &tris[(depth_bits <= 0) ? s_sort_items[i].tri_idx : i];
        /* Rotate normal into view space for lively turntable shading */
        float nx = mv[0] * t->n[0] + mv[4] * t->n[1] + mv[8]  * t->n[2];
        float ny = mv[1] * t->n[0] + mv[5] * t->n[1] + mv[9]  * t->n[2];
        float nz = mv[2] * t->n[0] + mv[6] * t->n[1] + mv[10] * t->n[2];
        float nl = sqrtf(nx * nx + ny * ny + nz * nz);
        if (nl > 1e-5f) { nx /= nl; ny /= nl; nz /= nl; }
        float ndl = fabsf(nx * lx + ny * ly + nz * lz); /* two-sided key light */
        /* Slightly brighter ambient on textured eyes/markings so pupils & friendly expressions pop */
        float shade = (t->textured > 0.5f) ? (0.62f + 0.45f * ndl) : (0.45f + 0.65f * ndl);
        float cr = t->r * shade; if (cr > 1.0f) cr = 1.0f;
        float cg = t->g * shade; if (cg > 1.0f) cg = 1.0f;
        float cb = t->b * shade; if (cb > 1.0f) cb = 1.0f;
        float tf = t->textured;

        s_gl_verts[vcount++] = (PreviewGlVert){ t->p0[0], t->p0[1], t->p0[2], cr, cg, cb, t->uv0[0], t->uv0[1], tf };
        s_gl_verts[vcount++] = (PreviewGlVert){ t->p1[0], t->p1[1], t->p1[2], cr, cg, cb, t->uv1[0], t->uv1[1], tf };
        s_gl_verts[vcount++] = (PreviewGlVert){ t->p2[0], t->p2[1], t->p2[2], cr, cg, cb, t->uv2[0], t->uv2[1], tf };
    }

    glViewport(px, gl_y, pw, ph);
    glEnable(GL_SCISSOR_TEST);
    glScissor(px, gl_y, pw, ph);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_CULL_FACE); /* double-sided preview so every built-in & mod mesh is 100% visible */
    if (depth_bits > 0) {
        glEnable(GL_DEPTH_TEST);
        glDepthFunc(GL_LESS);
        glDepthMask(GL_TRUE);
        glClearDepth(1.0);
        glClear(GL_DEPTH_BUFFER_BIT);
    } else {
        glDisable(GL_DEPTH_TEST);
    }

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, s_prev_tex);
    if (atlas_rgba && atlas_w > 0 && atlas_h > 0 && atlas_gen != s_prev_tex_gen) {
        GLint prev_unpack = 4;
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, atlas_w, atlas_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, atlas_rgba);
        glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
        s_prev_tex_gen = atlas_gen;
    }

    glUseProgram(s_prev_prog);
    glUniformMatrix4fv(s_prev_u_mvp, 1, GL_FALSE, mvp);
    if (s_prev_u_atlas >= 0) glUniform1i(s_prev_u_atlas, 0);
    glBindVertexArray(s_prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_prev_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(vcount * (int)sizeof(PreviewGlVert)), s_gl_verts);
    glDrawArrays(GL_TRIANGLES, 0, vcount);

restore_state:
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glScissor(prev_sc[0], prev_sc[1], prev_sc[2], prev_sc[3]);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (prev_depth)   glEnable(GL_DEPTH_TEST);   else glDisable(GL_DEPTH_TEST);
    glDepthFunc((GLenum)prev_depth_func);
    glDepthMask(prev_depth_mask);
    glClearDepth((GLdouble)prev_depth_clear);
    if (prev_cull)    glEnable(GL_CULL_FACE);    else glDisable(GL_CULL_FACE);
    glCullFace((GLenum)prev_cull_mode);
    glFrontFace((GLenum)prev_front_face);
    if (prev_blend)   glEnable(GL_BLEND);        else glDisable(GL_BLEND);
    glColorMask(prev_col_mask[0], prev_col_mask[1], prev_col_mask[2], prev_col_mask[3]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex0);
    glActiveTexture((GLenum)prev_active_tex);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindVertexArray((GLuint)prev_vao);
    glUseProgram((GLuint)prev_prog);
}

void FrogCustomGL_Shutdown(void) {
    if (SDL_GL_GetCurrentContext() != NULL) {
        if (s_prev_tex)  { glDeleteTextures(1, &s_prev_tex);     s_prev_tex  = 0; }
        if (s_prev_vbo)  { glDeleteBuffers(1, &s_prev_vbo);      s_prev_vbo  = 0; }
        if (s_prev_vao)  { glDeleteVertexArrays(1, &s_prev_vao); s_prev_vao  = 0; }
        if (s_prev_prog) { glDeleteProgram(s_prev_prog);         s_prev_prog = 0; }
    } else {
        s_prev_tex  = 0;
        s_prev_vbo  = 0;
        s_prev_vao  = 0;
        s_prev_prog = 0;
    }
    s_prev_tex_gen   = 0;
    s_prev_gl_inited = 0;
    s_prev_gl_ready  = 0;
    s_mods_scanned   = 0;
    s_mod_count      = 0;
}
