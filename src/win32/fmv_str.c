/*
 * Native PlayStation 1 .STR Movie Player (MDEC v2 Video + Interleaved XA-ADPCM Audio)
 * Plays HASLOGO.STR, INTRO.STR, OUTRO.STR, and CREDITS.STR directly from the
 * user-supplied Mode2/2352 PlayStation 1 .bin disc image with zero external libraries.
 */
#include "fmv_str.h"
#include "win32_config.h"
#include "audio_xa_wav.h"
#include "PsyX/PsyX_public.h"
#include "PsyX/common/glad.h"
#include <AL/al.h>
#include <AL/alc.h>
#include <SDL.h>
#include <ctype.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

extern unsigned char Music_volume;

/* ============================================================================
 * Little-Endian & ISO9660 Helpers
 * ============================================================================ */
static uint16_t u16le(const uint8_t* p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t u32le(const uint8_t* p) {
    return (uint32_t)(p[0] | ((uint32_t)p[1] << 8) |
                      ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

static int seek64(FILE* f, uint64_t off) {
#ifdef _WIN32
    return _fseeki64(f, (__int64)off, SEEK_SET);
#else
    return fseeko(f, (off_t)off, SEEK_SET);
#endif
}

static int ieq_iso_name(const char* name, size_t nlen, const char* target) {
    size_t tlen = strlen(target);
    if (nlen < tlen) return 0;
    for (size_t i = 0; i < tlen; i++) {
        if (toupper((unsigned char)name[i]) != toupper((unsigned char)target[i])) return 0;
    }
    return (nlen == tlen || name[tlen] == ';') ? 1 : 0;
}

static int locate_iso_file(FILE* f, const char* filename, uint32_t* out_lba, uint32_t* out_sectors) {
    uint8_t sec[2048];
    if (seek64(f, (uint64_t)16 * 2352u + 24u) != 0) return 0;
    if (fread(sec, 1, 2048, f) != 2048) return 0;
    if (memcmp(sec, "\x01""CD001", 6) != 0) return 0;

    uint32_t root_lba  = u32le(sec + 156 + 2);
    uint32_t root_size = u32le(sec + 156 + 10);
    uint32_t root_secs = (root_size + 2047u) / 2048u;
    if (root_secs > 16u) root_secs = 16u;

    for (uint32_t s = 0; s < root_secs; s++) {
        if (seek64(f, (uint64_t)(root_lba + s) * 2352u + 24u) != 0) break;
        if (fread(sec, 1, 2048, f) != 2048) break;
        size_t pos = 0;
        while (pos + 33 <= 2048) {
            uint8_t rlen = sec[pos];
            if (rlen == 0) break;
            if (pos + rlen > 2048) break;
            uint8_t nlen = sec[pos + 32];
            if (pos + 33 + nlen <= 2048) {
                const char* name = (const char*)(sec + pos + 33);
                if (ieq_iso_name(name, nlen, filename)) {
                    *out_lba     = u32le(sec + pos + 2);
                    *out_sectors = (u32le(sec + pos + 10) + 2047u) / 2048u;
                    return 1;
                }
            }
            pos += rlen;
        }
    }
    return 0;
}

/* ============================================================================
 * Interleaved XA-ADPCM Audio Demuxer (4-bit Stereo/Mono, 37800/18900 Hz)
 * ============================================================================ */
static inline int16_t clamp_s16(int v) {
    if (v >  32767) return  32767;
    if (v < -32768) return -32768;
    return (int16_t)v;
}

static void decode_xa_group_4bit_stereo(const uint8_t grp[128],
                                        int16_t* dst,
                                        int* old_l, int* older_l,
                                        int* old_r, int* older_r) {
    static const int k_pos[4] = { 0, 60, 115, 98 };
    static const int k_neg[4] = { 0,  0, -52, -55 };

    const uint8_t* data = grp + 16;
    for (int p = 0; p < 4; p++) {
        uint8_t pl = grp[4 + p * 2];
        uint8_t pr = grp[4 + p * 2 + 1];

        int rl = pl & 0x0F; if (rl > 12) rl = 9;
        int rr = pr & 0x0F; if (rr > 12) rr = 9;
        int sl = 12 - rl;
        int sr = 12 - rr;
        int fl = (pl >> 4) & 0x03;
        int fr = (pr >> 4) & 0x03;

        int ol = *old_l, ool = *older_l;
        int or_ = *old_r, oor = *older_r;

        for (int s = 0; s < 28; s++) {
            uint8_t b = data[s * 4 + p];
            int nl = (int)((int8_t)((b & 0x0Fu) << 4)) >> 4;
            int nr = (int)((int8_t)(b & 0xF0u)) >> 4;

            int vl = (nl << sl) + ((ol * k_pos[fl] + ool * k_neg[fl] + 32) >> 6);
            int vr = (nr << sr) + ((or_ * k_pos[fr] + oor * k_neg[fr] + 32) >> 6);
            vl = clamp_s16(vl);
            vr = clamp_s16(vr);

            ool = ol;  ol  = vl;
            oor = or_; or_ = vr;

            *dst++ = (int16_t)vl;
            *dst++ = (int16_t)vr;
        }

        *old_l = ol;  *older_l = ool;
        *old_r = or_; *older_r = oor;
    }
}

static void decode_xa_group_4bit_mono(const uint8_t grp[128],
                                      int16_t* dst,
                                      int* old_m, int* older_m) {
    static const int k_pos[4] = { 0, 60, 115, 98 };
    static const int k_neg[4] = { 0,  0, -52, -55 };

    const uint8_t* data = grp + 16;
    for (int u = 0; u < 8; u++) {
        uint8_t param = grp[4 + u];
        int range  = param & 0x0F; if (range > 12) range = 9;
        int shift  = 12 - range;
        int filter = (param >> 4) & 0x03;
        int col    = u >> 1;
        int hi_nib = u & 1;

        int om = *old_m, oom = *older_m;
        for (int s = 0; s < 28; s++) {
            uint8_t b = data[s * 4 + col];
            int n = hi_nib ? ((int)((int8_t)(b & 0xF0u)) >> 4)
                           : ((int)((int8_t)((b & 0x0Fu) << 4)) >> 4);
            int v = (n << shift) + ((om * k_pos[filter] + oom * k_neg[filter] + 32) >> 6);
            v = clamp_s16(v);
            oom = om; om = v;
            *dst++ = (int16_t)v;
        }
        *old_m = om; *older_m = oom;
    }
}

static int16_t* demux_str_audio(FILE* f, uint32_t lba, uint32_t sectors,
                                int* out_samples, int* out_channels, int* out_rate) {
    *out_samples  = 0;
    *out_channels = 2;
    *out_rate     = 37800;

    if (seek64(f, (uint64_t)lba * 2352u) != 0) return NULL;

    /* Pre-allocate generous buffer (~1/8 of sectors are audio) */
    size_t est_audio_secs = (sectors / 6u) + 32u;
    size_t cap_samples    = est_audio_secs * 18u * 224u;
    int16_t* pcm = (int16_t*)malloc(cap_samples * sizeof(int16_t));
    if (!pcm) return NULL;

    size_t used = 0;
    int old_l = 0, older_l = 0, old_r = 0, older_r = 0;
    int channels = 2;
    int rate = 37800;
    int fmt_set = 0;
    uint8_t sec[2352];

    for (uint32_t i = 0; i < sectors; i++) {
        if (fread(sec, 1, 2352, f) != 2352) break;
        uint8_t sm = sec[18];
        /* Form2 (0x20) + Audio (0x04) */
        if ((sm & 0x24u) != 0x24u) continue;

        uint8_t coding = sec[19];
        int is_stereo = (coding & 0x01u) ? 1 : 0;
        int is_half   = (coding & 0x04u) ? 1 : 0;
        if (!fmt_set) {
            channels = is_stereo ? 2 : 1;
            rate     = is_half ? 18900 : 37800;
            fmt_set  = 1;
        }

        if (used + 18u * 224u > cap_samples) {
            size_t new_cap = cap_samples * 2u;
            int16_t* np = (int16_t*)realloc(pcm, new_cap * sizeof(int16_t));
            if (!np) break;
            pcm = np;
            cap_samples = new_cap;
        }

        for (int g = 0; g < 18; g++) {
            const uint8_t* grp = sec + 24 + g * 128;
            if (channels == 2) {
                decode_xa_group_4bit_stereo(grp, pcm + used, &old_l, &older_l, &old_r, &older_r);
                used += 224u;
            } else {
                decode_xa_group_4bit_mono(grp, pcm + used, &old_l, &older_l);
                used += 224u;
            }
        }
    }

    if (used == 0) {
        free(pcm);
        return NULL;
    }

    *out_samples  = (int)used;
    *out_channels = channels;
    *out_rate     = rate;
    return pcm;
}

/* ============================================================================
 * PS1 MDEC v2 Bitstream + Quantization + 8x8 IDCT Decoder
 * ============================================================================ */
static const uint8_t k_mdec_iq[64] = {
     2, 16, 19, 22, 26, 27, 29, 34,
    16, 16, 22, 24, 27, 29, 34, 37,
    19, 22, 26, 27, 29, 34, 34, 38,
    22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48,
    26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69,
    27, 29, 35, 38, 46, 56, 69, 83
};

static const uint8_t k_mdec_zigzag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

/*
 * Standard MPEG-1 Table B.14 / PS1 MDEC v2 AC Huffman VLC entries.
 * Code value does NOT include the trailing sign bit (except EOB & Escape).
 * Special run values: 0xFF = EOB, 0xFE = Escape.
 */
typedef struct {
    uint16_t code;
    uint8_t  bits; /* number of bits in code (excluding sign bit) */
    uint8_t  run;
    uint8_t  level;
} MdecVlcEntry;

static const MdecVlcEntry k_mdec_vlc[] = {
    { 0x0002,  2, 0xFF,  0 }, /* 10 -> EOB */
    { 0x0003,  2,  0,  1 },   /* 11s */
    { 0x0003,  3,  1,  1 },   /* 011s */
    { 0x0004,  4,  0,  2 },   /* 0100s */
    { 0x0005,  4,  2,  1 },   /* 0101s */
    { 0x0005,  5,  0,  3 },   /* 00101s */
    { 0x0006,  5,  4,  1 },   /* 00110s */
    { 0x0007,  5,  3,  1 },   /* 00111s */
    { 0x0001,  6, 0xFE,  0 }, /* 000001 -> Escape */
    { 0x0004,  6,  7,  1 },   /* 000100s */
    { 0x0005,  6,  6,  1 },   /* 000101s */
    { 0x0006,  6,  1,  2 },   /* 000110s */
    { 0x0007,  6,  5,  1 },   /* 000111s */
    { 0x0004,  7,  2,  2 },   /* 0000100s */
    { 0x0005,  7,  9,  1 },   /* 0000101s */
    { 0x0006,  7,  0,  4 },   /* 0000110s */
    { 0x0007,  7,  8,  1 },   /* 0000111s */
    { 0x0020,  8, 13,  1 },   /* 00100000s */
    { 0x0021,  8,  0,  6 },   /* 00100001s */
    { 0x0022,  8, 12,  1 },   /* 00100010s */
    { 0x0023,  8, 11,  1 },   /* 00100011s */
    { 0x0024,  8,  3,  2 },   /* 00100100s */
    { 0x0025,  8,  1,  3 },   /* 00100101s */
    { 0x0026,  8,  0,  5 },   /* 00100110s */
    { 0x0027,  8, 10,  1 },   /* 00100111s */
    { 0x0008, 10, 16,  1 },   /* 0000001000s */
    { 0x0009, 10,  5,  2 },   /* 0000001001s */
    { 0x000A, 10,  0,  7 },   /* 0000001010s */
    { 0x000B, 10,  2,  3 },   /* 0000001011s */
    { 0x000C, 10,  1,  4 },   /* 0000001100s */
    { 0x000D, 10, 15,  1 },   /* 0000001101s */
    { 0x000E, 10, 14,  1 },   /* 0000001110s */
    { 0x000F, 10,  4,  2 },   /* 0000001111s */
    { 0x0010, 12,  0, 11 },   /* 000000010000s */
    { 0x0011, 12,  8,  2 },   /* 000000010001s */
    { 0x0012, 12,  4,  3 },   /* 000000010010s */
    { 0x0013, 12,  0, 10 },   /* 000000010011s */
    { 0x0014, 12,  2,  4 },   /* 000000010100s */
    { 0x0015, 12,  7,  2 },   /* 000000010101s */
    { 0x0016, 12, 21,  1 },   /* 000000010110s */
    { 0x0017, 12, 20,  1 },   /* 000000010111s */
    { 0x0018, 12,  0,  9 },   /* 000000011000s */
    { 0x0019, 12, 19,  1 },   /* 000000011001s */
    { 0x001A, 12, 18,  1 },   /* 000000011010s */
    { 0x001B, 12,  1,  5 },   /* 000000011011s */
    { 0x001C, 12,  3,  3 },   /* 000000011100s */
    { 0x001D, 12,  0,  8 },   /* 000000011101s */
    { 0x001E, 12,  6,  2 },   /* 000000011110s */
    { 0x001F, 12, 17,  1 },   /* 000000011111s */
    { 0x0010, 13, 10,  2 },   /* 0000000010000s */
    { 0x0011, 13,  9,  2 },   /* 0000000010001s */
    { 0x0012, 13,  5,  3 },   /* 0000000010010s */
    { 0x0013, 13,  3,  4 },   /* 0000000010011s */
    { 0x0014, 13,  2,  5 },   /* 0000000010100s */
    { 0x0015, 13,  1,  7 },   /* 0000000010101s */
    { 0x0016, 13,  1,  6 },   /* 0000000010110s */
    { 0x0017, 13,  0, 15 },   /* 0000000010111s */
    { 0x0018, 13,  0, 14 },   /* 0000000011000s */
    { 0x0019, 13,  0, 13 },   /* 0000000011001s */
    { 0x001A, 13,  0, 12 },   /* 0000000011010s */
    { 0x001B, 13, 26,  1 },   /* 0000000011011s */
    { 0x001C, 13, 25,  1 },   /* 0000000011100s */
    { 0x001D, 13, 24,  1 },   /* 0000000011101s */
    { 0x001E, 13, 23,  1 },   /* 0000000011110s */
    { 0x001F, 13, 22,  1 },   /* 0000000011111s */
    { 0x0010, 14,  0, 31 },   /* 00000000010000s */
    { 0x0011, 14,  0, 30 },   /* 00000000010001s */
    { 0x0012, 14,  0, 29 },   /* 00000000010010s */
    { 0x0013, 14,  0, 28 },   /* 00000000010011s */
    { 0x0014, 14,  0, 27 },   /* 00000000010100s */
    { 0x0015, 14,  0, 26 },   /* 00000000010101s */
    { 0x0016, 14,  0, 25 },   /* 00000000010110s */
    { 0x0017, 14,  0, 24 },   /* 00000000010111s */
    { 0x0018, 14,  0, 23 },   /* 00000000011000s */
    { 0x0019, 14,  0, 22 },   /* 00000000011001s */
    { 0x001A, 14,  0, 21 },   /* 00000000011010s */
    { 0x001B, 14,  0, 20 },   /* 00000000011011s */
    { 0x001C, 14,  0, 19 },   /* 00000000011100s */
    { 0x001D, 14,  0, 18 },   /* 00000000011101s */
    { 0x001E, 14,  0, 17 },   /* 00000000011110s */
    { 0x001F, 14,  0, 16 },   /* 00000000011111s */
    { 0x0010, 15,  0, 40 },   /* 000000000010000s */
    { 0x0011, 15,  0, 39 },   /* 000000000010001s */
    { 0x0012, 15,  0, 38 },   /* 000000000010010s */
    { 0x0013, 15,  0, 37 },   /* 000000000010011s */
    { 0x0014, 15,  0, 36 },   /* 000000000010100s */
    { 0x0015, 15,  0, 35 },   /* 000000000010101s */
    { 0x0016, 15,  0, 34 },   /* 000000000010110s */
    { 0x0017, 15,  0, 33 },   /* 000000000010111s */
    { 0x0018, 15,  0, 32 },   /* 000000000011000s */
    { 0x0019, 15,  1, 14 },   /* 000000000011001s */
    { 0x001A, 15,  1, 13 },   /* 000000000011010s */
    { 0x001B, 15,  1, 12 },   /* 000000000011011s */
    { 0x001C, 15,  1, 11 },   /* 000000000011100s */
    { 0x001D, 15,  1, 10 },   /* 000000000011101s */
    { 0x001E, 15,  1,  9 },   /* 000000000011110s */
    { 0x001F, 15,  1,  8 },   /* 000000000011111s */
    { 0x0010, 16,  1, 18 },   /* 0000000000010000s */
    { 0x0011, 16,  1, 17 },   /* 0000000000010001s */
    { 0x0012, 16,  1, 16 },   /* 0000000000010010s */
    { 0x0013, 16,  1, 15 },   /* 0000000000010011s */
    { 0x0014, 16,  6,  3 },   /* 0000000000010100s */
    { 0x0015, 16, 16,  2 },   /* 0000000000010101s */
    { 0x0016, 16, 15,  2 },   /* 0000000000010110s */
    { 0x0017, 16, 14,  2 },   /* 0000000000010111s */
    { 0x0018, 16, 13,  2 },   /* 0000000000011000s */
    { 0x0019, 16, 12,  2 },   /* 0000000000011001s */
    { 0x001A, 16, 11,  2 },   /* 0000000000011010s */
    { 0x001B, 16, 31,  1 },   /* 0000000000011011s */
    { 0x001C, 16, 30,  1 },   /* 0000000000011100s */
    { 0x001D, 16, 29,  1 },   /* 0000000000011101s */
    { 0x001E, 16, 28,  1 },   /* 0000000000011110s */
    { 0x001F, 16, 27,  1 },   /* 0000000000011111s */
};

/* Direct 65536-entry lookup table for O(1) 16-bit prefix VLC decoding */
typedef struct {
    uint8_t bits;
    uint8_t run;
    uint8_t level;
} VlcLutEntry;

static VlcLutEntry s_vlc_lut[65536];
static float       s_idct_cos[8][8];
static int         s_mdec_tables_ready = 0;

static void mdec_init_tables(void) {
    if (s_mdec_tables_ready) return;
    s_mdec_tables_ready = 1;

    memset(s_vlc_lut, 0, sizeof(s_vlc_lut));
    size_t n = sizeof(k_mdec_vlc) / sizeof(k_mdec_vlc[0]);
    for (size_t i = 0; i < n; i++) {
        uint32_t code  = k_mdec_vlc[i].code;
        uint8_t  bits  = k_mdec_vlc[i].bits;
        uint32_t shift = 16u - bits;
        uint32_t start = code << shift;
        uint32_t count = 1u << shift;
        for (uint32_t k = 0; k < count; k++) {
            s_vlc_lut[start + k].bits  = bits;
            s_vlc_lut[start + k].run   = k_mdec_vlc[i].run;
            s_vlc_lut[start + k].level = k_mdec_vlc[i].level;
        }
    }

    const float inv_sqrt2 = 0.7071067811865475f;
    for (int u = 0; u < 8; u++) {
        float cu = (u == 0) ? inv_sqrt2 : 1.0f;
        for (int x = 0; x < 8; x++) {
            s_idct_cos[u][x] = cu * 0.5f * cosf(((2.0f * (float)x + 1.0f) * (float)u * (float)M_PI) / 16.0f);
        }
    }
}

typedef struct {
    const uint8_t* data;
    size_t         len;
    size_t         pos;
    uint32_t       bitbuf;
    int            bitcnt;
    int            eof;
} BsReader;

static inline void bs_refill(BsReader* r) {
    while (r->bitcnt <= 16) {
        uint16_t hw = 0;
        if (r->pos + 2 <= r->len) {
            hw = (uint16_t)(r->data[r->pos] | ((uint16_t)r->data[r->pos + 1] << 8));
            r->pos += 2;
        } else {
            r->eof = 1;
        }
        r->bitbuf |= ((uint32_t)hw << (16 - r->bitcnt));
        r->bitcnt += 16;
    }
}

static inline uint32_t bs_peek16(BsReader* r) {
    bs_refill(r);
    return (r->bitbuf >> 16) & 0xFFFFu;
}

static inline void bs_skip(BsReader* r, int n) {
    r->bitbuf <<= n;
    r->bitcnt -= n;
}

static inline uint32_t bs_read(BsReader* r, int n) {
    bs_refill(r);
    uint32_t v = r->bitbuf >> (32 - n);
    r->bitbuf <<= n;
    r->bitcnt -= n;
    return v;
}

static inline int sign_extend_10(uint32_t v) {
    if (v & 0x200u) return (int)(v | ~0x3FFu);
    return (int)v;
}

static void idct_8x8(const float in[64], float out[64]) {
    float tmp[64];
    /* 1D row pass */
    for (int y = 0; y < 8; y++) {
        const float* row = in + y * 8;
        float* dst = tmp + y * 8;
        for (int x = 0; x < 8; x++) {
            float sum = 0.0f;
            for (int u = 0; u < 8; u++) {
                float c = row[u];
                if (c != 0.0f) sum += c * s_idct_cos[u][x];
            }
            dst[x] = sum;
        }
    }
    /* 1D column pass */
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) {
            float sum = 0.0f;
            for (int v = 0; v < 8; v++) {
                sum += tmp[v * 8 + x] * s_idct_cos[v][y];
            }
            out[y * 8 + x] = sum;
        }
    }
}

static int decode_mdec_block_v2(BsReader* r, int q_scale, float out_pixels[64]) {
    float coeff[64];
    memset(coeff, 0, sizeof(coeff));

    /* 10-bit signed DC coefficient */
    int dc = sign_extend_10(bs_read(r, 10));
    coeff[0] = (float)(dc * (int)k_mdec_iq[0]);

    int k = 0;
    while (k < 63) {
        uint32_t peek = bs_peek16(r);
        VlcLutEntry e = s_vlc_lut[peek];
        if (e.bits == 0) {
            /* Unrecognized VLC prefix; bail out of block cleanly */
            return 0;
        }
        bs_skip(r, e.bits);

        if (e.run == 0xFF) {
            /* EOB */
            break;
        }

        int run, level;
        if (e.run == 0xFE) {
            /* Escape: 6-bit unsigned run + 10-bit signed level */
            run   = (int)bs_read(r, 6);
            level = sign_extend_10(bs_read(r, 10));
        } else {
            run   = (int)e.run;
            level = (int)e.level;
            if (bs_read(r, 1)) level = -level;
        }

        k += run + 1;
        if (k >= 64) break;
        int z = k_mdec_zigzag[k];
        int val;
        if (q_scale == 0) {
            val = level * 2;
        } else {
            val = (level * (int)k_mdec_iq[z] * q_scale) / 8;
        }
        if (val >  1023) val =  1023;
        if (val < -1024) val = -1024;
        coeff[z] = (float)val;
    }

    idct_8x8(coeff, out_pixels);
    return 1;
}

static inline uint8_t clamp_u8(float v) {
    int iv = (int)(v + (v >= 0.0f ? 0.5f : -0.5f));
    if (iv < 0)   return 0;
    if (iv > 255) return 255;
    return (uint8_t)iv;
}

static int decode_mdec_frame_v2(const uint8_t* bs_data, size_t bs_len,
                                int width, int height, uint8_t* rgb_out) {
    if (bs_len < 8) return 0;
    uint16_t bs_magic = u16le(bs_data + 2);
    uint16_t q_scale  = u16le(bs_data + 4);
    uint16_t version  = u16le(bs_data + 6);
    if (bs_magic != 0x3800u || version != 2u) {
        return 0;
    }

    BsReader r;
    r.data   = bs_data + 8;
    r.len    = bs_len - 8;
    r.pos    = 0;
    r.bitbuf = 0;
    r.bitcnt = 0;
    r.eof    = 0;

    int mb_cols = (width  + 15) / 16;
    int mb_rows = (height + 15) / 16;

    float cr[64], cb[64], y_blk[4][64];

    /* PS1 MDEC streams macroblocks in vertical columns (top-to-bottom, left-to-right) */
    for (int mx = 0; mx < mb_cols; mx++) {
        for (int my = 0; my < mb_rows; my++) {
            decode_mdec_block_v2(&r, (int)q_scale, cr);
            decode_mdec_block_v2(&r, (int)q_scale, cb);
            decode_mdec_block_v2(&r, (int)q_scale, y_blk[0]);
            decode_mdec_block_v2(&r, (int)q_scale, y_blk[1]);
            decode_mdec_block_v2(&r, (int)q_scale, y_blk[2]);
            decode_mdec_block_v2(&r, (int)q_scale, y_blk[3]);

            int base_x = mx * 16;
            int base_y = my * 16;

            for (int dy = 0; dy < 16; dy++) {
                int py = base_y + dy;
                if (py >= height) break;
                int by = dy >> 3;
                int ly = dy & 7;
                int cy = dy >> 1;
                uint8_t* row = rgb_out + ((size_t)py * (size_t)width + (size_t)base_x) * 3u;

                for (int dx = 0; dx < 16; dx++) {
                    int px = base_x + dx;
                    if (px >= width) break;
                    int bx = dx >> 3;
                    int lx = dx & 7;
                    int cx = dx >> 1;

                    float Y  = y_blk[by * 2 + bx][ly * 8 + lx] + 128.0f;
                    float Cr = cr[cy * 8 + cx];
                    float Cb = cb[cy * 8 + cx];

                    float R = Y + 1.402f * Cr;
                    float G = Y - 0.344136f * Cb - 0.714136f * Cr;
                    float B = Y + 1.772f * Cb;

                    row[dx * 3 + 0] = clamp_u8(R);
                    row[dx * 3 + 1] = clamp_u8(G);
                    row[dx * 3 + 2] = clamp_u8(B);
                }
            }
        }
    }
    return 1;
}

/* ============================================================================
 * Minimal Self-Contained OpenGL 3.3 Core Video Presenter (State-Safe)
 * ============================================================================ */
static const char* s_fmv_vs_src =
    "#version 330 core\n"
    "layout(location = 0) in vec2 aPos;\n"
    "layout(location = 1) in vec2 aUV;\n"
    "out vec2 vUV;\n"
    "uniform vec2 uScale;\n"
    "void main() {\n"
    "    vUV = aUV;\n"
    "    gl_Position = vec4(aPos * uScale, 0.0, 1.0);\n"
    "}\n";

static const char* s_fmv_fs_src =
    "#version 330 core\n"
    "in vec2 vUV;\n"
    "out vec4 FragColor;\n"
    "uniform sampler2D uTex;\n"
    "void main() {\n"
    "    FragColor = vec4(texture(uTex, vUV).rgb, 1.0);\n"
    "}\n";

typedef struct {
    GLuint prog;
    GLint  u_scale;
    GLint  u_tex;
    GLuint vao;
    GLuint vbo;
    GLuint tex;
    int    tex_w;
    int    tex_h;
} FmvGlPresenter;

static GLuint compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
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

static int fmv_gl_init(FmvGlPresenter* g, int w, int h) {
    memset(g, 0, sizeof(*g));
    GLuint vs = compile_shader(GL_VERTEX_SHADER, s_fmv_vs_src);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, s_fmv_fs_src);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        return 0;
    }
    g->prog = glCreateProgram();
    glAttachShader(g->prog, vs);
    glAttachShader(g->prog, fs);
    glLinkProgram(g->prog);
    glDeleteShader(vs);
    glDeleteShader(fs);

    GLint ok = 0;
    glGetProgramiv(g->prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(g->prog);
        g->prog = 0;
        return 0;
    }

    g->u_scale = glGetUniformLocation(g->prog, "uScale");
    g->u_tex   = glGetUniformLocation(g->prog, "uTex");

    static const float verts[24] = {
        -1.0f, -1.0f,  0.0f, 1.0f,
         1.0f, -1.0f,  1.0f, 1.0f,
         1.0f,  1.0f,  1.0f, 0.0f,
        -1.0f, -1.0f,  0.0f, 1.0f,
         1.0f,  1.0f,  1.0f, 0.0f,
        -1.0f,  1.0f,  0.0f, 0.0f
    };

    glGenVertexArrays(1, &g->vao);
    glGenBuffers(1, &g->vbo);
    glBindVertexArray(g->vao);
    glBindBuffer(GL_ARRAY_BUFFER, g->vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (const void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (const void*)(2 * sizeof(float)));
    glBindVertexArray(0);

    glGenTextures(1, &g->tex);
    glBindTexture(GL_TEXTURE_2D, g->tex);
    GLint flt = g_frogger_cfg.bilinear_filter ? GL_LINEAR : GL_NEAREST;
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, flt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, flt);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, NULL);
    g->tex_w = w;
    g->tex_h = h;
    return 1;
}

