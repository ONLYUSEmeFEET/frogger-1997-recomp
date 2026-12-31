/*
 * Native OpenGL 3.3 Core HD UI Overlay Renderer & 1997 PC OPT_VRAM.VLO Icon Loader
 * Renders crisp Frogger-themed panels, text, badges, toasts, and authentic 1997 PC
 * 3D-rendered Gamepad/Keyboard/X/1UP-4UP icons over the live 3D pond or gameplay.
 */
#include "ui_overlay.h"
#include "arcade_mode.h"
#include "win32_config.h"
#include "pc_ui_icons_data.h"
#include "PsyX/PsyX_public.h"
#include "PsyX/common/glad.h"
#include <SDL.h>
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * Embedded Crisp 8x8 Bitmap Font (ASCII 32..126)
 * ============================================================================ */
static const uint8_t s_font8x8[95][8] = {
    /* 32 ' ' */ {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00},
    /* 33 '!' */ {0x18,0x3C,0x3C,0x18,0x18,0x00,0x18,0x00},
    /* 34 '"' */ {0x6C,0x6C,0x24,0x00,0x00,0x00,0x00,0x00},
    /* 35 '#' */ {0x6C,0x6C,0xFE,0x6C,0xFE,0x6C,0x6C,0x00},
    /* 36 '$' */ {0x18,0x7E,0xC0,0x7C,0x06,0xFC,0x18,0x00},
    /* 37 '%' */ {0x00,0xC6,0xCC,0x18,0x30,0x66,0xC6,0x00},
    /* 38 '&' */ {0x38,0x6C,0x38,0x76,0xDC,0xCC,0x76,0x00},
    /* 39 '\''*/ {0x18,0x18,0x30,0x00,0x00,0x00,0x00,0x00},
    /* 40 '(' */ {0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0x00},
    /* 41 ')' */ {0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0x00},
    /* 42 '*' */ {0x00,0x66,0x3C,0xFF,0x3C,0x66,0x00,0x00},
    /* 43 '+' */ {0x00,0x18,0x18,0x7E,0x18,0x18,0x00,0x00},
    /* 44 ',' */ {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x30},
    /* 45 '-' */ {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00},
    /* 46 '.' */ {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00},
    /* 47 '/' */ {0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0x00},
    /* 48 '0' */ {0x7C,0xC6,0xCE,0xDE,0xF6,0xE6,0x7C,0x00},
    /* 49 '1' */ {0x18,0x38,0x78,0x18,0x18,0x18,0x7E,0x00},
    /* 50 '2' */ {0x7C,0xC6,0x06,0x1C,0x30,0x66,0xFE,0x00},
    /* 51 '3' */ {0x7C,0xC6,0x06,0x3C,0x06,0xC6,0x7C,0x00},
    /* 52 '4' */ {0x1C,0x3C,0x6C,0xCC,0xFE,0x0C,0x1E,0x00},
    /* 53 '5' */ {0xFE,0xC0,0xFC,0x06,0x06,0xC6,0x7C,0x00},
    /* 54 '6' */ {0x38,0x60,0xC0,0xFC,0xC6,0xC6,0x7C,0x00},
    /* 55 '7' */ {0xFE,0xC6,0x0C,0x18,0x30,0x30,0x30,0x00},
    /* 56 '8' */ {0x7C,0xC6,0xC6,0x7C,0xC6,0xC6,0x7C,0x00},
    /* 57 '9' */ {0x7C,0xC6,0xC6,0x7E,0x06,0x0C,0x78,0x00},
    /* 58 ':' */ {0x00,0x18,0x18,0x00,0x00,0x18,0x18,0x00},
    /* 59 ';' */ {0x00,0x18,0x18,0x00,0x00,0x18,0x18,0x30},
    /* 60 '<' */ {0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0x00},
    /* 61 '=' */ {0x00,0x00,0x7E,0x00,0x00,0x7E,0x00,0x00},
    /* 62 '>' */ {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00},
    /* 63 '?' */ {0x7C,0xC6,0x0C,0x18,0x18,0x00,0x18,0x00},
    /* 64 '@' */ {0x7C,0xC6,0xDE,0xDE,0xDE,0xC0,0x78,0x00},
    /* 65 'A' */ {0x38,0x6C,0xC6,0xFE,0xC6,0xC6,0xC6,0x00},
    /* 66 'B' */ {0xFC,0xC6,0xC6,0xFC,0xC6,0xC6,0xFC,0x00},
    /* 67 'C' */ {0x7C,0xC6,0xC0,0xC0,0xC0,0xC6,0x7C,0x00},
    /* 68 'D' */ {0xF8,0xCC,0xC6,0xC6,0xC6,0xCC,0xF8,0x00},
    /* 69 'E' */ {0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xFE,0x00},
    /* 70 'F' */ {0xFE,0xC0,0xC0,0xF8,0xC0,0xC0,0xC0,0x00},
    /* 71 'G' */ {0x7C,0xC6,0xC0,0xCE,0xC6,0xC6,0x7E,0x00},
    /* 72 'H' */ {0xC6,0xC6,0xC6,0xFE,0xC6,0xC6,0xC6,0x00},
    /* 73 'I' */ {0x7E,0x18,0x18,0x18,0x18,0x18,0x7E,0x00},
    /* 74 'J' */ {0x1E,0x06,0x06,0x06,0xC6,0xC6,0x7C,0x00},
    /* 75 'K' */ {0xC6,0xCC,0xD8,0xF0,0xD8,0xCC,0xC6,0x00},
    /* 76 'L' */ {0xC0,0xC0,0xC0,0xC0,0xC0,0xC0,0xFE,0x00},
    /* 77 'M' */ {0xC6,0xEE,0xFE,0xD6,0xC6,0xC6,0xC6,0x00},
    /* 78 'N' */ {0xC6,0xE6,0xF6,0xFE,0xDE,0xCE,0xC6,0x00},
    /* 79 'O' */ {0x7C,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00},
    /* 80 'P' */ {0xFC,0xC6,0xC6,0xFC,0xC0,0xC0,0xC0,0x00},
    /* 81 'Q' */ {0x7C,0xC6,0xC6,0xC6,0xD6,0xDE,0x7C,0x06},
    /* 82 'R' */ {0xFC,0xC6,0xC6,0xFC,0xD8,0xCC,0xC6,0x00},
    /* 83 'S' */ {0x7C,0xC6,0xC0,0x7C,0x06,0xC6,0x7C,0x00},
    /* 84 'T' */ {0xFE,0x18,0x18,0x18,0x18,0x18,0x18,0x00},
    /* 85 'U' */ {0xC6,0xC6,0xC6,0xC6,0xC6,0xC6,0x7C,0x00},
    /* 86 'V' */ {0xC6,0xC6,0xC6,0xC6,0x6C,0x38,0x10,0x00},
    /* 87 'W' */ {0xC6,0xC6,0xC6,0xD6,0xFE,0xEE,0xC6,0x00},
    /* 88 'X' */ {0xC6,0x6C,0x38,0x38,0x6C,0xC6,0xC6,0x00},
    /* 89 'Y' */ {0xC6,0xC6,0x6C,0x38,0x18,0x18,0x18,0x00},
    /* 90 'Z' */ {0xFE,0x06,0x0C,0x18,0x30,0x60,0xFE,0x00},
    /* 91 '[' */ {0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0x00},
    /* 92 '\' */ {0xC0,0x60,0x30,0x18,0x0C,0x06,0x02,0x00},
    /* 93 ']' */ {0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0x00},
    /* 94 '^' */ {0x10,0x38,0x6C,0xC6,0x00,0x00,0x00,0x00},
    /* 95 '_' */ {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0xFF},
    /* 96 '`' */ {0x30,0x18,0x0C,0x00,0x00,0x00,0x00,0x00},
    /* 97 'a' */ {0x00,0x00,0x78,0x0C,0x7C,0xCC,0x76,0x00},
    /* 98 'b' */ {0xC0,0xC0,0xDC,0xE6,0xC6,0xC6,0xDC,0x00},
    /* 99 'c' */ {0x00,0x00,0x7C,0xC6,0xC0,0xC6,0x7C,0x00},
    /*100 'd' */ {0x06,0x06,0x76,0xCE,0xC6,0xC6,0x76,0x00},
    /*101 'e' */ {0x00,0x00,0x7C,0xC6,0xFE,0xC0,0x7C,0x00},
    /*102 'f' */ {0x1C,0x30,0x7C,0x30,0x30,0x30,0x30,0x00},
    /*103 'g' */ {0x00,0x00,0x76,0xCE,0xC6,0x7E,0x06,0x7C},
    /*104 'h' */ {0xC0,0xC0,0xDC,0xE6,0xC6,0xC6,0xC6,0x00},
    /*105 'i' */ {0x18,0x00,0x38,0x18,0x18,0x18,0x3C,0x00},
    /*106 'j' */ {0x0C,0x00,0x1C,0x0C,0x0C,0x0C,0xCC,0x78},
    /*107 'k' */ {0xC0,0xC0,0xCC,0xD8,0xF0,0xD8,0xCC,0x00},
    /*108 'l' */ {0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0x00},
    /*109 'm' */ {0x00,0x00,0xEC,0xFE,0xD6,0xC6,0xC6,0x00},
    /*110 'n' */ {0x00,0x00,0xDC,0xE6,0xC6,0xC6,0xC6,0x00},
    /*111 'o' */ {0x00,0x00,0x7C,0xC6,0xC6,0xC6,0x7C,0x00},
    /*112 'p' */ {0x00,0x00,0xDC,0xE6,0xC6,0xDC,0xC0,0xC0},
    /*113 'q' */ {0x00,0x00,0x76,0xCE,0xC6,0x7E,0x06,0x06},
    /*114 'r' */ {0x00,0x00,0xDC,0xE6,0xC0,0xC0,0xC0,0x00},
    /*115 's' */ {0x00,0x00,0x7E,0xC0,0x7C,0x06,0xFC,0x00},
    /*116 't' */ {0x30,0x30,0x7C,0x30,0x30,0x34,0x18,0x00},
    /*117 'u' */ {0x00,0x00,0xC6,0xC6,0xC6,0xC6,0x7E,0x00},
    /*118 'v' */ {0x00,0x00,0xC6,0xC6,0x6C,0x38,0x10,0x00},
    /*119 'w' */ {0x00,0x00,0xC6,0xC6,0xD6,0xFE,0x6C,0x00},
    /*120 'x' */ {0x00,0x00,0xC6,0x6C,0x38,0x6C,0xC6,0x00},
    /*121 'y' */ {0x00,0x00,0xC6,0xC6,0xC6,0x7E,0x06,0x7C},
    /*122 'z' */ {0x00,0x00,0xFE,0x0C,0x38,0x60,0xFE,0x00},
    /*123 '{' */ {0x0E,0x18,0x18,0x70,0x18,0x18,0x0E,0x00},
    /*124 '|' */ {0x18,0x18,0x18,0x18,0x18,0x18,0x18,0x00},
    /*125 '}' */ {0x70,0x18,0x18,0x0E,0x18,0x18,0x70,0x00},
    /*126 '~' */ {0x76,0xDC,0x00,0x00,0x00,0x00,0x00,0x00},
};

