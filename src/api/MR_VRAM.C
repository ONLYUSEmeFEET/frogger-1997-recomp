/******************************************************************************
*%%%% mr_vram.c
*------------------------------------------------------------------------------
*
*	Routines to handle the processing of Vorg2 VLO files.
*
*	CHANGED		PROGRAMMER		REASON
*	-------  	----------  	------
*	09.07.96	Dean Ashton		Created
*	12.12.96	Dean Ashton		Added new processing for textures placed at the
*								right/bottom of texture pages
*	08.07.97	Dean Ashton		Oh dear. MRFreeTextureResourceBlock failed if
*								there were no textures at all.. but now it's fixed.
*	15.07.97	Dean Ashton		Bug fixed in dynamic texture block checking.
*								Ta Mr.Busbutt! 
*	15.07.97	Dean Ashton		Fixed another dynamic texture block bug to do with
*								multiple texture loads.
*
*%%%**************************************************************************/

#include	"mr_all.h"
#ifdef FROGGER_WIN32_PORT
#include	<stdlib.h>
#include	<string.h>
#include	<stdint.h>
#include	"pc_tex_remap.h"
#endif

MR_BOOL		MRTexture_block_root_initialised = FALSE;
MR_TBLOCK	MRTexture_block_root;
MR_TBLOCK*	MRTexture_block_root_ptr;
MR_LONG		MRTexture_block_count;

#ifdef FROGGER_WIN32_PORT
extern int FroggerWin32_IsPcDisc(void);
extern void GfxFX_OnVloTextureLoaded(int ts_id, unsigned short tpage_id,
                                     unsigned char u0, unsigned char v0,
                                     unsigned short w, unsigned short h,
                                     short vx, short vy, short vw, short vh);
extern void GfxFX_OnVloTextureFreed(int ts_id);

/*
 * PC 32-bit VLO ('2GRP', 12-byte header) -> PsyCross 1024x512 16-bit VRAM adapter.
 * Framebuffer is 368x240 (x = 0..367), so PC textures live in x = 384..1023 (640 words = 160 cells of 4 words):
 *   - Upper half y = 0..255 (rows 0..63), lower half y = 256..487 (rows 64..121); never crosses y = 256.
 *   - Horizontal tpage strips: 5 full 128-word strips (x=384,512,640,768,896 -> tpage_x=6,8,10,12,14).
 *   - Reserved 16x16-word slot at x=960..975, y=472..487 (rows 118..121, cols 144..147) for PC Main Menu "ARCADE".
 * CLUT cells: x = 384..1023 (40 slots of 16 words), y = 488..511 (24 rows = 960 4-bit CLUTs). Always 16-word aligned.
 */
#define PC_VRAM_BASE_X       384
#define PC_VRAM_TEX_COLS     160
#define PC_VRAM_TEX_ROWS     122
#define PC_VRAM_CLUT_COLS    40
#define PC_VRAM_CLUT_ROWS    24
#define PC_VRAM_CLUT_BASE_Y  488
#define PC_VRAM_MAX_TEX_ID   2048u
#define PS1_BMP_POINTER_MAX  1831u

static uint16_t    s_pc_tex_cells[PC_VRAM_TEX_ROWS][PC_VRAM_TEX_COLS];
static uint16_t    s_pc_clut_cells[PC_VRAM_CLUT_ROWS][PC_VRAM_CLUT_COLS];
static MR_TEXTURE  s_pc_textures[PC_VRAM_MAX_TEX_ID];
static MR_TEXTURE* s_pc_tex_ptrs[PC_VRAM_MAX_TEX_ID];
static MR_TEXTURE** s_ps1_bmp_pointers = NULL;
static uint8_t     s_pc_perm_tex_loaded[PC_VRAM_MAX_TEX_ID];

void MRInitPcTextureList(MR_TEXTURE** ps1_bmp_ptrs)
{
    s_ps1_bmp_pointers = ps1_bmp_ptrs;
    memset(s_pc_tex_cells, 0, sizeof(s_pc_tex_cells));
    memset(s_pc_clut_cells, 0, sizeof(s_pc_clut_cells));
    memset(s_pc_perm_tex_loaded, 0, sizeof(s_pc_perm_tex_loaded));
    /* Reserve x=960..975, y=472..487 (4x4 cell coords r=118..121, c=144..147) for PC "ARCADE" sprite */
    for (int r = 118; r < 122; r++) {
        for (int c = 144; c < 148; c++) {
            s_pc_tex_cells[r][c] = 0xFFFFu;
        }
    }
    /* Reserve x=896..931, y=456..471 (r=114..117, c=128..136) for PC "VIDEO OPTIONS" pond label,
     * and x=896..939, y=472..487 (r=118..121, c=128..138) for PC "GAMEPLAY OPTIONS" pond label. */
    for (int r = 114; r < 118; r++) {
        for (int c = 128; c < 137; c++) {
            s_pc_tex_cells[r][c] = 0xFFFFu;
        }
    }
    for (int r = 118; r < 122; r++) {
        for (int c = 128; c < 139; c++) {
            s_pc_tex_cells[r][c] = 0xFFFFu;
        }
    }
    for (uint32_t i = 0; i < PC_VRAM_MAX_TEX_ID; i++) {
        memset(&s_pc_textures[i], 0, sizeof(MR_TEXTURE));
        s_pc_textures[i].te_flags = MR_SPIF_SPRITE_ID;
        s_pc_textures[i].te_w = 1;
        s_pc_textures[i].te_h = 1;
        s_pc_tex_ptrs[i] = &s_pc_textures[i];
    }
    if (ps1_bmp_ptrs) {
        for (uint32_t i = 0; i < PS1_BMP_POINTER_MAX; i++) {
            if (ps1_bmp_ptrs[i]) {
                ps1_bmp_ptrs[i]->te_flags |= MR_SPIF_SPRITE_ID;
                if (ps1_bmp_ptrs[i]->te_w == 0) ps1_bmp_ptrs[i]->te_w = 1;
                if (ps1_bmp_ptrs[i]->te_h == 0) ps1_bmp_ptrs[i]->te_h = 1;
            }
        }
    }
    MRSetTextureList(s_pc_tex_ptrs);
}