static void fmv_gl_destroy(FmvGlPresenter* g) {
    if (g->tex)  glDeleteTextures(1, &g->tex);
    if (g->vbo)  glDeleteBuffers(1, &g->vbo);
    if (g->vao)  glDeleteVertexArrays(1, &g->vao);
    if (g->prog) glDeleteProgram(g->prog);
    memset(g, 0, sizeof(*g));
}

static void fmv_gl_present(FmvGlPresenter* g, SDL_Window* win, const uint8_t* rgb, int w, int h) {
    int win_w = 0, win_h = 0;
    SDL_GL_GetDrawableSize(win, &win_w, &win_h);
    if (win_w <= 0 || win_h <= 0) {
        PsyX_GetScreenSize(&win_w, &win_h);
        if (win_w <= 0) win_w = 1280;
        if (win_h <= 0) win_h = 720;
    }

    /* Aspect-correct 4:3 presentation (PS1 256x240 & 320x240 both display at 4:3 CRT aspect) */
    float target_aspect = 4.0f / 3.0f;
    float win_aspect    = (float)win_w / (float)win_h;
    float sx = 1.0f, sy = 1.0f;
    if (win_aspect > target_aspect) {
        sx = target_aspect / win_aspect;
    } else if (win_aspect < target_aspect) {
        sy = win_aspect / target_aspect;
    }

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, win_w, win_h);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);

    glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, g->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (w != g->tex_w || h != g->tex_h) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, w, h, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb);
        g->tex_w = w;
        g->tex_h = h;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, rgb);
    }

    glUseProgram(g->prog);
    glUniform2f(g->u_scale, sx, sy);
    glUniform1i(g->u_tex, 0);
    glBindVertexArray(g->vao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);

    SDL_GL_SwapWindow(win);
}