/* ============================================================================
 * OpenGL Batch State & Shaders
 * ============================================================================ */
typedef struct {
    float x, y;
    float u, v;
    float r, g, b, a;
} UiVertex;

#define UI_MAX_QUADS  8192
#define UI_MAX_VERTS  (UI_MAX_QUADS * 6)

static const char* s_ui_vs_src =
    "#version 330 core\n"
    "layout(location = 0) in vec2 aPos;\n"
    "layout(location = 1) in vec2 aUV;\n"
    "layout(location = 2) in vec4 aCol;\n"
    "out vec2 vUV;\n"
    "out vec4 vCol;\n"
    "uniform vec4 uTransform;\n" /* xy = scale, zw = offset into NDC */
    "void main() {\n"
    "    vUV = aUV;\n"
    "    vCol = aCol;\n"
    "    gl_Position = vec4(aPos.x * uTransform.x + uTransform.z,\n"
    "                       aPos.y * uTransform.y + uTransform.w, 0.0, 1.0);\n"
    "}\n";

static const char* s_ui_fs_src =
    "#version 330 core\n"
    "in vec2 vUV;\n"
    "in vec4 vCol;\n"
    "out vec4 FragColor;\n"
    "uniform sampler2D uTex;\n"
    "uniform int uFontMode;\n"
    "uniform vec4 uOutlineCol;\n"
    "void main() {\n"
    "    vec4 t = texture(uTex, vUV);\n"
    "    if (uFontMode == 1) {\n"
    "        float a = max(t.r, t.g);\n"
    "        if (a <= 0.001) discard;\n"
    "        vec3 rgb = mix(uOutlineCol.rgb, vCol.rgb, t.r);\n"
    "        FragColor = vec4(rgb, a * vCol.a);\n"
    "    } else {\n"
    "        FragColor = t * vCol;\n"
    "    }\n"
    "}\n";

static int             s_ui_inited           = 0;
static GLuint          s_ui_prog             = 0;
static GLint           s_ui_u_transform      = -1;
static GLint           s_ui_u_tex            = -1;
static GLint           s_ui_u_font_mode      = -1;
static GLint           s_ui_u_outline_col    = -1;
static GLuint          s_ui_vao              = 0;
static GLuint          s_ui_vbo              = 0;
static GLuint          s_ui_tex_white        = 0;
static GLuint          s_ui_tex_font         = 0;
static unsigned int    s_vram_font_sig       = 0;
static int             s_vram_font_logged    = 0;
static GLuint          s_ui_icons[UI_ICON_COUNT] = { 0 };
static int             s_ui_pc_icons_ok      = 0;

static UiVertex*       s_ui_verts            = NULL;
static int             s_ui_vert_count       = 0;
static GLuint          s_ui_cur_tex          = 0;
static int             s_ui_cur_font_mode    = 0;
static uint32_t        s_ui_cur_outline_rgba = 0x000000FFu;
static UiOverlayDrawFn s_ui_draw_cb          = NULL;
static UiOverlayDrawFn s_ui_hud_cb           = NULL;

extern int FroggerGame_ExtractStdFont8x8(unsigned char out_glyphs[95][8], unsigned int* out_sig);

/* Toast state (wall-clock timed via SDL_GetPerformanceCounter) */
static char            s_toast_text[256] = { 0 };
static uint64_t        s_toast_end_tick  = 0;
static uint64_t        s_toast_freq      = 0;

/* ============================================================================
 * Self-Contained Bounds-Checked PP20 Decruncher (No MRPP_rev_table dependency)
 * ============================================================================ */
typedef struct {
    const uint8_t* base;
    const uint8_t* ptr;
    uint32_t       shift_in;
    int            counter;
    uint8_t        rev[256];
    int            error;
} Pp20State;

static void pp20_init_rev(Pp20State* st) {
    for (int i = 0; i < 256; i++) {
        uint8_t v = (uint8_t)i;
        uint8_t r = 0;
        for (int b = 0; b < 8; b++) {
            r = (uint8_t)((r << 1) | (v & 1u));
            v >>= 1;
        }
        st->rev[i] = r;
    }
}

static uint32_t pp20_get_bits(Pp20State* st, int num) {
    uint32_t result = 0;
    if (num <= 0 || num > 31) return 0;
    while (num > 0) {
        if (st->counter == 0) {
            if (st->ptr < st->base + 4) {
                st->error = 1;
                return 0;
            }
            uint32_t w = (uint32_t)st->rev[*--st->ptr];
            w = (w << 8) | (uint32_t)st->rev[*--st->ptr];
            w = (w << 8) | (uint32_t)st->rev[*--st->ptr];
            w = (w << 8) | (uint32_t)st->rev[*--st->ptr];
            st->shift_in = w;
            st->counter = 32;
        }
        int take = (num < st->counter) ? num : st->counter;
        result = (result << take) | (st->shift_in >> (32 - take));
        if (take == 32) {
            st->shift_in = 0;
        } else {
            st->shift_in <<= take;
        }
        st->counter -= take;
        num -= take;
    }
    return result;
}