static MR_ULONG pc_vram_canonical_res_id(MR_ULONG res_id)
{
    /* All RES_LS_CAV_VLO..RES_LS_VOL_VLO (enum 89..98 in frogpsx.h) alias LS_ALL.VLO on PC */
    if (res_id >= 89u && res_id <= 98u) return 89u;
    return res_id;
}

void MRFreePcVramForResource(MR_ULONG res_id)
{
    uint16_t tag = (uint16_t)(pc_vram_canonical_res_id(res_id) + 1u);
    for (int r = 0; r < PC_VRAM_TEX_ROWS; r++) {
        for (int c = 0; c < PC_VRAM_TEX_COLS; c++) {
            if (s_pc_tex_cells[r][c] == tag) s_pc_tex_cells[r][c] = 0;
        }
    }
    for (int r = 0; r < PC_VRAM_CLUT_ROWS; r++) {
        for (int c = 0; c < PC_VRAM_CLUT_COLS; c++) {
            if (s_pc_clut_cells[r][c] == tag) s_pc_clut_cells[r][c] = 0;
        }
    }
}

static int pc_vram_alloc_clut(uint16_t tag, int nwords, int* out_cx, int* out_cy)
{
    int slots = (nwords + 15) / 16; /* 1 for 4-bit (16w), 16 for 8-bit (256w) */
    for (int r = 0; r < PC_VRAM_CLUT_ROWS; r++) {
        for (int c = 0; c + slots <= PC_VRAM_CLUT_COLS; c++) {
            int ok = 1;
            for (int k = 0; k < slots; k++) {
                if (s_pc_clut_cells[r][c + k] != 0) { ok = 0; c += k; break; }
            }
            if (ok) {
                for (int k = 0; k < slots; k++) s_pc_clut_cells[r][c + k] = tag;
                *out_cx = PC_VRAM_BASE_X + c * 16;
                *out_cy = PC_VRAM_CLUT_BASE_Y + r;
                return 1;
            }
        }
    }
    return 0;
}

static int pc_vram_alloc_tex(uint16_t tag, int words_w, int rows_h, int bpp,
                             int* out_vx, int* out_vy, int* out_tpage_x, int* out_tpage_y)
{
    static const struct { int c0; int c_len; int tpage_x; } k_strips[5] = {
        {   0, 32,  6 }, /* x=384..511 (128w = 32 cells of 4w) */
        {  32, 32,  8 }, /* x=512..639 (128w) */
        {  64, 32, 10 }, /* x=640..767 (128w) */
        {  96, 32, 12 }, /* x=768..895 (128w) */
        { 128, 32, 14 }, /* x=896..1023 (128w) */
    };
    static const struct { int r0; int r_len; int tpage_y; } k_halves[2] = {
        {  0, 64, 0 }, /* y=0..255 */
        { 64, 58, 1 }, /* y=256..487 */
    };

    int cw = (words_w + 3) / 4;
    int ch = (rows_h + 3) / 4;
    if (cw <= 0) cw = 1;
    if (ch <= 0) ch = 1;

    /* For 4-bit textures, a 256-pixel tpage window is 64 words (16 cells) wide */
    int max_strip_cw = (bpp == 4) ? 16 : 32;

    for (int hi = 0; hi < 2; hi++) {
        int r0 = k_halves[hi].r0;
        int r_len = k_halves[hi].r_len;
        if (ch > r_len) continue;
        for (int si = 0; si < 5; si++) {
            int sc0 = k_strips[si].c0;
            int scl = k_strips[si].c_len;
            int lim = (scl < max_strip_cw) ? scl : max_strip_cw;
            if (cw > lim) continue;
            /* Also try second 64-word half of a 128-word strip for 4-bit */
            int sub_count = (bpp == 4 && scl == 32) ? 2 : 1;
            for (int sub = 0; sub < sub_count; sub++) {
                int base_c = sc0 + sub * 16;
                int sub_w  = (bpp == 4) ? 16 : scl;
                int tpx    = k_strips[si].tpage_x + sub;
                for (int r = r0; r + ch <= r0 + r_len; r++) {
                    for (int c = base_c; c + cw <= base_c + sub_w; c++) {
                        int ok = 1;
                        for (int dy = 0; dy < ch && ok; dy++) {
                            for (int dx = 0; dx < cw; dx++) {
                                if (s_pc_tex_cells[r + dy][c + dx] != 0) { ok = 0; break; }
                            }
                        }
                        if (ok) {
                            for (int dy = 0; dy < ch; dy++) {
                                for (int dx = 0; dx < cw; dx++) {
                                    s_pc_tex_cells[r + dy][c + dx] = tag;
                                }
                            }
                            *out_vx = PC_VRAM_BASE_X + c * 4;
                            *out_vy = r * 4;
                            *out_tpage_x = tpx;
                            *out_tpage_y = k_halves[hi].tpage_y;
                            return 1;
                        }
                    }
                }
            }
        }
    }
    return 0;
}

static uint16_t pc_rgb_to_ps1(uint8_t r, uint8_t g, uint8_t b, uint16_t ts_flags, int pc_abr)
{
    /* PC MRProcessVLO (frogger-pc-decomp/u45a870.c:229-253) quantizes 24-bit RGB to 5-5-5 first,
     * then keys transparent when the 5-5-5 value is 0 (r < 8 && g < 8 && b < 8).
     * For ABR == 0, set STP (0x8000) so semi-trans polygons blend at 50% regardless of ts_flags & 1
     * (opaque polys ignore STP on PS1/PsyCross). */
    uint16_t r5  = (uint16_t)(r >> 3);
    uint16_t g5  = (uint16_t)(g >> 3);
    uint16_t b5  = (uint16_t)(b >> 3);
    uint16_t c16 = (uint16_t)((b5 << 10) | (g5 << 5) | r5);
    if (c16 == 0u) {
        if (ts_flags & MR_SPIF_BLACK_TRANSPARENT) return 0x0000u;
        c16 = 0x0421u;
    }
    if ((ts_flags & MR_SPIF_TRANSLUCENT) || pc_abr == 0) c16 |= 0x8000u;
    return c16;
}