/* ============================================================================
 * Input Pump for FMV Playback (Clean Skip + Window Events)
 * ============================================================================ */
static int pump_fmv_input(int* out_quit_app) {
    SDL_Event ev;
    int skipped = 0;
    while (SDL_PollEvent(&ev)) {
        switch (ev.type) {
            case SDL_QUIT:
                *out_quit_app = 1;
                skipped = 1;
                break;
            case SDL_KEYDOWN:
                if (ev.key.repeat) break;
                if ((ev.key.keysym.mod & KMOD_ALT) && ev.key.keysym.sym == SDLK_RETURN) {
                    /* Allow Alt+Enter fullscreen toggle without skipping */
                    g_frogger_cfg.fullscreen = (g_frogger_cfg.fullscreen == 0) ? 1 : 0;
                    extern void FroggerWin32_ApplyWindowMode(void);
                    FroggerWin32_ApplyWindowMode();
                    break;
                }
                if (ev.key.keysym.sym == SDLK_RETURN ||
                    ev.key.keysym.sym == SDLK_KP_ENTER ||
                    ev.key.keysym.sym == SDLK_SPACE ||
                    ev.key.keysym.sym == SDLK_ESCAPE ||
                    ev.key.keysym.sym == SDLK_z ||
                    ev.key.keysym.sym == SDLK_x) {
                    skipped = 1;
                }
                break;
            case SDL_MOUSEBUTTONDOWN:
                if (ev.button.button == SDL_BUTTON_LEFT || ev.button.button == SDL_BUTTON_RIGHT) {
                    skipped = 1;
                }
                break;
            case SDL_CONTROLLERBUTTONDOWN:
                if (ev.cbutton.button == SDL_CONTROLLER_BUTTON_A ||
                    ev.cbutton.button == SDL_CONTROLLER_BUTTON_B ||
                    ev.cbutton.button == SDL_CONTROLLER_BUTTON_START ||
                    ev.cbutton.button == SDL_CONTROLLER_BUTTON_BACK) {
                    skipped = 1;
                }
                break;
            default:
                break;
        }
    }
    return skipped;
}