static int pp20_decrunch_safe(const uint8_t* src, size_t packed_len,
                            uint8_t* dst, size_t unpacked_len) {
    if (!src || !dst || packed_len < 16 || unpacked_len < 12) return 0;
    if (src[0] != 'P' || src[1] != 'P' || src[2] != '2' || src[3] != '0') return 0;

    Pp20State st;
    memset(&st, 0, sizeof(st));
    pp20_init_rev(&st);
    st.base = src + 8;
    st.ptr  = src + packed_len - 4;
    uint8_t offset_sizes[4] = { src[4], src[5], src[6], src[7] };

    uint8_t* dst_end = dst + unpacked_len;
    uint8_t* dst_ptr = dst_end;

    int skip = (int)src[packed_len - 1];
    if (skip > 31) return 0;
    if (skip > 16) {
        (void)pp20_get_bits(&st, 16);
        (void)pp20_get_bits(&st, skip - 16);
    } else if (skip > 0) {
        (void)pp20_get_bits(&st, skip);
    }
    if (st.error) return 0;

    while (dst_ptr > dst) {
        if (pp20_get_bits(&st, 1) == 0) {
            uint32_t bytes = 0;
            uint32_t to_add;
            do {
                to_add = pp20_get_bits(&st, 2);
                bytes += to_add;
                if (st.error || bytes > unpacked_len) return 0;
            } while (to_add == 3);

            for (uint32_t i = 0; i <= bytes; i++) {
                if (dst_ptr <= dst) return 0;
                *--dst_ptr = (uint8_t)pp20_get_bits(&st, 8);
                if (st.error) return 0;
            }
            if (dst_ptr == dst) return 1;
        }

        uint32_t idx = pp20_get_bits(&st, 2);
        if (st.error) return 0;
        int n_bits = (int)offset_sizes[idx & 3u];
        if (n_bits <= 0 || n_bits > 20) return 0;

        uint32_t bytes = idx + 1u;
        uint32_t offset = 0;
        if (bytes == 4u) {
            if (pp20_get_bits(&st, 1) == 0)
                offset = pp20_get_bits(&st, 7);
            else
                offset = pp20_get_bits(&st, n_bits);
            uint32_t to_add;
            do {
                to_add = pp20_get_bits(&st, 3);
                bytes += to_add;
                if (st.error || bytes > unpacked_len) return 0;
            } while (to_add == 7);
        } else {
            offset = pp20_get_bits(&st, n_bits);
        }
        if (st.error) return 0;

        for (uint32_t i = 0; i <= bytes; i++) {
            if (dst_ptr <= dst) return 0;
            if ((size_t)(dst_end - dst_ptr) <= (size_t)offset) return 0;
            uint8_t b = dst_ptr[offset];
            *--dst_ptr = b;
        }
    }
    return (dst_ptr == dst) ? 1 : 0;
}

/* ============================================================================
 * 1997 PC Disc ISO9660 + OPT_VRAM.VLO ('2GRP') Icon Loader
 * ============================================================================ */
