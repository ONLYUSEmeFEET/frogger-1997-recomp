/*
 * Phase 2C.3 Frog Customizer - MR_MOF Deep-Copy, Standalone Flipbook Snapshotting,
 * Canonical Retail Collision Hilites, Selective RGB Skin Recoloring,
 * Planar PNG Skin Mapping, Hardened Wavefront .OBJ & .MOF/.XMR Loaders,
 * and Preview Triangle Extraction.
 *
 * Strictly PS1/C headers only (mr_all.h + C stdlib/math) - zero SDL2/GLAD/<windows.h>.
 */
#include "frog_customizer.h"
#include "mr_all.h"
#include "gamesys.h"
#include "model.h"
#include "frog.h"
#include "froganim.h"
#include "gnm_frog.h"
#include "frogpsx.h"
#include "library.h"
#include "mapload.h"
#include <ctype.h>
#ifdef _WIN32
#include <direct.h>
#endif
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Avoid pulling win32_config.h / SDL.h into PS1 SYSTEM.H TU */
extern void  FroggerWin32_GetFrogCustomCfg(int player_idx, FroggerFrogCustomCfg* out);
extern int   FroggerNet_IsActive(void);
extern int   FroggerNet_GetSlotAppearance(int slot, FroggerFrogCustomCfg* out);

/* ============================================================================
 * Built-In Catalog & Color Presets
 * ============================================================================ */
static const char* const k_builtin_names[FROG_CUSTOM_NUM_BUILTINS] = {
    "CLASSIC FROGGER",
    "MP FROG 2 (PINK)",
    "MP FROG 3 (YELLOW)",
    "MP FROG 4 (CYAN)",
    "GOLDEN FROG",
    "BABY FROG (GREEN)",
    "BABY FROG (ORANGE)",
    "BABY FROG (PURPLE)",
    "BABY FROG (BLUE)",
    "BABY FROG (RED)",
    "POND TURTLE",
    "LADY FROG",
    "FOREST SQUIRREL",
    "FOREST SWAN",
    "FOREST OWL",
    "RETRO CROCODILE",
    "CAVE BAT",
    "SWAMP RAT",
    "FROGGER TRUCK",
    "LAWN MOWER",
    "SWAMP OIL DRUM",
    "RUBBER BALLOON",
    "RUINS SCORPION (BUILD 06)",
    "GREEN TRUCK",
    "RETRO LORRY",
    "BULLDOZER",
    "BLUE CAR",
    "PURPLE CAR",
    "ORANGE CAR",
    "JUNGLE MONKEY",
    "BOW WOW (DOG)"
};

typedef struct {
    const char* name;
    uint8_t     r, g, b;
} FrogColorPreset;

static const FrogColorPreset k_color_presets[FROG_CUSTOM_NUM_PRESETS] = {
    { "CLASSIC GREEN",   64, 200,  48 },
    { "HOT PINK",       255,  40, 180 },
    { "ELECTRIC CYAN",   40, 220, 255 },
    { "ROYAL GOLD",     255, 208,  32 },
    { "CRIMSON RED",    236,  44,  44 },
    { "MIDNIGHT VIOLET",168,  64, 248 },
    { "SNOW WHITE",     232, 240, 248 },
    { "TANGERINE",      255, 136,  24 }
};

/* Retail MP Frog 2/3/4 fallback tints (verified from FROGPSX.MWD) */
static const uint8_t k_mp_frog_rgb[4][3] = {
    {  64, 200,  48 },
    { 202,  32, 135 },
    { 201, 181,  23 },
    {   1, 202, 196 }
};

/* 4 canonical retail frog vertex hilites from RES_GENM_FROG_XMR (FROGPSX.MWD) */
static const MR_SVEC k_canon_frog_hilites[4] = {
    {  -1, -43, -71, 0 },
    {  35,  -8, -59, 0 },
    { -33,  -8, -61, 0 },
    {   0, -82,  39, 0 }
};

/* Persistent cross-WAD standalone multi-cel flipbook templates (malloc'd, never freed on WAD unload) */
static MR_MOF* s_builtin_cache[FROG_CUSTOM_NUM_BUILTINS];

/* Live gameplay per-player cloned MOFs, anim headers, and active built-in model IDs */
static MR_MOF*         s_live_mof[4];
static MR_ANIM_HEADER* s_live_anim_hdr[4];
static MR_MOF*         s_live_anim_static_slot[4]; /* pointer slot for ah_static_files */
static int             s_live_model_id[4] = { FROG_MODEL_CLASSIC, FROG_MODEL_CLASSIC, FROG_MODEL_CLASSIC, FROG_MODEL_CLASSIC };

/* Non-zero while Frog Customizer is temporarily peeking a WAD to extract model geometry:
 * suppresses VLO VRAM uploads (preventing RES_GEN_VRAM_VLO baby-frog HUD corruption)
 * and Map_mof_ptrs mutations in PROJECT.C. */
static int             s_peeking_wad = 0;

int FrogCustom_IsPeekingWad(void) {
    return s_peeking_wad;
}

/* Isolated preview MOF & triangle cache (never touches live gameplay s_live_mof[0..3]) */
static MR_MOF*              s_preview_mof       = NULL;
static int                  s_preview_dirty     = 1;
static FroggerFrogCustomCfg s_preview_last_cfg;
static int                  s_preview_has_last  = 0;

#define FROG_PREVIEW_MAX_TRIS 4096
static FrogPreviewTri s_preview_tris[FROG_PREVIEW_MAX_TRIS];
static int            s_preview_tri_count = 0;

/* Log missing remote mod fallback once per pack name to avoid console spam */
static char s_last_fallback_mod[FROG_CUSTOM_MOD_NAME_LEN] = { 0 };

/* ============================================================================
 * Public Config & Sanitization Helpers
 * ============================================================================ */
void FrogCustom_SetDefaultCfg(FroggerFrogCustomCfg* cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->rgb_enabled = 0;
    cfg->r           = 64;
    cfg->g           = 200;
    cfg->b           = 48;
    cfg->stripe_r    = 255;
    cfg->stripe_g    = 96;
    cfg->stripe_b    = 0;
    cfg->feet_r      = 200;
    cfg->feet_g      = 164;
    cfg->feet_b      = 94;
    cfg->model_id    = FROG_MODEL_CLASSIC;
    cfg->mod_name[0] = '\0';
}

