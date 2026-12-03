/*
 * Self-contained pure-C PNG & RFC 1950/1951 Deflate decoder for Frogger (1997).
 * Supports non-interlaced 8-bit Grayscale, RGB, Indexed (+tRNS), Gray+Alpha, and RGBA.
 * Zero external DLL dependencies; hardened against malformed chunks, zip bombs, and OOB.
 */
#include "png_load.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PNG_MAX_FILE_BYTES (8u * 1024u * 1024u)
#define PNG_MAX_DIM        2048u

static uint32_t read_be32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

/* ============================================================================
 * Minimal Hardened RFC 1951 Inflate
 * ============================================================================ */
typedef struct {
    const uint8_t* src;
    size_t         len;
    size_t         pos;
    uint32_t       bitbuf;
    int            bitcnt;
} BitStream;

static int bs_ensure(BitStream* bs, int n) {
    while (bs->bitcnt < n) {
        if (bs->pos >= bs->len) return 0;
        bs->bitbuf |= (uint32_t)bs->src[bs->pos++] << bs->bitcnt;
        bs->bitcnt += 8;
    }
    return 1;
}

static int bs_read(BitStream* bs, int n, uint32_t* out) {
    if (n == 0) { *out = 0; return 1; }
    if (!bs_ensure(bs, n)) return 0;
    *out = bs->bitbuf & ((1u << n) - 1u);
    bs->bitbuf >>= n;
    bs->bitcnt -= n;
    return 1;
}

static void bs_align_byte(BitStream* bs) {
    int drop = bs->bitcnt & 7;
    bs->bitbuf >>= drop;
    bs->bitcnt -= drop;
}

#define HUFF_MAX_BITS 15
#define HUFF_MAX_SYMS 320

typedef struct {
    uint16_t count[HUFF_MAX_BITS + 1];
    uint16_t symbol[HUFF_MAX_SYMS];
} HuffTable;

static int huff_build(HuffTable* h, const uint8_t* lengths, int num_syms) {
    uint16_t offs[HUFF_MAX_BITS + 1];
    memset(h->count, 0, sizeof(h->count));
    for (int i = 0; i < num_syms; i++) {
        if (lengths[i] > HUFF_MAX_BITS) return 0;
        h->count[lengths[i]]++;
    }
    if (h->count[0] == num_syms) return 1;

    int left = 1;
    for (int b = 1; b <= HUFF_MAX_BITS; b++) {
        left <<= 1;
        left -= h->count[b];
        if (left < 0) return 0; /* oversubscribed */
    }

    offs[1] = 0;
    for (int b = 1; b < HUFF_MAX_BITS; b++) {
        offs[b + 1] = (uint16_t)(offs[b] + h->count[b]);
    }
    for (int i = 0; i < num_syms; i++) {
        if (lengths[i] != 0) {
            h->symbol[offs[lengths[i]]++] = (uint16_t)i;
        }
    }
    return 1;
}

static int huff_decode(BitStream* bs, const HuffTable* h, int* out_sym) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= HUFF_MAX_BITS; len++) {
        uint32_t bit = 0;
        if (!bs_read(bs, 1, &bit)) return 0;
        code |= (int)bit;
        int cnt = h->count[len];
        if (code - cnt < first) {
            *out_sym = h->symbol[index + (code - first)];
            return 1;
        }
        index += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
    }
    return 0;
}