static uint32_t rd_u32_le(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_u16_le(const uint8_t* p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static int16_t rd_i16_le(const uint8_t* p) {
    return (int16_t)rd_u16_le(p);
}

static int read_iso_sector(FILE* f, uint32_t lba, int sec_sz, int data_off, uint8_t out[2048]) {
    uint64_t off = (uint64_t)lba * (uint64_t)sec_sz + (uint64_t)data_off;
#ifdef _WIN32
    if (_fseeki64(f, (long long)off, SEEK_SET) != 0) return 0;
#else
    if (off > (uint64_t)LONG_MAX) return 0;
    if (fseek(f, (long)off, SEEK_SET) != 0) return 0;
#endif
    return fread(out, 1, 2048, f) == 2048 ? 1 : 0;
}

static int iso_find_entry(FILE* f, int sec_sz, int data_off,
                          uint32_t dir_lba, uint32_t dir_size,
                          const char* name_upper,
                          uint32_t* out_lba, uint32_t* out_size) {
    uint32_t nsec = (dir_size + 2047u) / 2048u;
    if (nsec == 0 || nsec > 64) return 0;
    uint8_t sec[2048];
    size_t target_len = strlen(name_upper);

    for (uint32_t s = 0; s < nsec; s++) {
        if (!read_iso_sector(f, dir_lba + s, sec_sz, data_off, sec)) return 0;
        uint32_t pos = 0;
        while (pos < 2048u) {
            uint8_t rec_len = sec[pos];
            if (rec_len == 0) break;
            if (pos + rec_len > 2048u || rec_len < 34u) break;
            uint8_t name_len = sec[pos + 32];
            if (33u + name_len <= rec_len) {
                const char* entry_name = (const char*)(sec + pos + 33);
                /* Strip optional ";1" ISO9660 version suffix */
                size_t cmp_len = name_len;
                for (size_t k = 0; k < name_len; k++) {
                    if (entry_name[k] == ';') { cmp_len = k; break; }
                }
                if (cmp_len == target_len) {
                    int match = 1;
                    for (size_t k = 0; k < target_len; k++) {
                        if (toupper((unsigned char)entry_name[k]) != name_upper[k]) {
                            match = 0;
                            break;
                        }
                    }
                    if (match) {
                        *out_lba  = rd_u32_le(sec + pos + 2);
                        *out_size = rd_u32_le(sec + pos + 10);
                        return 1;
                    }
                }
            }
            pos += rec_len;
        }
    }
    return 0;
}

static GLuint upload_rgba_texture(const uint8_t* rgba, int w, int h, int linear) {
    GLuint tex = 0;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, linear ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return tex;
}

static int try_load_pc_icons_from_disc(const char* path) {
    if (!path || !path[0]) return 0;
    FILE* f = fopen(path, "rb");
    if (!f) return 0;

    int sec_sz = 0, data_off = 0;
    uint8_t sec[2048];

    /* Detect MODE2/2352 (+24), MODE1/2352 (+16), or raw ISO/2048 (+0) via PVD "CD001" */
    if (read_iso_sector(f, 16, 2352, 24, sec) && memcmp(sec + 1, "CD001", 5) == 0) {
        sec_sz = 2352; data_off = 24;
    } else if (read_iso_sector(f, 16, 2048, 0, sec) && memcmp(sec + 1, "CD001", 5) == 0) {
        sec_sz = 2048; data_off = 0;
    } else if (read_iso_sector(f, 16, 2352, 16, sec) && memcmp(sec + 1, "CD001", 5) == 0) {
        sec_sz = 2352; data_off = 16;
    } else {
        fclose(f);
        return 0;
    }

    uint32_t root_lba  = rd_u32_le(sec + 156 + 2);
    uint32_t root_size = rd_u32_le(sec + 156 + 10);
    uint32_t frog_lba = 0, frog_size = 0;
    uint32_t mwd_lba = 35979, mwd_size = 16766976;

    if (iso_find_entry(f, sec_sz, data_off, root_lba, root_size, "FROGGER", &frog_lba, &frog_size)) {
        (void)iso_find_entry(f, sec_sz, data_off, frog_lba, frog_size, "FROGPSX.MWD", &mwd_lba, &mwd_size);
    }

    /* PACKED\OPT_VRAM.VLO lives at MWD sector 129 (121,680 bytes PP20 packed) */
    const uint32_t opt_vlo_mwd_sec = 129u;
    const size_t   opt_vlo_packed  = 121680u;
    const uint32_t opt_vlo_nsec    = (uint32_t)((opt_vlo_packed + 2047u) / 2048u);

    uint8_t* packed = (uint8_t*)malloc((size_t)opt_vlo_nsec * 2048u);
    if (!packed) { fclose(f); return 0; }

    int read_ok = 1;
    for (uint32_t s = 0; s < opt_vlo_nsec; s++) {
        if (!read_iso_sector(f, mwd_lba + opt_vlo_mwd_sec + s, sec_sz, data_off, packed + (size_t)s * 2048u)) {
            read_ok = 0;
            break;
        }
    }
    fclose(f);

    if (!read_ok || memcmp(packed, "PP20", 4) != 0) {
        free(packed);
        return 0;
    }

    uint32_t unpacked_len = ((uint32_t)packed[opt_vlo_packed - 4] << 16) |
                            ((uint32_t)packed[opt_vlo_packed - 3] << 8)  |
                            ((uint32_t)packed[opt_vlo_packed - 2]);
    if (unpacked_len < 12u || unpacked_len > 4u * 1024u * 1024u) {
        free(packed);
        return 0;
    }

    uint8_t* vlo = (uint8_t*)malloc(unpacked_len);
    if (!vlo) {
        free(packed);
        return 0;
    }

    int dec_ok = pp20_decrunch_safe(packed, opt_vlo_packed, vlo, unpacked_len);
    free(packed);
    if (!dec_ok || memcmp(vlo, "2GRP", 4) != 0) {
        free(vlo);
        return 0;
    }

    uint32_t count        = rd_u32_le(vlo + 4);
    uint32_t table_offset = rd_u32_le(vlo + 8);
    if (table_offset > unpacked_len || count > (unpacked_len - table_offset) / 24u) {
        free(vlo);
        return 0;
    }

    /* Exact verified PC OPT_VRAM.VLO IDs */
    static const uint16_t k_ids[UI_ICON_COUNT] = {
        1793, /* UI_ICON_KEYBOARD (164x104) */
        1794, /* UI_ICON_GAMEPAD  (164x104) */
        1799, /* UI_ICON_NONE     (164x104) */
        1795, /* UI_ICON_1UP      (32x16)   */
        1798, /* UI_ICON_2UP      (32x16)   */
        1797, /* UI_ICON_3UP      (32x16)   */
        1796  /* UI_ICON_4UP      (34x16)   */
    };

    GLuint tmp_icons[UI_ICON_COUNT] = { 0 };
    int loaded_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t* hdr = vlo + table_offset + i * 24u;
        /* MR_TXSETUP: ts_vram_rect = {x(0), y(2), w(4), h(6)}, ts_vram_offset(8), ts_id(12) */
        int16_t  w        = rd_i16_le(hdr + 4);
        int16_t  h        = rd_i16_le(hdr + 6);
        uint32_t data_off_vlo = rd_u32_le(hdr + 8);
        uint16_t tex_id   = rd_u16_le(hdr + 12);

        int slot = -1;
        for (int s = 0; s < UI_ICON_COUNT; s++) {
            if (k_ids[s] == tex_id) { slot = s; break; }
        }
        if (slot < 0 || tmp_icons[slot] != 0) continue;
        if (w <= 0 || h <= 0 || w > 512 || h > 512) continue;
        size_t nbytes = (size_t)w * (size_t)h * 4u;
        if (data_off_vlo > unpacked_len || nbytes > unpacked_len - data_off_vlo) continue;

        uint8_t* rgba = (uint8_t*)malloc(nbytes);
        if (!rgba) continue;
        const uint8_t* src_px = vlo + data_off_vlo;
        size_t npix = (size_t)w * (size_t)h;
        for (size_t p = 0; p < npix; p++) {
            /* PC VLO pixel layout: [0, B, G, R]; pure black is transparent */
            uint8_t b = src_px[p * 4u + 1u];
            uint8_t g = src_px[p * 4u + 2u];
            uint8_t r = src_px[p * 4u + 3u];
            rgba[p * 4u + 0u] = r;
            rgba[p * 4u + 1u] = g;
            rgba[p * 4u + 2u] = b;
            rgba[p * 4u + 3u] = (r | g | b) ? 255u : 0u;
        }

        int linear = (slot <= UI_ICON_NONE) ? 1 : 0;
        tmp_icons[slot] = upload_rgba_texture(rgba, w, h, linear);
        free(rgba);
        loaded_count++;
    }

    free(vlo);
    if (loaded_count == UI_ICON_COUNT) {
        for (int s = 0; s < UI_ICON_COUNT; s++) {
            s_ui_icons[s] = tmp_icons[s];
        }
        printf("[UI] Loaded authentic 1997 PC OPT_VRAM.VLO device & 1UP-4UP art from %s\n", path);
        fflush(stdout);
        return 1;
    }
    for (int s = 0; s < UI_ICON_COUNT; s++) {
        if (tmp_icons[s]) glDeleteTextures(1, &tmp_icons[s]);
    }
    return 0;
}

/* Clean procedural fallback icons when no PC disc is present */
static void put_px(uint8_t* buf, int w, int h, int x, int y, uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    size_t idx = ((size_t)y * (size_t)w + (size_t)x) * 4u;
    buf[idx + 0] = r; buf[idx + 1] = g; buf[idx + 2] = b; buf[idx + 3] = a;
}

static void fill_rect_px(uint8_t* buf, int w, int h, int x0, int y0, int rw, int rh,
                         uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    for (int y = y0; y < y0 + rh; y++)
        for (int x = x0; x < x0 + rw; x++)
            put_px(buf, w, h, x, y, r, g, b, a);
}

static void draw_glyph_px(uint8_t* buf, int w, int h, int x0, int y0, char c,
                          uint8_t r, uint8_t g, uint8_t b) {
    int idx = (int)(unsigned char)c - 32;
    if (idx < 0 || idx >= 95) return;
    for (int row = 0; row < 8; row++) {
        uint8_t bits = s_font8x8[idx][row];
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80u >> col)) {
                put_px(buf, w, h, x0 + col, y0 + row, r, g, b, 255);
            }
        }
    }
}

static void create_fallback_icons(void) {
    /* Keyboard fallback (82x52) */
    if (!s_ui_icons[UI_ICON_KEYBOARD]) {
        int w = 82, h = 52;
        uint8_t* px = (uint8_t*)calloc((size_t)w * (size_t)h * 4u, 1);
        if (px) {
            fill_rect_px(px, w, h, 4, 12, 74, 30, 38, 128, 64, 255);
            fill_rect_px(px, w, h, 6, 14, 70, 26, 20, 74, 42, 255);
            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 10; c++) {
                    fill_rect_px(px, w, h, 9 + c * 6, 17 + r * 6, 5, 4, 232, 204, 72, 255);
                }
            }
            fill_rect_px(px, w, h, 22, 35, 38, 4, 245, 220, 96, 255);
            s_ui_icons[UI_ICON_KEYBOARD] = upload_rgba_texture(px, w, h, 1);
            free(px);
        }
    }
    /* Gamepad fallback (82x52) */
    if (!s_ui_icons[UI_ICON_GAMEPAD]) {
        int w = 82, h = 52;
        uint8_t* px = (uint8_t*)calloc((size_t)w * (size_t)h * 4u, 1);
        if (px) {
            fill_rect_px(px, w, h, 12, 14, 58, 22, 42, 138, 68, 255);
            fill_rect_px(px, w, h, 8,  20, 18, 22, 32, 112, 54, 255);
            fill_rect_px(px, w, h, 56, 20, 18, 22, 32, 112, 54, 255);
            fill_rect_px(px, w, h, 18, 21, 10, 4,  245, 216, 76, 255);
            fill_rect_px(px, w, h, 21, 18, 4,  10, 245, 216, 76, 255);
            fill_rect_px(px, w, h, 56, 19, 4,  4,  235, 76,  76, 255);
            fill_rect_px(px, w, h, 62, 23, 4,  4,  76,  210, 245, 255);
            fill_rect_px(px, w, h, 56, 27, 4,  4,  120, 240, 110, 255);
            fill_rect_px(px, w, h, 50, 23, 4,  4,  245, 220, 80, 255);
            s_ui_icons[UI_ICON_GAMEPAD] = upload_rgba_texture(px, w, h, 1);
            free(px);
        }
    }
    /* Red X fallback (82x52) */
    if (!s_ui_icons[UI_ICON_NONE]) {
        int w = 82, h = 52;
        uint8_t* px = (uint8_t*)calloc((size_t)w * (size_t)h * 4u, 1);
        if (px) {
            for (int y = 8; y < 44; y++) {
                int dx = (y - 8) * 36 / 36;
                fill_rect_px(px, w, h, 21 + dx, y, 6, 2, 220, 48, 48, 255);
                fill_rect_px(px, w, h, 55 - dx, y, 6, 2, 220, 48, 48, 255);
            }
            s_ui_icons[UI_ICON_NONE] = upload_rgba_texture(px, w, h, 1);
            free(px);
        }
    }
    /* 1UP..4UP badges fallback (32x16) */
    for (int p = 0; p < 4; p++) {
        UiIconId id = (UiIconId)(UI_ICON_1UP + p);
        if (!s_ui_icons[id]) {
            int w = 32, h = 16;
            uint8_t* px = (uint8_t*)calloc((size_t)w * (size_t)h * 4u, 1);
            if (px) {
                char label[4] = { (char)('1' + p), 'U', 'P', '\0' };
                for (int c = 0; c < 3; c++) {
                    draw_glyph_px(px, w, h, 4 + c * 8, 4, label[c], 255, 220, 64);
                }
                s_ui_icons[id] = upload_rgba_texture(px, w, h, 0);
                free(px);
            }
        }
    }
}

