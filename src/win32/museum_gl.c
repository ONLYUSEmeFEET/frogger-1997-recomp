/*
 * Phase 3 Bonus & Archive Museum - OpenGL 3.3 Core Gallery & 3D Model Viewer.
 *
 * Kept strictly separate from PS1 mr_all.h / SYSTEM.H so GLAD and SDL2 compile
 * cleanly with zero macro or type collisions. All .XMR/.MOF parsing uses
 * endian-safe raw-byte helpers with strict bounds checking on every offset.
 */
#include "museum_ui.h"
#include "png_load.h"
#include "ui_overlay.h"
#include "PsyX/PsyX_public.h"
#include "PsyX/common/glad.h"
#include <SDL.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const char* FroggerWin32_GetModsDir(void);

/* ============================================================================
 * GL State Save / Restore (matches ui_overlay.c / frog_customizer_gl.c hygiene)
 * ============================================================================ */
typedef struct {
    GLint prog, vao, vbo, fbo, active_tex, tex2d, vp[4], sc[4];
    GLboolean depth_test, depth_mask, cull, blend, scissor;
} MuseumGLState;

static void save_gl_state(MuseumGLState* st) {
    glGetIntegerv(GL_CURRENT_PROGRAM, &st->prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &st->vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &st->vbo);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &st->fbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &st->active_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &st->tex2d);
    glGetIntegerv(GL_VIEWPORT, st->vp);
    glGetIntegerv(GL_SCISSOR_BOX, st->sc);
    st->depth_test = glIsEnabled(GL_DEPTH_TEST);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &st->depth_mask);
    st->cull    = glIsEnabled(GL_CULL_FACE);
    st->blend   = glIsEnabled(GL_BLEND);
    st->scissor = glIsEnabled(GL_SCISSOR_TEST);
}

static void restore_gl_state(const MuseumGLState* st) {
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)st->fbo);
    glViewport(st->vp[0], st->vp[1], st->vp[2], st->vp[3]);
    glScissor(st->sc[0], st->sc[1], st->sc[2], st->sc[3]);
    if (st->scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (st->depth_test) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    glDepthMask(st->depth_mask);
    if (st->cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (st->blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)st->tex2d);
    glActiveTexture((GLenum)st->active_tex);
    glBindVertexArray((GLuint)st->vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)st->vbo);
    glUseProgram((GLuint)st->prog);
}

static void resolve_mod_path(const char* rel_path, char* out, size_t out_sz) {
    const char* mods_dir = FroggerWin32_GetModsDir();
    FILE* f = NULL;
    if (mods_dir && mods_dir[0]) {
        snprintf(out, out_sz, "%s/%s", mods_dir, rel_path);
        f = fopen(out, "rb");
        if (f) { fclose(f); return; }
    }
    snprintf(out, out_sz, "mods/%s", rel_path);
    f = fopen(out, "rb");
    if (f) { fclose(f); return; }
    snprintf(out, out_sz, "../mods/%s", rel_path);
}

static GLuint compile_shader(GLenum type, const char* src) {
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static GLuint link_program(const char* vs_src, const char* fs_src) {
    GLuint vs = compile_shader(GL_VERTEX_SHADER, vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, vs);
    glAttachShader(p, fs);
    glLinkProgram(p);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(p);
        return 0;
    }
    return p;
}

/* Convert virtual UI coordinates (UI_VIRT_W x UI_VIRT_H) to GL viewport pixels */
static void virt_rect_to_gl_px(float vx, float vy, float vw, float vh,
                               int* ox, int* oy, int* ow, int* oh) {
    int win_w = 1280, win_h = 720;
    PsyX_GetScreenSize(&win_w, &win_h);
    if (win_w < 1) win_w = 1280;
    if (win_h < 1) win_h = 720;

    float sx = (float)win_w / (float)UI_VIRT_W;
    float sy = (float)win_h / (float)UI_VIRT_H;
    float scale = (sx < sy) ? sx : sy;
    float ox_f = ((float)win_w - (float)UI_VIRT_W * scale) * 0.5f;
    float oy_f = ((float)win_h - (float)UI_VIRT_H * scale) * 0.5f;

    int px = (int)floorf(ox_f + vx * scale);
    int py_top = (int)floorf(oy_f + vy * scale);
    int pw = (int)ceilf(vw * scale);
    int ph = (int)ceilf(vh * scale);
    int py = win_h - (py_top + ph);
    if (pw < 2) pw = 2;
    if (ph < 2) ph = 2;
    *ox = px; *oy = py; *ow = pw; *oh = ph;
}