void FrogCustom_SanitizeModName(const char* src, char dst[FROG_CUSTOM_MOD_NAME_LEN]) {
    if (!dst) return;
    memset(dst, 0, FROG_CUSTOM_MOD_NAME_LEN);
    if (!src || !src[0]) return;
    int j = 0;
    for (int i = 0; src[i] && j < FROG_CUSTOM_MOD_NAME_LEN - 1; i++) {
        unsigned char c = (unsigned char)src[i];
        if (isalnum(c) || c == '_' || c == '-') {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

int FrogCustom_IsBuiltInHidden(int model_id) {
    return (model_id == FROG_MODEL_SCORPION) ? 1 : 0;
}

void FrogCustom_SanitizeCfg(FroggerFrogCustomCfg* cfg) {
    if (!cfg) return;
    cfg->rgb_enabled &= (FROG_CUSTOM_FLAG_PRIMARY_RGB | FROG_CUSTOM_FLAG_STRIPE_RGB | FROG_CUSTOM_FLAG_FEET_RGB);
    cfg->pad = 0;
    char clean[FROG_CUSTOM_MOD_NAME_LEN];
    FrogCustom_SanitizeModName(cfg->mod_name, clean);
    memcpy(cfg->mod_name, clean, sizeof(clean));
    if (cfg->mod_name[0] != '\0') {
        cfg->model_id = 0xFF;
    } else if (cfg->model_id >= FROG_CUSTOM_NUM_BUILTINS || FrogCustom_IsBuiltInHidden((int)cfg->model_id)) {
        cfg->model_id = FROG_MODEL_CLASSIC;
    }
}

const char* FrogCustom_GetBuiltInName(int model_id) {
    if (model_id < 0 || model_id >= FROG_CUSTOM_NUM_BUILTINS) return k_builtin_names[0];
    return k_builtin_names[model_id];
}

const char* FrogCustom_GetAnimStatusText(const FroggerFrogCustomCfg* cfg) {
    if (!cfg) return "FULL 16-PART ANIMATED RIG";
    if (cfg->mod_name[0] != '\0') return "CUSTOM PACK MODEL";
    switch (cfg->model_id) {
        case FROG_MODEL_CLASSIC:
        case FROG_MODEL_MP_2:
        case FROG_MODEL_MP_3:
        case FROG_MODEL_MP_4:
            return "FULL 16-PART ANIMATED RIG";
        case FROG_MODEL_GOLD_FROG:
            return "5 REAL ANIMATIONS (46 FRAMES)";
        case FROG_MODEL_BABY_GREEN:
        case FROG_MODEL_BABY_ORANGE:
        case FROG_MODEL_BABY_PURPLE:
        case FROG_MODEL_BABY_BLUE:
        case FROG_MODEL_BABY_RED:
            return "3 REAL ANIMATIONS (36 FRAMES)";
        case FROG_MODEL_TURTLE:
            return "2 REAL ANIMATIONS (38 FRAMES)";
        case FROG_MODEL_LADY_FROG:
            return "2 REAL ANIMATIONS (30 FRAMES)";
        case FROG_MODEL_SCORPION:
            return "RECOVERED BUILD 06 RUINS MODEL";
        default:
            if (cfg->model_id >= FROG_MODEL_SQUIRREL && cfg->model_id < FROG_CUSTOM_NUM_BUILTINS) {
                return "BONUS PLAYABLE MODEL (FROG HITBOX)";
            }
            return "EYES & TONGUE PRESERVED";
    }
}

int FrogCustom_IsAnimatedBuiltinFlipbook(int frog_id) {
    if (frog_id < 0 || frog_id >= 4) return 0;
    int mid = s_live_model_id[frog_id];
    return (mid >= FROG_MODEL_GOLD_FROG && mid < FROG_CUSTOM_NUM_BUILTINS) ? 1 : 0;
}

int FrogCustom_MapFlipbookAction(int frog_id, int raw_action, int anim_equate,
                                 int num_actions, int* out_force_loop) {
    if (out_force_loop) *out_force_loop = 0;
    if (num_actions <= 0) return 0;
    if (frog_id < 0 || frog_id >= 4) {
        return (raw_action >= 0 && raw_action < num_actions) ? raw_action : 0;
    }

    int mid = s_live_model_id[frog_id];
    /* Standard MP frogs & external custom mods keep native action indexing */
    if (mid < FROG_MODEL_GOLD_FROG || mid >= FROG_CUSTOM_NUM_BUILTINS) {
        return (raw_action >= 0 && raw_action < num_actions) ? raw_action : 0;
    }

    int is_super = (anim_equate == FROG_ANIMATION_SUPERJUMP ||
                    anim_equate == FROG_ANIMATION_SUPERHOP  ||
                    anim_equate == FROG_ANIMATION_BACKFLIP  ||
                    raw_action  == GENM_FROG_SUPERJUMP);
    int is_hop   = (anim_equate == FROG_ANIMATION_HOP     ||
                    anim_equate == FROG_ANIMATION_AUTOHOP ||
                    anim_equate == FROG_ANIMATION_ROLL    ||
                    raw_action  == GENM_FROG_HOP);
    int is_celeb = (anim_equate == FROG_ANIMATION_COMPLETE ||
                    anim_equate == FROG_ANIMATION_TRIGGER  ||
                    anim_equate == FROG_ANIMATION_DANCE);
    int is_scare = (raw_action  == GENM_FROG_SCARED);

    int mapped = 0;
    if (mid == FROG_MODEL_GOLD_FROG) {
        /* Golden Frog (5 valid actions): 0=HOP, 1=CROAK, 2=LOOKAROUND, 3=EXCITED, 4=BACKFLIP */
        if (is_super)      { mapped = 4; }
        else if (is_hop)   { mapped = 0; }
        else if (is_celeb) { mapped = 3; if (out_force_loop) *out_force_loop = 1; }
        else if (is_scare) { mapped = 1; }
        else               { mapped = 2; if (out_force_loop) *out_force_loop = 1; }
    } else if (mid >= FROG_MODEL_BABY_GREEN && mid <= FROG_MODEL_BABY_RED) {
        /* Baby Frogs (3 actions): 0=IDLE BOUNCE (9), 1=CROAK (7), 2=EXCITED JUMP (20) */
        if (is_super || is_hop) { mapped = 2; }
        else if (is_celeb)      { mapped = 2; if (out_force_loop) *out_force_loop = 1; }
        else if (is_scare)      { mapped = 1; }
        else                    { mapped = 0; if (out_force_loop) *out_force_loop = 1; }
    } else if (mid == FROG_MODEL_LADY_FROG) {
        /* Lady Frog (2 actions): 0=ORG_BABY_FROG_HOP (6), 1=ORG_BABY_FROG_COMPLETE (24) */
        if (is_super || is_hop) { mapped = 0; }
        else                    { mapped = 1; if (out_force_loop) *out_force_loop = 1; }
    } else if (mid == FROG_MODEL_TURTLE) {
        /* Pond Turtle (2 actions): 0=SWIM/PADDLE (28), 1=DIVE/HOP (10) */
        if (is_super || is_hop) { mapped = 1; }
        else                    { mapped = 0; if (out_force_loop) *out_force_loop = 1; }
    } else if (mid >= FROG_MODEL_SQUIRREL && mid < FROG_CUSTOM_NUM_BUILTINS) {
        mapped = 0;
        if (out_force_loop) *out_force_loop = 1;
    }

    if (mapped < 0 || mapped >= num_actions) mapped = 0;
    return mapped;
}

const char* FrogCustom_GetPresetName(int preset_idx) {
    if (preset_idx < 0 || preset_idx >= FROG_CUSTOM_NUM_PRESETS) return k_color_presets[0].name;
    return k_color_presets[preset_idx].name;
}

void FrogCustom_GetPresetRGB(int preset_idx, uint8_t* r, uint8_t* g, uint8_t* b) {
    if (preset_idx < 0 || preset_idx >= FROG_CUSTOM_NUM_PRESETS) preset_idx = 0;
    if (r) *r = k_color_presets[preset_idx].r;
    if (g) *g = k_color_presets[preset_idx].g;
    if (b) *b = k_color_presets[preset_idx].b;
}

/* ============================================================================
 * MR_MOF Deep-Copy (Complete Nested Relocation) + Standalone Flipbook Snapshot
 * ============================================================================ */
static void* reloc_ptr(void* p, const uint8_t* base, size_t len, ptrdiff_t delta) {
    if (!p) return NULL;
    const uint8_t* pu = (const uint8_t*)p;
    if (pu >= base && pu < base + len) {
        return (void*)(pu + delta);
    }
    return p;
}

/* Deep-copies a resolved static/flipbook MR_MOF with full nested pointer relocation and +48B tail pad */
static MR_MOF* clone_resolved_mof(const MR_MOF* src) {
    if (!src || src->mm_length < sizeof(MR_MOF) || src->mm_length > 512u * 1024u) return NULL;
    size_t sz = (size_t)src->mm_length;
    uint8_t* dst_raw = (uint8_t*)calloc(1, sz + 48u);
    if (!dst_raw) return NULL;
    memcpy(dst_raw, src, sz);

    const uint8_t* sbase = (const uint8_t*)src;
    ptrdiff_t delta = dst_raw - sbase;
    MR_MOF* dst = (MR_MOF*)dst_raw;

    MR_PART* parts = (MR_PART*)(dst + 1);
    MR_ULONG nparts = dst->mm_extra;
    if (nparts == 0 || nparts > 64u || sizeof(MR_MOF) + (size_t)nparts * sizeof(MR_PART) > sz) {
        free(dst_raw);
        return NULL;
    }
    for (MR_ULONG i = 0; i < nparts; i++) {
        MR_PART* pt = &parts[i];
        pt->mp_partcel_ptr  = (MR_PARTCEL*) reloc_ptr(pt->mp_partcel_ptr,  sbase, sz, delta);
        pt->mp_prim_ptr     = (MR_ULONG*)   reloc_ptr(pt->mp_prim_ptr,     sbase, sz, delta);
        pt->mp_hilite_ptr   = (MR_HILITE*)  reloc_ptr(pt->mp_hilite_ptr,   sbase, sz, delta);
        pt->mp_collprim_ptr = (MR_COLLPRIM*)reloc_ptr(pt->mp_collprim_ptr, sbase, sz, delta);
        pt->mp_matrix_ptr   = (MR_MAT*)     reloc_ptr(pt->mp_matrix_ptr,   sbase, sz, delta);
        pt->mp_pad0         =               reloc_ptr(pt->mp_pad0,         sbase, sz, delta);
        pt->mp_pad1         =               reloc_ptr(pt->mp_pad1,         sbase, sz, delta);

        /* Relocate MR_PARTCEL internals only if partcel array lies inside our cloned buffer */
        if (pt->mp_partcel_ptr &&
            (uint8_t*)pt->mp_partcel_ptr >= dst_raw &&
            (uint8_t*)pt->mp_partcel_ptr < dst_raw + sz) {
            for (MR_USHORT c = 0; c < pt->mp_partcels; c++) {
                MR_PARTCEL* pc = &pt->mp_partcel_ptr[c];
                pc->mp_vert_ptr = (MR_SVEC*)reloc_ptr(pc->mp_vert_ptr, sbase, sz, delta);
                pc->mp_norm_ptr = (MR_SVEC*)reloc_ptr(pc->mp_norm_ptr, sbase, sz, delta);
                pc->mp_bbox_ptr = (MR_BBOX*)reloc_ptr(pc->mp_bbox_ptr, sbase, sz, delta);
            }
        }
        /* Relocate MR_HILITE.mh_target_ptr */
        if (pt->mp_hilite_ptr &&
            (uint8_t*)pt->mp_hilite_ptr >= dst_raw &&
            (uint8_t*)pt->mp_hilite_ptr < dst_raw + sz) {
            for (MR_USHORT h = 0; h < pt->mp_hilites; h++) {
                pt->mp_hilite_ptr[h].mh_target_ptr =
                    (MR_ULONG*)reloc_ptr(pt->mp_hilite_ptr[h].mh_target_ptr, sbase, sz, delta);
            }
        }
        /* Relocate MR_COLLPRIM.cp_matrix */
        if (pt->mp_collprim_ptr &&
            (uint8_t*)pt->mp_collprim_ptr >= dst_raw &&
            (uint8_t*)pt->mp_collprim_ptr < dst_raw + sz) {
            MR_COLLPRIM* cp = pt->mp_collprim_ptr;
            int guard = 0;
            while (cp && (uint8_t*)(cp + 1) <= dst_raw + sz && guard < 64) {
                cp->cp_matrix = (MR_MAT*)reloc_ptr(cp->cp_matrix, sbase, sz, delta);
                if (cp->cp_flags & MR_COLL_LAST_IN_LIST) break;
                cp++;
                guard++;
            }
        }
        /* Relocate MR_PART_POLY_ANIM pointers if animated polys live inside our cloned buffer */
        if ((pt->mp_flags & MR_PART_ANIMATED_POLYS) && pt->mp_pad0 &&
            (uint8_t*)pt->mp_pad0 >= dst_raw && (uint8_t*)pt->mp_pad0 < dst_raw + sz) {
            MR_ULONG cnt = *(MR_ULONG*)pt->mp_pad0;
            MR_PART_POLY_ANIM* pa = (MR_PART_POLY_ANIM*)(((MR_ULONG*)pt->mp_pad0) + 1);
            for (MR_ULONG k = 0; k < cnt && k < 256; k++) {
                pa[k].mp_mprim_ptr = (MR_ULONG*)reloc_ptr(pa[k].mp_mprim_ptr, sbase, sz, delta);
                pa[k].mp_animlist  = (MR_ULONG*)reloc_ptr(pa[k].mp_animlist,  sbase, sz, delta);
            }
        }
    }
    return dst;
}

static void fill_bbox_from_verts(MR_BBOX* bb, const MR_SVEC* verts, int nverts) {
    if (!bb || !verts || nverts <= 0) return;
    MR_SHORT minx = verts[0].vx, maxx = verts[0].vx;
    MR_SHORT miny = verts[0].vy, maxy = verts[0].vy;
    MR_SHORT minz = verts[0].vz, maxz = verts[0].vz;
    for (int i = 1; i < nverts; i++) {
        if (verts[i].vx < minx) minx = verts[i].vx;
        if (verts[i].vx > maxx) maxx = verts[i].vx;
        if (verts[i].vy < miny) miny = verts[i].vy;
        if (verts[i].vy > maxy) maxy = verts[i].vy;
        if (verts[i].vz < minz) minz = verts[i].vz;
        if (verts[i].vz > maxz) maxz = verts[i].vz;
    }
    const MR_SHORT xs[2] = { minx, maxx };
    const MR_SHORT ys[2] = { miny, maxy };
    const MR_SHORT zs[2] = { minz, maxz };
    int idx = 0;
    for (int ix = 0; ix < 2; ix++)
        for (int iy = 0; iy < 2; iy++)
            for (int iz = 0; iz < 2; iz++) {
                bb->mb_verts[idx].vx  = xs[ix];
                bb->mb_verts[idx].vy  = ys[iy];
                bb->mb_verts[idx].vz  = zs[iz];
                bb->mb_verts[idx].pad = 0;
                idx++;
            }
}

/* Exact element count of bmp_pointers[] in src/game/frogvram.c (indices 0..1830) */
#define FROG_CUSTOM_BMP_POINTERS_COUNT 1831u

static int is_fixe_or_loaded_tex(MR_USHORT img_id) {
    if (!MRTexture_list_ptr || img_id >= FROG_CUSTOM_BMP_POINTERS_COUNT) return 0;
    const MR_TEXTURE* tx = MRTexture_list_ptr[img_id];
    return (tx && tx->te_w > 0 && tx->te_h > 0) ? 1 : 0;
}

static int is_part_anim_prim(const MR_PART* sp, const MR_ULONG* sp_prim) {
    if (!sp || !(sp->mp_flags & MR_PART_ANIMATED_POLYS) || !sp->mp_pad0 || !sp_prim) return 0;
    MR_ULONG cnt = *(const MR_ULONG*)sp->mp_pad0;
    if (cnt > 256u) cnt = 256u;
    const MR_PART_POLY_ANIM* pa = (const MR_PART_POLY_ANIM*)(((const MR_ULONG*)sp->mp_pad0) + 1);
    for (MR_ULONG i = 0; i < cnt; i++) {
        if (pa[i].mp_mprim_ptr == sp_prim) return 1;
    }
    return 0;
}

static void restore_anim_prim_base_uv(MR_USHORT type, void* dst) {
    /* MRStaticResolveMOFTextures() subtracts text_ptr->te_u0/te_v0 from animated polys
     * (e.g. RES_GEN_GOLD_FROG_XMR's 52 body polys) so runtime poly-anim can add frame UVs.
     * Since snapshot_standalone_flipbook_mof strips MR_PART_ANIMATED_POLYS, restore the
     * base texture te_u0/te_v0 so static rendering samples the exact texture rect. */
    if (type == MR_MPRIMID_FT3) {
        MR_MPRIM_FT3* d = (MR_MPRIM_FT3*)dst;
        if (!is_fixe_or_loaded_tex(d->mp_image_id)) return;
        const MR_TEXTURE* tx = MRTexture_list_ptr[d->mp_image_id];
        d->mp_u0 = (MR_UBYTE)(d->mp_u0 + tx->te_u0); d->mp_v0 = (MR_UBYTE)(d->mp_v0 + tx->te_v0);
        d->mp_u1 = (MR_UBYTE)(d->mp_u1 + tx->te_u0); d->mp_v1 = (MR_UBYTE)(d->mp_v1 + tx->te_v0);
        d->mp_u2 = (MR_UBYTE)(d->mp_u2 + tx->te_u0); d->mp_v2 = (MR_UBYTE)(d->mp_v2 + tx->te_v0);
    } else if (type == MR_MPRIMID_FT4) {
        MR_MPRIM_FT4* d = (MR_MPRIM_FT4*)dst;
        if (!is_fixe_or_loaded_tex(d->mp_image_id)) return;
        const MR_TEXTURE* tx = MRTexture_list_ptr[d->mp_image_id];
        d->mp_u0 = (MR_UBYTE)(d->mp_u0 + tx->te_u0); d->mp_v0 = (MR_UBYTE)(d->mp_v0 + tx->te_v0);
        d->mp_u1 = (MR_UBYTE)(d->mp_u1 + tx->te_u0); d->mp_v1 = (MR_UBYTE)(d->mp_v1 + tx->te_v0);
        d->mp_u2 = (MR_UBYTE)(d->mp_u2 + tx->te_u0); d->mp_v2 = (MR_UBYTE)(d->mp_v2 + tx->te_v0);
        d->mp_u3 = (MR_UBYTE)(d->mp_u3 + tx->te_u0); d->mp_v3 = (MR_UBYTE)(d->mp_v3 + tx->te_v0);
    } else if (type == MR_MPRIMID_GT3) {
        MR_MPRIM_GT3* d = (MR_MPRIM_GT3*)dst;
        if (!is_fixe_or_loaded_tex(d->mp_image_id)) return;
        const MR_TEXTURE* tx = MRTexture_list_ptr[d->mp_image_id];
        d->mp_u0 = (MR_UBYTE)(d->mp_u0 + tx->te_u0); d->mp_v0 = (MR_UBYTE)(d->mp_v0 + tx->te_v0);
        d->mp_u1 = (MR_UBYTE)(d->mp_u1 + tx->te_u0); d->mp_v1 = (MR_UBYTE)(d->mp_v1 + tx->te_v0);
        d->mp_u2 = (MR_UBYTE)(d->mp_u2 + tx->te_u0); d->mp_v2 = (MR_UBYTE)(d->mp_v2 + tx->te_v0);
    } else if (type == MR_MPRIMID_GT4) {
        MR_MPRIM_GT4* d = (MR_MPRIM_GT4*)dst;
        if (!is_fixe_or_loaded_tex(d->mp_image_id)) return;
        const MR_TEXTURE* tx = MRTexture_list_ptr[d->mp_image_id];
        d->mp_u0 = (MR_UBYTE)(d->mp_u0 + tx->te_u0); d->mp_v0 = (MR_UBYTE)(d->mp_v0 + tx->te_v0);
        d->mp_u1 = (MR_UBYTE)(d->mp_u1 + tx->te_u0); d->mp_v1 = (MR_UBYTE)(d->mp_v1 + tx->te_v0);
        d->mp_u2 = (MR_UBYTE)(d->mp_u2 + tx->te_u0); d->mp_v2 = (MR_UBYTE)(d->mp_v2 + tx->te_v0);
        d->mp_u3 = (MR_UBYTE)(d->mp_u3 + tx->te_u0); d->mp_v3 = (MR_UBYTE)(d->mp_v3 + tx->te_v0);
    }
}

static MR_USHORT classify_prim_dst_type(MR_USHORT type, const MR_ULONG* prim,
                                        int tex_mode, int src_tex_resolved) {
    if (tex_mode == 1) {
        /* Strip all textures to untextured equivalents */
        if (type == MR_MPRIMID_FT3 || type == MR_MPRIMID_E3)       return MR_MPRIMID_F3;
        if (type == MR_MPRIMID_FT4 || type == MR_MPRIMID_E4)       return MR_MPRIMID_F4;
        if (type == MR_MPRIMID_GT3 || type == MR_MPRIMID_GE3)      return MR_MPRIMID_G3;
        if (type == MR_MPRIMID_GT4 || type == MR_MPRIMID_GE4)      return MR_MPRIMID_G4;
        return type;
    }
    if (tex_mode == 2) {
        /* Lady Frog (RES_ORG_BABY_FROG_XMR): keep eyes GT4 (img 1484 -> permanent img 0),
         * convert ORG_VRAM skin GT4 (img 1017) to untextured pink G4. */
        if (type == MR_MPRIMID_GT4) {
            const MR_MPRIM_GT4* s = (const MR_MPRIM_GT4*)prim;
            if ((s->mp_image_id == 1484 || s->mp_image_id == 0 ||
                 (s->mp_cvec.r >= 190 && s->mp_cvec.g >= 190 && s->mp_cvec.b >= 190)) &&
                is_fixe_or_loaded_tex(0)) {
                return MR_MPRIMID_GT4;
            }
            return MR_MPRIMID_G4;
        }
        if (type == MR_MPRIMID_FT3 || type == MR_MPRIMID_E3)       return MR_MPRIMID_F3;
        if (type == MR_MPRIMID_FT4 || type == MR_MPRIMID_E4)       return MR_MPRIMID_F4;
        if (type == MR_MPRIMID_GT3 || type == MR_MPRIMID_GE3)      return MR_MPRIMID_G3;
        if (type == MR_MPRIMID_GE4)                                return MR_MPRIMID_G4;
        return type;
    }
    /* tex_mode == 0: keep textures if already resolved or resolvable from loaded VLO (FIXE_VRAM) */
    if (!src_tex_resolved) {
        if (type == MR_MPRIMID_FT3 && !is_fixe_or_loaded_tex(((const MR_MPRIM_FT3*)prim)->mp_image_id)) return MR_MPRIMID_F3;
        if (type == MR_MPRIMID_FT4 && !is_fixe_or_loaded_tex(((const MR_MPRIM_FT4*)prim)->mp_image_id)) return MR_MPRIMID_F4;
        if (type == MR_MPRIMID_GT3 && !is_fixe_or_loaded_tex(((const MR_MPRIM_GT3*)prim)->mp_image_id)) return MR_MPRIMID_G3;
        if (type == MR_MPRIMID_GT4 && !is_fixe_or_loaded_tex(((const MR_MPRIM_GT4*)prim)->mp_image_id)) return MR_MPRIMID_G4;
    }
    return type;
}

static void resolve_prim_uv_from_tex(MR_USHORT type, void* prim, MR_USHORT target_img_id, int src_was_resolved) {
    if (!is_fixe_or_loaded_tex(target_img_id)) return;
    const MR_TEXTURE* tx = MRTexture_list_ptr[target_img_id];
    if (type == MR_MPRIMID_FT3) {
        MR_MPRIM_FT3* d = (MR_MPRIM_FT3*)prim;
        if (!src_was_resolved) {
            d->mp_image_id = target_img_id;
            d->mp_tpage_id = tx->te_tpage_id;
            d->mp_clut_id  = tx->te_clut_id;
            d->mp_u0 = (MR_UBYTE)(((int)d->mp_u0 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v0 = (MR_UBYTE)(((int)d->mp_v0 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u1 = (MR_UBYTE)(((int)d->mp_u1 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v1 = (MR_UBYTE)(((int)d->mp_v1 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u2 = (MR_UBYTE)(((int)d->mp_u2 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v2 = (MR_UBYTE)(((int)d->mp_v2 * tx->te_h) / 255 + tx->te_v0);
        }
    } else if (type == MR_MPRIMID_FT4) {
        MR_MPRIM_FT4* d = (MR_MPRIM_FT4*)prim;
        if (!src_was_resolved) {
            d->mp_image_id = target_img_id;
            d->mp_tpage_id = tx->te_tpage_id;
            d->mp_clut_id  = tx->te_clut_id;
            d->mp_u0 = (MR_UBYTE)(((int)d->mp_u0 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v0 = (MR_UBYTE)(((int)d->mp_v0 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u1 = (MR_UBYTE)(((int)d->mp_u1 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v1 = (MR_UBYTE)(((int)d->mp_v1 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u2 = (MR_UBYTE)(((int)d->mp_u2 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v2 = (MR_UBYTE)(((int)d->mp_v2 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u3 = (MR_UBYTE)(((int)d->mp_u3 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v3 = (MR_UBYTE)(((int)d->mp_v3 * tx->te_h) / 255 + tx->te_v0);
        }
    } else if (type == MR_MPRIMID_GT3) {
        MR_MPRIM_GT3* d = (MR_MPRIM_GT3*)prim;
        if (!src_was_resolved) {
            d->mp_image_id = target_img_id;
            d->mp_tpage_id = tx->te_tpage_id;
            d->mp_clut_id  = tx->te_clut_id;
            d->mp_u0 = (MR_UBYTE)(((int)d->mp_u0 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v0 = (MR_UBYTE)(((int)d->mp_v0 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u1 = (MR_UBYTE)(((int)d->mp_u1 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v1 = (MR_UBYTE)(((int)d->mp_v1 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u2 = (MR_UBYTE)(((int)d->mp_u2 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v2 = (MR_UBYTE)(((int)d->mp_v2 * tx->te_h) / 255 + tx->te_v0);
        }
    } else if (type == MR_MPRIMID_GT4) {
        MR_MPRIM_GT4* d = (MR_MPRIM_GT4*)prim;
        if (!src_was_resolved) {
            d->mp_image_id = target_img_id;
            d->mp_tpage_id = tx->te_tpage_id;
            d->mp_clut_id  = tx->te_clut_id;
            d->mp_u0 = (MR_UBYTE)(((int)d->mp_u0 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v0 = (MR_UBYTE)(((int)d->mp_v0 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u1 = (MR_UBYTE)(((int)d->mp_u1 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v1 = (MR_UBYTE)(((int)d->mp_v1 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u2 = (MR_UBYTE)(((int)d->mp_u2 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v2 = (MR_UBYTE)(((int)d->mp_v2 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u3 = (MR_UBYTE)(((int)d->mp_u3 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v3 = (MR_UBYTE)(((int)d->mp_v3 * tx->te_h) / 255 + tx->te_v0);
        } else if (d->mp_image_id != target_img_id) {
            /* Unresolve from original texture and remap cleanly onto target_img_id (e.g. 1484 -> 0) */
            const MR_TEXTURE* orig = is_fixe_or_loaded_tex(d->mp_image_id) ? MRTexture_list_ptr[d->mp_image_id] : NULL;
            int u0 = 0, v0 = 0, u1 = 255, v1 = 0, u2 = 0, v2 = 255, u3 = 255, v3 = 255;
            if (orig && orig->te_w > 0 && orig->te_h > 0) {
                u0 = ((int)d->mp_u0 - (int)orig->te_u0) * 255 / (int)orig->te_w;
                v0 = ((int)d->mp_v0 - (int)orig->te_v0) * 255 / (int)orig->te_h;
                u1 = ((int)d->mp_u1 - (int)orig->te_u0) * 255 / (int)orig->te_w;
                v1 = ((int)d->mp_v1 - (int)orig->te_v0) * 255 / (int)orig->te_h;
                u2 = ((int)d->mp_u2 - (int)orig->te_u0) * 255 / (int)orig->te_w;
                v2 = ((int)d->mp_v2 - (int)orig->te_v0) * 255 / (int)orig->te_h;
                u3 = ((int)d->mp_u3 - (int)orig->te_u0) * 255 / (int)orig->te_w;
                v3 = ((int)d->mp_v3 - (int)orig->te_v0) * 255 / (int)orig->te_h;
                if (u0 < 0) u0 = 0; else if (u0 > 255) u0 = 255;
                if (v0 < 0) v0 = 0; else if (v0 > 255) v0 = 255;
                if (u1 < 0) u1 = 0; else if (u1 > 255) u1 = 255;
                if (v1 < 0) v1 = 0; else if (v1 > 255) v1 = 255;
                if (u2 < 0) u2 = 0; else if (u2 > 255) u2 = 255;
                if (v2 < 0) v2 = 0; else if (v2 > 255) v2 = 255;
                if (u3 < 0) u3 = 0; else if (u3 > 255) u3 = 255;
                if (v3 < 0) v3 = 0; else if (v3 > 255) v3 = 255;
            }
            d->mp_image_id = target_img_id;
            d->mp_tpage_id = tx->te_tpage_id;
            d->mp_clut_id  = tx->te_clut_id;
            d->mp_u0 = (MR_UBYTE)((u0 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v0 = (MR_UBYTE)((v0 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u1 = (MR_UBYTE)((u1 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v1 = (MR_UBYTE)((v1 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u2 = (MR_UBYTE)((u2 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v2 = (MR_UBYTE)((v2 * tx->te_h) / 255 + tx->te_v0);
            d->mp_u3 = (MR_UBYTE)((u3 * tx->te_w) / 255 + tx->te_u0);
            d->mp_v3 = (MR_UBYTE)((v3 * tx->te_h) / 255 + tx->te_v0);
        }
    }
}

/* Builds a 100% self-contained, cross-WAD-safe multi-action flipbook MR_MOF from a resolved
 * static or flipbook MR_MOF:
 * - Preserves ALL real MR_PARTCEL frames (1..128) and ALL valid MR_PART_FLIPBOOK_ACTION entries
 *   (bounds-checked against mp_partcels so e.g. Golden Frog's OOB action[5] is safely dropped)
 * - Clears MR_MOF_ANIMATED_POLYS / MR_PART_ANIMATED_POLYS (mp_pad0 = NULL)
 * - tex_mode:
 *     0 = preserve permanent FIXE_VRAM textures (resolving from MRTexture_list_ptr if peeked)
 *     1 = strip all textures to untextured F3/F4/G3/G4 (Pond Turtle, external MOFs)
 *     2 = Lady Frog (RES_ORG_BABY_FROG_XMR): convert ORG skin img 1017 -> pink G4, remap eyes img 1484 -> img 0
 * - Embeds the 4 canonical retail frog vertex hilites (MODEL_FROG_HILITE_COLLISION)
 * - Allocates +48 bytes zeroed tail pad for GTE delay-slot prefetches. */
static MR_MOF* snapshot_standalone_flipbook_mof(const MR_MOF* src, int tex_mode, int rotate_turtle_ccw) {
    if (!src || src->mm_extra < 1) return NULL;
    const MR_PART* sp = (const MR_PART*)(src + 1);
    if (!sp->mp_partcel_ptr || !sp->mp_prim_ptr || sp->mp_verts == 0 || sp->mp_prims == 0) return NULL;
    if (!sp->mp_partcel_ptr[0].mp_vert_ptr || (sp->mp_norms > 0 && !sp->mp_partcel_ptr[0].mp_norm_ptr)) return NULL;

    int src_tex_resolved = (src->mm_flags & MR_MOF_TEXTURES_RESOLVED) ? 1 : 0;

    /* Validate multi-cel count (preserve all real animation cels up to 128) */
    int ncels = (int)sp->mp_partcels;
    if (ncels < 1) ncels = 1;
    if (ncels > 128) ncels = 128;
    for (int c = 0; c < ncels; c++) {
        if (!sp->mp_partcel_ptr[c].mp_vert_ptr ||
            (sp->mp_norms > 0 && !sp->mp_partcel_ptr[c].mp_norm_ptr)) {
            ncels = 1;
            break;
        }
    }

    /* Validate and collect real flipbook actions (strictly clamped to [0, ncels)) */
    MR_PART_FLIPBOOK_ACTION valid_actions[16];
    int nactions = 0;
    if ((src->mm_flags & MR_MOF_FLIPBOOK) && sp->mp_pad1) {
        const MR_PART_FLIPBOOK* sfb = (const MR_PART_FLIPBOOK*)sp->mp_pad1;
        int raw_na = (int)sfb->mp_numactions;
        if (raw_na > 16) raw_na = 16;
        const MR_PART_FLIPBOOK_ACTION* sfa = (const MR_PART_FLIPBOOK_ACTION*)(sfb + 1);
        for (int a = 0; a < raw_na; a++) {
            int start = (int)sfa[a].mp_partcel_index;
            int cnt   = (int)sfa[a].mp_numpartcels;
            if (start < 0 || start >= ncels || cnt <= 0) continue;
            if (start + cnt > ncels) cnt = ncels - start;
            valid_actions[nactions].mp_numpartcels   = (MR_USHORT)cnt;
            valid_actions[nactions].mp_partcel_index = (MR_USHORT)start;
            nactions++;
        }
    }
    if (nactions == 0) {
        valid_actions[0].mp_numpartcels   = (MR_USHORT)ncels;
        valid_actions[0].mp_partcel_index = 0;
        nactions = 1;
    }

    /* Pass 1: measure output primitive block byte size (with run-splitting for mixed tex_mode) */
    size_t prim_bytes = 0;
    MR_ULONG gpu_buff_size = 0;
    MR_USHORT out_prims = 0;
    {
        const MR_ULONG* p = sp->mp_prim_ptr;
        MR_USHORT rem = sp->mp_prims;
        while (rem > 0) {
            const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)p;
            MR_USHORT type  = hdr->mm_type;
            MR_USHORT count = hdr->mm_count;
            if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
            p++; /* advance past MR_MPRIM_HEADER */
            size_t step = (size_t)MRPrim_type_mod_sizes[type];
            MR_USHORT k = 0;
            while (k < count) {
                MR_USHORT dst_type = classify_prim_dst_type(type, p + (size_t)k * step, tex_mode, src_tex_resolved);
                MR_USHORT run = 1;
                while ((MR_USHORT)(k + run) < count) {
                    MR_USHORT nxt = classify_prim_dst_type(type, p + (size_t)(k + run) * step, tex_mode, src_tex_resolved);
                    if (nxt != dst_type) break;
                    run++;
                }
                prim_bytes    += sizeof(MR_MPRIM_HEADER) + (size_t)run * ((size_t)MRPrim_type_mod_sizes[dst_type] * 4u);
                gpu_buff_size += (MR_ULONG)run * (MR_ULONG)MRPrim_type_gpu_sizes[dst_type];
                out_prims      = (MR_USHORT)(out_prims + run);
                k              = (MR_USHORT)(k + run);
            }
            p   += (size_t)count * step;
            rem  = (MR_USHORT)(rem - count);
        }
    }
    if (out_prims == 0) return NULL;

    int nv_src = (int)sp->mp_verts;
    int nv_tot = nv_src + 4; /* +4 canonical frog collision hilite vertices */
    int nn_tot = (sp->mp_norms > 0) ? (int)sp->mp_norms : 1;

    /* Layout offsets (all 4-byte aligned) */
    size_t off_part     = sizeof(MR_MOF);
    size_t off_partcels = off_part + sizeof(MR_PART);
    size_t off_bboxes   = off_partcels + (size_t)ncels * sizeof(MR_PARTCEL);
    size_t off_flipbook = off_bboxes + (size_t)ncels * sizeof(MR_BBOX);
    size_t off_hilites  = off_flipbook + sizeof(MR_PART_FLIPBOOK) + (size_t)nactions * sizeof(MR_PART_FLIPBOOK_ACTION);
    size_t off_verts    = off_hilites + 4u * sizeof(MR_HILITE);
    size_t off_norms    = off_verts + (size_t)ncels * (size_t)nv_tot * sizeof(MR_SVEC);
    size_t off_prims    = off_norms + (size_t)ncels * (size_t)nn_tot * sizeof(MR_SVEC);
    size_t total_len    = off_prims + prim_bytes;

    uint8_t* buf = (uint8_t*)calloc(1, total_len + 48u); /* +48B GTE delay-slot tail pad */
    if (!buf) return NULL;

    MR_MOF*      mof = (MR_MOF*)buf;
    MR_PART*     dp  = (MR_PART*)(buf + off_part);
    MR_PARTCEL*  dpc = (MR_PARTCEL*)(buf + off_partcels);
    MR_BBOX*     dbb = (MR_BBOX*)(buf + off_bboxes);
    MR_PART_FLIPBOOK* fb = (MR_PART_FLIPBOOK*)(buf + off_flipbook);
    MR_PART_FLIPBOOK_ACTION* fa = (MR_PART_FLIPBOOK_ACTION*)(fb + 1);
    MR_HILITE*   dh  = (MR_HILITE*)(buf + off_hilites);
    MR_SVEC*     dv_all = (MR_SVEC*)(buf + off_verts);
    MR_SVEC*     dn_all = (MR_SVEC*)(buf + off_norms);
    MR_ULONG*    dpr = (MR_ULONG*)(buf + off_prims);

    mof->mm_id     = 0x4d4f4602u; /* retail static MOF ID */
    mof->mm_length = (MR_ULONG)total_len;
    mof->mm_flags  = MR_MOF_OFFSETS_RESOLVED | MR_MOF_SIZES_RESOLVED | MR_MOF_FLIPBOOK;
    if (tex_mode != 1) {
        mof->mm_flags |= MR_MOF_TEXTURES_RESOLVED;
    }
    mof->mm_extra  = 1;

    /* Copy vertices + normals + bboxes for EVERY animation cel */
    for (int c = 0; c < ncels; c++) {
        const MR_PARTCEL* spc = &sp->mp_partcel_ptr[c];
        MR_SVEC* dv = dv_all + (size_t)c * (size_t)nv_tot;
        MR_SVEC* dn = dn_all + (size_t)c * (size_t)nn_tot;

        for (int i = 0; i < nv_src; i++) {
            MR_SVEC v = spc->mp_vert_ptr[i];
            if (rotate_turtle_ccw) {
                /* 90 deg Y rotation matching Frogger forward (+Z) and 0.55x scale to fit road lanes/logs */
                MR_SHORT ox = v.vx, oz = v.vz;
                v.vx = (MR_SHORT)((int)(-oz) * 55 / 100);
                v.vy = (MR_SHORT)((int)v.vy * 55 / 100);
                v.vz = (MR_SHORT)((int)ox * 55 / 100);
            }
            dv[i] = v;
        }
        for (int i = 0; i < 4; i++) {
            dv[nv_src + i] = k_canon_frog_hilites[i];
        }
        for (int i = 0; i < nn_tot; i++) {
            MR_SVEC n = (i < sp->mp_norms && spc->mp_norm_ptr) ? spc->mp_norm_ptr[i] : (MR_SVEC){ 0, -4096, 0, 0 };
            if (rotate_turtle_ccw) {
                MR_SHORT ox = n.vx, oz = n.vz;
                n.vx = (MR_SHORT)(-oz);
                n.vz = ox;
            }
            dn[i] = n;
        }
        fill_bbox_from_verts(&dbb[c], dv, nv_src);

        dpc[c].mp_vert_ptr = dv;
        dpc[c].mp_norm_ptr = dn;
        dpc[c].mp_bbox_ptr = &dbb[c];
        dpc[c].mp_pad0     = NULL;
    }

    for (int i = 0; i < 4; i++) {
        dh[i].mh_type       = MODEL_FROG_HILITE_COLLISION;
        dh[i].mh_flags      = MR_HILITE_VERTEX;
        dh[i].mh_index      = (MR_USHORT)(nv_src + i);
        dh[i].mh_target_ptr = (MR_ULONG*)&dv_all[nv_src + i];
        dh[i].mh_prim_ofs   = 0;
    }

    fb->mp_flags      = 0;
    fb->mp_numactions = (MR_USHORT)nactions;
    for (int a = 0; a < nactions; a++) {
        fa[a] = valid_actions[a];
    }

    dp->mp_flags        = 0; /* MR_PART_ANIMATED_POLYS strictly cleared */
    dp->mp_partcels     = (MR_USHORT)ncels;
    dp->mp_verts        = (MR_USHORT)nv_tot;
    dp->mp_norms        = (MR_USHORT)nn_tot;
    dp->mp_prims        = out_prims;
    dp->mp_hilites      = 4;
    dp->mp_partcel_ptr  = dpc;
    dp->mp_prim_ptr     = dpr;
    dp->mp_hilite_ptr   = dh;
    dp->mp_buff_size    = gpu_buff_size;
    dp->mp_collprim_ptr = NULL;
    dp->mp_matrix_ptr   = NULL;
    dp->mp_pad0         = NULL;
    dp->mp_pad1         = fb;

    /* Pass 2: copy/convert primitive blocks matching Pass 1 run-splitting */
    {
        const MR_ULONG* p = sp->mp_prim_ptr;
        MR_ULONG* dst = dpr;
        MR_USHORT rem = sp->mp_prims;
        while (rem > 0) {
            const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)p;
            MR_USHORT type  = hdr->mm_type;
            MR_USHORT count = hdr->mm_count;
            if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
            p++;
            size_t step = (size_t)MRPrim_type_mod_sizes[type];
            MR_USHORT k = 0;
            while (k < count) {
                MR_USHORT dst_type = classify_prim_dst_type(type, p + (size_t)k * step, tex_mode, src_tex_resolved);
                MR_USHORT run = 1;
                while ((MR_USHORT)(k + run) < count) {
                    MR_USHORT nxt = classify_prim_dst_type(type, p + (size_t)(k + run) * step, tex_mode, src_tex_resolved);
                    if (nxt != dst_type) break;
                    run++;
                }

                MR_MPRIM_HEADER* dhdr = (MR_MPRIM_HEADER*)dst;
                dhdr->mm_type  = dst_type;
                dhdr->mm_count = run;
                dst++;

                for (MR_USHORT r = 0; r < run; r++) {
                    const MR_ULONG* sp_prim = p + (size_t)(k + r) * step;
                    if (dst_type == type) {
                        size_t bytes = step * 4u;
                        memcpy(dst, sp_prim, bytes);
                        if (type == MR_MPRIMID_F3)      ((MR_MPRIM_F3*)dst)->mp_cvec.cd = 0x20;
                        else if (type == MR_MPRIMID_F4) ((MR_MPRIM_F4*)dst)->mp_cvec.cd = 0x28;
                        else if (type == MR_MPRIMID_G3) ((MR_MPRIM_G3*)dst)->mp_cvec.cd = 0x30;
                        else if (type == MR_MPRIMID_G4) ((MR_MPRIM_G4*)dst)->mp_cvec.cd = 0x38;
                        if (tex_mode == 2 && type == MR_MPRIMID_GT4) {
                            /* Remap Lady Frog eyes (img 1484 -> permanent FIXE_VRAM img 0) */
                            resolve_prim_uv_from_tex(MR_MPRIMID_GT4, dst, 0, src_tex_resolved);
                        } else if (tex_mode == 0 && !src_tex_resolved) {
                            if (type == MR_MPRIMID_FT3)      resolve_prim_uv_from_tex(type, dst, ((MR_MPRIM_FT3*)dst)->mp_image_id, 0);
                            else if (type == MR_MPRIMID_FT4) resolve_prim_uv_from_tex(type, dst, ((MR_MPRIM_FT4*)dst)->mp_image_id, 0);
                            else if (type == MR_MPRIMID_GT3) resolve_prim_uv_from_tex(type, dst, ((MR_MPRIM_GT3*)dst)->mp_image_id, 0);
                            else if (type == MR_MPRIMID_GT4) resolve_prim_uv_from_tex(type, dst, ((MR_MPRIM_GT4*)dst)->mp_image_id, 0);
                        } else if (tex_mode == 0 && src_tex_resolved && is_part_anim_prim(sp, sp_prim)) {
                            restore_anim_prim_base_uv(type, dst);
                        }
                        dst += step;
                    } else {
                        if (type == MR_MPRIMID_FT3) {
                            const MR_MPRIM_FT3* s = (const MR_MPRIM_FT3*)sp_prim;
                            MR_MPRIM_F3* d = (MR_MPRIM_F3*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2; d->mp_n0 = s->mp_n0;
                            d->mp_cvec = s->mp_cvec; d->mp_cvec.cd = 0x20;
                        } else if (type == MR_MPRIMID_FT4) {
                            const MR_MPRIM_FT4* s = (const MR_MPRIM_FT4*)sp_prim;
                            MR_MPRIM_F4* d = (MR_MPRIM_F4*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2; d->mp_p3 = s->mp_p3;
                            d->mp_n0 = s->mp_n0; d->mp_pad = 0;
                            d->mp_cvec = s->mp_cvec; d->mp_cvec.cd = 0x28;
                        } else if (type == MR_MPRIMID_GT3) {
                            const MR_MPRIM_GT3* s = (const MR_MPRIM_GT3*)sp_prim;
                            MR_MPRIM_G3* d = (MR_MPRIM_G3*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2;
                            d->mp_n0 = s->mp_n0; d->mp_n1 = s->mp_n1; d->mp_n2 = s->mp_n2;
                            d->mp_cvec = s->mp_cvec; d->mp_cvec.cd = 0x30;
                        } else if (type == MR_MPRIMID_GT4) {
                            const MR_MPRIM_GT4* s = (const MR_MPRIM_GT4*)sp_prim;
                            MR_MPRIM_G4* d = (MR_MPRIM_G4*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2; d->mp_p3 = s->mp_p3;
                            d->mp_n0 = s->mp_n0; d->mp_n1 = s->mp_n1; d->mp_n2 = s->mp_n2; d->mp_n3 = s->mp_n3;
                            if (tex_mode == 2) {
                                /* Lady Frog's signature pink skin (matches her untextured G3/G4 polygons) */
                                d->mp_cvec.r = 203; d->mp_cvec.g = 88; d->mp_cvec.b = 191;
                            } else if (rotate_turtle_ccw && s->mp_cvec.r == s->mp_cvec.g && s->mp_cvec.g == s->mp_cvec.b) {
                                /* Give Options Pond Turtle rich olive-green shell shading instead of neutral grey */
                                d->mp_cvec.r = 76; d->mp_cvec.g = 148; d->mp_cvec.b = 58;
                            } else {
                                d->mp_cvec = s->mp_cvec;
                            }
                            d->mp_cvec.cd = 0x38;
                        } else if (type == MR_MPRIMID_E3) {
                            const MR_MPRIM_E3* s = (const MR_MPRIM_E3*)sp_prim;
                            MR_MPRIM_F3* d = (MR_MPRIM_F3*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2; d->mp_n0 = s->mp_n0;
                            d->mp_cvec = s->mp_cvec; d->mp_cvec.cd = 0x20;
                        } else if (type == MR_MPRIMID_E4) {
                            const MR_MPRIM_E4* s = (const MR_MPRIM_E4*)sp_prim;
                            MR_MPRIM_F4* d = (MR_MPRIM_F4*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2; d->mp_p3 = s->mp_p3;
                            d->mp_n0 = s->mp_n0; d->mp_pad = 0;
                            d->mp_cvec = s->mp_cvec; d->mp_cvec.cd = 0x28;
                        } else if (type == MR_MPRIMID_GE3) {
                            const MR_MPRIM_GE3* s = (const MR_MPRIM_GE3*)sp_prim;
                            MR_MPRIM_G3* d = (MR_MPRIM_G3*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2;
                            d->mp_n0 = s->mp_n0; d->mp_n1 = s->mp_n1; d->mp_n2 = s->mp_n2;
                            d->mp_cvec = s->mp_cvec; d->mp_cvec.cd = 0x30;
                        } else if (type == MR_MPRIMID_GE4) {
                            const MR_MPRIM_GE4* s = (const MR_MPRIM_GE4*)sp_prim;
                            MR_MPRIM_G4* d = (MR_MPRIM_G4*)dst;
                            d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2; d->mp_p3 = s->mp_p3;
                            d->mp_n0 = s->mp_n0; d->mp_n1 = s->mp_n1; d->mp_n2 = s->mp_n2; d->mp_n3 = s->mp_n3;
                            d->mp_cvec = s->mp_cvec; d->mp_cvec.cd = 0x38;
                        }
                        dst += MRPrim_type_mod_sizes[dst_type];
                    }
                }
                k = (MR_USHORT)(k + run);
            }
            p   += (size_t)count * step;
            rem  = (MR_USHORT)(rem - count);
        }
    }
    return mof;
}

/* ============================================================================
 * Selective RGB Skin Recoloring & Planar PNG Skin Mapping
 * ============================================================================ */
static uint8_t clamp_u8(float v) {
    if (v < 0.0f) return 0;
    if (v > 255.0f) return 255;
    return (uint8_t)(v + 0.5f);
}

static int is_frog_eye_or_mouth_accent(uint8_t r, uint8_t g, uint8_t b) {
    int cmax = (r > g) ? ((r > b) ? r : b) : ((g > b) ? g : b);
    int cmin = (r < g) ? ((r < b) ? r : b) : ((g < b) ? g : b);
    int sat  = cmax - cmin;
    /* Crisp white eyes, neutral grays, and black pupils */
    if (sat <= 24 || cmax <= 42) return 1;
    /* Red tongue / dark purple mouth interior / throat accents */
    if (r > g + 22 && r > b + 22) return 1;
    if (r >= 90 && b >= 65 && g <= 65 && r > g + 25) return 1;
    return 0;
}

static int is_frog_feet_sole(uint8_t r, uint8_t g, uint8_t b) {
    /* Warm tan feet soles (verified from FROGPSX.MWD: ~(170,133,63) / (200,164,92)) */
    return (r >= 145 && g >= 115 && b >= 50 && r > g && g > b + 25) ? 1 : 0;
}

static void sample_png_uv(const uint8_t* rgba, int w, int h, float u, float v,
                          uint8_t* out_r, uint8_t* out_g, uint8_t* out_b) {
    if (!isfinite(u) || u < 0.0f) u = 0.0f; else if (u > 1.0f) u = 1.0f;
    if (!isfinite(v) || v < 0.0f) v = 0.0f; else if (v > 1.0f) v = 1.0f;
    int px = (int)(u * (float)(w - 1) + 0.5f);
    int py = (int)(v * (float)(h - 1) + 0.5f);
    if (px < 0) px = 0; else if (px >= w) px = w - 1;
    if (py < 0) py = 0; else if (py >= h) py = h - 1;
    const uint8_t* c = rgba + ((size_t)py * (size_t)w + (size_t)px) * 4u;
    *out_r = c[0];
    *out_g = c[1];
    *out_b = c[2];
}

/* On adult Frogger (16-part RES_GEN_FROG_XAR and 1-part RES_GENM_FROG_XMR), image_id 477
 * with cvec (101,101,101) is the green head/back skin texture, while image_id 483/1799
 * (203,203,203) are the white eyes + black pupils. Convert ONLY image_id 477 GT3/GT4 to
 * untextured Gouraud G3/G4 in-place (strictly smaller than original stream) so selective
 * RGB & PNG skin packs recolor Frogger's entire head and back while keeping eyes untouched.
 * Returns 1 if any primitive was converted, 0 otherwise. */
static int convert_frog_skin_tex_477_in_part(MR_PART* pt) {
    if (!pt || !pt->mp_prim_ptr || pt->mp_prims == 0) return 0;

    size_t orig_words = 0;
    int has_477 = 0;
    {
        const MR_ULONG* p = pt->mp_prim_ptr;
        MR_USHORT rem = pt->mp_prims;
        while (rem > 0) {
            const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)p;
            MR_USHORT type = hdr->mm_type, count = hdr->mm_count;
            if (count == 0 || count > rem || type > MR_MPRIMID_GE4) return 0;
            p++; orig_words++;
            size_t step = (size_t)MRPrim_type_mod_sizes[type];
            for (MR_USHORT k = 0; k < count; k++) {
                if (type == MR_MPRIMID_GT3) {
                    const MR_MPRIM_GT3* q = (const MR_MPRIM_GT3*)p;
                    if (q->mp_image_id == 477 && q->mp_cvec.r == 101 && q->mp_cvec.g == 101 && q->mp_cvec.b == 101) {
                        has_477 = 1;
                    }
                } else if (type == MR_MPRIMID_GT4) {
                    const MR_MPRIM_GT4* q = (const MR_MPRIM_GT4*)p;
                    if (q->mp_image_id == 477 && q->mp_cvec.r == 101 && q->mp_cvec.g == 101 && q->mp_cvec.b == 101) {
                        has_477 = 1;
                    }
                }
                p += step; orig_words += step;
            }
            rem = (MR_USHORT)(rem - count);
        }
    }
    if (!has_477 || orig_words == 0) return 0;

    MR_ULONG* tmp = (MR_ULONG*)calloc(orig_words + 64u, sizeof(MR_ULONG));
    if (!tmp) return 0;

    const void* old_kept[32];
    size_t      new_kept_off[32];
    MR_ULONG    new_kept_gpu_off[32];
    int         kept_cnt = 0;

    size_t out_w = 0;
    MR_ULONG gpu_buff_size = 0;
    const MR_ULONG* p = pt->mp_prim_ptr;
    MR_USHORT rem = pt->mp_prims;

    while (rem > 0) {
        const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)p;
        MR_USHORT type = hdr->mm_type, count = hdr->mm_count;
        if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
        p++;
        size_t step = (size_t)MRPrim_type_mod_sizes[type];

        if (type != MR_MPRIMID_GT3 && type != MR_MPRIMID_GT4) {
            if (out_w + 1u + (size_t)count * step > orig_words) { free(tmp); return 0; }
            MR_MPRIM_HEADER* dh = (MR_MPRIM_HEADER*)(tmp + out_w);
            dh->mm_type  = type;
            dh->mm_count = count;
            out_w++;
            memcpy(tmp + out_w, p, (size_t)count * step * 4u);
            out_w += (size_t)count * step;
            p     += (size_t)count * step;
            gpu_buff_size += (MR_ULONG)count * (MR_ULONG)MRPrim_type_gpu_sizes[type];
        } else {
            MR_USHORT k = 0;
            while (k < count) {
                int is_477 = 0;
                if (type == MR_MPRIMID_GT3) {
                    const MR_MPRIM_GT3* q = (const MR_MPRIM_GT3*)(p + (size_t)k * step);
                    is_477 = (q->mp_image_id == 477 && q->mp_cvec.r == 101 && q->mp_cvec.g == 101 && q->mp_cvec.b == 101);
                } else {
                    const MR_MPRIM_GT4* q = (const MR_MPRIM_GT4*)(p + (size_t)k * step);
                    is_477 = (q->mp_image_id == 477 && q->mp_cvec.r == 101 && q->mp_cvec.g == 101 && q->mp_cvec.b == 101);
                }
                MR_USHORT run = 1;
                while ((MR_USHORT)(k + run) < count) {
                    int nxt = 0;
                    if (type == MR_MPRIMID_GT3) {
                        const MR_MPRIM_GT3* q = (const MR_MPRIM_GT3*)(p + (size_t)(k + run) * step);
                        nxt = (q->mp_image_id == 477 && q->mp_cvec.r == 101 && q->mp_cvec.g == 101 && q->mp_cvec.b == 101);
                    } else {
                        const MR_MPRIM_GT4* q = (const MR_MPRIM_GT4*)(p + (size_t)(k + run) * step);
                        nxt = (q->mp_image_id == 477 && q->mp_cvec.r == 101 && q->mp_cvec.g == 101 && q->mp_cvec.b == 101);
                    }
                    if (nxt != is_477) break;
                    run++;
                }

                MR_USHORT dst_type = is_477
                    ? ((type == MR_MPRIMID_GT3) ? MR_MPRIMID_G3 : MR_MPRIMID_G4)
                    : type;
                size_t dstep = (size_t)MRPrim_type_mod_sizes[dst_type];
                MR_ULONG gpu_sz = (MR_ULONG)MRPrim_type_gpu_sizes[dst_type];
                if (out_w + 1u + (size_t)run * dstep > orig_words) { free(tmp); return 0; }

                MR_MPRIM_HEADER* dh = (MR_MPRIM_HEADER*)(tmp + out_w);
                dh->mm_type  = dst_type;
                dh->mm_count = run;
                out_w++;

                for (MR_USHORT r = 0; r < run; r++) {
                    const MR_ULONG* sp = p + (size_t)(k + r) * step;
                    if (!is_477) {
                        if (kept_cnt < 32) {
                            old_kept[kept_cnt]         = (const void*)sp;
                            new_kept_off[kept_cnt]     = out_w;
                            new_kept_gpu_off[kept_cnt] = gpu_buff_size;
                            kept_cnt++;
                        }
                        memcpy(tmp + out_w, sp, dstep * 4u);
                    } else if (type == MR_MPRIMID_GT3) {
                        const MR_MPRIM_GT3* s = (const MR_MPRIM_GT3*)sp;
                        MR_MPRIM_G3* d = (MR_MPRIM_G3*)(tmp + out_w);
                        d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2;
                        d->mp_n0 = s->mp_n0; d->mp_n1 = s->mp_n1; d->mp_n2 = s->mp_n2;
                        d->mp_cvec.r = 64; d->mp_cvec.g = 200; d->mp_cvec.b = 48; d->mp_cvec.cd = 0x30;
                    } else {
                        const MR_MPRIM_GT4* s = (const MR_MPRIM_GT4*)sp;
                        MR_MPRIM_G4* d = (MR_MPRIM_G4*)(tmp + out_w);
                        d->mp_p0 = s->mp_p0; d->mp_p1 = s->mp_p1; d->mp_p2 = s->mp_p2; d->mp_p3 = s->mp_p3;
                        d->mp_n0 = s->mp_n0; d->mp_n1 = s->mp_n1; d->mp_n2 = s->mp_n2; d->mp_n3 = s->mp_n3;
                        d->mp_cvec.r = 64; d->mp_cvec.g = 200; d->mp_cvec.b = 48; d->mp_cvec.cd = 0x38;
                    }
                    out_w         += dstep;
                    gpu_buff_size += gpu_sz;
                }
                k = (MR_USHORT)(k + run);
            }
            p += (size_t)count * step;
        }
        rem = (MR_USHORT)(rem - count);
    }

    memcpy(pt->mp_prim_ptr, tmp, out_w * 4u);
    if (out_w < orig_words) {
        memset(pt->mp_prim_ptr + out_w, 0, (orig_words - out_w) * 4u);
    }
    pt->mp_buff_size = gpu_buff_size;

    /* Remap both mp_mprim_ptr AND mp_poly_offset for MR_PART_ANIMATED_POLYS */
    if ((pt->mp_flags & MR_PART_ANIMATED_POLYS) && pt->mp_pad0) {
        MR_ULONG* ap_hdr = (MR_ULONG*)pt->mp_pad0;
        MR_ULONG  ap_cnt = *ap_hdr;
        MR_PART_POLY_ANIM* ap = (MR_PART_POLY_ANIM*)(ap_hdr + 1);
        int all_mapped = (ap_cnt <= 64u) ? 1 : 0;
        for (MR_ULONG a = 0; all_mapped && a < ap_cnt; a++) {
            int found = 0;
            for (int j = 0; j < kept_cnt; j++) {
                if ((const void*)ap[a].mp_mprim_ptr == old_kept[j]) {
                    ap[a].mp_mprim_ptr  = (MR_ULONG*)(pt->mp_prim_ptr + new_kept_off[j]);
                    ap[a].mp_poly_offset = new_kept_gpu_off[j];
                    found = 1;
                    break;
                }
            }
            if (!found) all_mapped = 0;
        }
        if (!all_mapped) {
            pt->mp_flags &= ~MR_PART_ANIMATED_POLYS;
            pt->mp_pad0   = NULL;
        }
    }

    free(tmp);
    return 1;
}

typedef struct {
    uint8_t primary_en, pr, pg, pb;
    uint8_t stripe_en,  sr, sg, sb;
} Tex477Recolor;

static Tex477Recolor s_preview_tex477 = { 0 };

static int decode_ps1_tex_raw_rgba(MR_USHORT img_id, uint8_t out_rgba[64 * 64 * 4], int* out_w, int* out_h) {
    if (!is_fixe_or_loaded_tex(img_id) || !out_rgba) return -1;
    const MR_TEXTURE* tx = MRTexture_list_ptr[img_id];
    int tw = (int)tx->te_w;
    int th = (int)tx->te_h;
    if (tw <= 0 || th <= 0 || tw > 64 || th > 64) return -1;

    int tp  = (tx->te_tpage_id >> 7) & 3;
    int tpx = (tx->te_tpage_id & 0x0F) * 64;
    int tpy = ((tx->te_tpage_id >> 4) & 0x01) * 256;
    int u0  = (int)tx->te_u0;
    int v0  = (int)tx->te_v0;

    uint16_t clut[256];
    memset(clut, 0, sizeof(clut));
    if (tp == 0 || tp == 1) {
        int cx = (tx->te_clut_id & 0x3F) * 16;
        int cy = (tx->te_clut_id >> 6) & 0x1FF;
        int cw = (tp == 0) ? 16 : 256;
        if (cx < 0 || cy < 0 || cx + cw > 1024 || cy >= 512) return -1;
        RECT16 cr = { (short)cx, (short)cy, (short)cw, 1 };
        StoreImage(&cr, (u_long*)clut);
    }

    int x0_hw = 0, x1_hw = 0;
    if (tp == 0)      { x0_hw = tpx + (u0 >> 2); x1_hw = tpx + ((u0 + tw - 1) >> 2); }
    else if (tp == 1) { x0_hw = tpx + (u0 >> 1); x1_hw = tpx + ((u0 + tw - 1) >> 1); }
    else if (tp == 2) { x0_hw = tpx + u0;        x1_hw = tpx + (u0 + tw - 1); }
    else return -1;

    int rw = x1_hw - x0_hw + 1;
    if (x0_hw < 0 || tpy + v0 < 0 || x0_hw + rw > 1024 || tpy + v0 + th > 512) return -1;
    if (rw <= 0 || rw > 64) return -1;

    uint16_t pix_hw[64 * 64];
    RECT16 pr = { (short)x0_hw, (short)(tpy + v0), (short)rw, (short)th };
    StoreImage(&pr, (u_long*)pix_hw);

    int non_zero = 0;
    for (int py = 0; py < th; py++) {
        for (int px = 0; px < tw; px++) {
            uint16_t c = 0;
            if (tp == 0) {
                int u = u0 + px;
                uint16_t hw = pix_hw[py * rw + ((u >> 2) - (u0 >> 2))];
                c = clut[(hw >> ((u & 3) * 4)) & 0x0F];
            } else if (tp == 1) {
                int u = u0 + px;
                uint16_t hw = pix_hw[py * rw + ((u >> 1) - (u0 >> 1))];
                c = clut[(hw >> ((u & 1) * 8)) & 0xFF];
            } else {
                c = pix_hw[py * rw + px];
            }
            if (c != 0) non_zero = 1;
            uint8_t r = (uint8_t)(((c & 0x1F) * 255 + 15) / 31);
            uint8_t g = (uint8_t)((((c >> 5) & 0x1F) * 255 + 15) / 31);
            uint8_t b = (uint8_t)((((c >> 10) & 0x1F) * 255 + 15) / 31);
            uint8_t* dst = &out_rgba[(py * tw + px) * 4];
            dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
        }
    }
    if (!non_zero) return -1;
    if (out_w) *out_w = tw;
    if (out_h) *out_h = th;
    return 0;
}

static void apply_tex477_recolor_rgba(uint8_t* rgba, int tw, int th, const Tex477Recolor* rc) {
    if (!rgba || !rc || (!rc->primary_en && !rc->stripe_en)) return;
    for (int i = 0; i < tw * th; i++) {
        uint8_t r = rgba[i * 4 + 0];
        uint8_t g = rgba[i * 4 + 1];
        uint8_t b = rgba[i * 4 + 2];
        int is_stripe_px = (r > g + 20 && r > b + 40) ? 1 : 0;
        if (is_stripe_px && rc->stripe_en) {
            rgba[i * 4 + 0] = rc->sr;
            rgba[i * 4 + 1] = rc->sg;
            rgba[i * 4 + 2] = rc->sb;
        } else if (!is_stripe_px && rc->primary_en) {
            rgba[i * 4 + 0] = rc->pr;
            rgba[i * 4 + 1] = rc->pg;
            rgba[i * 4 + 2] = rc->pb;
        }
    }
}

static int s_custom_vram_x[4] = { -1, -1, -1, -1 };
static int s_custom_vram_y[4] = { -1, -1, -1, -1 };

static int rects_overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    return (ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by) ? 1 : 0;
}

static int is_vram_rect_free(int x, int y, int w, int h, int self_frog_id) {
    for (int f = 0; f < 4; f++) {
        if (f != self_frog_id && s_custom_vram_x[f] >= 0) {
            if (rects_overlap(x, y, w, h, s_custom_vram_x[f], s_custom_vram_y[f], 64, 64)) return 0;
        }
    }
    if (MRTexture_list_ptr) {
        for (MR_USHORT i = 0; i < FROG_CUSTOM_BMP_POINTERS_COUNT; i++) {
            const MR_TEXTURE* tx = MRTexture_list_ptr[i];
            if (!tx || tx->te_w == 0 || tx->te_h == 0) continue;
            int tp  = (tx->te_tpage_id >> 7) & 3;
            int tpx = (tx->te_tpage_id & 0x0F) * 64;
            int tpy = ((tx->te_tpage_id >> 4) & 0x01) * 256;
            int u0  = (int)tx->te_u0, v0 = (int)tx->te_v0;
            int tw  = (int)tx->te_w,  th = (int)tx->te_h;
            int x0_hw = (tp == 0) ? (tpx + (u0 >> 2)) : (tp == 1) ? (tpx + (u0 >> 1)) : (tpx + u0);
            int x1_hw = (tp == 0) ? (tpx + ((u0 + tw - 1) >> 2)) : (tp == 1) ? (tpx + ((u0 + tw - 1) >> 1)) : (tpx + u0 + tw - 1);
            if (rects_overlap(x, y, w, h, x0_hw, tpy + v0, x1_hw - x0_hw + 1, th)) return 0;
            if (tp == 0 || tp == 1) {
                int cx = (tx->te_clut_id & 0x3F) * 16;
                int cy = (tx->te_clut_id >> 6) & 0x1FF;
                int cw = (tp == 0) ? 16 : 256;
                if (rects_overlap(x, y, w, h, cx, cy, cw, 1)) return 0;
            }
        }
    }
    return 1;
}

static int find_free_vram_slot(int frog_id, int tw, int th, int* out_vx, int* out_vy) {
    if (frog_id < 0 || frog_id >= 4 || tw <= 0 || th <= 0 || tw > 64 || th > 64) return -1;
    if (s_custom_vram_x[frog_id] >= 0) {
        *out_vx = s_custom_vram_x[frog_id];
        *out_vy = s_custom_vram_y[frog_id];
        return 0;
    }
    int fallback_x = -1, fallback_y = -1;
    for (int pass = 0; pass < 2; pass++) {
        int y_start = (pass == 0) ? 256 : 0;
        int y_end   = (pass == 0) ? (512 - th) : (256 - th);
        for (int y = y_start; y <= y_end; y += 16) {
            for (int x = 512; x <= 1024 - tw; x += 16) {
                if (!is_vram_rect_free(x, y, tw, th, frog_id)) continue;
                if (fallback_x < 0) { fallback_x = x; fallback_y = y; }
                uint16_t probe[64 * 64];
                RECT16 pr = { (short)x, (short)y, (short)tw, (short)th };
                StoreImage(&pr, (u_long*)probe);
                int all_zero = 1;
                for (int k = 0; k < tw * th; k++) {
                    if (probe[k] != 0) { all_zero = 0; break; }
                }
                if (all_zero) {
                    s_custom_vram_x[frog_id] = x;
                    s_custom_vram_y[frog_id] = y;
                    *out_vx = x;
                    *out_vy = y;
                    return 0;
                }
            }
        }
    }
    if (fallback_x >= 0) {
        s_custom_vram_x[frog_id] = fallback_x;
        s_custom_vram_y[frog_id] = fallback_y;
        *out_vx = fallback_x;
        *out_vy = fallback_y;
        return 0;
    }
    return -1;
}

static void recolor_tex_477_in_vram_and_mof(MR_MOF* mof, int frog_id, const Tex477Recolor* rc) {
    if (!mof || frog_id < 0 || frog_id >= 4 || !rc || (!rc->primary_en && !rc->stripe_en)) return;
    if (!is_fixe_or_loaded_tex(477)) return;

    uint8_t rgba[64 * 64 * 4];
    int tw = 0, th = 0;
    if (decode_ps1_tex_raw_rgba(477, rgba, &tw, &th) != 0) return;

    int vx = 0, vy = 0;
    if (find_free_vram_slot(frog_id, tw, th, &vx, &vy) != 0) return;

    apply_tex477_recolor_rgba(rgba, tw, th, rc);

    uint16_t vram_buf[64 * 64];
    for (int i = 0; i < tw * th; i++) {
        uint16_t r5 = (uint16_t)(rgba[i * 4 + 0] >> 3);
        uint16_t g5 = (uint16_t)(rgba[i * 4 + 1] >> 3);
        uint16_t b5 = (uint16_t)(rgba[i * 4 + 2] >> 3);
        vram_buf[i] = (uint16_t)(r5 | (g5 << 5) | (b5 << 10) | 0x8000u);
    }

    RECT16 vr = { (short)vx, (short)vy, (short)tw, (short)th };
    extern int LoadImage2(RECT16* rect, u_long* p);
    LoadImage2(&vr, (u_long*)vram_buf);

    const MR_TEXTURE* orig_tx = MRTexture_list_ptr[477];
    MR_USHORT new_tpage = (MR_USHORT)getTPage(2, 0, vx & ~0x3F, vy & ~0xFF);
    int u_base = vx & 0x3F;
    int v_base = vy & 0xFF;

    MR_PART* parts = (MR_PART*)(mof + 1);
    for (MR_ULONG pi = 0; pi < mof->mm_extra; pi++) {
        MR_PART* pt = &parts[pi];
        if (!pt->mp_prim_ptr || pt->mp_prims == 0) continue;
        MR_ULONG* p = pt->mp_prim_ptr;
        MR_USHORT rem = pt->mp_prims;
        while (rem > 0) {
            MR_MPRIM_HEADER* hdr = (MR_MPRIM_HEADER*)p;
            MR_USHORT type = hdr->mm_type, count = hdr->mm_count;
            if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
            p++;
            size_t step = (size_t)MRPrim_type_mod_sizes[type];
            for (MR_USHORT k = 0; k < count; k++) {
                if (type == MR_MPRIMID_GT3) {
                    MR_MPRIM_GT3* q = (MR_MPRIM_GT3*)p;
                    if (q->mp_image_id == 477) {
                        int du0 = (int)q->mp_u0 - (int)orig_tx->te_u0; if (du0 < 0) du0 = 0; if (du0 >= tw) du0 = tw - 1;
                        int dv0 = (int)q->mp_v0 - (int)orig_tx->te_v0; if (dv0 < 0) dv0 = 0; if (dv0 >= th) dv0 = th - 1;
                        int du1 = (int)q->mp_u1 - (int)orig_tx->te_u0; if (du1 < 0) du1 = 0; if (du1 >= tw) du1 = tw - 1;
                        int dv1 = (int)q->mp_v1 - (int)orig_tx->te_v0; if (dv1 < 0) dv1 = 0; if (dv1 >= th) dv1 = th - 1;
                        int du2 = (int)q->mp_u2 - (int)orig_tx->te_u0; if (du2 < 0) du2 = 0; if (du2 >= tw) du2 = tw - 1;
                        int dv2 = (int)q->mp_v2 - (int)orig_tx->te_v0; if (dv2 < 0) dv2 = 0; if (dv2 >= th) dv2 = th - 1;
                        q->mp_u0 = (MR_UBYTE)(u_base + du0); q->mp_v0 = (MR_UBYTE)(v_base + dv0);
                        q->mp_u1 = (MR_UBYTE)(u_base + du1); q->mp_v1 = (MR_UBYTE)(v_base + dv1);
                        q->mp_u2 = (MR_UBYTE)(u_base + du2); q->mp_v2 = (MR_UBYTE)(v_base + dv2);
                        q->mp_tpage_id = new_tpage;
                    }
                } else if (type == MR_MPRIMID_GT4) {
                    MR_MPRIM_GT4* q = (MR_MPRIM_GT4*)p;
                    if (q->mp_image_id == 477) {
                        int du0 = (int)q->mp_u0 - (int)orig_tx->te_u0; if (du0 < 0) du0 = 0; if (du0 >= tw) du0 = tw - 1;
                        int dv0 = (int)q->mp_v0 - (int)orig_tx->te_v0; if (dv0 < 0) dv0 = 0; if (dv0 >= th) dv0 = th - 1;
                        int du1 = (int)q->mp_u1 - (int)orig_tx->te_u0; if (du1 < 0) du1 = 0; if (du1 >= tw) du1 = tw - 1;
                        int dv1 = (int)q->mp_v1 - (int)orig_tx->te_v0; if (dv1 < 0) dv1 = 0; if (dv1 >= th) dv1 = th - 1;
                        int du2 = (int)q->mp_u2 - (int)orig_tx->te_u0; if (du2 < 0) du2 = 0; if (du2 >= tw) du2 = tw - 1;
                        int dv2 = (int)q->mp_v2 - (int)orig_tx->te_v0; if (dv2 < 0) dv2 = 0; if (dv2 >= th) dv2 = th - 1;
                        int du3 = (int)q->mp_u3 - (int)orig_tx->te_u0; if (du3 < 0) du3 = 0; if (du3 >= tw) du3 = tw - 1;
                        int dv3 = (int)q->mp_v3 - (int)orig_tx->te_v0; if (dv3 < 0) dv3 = 0; if (dv3 >= th) dv3 = th - 1;
                        q->mp_u0 = (MR_UBYTE)(u_base + du0); q->mp_v0 = (MR_UBYTE)(v_base + dv0);
                        q->mp_u1 = (MR_UBYTE)(u_base + du1); q->mp_v1 = (MR_UBYTE)(v_base + dv1);
                        q->mp_u2 = (MR_UBYTE)(u_base + du2); q->mp_v2 = (MR_UBYTE)(v_base + dv2);
                        q->mp_u3 = (MR_UBYTE)(u_base + du3); q->mp_v3 = (MR_UBYTE)(v_base + dv3);
                        q->mp_tpage_id = new_tpage;
                    }
                }
                p += step;
            }
            rem = (MR_USHORT)(rem - count);
        }
    }
}

/* Recolors untextured F3/F4/G3/G4 skin & feet polygons in-place; updates tex 477 for back stripe.
 * Returns 1 if prim types were converted (only for planar PNG skin packs). */
static int recolor_mof_skin(MR_MOF* mof, int frog_id,
                            uint8_t primary_en, uint8_t tr, uint8_t tg, uint8_t tb,
                            uint8_t stripe_en, uint8_t sr2, uint8_t sg2, uint8_t sb2,
                            uint8_t feet_en, uint8_t fr, uint8_t fg, uint8_t fb,
                            const uint8_t* png_rgba, int png_w, int png_h) {
    if (!mof || mof->mm_extra == 0) return 0;

    int any_converted = 0;
    /* Only convert tex 477 to untextured Gouraud for planar PNG skin packs;
     * for RGB / Back Stripe, keep tex 477 intact and recolor its texture directly! */
    if (png_rgba && png_w > 0 && png_h > 0 && (mof->mm_extra == 16 || mof->mm_extra == 1)) {
        MR_PART* ap = (MR_PART*)(mof + 1);
        for (MR_ULONG pi = 0; pi < mof->mm_extra; pi++) {
            if (convert_frog_skin_tex_477_in_part(&ap[pi])) {
                any_converted = 1;
            }
        }
    } else if ((primary_en || stripe_en) && frog_id >= 0 && frog_id < 4) {
        Tex477Recolor rc = { primary_en, tr, tg, tb, stripe_en, sr2, sg2, sb2 };
        recolor_tex_477_in_vram_and_mof(mof, frog_id, &rc);
    }

    /* Compute global X/Z bounds across parts for planar PNG skin mapping */
    float minx = 1e9f, maxx = -1e9f, minz = 1e9f, maxz = -1e9f;
    MR_PART* parts = (MR_PART*)(mof + 1);
    if (png_rgba && png_w > 0 && png_h > 0) {
        for (MR_ULONG pi = 0; pi < mof->mm_extra; pi++) {
            MR_PART* pt = &parts[pi];
            if (!pt->mp_partcel_ptr || !pt->mp_partcel_ptr[0].mp_vert_ptr) continue;
            const MR_SVEC* v = pt->mp_partcel_ptr[0].mp_vert_ptr;
            for (MR_USHORT vi = 0; vi < pt->mp_verts; vi++) {
                if ((float)v[vi].vx < minx) minx = (float)v[vi].vx;
                if ((float)v[vi].vx > maxx) maxx = (float)v[vi].vx;
                if ((float)v[vi].vz < minz) minz = (float)v[vi].vz;
                if ((float)v[vi].vz > maxz) maxz = (float)v[vi].vz;
            }
        }
    }
    float spanx = (maxx > minx + 1.0f) ? (maxx - minx) : 1.0f;
    float spanz = (maxz > minz + 1.0f) ? (maxz - minz) : 1.0f;

    for (MR_ULONG pi = 0; pi < mof->mm_extra; pi++) {
        MR_PART* pt = &parts[pi];
        if (!pt->mp_prim_ptr || pt->mp_prims == 0) continue;
        const MR_SVEC* verts = (pt->mp_partcel_ptr && pt->mp_partcel_ptr[0].mp_vert_ptr)
                               ? pt->mp_partcel_ptr[0].mp_vert_ptr : NULL;

        MR_ULONG* p = pt->mp_prim_ptr;
        MR_USHORT rem = pt->mp_prims;
        while (rem > 0) {
            MR_MPRIM_HEADER* hdr = (MR_MPRIM_HEADER*)p;
            MR_USHORT type  = hdr->mm_type;
            MR_USHORT count = hdr->mm_count;
            if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
            p++;

            /* Strictly exempt textured primitives (FT3/FT4/GT3/GT4/E3/E4/GE3/GE4) */
            if (type == MR_MPRIMID_F3 || type == MR_MPRIMID_F4 ||
                type == MR_MPRIMID_G3 || type == MR_MPRIMID_G4) {
                for (MR_USHORT k = 0; k < count; k++) {
                    MR_CVEC* cv = NULL;
                    MR_USHORT idx[4] = { 0, 0, 0, 0 };
                    int nv = 3;
                    if (type == MR_MPRIMID_F3) {
                        MR_MPRIM_F3* pr = (MR_MPRIM_F3*)p;
                        cv = &pr->mp_cvec; idx[0] = pr->mp_p0; idx[1] = pr->mp_p1; idx[2] = pr->mp_p2;
                    } else if (type == MR_MPRIMID_F4) {
                        MR_MPRIM_F4* pr = (MR_MPRIM_F4*)p;
                        cv = &pr->mp_cvec; idx[0] = pr->mp_p0; idx[1] = pr->mp_p1; idx[2] = pr->mp_p2; idx[3] = pr->mp_p3; nv = 4;
                    } else if (type == MR_MPRIMID_G3) {
                        MR_MPRIM_G3* pr = (MR_MPRIM_G3*)p;
                        cv = &pr->mp_cvec; idx[0] = pr->mp_p0; idx[1] = pr->mp_p1; idx[2] = pr->mp_p2;
                    } else {
                        MR_MPRIM_G4* pr = (MR_MPRIM_G4*)p;
                        cv = &pr->mp_cvec; idx[0] = pr->mp_p0; idx[1] = pr->mp_p1; idx[2] = pr->mp_p2; idx[3] = pr->mp_p3; nv = 4;
                    }

                    int is_feet = is_frog_feet_sole(cv->r, cv->g, cv->b);
                    if (is_feet || !is_frog_eye_or_mouth_accent(cv->r, cv->g, cv->b)) {
                        if (is_feet && !feet_en) {
                            /* Preserve original warm tan feet soles */
                        } else if (!is_feet && !primary_en && !(png_rgba && png_w > 0 && png_h > 0)) {
                            /* Primary skin left at Default when only stripe/feet is customized */
                        } else {
                            int cmax = (cv->r > cv->g) ? ((cv->r > cv->b) ? cv->r : cv->b)
                                                       : ((cv->g > cv->b) ? cv->g : cv->b);
                            float shade = (float)cmax / 192.0f;
                            if (shade < 0.42f) shade = 0.42f;
                            if (shade > 1.25f) shade = 1.25f;

                            uint8_t sr = is_feet ? fr : tr;
                            uint8_t sg = is_feet ? fg : tg;
                            uint8_t sb = is_feet ? fb : tb;
                            if (!is_feet && png_rgba && png_w > 0 && png_h > 0 && verts) {
                                float cx = 0.0f, cz = 0.0f;
                                for (int q = 0; q < nv; q++) {
                                    if (idx[q] < pt->mp_verts) {
                                        cx += (float)verts[idx[q]].vx;
                                        cz += (float)verts[idx[q]].vz;
                                    }
                                }
                                cx /= (float)nv;
                                cz /= (float)nv;
                                sample_png_uv(png_rgba, png_w, png_h,
                                              (cx - minx) / spanx, 1.0f - (cz - minz) / spanz,
                                              &sr, &sg, &sb);
                            }
                            cv->r = clamp_u8((float)sr * shade);
                            cv->g = clamp_u8((float)sg * shade);
                            cv->b = clamp_u8((float)sb * shade);
                            /* cv->cd strictly preserved */
                        }
                    }
                    p += MRPrim_type_mod_sizes[type];
                }
            } else {
                p += (size_t)count * (size_t)MRPrim_type_mod_sizes[type];
            }
            rem = (MR_USHORT)(rem - count);
        }
    }
    return any_converted;
}

static int is_frog_model_id(int model_id) {
    return ((model_id >= FROG_MODEL_CLASSIC && model_id <= FROG_MODEL_BABY_RED) ||
            model_id == FROG_MODEL_LADY_FROG) ? 1 : 0;
}

int FrogCustom_SupportsStripeColor(int model_id) {
    return is_frog_model_id(model_id);
}

/* Full multiplicative RGB tint across ALL untextured & textured polygons for non-frog models
 * (vehicles, animals, props, custom MOFs) so textures/decals/headlights stay sharp in the chosen color.
 * Preserves mp_cvec.cd strictly. */
static void tint_mof_multiplicative(MR_MOF* mof, uint8_t tr, uint8_t tg, uint8_t tb) {
    if (!mof || mof->mm_extra == 0) return;
    MR_PART* parts = (MR_PART*)(mof + 1);
    float fr = (float)tr / 255.0f;
    float fg = (float)tg / 255.0f;
    float fb = (float)tb / 255.0f;

    for (MR_ULONG pi = 0; pi < mof->mm_extra; pi++) {
        MR_PART* pt = &parts[pi];
        if (!pt->mp_prim_ptr || pt->mp_prims == 0) continue;
        MR_ULONG* p = pt->mp_prim_ptr;
        MR_USHORT rem = pt->mp_prims;
        while (rem > 0) {
            MR_MPRIM_HEADER* hdr = (MR_MPRIM_HEADER*)p;
            MR_USHORT type  = hdr->mm_type;
            MR_USHORT count = hdr->mm_count;
            if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
            p++;
            for (MR_USHORT k = 0; k < count; k++) {
                MR_CVEC* cv = NULL;
                int is_tex = 0;
                switch (type) {
                    case MR_MPRIMID_F3:  cv = &((MR_MPRIM_F3*)p)->mp_cvec;  break;
                    case MR_MPRIMID_F4:  cv = &((MR_MPRIM_F4*)p)->mp_cvec;  break;
                    case MR_MPRIMID_G3:  cv = &((MR_MPRIM_G3*)p)->mp_cvec;  break;
                    case MR_MPRIMID_G4:  cv = &((MR_MPRIM_G4*)p)->mp_cvec;  break;
                    case MR_MPRIMID_FT3: cv = &((MR_MPRIM_FT3*)p)->mp_cvec; is_tex = 1; break;
                    case MR_MPRIMID_FT4: cv = &((MR_MPRIM_FT4*)p)->mp_cvec; is_tex = 1; break;
                    case MR_MPRIMID_GT3: cv = &((MR_MPRIM_GT3*)p)->mp_cvec; is_tex = 1; break;
                    case MR_MPRIMID_GT4: cv = &((MR_MPRIM_GT4*)p)->mp_cvec; is_tex = 1; break;
                    case MR_MPRIMID_E3:  cv = &((MR_MPRIM_E3*)p)->mp_cvec;  is_tex = 1; break;
                    case MR_MPRIMID_E4:  cv = &((MR_MPRIM_E4*)p)->mp_cvec;  is_tex = 1; break;
                    case MR_MPRIMID_GE3: cv = &((MR_MPRIM_GE3*)p)->mp_cvec; is_tex = 1; break;
                    case MR_MPRIMID_GE4: cv = &((MR_MPRIM_GE4*)p)->mp_cvec; is_tex = 1; break;
                    default: break;
                }
                if (cv) {
                    if (is_tex) {
                        /* PS1 textured prims use 128 (0x80) as 1.0x neutral modulation; keep a tiny
                         * luminance floor so details stay legible even on saturated single-channel tints. */
                        float nr = (float)cv->r * (0.12f + 0.88f * fr);
                        float ng = (float)cv->g * (0.12f + 0.88f * fg);
                        float nb = (float)cv->b * (0.12f + 0.88f * fb);
                        cv->r = clamp_u8(nr);
                        cv->g = clamp_u8(ng);
                        cv->b = clamp_u8(nb);
                    } else {
                        int cmax = (cv->r > cv->g) ? ((cv->r > cv->b) ? cv->r : cv->b)
                                                   : ((cv->g > cv->b) ? cv->g : cv->b);
                        float shade = (float)cmax / 192.0f;
                        if (shade < 0.35f) shade = 0.35f;
                        if (shade > 1.25f) shade = 1.25f;
                        cv->r = clamp_u8((float)tr * shade);
                        cv->g = clamp_u8((float)tg * shade);
                        cv->b = clamp_u8((float)tb * shade);
                    }
                    /* cv->cd strictly preserved */
                }
                p += MRPrim_type_mod_sizes[type];
            }
            rem = (MR_USHORT)(rem - count);
        }
    }
}

/* ============================================================================
 * Hardened Wavefront .OBJ -> 1-Cel Flipbook MR_MOF Compiler
 * ============================================================================ */
#define OBJ_MAX_FILE_BYTES (512u * 1024u)
#define OBJ_MAX_VERTS      2048
#define OBJ_MAX_TEXCOORDS  2048
#define OBJ_MAX_FACES      1024

typedef struct { float x, y, z; } ObjVec3;
typedef struct { float u, v; }    ObjVec2;
typedef struct { int v[3]; int vt[3]; } ObjTri;

static int parse_obj_face_tok(const char* tok, int nv, int nvt, int* out_v, int* out_vt) {
    char* endp = NULL;
    long vi = strtol(tok, &endp, 10);
    if (endp == tok || vi == 0) return 0;
    if (vi < 0) vi = nv + vi + 1;
    if (vi < 1 || vi > nv) return 0;
    *out_v = (int)(vi - 1);
    *out_vt = -1;
    if (*endp == '/') {
        endp++;
        if (*endp != '/' && *endp != '\0') {
            char* end2 = NULL;
            long ti = strtol(endp, &end2, 10);
            if (end2 != endp && ti != 0) {
                if (ti < 0) ti = nvt + ti + 1;
                if (ti >= 1 && ti <= nvt) *out_vt = (int)(ti - 1);
            }
        }
    }
    return 1;
}

static MR_MOF* build_mof_from_obj(const char* obj_path, const uint8_t* png_rgba, int png_w, int png_h,
                                  const FroggerFrogCustomCfg* cfg) {
    if (!obj_path || !obj_path[0]) return NULL;
    FILE* f = fopen(obj_path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz <= 0 || (size_t)fsz > OBJ_MAX_FILE_BYTES) {
        fclose(f);
        return NULL;
    }
    char* text = (char*)malloc((size_t)fsz + 1u);
    if (!text) { fclose(f); return NULL; }
    size_t nread = fread(text, 1, (size_t)fsz, f);
    fclose(f);
    text[nread] = '\0';

    ObjVec3* verts = (ObjVec3*)malloc(OBJ_MAX_VERTS * sizeof(ObjVec3));
    ObjVec2* uvs   = (ObjVec2*)malloc(OBJ_MAX_TEXCOORDS * sizeof(ObjVec2));
    ObjTri*  tris  = (ObjTri*) malloc(OBJ_MAX_FACES * sizeof(ObjTri));
    if (!verts || !uvs || !tris) {
        free(verts); free(uvs); free(tris); free(text);
        return NULL;
    }
    int nv = 0, nvt = 0, nt = 0;

    char* cur = text;
    while (*cur) {
        char* nl = strchr(cur, '\n');
        if (nl) *nl = '\0';
        char* s = cur;
        while (*s == ' ' || *s == '\t' || *s == '\r') s++;

        if (s[0] == 'v' && (s[1] == ' ' || s[1] == '\t')) {
            if (nv < OBJ_MAX_VERTS) {
                float x = 0.0f, y = 0.0f, z = 0.0f;
                if (sscanf(s + 2, "%f %f %f", &x, &y, &z) == 3 &&
                    isfinite(x) && isfinite(y) && isfinite(z)) {
                    verts[nv].x = x;
                    verts[nv].y = y;
                    verts[nv].z = z;
                    nv++;
                }
            }
        } else if (s[0] == 'v' && s[1] == 't' && (s[2] == ' ' || s[2] == '\t')) {
            if (nvt < OBJ_MAX_TEXCOORDS) {
                float u = 0.0f, v = 0.0f;
                if (sscanf(s + 3, "%f %f", &u, &v) >= 2 && isfinite(u) && isfinite(v)) {
                    uvs[nvt].u = u;
                    uvs[nvt].v = v;
                    nvt++;
                }
            }
        } else if (s[0] == 'f' && (s[1] == ' ' || s[1] == '\t')) {
            int fvi[16], fvti[16], fc = 0;
            char* p = s + 2;
            while (*p && fc < 16) {
                while (*p == ' ' || *p == '\t' || *p == '\r') p++;
                if (!*p || *p == '#') break;
                char* start = p;
                while (*p && *p != ' ' && *p != '\t' && *p != '\r') p++;
                char saved = *p;
                *p = '\0';
                if (parse_obj_face_tok(start, nv, nvt, &fvi[fc], &fvti[fc])) fc++;
                *p = saved;
            }
            /* Fan-triangulate polygon with reversed PS1 CW winding (p0, p_{i+1}, p_i) for gte_nclip() > 0 */
            for (int k = 1; k + 1 < fc && nt < OBJ_MAX_FACES; k++) {
                tris[nt].v[0]  = fvi[0];
                tris[nt].v[1]  = fvi[k + 1];
                tris[nt].v[2]  = fvi[k];
                tris[nt].vt[0] = fvti[0];
                tris[nt].vt[1] = fvti[k + 1];
                tris[nt].vt[2] = fvti[k];
                nt++;
            }
        }
        if (!nl) break;
        cur = nl + 1;
    }
    free(text);

    if (nv < 3 || nt < 1) {
        free(verts); free(uvs); free(tris);
        return NULL;
    }

    /* Compute bounds in OBJ space, reject zero-extent degenerate meshes */
    float minx = verts[0].x, maxx = verts[0].x;
    float miny = verts[0].y, maxy = verts[0].y;
    float minz = verts[0].z, maxz = verts[0].z;
    for (int i = 1; i < nv; i++) {
        if (verts[i].x < minx) minx = verts[i].x; if (verts[i].x > maxx) maxx = verts[i].x;
        if (verts[i].y < miny) miny = verts[i].y; if (verts[i].y > maxy) maxy = verts[i].y;
        if (verts[i].z < minz) minz = verts[i].z; if (verts[i].z > maxz) maxz = verts[i].z;
    }
    float ext_x = maxx - minx, ext_y = maxy - miny, ext_z = maxz - minz;
    float max_ext = ext_x;
    if (ext_y > max_ext) max_ext = ext_y;
    if (ext_z > max_ext) max_ext = ext_z;
    if (!isfinite(max_ext) || max_ext < 1e-6f) {
        free(verts); free(uvs); free(tris);
        return NULL;
    }
    float scale = 150.0f / max_ext;
    float midx = minx + 0.5f * ext_x;
    float midz = minz + 0.5f * ext_z;

    /* Allocate standalone 1-cel flipbook MR_MOF with F3 prims + 4 canonical frog hilites + 48B tail pad */
    int nv_tot = nv + 4;
    int nn_tot = nt;
    size_t prim_bytes = sizeof(MR_MPRIM_HEADER) + (size_t)nt * sizeof(MR_MPRIM_F3);
    size_t off_part     = sizeof(MR_MOF);
    size_t off_partcel  = off_part + sizeof(MR_PART);
    size_t off_bbox     = off_partcel + sizeof(MR_PARTCEL);
    size_t off_flipbook = off_bbox + sizeof(MR_BBOX);
    size_t off_hilites  = off_flipbook + sizeof(MR_PART_FLIPBOOK) + sizeof(MR_PART_FLIPBOOK_ACTION);
    size_t off_verts    = off_hilites + 4u * sizeof(MR_HILITE);
    size_t off_norms    = off_verts + (size_t)nv_tot * sizeof(MR_SVEC);
    size_t off_prims    = off_norms + (size_t)nn_tot * sizeof(MR_SVEC);
    size_t total_len    = off_prims + prim_bytes;

    uint8_t* buf = (uint8_t*)calloc(1, total_len + 48u);
    if (!buf) {
        free(verts); free(uvs); free(tris);
        return NULL;
    }

    MR_MOF*      mof = (MR_MOF*)buf;
    MR_PART*     dp  = (MR_PART*)(buf + off_part);
    MR_PARTCEL*  dpc = (MR_PARTCEL*)(buf + off_partcel);
    MR_BBOX*     dbb = (MR_BBOX*)(buf + off_bbox);
    MR_PART_FLIPBOOK* fb = (MR_PART_FLIPBOOK*)(buf + off_flipbook);
    MR_PART_FLIPBOOK_ACTION* fa = (MR_PART_FLIPBOOK_ACTION*)(fb + 1);
    MR_HILITE*   dh  = (MR_HILITE*)(buf + off_hilites);
    MR_SVEC*     dv  = (MR_SVEC*)(buf + off_verts);
    MR_SVEC*     dn  = (MR_SVEC*)(buf + off_norms);
    MR_ULONG*    dpr = (MR_ULONG*)(buf + off_prims);

    mof->mm_id     = 0x4d4f4602u;
    mof->mm_length = (MR_ULONG)total_len;
    mof->mm_flags  = MR_MOF_OFFSETS_RESOLVED | MR_MOF_SIZES_RESOLVED | MR_MOF_FLIPBOOK;
    mof->mm_extra  = 1;

    /* 180 deg rotation around X: (x, -y, -z) (det = +1), bottom rests at Y = 0, centered X/Z */
    for (int i = 0; i < nv; i++) {
        float px =  (verts[i].x - midx) * scale;
        float py = -(verts[i].y - miny) * scale; /* PS1 -Y is UP */
        float pz = -(verts[i].z - midz) * scale;
        dv[i].vx  = (MR_SHORT)px;
        dv[i].vy  = (MR_SHORT)py;
        dv[i].vz  = (MR_SHORT)pz;
        dv[i].pad = 0;
    }
    for (int i = 0; i < 4; i++) {
        dv[nv + i] = k_canon_frog_hilites[i];
        dh[i].mh_type       = MODEL_FROG_HILITE_COLLISION;
        dh[i].mh_flags      = MR_HILITE_VERTEX;
        dh[i].mh_index      = (MR_USHORT)(nv + i);
        dh[i].mh_target_ptr = (MR_ULONG*)&dv[nv + i];
        dh[i].mh_prim_ofs   = 0;
    }
    fill_bbox_from_verts(dbb, dv, nv);

    fb->mp_flags      = 0;
    fb->mp_numactions = 1;
    fa->mp_numpartcels   = 1;
    fa->mp_partcel_index = 0;

    dpc->mp_vert_ptr = dv;
    dpc->mp_norm_ptr = dn;
    dpc->mp_bbox_ptr = dbb;
    dpc->mp_pad0     = NULL;

    dp->mp_flags        = 0;
    dp->mp_partcels     = 1;
    dp->mp_verts        = (MR_USHORT)nv_tot;
    dp->mp_norms        = (MR_USHORT)nn_tot;
    dp->mp_prims        = (MR_USHORT)nt;
    dp->mp_hilites      = 4;
    dp->mp_partcel_ptr  = dpc;
    dp->mp_prim_ptr     = dpr;
    dp->mp_hilite_ptr   = dh;
    dp->mp_buff_size    = (MR_ULONG)nt * (MR_ULONG)sizeof(POLY_F3);
    dp->mp_collprim_ptr = NULL;
    dp->mp_matrix_ptr   = NULL;
    dp->mp_pad0         = NULL;
    dp->mp_pad1         = fb;

    MR_MPRIM_HEADER* hdr = (MR_MPRIM_HEADER*)dpr;
    hdr->mm_type  = MR_MPRIMID_F3;
    hdr->mm_count = (MR_USHORT)nt;
    MR_MPRIM_F3* out_f3 = (MR_MPRIM_F3*)(hdr + 1);

    uint8_t base_r = (cfg && (cfg->rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB)) ? cfg->r : 72;
    uint8_t base_g = (cfg && (cfg->rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB)) ? cfg->g : 204;
    uint8_t base_b = (cfg && (cfg->rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB)) ? cfg->b : 64;

    for (int i = 0; i < nt; i++) {
        int i0 = tris[i].v[0], i1 = tris[i].v[1], i2 = tris[i].v[2];
        /* Outward normal in PS1 space (reversing CW back to right-handed outward) */
        float ax = (float)(dv[i2].vx - dv[i0].vx), ay = (float)(dv[i2].vy - dv[i0].vy), az = (float)(dv[i2].vz - dv[i0].vz);
        float bx = (float)(dv[i1].vx - dv[i0].vx), by = (float)(dv[i1].vy - dv[i0].vy), bz = (float)(dv[i1].vz - dv[i0].vz);
        float nx = ay * bz - az * by;
        float ny = az * bx - ax * bz;
        float nz = ax * by - ay * bx;
        float nl = sqrtf(nx * nx + ny * ny + nz * nz);
        if (nl > 1e-5f) { nx /= nl; ny /= nl; nz /= nl; }
        else { nx = 0.0f; ny = -1.0f; nz = 0.0f; }
        dn[i].vx  = (MR_SHORT)(nx * 4096.0f);
        dn[i].vy  = (MR_SHORT)(ny * 4096.0f);
        dn[i].vz  = (MR_SHORT)(nz * 4096.0f);
        dn[i].pad = 0;

        uint8_t cr = base_r, cg = base_g, cb = base_b;
        if (png_rgba && png_w > 0 && png_h > 0) {
            float u, v;
            if (tris[i].vt[0] >= 0 && tris[i].vt[1] >= 0 && tris[i].vt[2] >= 0) {
                u = (uvs[tris[i].vt[0]].u + uvs[tris[i].vt[1]].u + uvs[tris[i].vt[2]].u) * (1.0f / 3.0f);
                v = 1.0f - (uvs[tris[i].vt[0]].v + uvs[tris[i].vt[1]].v + uvs[tris[i].vt[2]].v) * (1.0f / 3.0f);
            } else {
                float cx = (verts[i0].x + verts[i1].x + verts[i2].x) * (1.0f / 3.0f);
                float cz = (verts[i0].z + verts[i1].z + verts[i2].z) * (1.0f / 3.0f);
                u = (ext_x > 1e-5f) ? ((cx - minx) / ext_x) : 0.5f;
                v = (ext_z > 1e-5f) ? ((cz - minz) / ext_z) : 0.5f;
            }
            sample_png_uv(png_rgba, png_w, png_h, u, v, &cr, &cg, &cb);
        }

        out_f3[i].mp_p0 = (MR_USHORT)i0;
        out_f3[i].mp_p1 = (MR_USHORT)i1;
        out_f3[i].mp_p2 = (MR_USHORT)i2;
        out_f3[i].mp_n0 = (MR_USHORT)i;
        out_f3[i].mp_cvec.r  = cr;
        out_f3[i].mp_cvec.g  = cg;
        out_f3[i].mp_cvec.b  = cb;
        out_f3[i].mp_cvec.cd = 0x20; /* PS1 POLY_F3 GPU code */
    }

    free(verts);
    free(uvs);
    free(tris);
    return mof;
}

/* ============================================================================
 * Pre-Validated External .MOF / .XMR Loader
 * ============================================================================ */
static MR_MOF* load_validated_external_mof(const char* mof_path) {
    if (!mof_path || !mof_path[0]) return NULL;
    FILE* f = fopen(mof_path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long fsz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fsz < (long)(sizeof(MR_MOF) + sizeof(MR_PART)) || (size_t)fsz > OBJ_MAX_FILE_BYTES) {
        fclose(f);
        return NULL;
    }
    uint8_t* raw = (uint8_t*)calloc(1, (size_t)fsz + 48u);
    if (!raw) { fclose(f); return NULL; }
    size_t nr = fread(raw, 1, (size_t)fsz, f);
    fclose(f);
    if (nr < sizeof(MR_MOF) + sizeof(MR_PART)) { free(raw); return NULL; }

    MR_MOF* m = (MR_MOF*)raw;
    if (m->mm_length < sizeof(MR_MOF) + sizeof(MR_PART) || (size_t)m->mm_length > nr) { free(raw); return NULL; }
    if (m->mm_flags & (MR_MOF_ANIMATED | MR_MOF_OFFSETS_RESOLVED | MR_MOF_ANIMATED_POLYS)) { free(raw); return NULL; }
    if (m->mm_extra == 0 || m->mm_extra > 32) { free(raw); return NULL; }
    if (sizeof(MR_MOF) + (size_t)m->mm_extra * sizeof(MR_PART) > (size_t)m->mm_length) { free(raw); return NULL; }

    /* Validate Part 0 offsets and prim stream strictly before resolving (32-bit overflow-proof) */
    size_t mlen = (size_t)m->mm_length;
    MR_PART* pt = (MR_PART*)(m + 1);
    size_t pc_off = (size_t)(uintptr_t)pt->mp_partcel_ptr;
    size_t pr_off = (size_t)(uintptr_t)pt->mp_prim_ptr;
    if (pt->mp_partcels == 0 || pt->mp_verts == 0 || pt->mp_prims == 0 ||
        pt->mp_verts > 4096 || pt->mp_norms > 4096 || pt->mp_prims > 2048) {
        free(raw); return NULL;
    }
    if (pc_off < sizeof(MR_MOF) || pc_off >= mlen || sizeof(MR_PARTCEL) > mlen - pc_off || (pc_off & 3u)) {
        free(raw); return NULL;
    }
    if (pr_off < sizeof(MR_MOF) || pr_off >= mlen || sizeof(MR_MPRIM_HEADER) > mlen - pr_off || (pr_off & 3u)) {
        free(raw); return NULL;
    }

    MR_PARTCEL* pc = (MR_PARTCEL*)(raw + pc_off);
    size_t vo = (size_t)(uintptr_t)pc->mp_vert_ptr;
    size_t no = (size_t)(uintptr_t)pc->mp_norm_ptr;
    size_t vbytes = (size_t)pt->mp_verts * sizeof(MR_SVEC);
    size_t nbytes = (size_t)pt->mp_norms * sizeof(MR_SVEC);
    if (vo < sizeof(MR_MOF) || vo >= mlen || vbytes > mlen - vo || (vo & 3u)) { free(raw); return NULL; }
    if (pt->mp_norms > 0 && (no < sizeof(MR_MOF) || no >= mlen || nbytes > mlen - no || (no & 3u))) {
        free(raw); return NULL;
    }

    /* Validate entire prim stream (overflow-proof bounds + every vertex/normal index) */
    {
        size_t pos = pr_off;
        MR_USHORT rem = pt->mp_prims;
        MR_USHORT nverts = pt->mp_verts;
        MR_USHORT nnorms = pt->mp_norms;
        while (rem > 0) {
            if (pos >= mlen || sizeof(MR_MPRIM_HEADER) > mlen - pos) { free(raw); return NULL; }
            const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)(raw + pos);
            MR_USHORT type  = hdr->mm_type;
            MR_USHORT count = hdr->mm_count;
            /* Reject line prims (LF2/LF3/HLF3/HLF4) and unknown types */
            if (count == 0 || count > rem ||
                !(type <= MR_MPRIMID_E4 || type == MR_MPRIMID_GE3 || type == MR_MPRIMID_GE4)) {
                free(raw); return NULL;
            }
            pos += sizeof(MR_MPRIM_HEADER);
            size_t step_bytes = (size_t)MRPrim_type_mod_sizes[type] * 4u;
            size_t bsz = (size_t)count * step_bytes;
            if (step_bytes == 0 || bsz > mlen - pos) { free(raw); return NULL; }

            /* Validate every vertex & normal index against [0..nverts-1] / [0..nnorms-1] */
            for (MR_USHORT k = 0; k < count; k++) {
                const uint8_t* pr = raw + pos + (size_t)k * step_bytes;
                int ok_idx = 0;
                switch (type) {
                    case MR_MPRIMID_F3: {
                        const MR_MPRIM_F3* q = (const MR_MPRIM_F3*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_n0 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_F4: {
                        const MR_MPRIM_F4* q = (const MR_MPRIM_F4*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_p3 < nverts && q->mp_n0 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_FT3: {
                        const MR_MPRIM_FT3* q = (const MR_MPRIM_FT3*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_n0 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_FT4: {
                        const MR_MPRIM_FT4* q = (const MR_MPRIM_FT4*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_p3 < nverts && q->mp_n0 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_G3: {
                        const MR_MPRIM_G3* q = (const MR_MPRIM_G3*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts &&
                                  q->mp_n0 < nnorms && q->mp_n1 < nnorms && q->mp_n2 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_G4: {
                        const MR_MPRIM_G4* q = (const MR_MPRIM_G4*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_p3 < nverts &&
                                  q->mp_n0 < nnorms && q->mp_n1 < nnorms && q->mp_n2 < nnorms && q->mp_n3 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_GT3: {
                        const MR_MPRIM_GT3* q = (const MR_MPRIM_GT3*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts &&
                                  q->mp_n0 < nnorms && q->mp_n1 < nnorms && q->mp_n2 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_GT4: {
                        const MR_MPRIM_GT4* q = (const MR_MPRIM_GT4*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_p3 < nverts &&
                                  q->mp_n0 < nnorms && q->mp_n1 < nnorms && q->mp_n2 < nnorms && q->mp_n3 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_E3: {
                        const MR_MPRIM_E3* q = (const MR_MPRIM_E3*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_n0 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_E4: {
                        const MR_MPRIM_E4* q = (const MR_MPRIM_E4*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_p3 < nverts && q->mp_n0 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_GE3: {
                        const MR_MPRIM_GE3* q = (const MR_MPRIM_GE3*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts &&
                                  q->mp_n0 < nnorms && q->mp_n1 < nnorms && q->mp_n2 < nnorms);
                        break;
                    }
                    case MR_MPRIMID_GE4: {
                        const MR_MPRIM_GE4* q = (const MR_MPRIM_GE4*)pr;
                        ok_idx = (q->mp_p0 < nverts && q->mp_p1 < nverts && q->mp_p2 < nverts && q->mp_p3 < nverts &&
                                  q->mp_n0 < nnorms && q->mp_n1 < nnorms && q->mp_n2 < nnorms && q->mp_n3 < nnorms);
                        break;
                    }
                    default: break;
                }
                if (!ok_idx) { free(raw); return NULL; }
            }
            pos += bsz;
            rem = (MR_USHORT)(rem - count);
        }
    }

    /* Clear foreign collprims/hilites/anim-polys and resolve Part 0 cel 0 pointers directly.
     * Clamp mp_partcels = 1 because only pc[0] was bounds-checked and relocated above. */
    pt->mp_flags        = 0;
    pt->mp_partcels     = 1;
    pt->mp_hilites      = 0;
    pt->mp_hilite_ptr   = NULL;
    pt->mp_collprim_ptr = NULL;
    pt->mp_matrix_ptr   = NULL;
    pt->mp_pad0         = NULL;
    pt->mp_pad1         = NULL;
    pc->mp_vert_ptr     = (MR_SVEC*)(raw + vo);
    pc->mp_norm_ptr     = (pt->mp_norms > 0) ? (MR_SVEC*)(raw + no) : NULL;
    pc->mp_bbox_ptr     = NULL;
    pt->mp_partcel_ptr  = pc;
    pt->mp_prim_ptr     = (MR_ULONG*)(raw + pr_off);

    MR_MOF* out = snapshot_standalone_flipbook_mof(m, 1, 0);
    free(raw);
    return out;
}

/* ============================================================================
 * Bonus Model Multi-Part / XAR Merger & Frog-Tile Scale Normalizer
 * ============================================================================ */
static void normalize_mof_for_frog(MR_MOF* mof, float target_max_dim) {
    if (!mof || mof->mm_extra < 1) return;
    MR_PART* pt = (MR_PART*)(mof + 1);
    if (!pt->mp_partcel_ptr || pt->mp_verts == 0 || pt->mp_partcels == 0) return;
    MR_SVEC* v0 = pt->mp_partcel_ptr[0].mp_vert_ptr;
    if (!v0) return;

    /* Preserve the 4 trailing canonical retail frog collision hilite vertices untouched! */
    MR_USHORT mesh_verts = (pt->mp_hilites == 4 && pt->mp_verts > 4)
                         ? (MR_USHORT)(pt->mp_verts - 4)
                         : pt->mp_verts;

    float min_x = 1e9f, max_x = -1e9f;
    float min_y = 1e9f, max_y = -1e9f;
    float min_z = 1e9f, max_z = -1e9f;
    for (MR_USHORT i = 0; i < mesh_verts; i++) {
        float x = (float)v0[i].vx, y = (float)v0[i].vy, z = (float)v0[i].vz;
        if (x < min_x) min_x = x; if (x > max_x) max_x = x;
        if (y < min_y) min_y = y; if (y > max_y) max_y = y;
        if (z < min_z) min_z = z; if (z > max_z) max_z = z;
    }
    float dx = max_x - min_x, dy = max_y - min_y, dz = max_z - min_z;
    float dim = dx;
    if (dy > dim) dim = dy;
    if (dz > dim) dim = dz;
    if (dim < 1.0f) return;

    float scale = 1.0f;
    if (dim > target_max_dim) {
        scale = target_max_dim / dim;
    } else if (dim < 110.0f) {
        scale = 140.0f / dim;
    }
    float cx = 0.5f * (min_x + max_x);
    float cz = 0.5f * (min_z + max_z);
    float ground_y = max_y; /* PS1 +Y is down */

    for (MR_USHORT c = 0; c < pt->mp_partcels; c++) {
        MR_SVEC* vv = pt->mp_partcel_ptr[c].mp_vert_ptr;
        if (!vv) continue;
        for (MR_USHORT i = 0; i < mesh_verts; i++) {
            float nx = ((float)vv[i].vx - cx) * scale;
            float ny = ((float)vv[i].vy - ground_y) * scale;
            float nz = ((float)vv[i].vz - cz) * scale;
            if (nx > 32000.0f) nx = 32000.0f; if (nx < -32000.0f) nx = -32000.0f;
            if (ny > 32000.0f) ny = 32000.0f; if (ny < -32000.0f) ny = -32000.0f;
            if (nz > 32000.0f) nz = 32000.0f; if (nz < -32000.0f) nz = -32000.0f;
            vv[i].vx = (MR_SHORT)nx;
            vv[i].vy = (MR_SHORT)ny;
            vv[i].vz = (MR_SHORT)nz;
        }
        if (pt->mp_partcel_ptr[c].mp_bbox_ptr) {
            fill_bbox_from_verts(pt->mp_partcel_ptr[c].mp_bbox_ptr, vv, (int)mesh_verts);
        }
    }
}

static MR_MOF* snapshot_bonus_model_mof(const void* res_addr, float max_dim) {
    if (!res_addr) return NULL;
    int is_anim = ((((const MR_MOF*)res_addr)->mm_flags & MR_MOF_ANIMATED) != 0);
    const MR_MOF* src = NULL;
    if (is_anim) {
        const MR_ANIM_HEADER* ah = (const MR_ANIM_HEADER*)res_addr;
        if (ah->ah_no_of_static_files < 1 || !ah->ah_static_files || !ah->ah_static_files[0]) return NULL;
        src = ah->ah_static_files[0];
    } else {
        src = (const MR_MOF*)res_addr;
    }
    if (!src || src->mm_extra < 1) return NULL;

    /* Fast path: single-part non-animated MOF (preserves all flipbook cels if any) */
    if (!is_anim && src->mm_extra == 1) {
        MR_MOF* out = snapshot_standalone_flipbook_mof(src, 1, 0);
        if (out) normalize_mof_for_frog(out, max_dim);
        return out;
    }

    int nparts = (int)src->mm_extra;
    if (nparts > 32) nparts = 32;
    MR_MAT mats[32];
    for (int p = 0; p < nparts; p++) {
        MR_INIT_MAT(&mats[p]);
    }
    if (is_anim) {
        MR_FRAME tmp_frame;
        memset(&tmp_frame, 0, sizeof(tmp_frame));
        MR_INIT_MAT(&tmp_frame.fr_matrix);
        MR_ANIM_ENV* env = MRAnimEnvSingleCreateWhole((MR_ANIM_HEADER*)res_addr, 0, MR_OBJ_STATIC, &tmp_frame);
        if (env) {
            MRAnimEnvSingleSetAction(env, 0);
            MRAnimEnvSingleSetCel(env, 0);
            for (int p = 0; p < nparts; p++) {
                MRAnimEnvGetPartTransform(env, &mats[p], 0, (MR_USHORT)p);
            }
            if (env->ae_extra.ae_extra_env_single && env->ae_extra.ae_extra_env_single->ae_object) {
                MRKillObject(env->ae_extra.ae_extra_env_single->ae_object);
                env->ae_extra.ae_extra_env_single->ae_object = NULL;
            }
            MRAnimKillEnv(env);
        }
    }

    const MR_PART* parts = (const MR_PART*)(src + 1);
    uint32_t total_verts = 0, total_norms = 0, total_prims = 0;
    size_t max_prim_bytes = 0;
    for (int p = 0; p < nparts; p++) {
        if (!parts[p].mp_partcel_ptr || !parts[p].mp_prim_ptr || parts[p].mp_verts == 0 || parts[p].mp_prims == 0)
            continue;
        if (!parts[p].mp_partcel_ptr[0].mp_vert_ptr)
            continue;
        total_verts += parts[p].mp_verts;
        total_norms += (parts[p].mp_norms > 0 && parts[p].mp_partcel_ptr[0].mp_norm_ptr) ? parts[p].mp_norms : 1;
        total_prims += parts[p].mp_prims;
        /* Worst-case output per prim: header + MR_MPRIM_G4 (24 bytes) */
        max_prim_bytes += (size_t)parts[p].mp_prims * (sizeof(MR_MPRIM_HEADER) + sizeof(MR_MPRIM_G4));
    }
    if (total_verts == 0 || total_prims == 0 || total_verts > 65000 || total_norms > 65000 || total_prims > 65000) {
        return NULL;
    }

    size_t off_part   = sizeof(MR_MOF);
    size_t off_pc     = off_part + sizeof(MR_PART);
    size_t off_verts  = off_pc + sizeof(MR_PARTCEL);
    size_t off_norms  = off_verts + (size_t)total_verts * sizeof(MR_SVEC);
    size_t off_prims  = off_norms + (size_t)total_norms * sizeof(MR_SVEC);
    size_t total_sz   = off_prims + max_prim_bytes + 64u;

    uint8_t* buf = (uint8_t*)calloc(1, total_sz);
    if (!buf) return NULL;

    MR_MOF*     dm  = (MR_MOF*)buf;
    MR_PART*    dp  = (MR_PART*)(buf + off_part);
    MR_PARTCEL* dpc = (MR_PARTCEL*)(buf + off_pc);
    MR_SVEC*    dv  = (MR_SVEC*)(buf + off_verts);
    MR_SVEC*    dn  = (MR_SVEC*)(buf + off_norms);
    uint8_t*    dpr = buf + off_prims;

    uint32_t v_base = 0, n_base = 0, out_prims = 0;
    size_t pr_pos = 0;

    for (int p = 0; p < nparts; p++) {
        const MR_PART* sp = &parts[p];
        if (!sp->mp_partcel_ptr || !sp->mp_prim_ptr || sp->mp_verts == 0 || sp->mp_prims == 0)
            continue;
        const MR_SVEC* sv = sp->mp_partcel_ptr[0].mp_vert_ptr;
        const MR_SVEC* sn = (sp->mp_norms > 0) ? sp->mp_partcel_ptr[0].mp_norm_ptr : NULL;
        if (!sv) continue;

        const MR_MAT* m = &mats[p];
        for (MR_USHORT i = 0; i < sp->mp_verts; i++) {
            int32_t x = sv[i].vx, y = sv[i].vy, z = sv[i].vz;
            int32_t tx = ((m->m[0][0] * x + m->m[0][1] * y + m->m[0][2] * z) >> 12) + m->t[0];
            int32_t ty = ((m->m[1][0] * x + m->m[1][1] * y + m->m[1][2] * z) >> 12) + m->t[1];
            int32_t tz = ((m->m[2][0] * x + m->m[2][1] * y + m->m[2][2] * z) >> 12) + m->t[2];
            dv[v_base + i].vx = (MR_SHORT)tx;
            dv[v_base + i].vy = (MR_SHORT)ty;
            dv[v_base + i].vz = (MR_SHORT)tz;
        }
        uint32_t pn_cnt = 1;
        if (sn) {
            pn_cnt = sp->mp_norms;
            for (MR_USHORT i = 0; i < sp->mp_norms; i++) {
                int32_t x = sn[i].vx, y = sn[i].vy, z = sn[i].vz;
                dn[n_base + i].vx = (MR_SHORT)((m->m[0][0] * x + m->m[0][1] * y + m->m[0][2] * z) >> 12);
                dn[n_base + i].vy = (MR_SHORT)((m->m[1][0] * x + m->m[1][1] * y + m->m[1][2] * z) >> 12);
                dn[n_base + i].vz = (MR_SHORT)((m->m[2][0] * x + m->m[2][1] * y + m->m[2][2] * z) >> 12);
            }
        } else {
            dn[n_base].vx = 0; dn[n_base].vy = -4096; dn[n_base].vz = 0;
        }

        const uint8_t* sp_ptr = (const uint8_t*)sp->mp_prim_ptr;
        MR_USHORT rem = sp->mp_prims;
        while (rem > 0) {
            const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)sp_ptr;
            MR_USHORT type = hdr->mm_type;
            MR_USHORT cnt  = hdr->mm_count;
            if (cnt == 0 || cnt > rem || type > MR_MPRIMID_GE4) break;
            sp_ptr += sizeof(MR_MPRIM_HEADER);
            size_t step = (size_t)MRPrim_type_mod_sizes[type] * 4u;
            if (step == 0) break;

            int is_quad = (type == MR_MPRIMID_F4 || type == MR_MPRIMID_FT4 ||
                           type == MR_MPRIMID_G4 || type == MR_MPRIMID_GT4 ||
                           type == MR_MPRIMID_E4 || type == MR_MPRIMID_GE4);
            int is_gour = (type == MR_MPRIMID_G3 || type == MR_MPRIMID_G4 ||
                           type == MR_MPRIMID_GT3 || type == MR_MPRIMID_GT4 ||
                           type == MR_MPRIMID_GE3 || type == MR_MPRIMID_GE4);
            int is_tri  = (type == MR_MPRIMID_F3 || type == MR_MPRIMID_FT3 ||
                           type == MR_MPRIMID_G3 || type == MR_MPRIMID_GT3 ||
                           type == MR_MPRIMID_E3 || type == MR_MPRIMID_GE3);

            if (is_tri || is_quad) {
                MR_MPRIM_HEADER* oh = (MR_MPRIM_HEADER*)(dpr + pr_pos);
                oh->mm_type  = (MR_USHORT)(is_quad ? (is_gour ? MR_MPRIMID_G4 : MR_MPRIMID_F4)
                                                   : (is_gour ? MR_MPRIMID_G3 : MR_MPRIMID_F3));
                oh->mm_count = cnt;
                pr_pos += sizeof(MR_MPRIM_HEADER);

                for (MR_USHORT k = 0; k < cnt; k++) {
                    const uint8_t* q = sp_ptr + (size_t)k * step;
                    MR_USHORT p0 = 0, p1 = 0, p2 = 0, p3 = 0;
                    MR_USHORT n0 = 0, n1 = 0, n2 = 0, n3 = 0;
                    MR_CVEC cvec = { 160, 160, 160, 0x20 };
                    switch (type) {
                        case MR_MPRIMID_F3: { const MR_MPRIM_F3* s = (const MR_MPRIM_F3*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; n0=s->mp_n0; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_F4: { const MR_MPRIM_F4* s = (const MR_MPRIM_F4*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; p3=s->mp_p3; n0=s->mp_n0; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_FT3:{ const MR_MPRIM_FT3* s = (const MR_MPRIM_FT3*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; n0=s->mp_n0; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_FT4:{ const MR_MPRIM_FT4* s = (const MR_MPRIM_FT4*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; p3=s->mp_p3; n0=s->mp_n0; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_G3: { const MR_MPRIM_G3* s = (const MR_MPRIM_G3*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; n0=s->mp_n0; n1=s->mp_n1; n2=s->mp_n2; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_G4: { const MR_MPRIM_G4* s = (const MR_MPRIM_G4*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; p3=s->mp_p3; n0=s->mp_n0; n1=s->mp_n1; n2=s->mp_n2; n3=s->mp_n3; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_GT3:{ const MR_MPRIM_GT3* s = (const MR_MPRIM_GT3*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; n0=s->mp_n0; n1=s->mp_n1; n2=s->mp_n2; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_GT4:{ const MR_MPRIM_GT4* s = (const MR_MPRIM_GT4*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; p3=s->mp_p3; n0=s->mp_n0; n1=s->mp_n1; n2=s->mp_n2; n3=s->mp_n3; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_E3: { const MR_MPRIM_E3* s = (const MR_MPRIM_E3*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; n0=s->mp_n0; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_E4: { const MR_MPRIM_E4* s = (const MR_MPRIM_E4*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; p3=s->mp_p3; n0=s->mp_n0; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_GE3:{ const MR_MPRIM_GE3* s = (const MR_MPRIM_GE3*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; n0=s->mp_n0; n1=s->mp_n1; n2=s->mp_n2; cvec=s->mp_cvec; break; }
                        case MR_MPRIMID_GE4:{ const MR_MPRIM_GE4* s = (const MR_MPRIM_GE4*)q; p0=s->mp_p0; p1=s->mp_p1; p2=s->mp_p2; p3=s->mp_p3; n0=s->mp_n0; n1=s->mp_n1; n2=s->mp_n2; n3=s->mp_n3; cvec=s->mp_cvec; break; }
                        default: break;
                    }
                    if (!sn) { n0 = n1 = n2 = n3 = 0; }
                    if (is_quad && is_gour) {
                        MR_MPRIM_G4* o = (MR_MPRIM_G4*)(dpr + pr_pos);
                        o->mp_p0 = (MR_USHORT)(v_base + p0); o->mp_p1 = (MR_USHORT)(v_base + p1);
                        o->mp_p2 = (MR_USHORT)(v_base + p2); o->mp_p3 = (MR_USHORT)(v_base + p3);
                        o->mp_n0 = (MR_USHORT)(n_base + n0); o->mp_n1 = (MR_USHORT)(n_base + n1);
                        o->mp_n2 = (MR_USHORT)(n_base + n2); o->mp_n3 = (MR_USHORT)(n_base + n3);
                        o->mp_cvec = cvec; o->mp_cvec.cd = 0x38;
                        pr_pos += sizeof(MR_MPRIM_G4);
                    } else if (is_quad) {
                        MR_MPRIM_F4* o = (MR_MPRIM_F4*)(dpr + pr_pos);
                        o->mp_p0 = (MR_USHORT)(v_base + p0); o->mp_p1 = (MR_USHORT)(v_base + p1);
                        o->mp_p2 = (MR_USHORT)(v_base + p2); o->mp_p3 = (MR_USHORT)(v_base + p3);
                        o->mp_n0 = (MR_USHORT)(n_base + n0); o->mp_pad = 0;
                        o->mp_cvec = cvec; o->mp_cvec.cd = 0x28;
                        pr_pos += sizeof(MR_MPRIM_F4);
                    } else if (is_gour) {
                        MR_MPRIM_G3* o = (MR_MPRIM_G3*)(dpr + pr_pos);
                        o->mp_p0 = (MR_USHORT)(v_base + p0); o->mp_p1 = (MR_USHORT)(v_base + p1);
                        o->mp_p2 = (MR_USHORT)(v_base + p2);
                        o->mp_n0 = (MR_USHORT)(n_base + n0); o->mp_n1 = (MR_USHORT)(n_base + n1);
                        o->mp_n2 = (MR_USHORT)(n_base + n2);
                        o->mp_cvec = cvec; o->mp_cvec.cd = 0x30;
                        pr_pos += sizeof(MR_MPRIM_G3);
                    } else {
                        MR_MPRIM_F3* o = (MR_MPRIM_F3*)(dpr + pr_pos);
                        o->mp_p0 = (MR_USHORT)(v_base + p0); o->mp_p1 = (MR_USHORT)(v_base + p1);
                        o->mp_p2 = (MR_USHORT)(v_base + p2);
                        o->mp_n0 = (MR_USHORT)(n_base + n0);
                        o->mp_cvec = cvec; o->mp_cvec.cd = 0x20;
                        pr_pos += sizeof(MR_MPRIM_F3);
                    }
                    out_prims++;
                }
            }
            sp_ptr += (size_t)cnt * step;
            rem = (MR_USHORT)(rem - cnt);
        }

        v_base += sp->mp_verts;
        n_base += pn_cnt;
    }

    if (out_prims == 0) { free(buf); return NULL; }
    dm->mm_id     = src->mm_id;
    dm->mm_length = (MR_ULONG)(off_prims + pr_pos);
    dm->mm_flags  = MR_MOF_OFFSETS_RESOLVED | MR_MOF_TEXTURES_RESOLVED;
    dm->mm_extra  = 1;

    dp->mp_flags       = 0;
    dp->mp_partcels    = 1;
    dp->mp_verts       = (MR_USHORT)v_base;
    dp->mp_norms       = (MR_USHORT)n_base;
    dp->mp_prims       = (MR_USHORT)out_prims;
    dp->mp_hilites     = 0;
    dp->mp_partcel_ptr = dpc;
    dp->mp_prim_ptr    = (MR_ULONG*)dpr;

    dpc->mp_vert_ptr   = dv;
    dpc->mp_norm_ptr   = dn;
    dpc->mp_bbox_ptr   = NULL;

    MR_MOF* out = snapshot_standalone_flipbook_mof(dm, 1, 0);
    free(buf);
    if (out) normalize_mof_for_frog(out, max_dim);
    return out;
}

typedef struct {
    int      model_id;
    MR_ULONG wad_res_id;
    MR_ULONG model_res_id;
    float    max_dim;
} BonusBuiltinDesc;

static const BonusBuiltinDesc k_bonus_builtins[] = {
    { FROG_MODEL_SQUIRREL, RES_THEME_FOR_WAD, RES_FOR_SQUIRREL_XMR,        200.0f },
    { FROG_MODEL_SWAN,     RES_THEME_FOR_WAD, RES_FOR_SWAN_XAR,            210.0f },
    { FROG_MODEL_OWL,      RES_THEME_FOR_WAD, RES_FOR_OWL_XAR,             200.0f },
    { FROG_MODEL_CROC,     RES_THEME_ORG_WAD, RES_ORG_CROCODILE_XAR,       220.0f },
    { FROG_MODEL_BAT,      RES_THEME_CAV_WAD, RES_CAV_BAT_XMR,             200.0f },
    { FROG_MODEL_RAT,      RES_THEME_SWP_WAD, RES_SWP_RAT_XAR,             195.0f },
    { FROG_MODEL_TRUCK,    RES_THEME_ORG_WAD, RES_ORG_TRUCK_RED_XMR,       220.0f },
    { FROG_MODEL_MOWER,       RES_THEME_SUB_WAD, RES_SUB_LAWN_MOWER_XMR,      210.0f },
    { FROG_MODEL_OIL_DRUM,    RES_THEME_SWP_WAD, RES_SWP_OIL_DRUM_XMR,        190.0f },
    { FROG_MODEL_BALLOON,     RES_THEME_SKY_WAD, RES_SKY_RUBBER_BALLOON1_XMR, 205.0f },
    { FROG_MODEL_TRUCK_GREEN, RES_THEME_ORG_WAD, RES_ORG_TRUCK_GREEN_XMR,     220.0f },
    { FROG_MODEL_LORRY,       RES_THEME_ORG_WAD, RES_ORG_LORRY_XMR,           230.0f },
    { FROG_MODEL_BULLDOZER,   RES_THEME_ORG_WAD, RES_ORG_BULL_DOZER_XMR,      220.0f },
    { FROG_MODEL_CAR_BLUE,    RES_THEME_ORG_WAD, RES_ORG_CAR_BLUE_XMR,        210.0f },
    { FROG_MODEL_CAR_PURPLE,  RES_THEME_ORG_WAD, RES_ORG_CAR_PURPLE_XMR,      210.0f },
    { FROG_MODEL_CAR_ORANGE,  RES_THEME_ORG_WAD, RES_ORG_CAR_ORANGE_XMR,      210.0f },
    { FROG_MODEL_MONKEY,      RES_THEME_JUN_WAD, RES_JUN_MONKEY_XAR,          205.0f },
    { FROG_MODEL_BOW_WOW,     RES_THEME_SUB_WAD, RES_SUB_DOG_XAR,             210.0f }
};

static void peek_bonus_model_safe(int model_id) {
    if (model_id < FROG_MODEL_SQUIRREL || model_id >= FROG_CUSTOM_NUM_BUILTINS) return;
    if (s_builtin_cache[model_id]) return;

    if (model_id == FROG_MODEL_SCORPION) {
        extern const char* FroggerWin32_GetModsDir(void);
        const char* mdir = FroggerWin32_GetModsDir();
        if (mdir && mdir[0]) {
            char path[512];
            snprintf(path, sizeof(path), "%s/museum/models/arn_scorpion.xmr", mdir);
            MR_MOF* sc = load_validated_external_mof(path);
            if (sc) {
                normalize_mof_for_frog(sc, 210.0f);
                s_builtin_cache[FROG_MODEL_SCORPION] = sc;
                s_preview_dirty = 1;
            }
        }
        return;
    }

    const BonusBuiltinDesc* d = NULL;
    int n = (int)(sizeof(k_bonus_builtins) / sizeof(k_bonus_builtins[0]));
    for (int i = 0; i < n; i++) {
        if (k_bonus_builtins[i].model_id == model_id) { d = &k_bonus_builtins[i]; break; }
    }
    if (!d) return;

    const void* already = MR_GET_RESOURCE_ADDR(d->model_res_id);
    if (already) {
        s_builtin_cache[model_id] = snapshot_bonus_model_mof(already, d->max_dim);
        s_preview_dirty = 1;
        return;
    }
    if (MR_GET_RESOURCE_ADDR(d->wad_res_id) != NULL) return;

    s_peeking_wad = 1;
    MRLoadResource(d->wad_res_id);
    MRProcessResource(d->wad_res_id);
    /* Snapshot ALL bonus models that share this WAD in one peek! */
    for (int i = 0; i < n; i++) {
        if (k_bonus_builtins[i].wad_res_id == d->wad_res_id && !s_builtin_cache[k_bonus_builtins[i].model_id]) {
            const void* addr = MR_GET_RESOURCE_ADDR(k_bonus_builtins[i].model_res_id);
            if (addr) {
                s_builtin_cache[k_bonus_builtins[i].model_id] =
                    snapshot_bonus_model_mof(addr, k_bonus_builtins[i].max_dim);
            }
        }
    }
    if (d->wad_res_id == RES_THEME_ORG_WAD && !s_builtin_cache[FROG_MODEL_LADY_FROG]) {
        FrogCustom_CacheWadModels(3);
    }
    if (MR_GET_RESOURCE_ADDR(d->wad_res_id) != NULL) {
        MRUnloadResource(d->wad_res_id);
    }
    s_peeking_wad = 0;
    s_preview_dirty = 1;
}

/* ============================================================================
 * Cross-WAD Built-In Model Template Caching & Direct --map Preloader
 * ============================================================================ */
static void cache_slot_if_empty(int slot, const MR_MOF* src, int tex_mode, int rot_turtle) {
    if (slot < 0 || slot >= FROG_CUSTOM_NUM_BUILTINS || !src) return;
    if (s_builtin_cache[slot]) return;
    s_builtin_cache[slot] = snapshot_standalone_flipbook_mof(src, tex_mode, rot_turtle);
}

void FrogCustom_CacheWadModels(int mode) {
    if (mode == 0) {
        /* GEN.WAD loaded (called at END of InitialiseModels(0) after shared partcel patching).
         * Note: RES_GEN_FROG_XAR is a 16-part articulated skeleton; assembled 1-part adult frog
         * preview templates come from GENM.WAD (mode == 1) or on-demand VRAM-safe preview peek. */
        cache_slot_if_empty(FROG_MODEL_GOLD_FROG,   (const MR_MOF*)MR_GET_RESOURCE_ADDR(RES_GEN_GOLD_FROG_XMR), 0, 0);
        cache_slot_if_empty(FROG_MODEL_BABY_GREEN,  (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_CHECKPOINT_FLIPBOOK_0], 0, 0);
        cache_slot_if_empty(FROG_MODEL_BABY_ORANGE, (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_CHECKPOINT_FLIPBOOK_1], 0, 0);
        cache_slot_if_empty(FROG_MODEL_BABY_PURPLE, (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_CHECKPOINT_FLIPBOOK_2], 0, 0);
        cache_slot_if_empty(FROG_MODEL_BABY_BLUE,   (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_CHECKPOINT_FLIPBOOK_3], 0, 0);
        cache_slot_if_empty(FROG_MODEL_BABY_RED,    (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_CHECKPOINT_FLIPBOOK_4], 0, 0);
    } else if (mode == 1) {
        /* GENM.WAD loaded (called at END of InitialiseModels(1) after shared partcel patching) */
        cache_slot_if_empty(FROG_MODEL_CLASSIC, (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_0], 0, 0);
        cache_slot_if_empty(FROG_MODEL_MP_2,    (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_1], 0, 0);
        cache_slot_if_empty(FROG_MODEL_MP_3,    (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_2], 0, 0);
        cache_slot_if_empty(FROG_MODEL_MP_4,    (const MR_MOF*)Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_3], 0, 0);
    } else if (mode == 2) {
        /* OPTIONS.WAD loaded (called BEFORE MRRotateMOF(RES_OPT_TURTLE_XMR, 0xc00) so orientation matches direct --map!) */
        const MR_MOF* turtle = (const MR_MOF*)MR_GET_RESOURCE_ADDR(RES_OPT_TURTLE_XMR);
        if (turtle) {
            cache_slot_if_empty(FROG_MODEL_TURTLE, turtle, 1, 1);
        }
    } else if (mode == 3) {
        /* ORG.WAD loaded: Retro-level Lady Frog (RES_ORG_BABY_FROG_XMR, pink G4 skin + FIXE_VRAM img 0 eyes) */
        const MR_MOF* lady = (const MR_MOF*)MR_GET_RESOURCE_ADDR(RES_ORG_BABY_FROG_XMR);
        if (lady) {
            cache_slot_if_empty(FROG_MODEL_LADY_FROG, lady, 2, 0);
        }
    }
    s_preview_dirty = 1;
}

static void peek_gen_wad_safe(void) {
    if (Game_flags & GAME_FLAG_GEN_WAD_LOADED) return;
    if (MR_GET_RESOURCE_ADDR(Theme_library[THEME_GEN].tb_full_model_wad_res_id) != NULL) return;
    MR_MOF* saved_model_mofs[MODEL_MAX_MOFS];
    memcpy(saved_model_mofs, Model_MOF_ptrs, sizeof(saved_model_mofs));
    s_peeking_wad = 1;
    MRLoadResource(Theme_library[THEME_GEN].tb_full_model_wad_res_id);
    MRProcessResource(Theme_library[THEME_GEN].tb_full_model_wad_res_id);
    InitialiseModels(0);
    FrogCustom_CacheWadModels(0);
    DeinitialiseModels(0);
    MRUnloadResource(Theme_library[THEME_GEN].tb_full_model_wad_res_id);
    s_peeking_wad = 0;
    memcpy(Model_MOF_ptrs, saved_model_mofs, sizeof(saved_model_mofs));
}

static void peek_genm_wad_safe(void) {
    if (Game_flags & GAME_FLAG_GENM_WAD_LOADED) return;
    if (MR_GET_RESOURCE_ADDR(Theme_library[THEME_GEN].tb_multi_model_wad_res_id) != NULL) return;
    s_peeking_wad = 1;
    MRLoadResource(Theme_library[THEME_GEN].tb_multi_model_wad_res_id);
    MRProcessResource(Theme_library[THEME_GEN].tb_multi_model_wad_res_id);
    cache_slot_if_empty(FROG_MODEL_CLASSIC, (const MR_MOF*)MR_GET_RESOURCE_ADDR(RES_GENM_FROG_XMR), 0, 0);
    MRUnloadResource(Theme_library[THEME_GEN].tb_multi_model_wad_res_id);
    s_peeking_wad = 0;
}

static void peek_options_wad_safe(void) {
    if (MR_GET_RESOURCE_ADDR(RES_OPT_TURTLE_XMR) != NULL) {
        FrogCustom_CacheWadModels(2);
        return;
    }
    if (MR_GET_RESOURCE_ADDR(RES_OPTIONS_WAD) != NULL) return;
    s_peeking_wad = 1;
    MRLoadResource(RES_OPTIONS_WAD);
    MRProcessResource(RES_OPTIONS_WAD);
    FrogCustom_CacheWadModels(2);
    MRUnloadResource(RES_OPTIONS_WAD);
    s_peeking_wad = 0;
}

static void peek_org_wad_safe(void) {
    if (MR_GET_RESOURCE_ADDR(RES_ORG_BABY_FROG_XMR) != NULL) {
        FrogCustom_CacheWadModels(3);
        return;
    }
    if (MR_GET_RESOURCE_ADDR(RES_THEME_ORG_WAD) != NULL) return;
    s_peeking_wad = 1;
    MRLoadResource(RES_THEME_ORG_WAD);
    MRProcessResource(RES_THEME_ORG_WAD);
    FrogCustom_CacheWadModels(3);
    MRUnloadResource(RES_THEME_ORG_WAD);
    s_peeking_wad = 0;
}

void FrogCustom_EnsureBuiltinsCachedForGame(void) {
    int need_gen = 0, need_opt = 0, need_org = 0;
    int np = (int)Game_total_players;
    if (np < 1) np = 1;
    if (np > 4) np = 4;

    for (int p = 0; p < np; p++) {
        FroggerFrogCustomCfg cfg;
        FrogCustom_SetDefaultCfg(&cfg);
        if (FroggerNet_IsActive()) FroggerNet_GetSlotAppearance(p, &cfg);
        else                       FroggerWin32_GetFrogCustomCfg(p, &cfg);
        if (cfg.mod_name[0] != '\0') continue;
        if (cfg.model_id >= FROG_MODEL_GOLD_FROG && cfg.model_id <= FROG_MODEL_BABY_RED &&
            !s_builtin_cache[cfg.model_id]) {
            need_gen = 1;
        }
        if (cfg.model_id == FROG_MODEL_TURTLE && !s_builtin_cache[FROG_MODEL_TURTLE]) {
            need_opt = 1;
        }
        if (cfg.model_id == FROG_MODEL_LADY_FROG && !s_builtin_cache[FROG_MODEL_LADY_FROG]) {
            need_org = 1;
        }
        if (cfg.model_id >= FROG_MODEL_SQUIRREL && cfg.model_id < FROG_CUSTOM_NUM_BUILTINS &&
            !s_builtin_cache[cfg.model_id]) {
            peek_bonus_model_safe((int)cfg.model_id);
        }
    }

    if (need_gen) peek_gen_wad_safe();
    if (need_opt) peek_options_wad_safe();
    if (need_org) peek_org_wad_safe();
}

/* ============================================================================
 * Per-Player Model Builder (CreateFrog Hook) & Cleanup
 * ============================================================================ */
static void free_live_slot(int slot) {
    if (slot < 0 || slot >= 4) return;
    if (s_live_mof[slot])      { free(s_live_mof[slot]);      s_live_mof[slot]      = NULL; }
    if (s_live_anim_hdr[slot]) { free(s_live_anim_hdr[slot]); s_live_anim_hdr[slot] = NULL; }
    s_live_anim_static_slot[slot] = NULL;
    s_live_model_id[slot]         = FROG_MODEL_CLASSIC;
}

void FrogCustom_ReleaseLivePlayerModels(void) {
    for (int i = 0; i < 4; i++) {
        s_custom_vram_x[i] = -1;
        s_custom_vram_y[i] = -1;
        free_live_slot(i);
    }
}

void* FrogCustom_GetPlayerModel(int frog_id, int want_high_poly, int default_skin_idx,
                                int* out_is_flipbook, int* out_is_standard_mp_frog) {
    if (frog_id < 0 || frog_id >= 4) frog_id = 0;
    if (default_skin_idx < 0 || default_skin_idx > 3) default_skin_idx = frog_id & 3;
    free_live_slot(frog_id);

    FroggerFrogCustomCfg cfg;
    FrogCustom_SetDefaultCfg(&cfg);
    if (FroggerNet_IsActive()) FroggerNet_GetSlotAppearance(frog_id, &cfg);
    else                       FroggerWin32_GetFrogCustomCfg(frog_id, &cfg);
    FrogCustom_SanitizeCfg(&cfg);

    /* Fast path: pure retail Classic Frogger (no custom RGB, no model swap, no mod) */
    if (cfg.mod_name[0] == '\0' && cfg.model_id == FROG_MODEL_CLASSIC && !cfg.rgb_enabled) {
        if (want_high_poly) {
            MR_MOF* m = Model_MOF_ptrs[default_skin_idx + MODEL_MOF_FROG_CONSTRUCTION_0];
            if (!m) m = Model_MOF_ptrs[MODEL_MOF_FROG_CONSTRUCTION_0];
            if (out_is_flipbook)         *out_is_flipbook = 0;
            if (out_is_standard_mp_frog) *out_is_standard_mp_frog = 0;
            return (void*)m;
        } else {
            MR_MOF* m = Model_MOF_ptrs[default_skin_idx + MODEL_MOF_FROG_FLIPBOOK_0];
            if (!m) m = Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_0];
            if (out_is_flipbook)         *out_is_flipbook = 1;
            if (out_is_standard_mp_frog) *out_is_standard_mp_frog = 1;
            return (void*)m;
        }
    }

    /* Resolve optional mod pack (with graceful remote fallback to RGB-tinted Classic Frogger) */
    const FrogModPackInfo* mod = NULL;
    if (cfg.mod_name[0] != '\0') {
        mod = FrogCustomGL_FindModByName(cfg.mod_name);
        if (!mod) {
            if (strcmp(s_last_fallback_mod, cfg.mod_name) != 0) {
                strncpy(s_last_fallback_mod, cfg.mod_name, sizeof(s_last_fallback_mod) - 1);
                s_last_fallback_mod[sizeof(s_last_fallback_mod) - 1] = '\0';
                printf("[FrogCustom] Mod '%s' not found locally - falling back to tinted Classic Frogger.\n",
                       cfg.mod_name);
            }
            cfg.model_id = FROG_MODEL_CLASSIC;
            cfg.mod_name[0] = '\0';
            if (!cfg.rgb_enabled) {
                cfg.rgb_enabled = 1;
                cfg.r = k_mp_frog_rgb[default_skin_idx][0];
                cfg.g = k_mp_frog_rgb[default_skin_idx][1];
                cfg.b = k_mp_frog_rgb[default_skin_idx][2];
            }
        }
    }

    /* Case A: Custom .OBJ or .MOF/.XMR mod pack */
    if (mod && (mod->has_obj || mod->has_mof)) {
        uint8_t* png_rgba = NULL;
        int pw = 0, ph = 0;
        if (mod->has_png) {
            png_rgba = FrogCustomGL_LoadPngRGBA(mod->png_path, &pw, &ph);
        }
        MR_MOF* built = NULL;
        if (mod->has_obj) {
            built = build_mof_from_obj(mod->obj_path, png_rgba, pw, ph, &cfg);
        }
        if (!built && mod->has_mof) {
            built = load_validated_external_mof(mod->mof_path);
            if (built) {
                uint8_t primary_en = (cfg.rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB) ? 1 : 0;
                if (png_rgba) recolor_mof_skin(built, frog_id, primary_en, cfg.r, cfg.g, cfg.b, 0, cfg.stripe_r, cfg.stripe_g, cfg.stripe_b, 0, cfg.feet_r, cfg.feet_g, cfg.feet_b, png_rgba, pw, ph);
                else if (primary_en) tint_mof_multiplicative(built, cfg.r, cfg.g, cfg.b);
            }
        }
        if (png_rgba) free(png_rgba);
        if (built) {
            s_live_mof[frog_id] = built;
            if (out_is_flipbook)         *out_is_flipbook = 1;
            if (out_is_standard_mp_frog) *out_is_standard_mp_frog = 0;
            return (void*)built;
        }
        /* Corrupt/invalid mod file -> fall through gracefully to Classic Frogger */
        cfg.model_id = FROG_MODEL_CLASSIC;
    }

    /* Case B: Built-in non-frog swaps (Golden Frog, Baby Frogs 1..5, Pond Turtle, Lady Frog -> animated flipbook) */
    if (!mod && cfg.model_id >= FROG_MODEL_GOLD_FROG && cfg.model_id < FROG_CUSTOM_NUM_BUILTINS) {
        const MR_MOF* tmpl = s_builtin_cache[cfg.model_id];
        if (tmpl) {
            MR_MOF* cloned = clone_resolved_mof(tmpl);
            if (cloned) {
                uint8_t primary_en = (cfg.rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB) ? 1 : 0;
                uint8_t stripe_en  = ((cfg.rgb_enabled & FROG_CUSTOM_FLAG_STRIPE_RGB) &&
                                      FrogCustom_SupportsStripeColor((int)cfg.model_id)) ? 1 : 0;
                uint8_t feet_en    = ((cfg.rgb_enabled & FROG_CUSTOM_FLAG_FEET_RGB) &&
                                      FrogCustom_SupportsStripeColor((int)cfg.model_id)) ? 1 : 0;
                if (is_frog_model_id((int)cfg.model_id)) {
                    if (primary_en || stripe_en || feet_en) {
                        recolor_mof_skin(cloned, frog_id, primary_en, cfg.r, cfg.g, cfg.b,
                                         stripe_en, cfg.stripe_r, cfg.stripe_g, cfg.stripe_b,
                                         feet_en, cfg.feet_r, cfg.feet_g, cfg.feet_b,
                                         NULL, 0, 0);
                    }
                } else if (primary_en) {
                    tint_mof_multiplicative(cloned, cfg.r, cfg.g, cfg.b);
                }
                s_live_mof[frog_id]      = cloned;
                s_live_model_id[frog_id] = (int)cfg.model_id;
                if (out_is_flipbook)         *out_is_flipbook = 1;
                if (out_is_standard_mp_frog) *out_is_standard_mp_frog = 0;
                return (void*)cloned;
            }
        }
        /* Unconditional fallback if template missing */
        cfg.model_id = FROG_MODEL_CLASSIC;
    }

    /* Case C: Classic Frogger / MP Frog 2..4 (with optional selective RGB or PNG-only skin mod) */
    uint8_t* png_rgba = NULL;
    int pw = 0, ph = 0;
    if (mod && mod->has_png) {
        png_rgba = FrogCustomGL_LoadPngRGBA(mod->png_path, &pw, &ph);
    }

    uint8_t use_r = cfg.r, use_g = cfg.g, use_b = cfg.b;
    uint8_t primary_en = (cfg.rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB) ? 1 : 0;
    uint8_t stripe_en  = (cfg.rgb_enabled & FROG_CUSTOM_FLAG_STRIPE_RGB) ? 1 : 0;
    uint8_t feet_en    = (cfg.rgb_enabled & FROG_CUSTOM_FLAG_FEET_RGB) ? 1 : 0;
    int do_recolor = (primary_en || stripe_en || feet_en || png_rgba != NULL) ? 1 : 0;
    int frog_idx = (cfg.model_id >= FROG_MODEL_MP_2 && cfg.model_id <= FROG_MODEL_MP_4) ? (int)cfg.model_id : 0;

    if (want_high_poly) {
        MR_ANIM_HEADER* base_anim = (MR_ANIM_HEADER*)Model_MOF_ptrs[MODEL_MOF_FROG_CONSTRUCTION_0];
        MR_ANIM_HEADER* src_anim  = (frog_idx > 0 && !primary_en && !png_rgba && Model_MOF_ptrs[frog_idx + MODEL_MOF_FROG_CONSTRUCTION_0])
                                    ? (MR_ANIM_HEADER*)Model_MOF_ptrs[frog_idx + MODEL_MOF_FROG_CONSTRUCTION_0]
                                    : base_anim;
        if (frog_idx > 0 && !primary_en && !png_rgba && src_anim == base_anim) {
            /* OPTIONS.WAD wasn't loaded for MP Frog 2..4 in 1P -> tint Classic 16-part with retail MP RGB */
            do_recolor = 1;
            primary_en = 1;
            use_r = k_mp_frog_rgb[frog_idx][0];
            use_g = k_mp_frog_rgb[frog_idx][1];
            use_b = k_mp_frog_rgb[frog_idx][2];
        }
        if (src_anim && src_anim->ah_static_files && src_anim->ah_static_files[0]) {
            if (!do_recolor) {
                if (png_rgba) free(png_rgba);
                if (out_is_flipbook)         *out_is_flipbook = 0;
                if (out_is_standard_mp_frog) *out_is_standard_mp_frog = 0;
                return (void*)src_anim;
            }
            MR_MOF* cloned = clone_resolved_mof(src_anim->ah_static_files[0]);
            MR_ANIM_HEADER* hdr = (MR_ANIM_HEADER*)calloc(1, sizeof(MR_ANIM_HEADER));
            if (cloned && hdr) {
                recolor_mof_skin(cloned, frog_id, primary_en, use_r, use_g, use_b,
                                 stripe_en, cfg.stripe_r, cfg.stripe_g, cfg.stripe_b,
                                 feet_en, cfg.feet_r, cfg.feet_g, cfg.feet_b,
                                 png_rgba, pw, ph);
                *hdr = *src_anim;
                hdr->ah_no_of_static_files = 1;
                s_live_mof[frog_id] = cloned;
                s_live_anim_static_slot[frog_id] = cloned;
                hdr->ah_static_files = &s_live_anim_static_slot[frog_id];
                s_live_anim_hdr[frog_id] = hdr;
                if (png_rgba) free(png_rgba);
                if (out_is_flipbook)         *out_is_flipbook = 0;
                if (out_is_standard_mp_frog) *out_is_standard_mp_frog = 0;
                return (void*)hdr;
            }
            free(cloned);
            free(hdr);
        }
    } else {
        /* MP flipbook frog (clone from FROG_FLIPBOOK_0 when recoloring primary, else FROG_FLIPBOOK_0..3) */
        int clone_idx = (primary_en || png_rgba != NULL) ? 0 : frog_idx;
        MR_MOF* src = Model_MOF_ptrs[clone_idx + MODEL_MOF_FROG_FLIPBOOK_0];
        if (!src) {
            src = Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_0];
            if (src && frog_idx > 0 && !primary_en && !png_rgba) {
                do_recolor = 1;
                primary_en = 1;
                use_r = k_mp_frog_rgb[frog_idx][0];
                use_g = k_mp_frog_rgb[frog_idx][1];
                use_b = k_mp_frog_rgb[frog_idx][2];
            }
        }
        if (src) {
            if (!do_recolor) {
                if (png_rgba) free(png_rgba);
                if (out_is_flipbook)         *out_is_flipbook = 1;
                if (out_is_standard_mp_frog) *out_is_standard_mp_frog = 1;
                return (void*)src;
            }
            MR_MOF* cloned = clone_resolved_mof(src);
            if (cloned) {
                int prims_converted = recolor_mof_skin(cloned, frog_id, primary_en, use_r, use_g, use_b,
                                                       stripe_en, cfg.stripe_r, cfg.stripe_g, cfg.stripe_b,
                                                       feet_en, cfg.feet_r, cfg.feet_g, cfg.feet_b,
                                                       png_rgba, pw, ph);
                s_live_mof[frog_id] = cloned;
                if (png_rgba) free(png_rgba);
                if (out_is_flipbook)         *out_is_flipbook = 1;
                /* If img 477 prim types were converted (GT3/GT4 -> G3/G4), disable RenderPolyPiecePop
                 * so it never walks a modified prim stream against Frog_model_pieces; PGIN_frog_pop_explosion runs instead. */
                if (out_is_standard_mp_frog) *out_is_standard_mp_frog = prims_converted ? 0 : 1;
                return (void*)cloned;
            }
        }
    }

    if (png_rgba) free(png_rgba);
    if (out_is_flipbook)         *out_is_flipbook = want_high_poly ? 0 : 1;
    if (out_is_standard_mp_frog) *out_is_standard_mp_frog = want_high_poly ? 0 : 1;
    return (void*)(want_high_poly ? Model_MOF_ptrs[MODEL_MOF_FROG_CONSTRUCTION_0]
                                  : Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_0]);
}

/* ============================================================================
 * Live Spinning 3D Preview Extraction (Isolated s_preview_mof + Real PS1 VRAM Atlas)
 * ============================================================================ */
#define FROG_PREV_ATLAS_TILES_PER_ROW 4
#define FROG_PREV_ATLAS_MAX_TILES     (FROG_PREV_ATLAS_TILES_PER_ROW * FROG_PREV_ATLAS_TILES_PER_ROW)
#define FROG_PREV_ATLAS_TILE_SZ       32
#define FROG_PREV_ATLAS_DIM           (FROG_PREV_ATLAS_TILES_PER_ROW * FROG_PREV_ATLAS_TILE_SZ) /* 128x128 */

static uint8_t   s_preview_atlas[FROG_PREV_ATLAS_DIM * FROG_PREV_ATLAS_DIM * 4];
static uint32_t  s_preview_atlas_gen = 0;
static MR_USHORT s_preview_tile_img[FROG_PREV_ATLAS_MAX_TILES];
static int       s_preview_tile_cnt  = 0;

static void reset_preview_atlas(void) {
    memset(s_preview_atlas, 255, sizeof(s_preview_atlas));
    s_preview_tile_cnt = 0;
    s_preview_atlas_gen++;
    if (s_preview_atlas_gen == 0) s_preview_atlas_gen = 1;
}

static int decode_ps1_tex_into_atlas(MR_USHORT img_id, uint8_t* atlas_rgba,
                                     MR_USHORT* tile_imgs, int* tile_cnt) {
    if (!is_fixe_or_loaded_tex(img_id) || !atlas_rgba || !tile_imgs || !tile_cnt) return -1;
    for (int i = 0; i < *tile_cnt; i++) {
        if (tile_imgs[i] == img_id) return i;
    }
    if (*tile_cnt >= FROG_PREV_ATLAS_MAX_TILES) return -1;

    const MR_TEXTURE* tx = MRTexture_list_ptr[img_id];
    int tw = (int)tx->te_w;
    int th = (int)tx->te_h;
    if (tw <= 0 || th <= 0 || tw > 64 || th > 64) return -1;

    int tp  = (tx->te_tpage_id >> 7) & 3;
    int tpx = (tx->te_tpage_id & 0x0F) * 64;
    int tpy = ((tx->te_tpage_id >> 4) & 0x01) * 256;
    int u0  = (int)tx->te_u0;
    int v0  = (int)tx->te_v0;

    uint16_t clut[256];
    memset(clut, 0, sizeof(clut));
    if (tp == 0 || tp == 1) {
        int cx = (tx->te_clut_id & 0x3F) * 16;
        int cy = (tx->te_clut_id >> 6) & 0x1FF;
        int cw = (tp == 0) ? 16 : 256;
        if (cx < 0 || cy < 0 || cx + cw > 1024 || cy >= 512) return -1;
        RECT16 cr = { (short)cx, (short)cy, (short)cw, 1 };
        StoreImage(&cr, (u_long*)clut);
    }

    int x0_hw = 0, x1_hw = 0;
    if (tp == 0)      { x0_hw = tpx + (u0 >> 2); x1_hw = tpx + ((u0 + tw - 1) >> 2); }
    else if (tp == 1) { x0_hw = tpx + (u0 >> 1); x1_hw = tpx + ((u0 + tw - 1) >> 1); }
    else if (tp == 2) { x0_hw = tpx + u0;        x1_hw = tpx + (u0 + tw - 1); }
    else return -1;

    int rw = x1_hw - x0_hw + 1;
    if (x0_hw < 0 || tpy + v0 < 0 || x0_hw + rw > 1024 || tpy + v0 + th > 512) return -1;
    if (rw <= 0 || rw > 64) return -1;

    uint16_t pix_hw[64 * 64];
    RECT16 pr = { (short)x0_hw, (short)(tpy + v0), (short)rw, (short)th };
    StoreImage(&pr, (u_long*)pix_hw);

    uint8_t src_rgba[64 * 64 * 4];
    int non_zero = 0;
    for (int py = 0; py < th; py++) {
        for (int px = 0; px < tw; px++) {
            uint16_t c = 0;
            if (tp == 0) {
                int u = u0 + px;
                uint16_t hw = pix_hw[py * rw + ((u >> 2) - (u0 >> 2))];
                c = clut[(hw >> ((u & 3) * 4)) & 0x0F];
            } else if (tp == 1) {
                int u = u0 + px;
                uint16_t hw = pix_hw[py * rw + ((u >> 1) - (u0 >> 1))];
                c = clut[(hw >> ((u & 1) * 8)) & 0xFF];
            } else {
                c = pix_hw[py * rw + px];
            }
            if (c != 0) non_zero = 1;
            uint8_t r = (uint8_t)(((c & 0x1F) * 255 + 15) / 31);
            uint8_t g = (uint8_t)((((c >> 5) & 0x1F) * 255 + 15) / 31);
            uint8_t b = (uint8_t)((((c >> 10) & 0x1F) * 255 + 15) / 31);
            uint8_t* dst = &src_rgba[(py * tw + px) * 4];
            dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
        }
    }
    if (!non_zero) return -1;

    if (img_id == 477 && atlas_rgba == s_preview_atlas) {
        apply_tex477_recolor_rgba(src_rgba, tw, th, &s_preview_tex477);
    }

    int slot = (*tile_cnt)++;
    tile_imgs[slot] = img_id;
    int tx_off = (slot % FROG_PREV_ATLAS_TILES_PER_ROW) * FROG_PREV_ATLAS_TILE_SZ;
    int ty_off = (slot / FROG_PREV_ATLAS_TILES_PER_ROW) * FROG_PREV_ATLAS_TILE_SZ;
    for (int y = 0; y < FROG_PREV_ATLAS_TILE_SZ; y++) {
        int sy = (y * th) / FROG_PREV_ATLAS_TILE_SZ;
        if (sy >= th) sy = th - 1;
        for (int x = 0; x < FROG_PREV_ATLAS_TILE_SZ; x++) {
            int sx = (x * tw) / FROG_PREV_ATLAS_TILE_SZ;
            if (sx >= tw) sx = tw - 1;
            const uint8_t* sp = &src_rgba[(sy * tw + sx) * 4];
            uint8_t* dp = &atlas_rgba[((ty_off + y) * FROG_PREV_ATLAS_DIM + (tx_off + x)) * 4];
            dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
        }
    }
    return slot;
}

static int decode_ps1_tex_to_atlas(MR_USHORT img_id) {
    return decode_ps1_tex_into_atlas(img_id, s_preview_atlas, s_preview_tile_img, &s_preview_tile_cnt);
}

static void map_tile_uv(int slot, float nu, float nv, float out_uv[2]) {
    if (nu < 0.0f) nu = 0.0f; else if (nu > 1.0f) nu = 1.0f;
    if (nv < 0.0f) nv = 0.0f; else if (nv > 1.0f) nv = 1.0f;
    /* Half-texel inset keeps GL_LINEAR strictly inside this 32x32 tile with zero neighbor bleed */
    const float inset = 0.5f / (float)FROG_PREV_ATLAS_TILE_SZ;
    float lu = inset + nu * (1.0f - 2.0f * inset);
    float lv = inset + nv * (1.0f - 2.0f * inset);
    float tx_off = (float)(slot % FROG_PREV_ATLAS_TILES_PER_ROW) / (float)FROG_PREV_ATLAS_TILES_PER_ROW;
    float ty_off = (float)(slot / FROG_PREV_ATLAS_TILES_PER_ROW) / (float)FROG_PREV_ATLAS_TILES_PER_ROW;
    out_uv[0] = tx_off + lu / (float)FROG_PREV_ATLAS_TILES_PER_ROW;
    out_uv[1] = ty_off + lv / (float)FROG_PREV_ATLAS_TILES_PER_ROW;
}

static void norm_mof_uv(int raw_u, int raw_v, MR_USHORT img_id, int tex_resolved, float* out_nu, float* out_nv) {
    if (tex_resolved && is_fixe_or_loaded_tex(img_id)) {
        const MR_TEXTURE* tx = MRTexture_list_ptr[img_id];
        float fw = (tx->te_w > 0) ? (float)tx->te_w : 1.0f;
        float fh = (tx->te_h > 0) ? (float)tx->te_h : 1.0f;
        *out_nu = ((float)raw_u - (float)tx->te_u0) / fw;
        *out_nv = ((float)raw_v - (float)tx->te_v0) / fh;
    } else {
        *out_nu = (float)raw_u / 255.0f;
        *out_nv = (float)raw_v / 255.0f;
    }
}

void FrogCustom_MarkPreviewDirty(void) {
    s_preview_dirty = 1;
}

static void push_preview_tri(const MR_SVEC* v0, const MR_SVEC* v1, const MR_SVEC* v2,
                             const MR_CVEC* cv, int is_textured, MR_USHORT image_id,
                             int tile_slot, const float uv0[2], const float uv1[2], const float uv2[2],
                             int modulate_tex) {
    if (s_preview_tri_count >= FROG_PREVIEW_MAX_TRIS) return;
    FrogPreviewTri* t = &s_preview_tris[s_preview_tri_count++];
    /* Convert PS1 -Y up to OpenGL +Y up */
    t->p0[0] =  (float)v0->vx; t->p0[1] = -(float)v0->vy; t->p0[2] =  (float)v0->vz;
    t->p1[0] =  (float)v1->vx; t->p1[1] = -(float)v1->vy; t->p1[2] =  (float)v1->vz;
    t->p2[0] =  (float)v2->vx; t->p2[1] = -(float)v2->vy; t->p2[2] =  (float)v2->vz;

    float ax = t->p1[0] - t->p0[0], ay = t->p1[1] - t->p0[1], az = t->p1[2] - t->p0[2];
    float bx = t->p2[0] - t->p0[0], by = t->p2[1] - t->p0[1], bz = t->p2[2] - t->p0[2];
    float nx = ay * bz - az * by;
    float ny = az * bx - ax * bz;
    float nz = ax * by - ay * bx;
    float nl = sqrtf(nx * nx + ny * ny + nz * nz);
    if (nl > 1e-5f) { nx /= nl; ny /= nl; nz /= nl; }
    else { nx = 0.0f; ny = 1.0f; nz = 0.0f; }
    t->n[0] = nx; t->n[1] = ny; t->n[2] = nz;

    if (is_textured && tile_slot >= 0 && uv0 && uv1 && uv2) {
        t->uv0[0] = uv0[0]; t->uv0[1] = uv0[1];
        t->uv1[0] = uv1[0]; t->uv1[1] = uv1[1];
        t->uv2[0] = uv2[0]; t->uv2[1] = uv2[1];
        t->textured = 1.0f;
        if (modulate_tex) {
            float mr = (float)cv->r / 128.0f;
            float mg = (float)cv->g / 128.0f;
            float mb = (float)cv->b / 128.0f;
            if (mr > 1.35f) mr = 1.35f;
            if (mg > 1.35f) mg = 1.35f;
            if (mb > 1.35f) mb = 1.35f;
            t->r = mr; t->g = mg; t->b = mb;
        } else {
            /* Neutral white multiplier lets the decoded PS1 VRAM texture (sclera + dark pupils,
             * golden shimmer, frog back markings) shine brightly and clearly. */
            t->r = 1.0f; t->g = 1.0f; t->b = 1.0f;
        }
    } else if (is_textured) {
        t->uv0[0] = t->uv0[1] = t->uv1[0] = t->uv1[1] = t->uv2[0] = t->uv2[1] = 0.0f;
        t->textured = 0.0f;
        /* Fallback retail texture colors if VRAM tile is unavailable */
        if (cv->r >= 190 && cv->g >= 190 && cv->b >= 190) {
            t->r = 0.96f; t->g = 0.97f; t->b = 0.98f;
        } else if (image_id == 1436) {
            t->r = 0.93f; t->g = 0.77f; t->b = 0.16f;
        } else if (image_id == 477) {
            t->r = 0.25f; t->g = 0.78f; t->b = 0.19f;
        } else if (image_id == 62) {
            t->r = (float)k_mp_frog_rgb[1][0] / 255.0f;
            t->g = (float)k_mp_frog_rgb[1][1] / 255.0f;
            t->b = (float)k_mp_frog_rgb[1][2] / 255.0f;
        } else if (image_id == 63) {
            t->r = (float)k_mp_frog_rgb[2][0] / 255.0f;
            t->g = (float)k_mp_frog_rgb[2][1] / 255.0f;
            t->b = (float)k_mp_frog_rgb[2][2] / 255.0f;
        } else if (image_id == 61) {
            t->r = (float)k_mp_frog_rgb[3][0] / 255.0f;
            t->g = (float)k_mp_frog_rgb[3][1] / 255.0f;
            t->b = (float)k_mp_frog_rgb[3][2] / 255.0f;
        } else {
            t->r = (float)cv->r / 255.0f;
            t->g = (float)cv->g / 255.0f;
            t->b = (float)cv->b / 255.0f;
        }
    } else {
        t->uv0[0] = t->uv0[1] = t->uv1[0] = t->uv1[1] = t->uv2[0] = t->uv2[1] = 0.0f;
        t->textured = 0.0f;
        t->r = (float)cv->r / 255.0f;
        t->g = (float)cv->g / 255.0f;
        t->b = (float)cv->b / 255.0f;
    }
}

static void extract_mof_preview_tris(const MR_MOF* mof, int modulate_tex) {
    s_preview_tri_count = 0;
    reset_preview_atlas();
    if (!mof || mof->mm_extra == 0) return;

    int tex_resolved = (mof->mm_flags & MR_MOF_TEXTURES_RESOLVED) ? 1 : 0;
    const MR_PART* parts = (const MR_PART*)(mof + 1);
    /* For 1-part flipbooks (best clean assembled rest pose for preview) or multi-part MOFs */
    for (MR_ULONG pi = 0; pi < mof->mm_extra; pi++) {
        const MR_PART* pt = &parts[pi];
        if (!pt->mp_partcel_ptr || !pt->mp_partcel_ptr[0].mp_vert_ptr || !pt->mp_prim_ptr) continue;
        const MR_SVEC* verts = pt->mp_partcel_ptr[0].mp_vert_ptr;
        const MR_ULONG* p = pt->mp_prim_ptr;
        MR_USHORT rem = pt->mp_prims;
        while (rem > 0) {
            const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)p;
            MR_USHORT type  = hdr->mm_type;
            MR_USHORT count = hdr->mm_count;
            if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
            p++;
            for (MR_USHORT k = 0; k < count; k++) {
                MR_USHORT p0 = 0, p1 = 0, p2 = 0, p3 = 0, img_id = 0xFFFFu;
                int is_quad = 0, is_tex = 0, has_uv = 0;
                int ru0 = 0, rv0 = 0, ru1 = 0, rv1 = 0, ru2 = 0, rv2 = 0, ru3 = 0, rv3 = 0;
                const MR_CVEC* cv = NULL;
                switch (type) {
                    case MR_MPRIMID_F3:  { const MR_MPRIM_F3*  q = (const MR_MPRIM_F3*)p;  p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; cv=&q->mp_cvec; break; }
                    case MR_MPRIMID_F4:  { const MR_MPRIM_F4*  q = (const MR_MPRIM_F4*)p;  p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; p3=q->mp_p3; cv=&q->mp_cvec; is_quad=1; break; }
                    case MR_MPRIMID_G3:  { const MR_MPRIM_G3*  q = (const MR_MPRIM_G3*)p;  p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; cv=&q->mp_cvec; break; }
                    case MR_MPRIMID_G4:  { const MR_MPRIM_G4*  q = (const MR_MPRIM_G4*)p;  p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; p3=q->mp_p3; cv=&q->mp_cvec; is_quad=1; break; }
                    case MR_MPRIMID_FT3: { const MR_MPRIM_FT3* q = (const MR_MPRIM_FT3*)p; p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; cv=&q->mp_cvec; img_id=q->mp_image_id; ru0=q->mp_u0; rv0=q->mp_v0; ru1=q->mp_u1; rv1=q->mp_v1; ru2=q->mp_u2; rv2=q->mp_v2; is_tex=1; has_uv=1; break; }
                    case MR_MPRIMID_FT4: { const MR_MPRIM_FT4* q = (const MR_MPRIM_FT4*)p; p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; p3=q->mp_p3; cv=&q->mp_cvec; img_id=q->mp_image_id; ru0=q->mp_u0; rv0=q->mp_v0; ru1=q->mp_u1; rv1=q->mp_v1; ru2=q->mp_u2; rv2=q->mp_v2; ru3=q->mp_u3; rv3=q->mp_v3; is_quad=1; is_tex=1; has_uv=1; break; }
                    case MR_MPRIMID_GT3: { const MR_MPRIM_GT3* q = (const MR_MPRIM_GT3*)p; p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; cv=&q->mp_cvec; img_id=q->mp_image_id; ru0=q->mp_u0; rv0=q->mp_v0; ru1=q->mp_u1; rv1=q->mp_v1; ru2=q->mp_u2; rv2=q->mp_v2; is_tex=1; has_uv=1; break; }
                    case MR_MPRIMID_GT4: { const MR_MPRIM_GT4* q = (const MR_MPRIM_GT4*)p; p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; p3=q->mp_p3; cv=&q->mp_cvec; img_id=q->mp_image_id; ru0=q->mp_u0; rv0=q->mp_v0; ru1=q->mp_u1; rv1=q->mp_v1; ru2=q->mp_u2; rv2=q->mp_v2; ru3=q->mp_u3; rv3=q->mp_v3; is_quad=1; is_tex=1; has_uv=1; break; }
                    case MR_MPRIMID_E3:  { const MR_MPRIM_E3*  q = (const MR_MPRIM_E3*)p;  p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; cv=&q->mp_cvec; is_tex=1; break; }
                    case MR_MPRIMID_E4:  { const MR_MPRIM_E4*  q = (const MR_MPRIM_E4*)p;  p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; p3=q->mp_p3; cv=&q->mp_cvec; is_quad=1; is_tex=1; break; }
                    case MR_MPRIMID_GE3: { const MR_MPRIM_GE3* q = (const MR_MPRIM_GE3*)p; p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; cv=&q->mp_cvec; is_tex=1; break; }
                    case MR_MPRIMID_GE4: { const MR_MPRIM_GE4* q = (const MR_MPRIM_GE4*)p; p0=q->mp_p0; p1=q->mp_p1; p2=q->mp_p2; p3=q->mp_p3; cv=&q->mp_cvec; is_quad=1; is_tex=1; break; }
                    default: break;
                }
                if (cv && p0 < pt->mp_verts && p1 < pt->mp_verts && p2 < pt->mp_verts) {
                    int tile_slot = -1;
                    float uv0[2] = {0, 0}, uv1[2] = {0, 0}, uv2[2] = {0, 0}, uv3[2] = {0, 0};
                    if (is_tex && has_uv && img_id != 0xFFFFu) {
                        tile_slot = decode_ps1_tex_to_atlas(img_id);
                        if (tile_slot >= 0) {
                            float nu, nv;
                            norm_mof_uv(ru0, rv0, img_id, tex_resolved, &nu, &nv); map_tile_uv(tile_slot, nu, nv, uv0);
                            norm_mof_uv(ru1, rv1, img_id, tex_resolved, &nu, &nv); map_tile_uv(tile_slot, nu, nv, uv1);
                            norm_mof_uv(ru2, rv2, img_id, tex_resolved, &nu, &nv); map_tile_uv(tile_slot, nu, nv, uv2);
                            if (is_quad) {
                                norm_mof_uv(ru3, rv3, img_id, tex_resolved, &nu, &nv); map_tile_uv(tile_slot, nu, nv, uv3);
                            }
                        }
                    }
                    if (is_quad && p3 < pt->mp_verts) {
                        /* Verified from src/api/MR_P_GT4.C + MR_MESH.C: p0..p3 pair 1:1 with uv0..uv3,
                         * and POLY_GT4 gets (p0, p1, p3, p2), so tris are (p0, p1, p3) & (p1, p2, p3). */
                        push_preview_tri(&verts[p0], &verts[p1], &verts[p3], cv, is_tex, img_id, tile_slot, uv0, uv1, uv3, modulate_tex);
                        push_preview_tri(&verts[p1], &verts[p2], &verts[p3], cv, is_tex, img_id, tile_slot, uv1, uv2, uv3, modulate_tex);
                    } else {
                        push_preview_tri(&verts[p0], &verts[p1], &verts[p2], cv, is_tex, img_id, tile_slot, uv0, uv1, uv2, modulate_tex);
                    }
                }
                p += MRPrim_type_mod_sizes[type];
            }
            rem = (MR_USHORT)(rem - count);
        }
    }

    /* Normalize preview geometry cleanly to a 150-unit centered turntable sphere */
    if (s_preview_tri_count > 0) {
        float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f, minz = 1e9f, maxz = -1e9f;
        for (int i = 0; i < s_preview_tri_count; i++) {
            const float* pts[3] = { s_preview_tris[i].p0, s_preview_tris[i].p1, s_preview_tris[i].p2 };
            for (int q = 0; q < 3; q++) {
                if (pts[q][0] < minx) minx = pts[q][0]; if (pts[q][0] > maxx) maxx = pts[q][0];
                if (pts[q][1] < miny) miny = pts[q][1]; if (pts[q][1] > maxy) maxy = pts[q][1];
                if (pts[q][2] < minz) minz = pts[q][2]; if (pts[q][2] > maxz) maxz = pts[q][2];
            }
        }
        float cx = 0.5f * (minx + maxx), cy = 0.5f * (miny + maxy), cz = 0.5f * (minz + maxz);
        float ext = maxx - minx;
        if (maxy - miny > ext) ext = maxy - miny;
        if (maxz - minz > ext) ext = maxz - minz;
        float sc = (ext > 1.0f) ? (165.0f / ext) : 1.0f;
        for (int i = 0; i < s_preview_tri_count; i++) {
            float* pts[3] = { s_preview_tris[i].p0, s_preview_tris[i].p1, s_preview_tris[i].p2 };
            for (int q = 0; q < 3; q++) {
                pts[q][0] = (pts[q][0] - cx) * sc;
                pts[q][1] = (pts[q][1] - cy) * sc;
                pts[q][2] = (pts[q][2] - cz) * sc;
            }
        }
    }
}

static void rebuild_preview_mesh(const FroggerFrogCustomCfg* in_cfg) {
    if (s_preview_mof) { free(s_preview_mof); s_preview_mof = NULL; }
    s_preview_tri_count = 0;

    FroggerFrogCustomCfg cfg = *in_cfg;
    FrogCustom_SanitizeCfg(&cfg);

    const FrogModPackInfo* mod = (cfg.mod_name[0] != '\0') ? FrogCustomGL_FindModByName(cfg.mod_name) : NULL;
    uint8_t* png_rgba = NULL;
    int pw = 0, ph = 0;
    if (mod && mod->has_png) {
        png_rgba = FrogCustomGL_LoadPngRGBA(mod->png_path, &pw, &ph);
    }

    uint8_t primary_en = (cfg.rgb_enabled & FROG_CUSTOM_FLAG_PRIMARY_RGB) ? 1 : 0;
    uint8_t stripe_en  = ((cfg.rgb_enabled & FROG_CUSTOM_FLAG_STRIPE_RGB) &&
                          FrogCustom_SupportsStripeColor((int)cfg.model_id)) ? 1 : 0;
    uint8_t feet_en    = ((cfg.rgb_enabled & FROG_CUSTOM_FLAG_FEET_RGB) &&
                          FrogCustom_SupportsStripeColor((int)cfg.model_id)) ? 1 : 0;
    memset(&s_preview_tex477, 0, sizeof(s_preview_tex477));

    MR_MOF* built = NULL;
    if (mod && mod->has_obj) {
        built = build_mof_from_obj(mod->obj_path, png_rgba, pw, ph, &cfg);
    } else if (mod && mod->has_mof) {
        built = load_validated_external_mof(mod->mof_path);
        if (built) {
            if (png_rgba) recolor_mof_skin(built, -1, primary_en, cfg.r, cfg.g, cfg.b, 0, cfg.stripe_r, cfg.stripe_g, cfg.stripe_b, 0, cfg.feet_r, cfg.feet_g, cfg.feet_b, png_rgba, pw, ph);
            else if (primary_en) tint_mof_multiplicative(built, cfg.r, cfg.g, cfg.b);
        }
    } else {
        /* Prefer standalone 1-part assembled flipbook for crisp whole-frog turntable preview!
         * All WAD peeks run under s_peeking_wad = 1 so VLO VRAM (e.g. im_babyfrog* HUD sprites)
         * and Map_mof_ptrs are NEVER modified or clobbered. */
        int mid = (int)cfg.model_id;
        if (!s_builtin_cache[FROG_MODEL_CLASSIC] && !Game_running) {
            peek_genm_wad_safe();
        }
        if (mid >= FROG_MODEL_GOLD_FROG && mid <= FROG_MODEL_BABY_RED && !s_builtin_cache[mid] && !Game_running) {
            peek_gen_wad_safe();
        }
        if (mid == FROG_MODEL_TURTLE && !s_builtin_cache[FROG_MODEL_TURTLE] && !Game_running) {
            peek_options_wad_safe();
        }
        if (mid == FROG_MODEL_LADY_FROG && !s_builtin_cache[FROG_MODEL_LADY_FROG]) {
            if (MR_GET_RESOURCE_ADDR(RES_ORG_BABY_FROG_XMR) != NULL) {
                FrogCustom_CacheWadModels(3);
            } else if (!Game_running) {
                peek_org_wad_safe();
            }
        }
        if (mid >= FROG_MODEL_SQUIRREL && mid < FROG_CUSTOM_NUM_BUILTINS && !s_builtin_cache[mid]) {
            if (mid == FROG_MODEL_SCORPION || !Game_running) {
                peek_bonus_model_safe(mid);
            } else {
                /* Even while in-game, allow instant snapshot if the current level WAD already loaded this model */
                int nb = (int)(sizeof(k_bonus_builtins) / sizeof(k_bonus_builtins[0]));
                for (int bi = 0; bi < nb; bi++) {
                    if (k_bonus_builtins[bi].model_id == mid &&
                        MR_GET_RESOURCE_ADDR(k_bonus_builtins[bi].model_res_id) != NULL) {
                        peek_bonus_model_safe(mid);
                        break;
                    }
                }
            }
        }
        const MR_MOF* tmpl = NULL;
        if (mid >= 0 && mid < FROG_CUSTOM_NUM_BUILTINS) {
            tmpl = s_builtin_cache[mid];
        }
        if (!tmpl) tmpl = s_builtin_cache[FROG_MODEL_CLASSIC];
        if (!tmpl) tmpl = s_builtin_cache[FROG_MODEL_BABY_GREEN];
        if (!tmpl && (Game_flags & GAME_FLAG_GENM_WAD_LOADED) && Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_0]) {
            tmpl = Model_MOF_ptrs[MODEL_MOF_FROG_FLIPBOOK_0];
        }
        if (!tmpl && (Game_flags & GAME_FLAG_GEN_WAD_LOADED) && Model_MOF_ptrs[MODEL_MOF_CHECKPOINT_FLIPBOOK_0]) {
            tmpl = Model_MOF_ptrs[MODEL_MOF_CHECKPOINT_FLIPBOOK_0];
        }

        if (tmpl) {
            built = clone_resolved_mof(tmpl);
            if (built) {
                if (primary_en || stripe_en || feet_en || png_rgba) {
                    if (is_frog_model_id(mid) || png_rgba) {
                        uint8_t pr_en = primary_en;
                        uint8_t pr_r = cfg.r, pr_g = cfg.g, pr_b = cfg.b;
                        if (!pr_en && !png_rgba && mid >= FROG_MODEL_MP_2 && mid <= FROG_MODEL_MP_4 &&
                            tmpl == s_builtin_cache[FROG_MODEL_CLASSIC]) {
                            pr_en = 1;
                            pr_r = k_mp_frog_rgb[mid][0];
                            pr_g = k_mp_frog_rgb[mid][1];
                            pr_b = k_mp_frog_rgb[mid][2];
                        }
                        if (!png_rgba) {
                            s_preview_tex477.primary_en = pr_en;
                            s_preview_tex477.pr = pr_r; s_preview_tex477.pg = pr_g; s_preview_tex477.pb = pr_b;
                            s_preview_tex477.stripe_en = stripe_en;
                            s_preview_tex477.sr = cfg.stripe_r; s_preview_tex477.sg = cfg.stripe_g; s_preview_tex477.sb = cfg.stripe_b;
                        }
                        recolor_mof_skin(built, -1, pr_en, pr_r, pr_g, pr_b,
                                         stripe_en, cfg.stripe_r, cfg.stripe_g, cfg.stripe_b,
                                         feet_en, cfg.feet_r, cfg.feet_g, cfg.feet_b,
                                         png_rgba, pw, ph);
                    } else if (primary_en) {
                        tint_mof_multiplicative(built, cfg.r, cfg.g, cfg.b);
                    }
                } else if (mid >= FROG_MODEL_MP_2 && mid <= FROG_MODEL_MP_4 && tmpl == s_builtin_cache[FROG_MODEL_CLASSIC]) {
                    s_preview_tex477.primary_en = 1;
                    s_preview_tex477.pr = k_mp_frog_rgb[mid][0];
                    s_preview_tex477.pg = k_mp_frog_rgb[mid][1];
                    s_preview_tex477.pb = k_mp_frog_rgb[mid][2];
                    recolor_mof_skin(built, -1, 1, k_mp_frog_rgb[mid][0], k_mp_frog_rgb[mid][1], k_mp_frog_rgb[mid][2],
                                     0, cfg.stripe_r, cfg.stripe_g, cfg.stripe_b,
                                     0, cfg.feet_r, cfg.feet_g, cfg.feet_b,
                                     NULL, 0, 0);
                }
            }
        }
    }

    if (png_rgba) free(png_rgba);
    s_preview_mof = built;
    if (s_preview_mof) {
        int modulate_tex = (primary_en && !is_frog_model_id((int)cfg.model_id)) ? 1 : 0;
        extract_mof_preview_tris(s_preview_mof, modulate_tex);
    }
    s_preview_last_cfg = cfg;
    s_preview_has_last = 1;
    s_preview_dirty    = 0;
}

void FrogCustom_RenderPreview3D(const FroggerFrogCustomCfg* cfg,
                                float vx, float vy, float vw, float vh,
                                float yaw_rad) {
    if (!cfg) return;
    if (s_preview_dirty || !s_preview_has_last ||
        memcmp(&s_preview_last_cfg, cfg, sizeof(*cfg)) != 0) {
        rebuild_preview_mesh(cfg);
    }
    if (s_preview_tri_count > 0) {
        FrogCustomGL_DrawTriangles3D(s_preview_tris, s_preview_tri_count,
                                     s_preview_atlas, FROG_PREV_ATLAS_DIM, FROG_PREV_ATLAS_DIM,
                                     s_preview_atlas_gen,
                                     vx, vy, vw, vh, yaw_rad);
    }
}

static MR_MOF*         s_arcade_cyan_mof = NULL;
static MR_ANIM_HEADER* s_arcade_cyan_hdr = NULL;

void FrogCustom_DestroyCyanFrogAnimHeader(void) {
    if (s_arcade_cyan_hdr) { free(s_arcade_cyan_hdr); s_arcade_cyan_hdr = NULL; }
    if (s_arcade_cyan_mof) { free(s_arcade_cyan_mof); s_arcade_cyan_mof = NULL; }
}

void* FrogCustom_CreateCyanFrogAnimHeader(void) {
    FrogCustom_DestroyCyanFrogAnimHeader();
    MR_ANIM_HEADER* base_anim = (MR_ANIM_HEADER*)Model_MOF_ptrs[MODEL_MOF_FROG_CONSTRUCTION_0];
    if (!base_anim || !base_anim->ah_static_files || !base_anim->ah_static_files[0])
        return NULL;
    MR_MOF* cloned = clone_resolved_mof(base_anim->ah_static_files[0]);
    MR_ANIM_HEADER* hdr = (MR_ANIM_HEADER*)calloc(1, sizeof(MR_ANIM_HEADER));
    if (!cloned || !hdr) {
        free(cloned);
        free(hdr);
        return NULL;
    }
    recolor_mof_skin(cloned, -1,
                     1,
                     k_mp_frog_rgb[FROG_MODEL_MP_4][0],
                     k_mp_frog_rgb[FROG_MODEL_MP_4][1],
                     k_mp_frog_rgb[FROG_MODEL_MP_4][2],
                     0, 255, 96, 0,
                     0, 200, 164, 94,
                     NULL, 0, 0);
    *hdr = *base_anim;
    hdr->ah_no_of_static_files = 1;
    s_arcade_cyan_mof = cloned;
    hdr->ah_static_files = &s_arcade_cyan_mof;
    s_arcade_cyan_hdr = hdr;
    return (void*)hdr;
}

void FrogCustom_Shutdown(void) {
    FrogCustom_DestroyCyanFrogAnimHeader();
    FrogCustom_ReleaseLivePlayerModels();
    if (s_preview_mof) { free(s_preview_mof); s_preview_mof = NULL; }
    for (int i = 0; i < FROG_CUSTOM_NUM_BUILTINS; i++) {
        if (s_builtin_cache[i]) {
            free(s_builtin_cache[i]);
            s_builtin_cache[i] = NULL;
        }
    }
    s_preview_tri_count = 0;
    s_preview_has_last  = 0;
    s_preview_dirty     = 1;
    FrogCustomGL_Shutdown();
}

/* ============================================================================
 * Wavefront .OBJ + .MTL + Optional skin.png Model Export
 * ============================================================================ */
static void make_model_slug(const char* name, char out[64]) {
    int j = 0;
    int prev_under = 0;
    for (int i = 0; name && name[i] && j < 63; i++) {
        unsigned char c = (unsigned char)name[i];
        if (isalnum(c)) {
            out[j++] = (char)tolower(c);
            prev_under = 0;
        } else if (!prev_under && j > 0) {
            out[j++] = '_';
            prev_under = 1;
        }
    }
    while (j > 0 && out[j - 1] == '_') j--;
    out[j] = '\0';
    if (j == 0) strcpy(out, "model");
}

static uint32_t png_crc32_buf(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return ~crc;
}

static void write_be32(FILE* f, uint32_t v) {
    uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v };
    fwrite(b, 1, 4, f);
}

static int write_png_chunk(FILE* f, const char tag[4], const uint8_t* data, uint32_t len) {
    uint8_t* tmp = (uint8_t*)malloc(4u + len);
    if (!tmp) return -1;
    memcpy(tmp, tag, 4);
    if (len > 0 && data) memcpy(tmp + 4, data, len);
    uint32_t crc = png_crc32_buf(tmp, 4u + len);
    free(tmp);
    write_be32(f, len);
    fwrite(tag, 1, 4, f);
    if (len > 0 && data) fwrite(data, 1, len, f);
    write_be32(f, crc);
    return 0;
}

static int write_rgba_png(const char* path, const uint8_t* rgba, int w, int h) {
    if (!path || !rgba || w <= 0 || h <= 0) return -1;
    FILE* f = fopen(path, "wb");
    if (!f) return -1;

    static const uint8_t sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    fwrite(sig, 1, 8, f);

    uint8_t ihdr[13] = {
        (uint8_t)(w >> 24), (uint8_t)(w >> 16), (uint8_t)(w >> 8), (uint8_t)w,
        (uint8_t)(h >> 24), (uint8_t)(h >> 16), (uint8_t)(h >> 8), (uint8_t)h,
        8, 6, 0, 0, 0
    };
    write_png_chunk(f, "IHDR", ihdr, 13);

    size_t row_bytes = 1u + (size_t)w * 4u;
    size_t raw_len   = row_bytes * (size_t)h;
    uint8_t* raw     = (uint8_t*)malloc(raw_len);
    if (!raw) { fclose(f); return -1; }
    for (int y = 0; y < h; y++) {
        raw[(size_t)y * row_bytes] = 0; /* filter None */
        memcpy(raw + (size_t)y * row_bytes + 1u, rgba + (size_t)y * (size_t)w * 4u, (size_t)w * 4u);
    }

    uint32_t s1 = 1u, s2 = 0u;
    for (size_t i = 0; i < raw_len; i++) {
        s1 = (s1 + raw[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }
    uint32_t adler = (s2 << 16) | s1;

    size_t max_blocks = (raw_len + 65534u) / 65535u;
    if (max_blocks == 0) max_blocks = 1;
    size_t zlen = 2u + max_blocks * 5u + raw_len + 4u;
    uint8_t* zbuf = (uint8_t*)malloc(zlen);
    if (!zbuf) { free(raw); fclose(f); return -1; }

    size_t zp = 0;
    zbuf[zp++] = 0x78; /* zlib CMF */
    zbuf[zp++] = 0x01; /* zlib FLG */
    size_t pos = 0;
    while (pos < raw_len) {
        size_t blk = raw_len - pos;
        if (blk > 65535u) blk = 65535u;
        uint8_t last = (pos + blk >= raw_len) ? 1u : 0u;
        zbuf[zp++] = last;
        zbuf[zp++] = (uint8_t)(blk & 0xFFu);
        zbuf[zp++] = (uint8_t)((blk >> 8) & 0xFFu);
        uint16_t nblk = (uint16_t)(~blk);
        zbuf[zp++] = (uint8_t)(nblk & 0xFFu);
        zbuf[zp++] = (uint8_t)((nblk >> 8) & 0xFFu);
        memcpy(zbuf + zp, raw + pos, blk);
        zp += blk;
        pos += blk;
    }
    zbuf[zp++] = (uint8_t)(adler >> 24);
    zbuf[zp++] = (uint8_t)(adler >> 16);
    zbuf[zp++] = (uint8_t)(adler >> 8);
    zbuf[zp++] = (uint8_t)adler;

    write_png_chunk(f, "IDAT", zbuf, (uint32_t)zp);
    write_png_chunk(f, "IEND", NULL, 0);

    free(zbuf);
    free(raw);
    fclose(f);
    return 0;
}

static void ensure_builtin_cached_for_export(int model_id) {
    if (model_id < 0 || model_id >= FROG_CUSTOM_NUM_BUILTINS) return;
    if (s_builtin_cache[model_id] || Game_running) return;
    if (model_id == FROG_MODEL_CLASSIC || (model_id >= FROG_MODEL_MP_2 && model_id <= FROG_MODEL_MP_4)) {
        peek_genm_wad_safe();
    } else if (model_id >= FROG_MODEL_GOLD_FROG && model_id <= FROG_MODEL_BABY_RED) {
        peek_gen_wad_safe();
    } else if (model_id == FROG_MODEL_TURTLE) {
        peek_options_wad_safe();
    } else if (model_id == FROG_MODEL_LADY_FROG) {
        peek_org_wad_safe();
    } else if (model_id >= FROG_MODEL_SQUIRREL) {
        peek_bonus_model_safe(model_id);
    }
}

int FrogCustom_ExportModelObj(int model_id, char* out_dir, size_t out_dir_sz) {
    if (model_id < 0 || model_id >= FROG_CUSTOM_NUM_BUILTINS || FrogCustom_IsBuiltInHidden(model_id)) {
        return -1;
    }
    ensure_builtin_cached_for_export(model_id);

    const MR_MOF* src_tmpl = s_builtin_cache[model_id];
    MR_MOF* temp_clone = NULL;
    if (!src_tmpl && model_id >= FROG_MODEL_MP_2 && model_id <= FROG_MODEL_MP_4 &&
        s_builtin_cache[FROG_MODEL_CLASSIC]) {
        temp_clone = clone_resolved_mof(s_builtin_cache[FROG_MODEL_CLASSIC]);
        if (temp_clone) {
            recolor_mof_skin(temp_clone, -1, 1,
                             k_mp_frog_rgb[model_id][0],
                             k_mp_frog_rgb[model_id][1],
                             k_mp_frog_rgb[model_id][2],
                             0, 255, 96, 0,
                             0, 200, 164, 94,
                             NULL, 0, 0);
            src_tmpl = temp_clone;
        }
    }
    if (!src_tmpl || src_tmpl->mm_extra == 0) {
        if (temp_clone) free(temp_clone);
        return -1;
    }

    char slug[64];
    make_model_slug(FrogCustom_GetBuiltInName(model_id), slug);
#ifdef _WIN32
    _mkdir("exports");
#endif
    char dir_path[512];
    snprintf(dir_path, sizeof(dir_path), "exports/%s", slug);
#ifdef _WIN32
    _mkdir(dir_path);
#endif

    char obj_path[512], mtl_path[512], png_path[512], txt_path[512];
    snprintf(obj_path, sizeof(obj_path), "%s/model.obj", dir_path);
    snprintf(mtl_path, sizeof(mtl_path), "%s/model.mtl", dir_path);
    snprintf(png_path, sizeof(png_path), "%s/skin.png", dir_path);
    snprintf(txt_path, sizeof(txt_path), "%s/HOW_TO_EDIT.txt", dir_path);

    FILE* f_obj = fopen(obj_path, "w");
    FILE* f_mtl = fopen(mtl_path, "w");
    if (!f_obj || !f_mtl) {
        if (f_obj) fclose(f_obj);
        if (f_mtl) fclose(f_mtl);
        if (temp_clone) free(temp_clone);
        return -1;
    }

    fprintf(f_obj, "# Exported from Frogger (1997) Recomp: %s\n", FrogCustom_GetBuiltInName(model_id));
    fprintf(f_obj, "mtllib model.mtl\n");

    uint8_t*  exp_atlas = (uint8_t*)malloc(FROG_PREV_ATLAS_DIM * FROG_PREV_ATLAS_DIM * 4);
    MR_USHORT exp_tile_img[FROG_PREV_ATLAS_MAX_TILES];
    int       exp_tile_cnt = 0;
    if (exp_atlas) memset(exp_atlas, 255, FROG_PREV_ATLAS_DIM * FROG_PREV_ATLAS_DIM * 4);

    typedef struct { uint8_t r, g, b; } MatRgb;
    MatRgb mats[256];
    int mat_cnt = 0;
    int has_tex_faces = 0;

    const MR_PART* parts = (const MR_PART*)(src_tmpl + 1);
    int v_offset = 1;
    int vt_count = 0;

    for (MR_ULONG pi = 0; pi < src_tmpl->mm_extra; pi++) {
        const MR_PART* pt = &parts[pi];
        if (!pt->mp_partcel_ptr || !pt->mp_partcel_ptr[0].mp_vert_ptr || pt->mp_verts == 0) continue;
        const MR_SVEC* verts = pt->mp_partcel_ptr[0].mp_vert_ptr;
        for (MR_USHORT vi = 0; vi < pt->mp_verts; vi++) {
            float x =  (float)verts[vi].vx / 128.0f;
            float y = -(float)verts[vi].vy / 128.0f;
            float z = -(float)verts[vi].vz / 128.0f;
            fprintf(f_obj, "v %.5f %.5f %.5f\n", x, y, z);
        }

        if (pt->mp_prim_ptr && pt->mp_prims > 0) {
            const MR_ULONG* p = pt->mp_prim_ptr;
            MR_USHORT rem = pt->mp_prims;
            while (rem > 0) {
                const MR_MPRIM_HEADER* hdr = (const MR_MPRIM_HEADER*)p;
                MR_USHORT type = hdr->mm_type, count = hdr->mm_count;
                if (count == 0 || count > rem || type > MR_MPRIMID_GE4) break;
                p++;
                size_t step = (size_t)MRPrim_type_mod_sizes[type];
                for (MR_USHORT k = 0; k < count; k++) {
                    int is_quad = (type == MR_MPRIMID_F4 || type == MR_MPRIMID_FT4 ||
                                   type == MR_MPRIMID_G4 || type == MR_MPRIMID_GT4 ||
                                   type == MR_MPRIMID_E4 || type == MR_MPRIMID_GE4);
                    int is_tex = (type == MR_MPRIMID_FT3 || type == MR_MPRIMID_FT4 ||
                                  type == MR_MPRIMID_GT3 || type == MR_MPRIMID_GT4);
                    MR_USHORT p0 = 0, p1 = 0, p2 = 0, p3 = 0, img_id = 0;
                    uint8_t cr = 128, cg = 128, cb = 128;
                    uint8_t u0 = 0, v0 = 0, u1 = 0, v1 = 0, u2 = 0, v2 = 0, u3 = 0, v3 = 0;

                    if (type == MR_MPRIMID_F3) {
                        const MR_MPRIM_F3* pr = (const MR_MPRIM_F3*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else if (type == MR_MPRIMID_F4) {
                        const MR_MPRIM_F4* pr = (const MR_MPRIM_F4*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2; p3 = pr->mp_p3;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else if (type == MR_MPRIMID_G3) {
                        const MR_MPRIM_G3* pr = (const MR_MPRIM_G3*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else if (type == MR_MPRIMID_G4) {
                        const MR_MPRIM_G4* pr = (const MR_MPRIM_G4*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2; p3 = pr->mp_p3;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else if (type == MR_MPRIMID_FT3) {
                        const MR_MPRIM_FT3* pr = (const MR_MPRIM_FT3*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2; img_id = pr->mp_image_id;
                        u0 = pr->mp_u0; v0 = pr->mp_v0; u1 = pr->mp_u1; v1 = pr->mp_v1; u2 = pr->mp_u2; v2 = pr->mp_v2;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else if (type == MR_MPRIMID_FT4) {
                        const MR_MPRIM_FT4* pr = (const MR_MPRIM_FT4*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2; p3 = pr->mp_p3; img_id = pr->mp_image_id;
                        u0 = pr->mp_u0; v0 = pr->mp_v0; u1 = pr->mp_u1; v1 = pr->mp_v1;
                        u2 = pr->mp_u2; v2 = pr->mp_v2; u3 = pr->mp_u3; v3 = pr->mp_v3;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else if (type == MR_MPRIMID_GT3) {
                        const MR_MPRIM_GT3* pr = (const MR_MPRIM_GT3*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2; img_id = pr->mp_image_id;
                        u0 = pr->mp_u0; v0 = pr->mp_v0; u1 = pr->mp_u1; v1 = pr->mp_v1; u2 = pr->mp_u2; v2 = pr->mp_v2;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else if (type == MR_MPRIMID_GT4) {
                        const MR_MPRIM_GT4* pr = (const MR_MPRIM_GT4*)p;
                        p0 = pr->mp_p0; p1 = pr->mp_p1; p2 = pr->mp_p2; p3 = pr->mp_p3; img_id = pr->mp_image_id;
                        u0 = pr->mp_u0; v0 = pr->mp_v0; u1 = pr->mp_u1; v1 = pr->mp_v1;
                        u2 = pr->mp_u2; v2 = pr->mp_v2; u3 = pr->mp_u3; v3 = pr->mp_v3;
                        cr = pr->mp_cvec.r; cg = pr->mp_cvec.g; cb = pr->mp_cvec.b;
                    } else {
                        p += step;
                        continue;
                    }

                    if (p0 >= pt->mp_verts || p1 >= pt->mp_verts || p2 >= pt->mp_verts ||
                        (is_quad && p3 >= pt->mp_verts)) {
                        p += step;
                        continue;
                    }

                    int slot = (is_tex && exp_atlas) ? decode_ps1_tex_into_atlas(img_id, exp_atlas, exp_tile_img, &exp_tile_cnt) : -1;
                    if (slot >= 0) {
                        const MR_TEXTURE* tx = MRTexture_list_ptr[img_id];
                        float rx = (tx && tx->te_w > 1) ? (float)tx->te_w : 1.0f;
                        float ry = (tx && tx->te_h > 1) ? (float)tx->te_h : 1.0f;
                        float tu0 = (tx ? (float)(u0 - tx->te_u0) : 0.0f) / rx;
                        float tv0 = (tx ? (float)(v0 - tx->te_v0) : 0.0f) / ry;
                        float tu1 = (tx ? (float)(u1 - tx->te_u0) : 0.0f) / rx;
                        float tv1 = (tx ? (float)(v1 - tx->te_v0) : 0.0f) / ry;
                        float tu2 = (tx ? (float)(u2 - tx->te_u0) : 0.0f) / rx;
                        float tv2 = (tx ? (float)(v2 - tx->te_v0) : 0.0f) / ry;
                        float tu3 = (tx ? (float)(u3 - tx->te_u0) : 0.0f) / rx;
                        float tv3 = (tx ? (float)(v3 - tx->te_v0) : 0.0f) / ry;
                        float col_off = (float)(slot % FROG_PREV_ATLAS_TILES_PER_ROW) / (float)FROG_PREV_ATLAS_TILES_PER_ROW;
                        float row_off = (float)(slot / FROG_PREV_ATLAS_TILES_PER_ROW) / (float)FROG_PREV_ATLAS_TILES_PER_ROW;
                        float tscale  = 1.0f / (float)FROG_PREV_ATLAS_TILES_PER_ROW;
                        float au0 = col_off + tu0 * tscale, av0 = 1.0f - (row_off + tv0 * tscale);
                        float au1 = col_off + tu1 * tscale, av1 = 1.0f - (row_off + tv1 * tscale);
                        float au2 = col_off + tu2 * tscale, av2 = 1.0f - (row_off + tv2 * tscale);
                        float au3 = col_off + tu3 * tscale, av3 = 1.0f - (row_off + tv3 * tscale);

                        has_tex_faces = 1;
                        fprintf(f_obj, "usemtl skin_tex\n");
                        fprintf(f_obj, "vt %.5f %.5f\nvt %.5f %.5f\nvt %.5f %.5f\n", au0, av0, au1, av1, au2, av2);
                        int t0 = vt_count + 1, t1 = vt_count + 2, t2 = vt_count + 3;
                        vt_count += 3;
                        fprintf(f_obj, "f %d/%d %d/%d %d/%d\n",
                                v_offset + p0, t0, v_offset + p2, t2, v_offset + p1, t1);
                        if (is_quad) {
                            fprintf(f_obj, "vt %.5f %.5f\n", au3, av3);
                            int t3 = vt_count + 1;
                            vt_count += 1;
                            fprintf(f_obj, "f %d/%d %d/%d %d/%d\n",
                                    v_offset + p1, t1, v_offset + p2, t2, v_offset + p3, t3);
                        }
                    } else {
                        uint8_t qr = (uint8_t)(cr & 0xFCu), qg = (uint8_t)(cg & 0xFCu), qb = (uint8_t)(cb & 0xFCu);
                        int mi = -1;
                        for (int m = 0; m < mat_cnt; m++) {
                            if (mats[m].r == qr && mats[m].g == qg && mats[m].b == qb) { mi = m; break; }
                        }
                        if (mi < 0 && mat_cnt < 256) {
                            mi = mat_cnt++;
                            mats[mi].r = qr; mats[mi].g = qg; mats[mi].b = qb;
                        }
                        if (mi >= 0) {
                            fprintf(f_obj, "usemtl mat_%02x%02x%02x\n",
                                    (unsigned)mats[mi].r, (unsigned)mats[mi].g, (unsigned)mats[mi].b);
                        }
                        fprintf(f_obj, "f %d %d %d\n", v_offset + p0, v_offset + p2, v_offset + p1);
                        if (is_quad) {
                            fprintf(f_obj, "f %d %d %d\n", v_offset + p1, v_offset + p2, v_offset + p3);
                        }
                    }
                    p += step;
                }
                rem = (MR_USHORT)(rem - count);
            }
        }
        v_offset += (int)pt->mp_verts;
    }

    if (has_tex_faces && exp_atlas) {
        fprintf(f_mtl, "newmtl skin_tex\nKd 1.000 1.000 1.000\nmap_Kd skin.png\n\n");
        write_rgba_png(png_path, exp_atlas, FROG_PREV_ATLAS_DIM, FROG_PREV_ATLAS_DIM);
    }
    for (int m = 0; m < mat_cnt; m++) {
        fprintf(f_mtl, "newmtl mat_%02x%02x%02x\nKd %.4f %.4f %.4f\n\n",
                (unsigned)mats[m].r, (unsigned)mats[m].g, (unsigned)mats[m].b,
                (float)mats[m].r / 255.0f, (float)mats[m].g / 255.0f, (float)mats[m].b / 255.0f);
    }

    fclose(f_obj);
    fclose(f_mtl);
    if (exp_atlas) free(exp_atlas);
    if (temp_clone) free(temp_clone);

    FILE* f_txt = fopen(txt_path, "w");
    if (f_txt) {
        fprintf(f_txt,
                "Frogger (1997) Recomp - Exported Model: %s\n"
                "====================================================\n"
                "Files:\n"
                "  model.obj  - Wavefront OBJ mesh\n"
                "  model.mtl  - Material colors\n"
                "  skin.png   - Texture atlas (included for textured frog models)\n\n"
                "Free 3D Editors (recommended for PS1-spec low-poly editing):\n"
                "  - Blender (https://www.blender.org) - Free, open-source 3D editor\n"
                "  - Blockbench (https://www.blockbench.net) - Free, lightweight low-poly editor\n\n"
                "How to re-import into Frogger (1997) Recomp:\n"
                "  1. Edit model.obj (keep within 2,048 vertices, 1,024 polygons, and 512 KB).\n"
                "  2. Copy your edited folder to: mods/frogs/<your_pack_name>/\n"
                "     (using only A-Z, a-z, 0-9, _, - in the folder name).\n"
                "  3. Launch the game and select your pack in Options -> Gameplay -> Frog Customizer.\n",
                FrogCustom_GetBuiltInName(model_id));
        fclose(f_txt);
    }

    if (out_dir && out_dir_sz > 0) {
        snprintf(out_dir, out_dir_sz, "%s", dir_path);
    }
    return 0;
}

int FrogCustom_ExportAllBuiltins(void) {
    int count = 0;
    for (int i = 0; i < FROG_CUSTOM_NUM_BUILTINS; i++) {
        if (FrogCustom_IsBuiltInHidden(i)) continue;
        if (FrogCustom_ExportModelObj(i, NULL, 0) == 0) {
            count++;
        }
    }
    printf("[FrogCustom] Exported %d built-in models to exports/\n", count);
    fflush(stdout);
    return count;
}