/* ============================================================================
 * GL Shader & Atlas Helpers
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
        fprintf(stderr, "[UI] Shader compile error: %s\n", log);
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

static void build_font_atlas_from_8x8(const uint8_t glyphs[95][8]) {
    /* 16 cols x 6 rows of 12x12 padded cells = 192x72 RGBA8 texture.
     * R = glyph fill mask, G = 1px 8-neighbor outline mask.
     * Each 8x8 glyph sits at (+2, +2) inside its cell leaving 1px transparent safety margin. */
    const int cell = 12;
    const int aw = 16 * cell; /* 192 */
    const int ah = 6 * cell;  /* 72 */
    uint8_t* px = (uint8_t*)calloc((size_t)aw * (size_t)ah * 4u, 1);
    if (!px) return;

    for (int g = 0; g < 95; g++) {
        int gx = (g % 16) * cell;
        int gy = (g / 16) * cell;
        /* 1. Write R = lit glyph pixels at (+2, +2) */
        for (int row = 0; row < 8; row++) {
            uint8_t bits = glyphs[g][row];
            for (int col = 0; col < 8; col++) {
                if (bits & (0x80u >> col)) {
                    put_px(px, aw, ah, gx + 2 + col, gy + 2 + row, 255, 0, 0, 255);
                }
            }
        }
        /* 2. Write G = 8-neighbor outline mask inside [1..10, 1..10] */
        for (int cy = 1; cy <= 10; cy++) {
            for (int cx = 1; cx <= 10; cx++) {
                int hit = 0;
                for (int dy = -1; dy <= 1 && !hit; dy++) {
                    int ry = cy + dy - 2;
                    if (ry < 0 || ry >= 8) continue;
                    uint8_t bits = glyphs[g][ry];
                    for (int dx = -1; dx <= 1; dx++) {
                        int rx = cx + dx - 2;
                        if (rx < 0 || rx >= 8) continue;
                        if (bits & (0x80u >> rx)) {
                            hit = 1;
                            break;
                        }
                    }
                }
                if (hit) {
                    size_t off = ((size_t)(gy + cy) * (size_t)aw + (size_t)(gx + cx)) * 4u;
                    px[off + 1] = 255;
                    px[off + 3] = 255;
                }
            }
        }
    }

    if (s_ui_tex_font) {
        glBindTexture(GL_TEXTURE_2D, s_ui_tex_font);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, aw, ah, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    } else {
        s_ui_tex_font = upload_rgba_texture(px, aw, ah, 0);
        glBindTexture(GL_TEXTURE_2D, s_ui_tex_font);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }
    free(px);
}

static void create_font_atlas(void) {
    s_vram_font_sig = 0;
    build_font_atlas_from_8x8(s_font8x8);
}

static int load_embedded_pc_icons(void) {
    GLuint tmp_icons[UI_ICON_COUNT] = { 0 };
    int loaded = 0;
    for (int s = 0; s < UI_ICON_COUNT; s++) {
        int w = g_pc_ui_icons[s].width;
        int h = g_pc_ui_icons[s].height;
        const uint8_t* rle = g_pc_ui_icons[s].rle;
        uint32_t rle_len = g_pc_ui_icons[s].rle_len;
        if (w <= 0 || h <= 0 || !rle || rle_len == 0) continue;

        size_t npix = (size_t)w * (size_t)h;
        uint8_t* rgba = (uint8_t*)calloc(npix * 4u, 1);
        if (!rgba) continue;

        uint32_t pos = 0;
        size_t px = 0;
        while (pos < rle_len && px < npix) {
            uint8_t cmd = rle[pos++];
            if ((cmd & 0x80u) == 0u) {
                size_t run = (size_t)cmd + 1u;
                px += run;
            } else {
                size_t run = (size_t)(cmd & 0x7Fu) + 1u;
                for (size_t k = 0; k < run && px < npix && pos + 3u <= rle_len; k++) {
                    rgba[px * 4u + 0u] = rle[pos++];
                    rgba[px * 4u + 1u] = rle[pos++];
                    rgba[px * 4u + 2u] = rle[pos++];
                    rgba[px * 4u + 3u] = 255u;
                    px++;
                }
            }
        }

        int linear = (s <= UI_ICON_NONE) ? 1 : 0;
        tmp_icons[s] = upload_rgba_texture(rgba, w, h, linear);
        free(rgba);
        if (tmp_icons[s]) loaded++;
    }

    if (loaded == UI_ICON_COUNT) {
        for (int s = 0; s < UI_ICON_COUNT; s++) {
            s_ui_icons[s] = tmp_icons[s];
        }
        printf("[UI] Loaded built-in 1997 PC OPT_VRAM.VLO device & 1UP-4UP art.\n");
        fflush(stdout);
        return 1;
    }
    for (int s = 0; s < UI_ICON_COUNT; s++) {
        if (tmp_icons[s]) glDeleteTextures(1, &tmp_icons[s]);
    }
    return 0;
}

void UI_Init(void) {
    if (s_ui_inited) return;
    s_ui_inited = 1;

    GLint prev_tex = 0, prev_vbo = 0, prev_vao = 0, prev_unpack = 4;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);

    GLuint vs = compile_shader(GL_VERTEX_SHADER, s_ui_vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, s_ui_fs_src);
    if (vs && fs) {
        s_ui_prog = glCreateProgram();
        glAttachShader(s_ui_prog, vs);
        glAttachShader(s_ui_prog, fs);
        glLinkProgram(s_ui_prog);
        GLint ok = 0;
        glGetProgramiv(s_ui_prog, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[512];
            glGetProgramInfoLog(s_ui_prog, sizeof(log), NULL, log);
            fprintf(stderr, "[UI] Shader link error: %s\n", log);
            glDeleteProgram(s_ui_prog);
            s_ui_prog = 0;
        }
    }
    if (vs) glDeleteShader(vs);
    if (fs) glDeleteShader(fs);

    if (s_ui_prog) {
        s_ui_u_transform   = glGetUniformLocation(s_ui_prog, "uTransform");
        s_ui_u_tex         = glGetUniformLocation(s_ui_prog, "uTex");
        s_ui_u_font_mode   = glGetUniformLocation(s_ui_prog, "uFontMode");
        s_ui_u_outline_col = glGetUniformLocation(s_ui_prog, "uOutlineCol");
    }

    glGenVertexArrays(1, &s_ui_vao);
    glGenBuffers(1, &s_ui_vbo);
    glBindVertexArray(s_ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_ui_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(UiVertex) * UI_MAX_VERTS, NULL, GL_STREAM_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(UiVertex), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(UiVertex), (void*)(2 * sizeof(float)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(UiVertex), (void*)(4 * sizeof(float)));

    uint8_t white[4] = { 255, 255, 255, 255 };
    s_ui_tex_white = upload_rgba_texture(white, 1, 1, 0);
    create_font_atlas();

    s_ui_verts = (UiVertex*)malloc(sizeof(UiVertex) * UI_MAX_VERTS);

    /* Load authentic 1997 PC OPT_VRAM.VLO device & 1UP-4UP art (disc first, then built-in PC art) */
    s_ui_pc_icons_ok = 0;
    if (g_frogger_cfg.disc_image[0]) {
        s_ui_pc_icons_ok = try_load_pc_icons_from_disc(g_frogger_cfg.disc_image);
    }
    if (!s_ui_pc_icons_ok && g_frogger_cfg.pc_disc_image[0] &&
        _stricmp(g_frogger_cfg.pc_disc_image, "none") != 0) {
        s_ui_pc_icons_ok = try_load_pc_icons_from_disc(g_frogger_cfg.pc_disc_image);
    }
    if (!s_ui_pc_icons_ok) {
        s_ui_pc_icons_ok = load_embedded_pc_icons();
    }
    create_fallback_icons();

    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindVertexArray((GLuint)prev_vao);
}