static int pc_color_dist_sq(uint16_t a, uint16_t b)
{
    int dr = (int)(a & 31) - (int)(b & 31);
    int dg = (int)((a >> 5) & 31) - (int)((b >> 5) & 31);
    int db = (int)((a >> 10) & 31) - (int)((b >> 10) & 31);
    return dr * dr + dg * dg + db * db;
}

/* Quantize 16-bit PS1 colors into 4-bit (<=16) or 8-bit (<=256) CLUT.
 * If force_4bit != 0, always produces a 16-color 4-bit CLUT via 2-pass k-means
 * so gameplay VLOs never exhaust VRAM or CLUT slots. */
static void pc_quantize_ps1(const uint16_t* src16, int npix, int force_4bit,
                            uint16_t* out_clut, int* out_bpp, uint8_t* out_idx)
{
    uint16_t uniq[257];
    int n_uniq = 0;
    int has_trans = 0;

    for (int i = 0; i < npix; i++) {
        uint16_t c = src16[i];
        if (c == 0u) { has_trans = 1; continue; }
        int found = 0;
        for (int k = 0; k < n_uniq; k++) {
            if (uniq[k] == c) { found = 1; break; }
        }
        if (!found) {
            if (n_uniq < 257) uniq[n_uniq++] = c;
            else break;
        }
    }

    int total_c = n_uniq + (has_trans ? 1 : 0);
    if (total_c <= 16 || (!force_4bit && total_c <= 256)) {
        int bpp = (total_c <= 16) ? 4 : 8;
        int clut_len = (bpp == 4) ? 16 : 256;
        memset(out_clut, 0, (size_t)clut_len * sizeof(uint16_t));
        int base = 0;
        if (has_trans) { out_clut[0] = 0x0000u; base = 1; }
        for (int k = 0; k < n_uniq; k++) out_clut[base + k] = uniq[k];

        for (int i = 0; i < npix; i++) {
            uint16_t c = src16[i];
            if (c == 0u && has_trans) { out_idx[i] = 0; continue; }
            uint8_t idx = (uint8_t)base;
            for (int k = 0; k < n_uniq; k++) {
                if (uniq[k] == c) { idx = (uint8_t)(base + k); break; }
            }
            out_idx[i] = idx;
        }
        *out_bpp = bpp;
        return;
    }

    if (force_4bit) {
        /* 16-color 4-bit k-means quantization (slot 0 = transparent if present) */
        int base = has_trans ? 1 : 0;
        int K = 16 - base;
        memset(out_clut, 0, 16 * sizeof(uint16_t));
        if (has_trans) out_clut[0] = 0x0000u;

        /* Seed K centroids evenly across non-transparent pixels */
        int n_opaque = 0;
        for (int i = 0; i < npix; i++) if (src16[i] != 0u) n_opaque++;
        if (n_opaque == 0) {
            memset(out_idx, 0, (size_t)npix);
            *out_bpp = 4;
            return;
        }
        uint16_t cent[16];
        int step = (n_opaque > K) ? (n_opaque / K) : 1;
        int seen = 0, ci = 0;
        for (int i = 0; i < npix && ci < K; i++) {
            if (src16[i] == 0u) continue;
            if (seen % step == 0) cent[ci++] = src16[i];
            seen++;
        }
        while (ci < K) cent[ci++] = cent[0];

        /* 2-pass k-means refinement */
        for (int pass = 0; pass < 2; pass++) {
            uint32_t sr[16] = {0}, sg[16] = {0}, sb[16] = {0}, sc[16] = {0}, sstp[16] = {0};
            for (int i = 0; i < npix; i++) {
                uint16_t c = src16[i];
                if (c == 0u && has_trans) { out_idx[i] = 0; continue; }
                int best_k = 0, best_d = 0x7FFFFFFF;
                for (int k = 0; k < K; k++) {
                    int d = pc_color_dist_sq(c, cent[k]);
                    if (d < best_d) { best_d = d; best_k = k; }
                }
                out_idx[i] = (uint8_t)(base + best_k);
                sr[best_k] += (uint32_t)(c & 31);
                sg[best_k] += (uint32_t)((c >> 5) & 31);
                sb[best_k] += (uint32_t)((c >> 10) & 31);
                if (c & 0x8000u) sstp[best_k]++;
                sc[best_k]++;
            }
            for (int k = 0; k < K; k++) {
                if (sc[k] > 0) {
                    uint16_t r5 = (uint16_t)(sr[k] / sc[k]);
                    uint16_t g5 = (uint16_t)(sg[k] / sc[k]);
                    uint16_t b5 = (uint16_t)(sb[k] / sc[k]);
                    uint16_t c16 = (uint16_t)((b5 << 10) | (g5 << 5) | r5);
                    if (c16 == 0u) c16 = 0x0421u;
                    if (sstp[k] * 2u >= sc[k]) c16 |= 0x8000u;
                    cent[k] = c16;
                }
            }
        }
        for (int k = 0; k < K; k++) out_clut[base + k] = cent[k];
        *out_bpp = 4;
        return;
    }

    /* >256 colors: 3-3-2 popularity bucket quantization into 256-entry CLUT */
    uint32_t bucket_cnt[256];
    uint32_t bucket_r[256], bucket_g[256], bucket_b[256], bucket_stp[256];
    memset(bucket_cnt, 0, sizeof(bucket_cnt));
    memset(bucket_r,   0, sizeof(bucket_r));
    memset(bucket_g,   0, sizeof(bucket_g));
    memset(bucket_b,   0, sizeof(bucket_b));
    memset(bucket_stp, 0, sizeof(bucket_stp));

    for (int i = 0; i < npix; i++) {
        uint16_t c = src16[i];
        if (c == 0u) continue;
        int r5 = c & 31, g5 = (c >> 5) & 31, b5 = (c >> 10) & 31;
        int bidx = ((r5 >> 2) << 5) | ((g5 >> 2) << 2) | (b5 >> 3);
        bucket_cnt[bidx]++;
        bucket_r[bidx] += (uint32_t)r5;
        bucket_g[bidx] += (uint32_t)g5;
        bucket_b[bidx] += (uint32_t)b5;
        if (c & 0x8000u) bucket_stp[bidx]++;
    }

    memset(out_clut, 0, 256 * sizeof(uint16_t));
    int pal_n = 0;
    if (has_trans) { out_clut[pal_n++] = 0x0000u; }

    int bucket_to_pal[256];
    for (int b = 0; b < 256; b++) bucket_to_pal[b] = -1;

    for (int b = 0; b < 256 && pal_n < 256; b++) {
        if (bucket_cnt[b] == 0) continue;
        uint16_t r5 = (uint16_t)(bucket_r[b] / bucket_cnt[b]);
        uint16_t g5 = (uint16_t)(bucket_g[b] / bucket_cnt[b]);
        uint16_t b5 = (uint16_t)(bucket_b[b] / bucket_cnt[b]);
        uint16_t c16 = (uint16_t)((b5 << 10) | (g5 << 5) | r5);
        if (c16 == 0u) c16 = 0x0421u;
        if (bucket_stp[b] * 2u >= bucket_cnt[b]) c16 |= 0x8000u;
        bucket_to_pal[b] = pal_n;
        out_clut[pal_n++] = c16;
    }

    for (int i = 0; i < npix; i++) {
        uint16_t c = src16[i];
        if (c == 0u && has_trans) { out_idx[i] = 0; continue; }
        int r5 = c & 31, g5 = (c >> 5) & 31, b5 = (c >> 10) & 31;
        int bidx = ((r5 >> 2) << 5) | ((g5 >> 2) << 2) | (b5 >> 3);
        int pi = bucket_to_pal[bidx];
        if (pi >= 0) {
            out_idx[i] = (uint8_t)pi;
        } else {
            int best_pi = has_trans ? 1 : 0;
            int best_d = 0x7FFFFFFF;
            for (int k = best_pi; k < pal_n; k++) {
                int d = pc_color_dist_sq(c, out_clut[k]);
                if (d < best_d) { best_d = d; best_pi = k; }
            }
            out_idx[i] = (uint8_t)best_pi;
        }
    }
    *out_bpp = 8;
}