/* ============================================================================
 * 1997 PC ARMovie / Escape 130 (.RPL) Movie Decoder (Video 130 + 16-bit PCM)
 * ============================================================================ */
static int rpl_read_sector(FILE* f, int sec_sz, int data_off, uint32_t lba, uint8_t out2048[2048]) {
    if (seek64(f, (uint64_t)lba * (uint64_t)sec_sz + (uint64_t)data_off) != 0) return 0;
    return fread(out2048, 1, 2048, f) == 2048;
}

static int rpl_read_bytes(FILE* f, int sec_sz, int data_off, uint32_t file_lba, uint32_t file_size,
                          uint32_t offset, uint8_t* dst, uint32_t len) {
    if (offset > file_size || len > file_size - offset) return 0;
    uint32_t rem = len;
    uint32_t cur = offset;
    uint8_t sec[2048];
    while (rem > 0) {
        uint32_t s_idx  = cur / 2048u;
        uint32_t in_sec = cur % 2048u;
        uint32_t take   = 2048u - in_sec;
        if (take > rem) take = rem;
        if (!rpl_read_sector(f, sec_sz, data_off, file_lba + s_idx, sec)) return 0;
        memcpy(dst, sec + in_sec, take);
        dst += take;
        cur += take;
        rem -= take;
    }
    return 1;
}

static int rpl_find_iso_entry(FILE* f, int sec_sz, int data_off, uint32_t dir_lba, uint32_t dir_size,
                              const char* target, uint32_t* out_lba, uint32_t* out_size, int* out_is_dir) {
    uint32_t nsec = (dir_size + 2047u) / 2048u;
    if (nsec > 32u) nsec = 32u;
    uint8_t sec[2048];
    for (uint32_t s = 0; s < nsec; s++) {
        if (!rpl_read_sector(f, sec_sz, data_off, dir_lba + s, sec)) break;
        size_t pos = 0;
        while (pos + 33u <= 2048u) {
            uint8_t rlen = sec[pos];
            if (rlen == 0 || pos + rlen > 2048u) break;
            uint8_t nlen = sec[pos + 32];
            if (pos + 33u + nlen <= 2048u) {
                const char* nm = (const char*)(sec + pos + 33);
                if (ieq_iso_name(nm, nlen, target)) {
                    if (out_lba)    *out_lba    = u32le(sec + pos + 2);
                    if (out_size)   *out_size   = u32le(sec + pos + 10);
                    if (out_is_dir) *out_is_dir = (sec[pos + 25] & 2) ? 1 : 0;
                    return 1;
                }
            }
            pos += rlen;
        }
    }
    return 0;
}

static int locate_pc_rpl_file(FILE* f, const char* str_filename, uint32_t* out_lba, uint32_t* out_size,
                              int* out_sec_sz, int* out_data_off) {
    extern void FroggerWin32_GetDiscSectorLayout(int* sec_sz, int* data_off);
    int sec_sz = 2352, data_off = 24;
    FroggerWin32_GetDiscSectorLayout(&sec_sz, &data_off);

    char rpl_name[64];
    strncpy(rpl_name, str_filename, sizeof(rpl_name) - 1);
    rpl_name[sizeof(rpl_name) - 1] = '\0';
    char* dot = strrchr(rpl_name, '.');
    if (dot && (size_t)(dot - rpl_name) + 5u < sizeof(rpl_name)) {
        strcpy(dot, ".RPL");
    }

    uint8_t pvd[2048];
    if (!rpl_read_sector(f, sec_sz, data_off, 16, pvd) || memcmp(pvd, "\x01""CD001", 6) != 0)
        return 0;
    uint32_t root_lba  = u32le(pvd + 156 + 2);
    uint32_t root_size = u32le(pvd + 156 + 10);
    uint32_t vid_lba = 0, vid_size = 0;
    int is_dir = 0;
    if (!rpl_find_iso_entry(f, sec_sz, data_off, root_lba, root_size, "VIDEO", &vid_lba, &vid_size, &is_dir) || !is_dir)
        return 0;
    if (!rpl_find_iso_entry(f, sec_sz, data_off, vid_lba, vid_size, rpl_name, out_lba, out_size, &is_dir) || is_dir)
        return 0;

    if (out_sec_sz)   *out_sec_sz   = sec_sz;
    if (out_data_off) *out_data_off = data_off;
    return 1;
}