void UI_Shutdown(void) {
    if (s_ui_verts) {
        free(s_ui_verts);
        s_ui_verts = NULL;
    }
    s_ui_vert_count = 0;
    s_ui_draw_cb    = NULL;
    s_ui_hud_cb     = NULL;

    if (s_ui_inited && SDL_GL_GetCurrentContext() != NULL) {
        extern void MuseumGL_Shutdown(void);
        MuseumGL_Shutdown();
        if (s_ui_tex_white) { glDeleteTextures(1, &s_ui_tex_white); s_ui_tex_white = 0; }
        if (s_ui_tex_font)  { glDeleteTextures(1, &s_ui_tex_font);  s_ui_tex_font  = 0; }
        for (int i = 0; i < UI_ICON_COUNT; i++) {
            if (s_ui_icons[i]) { glDeleteTextures(1, &s_ui_icons[i]); s_ui_icons[i] = 0; }
        }
        if (s_ui_vbo)  { glDeleteBuffers(1, &s_ui_vbo);       s_ui_vbo  = 0; }
        if (s_ui_vao)  { glDeleteVertexArrays(1, &s_ui_vao);  s_ui_vao  = 0; }
        if (s_ui_prog) { glDeleteProgram(s_ui_prog);          s_ui_prog = 0; }
    } else {
        s_ui_tex_white = 0;
        s_ui_tex_font  = 0;
        memset(s_ui_icons, 0, sizeof(s_ui_icons));
        s_ui_vbo  = 0;
        s_ui_vao  = 0;
        s_ui_prog = 0;
    }
    s_ui_inited      = 0;
    s_ui_pc_icons_ok = 0;
}

int UI_ArePCIconsLoaded(void) {
    return s_ui_pc_icons_ok;
}

void UI_SetActiveDrawCallback(UiOverlayDrawFn fn) {
    s_ui_draw_cb = fn;
}

void UI_SetHudDrawCallback(UiOverlayDrawFn fn) {
    s_ui_hud_cb = fn;
}

int UI_HasActiveOverlay(void) {
    return s_ui_draw_cb != NULL;
}

void UI_ShowToast(const char* text, double duration_sec) {
    if (!text || !text[0]) return;
    if (!s_toast_freq) s_toast_freq = SDL_GetPerformanceFrequency();
    if (duration_sec <= 0.0) duration_sec = 2.0;
    strncpy(s_toast_text, text, sizeof(s_toast_text) - 1);
    s_toast_text[sizeof(s_toast_text) - 1] = '\0';
    s_toast_end_tick = SDL_GetPerformanceCounter() + (uint64_t)(duration_sec * (double)s_toast_freq);
}

/* ============================================================================
 * Batched Quad Emission
 * ============================================================================ */
static void ui_flush(void) {
    if (s_ui_vert_count <= 0 || !s_ui_prog || !s_ui_verts) {
        s_ui_vert_count = 0;
        return;
    }
    if (s_ui_u_font_mode >= 0) {
        glUniform1i(s_ui_u_font_mode, s_ui_cur_font_mode);
    }
    if (s_ui_u_outline_col >= 0) {
        float or_ = (float)((s_ui_cur_outline_rgba >> 24) & 0xFFu) / 255.0f;
        float og_ = (float)((s_ui_cur_outline_rgba >> 16) & 0xFFu) / 255.0f;
        float ob_ = (float)((s_ui_cur_outline_rgba >>  8) & 0xFFu) / 255.0f;
        float oa_ = (float)((s_ui_cur_outline_rgba      ) & 0xFFu) / 255.0f;
        glUniform4f(s_ui_u_outline_col, or_, og_, ob_, oa_);
    }
    glBindTexture(GL_TEXTURE_2D, s_ui_cur_tex ? s_ui_cur_tex : s_ui_tex_white);
    glBindVertexArray(s_ui_vao);
    glBindBuffer(GL_ARRAY_BUFFER, s_ui_vbo);
    glBufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(s_ui_vert_count * (int)sizeof(UiVertex)), s_ui_verts);
    glDrawArrays(GL_TRIANGLES, 0, s_ui_vert_count);
    s_ui_vert_count = 0;
}

void UI_Flush(void) {
    ui_flush();
}

static void ui_push_quad_ex(GLuint tex, int font_mode, uint32_t outline_rgba,
                            float x, float y, float w, float h,
                            float u0, float v0, float u1, float v1, uint32_t rgba) {
    if (!s_ui_verts || !s_ui_prog) return;
    if (tex != s_ui_cur_tex ||
        font_mode != s_ui_cur_font_mode ||
        outline_rgba != s_ui_cur_outline_rgba ||
        s_ui_vert_count + 6 > UI_MAX_VERTS) {
        ui_flush();
        s_ui_cur_tex = tex;
        s_ui_cur_font_mode = font_mode;
        s_ui_cur_outline_rgba = outline_rgba;
    }
    float r = (float)((rgba >> 24) & 0xFFu) / 255.0f;
    float g = (float)((rgba >> 16) & 0xFFu) / 255.0f;
    float b = (float)((rgba >>  8) & 0xFFu) / 255.0f;
    float a = (float)((rgba      ) & 0xFFu) / 255.0f;

    UiVertex* v = &s_ui_verts[s_ui_vert_count];
    v[0] = (UiVertex){ x,     y,     u0, v0, r, g, b, a };
    v[1] = (UiVertex){ x + w, y,     u1, v0, r, g, b, a };
    v[2] = (UiVertex){ x + w, y + h, u1, v1, r, g, b, a };
    v[3] = (UiVertex){ x,     y,     u0, v0, r, g, b, a };
    v[4] = (UiVertex){ x + w, y + h, u1, v1, r, g, b, a };
    v[5] = (UiVertex){ x,     y + h, u0, v1, r, g, b, a };
    s_ui_vert_count += 6;
}

static void ui_push_quad(GLuint tex, float x, float y, float w, float h,
                         float u0, float v0, float u1, float v1, uint32_t rgba) {
    ui_push_quad_ex(tex, 0, s_ui_cur_outline_rgba, x, y, w, h, u0, v0, u1, v1, rgba);
}

void UI_DrawRect(float x, float y, float w, float h, uint32_t rgba) {
    ui_push_quad(s_ui_tex_white, x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, rgba);
}

void UI_DrawRectOutline(float x, float y, float w, float h, float thickness, uint32_t rgba) {
    UI_DrawRect(x, y, w, thickness, rgba);
    UI_DrawRect(x, y + h - thickness, w, thickness, rgba);
    UI_DrawRect(x, y + thickness, thickness, h - 2.0f * thickness, rgba);
    UI_DrawRect(x + w - thickness, y + thickness, thickness, h - 2.0f * thickness, rgba);
}