static MR_BOOL mr_process_pc_vlo(MR_ULONG pv_resource_id, MR_ULONG* pv_vlo_addr)
{
    const uint8_t* vlo = (const uint8_t*)pv_vlo_addr;
    MR_ULONG vlo_size = MRGetResourceSize(pv_resource_id);
    if (!MRTexture_list_ptr || vlo_size < 12u) {
        return FALSE;
    }

    uint32_t tx_count = ((const uint32_t*)vlo)[1];
    uint32_t tx_off   = ((const uint32_t*)vlo)[2];
    if (tx_off > vlo_size || tx_count > (vlo_size - tx_off) / 24u) {
        return FALSE;
    }

    /* Free any prior VRAM cells owned by this resource before re-uploading */
    MRFreePcVramForResource(pv_resource_id);

    uint16_t owner_tag = (uint16_t)(pc_vram_canonical_res_id(pv_resource_id) + 1u);
    uint32_t uploaded_cnt = 0, failed_cnt = 0;

    for (uint32_t i = 0; i < tx_count; i++) {
        const uint8_t* hdr = vlo + tx_off + i * 24u;
        int16_t  raw_w    = (int16_t)(hdr[4] | (hdr[5] << 8));
        int16_t  raw_h    = (int16_t)(hdr[6] | (hdr[7] << 8));
        uint32_t data_off = (uint32_t)hdr[8] | ((uint32_t)hdr[9] << 8) | ((uint32_t)hdr[10] << 16) | ((uint32_t)hdr[11] << 24);
        uint16_t ts_id    = (uint16_t)(hdr[12] | ((uint16_t)hdr[13] << 8));
        uint16_t pc_tpage = (uint16_t)(hdr[14] | ((uint16_t)hdr[15] << 8));
        uint16_t ts_flags = (uint16_t)(hdr[16] | ((uint16_t)hdr[17] << 8));
        uint8_t  ing_w    = hdr[22];
        uint8_t  ing_h    = hdr[23];
        int      pc_abr   = (int)((pc_tpage >> 8) & 3u);
        uint16_t ps1_id_hint = (ts_id < PC_TEX_REMAP_COUNT) ? k_pc_to_ps1_tex[ts_id] : 0xFFFFu;
        if (pc_abr == 1) {
            /* Additive blend in pc_tpage implies MR_SPIF_TRANSLUCENT for PS1 MR_SPRT / MR_MOF */
            ts_flags |= MR_SPIF_TRANSLUCENT;
        }
        if (ps1_id_hint == 1459u) pc_abr = 2; /* im_opt_menu_cloud: subtractive shadow behind menu */
        if (ps1_id_hint >= 99u && ps1_id_hint <= 108u) {
            /* im_32x32_0..9: PS1 hud.c hides timer digits via sc_base_colour=0 + additive blend (ABR=1) */
            ts_flags |= MR_SPIF_TRANSLUCENT;
            pc_abr = 1;
        }
        if ((ps1_id_hint >= 604u && ps1_id_hint <= 611u) || ps1_id_hint == 1469u || ps1_id_hint == 1470u) {
            /* SKY_VRAM translucent cloud tiles (used in SKY1..4 & restored SKYM): additive blend (ABR=1) */
            ts_flags |= MR_SPIF_TRANSLUCENT;
            pc_abr = 1;
        }

        if (ts_id >= PC_VRAM_MAX_TEX_ID) continue;
        /* Never let temporary VLOs (e.g. LS_ALL.VLO / LS_ALLM.VLO) steal permanent HUD/UI textures
         * owned by FIXE..FIXS_VRAM_VLO (res_id 0..4), such as im_newfont (1846), im_opt_sec (1260),
         * and im_sel_loading (1148), otherwise freeing LS_ALL.VLO exposes them to level VRAM overwrites. */
        if (pv_resource_id >= 5u && s_pc_perm_tex_loaded[ts_id]) continue;
        MR_TEXTURE* tex = MRTexture_list_ptr[ts_id];
        if (!tex) continue;
        if (raw_w <= 0 || raw_h <= 0 || raw_w > 512 || raw_h > 512) continue;
        size_t raw_bytes = (size_t)raw_w * (size_t)raw_h * 4u;
        if (data_off > vlo_size || raw_bytes > vlo_size - data_off) continue;

        /* Crop PC bilinear padding border using exact TGENTRY UV origin (frogger-pc-decomp/u45a870.c:164-222):
         * bx = hdr[20] - hdr[0], by = hdr[21] - hdr[2], falling back to centered crop if out of range. */
        int eff_w = ing_w ? (int)ing_w : 256;
        int eff_h = ing_h ? (int)ing_h : 256;
        if (eff_w > raw_w) eff_w = raw_w;
        if (eff_h > raw_h) eff_h = raw_h;
        int bx = (int)hdr[20] - (int)hdr[0];
        int by = (int)hdr[21] - (int)hdr[2];
        if (bx < 0 || bx > raw_w - eff_w) bx = (raw_w - eff_w) / 2;
        if (by < 0 || by > raw_h - eff_h) by = (raw_h - eff_h) / 2;

        int orig_eff_w = eff_w, orig_eff_h = eff_h;
        int npix = eff_w * eff_h;
        uint16_t* src16  = (uint16_t*)malloc((size_t)npix * sizeof(uint16_t));
        uint8_t*  idx8   = (uint8_t*)malloc((size_t)npix);
        uint8_t*  rgba32 = (uint8_t*)malloc((size_t)npix * 4u);
        if (!src16 || !idx8 || !rgba32) { free(src16); free(idx8); free(rgba32); continue; }

        const uint8_t* src_px = vlo + data_off;
        for (int y = 0; y < eff_h; y++) {
            for (int x = 0; x < eff_w; x++) {
                size_t si = ((size_t)(by + y) * (size_t)raw_w + (size_t)(bx + x)) * 4u;
                uint8_t b = src_px[si + 1u];
                uint8_t g = src_px[si + 2u];
                uint8_t r = src_px[si + 3u];
                src16[y * eff_w + x] = pc_rgb_to_ps1(r, g, b, ts_flags, pc_abr);
                uint8_t a = 255u;
                if (((r | g | b) < 8u) && (ts_flags & MR_SPIF_BLACK_TRANSPARENT)) {
                    a = 0u;
                } else if (pc_abr == 0) {
                    a = 128u;
                }
                size_t di = (size_t)(y * eff_w + x) * 4u;
                rgba32[di + 0u] = r;
                rgba32[di + 1u] = g;
                rgba32[di + 2u] = b;
                rgba32[di + 3u] = a;
            }
        }

        uint16_t clut[256];
        int bpp = 4;
        /* Use 4-bit 16-color CLUTs (authentic PS1 packing: 2,816 CLUT slots & 4px/word)
         * so VRAM and CLUT space never exhaust across large PC VLOs. */
        pc_quantize_ps1(src16, npix, 1, clut, &bpp, idx8);

        int words_w = (bpp == 4) ? ((eff_w + 3) / 4) : ((eff_w + 1) / 2);
        int vx = 0, vy = 0, tpx = 5, tpy = 0;
        int alloc_ok = pc_vram_alloc_tex(owner_tag, words_w, eff_h, bpp, &vx, &vy, &tpx, &tpy);

        /* If VRAM is tight, 2x downscale this texture as a graceful fallback */
        if (!alloc_ok && eff_w >= 16 && eff_h >= 16) {
            int dw = eff_w / 2, dh = eff_h / 2;
            uint16_t* ds16 = (uint16_t*)malloc((size_t)(dw * dh) * sizeof(uint16_t));
            if (ds16) {
                for (int y = 0; y < dh; y++) {
                    for (int x = 0; x < dw; x++) {
                        ds16[y * dw + x] = src16[(y * 2) * eff_w + (x * 2)];
                    }
                }
                pc_quantize_ps1(ds16, dw * dh, 1, clut, &bpp, idx8);
                eff_w = dw; eff_h = dh;
                words_w = (bpp == 4) ? ((eff_w + 3) / 4) : ((eff_w + 1) / 2);
                alloc_ok = pc_vram_alloc_tex(owner_tag, words_w, eff_h, bpp, &vx, &vy, &tpx, &tpy);
                free(ds16);
            }
        }

        int cx = 0, cy = 0;
        int clut_words = (bpp == 4) ? 16 : 256;
        if (alloc_ok && !pc_vram_alloc_clut(owner_tag, clut_words, &cx, &cy)) {
            alloc_ok = 0;
        }

        if (alloc_ok) {
            uploaded_cnt++;
            uint16_t* packed = (uint16_t*)calloc((size_t)words_w * (size_t)eff_h, sizeof(uint16_t));
            if (packed) {
                if (bpp == 4) {
                    for (int y = 0; y < eff_h; y++) {
                        for (int x = 0; x < eff_w; x++) {
                            uint16_t nib = (uint16_t)(idx8[y * eff_w + x] & 0x0Fu);
                            packed[y * words_w + (x >> 2)] |= (uint16_t)(nib << ((x & 3) * 4));
                        }
                    }
                } else {
                    for (int y = 0; y < eff_h; y++) {
                        for (int x = 0; x < eff_w; x++) {
                            uint16_t b8 = (uint16_t)idx8[y * eff_w + x];
                            packed[y * words_w + (x >> 1)] |= (uint16_t)(b8 << ((x & 1) * 8));
                        }
                    }
                }

                RECT16 r_tex  = { (short)vx, (short)vy, (short)words_w, (short)eff_h };
                RECT16 r_clut = { (short)cx, (short)cy, (short)clut_words, 1 };
                DrawSync(0);
                LoadImage(&r_tex,  (MR_ULONG*)packed);
                DrawSync(0);
                LoadImage(&r_clut, (MR_ULONG*)clut);
                DrawSync(0);
                free(packed);

                int u0 = (vx - tpx * 64) * ((bpp == 4) ? 4 : 2);
                int v0 = vy - tpy * 256;
                int hit_x = (u0 + eff_w >= 256) ? 1 : 0;
                int hit_y = (v0 + eff_h >= 256) ? 1 : 0;
                uint16_t out_flags = (uint16_t)(ts_flags & ~(MR_SPIF_HIT_X | MR_SPIF_HIT_Y));
                if (hit_x) out_flags |= MR_SPIF_HIT_X;
                if (hit_y) out_flags |= MR_SPIF_HIT_Y;

                int te_w = eff_w - hit_x;
                int te_h = eff_h - hit_y;
                if (te_w < 1) te_w = 1;
                if (te_h < 1) te_h = 1;

                uint16_t tpage_id = (uint16_t)getTPage((bpp == 4) ? 0 : 1, pc_abr, tpx * 64, tpy * 256);
                uint16_t clut_id  = (uint16_t)getClut(cx, cy);

                tex->te_flags    = (MR_USHORT)(out_flags | MR_SPIF_SPRITE_ID);
                tex->te_w        = (MR_UBYTE)te_w;
                tex->te_h        = (MR_UBYTE)te_h;
                tex->te_u0       = (MR_UBYTE)u0;
                tex->te_v0       = (MR_UBYTE)v0;
                tex->te_clut_id  = clut_id;
                tex->te_u1       = (MR_UBYTE)(u0 + te_w);
                tex->te_v1       = (MR_UBYTE)v0;
                tex->te_tpage_id = tpage_id;
                tex->te_u2       = (MR_UBYTE)u0;
                tex->te_v2       = (MR_UBYTE)(v0 + te_h);
                tex->te_u3       = (MR_UBYTE)(u0 + te_w);
                tex->te_v3       = (MR_UBYTE)(v0 + te_h);

                if (pv_resource_id < 5u) {
                    s_pc_perm_tex_loaded[ts_id] = 1u;
                }

                /* Mirror into PS1 bmp_pointers[ps1_id] so named C sprites (&im_*) & PS1 txl_*[] tables match */
                if (s_ps1_bmp_pointers && ts_id < PC_TEX_REMAP_COUNT) {
                    uint16_t ps1_id = k_pc_to_ps1_tex[ts_id];
                    if (ps1_id < PS1_BMP_POINTER_MAX && s_ps1_bmp_pointers[ps1_id]) {
                        *s_ps1_bmp_pointers[ps1_id] = *tex;
                    }
                    /* PC LS_ALL.VLO ships only im_org1pic (PS1 199) and reuses it for ORG2..ORG5
                     * (PS1 257..260: im_org2pic..im_org5pic). Mirror it so Retro Level 2-5 previews render. */
                    if (ps1_id == 199u) {
                        for (uint16_t dup = 257u; dup <= 260u; dup++) {
                            if (s_ps1_bmp_pointers[dup]) {
                                *s_ps1_bmp_pointers[dup] = *tex;
                            }
                        }
                    }
                }

                GfxFX_OnVloTextureLoaded((int)ts_id, tpage_id, (unsigned char)u0, (unsigned char)v0,
                                         (unsigned short)te_w, (unsigned short)te_h,
                                         (short)vx, (short)vy, (short)words_w, (short)eff_h);
                {
                    extern void GfxFX_UploadPcTrueColor(int ts_id, unsigned short tpage_id, int w, int h, const unsigned char* rgba);
                    GfxFX_UploadPcTrueColor((int)ts_id, tpage_id, orig_eff_w, orig_eff_h, rgba32);
                }
            }
        } else {
            failed_cnt++;
        }

        free(src16);
        free(idx8);
        free(rgba32);
    }

    if (failed_cnt > 0) {
        fprintf(stderr, "[MR_VRAM] PC VLO res=%lu: uploaded=%u, failed=%u\n",
                (unsigned long)pv_resource_id, uploaded_cnt, failed_cnt);
    }
    return TRUE;
}
#endif