typedef struct {
    const uint8_t* buf;
    uint32_t       bitpos;
    uint32_t       maxbits;
} EscBitReader;

static uint32_t esc_gb(EscBitReader* br, int n) {
    uint32_t val = 0;
    for (int i = 0; i < n; i++) {
        if (br->bitpos >= br->maxbits) return 0;
        uint32_t b = (br->buf[br->bitpos >> 3] >> (br->bitpos & 7u)) & 1u;
        val |= (b << i);
        br->bitpos++;
    }
    return val;
}

static int8_t s_esc130_sign[64][4];
static int    s_esc130_inited = 0;

static void esc130_init_tables(void) {
    if (s_esc130_inited) return;
    s_esc130_inited = 1;
    static const int8_t k_vals[3] = { 0, 1, -1 };
    int idx = 0;
    for (int a = 0; a < 3 && idx < 64; a++) {
        for (int b = 0; b < 3 && idx < 64; b++) {
            for (int c = 0; c < 3 && idx < 64; c++) {
                for (int d = 0; d < 3 && idx < 64; d++) {
                    int8_t s0 = k_vals[a], s1 = k_vals[b], s2 = k_vals[c], s3 = k_vals[d];
                    int has_pos = (s0 > 0 || s1 > 0 || s2 > 0 || s3 > 0);
                    int has_neg = (s0 < 0 || s1 < 0 || s2 < 0 || s3 < 0);
                    if (has_pos && has_neg) {
                        s_esc130_sign[idx][0] = s0;
                        s_esc130_sign[idx][1] = s1;
                        s_esc130_sign[idx][2] = s2;
                        s_esc130_sign[idx][3] = s3;
                        idx++;
                    }
                }
            }
        }
    }
    for (int m = 1; m < 15 && idx < 64; m++) {
        s_esc130_sign[idx][0] = (int8_t)((m >> 0) & 1);
        s_esc130_sign[idx][1] = (int8_t)((m >> 1) & 1);
        s_esc130_sign[idx][2] = (int8_t)((m >> 2) & 1);
        s_esc130_sign[idx][3] = (int8_t)((m >> 3) & 1);
        idx++;
    }
}