/* ============================================================================
 * 1. Archive Gallery PNG Renderer
 * ============================================================================ */
static GLuint s_gal_prog = 0;
static GLuint s_gal_vao  = 0;
static GLuint s_gal_vbo  = 0;
static GLuint s_gal_tex  = 0;
static char   s_gal_loaded[256] = { 0 };
static int    s_gal_w = 0, s_gal_h = 0;

static const char* k_gal_vs =
    "#version 330 core\n"
    "layout(location=0) in vec2 aPos;\n"
    "layout(location=1) in vec2 aUV;\n"
    "out vec2 vUV;\n"
    "void main() {\n"
    "    vUV = aUV;\n"
    "    gl_Position = vec4(aPos, 0.0, 1.0);\n"
    "}\n";

static const char* k_gal_fs =
    "#version 330 core\n"
    "in vec2 vUV;\n"
    "uniform sampler2D uTex;\n"
    "out vec4 FragColor;\n"
    "void main() {\n"
    "    FragColor = texture(uTex, vUV);\n"
    "}\n";

static int ensure_gallery_gl(void) {
    if (s_gal_prog) return 1;
    s_gal_prog = link_program(k_gal_vs, k_gal_fs);
    if (!s_gal_prog) return 0;
    glGenVertexArrays(1, &s_gal_vao);
    glGenBuffers(1, &s_gal_vbo);
    glBindVertexArray(s_gal_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_gal_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(float) * 24, NULL, GL_DYNAMIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);
    return 1;
}

void MuseumGL_DrawGallery(const char* rel_png_path, float vx, float vy, float vw, float vh,
                          int* out_img_w, int* out_img_h) {
    if (out_img_w) *out_img_w = 0;
    if (out_img_h) *out_img_h = 0;
    if (!rel_png_path || !rel_png_path[0] || SDL_GL_GetCurrentContext() == NULL) return;

    MuseumGLState st;
    save_gl_state(&st);
    if (!ensure_gallery_gl()) {
        restore_gl_state(&st);
        return;
    }

    if (strcmp(s_gal_loaded, rel_png_path) != 0) {
        if (s_gal_tex) {
            glDeleteTextures(1, &s_gal_tex);
            s_gal_tex = 0;
        }
        s_gal_w = s_gal_h = 0;
        strncpy(s_gal_loaded, rel_png_path, sizeof(s_gal_loaded) - 1);
        s_gal_loaded[sizeof(s_gal_loaded) - 1] = '\0';

        char full_path[512];
        resolve_mod_path(rel_png_path, full_path, sizeof(full_path));
        int iw = 0, ih = 0;
        unsigned char* rgba = FroggerPng_LoadRGBA(full_path, &iw, &ih);
        if (rgba) {
            if (iw > 0 && ih > 0) {
                glGenTextures(1, &s_gal_tex);
                glActiveTexture(GL_TEXTURE0);
                glBindTexture(GL_TEXTURE_2D, s_gal_tex);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, iw, ih, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
                s_gal_w = iw;
                s_gal_h = ih;
            }
            free(rgba);
        }
    }

    if (out_img_w) *out_img_w = s_gal_w;
    if (out_img_h) *out_img_h = s_gal_h;

    if (s_gal_tex && s_gal_w > 0 && s_gal_h > 0) {
        int gx, gy, gw, gh;
        virt_rect_to_gl_px(vx, vy, vw, vh, &gx, &gy, &gw, &gh);
        /* Preserve image aspect ratio inside target box */
        float box_aspect = (float)gw / (float)gh;
        float img_aspect = (float)s_gal_w / (float)s_gal_h;
        float sx = 1.0f, sy = 1.0f;
        if (img_aspect > box_aspect) {
            sy = box_aspect / img_aspect;
        } else {
            sx = img_aspect / box_aspect;
        }
        float verts[24] = {
            -sx, -sy, 0.0f, 1.0f,
             sx, -sy, 1.0f, 1.0f,
             sx,  sy, 1.0f, 0.0f,
            -sx, -sy, 0.0f, 1.0f,
             sx,  sy, 1.0f, 0.0f,
            -sx,  sy, 0.0f, 0.0f
        };

        glViewport(gx, gy, gw, gh);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

        glUseProgram(s_gal_prog);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, s_gal_tex);
        glUniform1i(glGetUniformLocation(s_gal_prog, "uTex"), 0);
        glBindVertexArray(s_gal_vao);
        glBindBuffer(GL_ARRAY_BUFFER, s_gal_vbo);
        glBufferSubData(GL_ARRAY_BUFFER, 0, sizeof(verts), verts);
        glDrawArrays(GL_TRIANGLES, 0, 6);
    }

    restore_gl_state(&st);
}