/******************************************************************************
*%%%% MRProcessVLO
*------------------------------------------------------------------------------
*
*	SYNOPSIS	MR_BOOL	success =	MRProcessVLO(
*									MR_ULONG	pv_resource_id,
*									MR_ULONG* 	pv_vlo_addr)
*
*	FUNCTION	For a given VLO file located at memory address 'pv_vlo_addr', 
*				this routine will move data to the areas of VRAM defined within  
*				the VLO file (as dictated by Vorg 2). As of 04.06.97, this 
*				function will perform dynamic allocation of MR_TEXTURE
*				structures for textures that are not referenced by name. The
*				information pertaining the the specific allocation is stored
*				in a linked list, so we can allow freeing of the associated
*				texture structures based on resource ID, and also perform
*				multiple-load and free-twice checking for the appropriate 
*				resources
*
*	INPUTS		pv_resource_id	-	Resource ID associated with this VLO
*
*				pv_vlo_addr		-	Address of the VLO in memory
*
*	RESULT		success			-	TRUE if everything is OK, else FALSE.
*
*	NOTES		Note that due to the nature of this routine, it has to call
*				DrawSync(0) many times. Because of this, it's probably not
*				suitable for use within a main loop that performs ordering table
*				rendering.
*
*	EXTRA		This routine now deals with textures that are positioned at the 
*				bottom and right of a texture page by reducing the texture 
*				dimensions by 1 pixel. 
*
*	CHANGED		PROGRAMMER		REASON
*	-------		----------		------
*	09.07.96	Dean Ashton		Created
*	12.12.96	Dean Ashton		Modified to use HIT_X and HIT_Y flag bits
*	05.06.97	Dean Ashton		Modified to support the MR_SPIF_REFERENCED_BY_NAME
*								flag, and hence create/maintain blocks of dynamic
*				 				MR_TEXTURE structures.
*	15.07.97	Dean Ashton		Bug fixed in dynamic texture block checking.
*								Ta Mr.Busbutt! 
*	15.07.97	Dean Ashton		Fixed another dynamic texture block bug to do with
*								multiple texture loads.
*
*%%%**************************************************************************/