static uint8_t esc_clamp_u8(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static void esc130_decode_frame(const uint8_t* data, uint32_t size, int w, int h,
                                uint8_t* y_plane, uint8_t* cb_plane, uint8_t* cr_plane,
                                uint8_t* out_rgb) {
    static const int8_t  k_luma_adj[8]   = { -4, -3, -2, -1, 1, 2, 3, 4 };
    static const uint8_t k_off_tbl[4]    = { 2, 4, 10, 20 };
    static const int8_t  k_cb_adj[8]     = {  1,  1,  0, -1, -1, -1,  0,  1 };
    static const int8_t  k_cr_adj[8]     = {  0,  1,  1,  1,  0, -1, -1, -1 };

    esc130_init_tables();
    if (size <= 16u) return;

    EscBitReader br;
    br.buf     = data;
    br.bitpos  = 16u * 8u;
    br.maxbits = size * 8u;

    int bw = w / 2;
    int bh = h / 2;
    int cur_y = 0, cur_cb = 16, cur_cr = 16;
    int skip = -1;

    for (int by = 0; by < bh; by++) {
        for (int bx = 0; bx < bw; bx++) {
            if (skip == -1) {
                if (esc_gb(&br, 1) == 1u) {
                    skip = 0;
                } else {
                    uint32_t v = esc_gb(&br, 3);
                    if (v != 0u) {
                        skip = (int)v;
                    } else {
                        v = esc_gb(&br, 8);
                        if (v != 0u) skip = (int)v + 7;
                        else         skip = (int)esc_gb(&br, 15) + 262;
                    }
                }
            }

            int y00 = (by * 2) * w + (bx * 2);
            int y01 = y00 + 1;
            int y10 = y00 + w;
            int y11 = y10 + 1;
            int ci  = by * bw + bx;

            if (skip > 0) {
                skip--;
                cur_y  = y_plane[y00];
                cur_cb = cb_plane[ci];
                cur_cr = cr_plane[ci];
            } else {
                skip = -1;
                int py[4];
                if (esc_gb(&br, 1) == 1u) {
                    uint32_t pat = esc_gb(&br, 6);
                    uint32_t d   = esc_gb(&br, 2);
                    int base_y   = (int)esc_gb(&br, 5) * 2;
                    int off      = (int)k_off_tbl[d & 3u];
                    for (int k = 0; k < 4; k++) {
                        int v = base_y + (int)s_esc130_sign[pat & 63u][k] * off;
                        if (v < 0) v = 0;
                        if (v > 63) v = 63;
                        py[k] = v;
                    }
                    cur_y = base_y;
                } else {
                    if (esc_gb(&br, 1) == 1u) {
                        if (esc_gb(&br, 1) == 0u) {
                            cur_y += (int)k_luma_adj[esc_gb(&br, 3) & 7u];
                        } else {
                            cur_y = (int)esc_gb(&br, 6);
                        }
                        if (cur_y < 0) cur_y = 0;
                        if (cur_y > 63) cur_y = 63;
                    }
                    py[0] = py[1] = py[2] = py[3] = cur_y;
                }

                if (esc_gb(&br, 1) == 1u) {
                    if (esc_gb(&br, 1) == 0u) {
                        uint32_t ca = esc_gb(&br, 3) & 7u;
                        cur_cb += (int)k_cb_adj[ca];
                        cur_cr += (int)k_cr_adj[ca];
                    } else {
                        cur_cb = (int)esc_gb(&br, 5);
                        cur_cr = (int)esc_gb(&br, 5);
                    }
                    if (cur_cb < 0) cur_cb = 0;
                    if (cur_cb > 31) cur_cb = 31;
                    if (cur_cr < 0) cur_cr = 0;
                    if (cur_cr > 31) cur_cr = 31;
                }

                y_plane[y00] = (uint8_t)py[0];
                y_plane[y01] = (uint8_t)py[1];
                y_plane[y10] = (uint8_t)py[2];
                y_plane[y11] = (uint8_t)py[3];
                cb_plane[ci] = (uint8_t)cur_cb;
                cr_plane[ci] = (uint8_t)cur_cr;
            }

            /* Convert 2x2 YCbCr block to RGB24 */
            int cb = ((int)cb_plane[ci] - 16) * 8;
            int cr = ((int)cr_plane[ci] - 16) * 8;
            int dr = (359 * cr) >> 8;
            int dg = (-88 * cb - 183 * cr) >> 8;
            int db = (454 * cb) >> 8;

            int y_idx[4] = { y00, y01, y10, y11 };
            for (int k = 0; k < 4; k++) {
                int yy = (int)y_plane[y_idx[k]] * 4;
                uint8_t* dst = out_rgb + (size_t)y_idx[k] * 3u;
                dst[0] = esc_clamp_u8(yy + dr);
                dst[1] = esc_clamp_u8(yy + dg);
                dst[2] = esc_clamp_u8(yy + db);
            }
        }
    }
}

typedef struct {
    uint32_t offset;
    uint32_t video_size;
    uint32_t audio_size;
} RplChunkEntry;

typedef struct {
    int            width;
    int            height;
    double         fps;
    int            audio_rate;
    int            audio_ch;
    int            audio_bits;
    int            num_chunks;
    RplChunkEntry* chunks;
} RplMovieInfo;

static int parse_rpl_movie(FILE* f, int sec_sz, int data_off, uint32_t lba, uint32_t size, RplMovieInfo* out) {
    memset(out, 0, sizeof(*out));
    uint8_t hdr[1024];
    if (!rpl_read_bytes(f, sec_sz, data_off, lba, size, 0, hdr, sizeof(hdr))) return 0;
    hdr[sizeof(hdr) - 1] = '\0';
    if (strncmp((const char*)hdr, "ARMovie", 7) != 0) return 0;

    /* Split header into lines (0..20) */
    char* lines[24];
    int nlines = 0;
    char* p = (char*)hdr;
    while (nlines < 24 && *p) {
        lines[nlines++] = p;
        char* nl = strchr(p, '\n');
        if (!nl) break;
        *nl = '\0';
        if (nl > p && nl[-1] == '\r') nl[-1] = '\0';
        p = nl + 1;
    }
    if (nlines < 18) return 0;

    int vfmt = atoi(lines[4]);
    out->width      = atoi(lines[5]);
    out->height     = atoi(lines[6]);
    out->fps        = atof(lines[8]);
    out->audio_rate = atoi(lines[10]);
    out->audio_ch   = atoi(lines[11]);
    out->audio_bits = atoi(lines[12]);
    out->num_chunks = atoi(lines[14]);
    uint32_t cat_off = (uint32_t)strtoul(lines[17], NULL, 10);

    if (vfmt != 130 || out->width <= 0 || out->height <= 0 || out->width > 640 || out->height > 480) return 0;
    if (out->fps < 1.0 || out->fps > 60.0) out->fps = 25.0;
    if (out->num_chunks <= 0 || out->num_chunks > 20000 || cat_off >= size) return 0;

    uint32_t cat_len = size - cat_off;
    if (cat_len > 512u * 1024u) cat_len = 512u * 1024u;
    char* cat_buf = (char*)malloc(cat_len + 1u);
    if (!cat_buf) return 0;
    if (!rpl_read_bytes(f, sec_sz, data_off, lba, size, cat_off, (uint8_t*)cat_buf, cat_len)) {
        free(cat_buf);
        return 0;
    }
    cat_buf[cat_len] = '\0';

    out->chunks = (RplChunkEntry*)calloc((size_t)out->num_chunks, sizeof(RplChunkEntry));
    if (!out->chunks) { free(cat_buf); return 0; }

    int parsed = 0;
    char* cp = cat_buf;
    while (parsed < out->num_chunks && *cp) {
        while (*cp == '\r' || *cp == '\n' || *cp == ' ' || *cp == '\t') cp++;
        if (!*cp) break;
        unsigned long coff = 0, cvsz = 0, casz = 0;
        if (sscanf(cp, "%lu,%lu;%lu", &coff, &cvsz, &casz) == 3 ||
            sscanf(cp, "%lu , %lu ; %lu", &coff, &cvsz, &casz) == 3) {
            out->chunks[parsed].offset     = (uint32_t)coff;
            out->chunks[parsed].video_size = (uint32_t)cvsz;
            out->chunks[parsed].audio_size = (uint32_t)casz;
            parsed++;
        }
        char* nl = strchr(cp, '\n');
        if (!nl) break;
        cp = nl + 1;
    }
    free(cat_buf);
    out->num_chunks = parsed;
    return parsed > 0;
}

static int play_pc_rpl_stream(FILE* f, const char* filename, int max_frames) {
    uint32_t lba = 0, file_size = 0;
    int sec_sz = 2352, data_off = 24;
    if (!locate_pc_rpl_file(f, filename, &lba, &file_size, &sec_sz, &data_off) || file_size == 0) {
        fprintf(stderr, "[FroggerFMV] PC RPL stream for '%s' not found on disc.\n", filename);
        return 0;
    }

    RplMovieInfo info;
    if (!parse_rpl_movie(f, sec_sz, data_off, lba, file_size, &info)) {
        fprintf(stderr, "[FroggerFMV] Failed to parse PC RPL header for '%s'.\n", filename);
        return 0;
    }

    /* PC .RPL streams run at 25 fps (HASLOGO=1190, INTRO=815, OUTRO=496) or 15 fps (CREDITS=2029)
     * and always play to Movie_GetTotalFrames (frogger-pc-decomp/u43d6a0.c:140); ignore PS1's
     * 15-fps str_numframes cap so PC movies are never truncated mid-playback. */
    (void)max_frames;
    int total_frames = info.num_chunks;

    printf("[FroggerFMV] Playing PC Escape 130 %s (%dx%d @ %.1f fps, %d frames, %d Hz %dch)\n",
           filename, info.width, info.height, info.fps, total_frames, info.audio_rate, info.audio_ch);
    fflush(stdout);

    FroggerXA_Stop();

    /* Pre-demux linear PCM audio across all chunks into OpenAL (Eidos Escape 2.0 16-bit RPL
     * audio is signed 16-bit little-endian PCM despite the header's "(LINEAR UNSIGNED)" label). */
    ALuint al_buf = 0, al_src = 0;
    int audio_active = 0;
    if (info.audio_rate > 0 && info.audio_ch > 0 && alcGetCurrentContext() != NULL) {
        uint64_t total_ab64 = 0;
        for (int i = 0; i < total_frames; i++) {
            uint64_t aoff64 = (uint64_t)info.chunks[i].offset + (uint64_t)info.chunks[i].video_size;
            uint64_t asz64  = (uint64_t)info.chunks[i].audio_size;
            if (aoff64 <= (uint64_t)file_size && asz64 <= (uint64_t)file_size - aoff64) {
                total_ab64 += asz64;
            }
        }
        if (total_ab64 > 0 && total_ab64 <= 64ULL * 1024ULL * 1024ULL) {
            size_t total_ab = (size_t)total_ab64;
            uint8_t* abuf = (uint8_t*)malloc(total_ab);
            if (abuf) {
                size_t aw = 0;
                for (int i = 0; i < total_frames; i++) {
                    uint32_t asz = info.chunks[i].audio_size;
                    if (asz == 0 || asz > total_ab - aw) continue;
                    uint64_t aoff64 = (uint64_t)info.chunks[i].offset + (uint64_t)info.chunks[i].video_size;
                    if (aoff64 > (uint64_t)file_size || (uint64_t)asz > (uint64_t)file_size - aoff64) continue;
                    if (rpl_read_bytes(f, sec_sz, data_off, lba, file_size, (uint32_t)aoff64, abuf + aw, asz)) {
                        aw += asz;
                    }
                }
                if (aw > 0) {
                    size_t frame_align = (size_t)info.audio_ch * ((info.audio_bits == 16) ? 2u : 1u);
                    if (frame_align > 0) aw -= (aw % frame_align);
                }
                if (aw > 0) {
                    alGenBuffers(1, &al_buf);
                    alGenSources(1, &al_src);
                    ALenum fmt = (info.audio_bits == 16)
                        ? ((info.audio_ch == 2) ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16)
                        : ((info.audio_ch == 2) ? AL_FORMAT_STEREO8  : AL_FORMAT_MONO8);
                    alBufferData(al_buf, fmt, abuf, (ALsizei)aw, info.audio_rate);
                    alSourcei(al_src, AL_BUFFER, (ALint)al_buf);
                    alSourcei(al_src, AL_SOURCE_RELATIVE, AL_TRUE);
                    alSource3f(al_src, AL_POSITION, 0.0f, 0.0f, 0.0f);
                    float vol = (float)Music_volume / 8.0f;
                    if (vol < 0.0f) vol = 0.0f;
                    if (vol > 1.0f) vol = 1.0f;
                    alSourcef(al_src, AL_GAIN, vol);
                    audio_active = 1;
                }
                free(abuf);
            }
        }
    }

    /* Save OpenGL state */
    GLint prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_ebo = 0;
    GLint prev_tex = 0, prev_active_tex = 0;
    GLint prev_fbo = 0, prev_read_fbo = 0, prev_vp[4] = { 0 }, prev_unpack = 4;
    GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean prev_depth   = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prev_cull    = glIsEnabled(GL_CULL_FACE);
    GLboolean prev_blend   = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prev_ebo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read_fbo);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);

    SDL_Window* win = SDL_GL_GetCurrentWindow();
    FmvGlPresenter glp;
    int gl_ok = (win != NULL) ? fmv_gl_init(&glp, info.width, info.height) : 0;

    {
        SDL_Event drain;
        while (SDL_PollEvent(&drain)) {}
    }

    size_t npix = (size_t)info.width * (size_t)info.height;
    uint8_t* y_plane  = (uint8_t*)calloc(1, npix);
    uint8_t* cb_plane = (uint8_t*)malloc(npix / 4u);
    uint8_t* cr_plane = (uint8_t*)malloc(npix / 4u);
    uint8_t* rgb_buf  = (uint8_t*)calloc(1, npix * 3u);
    uint8_t* vbuf     = (uint8_t*)malloc(256u * 1024u);
    int skipped = 0, quit_app = 0;

    if (cb_plane) memset(cb_plane, 16, npix / 4u);
    if (cr_plane) memset(cr_plane, 16, npix / 4u);

    if (gl_ok && y_plane && cb_plane && cr_plane && rgb_buf && vbuf) {
        if (audio_active) alSourcePlay(al_src);

        uint64_t perf_freq  = SDL_GetPerformanceFrequency();
        uint64_t start_tick = SDL_GetPerformanceCounter();
        double frame_sec    = 1.0 / info.fps;

        for (int fi = 0; fi < total_frames && !skipped; fi++) {
            uint32_t vsz = info.chunks[fi].video_size;
            if (vsz > 0 && vsz <= 256u * 1024u) {
                if (rpl_read_bytes(f, sec_sz, data_off, lba, file_size, info.chunks[fi].offset, vbuf, vsz)) {
                    esc130_decode_frame(vbuf, vsz, info.width, info.height, y_plane, cb_plane, cr_plane, rgb_buf);
                }
            }
            fmv_gl_present(&glp, win, rgb_buf, info.width, info.height);

            double target_sec = (double)(fi + 1) * frame_sec;
            for (;;) {
                if (pump_fmv_input(&quit_app)) { skipped = 1; break; }
                double now_sec = 0.0;
                if (audio_active) {
                    ALint st = 0;
                    alGetSourcei(al_src, AL_SOURCE_STATE, &st);
                    if (st == AL_PLAYING) {
                        ALfloat off = 0.0f;
                        alGetSourcef(al_src, AL_SEC_OFFSET, &off);
                        now_sec = (double)off;
                    } else {
                        now_sec = (double)(SDL_GetPerformanceCounter() - start_tick) / (double)perf_freq;
                    }
                } else {
                    now_sec = (double)(SDL_GetPerformanceCounter() - start_tick) / (double)perf_freq;
                }
                if (now_sec >= target_sec) break;
                double rem_ms = (target_sec - now_sec) * 1000.0;
                SDL_Delay(rem_ms > 4.0 ? 2 : 1);
            }
        }
    }

    free(vbuf);
    free(rgb_buf);
    free(cr_plane);
    free(cb_plane);
    free(y_plane);
    free(info.chunks);

    if (gl_ok) fmv_gl_destroy(&glp);

    if (audio_active) {
        alSourceStop(al_src);
        alSourcei(al_src, AL_BUFFER, 0);
        alDeleteSources(1, &al_src);
        alDeleteBuffers(1, &al_buf);
    }

    /* Restore OpenGL state */
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prev_fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prev_read_fbo);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture((GLenum)prev_active_tex);
    glBindVertexArray((GLuint)prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)prev_ebo);
    glUseProgram((GLuint)prev_prog);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (prev_depth)   glEnable(GL_DEPTH_TEST);   else glDisable(GL_DEPTH_TEST);
    if (prev_cull)    glEnable(GL_CULL_FACE);    else glDisable(GL_CULL_FACE);
    if (prev_blend)   glEnable(GL_BLEND);        else glDisable(GL_BLEND);

    if (quit_app) {
        extern void FroggerWin32_RequestCleanExit(void);
        FroggerWin32_RequestCleanExit();
    }
    return skipped ? 1 : 0;
}