static int inflate_codes(BitStream* bs, const HuffTable* litlen, const HuffTable* dist,
                         uint8_t* dst, size_t dst_cap, size_t* dst_pos) {
    static const uint16_t len_base[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t len_extra[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t dist_base[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t dist_extra[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };

    for (;;) {
        int sym = 0;
        if (!huff_decode(bs, litlen, &sym)) return 0;
        if (sym < 256) {
            if (*dst_pos >= dst_cap) return 0;
            dst[(*dst_pos)++] = (uint8_t)sym;
        } else if (sym == 256) {
            return 1;
        } else {
            int lidx = sym - 257;
            if (lidx < 0 || lidx >= 29) return 0;
            uint32_t ex = 0;
            if (!bs_read(bs, len_extra[lidx], &ex)) return 0;
            size_t match_len = (size_t)len_base[lidx] + (size_t)ex;

            int dsym = 0;
            if (!huff_decode(bs, dist, &dsym)) return 0;
            if (dsym < 0 || dsym >= 30) return 0;
            uint32_t dex = 0;
            if (!bs_read(bs, dist_extra[dsym], &dex)) return 0;
            size_t match_dist = (size_t)dist_base[dsym] + (size_t)dex;

            if (match_dist == 0 || match_dist > *dst_pos) return 0;
            if (match_len > dst_cap - *dst_pos) return 0;
            for (size_t i = 0; i < match_len; i++) {
                dst[*dst_pos] = dst[*dst_pos - match_dist];
                (*dst_pos)++;
            }
        }
    }
}

static int zlib_inflate(const uint8_t* src, size_t src_len, uint8_t* dst, size_t expected_len) {
    if (src_len < 6) return 0;
    uint8_t cmf = src[0], flg = src[1];
    if ((cmf & 0x0F) != 8) return 0;                  /* must be deflate */
    if (((uint32_t)cmf * 256u + flg) % 31u != 0u) return 0;
    if (flg & 0x20) return 0;                         /* preset dict unsupported */

    BitStream bs;
    bs.src    = src + 2;
    bs.len    = src_len - 2;
    bs.pos    = 0;
    bs.bitbuf = 0;
    bs.bitcnt = 0;

    size_t out_pos = 0;
    uint32_t bfinal = 0;
    do {
        uint32_t btype = 0;
        if (!bs_read(&bs, 1, &bfinal) || !bs_read(&bs, 2, &btype)) return 0;
        if (btype == 0) {
            bs_align_byte(&bs);
            uint32_t len_val = 0, nlen_val = 0;
            if (!bs_read(&bs, 16, &len_val) || !bs_read(&bs, 16, &nlen_val)) return 0;
            if ((len_val & 0xFFFFu) != ((~nlen_val) & 0xFFFFu)) return 0;
            if (len_val > expected_len - out_pos) return 0;
            for (uint32_t i = 0; i < len_val; i++) {
                uint32_t b = 0;
                if (!bs_read(&bs, 8, &b)) return 0;
                dst[out_pos++] = (uint8_t)b;
            }
        } else if (btype == 1) {
            uint8_t lit_lens[288], dist_lens[32];
            for (int i = 0; i <= 143; i++)   lit_lens[i] = 8;
            for (int i = 144; i <= 255; i++) lit_lens[i] = 9;
            for (int i = 256; i <= 279; i++) lit_lens[i] = 7;
            for (int i = 280; i <= 287; i++) lit_lens[i] = 8;
            for (int i = 0; i < 32; i++)     dist_lens[i] = 5;
            HuffTable ht_lit, ht_dist;
            if (!huff_build(&ht_lit, lit_lens, 288) || !huff_build(&ht_dist, dist_lens, 32)) return 0;
            if (!inflate_codes(&bs, &ht_lit, &ht_dist, dst, expected_len, &out_pos)) return 0;
        } else if (btype == 2) {
            static const uint8_t cl_order[19] = {
                16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
            };
            uint32_t hlit_r = 0, hdist_r = 0, hclen_r = 0;
            if (!bs_read(&bs, 5, &hlit_r) || !bs_read(&bs, 5, &hdist_r) || !bs_read(&bs, 4, &hclen_r)) return 0;
            if (hlit_r > 29 || hdist_r > 29) return 0;
            int nlit  = (int)hlit_r + 257;
            int ndist = (int)hdist_r + 1;
            int nclen = (int)hclen_r + 4;
            int total = nlit + ndist;

            uint8_t cl_lens[19];
            memset(cl_lens, 0, sizeof(cl_lens));
            for (int i = 0; i < nclen; i++) {
                uint32_t v = 0;
                if (!bs_read(&bs, 3, &v)) return 0;
                cl_lens[cl_order[i]] = (uint8_t)v;
            }
            HuffTable ht_cl;
            if (!huff_build(&ht_cl, cl_lens, 19)) return 0;

            uint8_t lengths[320];
            memset(lengths, 0, sizeof(lengths));
            int idx = 0;
            while (idx < total) {
                int sym = 0;
                if (!huff_decode(&bs, &ht_cl, &sym)) return 0;
                if (sym < 16) {
                    lengths[idx++] = (uint8_t)sym;
                } else {
                    uint32_t rep = 0;
                    uint8_t  val = 0;
                    if (sym == 16) {
                        if (idx == 0) return 0;
                        if (!bs_read(&bs, 2, &rep)) return 0;
                        rep += 3;
                        val = lengths[idx - 1];
                    } else if (sym == 17) {
                        if (!bs_read(&bs, 3, &rep)) return 0;
                        rep += 3;
                        val = 0;
                    } else if (sym == 18) {
                        if (!bs_read(&bs, 7, &rep)) return 0;
                        rep += 11;
                        val = 0;
                    } else {
                        return 0;
                    }
                    if (idx + (int)rep > total) return 0;
                    for (uint32_t r = 0; r < rep; r++) lengths[idx++] = val;
                }
            }
            HuffTable ht_lit, ht_dist;
            if (!huff_build(&ht_lit, lengths, nlit) || !huff_build(&ht_dist, lengths + nlit, ndist)) return 0;
            if (!inflate_codes(&bs, &ht_lit, &ht_dist, dst, expected_len, &out_pos)) return 0;
        } else {
            return 0;
        }
    } while (!bfinal);

    return (out_pos == expected_len) ? 1 : 0;
}

static uint8_t paeth_pred(int a, int b, int c) {
    int p  = a + b - c;
    int pa = p >= a ? (p - a) : (a - p);
    int pb = p >= b ? (p - b) : (b - p);
    int pc = p >= c ? (p - c) : (c - p);
    if (pa <= pb && pa <= pc) return (uint8_t)a;
    if (pb <= pc) return (uint8_t)b;
    return (uint8_t)c;
}

uint8_t* FroggerPng_LoadRGBA(const char* path, int* out_w, int* out_h) {
    if (!path || !out_w || !out_h) return NULL;
    *out_w = 0;
    *out_h = 0;

    FILE* f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long fsz = ftell(f);
    if (fsz < 33 || (unsigned long)fsz > PNG_MAX_FILE_BYTES) { fclose(f); return NULL; }
    fseek(f, 0, SEEK_SET);

    size_t file_len = (size_t)fsz;
    uint8_t* file_buf = (uint8_t*)malloc(file_len);
    if (!file_buf) { fclose(f); return NULL; }
    if (fread(file_buf, 1, file_len, f) != file_len) { free(file_buf); fclose(f); return NULL; }
    fclose(f);

    static const uint8_t k_png_sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    if (memcmp(file_buf, k_png_sig, 8) != 0) { free(file_buf); return NULL; }

    uint32_t width = 0, height = 0;
    int bit_depth = 0, color_type = 0, got_ihdr = 0;
    uint8_t plte[256][3];
    uint8_t trns[256];
    memset(plte, 0, sizeof(plte));
    memset(trns, 255, sizeof(trns));
    int has_plte = 0;

    uint8_t* idat = NULL;
    size_t   idat_len = 0, idat_cap = 0;

    size_t pos = 8;
    while (file_len - pos >= 12) {
        uint32_t clen = read_be32(file_buf + pos);
        const uint8_t* ctype = file_buf + pos + 4;
        if (clen > file_len - pos - 12) {
            free(idat);
            free(file_buf);
            return NULL;
        }
        const uint8_t* cdata = file_buf + pos + 8;

        if (memcmp(ctype, "IHDR", 4) == 0) {
            if (clen != 13 || got_ihdr) { free(idat); free(file_buf); return NULL; }
            width      = read_be32(cdata);
            height     = read_be32(cdata + 4);
            bit_depth  = cdata[8];
            color_type = cdata[9];
            int comp   = cdata[10];
            int filt   = cdata[11];
            int inter  = cdata[12];
            if (width == 0 || height == 0 || width > PNG_MAX_DIM || height > PNG_MAX_DIM ||
                bit_depth != 8 || comp != 0 || filt != 0 || inter != 0 ||
                (color_type != 0 && color_type != 2 && color_type != 3 && color_type != 4 && color_type != 6)) {
                free(idat);
                free(file_buf);
                return NULL;
            }
            got_ihdr = 1;
        } else if (memcmp(ctype, "PLTE", 4) == 0) {
            if ((clen % 3u) != 0u || clen > 768u) { free(idat); free(file_buf); return NULL; }
            uint32_t n = clen / 3u;
            for (uint32_t i = 0; i < n; i++) {
                plte[i][0] = cdata[i * 3u + 0u];
                plte[i][1] = cdata[i * 3u + 1u];
                plte[i][2] = cdata[i * 3u + 2u];
            }
            has_plte = 1;
        } else if (memcmp(ctype, "tRNS", 4) == 0) {
            if (color_type == 3) {
                uint32_t n = clen > 256u ? 256u : clen;
                memcpy(trns, cdata, n);
            }
        } else if (memcmp(ctype, "IDAT", 4) == 0) {
            if (!got_ihdr) { free(idat); free(file_buf); return NULL; }
            if (clen > 0) {
                if (clen > PNG_MAX_FILE_BYTES - idat_len) { free(idat); free(file_buf); return NULL; }
                if (idat_len + clen > idat_cap) {
                    size_t ncap = idat_cap ? idat_cap * 2u : 4096u;
                    while (ncap < idat_len + clen) ncap *= 2u;
                    if (ncap > PNG_MAX_FILE_BYTES) ncap = PNG_MAX_FILE_BYTES;
                    uint8_t* nb = (uint8_t*)realloc(idat, ncap);
                    if (!nb) { free(idat); free(file_buf); return NULL; }
                    idat = nb;
                    idat_cap = ncap;
                }
                memcpy(idat + idat_len, cdata, clen);
                idat_len += clen;
            }
        } else if (memcmp(ctype, "IEND", 4) == 0) {
            break;
        }
        pos += 12u + (size_t)clen;
    }
    free(file_buf);

    if (!got_ihdr || !idat || idat_len < 6 || (color_type == 3 && !has_plte)) {
        free(idat);
        return NULL;
    }

    size_t bpp = (color_type == 6) ? 4u : (color_type == 2) ? 3u : (color_type == 4) ? 2u : 1u;
    size_t row_bytes = (size_t)width * bpp;
    size_t expected_raw = (size_t)height * (1u + row_bytes);

    uint8_t* raw = (uint8_t*)malloc(expected_raw);
    if (!raw) { free(idat); return NULL; }
    int ok = zlib_inflate(idat, idat_len, raw, expected_raw);
    free(idat);
    if (!ok) { free(raw); return NULL; }

    /* Unfilter scanlines in-place into tightly packed row buffer */
    uint8_t* prev_row = (uint8_t*)calloc(1, row_bytes);
    uint8_t* cur_row  = (uint8_t*)malloc(row_bytes);
    uint8_t* rgba     = (uint8_t*)malloc((size_t)width * (size_t)height * 4u);
    if (!prev_row || !cur_row || !rgba) {
        free(prev_row); free(cur_row); free(rgba); free(raw);
        return NULL;
    }

    for (uint32_t y = 0; y < height; y++) {
        const uint8_t* src_row = raw + (size_t)y * (1u + row_bytes);
        uint8_t ftype = src_row[0];
        const uint8_t* in = src_row + 1;
        for (size_t x = 0; x < row_bytes; x++) {
            int a = (x >= bpp) ? cur_row[x - bpp] : 0;
            int b = prev_row[x];
            int c = (x >= bpp) ? prev_row[x - bpp] : 0;
            int v = in[x];
            switch (ftype) {
                case 0: cur_row[x] = (uint8_t)v; break;
                case 1: cur_row[x] = (uint8_t)((v + a) & 0xFF); break;
                case 2: cur_row[x] = (uint8_t)((v + b) & 0xFF); break;
                case 3: cur_row[x] = (uint8_t)((v + ((a + b) >> 1)) & 0xFF); break;
                case 4: cur_row[x] = (uint8_t)((v + paeth_pred(a, b, c)) & 0xFF); break;
                default:
                    free(prev_row); free(cur_row); free(rgba); free(raw);
                    return NULL;
            }
        }
        uint8_t* dst = rgba + (size_t)y * (size_t)width * 4u;
        for (uint32_t x = 0; x < width; x++) {
            uint8_t* o = dst + (size_t)x * 4u;
            if (color_type == 6) {
                o[0] = cur_row[x * 4u + 0u];
                o[1] = cur_row[x * 4u + 1u];
                o[2] = cur_row[x * 4u + 2u];
                o[3] = cur_row[x * 4u + 3u];
            } else if (color_type == 2) {
                o[0] = cur_row[x * 3u + 0u];
                o[1] = cur_row[x * 3u + 1u];
                o[2] = cur_row[x * 3u + 2u];
                o[3] = 255u;
            } else if (color_type == 3) {
                uint8_t idx = cur_row[x];
                o[0] = plte[idx][0];
                o[1] = plte[idx][1];
                o[2] = plte[idx][2];
                o[3] = trns[idx];
            } else if (color_type == 4) {
                uint8_t g = cur_row[x * 2u + 0u];
                o[0] = g; o[1] = g; o[2] = g;
                o[3] = cur_row[x * 2u + 1u];
            } else {
                uint8_t g = cur_row[x];
                o[0] = g; o[1] = g; o[2] = g; o[3] = 255u;
            }
        }
        memcpy(prev_row, cur_row, row_bytes);
    }

    free(prev_row);
    free(cur_row);
    free(raw);
    *out_w = (int)width;
    *out_h = (int)height;
    return rgba;
}