/* ============================================================================
 * 2. Safe Raw-Byte Static / Animated .XMR (.MOF) Parser & 3D Model Viewer
 * ============================================================================ */
typedef struct {
    float x, y, z;
    float nx, ny, nz;
    float r, g, b;
} MuseumVert;

static GLuint      s_mdl_prog = 0;
static GLuint      s_mdl_vao  = 0;
static GLuint      s_mdl_vbo  = 0;
static char        s_mdl_loaded[256] = { 0 };
static int         s_mdl_vert_count  = 0;
static int         s_mdl_src_verts   = 0;
static int         s_mdl_src_tris    = 0;
static float       s_mdl_center[3]   = { 0.0f, 0.0f, 0.0f };
static float       s_mdl_radius      = 100.0f;

static const char* k_mdl_vs =
    "#version 330 core\n"
    "layout(location=0) in vec3 aPos;\n"
    "layout(location=1) in vec3 aNrm;\n"
    "layout(location=2) in vec3 aCol;\n"
    "uniform mat4 uMVP;\n"
    "uniform mat3 uNrmMat;\n"
    "out vec3 vNrm;\n"
    "out vec3 vCol;\n"
    "void main() {\n"
    "    vNrm = normalize(uNrmMat * aNrm);\n"
    "    vCol = aCol;\n"
    "    gl_Position = uMVP * vec4(aPos, 1.0);\n"
    "}\n";

static const char* k_mdl_fs =
    "#version 330 core\n"
    "in vec3 vNrm;\n"
    "in vec3 vCol;\n"
    "out vec4 FragColor;\n"
    "void main() {\n"
    "    vec3 n = normalize(vNrm);\n"
    "    vec3 l1 = normalize(vec3(0.45, 0.72, 0.55));\n"
    "    vec3 l2 = normalize(vec3(-0.60, 0.25, -0.40));\n"
    "    float d1 = abs(dot(n, l1));\n"
    "    float d2 = abs(dot(n, l2));\n"
    "    vec3 lit = vCol * (0.42 + 0.62 * d1 + 0.24 * d2);\n"
    "    FragColor = vec4(clamp(lit, 0.0, 1.0), 1.0);\n"
    "}\n";

static uint16_t rd16u(const uint8_t* b, size_t off) {
    return (uint16_t)(b[off] | ((uint16_t)b[off + 1] << 8));
}
static int16_t rd16s(const uint8_t* b, size_t off) {
    return (int16_t)rd16u(b, off);
}
static uint32_t rd32u(const uint8_t* b, size_t off) {
    return (uint32_t)b[off] | ((uint32_t)b[off + 1] << 8) |
           ((uint32_t)b[off + 2] << 16) | ((uint32_t)b[off + 3] << 24);
}

static void push_tri(MuseumVert** arr, int* count, int* cap,
                     const float p0[3], const float p1[3], const float p2[3],
                     float r, float g, float b) {
    if (*count + 3 > *cap) {
        int ncap = (*cap == 0) ? 1024 : (*cap * 2);
        MuseumVert* na = (MuseumVert*)realloc(*arr, (size_t)ncap * sizeof(MuseumVert));
        if (!na) return;
        *arr = na;
        *cap = ncap;
    }
    float ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2];
    float vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
    float nx = uy * vz - uz * vy;
    float ny = uz * vx - ux * vz;
    float nz = ux * vy - uy * vx;
    float len = sqrtf(nx * nx + ny * ny + nz * nz);
    if (len > 1e-5f) { nx /= len; ny /= len; nz /= len; }
    else { nx = 0.0f; ny = 1.0f; nz = 0.0f; }

    MuseumVert* out = &(*arr)[*count];
    out[0].x = p0[0]; out[0].y = p0[1]; out[0].z = p0[2];
    out[1].x = p1[0]; out[1].y = p1[1]; out[1].z = p1[2];
    out[2].x = p2[0]; out[2].y = p2[1]; out[2].z = p2[2];
    for (int k = 0; k < 3; k++) {
        out[k].nx = nx; out[k].ny = ny; out[k].nz = nz;
        out[k].r  = r;  out[k].g  = g;  out[k].b  = b;
    }
    *count += 3;
}