MR_BOOL	MRProcessVLO(	MR_ULONG	pv_resource_id,
						MR_ULONG*	pv_vlo_addr)
{
	MR_LONG				pv_unnamed_count;
	MR_SHORT			pv_w, pv_h;
	MR_SHORT			pv_hit_x, pv_hit_y;
	MR_LONG	  			pv_count;
	MR_VLOFILE*			pv_vlofile_ptr;
	MR_TXSETUP*			pv_txsetup_ptr;
	MR_CLUTSETUP*		pv_clutsetup_ptr;
	MR_TEXTURE*			pv_texture_ptr;	
	MR_TEXTURE***		pv_pointer_ptr;
	MR_TBLOCK*			pv_tblock_ptr;

	MR_ASSERT(pv_vlo_addr != NULL);
#ifdef FROGGER_WIN32_PORT
	if (!pv_vlo_addr) return FALSE;
#endif

	// Get a pointer to the MR_VLOFILE structure (at the start of the file)
	pv_vlofile_ptr 	=	(MR_VLOFILE*)pv_vlo_addr;

#ifdef FROGGER_WIN32_PORT
	if (FroggerWin32_IsPcDisc() && memcmp(pv_vlo_addr, "2GRP", 4) == 0 && pv_vlofile_ptr->vf_txsetup_offset == 12)
		{
		return mr_process_pc_vlo(pv_resource_id, pv_vlo_addr);
		}
#endif

	// Validate VLO header
	if (pv_vlofile_ptr->vf_ident != MR_VLO_TAG)
		{
		MR_ASSERT(FALSE);
		return(FALSE);
		}

	// ----- 
	// Find total number of un-named textures

	pv_unnamed_count 	=	0;
	pv_count			=	pv_vlofile_ptr->vf_txsetup_count;
	pv_txsetup_ptr		=	(MR_TXSETUP*)(pv_vlofile_ptr->vf_txsetup_offset + (MR_ULONG)pv_vlo_addr);

	while(pv_count--)
		{
		if (!(pv_txsetup_ptr->ts_flags & MR_SPIF_REFERENCED_BY_NAME))
			pv_unnamed_count++;
		pv_txsetup_ptr++;
		}

	// -----

	if (pv_unnamed_count)
		{
		// If we haven't setup our root texture block, do so and set a flag so we don't do it again.
		if (!MRTexture_block_root_initialised)
			{
			MRTexture_block_root_ptr = &MRTexture_block_root;
			MRTexture_block_root_ptr->tb_next_node = NULL;
			MRTexture_block_root_ptr->tb_prev_node = NULL;
			MRTexture_block_count= 0;

			MRTexture_block_root_initialised = TRUE;
			}

		// Check for existing allocation with the resource ID within it, and assert if we find it
		pv_tblock_ptr = MRTexture_block_root_ptr;
		while(pv_tblock_ptr = pv_tblock_ptr->tb_next_node)
			{
			if (pv_tblock_ptr->tb_resource_id == pv_resource_id)
				{
				MR_ASSERT(FALSE);
				return(FALSE);
				}
			}			   

		// Perform allocation of (Link, 'n+1' pointers to texture pointers, 'n' MR_TEXTURE structures) and link into list
		pv_tblock_ptr = MRAllocMem( sizeof(MR_TBLOCK) + 
									((pv_unnamed_count+1) * sizeof(MR_TEXTURE*)) + 
									((pv_unnamed_count) * sizeof(MR_TEXTURE)),
									"MR_TBLOCK");

		// Link into list, and setup the MR_TBLOCK
		if (pv_tblock_ptr->tb_next_node = MRTexture_block_root_ptr->tb_next_node)
			MRTexture_block_root_ptr->tb_next_node->tb_prev_node = pv_tblock_ptr;

		MRTexture_block_root_ptr->tb_next_node = pv_tblock_ptr;
		pv_tblock_ptr->tb_prev_node = MRTexture_block_root_ptr;
		MRTexture_block_count++;

		pv_tblock_ptr->tb_resource_id	=	pv_resource_id;
		pv_tblock_ptr->tb_pointers		=	(MR_TEXTURE***)(pv_tblock_ptr+1);
		pv_tblock_ptr->tb_textures		=	(MR_TEXTURE*)((pv_tblock_ptr->tb_pointers) + (pv_unnamed_count+1));

		// Loop through textures in VLO again, setting the texture address in the API texture list, and storing
		// the address of the pointer in our pointer cache block. The actual MR_TEXTURE structures will be filled
		// in later on.
		pv_count			=	pv_vlofile_ptr->vf_txsetup_count;
		pv_pointer_ptr		=	pv_tblock_ptr->tb_pointers;
		pv_texture_ptr		=	pv_tblock_ptr->tb_textures;

		pv_txsetup_ptr		=	(MR_TXSETUP*)(pv_vlofile_ptr->vf_txsetup_offset + (MR_ULONG)pv_vlo_addr);

		while(pv_count--)
			{
			if (!(pv_txsetup_ptr->ts_flags & MR_SPIF_REFERENCED_BY_NAME))
				{
				*pv_pointer_ptr = &(MRTexture_list_ptr[pv_txsetup_ptr->ts_id]);
				pv_pointer_ptr++;

				// We can't dynamically patch an already loaded texture. Sorry!
				MR_ASSERT(MRTexture_list_ptr[pv_txsetup_ptr->ts_id] == NULL);

				MRTexture_list_ptr[pv_txsetup_ptr->ts_id] = pv_texture_ptr;
				pv_texture_ptr++;
				}
			pv_txsetup_ptr++;
			}
		
		// Null terminate pointer array (we allocated one more than necessary above)
		*pv_pointer_ptr = NULL;
		}

	// ---

	// Process MR_TXSETUP structures within this VLO file
	pv_count			=	pv_vlofile_ptr->vf_txsetup_count;
	pv_txsetup_ptr		=	(MR_TXSETUP*)(pv_vlofile_ptr->vf_txsetup_offset + (MR_ULONG)pv_vlo_addr);

	while(pv_count--)
		{
		DrawSync(0);
		LoadImage(&pv_txsetup_ptr->ts_vram_rect, (MR_ULONG*)(pv_txsetup_ptr->ts_vram_offset + (MR_ULONG)pv_vlo_addr + 0));

		// Fetch HIT_X
		if (pv_txsetup_ptr->ts_flags & MR_SPIF_HIT_X)
			pv_hit_x = 1;
		else
			pv_hit_x = 0;

		// Fetch HIT_Y
		if (pv_txsetup_ptr->ts_flags & MR_SPIF_HIT_Y)
			pv_hit_y = 1;
		else
			pv_hit_y = 0;

		// Deal with width/height of zero (meaning it's 256.. but we're in a UBYTE y'see)
		if (pv_txsetup_ptr->ts_w == 0)
			pv_w = 256;
		else
			pv_w = pv_txsetup_ptr->ts_w;

		if (pv_txsetup_ptr->ts_h == 0)
			pv_h = 256;
		else
			pv_h = pv_txsetup_ptr->ts_h;
	
		pv_texture_ptr = MRTexture_list_ptr[pv_txsetup_ptr->ts_id];

		pv_texture_ptr->te_flags		=	pv_txsetup_ptr->ts_flags;		
		pv_texture_ptr->te_w 			=	pv_w - pv_hit_x;
		pv_texture_ptr->te_h 			=	pv_h - pv_hit_y;
 
		pv_texture_ptr->te_u0			=	pv_txsetup_ptr->ts_u;
		pv_texture_ptr->te_v0			=	pv_txsetup_ptr->ts_v;
		pv_texture_ptr->te_clut_id		=	pv_txsetup_ptr->ts_clut_id;

		pv_texture_ptr->te_u1			=	pv_txsetup_ptr->ts_u + pv_texture_ptr->te_w;
		pv_texture_ptr->te_v1			=	pv_txsetup_ptr->ts_v;
		pv_texture_ptr->te_tpage_id		=	pv_txsetup_ptr->ts_tpage_id;

		pv_texture_ptr->te_u2			=	pv_txsetup_ptr->ts_u;
		pv_texture_ptr->te_v2			=	pv_txsetup_ptr->ts_v + pv_texture_ptr->te_h;

		pv_texture_ptr->te_u3			=	pv_txsetup_ptr->ts_u + pv_texture_ptr->te_w;
		pv_texture_ptr->te_v3			=	pv_txsetup_ptr->ts_v + pv_texture_ptr->te_h;

#ifdef FROGGER_WIN32_PORT
		{
		extern void GfxFX_OnVloTextureLoaded(int ts_id, unsigned short tpage_id,
		                                     unsigned char u0, unsigned char v0,
		                                     unsigned short w, unsigned short h,
		                                     short vx, short vy, short vw, short vh);
		GfxFX_OnVloTextureLoaded((int)pv_txsetup_ptr->ts_id,
		                         (unsigned short)pv_txsetup_ptr->ts_tpage_id,
		                         (unsigned char)pv_txsetup_ptr->ts_u,
		                         (unsigned char)pv_txsetup_ptr->ts_v,
		                         (unsigned short)(pv_w - pv_hit_x),
		                         (unsigned short)(pv_h - pv_hit_y),
		                         (short)pv_txsetup_ptr->ts_vram_rect.x,
		                         (short)pv_txsetup_ptr->ts_vram_rect.y,
		                         (short)pv_txsetup_ptr->ts_vram_rect.w,
		                         (short)pv_txsetup_ptr->ts_vram_rect.h);
		}
#endif

		DrawSync(0);
		pv_txsetup_ptr++;
		}

	// Process MR_CLUTSETUP structures within this VLO file
	pv_count			=	pv_vlofile_ptr->vf_clutsetup_count;
	pv_clutsetup_ptr	=	(MR_CLUTSETUP*)(pv_vlofile_ptr->vf_clutsetup_offset + (MR_ULONG)pv_vlo_addr);

	while(pv_count--)
		{
		DrawSync(0);
		LoadImage(&pv_clutsetup_ptr->cs_clut_rect, (MR_ULONG*)(pv_clutsetup_ptr->cs_clut_offset + (MR_ULONG)pv_vlo_addr));
		DrawSync(0);
		pv_clutsetup_ptr++;
		}

	return(TRUE);
}