/* ============================================================================
 * Public Playback Entry Point
 * ============================================================================ */
int FroggerFMV_PlayStream(const char* filename, int expected_w, int expected_h, int max_frames) {
    extern const char* FroggerWin32_GetActiveDiscPath(void);
    const char* disc_path = FroggerWin32_GetActiveDiscPath();
    if (!filename || !filename[0]) return 0;
    if (!disc_path || !disc_path[0]) return 0;

    mdec_init_tables();

    FILE* f = fopen(disc_path, "rb");
    if (!f) {
        fprintf(stderr, "[FroggerFMV] Cannot open disc image '%s' for %s\n",
                disc_path, filename);
        return 0;
    }

    {
        extern int FroggerWin32_IsPcDisc(void);
        if (FroggerWin32_IsPcDisc()) {
            int ok = play_pc_rpl_stream(f, filename, max_frames);
            fclose(f);
            return ok;
        }
    }

    uint32_t lba = 0, sectors = 0;
    if (!locate_iso_file(f, filename, &lba, &sectors) || sectors == 0) {
        fprintf(stderr, "[FroggerFMV] Stream '%s' not found on disc image.\n", filename);
        fclose(f);
        return 0;
    }

    printf("[FroggerFMV] Playing %s (LBA %u, %u sectors, %dx%d, %d frames)\n",
           filename, lba, sectors, expected_w, expected_h, max_frames);
    fflush(stdout);

    /* Stop any active XA music track while the FMV plays */
    FroggerXA_Stop();

    /* Pre-demux interleaved XA-ADPCM audio track into an OpenAL buffer */
    int audio_samples = 0, audio_ch = 2, audio_rate = 37800;
    int16_t* pcm = demux_str_audio(f, lba, sectors, &audio_samples, &audio_ch, &audio_rate);

    ALuint al_buf = 0, al_src = 0;
    int audio_active = 0;
    if (pcm && audio_samples > 0 && alcGetCurrentContext() != NULL) {
        alGenBuffers(1, &al_buf);
        alGenSources(1, &al_src);
        ALenum fmt = (audio_ch == 2) ? AL_FORMAT_STEREO16 : AL_FORMAT_MONO16;
        alBufferData(al_buf, fmt, pcm, (ALsizei)(audio_samples * (int)sizeof(int16_t)), audio_rate);
        alSourcei(al_src, AL_BUFFER, (ALint)al_buf);
        alSourcei(al_src, AL_SOURCE_RELATIVE, AL_TRUE);
        alSource3f(al_src, AL_POSITION, 0.0f, 0.0f, 0.0f);
        float vol = (float)Music_volume / 8.0f;
        if (vol < 0.0f) vol = 0.0f;
        if (vol > 1.0f) vol = 1.0f;
        alSourcef(al_src, AL_GAIN, vol);
        audio_active = 1;
    }
    free(pcm);

    /* Save OpenGL state so PsyCross resumes seamlessly */
    GLint prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_ebo = 0;
    GLint prev_tex = 0, prev_active_tex = 0;
    GLint prev_fbo = 0, prev_read_fbo = 0, prev_vp[4] = { 0 }, prev_unpack = 4;
    GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);
    GLboolean prev_depth   = glIsEnabled(GL_DEPTH_TEST);
    GLboolean prev_cull    = glIsEnabled(GL_CULL_FACE);
    GLboolean prev_blend   = glIsEnabled(GL_BLEND);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &prev_ebo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &prev_active_tex);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &prev_read_fbo);
    glGetIntegerv(GL_VIEWPORT, prev_vp);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &prev_unpack);

    SDL_Window* win = SDL_GL_GetCurrentWindow();
    FmvGlPresenter glp;
    int gl_ok = (win != NULL) ? fmv_gl_init(&glp, expected_w > 0 ? expected_w : 320,
                                                  expected_h > 0 ? expected_h : 240) : 0;

    /* Drain stale input events before playback starts */
    {
        SDL_Event drain;
        while (SDL_PollEvent(&drain)) {}
    }

    uint8_t* frame_bs  = (uint8_t*)malloc(256 * 1024);
    uint8_t* rgb_buf   = (uint8_t*)calloc(1, 384 * 256 * 3);
    int skipped        = 0;
    int quit_app       = 0;

    if (gl_ok && frame_bs && rgb_buf && seek64(f, (uint64_t)lba * 2352u) == 0) {
        if (audio_active) {
            alSourcePlay(al_src);
        }

        uint64_t perf_freq  = SDL_GetPerformanceFrequency();
        uint64_t start_tick = SDL_GetPerformanceCounter();

        uint8_t sec[2352];
        uint32_t cur_frame_num = 0;
        uint16_t cur_chunk_cnt = 0;
        uint16_t cur_width     = 0;
        uint16_t cur_height    = 0;
        uint32_t cur_demux_sz  = 0;
        uint16_t got_chunks    = 0;
        int      frames_shown  = 0;

        for (uint32_t s = 0; s < sectors && !skipped; s++) {
            if (fread(sec, 1, 2352, f) != 2352) break;
            uint8_t sm = sec[18];
            if ((sm & 0x20u) != 0) continue; /* Skip Form2 audio sectors */

            const uint8_t* ud = sec + 24;
            uint16_t magic = u16le(ud + 0);
            uint16_t type  = u16le(ud + 2);
            if (magic != 0x0160u || type != 0x8001u) continue;

            uint16_t chunk_idx  = u16le(ud + 4);
            uint16_t chunk_cnt  = u16le(ud + 6);
            uint32_t frame_num  = u32le(ud + 8);
            uint32_t demux_size = u32le(ud + 12);
            uint16_t width      = u16le(ud + 16);
            uint16_t height     = u16le(ud + 18);

            if (chunk_cnt == 0 || chunk_idx >= chunk_cnt) continue;
            if ((size_t)chunk_cnt * 2016u > 256u * 1024u) continue;
            if (width == 0 || height == 0 || width > 384 || height > 256) continue;

            if (frame_num != cur_frame_num) {
                cur_frame_num = frame_num;
                cur_chunk_cnt = chunk_cnt;
                cur_width     = width;
                cur_height    = height;
                cur_demux_sz  = demux_size;
                got_chunks    = 0;
            }

            memcpy(frame_bs + (size_t)chunk_idx * 2016u, ud + 32, 2016u);
            got_chunks++;

            if (got_chunks == cur_chunk_cnt) {
                size_t bs_len = cur_demux_sz;
                if (bs_len == 0 || bs_len > (size_t)cur_chunk_cnt * 2016u) {
                    bs_len = (size_t)cur_chunk_cnt * 2016u;
                }

                if (decode_mdec_frame_v2(frame_bs, bs_len, (int)cur_width, (int)cur_height, rgb_buf)) {
                    /* Pace to exact PS1 2x CD-ROM stream timeline (150 sectors/sec) against OpenAL audio clock */
                    double target_sec = (double)s / 150.0;
                    for (;;) {
                        if (pump_fmv_input(&quit_app)) {
                            skipped = 1;
                            break;
                        }
                        double now_sec = 0.0;
                        if (audio_active) {
                            ALint st = AL_STOPPED;
                            alGetSourcei(al_src, AL_SOURCE_STATE, &st);
                            if (st == AL_PLAYING) {
                                ALfloat off = 0.0f;
                                alGetSourcef(al_src, AL_SEC_OFFSET, &off);
                                now_sec = (double)off;
                            } else {
                                now_sec = (double)(SDL_GetPerformanceCounter() - start_tick) / (double)perf_freq;
                            }
                        } else {
                            now_sec = (double)(SDL_GetPerformanceCounter() - start_tick) / (double)perf_freq;
                        }
                        double rem = target_sec - now_sec;
                        if (rem <= 0.002) break;
                        SDL_Delay(rem > 0.010 ? 5 : 1);
                    }
                    if (skipped) break;

                    fmv_gl_present(&glp, win, rgb_buf, (int)cur_width, (int)cur_height);
                    frames_shown++;
                    if (max_frames > 0 && frames_shown >= max_frames) {
                        break;
                    }
                }
                got_chunks = 0;
            }
        }
    }

    free(rgb_buf);
    free(frame_bs);
    fclose(f);

    if (audio_active) {
        alSourceStop(al_src);
        alSourcei(al_src, AL_BUFFER, 0);
        alDeleteSources(1, &al_src);
        alDeleteBuffers(1, &al_buf);
    }

    if (gl_ok) {
        /* Unbind our objects before deleting so driver state stays clean */
        glUseProgram(0);
        glBindVertexArray(0);
        glBindBuffer(GL_ARRAY_BUFFER, 0);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0);
        fmv_gl_destroy(&glp);
    }

    /* Restore OpenGL state cleanly for PsyCross */
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)prev_fbo);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)prev_read_fbo);
    glViewport(prev_vp[0], prev_vp[1], prev_vp[2], prev_vp[3]);
    glPixelStorei(GL_UNPACK_ALIGNMENT, prev_unpack);
    glUseProgram((GLuint)prev_prog);
    glBindVertexArray((GLuint)prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)prev_vbo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, (GLuint)prev_ebo);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    glActiveTexture((GLenum)prev_active_tex);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (prev_depth)   glEnable(GL_DEPTH_TEST);   else glDisable(GL_DEPTH_TEST);
    if (prev_cull)    glEnable(GL_CULL_FACE);    else glDisable(GL_CULL_FACE);
    if (prev_blend)   glEnable(GL_BLEND);        else glDisable(GL_BLEND);

    if (quit_app) {
        extern void FroggerWin32_RequestCleanExit(void);
        FroggerWin32_RequestCleanExit();
    }

    return skipped ? 1 : 0;
}