/* Parse a PS1 static MOF (or extract first static MOF from an animated XAR) with strict bounds checks. */
static int parse_mof_bytes(const uint8_t* buf, size_t fsz,
                           MuseumVert** out_verts, int* out_vcount,
                           int* out_src_verts, int* out_src_tris) {
    *out_verts = NULL;
    *out_vcount = 0;
    *out_src_verts = 0;
    *out_src_tris = 0;
    if (!buf || fsz < 16) return 0;

    /* Check if animated MOF (MR_MOF_ANIMATED = 1<<3 = 0x08 at offset 8) */
    uint32_t flags = rd32u(buf, 8);
    if (flags & 0x08u) {
        /* MR_ANIM_HEADER (MR_ANIM.H:313-324): offset 24 = ah_static_files */
        if (fsz < 28) return 0;
        uint32_t sf_off = rd32u(buf, 24);
        if (sf_off > fsz || fsz - sf_off < 4u) return 0;
        uint32_t first_mof_off = rd32u(buf, sf_off);
        if (first_mof_off >= fsz || fsz - first_mof_off < 16) return 0;
        buf += first_mof_off;
        fsz -= first_mof_off;
    }

    uint32_t mm_len   = rd32u(buf, 4);
    uint32_t mm_parts = rd32u(buf, 12);
    if (mm_len > fsz) mm_len = (uint32_t)fsz;
    if (mm_parts == 0 || mm_parts > 64) return 0;

    /* MR_MOF header = 16 bytes, followed by mm_parts * MR_PART (44 bytes each per MR_MOF.H:158-175) */
    const size_t part_sz = 44;
    if (16u + (size_t)mm_parts * part_sz > mm_len) return 0;

    MuseumVert* verts = NULL;
    int vcount = 0, vcap = 0;
    int total_src_verts = 0;

    for (uint32_t pi = 0; pi < mm_parts; pi++) {
        size_t po = 16u + (size_t)pi * part_sz;
        /* MR_PART layout (MR_MOF.H):
         * +0: mp_flags (u16), +2: mp_partcels (u16), +4: mp_verts (u16), +6: mp_norms (u16),
         * +8: mp_prims (u16), +10: mp_hilites (u16),
         * +12: mp_partcel_ptr (u32 offset), +16: mp_prim_ptr (u32 offset) */
        uint16_t n_cels   = rd16u(buf, po + 2);
        uint16_t n_verts  = rd16u(buf, po + 4);
        uint16_t n_prims  = rd16u(buf, po + 8);
        uint32_t cel_off  = rd32u(buf, po + 12);
        uint32_t prim_off = rd32u(buf, po + 16);

        if (n_cels == 0 || n_verts == 0 || n_verts > 4096) continue;
        if (cel_off > mm_len || mm_len - cel_off < 16u) continue;
        /* MR_PARTCEL: +0: mpc_vert_ptr (u32 offset) -> array of MR_SVEC (8 bytes each: vx, vy, vz, pad) */
        uint32_t vert_off = rd32u(buf, cel_off);
        if (vert_off > mm_len || mm_len - vert_off < (size_t)n_verts * 8u) continue;
        total_src_verts += (int)n_verts;

        /* Walk primitive blocks starting at prim_off:
         * MR_MPRIM_HEADER: mp_type (u16), mp_amount (u16) */
        size_t cur = prim_off;
        uint32_t prims_seen = 0;
        while (prims_seen < n_prims && cur + 4u <= mm_len) {
            uint16_t ptype = rd16u(buf, cur);
            uint16_t pamt  = rd16u(buf, cur + 2);
            cur += 4u;
            if (pamt == 0 || pamt > 4096) break;

            /* Exact PS1 MOF primitive sizes from src/api/MR_MOF.H:
             * 0:F3(12B), 1:F4(16B), 2:FT3(24B), 3:FT4(28B),
             * 4:G3(16B), 5:G4(20B), 6:GT3(28B), 7:GT4(36B) */
            size_t stride = 0;
            int is_quad = 0;
            int rgb_off = -1;
            switch (ptype) {
                case 0: stride = 12; is_quad = 0; rgb_off =  8; break; /* MR_MPRIM_F3 */
                case 1: stride = 16; is_quad = 1; rgb_off = 12; break; /* MR_MPRIM_F4 */
                case 2: stride = 24; is_quad = 0; rgb_off = 20; break; /* MR_MPRIM_FT3 */
                case 3: stride = 28; is_quad = 1; rgb_off = 24; break; /* MR_MPRIM_FT4 */
                case 4: stride = 16; is_quad = 0; rgb_off = 12; break; /* MR_MPRIM_G3 */
                case 5: stride = 20; is_quad = 1; rgb_off = 16; break; /* MR_MPRIM_G4 */
                case 6: stride = 28; is_quad = 0; rgb_off = 24; break; /* MR_MPRIM_GT3 */
                case 7: stride = 36; is_quad = 1; rgb_off = 32; break; /* MR_MPRIM_GT4 */
                default: stride = 0; break;
            }
            if (stride == 0 || cur + (size_t)pamt * stride > mm_len) break;

            for (uint16_t k = 0; k < pamt; k++) {
                size_t e = cur + (size_t)k * stride;
                uint16_t i0 = rd16u(buf, e + 0);
                uint16_t i1 = rd16u(buf, e + 2);
                uint16_t i2 = rd16u(buf, e + 4);
                uint16_t i3 = is_quad ? rd16u(buf, e + 6) : 0;
                if (i0 >= n_verts || i1 >= n_verts || i2 >= n_verts || (is_quad && i3 >= n_verts))
                    continue;

                float p0[3], p1[3], p2[3], p3[3];
                /* Flip PS1 -Y up to OpenGL +Y up */
                p0[0] = (float)rd16s(buf, vert_off + i0 * 8u + 0);
                p0[1] = -(float)rd16s(buf, vert_off + i0 * 8u + 2);
                p0[2] = (float)rd16s(buf, vert_off + i0 * 8u + 4);
                p1[0] = (float)rd16s(buf, vert_off + i1 * 8u + 0);
                p1[1] = -(float)rd16s(buf, vert_off + i1 * 8u + 2);
                p1[2] = (float)rd16s(buf, vert_off + i1 * 8u + 4);
                p2[0] = (float)rd16s(buf, vert_off + i2 * 8u + 0);
                p2[1] = -(float)rd16s(buf, vert_off + i2 * 8u + 2);
                p2[2] = (float)rd16s(buf, vert_off + i2 * 8u + 4);

                float cr = 0.78f, cg = 0.72f, cb = 0.56f;
                if (rgb_off >= 0 && e + (size_t)rgb_off + 3u <= mm_len) {
                    uint8_t br = buf[e + rgb_off + 0];
                    uint8_t bg = buf[e + rgb_off + 1];
                    uint8_t bb = buf[e + rgb_off + 2];
                    if ((br | bg | bb) != 0) {
                        /* Textured polys often store neutral 0x80 grey; tint warm sandstone so untextured preview reads clearly */
                        if (ptype == 2 || ptype == 3 || ptype == 6 || ptype == 7) {
                            cr = 0.55f + 0.35f * ((float)br / 255.0f);
                            cg = 0.50f + 0.35f * ((float)bg / 255.0f);
                            cb = 0.38f + 0.30f * ((float)bb / 255.0f);
                        } else {
                            cr = (float)br / 255.0f;
                            cg = (float)bg / 255.0f;
                            cb = (float)bb / 255.0f;
                        }
                    }
                }

                push_tri(&verts, &vcount, &vcap, p0, p1, p2, cr, cg, cb);
                if (is_quad) {
                    p3[0] = (float)rd16s(buf, vert_off + i3 * 8u + 0);
                    p3[1] = -(float)rd16s(buf, vert_off + i3 * 8u + 2);
                    p3[2] = (float)rd16s(buf, vert_off + i3 * 8u + 4);
                    /* PS1 quad winding: (0,1,2) + (1,3,2) */
                    push_tri(&verts, &vcount, &vcap, p1, p3, p2, cr, cg, cb);
                }
            }
            cur += (size_t)pamt * stride;
            prims_seen += pamt;
        }
    }

    *out_verts = verts;
    *out_vcount = vcount;
    *out_src_verts = total_src_verts;
    *out_src_tris = vcount / 3;
    return (vcount > 0) ? 1 : 0;
}