void UI_DrawPanel(float x, float y, float w, float h, uint32_t bg_rgba, uint32_t border_rgba) {
    /* Soft dark outer drop-shadow */
    UI_DrawRect(x + 4.0f, y + 4.0f, w, h, UI_RGBA(0, 0, 0, 120));
    UI_DrawRect(x, y, w, h, bg_rgba);
    UI_DrawRectOutline(x, y, w, h, 2.0f, border_rgba);
}

float UI_MeasureTextWidth(float scale, const char* text) {
    if (!text) return 0.0f;
    size_t n = strlen(text);
    if (n == 0) return 0.0f;
    return (float)n * 9.5f * scale;
}

void UI_DrawTextOutlined(float x, float y, float scale, uint32_t fill_rgba, uint32_t outline_rgba, const char* text) {
    if (!text || !text[0] || !s_ui_tex_font) return;
    float cx = x;
    float adv = 9.5f * scale;
    float cell_px = 12.0f * scale;
    float pad = 2.0f * scale;
    const float du = 12.0f / 192.0f;
    const float dv = 12.0f / 72.0f;
    for (const char* p = text; *p; p++) {
        int idx = (int)(unsigned char)*p - 32;
        if (idx > 0 && idx < 95) {
            float u0 = (float)(idx % 16) * du;
            float v0 = (float)(idx / 16) * dv;
            ui_push_quad_ex(s_ui_tex_font, 1, outline_rgba,
                            cx - pad, y - pad, cell_px, cell_px,
                            u0, v0, u0 + du, v0 + dv, fill_rgba);
        }
        cx += adv;
    }
}

void UI_DrawTextCenteredOutlined(float cx, float y, float scale, uint32_t fill_rgba, uint32_t outline_rgba, const char* text) {
    float w = UI_MeasureTextWidth(scale, text);
    UI_DrawTextOutlined(cx - w * 0.5f, y, scale, fill_rgba, outline_rgba, text);
}

void UI_DrawTextRightOutlined(float rx, float y, float scale, uint32_t fill_rgba, uint32_t outline_rgba, const char* text) {
    float w = UI_MeasureTextWidth(scale, text);
    UI_DrawTextOutlined(rx - w, y, scale, fill_rgba, outline_rgba, text);
}

void UI_DrawText(float x, float y, float scale, uint32_t rgba, const char* text) {
    if (!text || !text[0]) return;
    uint32_t alpha = rgba & 0xFFu;
    UI_DrawTextOutlined(x, y, scale, rgba, UI_RGBA(0, 0, 0, alpha), text);
}

void UI_DrawTextCentered(float cx, float y, float scale, uint32_t rgba, const char* text) {
    float w = UI_MeasureTextWidth(scale, text);
    UI_DrawText(cx - w * 0.5f, y, scale, rgba, text);
}

void UI_DrawTextRight(float rx, float y, float scale, uint32_t rgba, const char* text) {
    float w = UI_MeasureTextWidth(scale, text);
    UI_DrawText(rx - w, y, scale, rgba, text);
}

void UI_DrawTextSelected(float x, float y, float scale, const char* text) {
    UI_DrawTextOutlined(x, y, scale, UI_COL_SELECT, UI_COL_BLACK, text);
}

void UI_DrawTextCenteredSelected(float cx, float y, float scale, const char* text) {
    UI_DrawTextCenteredOutlined(cx, y, scale, UI_COL_SELECT, UI_COL_BLACK, text);
}

void UI_DrawTextRightSelected(float rx, float y, float scale, const char* text) {
    UI_DrawTextRightOutlined(rx, y, scale, UI_COL_SELECT, UI_COL_BLACK, text);
}

void UI_DrawIcon(UiIconId id, float x, float y, float w, float h, uint32_t tint_rgba) {
    if (id < 0 || id >= UI_ICON_COUNT || !s_ui_icons[id]) return;
    ui_push_quad(s_ui_icons[id], x, y, w, h, 0.0f, 0.0f, 1.0f, 1.0f, tint_rgba);
}

void UI_DrawSlider(float x, float y, float w, float h, float t, uint32_t fill_rgba, int selected) {
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    if (selected) {
        UI_DrawRectOutline(x - 2.0f, y - 2.0f, w + 4.0f, h + 4.0f, 2.0f, UI_COL_WHITE);
    }
    UI_DrawRectOutline(x, y, w, h, 2.0f, UI_COL_BLACK);
    if (t > 0.0f) {
        float inner_w = (w - 4.0f) * t;
        if (inner_w > 0.0f) {
            UI_DrawRect(x + 2.0f, y + 2.0f, inner_w, h - 4.0f, fill_rgba);
        }
    }
}

void UI_DrawKeyBadge(float x, float y, float w, float h, const char* label, int selected, int capturing) {
    const char* txt = label ? label : "---";
    float scale = 1.60f;
    float tw = UI_MeasureTextWidth(scale, txt);
    if (tw > w - 8.0f && tw > 0.0f) {
        scale *= (w - 8.0f) / tw;
    }
    float ty = y + (h - 8.0f * scale) * 0.5f;
    if (capturing || selected) {
        UI_DrawTextCenteredOutlined(x + w * 0.5f, ty, scale, UI_COL_SELECT, UI_COL_BLACK, txt);
    } else {
        UI_DrawTextCenteredOutlined(x + w * 0.5f, ty, scale, UI_COL_WHITE, UI_COL_BLACK, txt);
    }
}

void UI_DrawHintBar(const char* text) {
    (void)text;
}

/* ============================================================================
 * Frame Render Entry Point (Full OpenGL State Save / Override / Restore)
 * ============================================================================ */