/* ============================================================================
 * Automated Verification Helper: Dump Decoded RGB24 Frame to 24-bit BMP
 * ============================================================================ */
static int write_rgb24_bmp(const char* path, const uint8_t* rgb, int w, int h) {
    FILE* f = fopen(path, "wb");
    if (!f) return 0;
    int row_stride = (w * 3 + 3) & ~3;
    uint32_t img_size = (uint32_t)(row_stride * h);
    uint32_t file_size = 54u + img_size;
    uint8_t hdr[54];
    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B'; hdr[1] = 'M';
    hdr[2] = (uint8_t)(file_size);
    hdr[3] = (uint8_t)(file_size >> 8);
    hdr[4] = (uint8_t)(file_size >> 16);
    hdr[5] = (uint8_t)(file_size >> 24);
    hdr[10] = 54;
    hdr[14] = 40;
    hdr[18] = (uint8_t)(w);
    hdr[19] = (uint8_t)(w >> 8);
    hdr[22] = (uint8_t)(h);
    hdr[23] = (uint8_t)(h >> 8);
    hdr[26] = 1;
    hdr[28] = 24;
    hdr[34] = (uint8_t)(img_size);
    hdr[35] = (uint8_t)(img_size >> 8);
    hdr[36] = (uint8_t)(img_size >> 16);
    hdr[37] = (uint8_t)(img_size >> 24);
    fwrite(hdr, 1, 54, f);

    uint8_t* row = (uint8_t*)calloc(1, (size_t)row_stride);
    if (row) {
        for (int y = h - 1; y >= 0; y--) {
            const uint8_t* src = rgb + (size_t)y * (size_t)w * 3u;
            for (int x = 0; x < w; x++) {
                row[x * 3 + 0] = src[x * 3 + 2]; /* B */
                row[x * 3 + 1] = src[x * 3 + 1]; /* G */
                row[x * 3 + 2] = src[x * 3 + 0]; /* R */
            }
            fwrite(row, 1, (size_t)row_stride, f);
        }
        free(row);
    }
    fclose(f);
    return 1;
}

int FroggerFMV_DumpFrameBMP(const char* filename, int target_frame, const char* out_bmp_path) {
    extern const char* FroggerWin32_GetActiveDiscPath(void);
    const char* disc_path = FroggerWin32_GetActiveDiscPath();
    if (!filename || !out_bmp_path || !disc_path || !disc_path[0]) return 1;
    mdec_init_tables();

    FILE* f = fopen(disc_path, "rb");
    if (!f) return 1;

    uint32_t lba = 0, sectors = 0;
    if (!locate_iso_file(f, filename, &lba, &sectors)) {
        uint32_t rpl_lba = 0, rpl_sz = 0;
        int sec_sz = 2352, data_off = 24;
        if (locate_pc_rpl_file(f, filename, &rpl_lba, &rpl_sz, &sec_sz, &data_off)) {
            RplMovieInfo info;
            if (!parse_rpl_movie(f, sec_sz, data_off, rpl_lba, rpl_sz, &info)) {
                fclose(f);
                return 1;
            }
            int limit = target_frame;
            if (limit > info.num_chunks) limit = info.num_chunks;
            size_t npix = (size_t)info.width * (size_t)info.height;
            uint8_t* y_plane  = (uint8_t*)calloc(1, npix);
            uint8_t* cb_plane = (uint8_t*)malloc(npix / 4u);
            uint8_t* cr_plane = (uint8_t*)malloc(npix / 4u);
            uint8_t* rgb_buf  = (uint8_t*)calloc(1, npix * 3u);
            uint8_t* vbuf     = (uint8_t*)malloc(256u * 1024u);
            int ok = 0;
            if (cb_plane) memset(cb_plane, 16, npix / 4u);
            if (cr_plane) memset(cr_plane, 16, npix / 4u);
            if (y_plane && cb_plane && cr_plane && rgb_buf && vbuf) {
                for (int fi = 0; fi < limit; fi++) {
                    uint32_t vsz = info.chunks[fi].video_size;
                    if (vsz > 0 && vsz <= 256u * 1024u &&
                        rpl_read_bytes(f, sec_sz, data_off, rpl_lba, rpl_sz, info.chunks[fi].offset, vbuf, vsz)) {
                        esc130_decode_frame(vbuf, vsz, info.width, info.height, y_plane, cb_plane, cr_plane, rgb_buf);
                    }
                }
                ok = write_rgb24_bmp(out_bmp_path, rgb_buf, info.width, info.height);
                printf("[FroggerFMV] Dumped PC Escape 130 %s frame %d (%dx%d) -> %s\n",
                       filename, limit, info.width, info.height, out_bmp_path);
                fflush(stdout);
            }
            free(vbuf); free(rgb_buf); free(cr_plane); free(cb_plane); free(y_plane); free(info.chunks);
            fclose(f);
            return ok ? 0 : 1;
        }
        fclose(f);
        return 1;
    }

    int audio_samples = 0, audio_ch = 2, audio_rate = 37800;
    int16_t* pcm = demux_str_audio(f, lba, sectors, &audio_samples, &audio_ch, &audio_rate);
    free(pcm);

    uint8_t* frame_bs = (uint8_t*)malloc(256 * 1024);
    uint8_t* rgb_buf  = (uint8_t*)calloc(1, 384 * 256 * 3);
    int ok = 0;

    if (frame_bs && rgb_buf && seek64(f, (uint64_t)lba * 2352u) == 0) {
        uint8_t sec[2352];
        uint32_t cur_frame_num = 0;
        uint16_t cur_chunk_cnt = 0, cur_w = 0, cur_h = 0, got = 0;
        uint32_t cur_demux_sz = 0;
        int decoded = 0;

        for (uint32_t s = 0; s < sectors; s++) {
            if (fread(sec, 1, 2352, f) != 2352) break;
            if ((sec[18] & 0x20u) != 0) continue;
            const uint8_t* ud = sec + 24;
            if (u16le(ud + 0) != 0x0160u || u16le(ud + 2) != 0x8001u) continue;

            uint16_t cidx = u16le(ud + 4);
            uint16_t ccnt = u16le(ud + 6);
            uint32_t fnum = u32le(ud + 8);
            uint32_t dsz  = u32le(ud + 12);
            uint16_t w    = u16le(ud + 16);
            uint16_t h    = u16le(ud + 18);
            if (ccnt == 0 || cidx >= ccnt || (size_t)ccnt * 2016u > 256u * 1024u) continue;
            if (w == 0 || h == 0 || w > 384 || h > 256) continue;

            if (fnum != cur_frame_num) {
                cur_frame_num = fnum;
                cur_chunk_cnt = ccnt;
                cur_w = w; cur_h = h;
                cur_demux_sz = dsz;
                got = 0;
            }
            memcpy(frame_bs + (size_t)cidx * 2016u, ud + 32, 2016u);
            got++;

            if (got == cur_chunk_cnt) {
                decoded++;
                if (decoded >= target_frame) {
                    size_t bs_len = cur_demux_sz ? cur_demux_sz : (size_t)cur_chunk_cnt * 2016u;
                    if (bs_len > (size_t)cur_chunk_cnt * 2016u) bs_len = (size_t)cur_chunk_cnt * 2016u;
                    if (decode_mdec_frame_v2(frame_bs, bs_len, (int)cur_w, (int)cur_h, rgb_buf)) {
                        ok = write_rgb24_bmp(out_bmp_path, rgb_buf, (int)cur_w, (int)cur_h);
                        printf("[FroggerFMV] Dumped %s frame %d (%dx%d) -> %s | audio=%d samples (%dch %d Hz, %.2fs)\n",
                               filename, decoded, cur_w, cur_h, out_bmp_path,
                               audio_samples, audio_ch, audio_rate,
                               (audio_ch > 0 && audio_rate > 0) ? (double)audio_samples / (double)(audio_ch * audio_rate) : 0.0);
                        fflush(stdout);
                    }
                    break;
                }
                got = 0;
            }
        }
    }

    free(rgb_buf);
    free(frame_bs);
    fclose(f);
    return ok ? 0 : 1;
}