/******************************************************************************
*%%%% MRFreeResourceTextureBlock
*------------------------------------------------------------------------------
*
*	SYNOPSIS	MR_BOOL found_block =	MRFreeResourceTextureBlock(
*								   		MR_ULONG ft_resource_id);
*
*	FUNCTION	Frees a dynamic texture block that was (possibly) allocated by
*				a call to MRProcessVLO(). 
*
*	INPUTS		ft_resource_id	-	Resource ID of the VLO that has a dynamic 
*									texture block in memory.
*
*	RESULT		found_block		-	TRUE if we found a texture block for this
*									resource and freed it, else FALSE
*
*	NOTES		If the resource has no allocated texture block, this function
*				will do nothing.
*
*	CHANGED		PROGRAMMER		REASON
*	-------		----------		------
*	05.06.97	Dean Ashton		Created
*	08.07.97	Dean Ashton		Oh dear. It failed if there were no textures
*								at all.. but now it's fixed.
*
*%%%**************************************************************************/

MR_BOOL	MRFreeResourceTextureBlock(MR_ULONG ft_resource_id)
{
	MR_TBLOCK*		ft_tblock_ptr;
	MR_TEXTURE***	ft_pointer_ptr;

#ifdef FROGGER_WIN32_PORT
	if (FroggerWin32_IsPcDisc())
		MRFreePcVramForResource(ft_resource_id);
#endif

	// No textures? No problem.. just return that we didn't find anything. 
	if (MRTexture_block_root_initialised == FALSE)
		return(FALSE);

	// Check for existing allocation with the resource ID within it, and assert if we find it
	ft_tblock_ptr = MRTexture_block_root_ptr;


	while(ft_tblock_ptr = ft_tblock_ptr->tb_next_node)
		{
		if (ft_tblock_ptr->tb_resource_id == ft_resource_id)
			{

			// Remove structure from linked list
			ft_tblock_ptr->tb_prev_node->tb_next_node = ft_tblock_ptr->tb_next_node;
			if	(ft_tblock_ptr->tb_next_node)
				ft_tblock_ptr->tb_next_node->tb_prev_node = ft_tblock_ptr->tb_prev_node;

			// Clear all pointers in texture list
			ft_pointer_ptr = ft_tblock_ptr->tb_pointers;
			while(*ft_pointer_ptr != NULL)
				{
#ifdef FROGGER_WIN32_PORT
				{
				extern void GfxFX_OnVloTextureFreed(int ts_id);
				GfxFX_OnVloTextureFreed((int)(*ft_pointer_ptr - MRTexture_list_ptr));
				}
#endif
				**ft_pointer_ptr = NULL;
				ft_pointer_ptr++;
				}
		
			// Free memory
			MRFreeMem(ft_tblock_ptr);			

			// Decrease count
			MRTexture_block_count--;
	
			// Return, telling caller we found a texture block for the resource and subsequently freed it
			return(TRUE);
			}
		}			   

	// We didn't find this resource.. never mind...
	return(FALSE);
}