void UI_RenderFrame(void) {
    int has_toast = 0;
    double toast_alpha = 1.0;
    if (s_toast_text[0] && s_toast_end_tick > 0 && s_toast_freq > 0) {
        uint64_t now = SDL_GetPerformanceCounter();
        if (now < s_toast_end_tick) {
            has_toast = 1;
            double rem = (double)(s_toast_end_tick - now) / (double)s_toast_freq;
            if (rem < 0.35) toast_alpha = rem / 0.35;
        } else {
            s_toast_text[0] = '\0';
            s_toast_end_tick = 0;
        }
    }

    int arcade_draw = FroggerArcade_WantsOverlayDraw();
    if (!s_ui_draw_cb && !s_ui_hud_cb && !has_toast && !arcade_draw) return;

    int win_w = 0, win_h = 0;
    PsyX_GetScreenSize(&win_w, &win_h);
    if (win_w <= 0 || win_h <= 0) return;

    /* 1. Save ALL OpenGL states PsyCross relies on (including stencil, viewport, blend eq, polygon mode) */
    GLint     prev_fbo = 0, prev_prog = 0, prev_vao = 0, prev_vbo = 0;
    GLint     prev_active_tex = GL_TEXTURE0, prev_tex0 = 0;
    GLint     prev_vp[4] = { 0, 0, win_w, win_h };
    GLboolean prev_scissor = GL_FALSE, prev_depth = GL_FALSE, prev_stencil = GL_FALSE;
    GLboolean prev_cull = GL_FALSE, prev_blend = GL_FALSE;
    GLint     prev_blend_src_rgb = GL_ONE, prev_blend_dst_rgb = GL_ZERO;
    GLint     prev_blend_src_a   = GL_ONE, prev_blend_dst_a   = GL_ZERO;
    GLint     prev_blend_eq_rgb  = GL_FUNC_ADD, prev_blend_eq_a = GL_FUNC_ADD;
    GLint     prev_poly_mode[2]  = { GL_FILL, GL_FILL };
    GLint     prev_unpack_align  = 4;

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex0);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    prev_depth   = glIsEnabled(GL_DEPTH_TEST);
    prev_stencil = glIsEnabled(GL_STENCIL_TEST);
    prev_cull    = glIsEnabled(GL_CULL_FACE);
    prev_blend   = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_blend_src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_blend_dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_blend_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_blend_dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_blend_eq_rgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prev_blend_eq_a);
    glGetIntegerv(GL_POLYGON_MODE, prev_poly_mode);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack_align);

    /* 2. Lazy init AFTER saving GL state so PsyCross state caches are never dirtied */
    if (!s_ui_inited) {
        UI_Init();
    }

    /* Refresh native Frogger im_newfont atlas whenever VRAM loads/reloads */
    {
        uint8_t vram_glyphs[95][8];
        int res = FroggerGame_ExtractStdFont8x8(vram_glyphs, &s_vram_font_sig);
        if (res == 1) {
            build_font_atlas_from_8x8(vram_glyphs);
            if (!s_vram_font_logged) {
                s_vram_font_logged = 1;
                printf("[UI] Loaded native Frogger im_newfont glyph atlas from VRAM.\n");
                fflush(stdout);
            }
        }
    }

    /* 3. Set clean UI render state on the default backbuffer */
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, win_w, win_h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    glEnable(GL_BLEND);
    glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);

    if (s_ui_prog) {
        /* Compute aspect-preserving uniform scale mapping virtual 960x540 into win_w x win_h */
        float sx = (float)win_w / UI_VIRT_W;
        float sy = (float)win_h / UI_VIRT_H;
        float s  = (sx < sy) ? sx : sy;
        float ox = ((float)win_w - UI_VIRT_W * s) * 0.5f;
        float oy = ((float)win_h - UI_VIRT_H * s) * 0.5f;

        /* Convert virtual (x, y) -> pixel (ox + x*s, oy + y*s) -> NDC */
        float ndc_sx = (2.0f * s) / (float)win_w;
        float ndc_sy = (-2.0f * s) / (float)win_h;
        float ndc_ox = (2.0f * ox) / (float)win_w - 1.0f;
        float ndc_oy = 1.0f - (2.0f * oy) / (float)win_h;

        glUseProgram(s_ui_prog);
        glUniform4f(s_ui_u_transform, ndc_sx, ndc_sy, ndc_ox, ndc_oy);
        glUniform1i(s_ui_u_tex, 0);

        s_ui_vert_count       = 0;
        s_ui_cur_tex          = 0;
        s_ui_cur_font_mode    = 0;
        s_ui_cur_outline_rgba = UI_COL_BLACK;

        if (s_ui_hud_cb) {
            s_ui_hud_cb();
        }
        if (arcade_draw) {
            FroggerArcade_DrawOverlay();
        }
        if (s_ui_draw_cb) {
            s_ui_draw_cb();
        }
        if (has_toast) {
            uint8_t a_tx = (uint8_t)(255.0 * toast_alpha);
            float scale  = 1.55f;
            float max_w  = UI_VIRT_W - 40.0f;
            float tw     = UI_MeasureTextWidth(scale, s_toast_text);
            if (tw > max_w && tw > 0.0f) scale *= max_w / tw;
            UI_DrawTextCenteredOutlined(UI_VIRT_W * 0.5f, 20.0f, scale,
                                        UI_RGBA(255, 255, 255, a_tx),
                                        UI_RGBA(0, 0, 0, a_tx),
                                        s_toast_text);
        }
        ui_flush();
    }

    /* 4. Unconditionally restore ALL saved GL states */
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack_align);
    glPolygonMode(GL_FRONT_AND_BACK, (GLenum)prev_poly_mode[0]);
    glBlendEquationSeparate((GLenum)prev_blend_eq_rgb, (GLenum)prev_blend_eq_a);
    glBlendFuncSeparate((GLenum)prev_blend_src_rgb, (GLenum)prev_blend_dst_rgb,
                        (GLenum)prev_blend_src_a, (GLenum)prev_blend_dst_a);
    if (prev_blend)   glEnable(GL_BLEND);        else glDisable(GL_BLEND);
    if (prev_cull)    glEnable(GL_CULL_FACE);    else glDisable(GL_CULL_FACE);
    if (prev_stencil) glEnable(GL_STENCIL_TEST); else glDisable(GL_STENCIL_TEST);
    if (prev_depth)   glEnable(GL_DEPTH_TEST);   else glDisable(GL_DEPTH_TEST);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex0);
    glActiveTexture((GLenum)prev_active_tex);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindVertexArray((GLuint)prev_vao);
    glUseProgram((GLuint)prev_prog);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fbo);
}

/* ============================================================================
 * Unified Mouse Cursor API (Virtual 960x540 Space)
 * ============================================================================ */
static float s_mouse_vx      = -1000.0f;
static float s_mouse_vy      = -1000.0f;
static float s_mouse_dx      = 0.0f;
static float s_mouse_dy      = 0.0f;
static int   s_mouse_moved   = 0;
static int   s_mouse_l_down  = 0;
static int   s_mouse_l_prev  = 0;
static int   s_mouse_l_click = 0;
static int   s_mouse_r_prev  = 0;
static int   s_mouse_r_click = 0;
static int   s_mouse_inited  = 0;
static int   s_cursor_vis    = -1;

void UI_MousePoll(int cursor_visible) {
    int want_vis = cursor_visible ? 1 : 0;
    if (s_cursor_vis != want_vis) {
        SDL_ShowCursor(want_vis ? SDL_ENABLE : SDL_DISABLE);
        s_cursor_vis = want_vis;
    }

    int mx = 0, my = 0;
    Uint32 btns = SDL_GetMouseState(&mx, &my);
    int win_w = 0, win_h = 0;
    PsyX_GetScreenSize(&win_w, &win_h);
    if (win_w <= 0 || win_h <= 0) {
        s_mouse_moved = 0;
        s_mouse_l_down = 0;
        s_mouse_l_click = 0;
        s_mouse_r_click = 0;
        return;
    }

    /* Exact inverse of UI_RenderFrame() virtual-to-window transform */
    float sx = (float)win_w / UI_VIRT_W;
    float sy = (float)win_h / UI_VIRT_H;
    float s  = (sx < sy) ? sx : sy;
    float ox = ((float)win_w - UI_VIRT_W * s) * 0.5f;
    float oy = ((float)win_h - UI_VIRT_H * s) * 0.5f;
    float nvx = ((float)mx - ox) / s;
    float nvy = ((float)my - oy) / s;

    if (!s_mouse_inited) {
        s_mouse_vx = nvx;
        s_mouse_vy = nvy;
        s_mouse_dx = 0.0f;
        s_mouse_dy = 0.0f;
        s_mouse_moved = 0;
        s_mouse_inited = 1;
    } else {
        s_mouse_dx = nvx - s_mouse_vx;
        s_mouse_dy = nvy - s_mouse_vy;
        s_mouse_moved = (fabsf(s_mouse_dx) > 0.5f || fabsf(s_mouse_dy) > 0.5f) ? 1 : 0;
        s_mouse_vx = nvx;
        s_mouse_vy = nvy;
    }

    int l_now = (btns & SDL_BUTTON(SDL_BUTTON_LEFT))  ? 1 : 0;
    int r_now = (btns & SDL_BUTTON(SDL_BUTTON_RIGHT)) ? 1 : 0;
    s_mouse_l_click = (l_now && !s_mouse_l_prev) ? 1 : 0;
    s_mouse_r_click = (r_now && !s_mouse_r_prev) ? 1 : 0;
    s_mouse_l_down  = l_now;
    s_mouse_l_prev  = l_now;
    s_mouse_r_prev  = r_now;
}

float UI_MouseX(void)            { return s_mouse_vx; }
float UI_MouseY(void)            { return s_mouse_vy; }
float UI_MouseDX(void)           { return s_mouse_dx; }
float UI_MouseDY(void)           { return s_mouse_dy; }
int   UI_MouseMoved(void)        { return s_mouse_moved; }
int   UI_MouseLeftDown(void)     { return s_mouse_l_down; }
int   UI_MouseLeftClicked(void)  { return s_mouse_l_click; }
int   UI_MouseRightClicked(void) { return s_mouse_r_click; }
void  UI_MouseConsumeClick(void) { s_mouse_l_click = 0; s_mouse_r_click = 0; }

int UI_MouseHit(float x, float y, float w, float h) {
    return (s_mouse_vx >= x && s_mouse_vx <= x + w &&
            s_mouse_vy >= y && s_mouse_vy <= y + h) ? 1 : 0;
}