static int ensure_model_gl(void) {
    if (s_mdl_prog) return 1;
    s_mdl_prog = link_program(k_mdl_vs, k_mdl_fs);
    if (!s_mdl_prog) return 0;
    glGenVertexArrays(1, &s_mdl_vao);
    glGenBuffers(1, &s_mdl_vbo);
    glBindVertexArray(s_mdl_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_mdl_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(MuseumVert), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(MuseumVert), (void*)(3 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(MuseumVert), (void*)(6 * sizeof(float)));
    glBindVertexArray(0);
    return 1;
}

static void mat4_mul(float out[16], const float a[16], const float b[16]) {
    float r[16];
    for (int c = 0; c < 4; c++) {
        for (int row = 0; row < 4; row++) {
            r[c * 4 + row] = a[0 * 4 + row] * b[c * 4 + 0] +
                             a[1 * 4 + row] * b[c * 4 + 1] +
                             a[2 * 4 + row] * b[c * 4 + 2] +
                             a[3 * 4 + row] * b[c * 4 + 3];
        }
    }
    memcpy(out, r, sizeof(r));
}

void MuseumGL_DrawModelPreview(const char* rel_xmr_path, float vx, float vy, float vw, float vh,
                               float yaw_rad, float pitch_rad, float zoom_scale,
                               int* out_verts, int* out_tris) {
    if (out_verts) *out_verts = 0;
    if (out_tris)  *out_tris  = 0;
    if (!rel_xmr_path || !rel_xmr_path[0] || SDL_GL_GetCurrentContext() == NULL) return;

    MuseumGLState st;
    save_gl_state(&st);
    if (!ensure_model_gl()) {
        restore_gl_state(&st);
        return;
    }

    if (strcmp(s_mdl_loaded, rel_xmr_path) != 0) {
        s_mdl_vert_count = 0;
        s_mdl_src_verts  = 0;
        s_mdl_src_tris   = 0;
        strncpy(s_mdl_loaded, rel_xmr_path, sizeof(s_mdl_loaded) - 1);
        s_mdl_loaded[sizeof(s_mdl_loaded) - 1] = '\0';

        char full_path[512];
        resolve_mod_path(rel_xmr_path, full_path, sizeof(full_path));
        FILE* f = fopen(full_path, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long fsz = ftell(f);
            fseek(f, 0, SEEK_SET);
            if (fsz > 16 && fsz < 4 * 1024 * 1024) {
                uint8_t* raw = (uint8_t*)malloc((size_t)fsz);
                if (raw) {
                    if (fread(raw, 1, (size_t)fsz, f) == (size_t)fsz) {
                        MuseumVert* mv = NULL;
                        int vc = 0, sv = 0, st_tris = 0;
                        if (parse_mof_bytes(raw, (size_t)fsz, &mv, &vc, &sv, &st_tris) && mv && vc > 0) {
                            float minp[3] = { mv[0].x, mv[0].y, mv[0].z };
                            float maxp[3] = { mv[0].x, mv[0].y, mv[0].z };
                            for (int i = 1; i < vc; i++) {
                                if (mv[i].x < minp[0]) minp[0] = mv[i].x;
                                if (mv[i].y < minp[1]) minp[1] = mv[i].y;
                                if (mv[i].z < minp[2]) minp[2] = mv[i].z;
                                if (mv[i].x > maxp[0]) maxp[0] = mv[i].x;
                                if (mv[i].y > maxp[1]) maxp[1] = mv[i].y;
                                if (mv[i].z > maxp[2]) maxp[2] = mv[i].z;
                            }
                            s_mdl_center[0] = 0.5f * (minp[0] + maxp[0]);
                            s_mdl_center[1] = 0.5f * (minp[1] + maxp[1]);
                            s_mdl_center[2] = 0.5f * (minp[2] + maxp[2]);
                            float dx = maxp[0] - minp[0];
                            float dy = maxp[1] - minp[1];
                            float dz = maxp[2] - minp[2];
                            s_mdl_radius = 0.5f * sqrtf(dx * dx + dy * dy + dz * dz);
                            if (s_mdl_radius < 10.0f) s_mdl_radius = 10.0f;

                            glBindVertexArray(s_mdl_vao);
                            glBindBuffer(GL_ARRAY_BUFFER, s_mdl_vbo);
                            glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)vc * sizeof(MuseumVert)), mv, GL_STATIC_DRAW);
                            s_mdl_vert_count = vc;
                            s_mdl_src_verts  = sv;
                            s_mdl_src_tris   = st_tris;
                        }
                        free(mv);
                    }
                    free(raw);
                }
            }
            fclose(f);
        }
    }

    if (out_verts) *out_verts = s_mdl_src_verts;
    if (out_tris)  *out_tris  = s_mdl_src_tris;

    if (s_mdl_vert_count > 0) {
        int gx, gy, gw, gh;
        virt_rect_to_gl_px(vx, vy, vw, vh, &gx, &gy, &gw, &gh);
        float aspect = (float)gw / (float)gh;
        float fov = 42.0f * 3.14159265f / 180.0f;
        float f = 1.0f / tanf(fov * 0.5f);
        float zn = 0.1f, zf = 200.0f;

        float proj[16] = {
            f / aspect, 0, 0, 0,
            0, f, 0, 0,
            0, 0, (zf + zn) / (zn - zf), -1.0f,
            0, 0, (2.0f * zf * zn) / (zn - zf), 0
        };

        float cy = cosf(yaw_rad), sy = sinf(yaw_rad);
        float cp = cosf(pitch_rad), sp = sinf(pitch_rad);
        float ry_m[16] = {
            cy, 0, -sy, 0,
            0, 1, 0, 0,
            sy, 0, cy, 0,
            0, 0, 0, 1
        };
        float rx_m[16] = {
            1, 0, 0, 0,
            0, cp, sp, 0,
            0, -sp, cp, 0,
            0, 0, 0, 1
        };
        float sc = (1.15f * zoom_scale) / s_mdl_radius;
        float tr_m[16] = {
            sc, 0, 0, 0,
            0, sc, 0, 0,
            0, 0, sc, 0,
            -s_mdl_center[0] * sc, -s_mdl_center[1] * sc, -s_mdl_center[2] * sc, 1
        };
        float view[16] = {
            1, 0, 0, 0,
            0, 1, 0, 0,
            0, 0, 1, 0,
            0, 0, -3.4f, 1
        };
        float rot[16], model[16], mv[16], mvp[16];
        mat4_mul(rot, rx_m, ry_m);
        mat4_mul(model, rot, tr_m);
        mat4_mul(mv, view, model);
        mat4_mul(mvp, proj, mv);

        float nrm[9] = {
            rot[0], rot[1], rot[2],
            rot[4], rot[5], rot[6],
            rot[8], rot[9], rot[10]
        };

        glViewport(gx, gy, gw, gh);
        glEnable(GL_SCISSOR_TEST);
        glScissor(gx, gy, gw, gh);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);
        glDisable(GL_CULL_FACE);
        glDisable(GL_BLEND);

        glUseProgram(s_mdl_prog);
        glUniformMatrix4fv(glGetUniformLocation(s_mdl_prog, "uMVP"), 1, GL_FALSE, mvp);
        glUniformMatrix3fv(glGetUniformLocation(s_mdl_prog, "uNrmMat"), 1, GL_FALSE, nrm);
        glBindVertexArray(s_mdl_vao);
        glDrawArrays(GL_TRIANGLES, 0, s_mdl_vert_count);
    }

    restore_gl_state(&st);
}

void MuseumGL_Shutdown(void) {
    if (SDL_GL_GetCurrentContext() != NULL) {
        if (s_gal_tex)  glDeleteTextures(1, &s_gal_tex);
        if (s_gal_vbo)  glDeleteBuffers(1, &s_gal_vbo);
        if (s_gal_vao)  glDeleteVertexArrays(1, &s_gal_vao);
        if (s_gal_prog) glDeleteProgram(s_gal_prog);
        if (s_mdl_vbo)  glDeleteBuffers(1, &s_mdl_vbo);
        if (s_mdl_vao)  glDeleteVertexArrays(1, &s_mdl_vao);
        if (s_mdl_prog) glDeleteProgram(s_mdl_prog);
    }
    s_gal_tex = s_gal_vbo = s_gal_vao = s_gal_prog = 0;
    s_mdl_vbo = s_mdl_vao = s_mdl_prog = 0;
    s_gal_loaded[0]  = '\0';
    s_mdl_loaded[0]  = '\0';
    s_gal_w = s_gal_h = 0;
    s_mdl_vert_count = s_mdl_src_verts = s_mdl_src_tris = 0;
}
