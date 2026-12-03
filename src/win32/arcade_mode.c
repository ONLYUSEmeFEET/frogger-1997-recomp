/*
 * Frogger (1997) Windows 11 Native Recomp - 1981 Arcade Mode
 *
 * Faithful 1:1 native C remake of the 1981 Konami/Sega Frogger arcade game,
 * rendered live in 3D using PS1 THEME_ORG assets on ORG1.MAP with a locked
 * 3D Arcade Stage Camera, 5 Baby Frog home-bay rescues, native PS1 HUD &
 * Retro OST/SFX, 1P/2P Alternating support, and persistent Top-10 High Scores.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL.h>

#include "arcade_mode.h"
#include "ui_overlay.h"
#include "win32_config.h"
#include "input_remap.h"
#include "net_lobby_ui.h"
#include "frog_customizer.h"

#include "mr_all.h"
#include "system.h"
#include "project.h"
#include "gamesys.h"
#include "entity.h"
#include "entlib.h"
#include "ent_gen.h"
#include "ent_org.h"
#include "form.h"
#include "formlib.h"
#include "frog.h"
#include "gen_frog.h"
#include "froganim.h"
#include "grid.h"
#include "hud.h"
#include "frogvram.h"
#include "mapload.h"
#include "options.h"
#include "select.h"
#include "sound.h"
#include "tempopt.h"

extern void PsyX_GetScreenSize(int* screenWidth, int* screenHeight);
extern int  PsyX_IsWindowFocused(void);
extern void FroggerWin32_ResetInterpolation(void);
extern MR_VOID Win32InterpInvalidate(MR_VOID);
extern MR_VOID Win32InterpRefreshAnimLWTransforms(MR_ANIM_ENV* env);

/* --------------------------------------------------------------------------
 * Constants & 1981 Arcade Playfield Geometry
 * -------------------------------------------------------------------------- */
#define ARCADE_COLS             14.0f   /* 224 px / 16 px per tile */
#define ARCADE_ROWS             13      /* Row 0 (start) .. Row 12 (home bays) */
#define ARCADE_MAX_ACTORS       64
#define ARCADE_MAX_HIGHSCORES   10
#define ARCADE_TIMER_HALFS      60      /* 30.0 seconds = 60 half-second ticks */
#define ARCADE_START_LIVES      3
#define ARCADE_EXTRA_LIFE_SCORE 20000
#define ARCADE_HOP_TICKS        8       /* 8 frames at 60 Hz (~133 ms) */
#define ARCADE_WRAP_SPAN        21.0f   /* -3.5 .. +17.5 tiles so logs/turtles carry Frogger well into the black void */
#define ARCADE_WRAP_MIN         (-3.5f)
#define ARCADE_WRAP_MAX         (17.5f)

/* THEME_ORG MOF IDs (verified in src/game/formlib.C:1272-1490) */
#define MOF_ORG_BULLDOZER       0
#define MOF_ORG_CAR_BLUE        1
#define MOF_ORG_CAR_PURPLE      2
#define MOF_ORG_LOG_SMALL       3
#define MOF_ORG_LOG_MEDIUM      4
#define MOF_ORG_LOG_LARGE       5
#define MOF_ORG_SNAKE           6
#define MOF_ORG_LORRY           7
#define MOF_ORG_TRUCK_GREEN     8
#define MOF_ORG_TRUCK_RED       9
#define MOF_ORG_CROCODILE       10
#define MOF_ORG_BEAVER          13
#define MOF_ORG_BABYFROG        14
#define MOF_ORG_CROCHEAD        15
#define MOF_ORG_TURTLE2         17
#define MOF_ORG_TURTLE3         18
#define MOF_ORG_CAR_ORANGE      20
#define MOF_ORG_GOLD_FROG       (PROJECT_MAX_THEME_MOFS + 15)

typedef enum {
    ARCADE_STATE_INACTIVE = 0,
    ARCADE_STATE_TITLE_PROMPT,
    ARCADE_STATE_STAGE_INTRO,
    ARCADE_STATE_PLAYING,
    ARCADE_STATE_BAY_RESCUE,
    ARCADE_STATE_FROG_DYING,
    ARCADE_STATE_STAGE_CLEAR,
    ARCADE_STATE_GAME_OVER,
    ARCADE_STATE_HISCORE_ENTRY,
    ARCADE_STATE_HISCORE_VIEW
} ArcadeState;

typedef enum {
    ACTOR_NONE = 0,
    ACTOR_CAR,
    ACTOR_LOG,
    ACTOR_TURTLE,
    ACTOR_CROC,
    ACTOR_MEDIAN_SNAKE,
    ACTOR_LOG_SNAKE,
    ACTOR_OTTER,
    ACTOR_LADY_FROG,
    ACTOR_BONUS_FLY,
    ACTOR_HOME_CROC
} ArcadeActorKind;

typedef enum {
    DEATH_SQUISHED = 0,
    DEATH_DROWN,
    DEATH_BITTEN,
    DEATH_TIMEOUT
} ArcadeDeathKind;

typedef struct {
    int             active;
    ArcadeActorKind kind;
    int             row;            /* 1..12 */
    int             bay_idx;        /* 0..4 for home-bay actors */
    int             parent_idx;     /* log index for log snake / lady frog / otter */
    float           x;              /* tile units [ARCADE_WRAP_MIN .. ARCADE_WRAP_MAX] */
    float           vx;             /* tile units per 60Hz tick */
    float           width;          /* hitbox width in tile units */
    float           y_ofs;          /* vertical offset (turtle submersion / bounce) */
    int             dir;            /* -1 = left, +1 = right */
    int             diving;         /* 1 if this turtle group dives */
    int             dive_phase;     /* 0..359 60Hz ticks */
    int             submerged;      /* 1 if turtle is currently underwater (lethal) */
    int             mouth_open;     /* 1 if river croc mouth is open (lethal) */
    int             timer;          /* generic state timer (fly / home croc / otter) */
    int             collected;      /* 1 if lady frog picked up */
    int             mof_id;
    int             is_anim;        /* 0 = static mesh, 1 = MR_ANIM_ENV single, 2 = flipbook */
    MR_MAT          lwtrans;
    MR_MAT          prev_lwtrans;
    MR_MAT          curr_lwtrans;
    MR_MAT          saved_lwtrans;
    void*           api_item;       /* MR_OBJECT* or MR_ANIM_ENV* */
    void*           api_insts[4];
} ArcadeActor;

typedef struct {
    int score;
    int lives;
    int stage;
    int bays_mask;                  /* bit 0..4 for 5 Baby Frog home bays */
    int bonus_life_awarded;
    int furthest_row;
} ArcadePlayerState;

typedef struct {
    char initials[4];
    int  score;
    int  stage;
} ArcadeHighScoreEntry;

/* --------------------------------------------------------------------------
 * Static State
 * -------------------------------------------------------------------------- */
static int                  s_arcade_active     = 0;
static int                  s_boot_arcade_flag  = 0;
static int                  s_boot_arcade_stage = 1;
static int                  s_exit_requested    = 0;
static ArcadeState          s_state             = ARCADE_STATE_INACTIVE;
static int                  s_state_timer       = 0;
static int                  s_num_players       = 1;
static int                  s_active_player     = 0;
static ArcadePlayerState    s_players[2];

/* Title prompt & UI cursor */
static int                  s_title_sel         = 0; /* 0=1P, 1=2P, 2=HighScores, 3=Back */
static int                  s_hiscore_return_to = 0; /* 0=Title, 1=MainMenu/PlayAgain */
static int                  s_hiscore_menu_sel  = 0; /* 0=Play Again, 1=Main Menu */
static int                  s_ui_prev_up        = 0;
static int                  s_ui_prev_down      = 0;
static int                  s_ui_prev_left      = 0;
static int                  s_ui_prev_right     = 0;
static int                  s_ui_prev_confirm   = 0;
static int                  s_ui_prev_back      = 0;

/* High-score entry state */
static ArcadeHighScoreEntry s_highscores[ARCADE_MAX_HIGHSCORES];
static int                  s_highscores_loaded = 0;
static int                  s_entry_rank        = -1;
static int                  s_entry_score       = 0;
static int                  s_entry_stage       = 1;
static int                  s_entry_player_idx  = 0;
static int                  s_entry_cursor      = 0; /* 0..2 */
static char                 s_entry_chars[4]    = "AAA";
static Uint8                s_prev_keys[SDL_NUM_SCANCODES];

/* 60 Hz fixed-timestep accumulator */
static double               s_tick_accum        = 0.0;
static int                  s_arcade_frame      = 0;

/* Frog state (in arcade tile coordinates) */
static float                s_frog_x            = 7.0f;
static int                  s_frog_row          = 0;
static int                  s_frog_dir          = FROG_DIRECTION_N;
static int                  s_frog_hopping      = 0;
static int                  s_frog_hop_tick     = 0;
static float                s_frog_hop_sx       = 7.0f;
static float                s_frog_hop_ex       = 7.0f;
static float                s_frog_hop_vx       = 0.0f; /* platform vx carried during same-row river hop */
static float                s_frog_hop_srow     = 0.0f;
static float                s_frog_hop_erow     = 0.0f;
static float                s_frog_ride_vx      = 0.0f; /* current river platform vx while standing */
static int                  s_frog_has_lady     = 0;
static int                  s_frog_timer_ticks  = ARCADE_TIMER_HALFS * 30; /* 1800 @ 60Hz = 30.0s */
static int                  s_frog_prev_up      = 0;
static int                  s_frog_prev_down    = 0;
static int                  s_frog_prev_left    = 0;
static int                  s_frog_prev_right   = 0;
static int                  s_buffered_dir      = -1;   /* 1-step PS1-style hop input buffer */
static float                s_frog_ride_y_ofs   = 0.0f; /* tracks diving turtle Y offset */
static int                  s_frog_on_turtle    = 0;    /* 1 if standing on a turtle row */

/* Native 1997 PS1 Bonus Fly 3D Sprite animlist (im_fly_200 / im_fly_200a) */
static MR_ULONG s_arcade_fly_animlist[] = {
    MR_SPRT_SETSPEED,   2,
    MR_SPRT_SETSCALE,   (6 << 16),
    MR_SPRT_SETCOUNT,   0,
    MR_SPRT_SETIMAGE,   (MR_ULONG)&im_fly_200,
    MR_SPRT_SETIMAGE,   (MR_ULONG)&im_fly_200a,
    MR_SPRT_LOOPBACK
};
static int                  s_last_bonus_popup  = 0;
static int                  s_bonus_popup_timer = 0;
static char                 s_bonus_popup_text[48];
static ArcadeDeathKind      s_last_death        = DEATH_SQUISHED;

/* ORG1 Auto-Calibrated World Coordinate Mapping */
static int                  s_cal_valid         = 0;
static int                  s_bay_cp_id[5]      = { 0, 1, 2, 3, 4 };
static float                s_bay_world_x[5];
static float                s_bay_tile_x[5]     = { 1.0f, 4.0f, 7.0f, 10.0f, 13.0f };
static float                s_row_world_z[ARCADE_ROWS];
static float                s_col_left_x        = -1792.0f;
static float                s_col_step_x        = 256.0f;
static float                s_ground_y          = 0.0f;
static float                s_river_y           = 32.0f;
static int                  s_board_cx          = 0;
static int                  s_board_cz          = 0;
static int                  s_board_hx          = 1792;
static int                  s_board_hz          = 1664;

/* Actor Pool & Interpolation */
static ArcadeActor          s_actors[ARCADE_MAX_ACTORS];
static int                  s_interp_valid      = 0;
static int                  s_interp_applied    = 0;

/* Fly & Home Croc timers */
static int                  s_fly_cooldown      = 180;
static int                  s_home_croc_cd      = 240;

/* Native PS1 HUD top-centered HI SCORE (matches 1 UP std_font + subtractive dark backdrop) */
static MR_TEXT_AREA*        s_hi_label_ta       = NULL;
static MR_TEXT_AREA*        s_hi_digits_ta      = NULL;
static POLY_F4              s_hi_bg_f[2];
static POLY_FT3             s_hi_bg_ft[2];
static int                  s_hi_hud_ready      = 0;
static int                  s_hi_last_shown     = -1;
static MR_ULONG             s_hi_digits_val[1]  = { 0 };
static MR_STRPTR            s_hi_label_ptrs[]   = { "%jcHI SCORE", NULL };
static MR_STRPTR            s_hi_digits_ptrs[]  = { "%jc%w", (MR_STRPTR)&s_hi_digits_val[0], (MR_STRPTR)8, NULL };

/* Player 1 (Classic Green) and Player 2 (Cyan MP4) animated frog environments */
static MR_ANIM_ENV*         s_p1_frog_env       = NULL;
static MR_ANIM_ENV*         s_p2_cyan_env       = NULL;
static void*                s_p2_cyan_insts[4];

/* --------------------------------------------------------------------------
 * 1981 Frogger Stage Difficulty Tables (Stages 1..5 endless loop)
 * Speeds are in arcade tiles per 60 Hz tick (1 tile = 16 arcade pixels).
 * -------------------------------------------------------------------------- */
typedef struct {
    float speed[12];        /* indices 1..5 road, 7..11 river (signed by direction) */
    int   count[12];        /* number of actors per lane */
    int   dive_period;      /* 60Hz ticks for full turtle dive cycle */
    int   submerge_ticks;   /* ticks turtles spend fully underwater */
    int   enable_snakes;    /* Stage 2+ */
    int   enable_crocs;     /* Stage 2+ */
    int   enable_otter;     /* Stage 2+ */
} ArcadeStageParams;

static const ArcadeStageParams s_stage_table[5] = {
    /* Stage 1: Classic welcoming 1981 arcade pace */
    {
        { 0.0f, -0.022f, +0.024f, -0.028f, +0.052f, -0.032f, 0.0f,
          -0.026f, +0.020f, -0.040f, +0.030f, -0.028f },
        { 0, 3, 3, 3, 1, 2, 0,  4, 3, 2, 4, 3 },
        300, 52, 0, 0, 0
    },
    /* Stage 2: Faster lanes + Median Snake, Log Snake, River Croc, Home Croc, Otter */
    {
        { 0.0f, -0.028f, +0.030f, -0.034f, +0.064f, -0.038f, 0.0f,
          -0.032f, +0.026f, -0.048f, +0.036f, -0.034f },
        { 0, 3, 3, 3, 2, 2, 0,  4, 3, 2, 3, 3 },
        260, 56, 1, 1, 1
    },
    /* Stage 3: Tighter river gaps, faster traffic */
    {
        { 0.0f, -0.034f, +0.036f, -0.040f, +0.074f, -0.044f, 0.0f,
          -0.038f, +0.032f, -0.056f, +0.042f, -0.040f },
        { 0, 4, 3, 3, 2, 3, 0,  3, 3, 2, 3, 3 },
        230, 60, 1, 1, 1
    },
    /* Stage 4: High-speed arcade challenge */
    {
        { 0.0f, -0.040f, +0.042f, -0.046f, +0.084f, -0.050f, 0.0f,
          -0.044f, +0.038f, -0.064f, +0.048f, -0.046f },
        { 0, 4, 4, 3, 2, 3, 0,  3, 2, 2, 3, 2 },
        200, 62, 1, 1, 1
    },
    /* Stage 5+: Peak 1981 arcade difficulty (loops endlessly) */
    {
        { 0.0f, -0.046f, +0.048f, -0.052f, +0.094f, -0.056f, 0.0f,
          -0.050f, +0.044f, -0.072f, +0.054f, -0.052f },
        { 0, 4, 4, 4, 2, 3, 0,  3, 2, 2, 2, 2 },
        180, 64, 1, 1, 1
    }
};

/* --------------------------------------------------------------------------
 * Persistent High Score Storage (arcade_highscores.dat)
 * -------------------------------------------------------------------------- */
#define ARCADE_HS_MAGIC   0x46524143u /* 'FRAC' */
#define ARCADE_HS_VERSION 1u

static void arcade_get_hs_path(char* out, size_t out_sz) {
    const char* save_path = g_frogger_cfg.save_file;
    const char* last_sep = NULL;
    if (save_path && save_path[0]) {
        const char* p = save_path;
        while (*p) {
            if (*p == '/' || *p == '\\') last_sep = p;
            p++;
        }
    }
    if (last_sep) {
        size_t dir_len = (size_t)(last_sep - save_path) + 1;
        if (dir_len + 24 < out_sz) {
            memcpy(out, save_path, dir_len);
            snprintf(out + dir_len, out_sz - dir_len, "arcade_highscores.dat");
            return;
        }
    }
    snprintf(out, out_sz, "arcade_highscores.dat");
}

static void arcade_seed_default_highscores(void) {
    static const ArcadeHighScoreEntry defaults[ARCADE_MAX_HIGHSCORES] = {
        { "KON", 12000, 4 },
        { "SEG", 10000, 3 },
        { "FRG",  8500, 3 },
        { "HAS",  7000, 2 },
        { "MIL",  5500, 2 },
        { "HOP",  4200, 2 },
        { "PAD",  3200, 1 },
        { "LOG",  2400, 1 },
        { "FLY",  1600, 1 },
        { "RBT",  1000, 1 }
    };
    memcpy(s_highscores, defaults, sizeof(defaults));
}

static void arcade_load_highscores(void) {
    char path[540];
    FILE* fp;
    uint32_t magic = 0, ver = 0, count = 0;
    if (s_highscores_loaded) return;
    s_highscores_loaded = 1;
    arcade_seed_default_highscores();

    arcade_get_hs_path(path, sizeof(path));
    fp = fopen(path, "rb");
    if (!fp) return;

    if (fread(&magic, sizeof(magic), 1, fp) == 1 &&
        fread(&ver, sizeof(ver), 1, fp) == 1 &&
        fread(&count, sizeof(count), 1, fp) == 1 &&
        magic == ARCADE_HS_MAGIC && ver == ARCADE_HS_VERSION &&
        count > 0 && count <= ARCADE_MAX_HIGHSCORES) {
        ArcadeHighScoreEntry tmp[ARCADE_MAX_HIGHSCORES];
        memset(tmp, 0, sizeof(tmp));
        if (fread(tmp, sizeof(ArcadeHighScoreEntry), count, fp) == count) {
            for (uint32_t i = 0; i < count; i++) {
                tmp[i].initials[3] = '\0';
                for (int c = 0; c < 3; c++) {
                    char ch = tmp[i].initials[c];
                    if (ch < 'A' || ch > 'Z') tmp[i].initials[c] = 'A';
                }
                if (tmp[i].score < 0 || tmp[i].score > 9999999) tmp[i].score = 0;
                if (tmp[i].stage < 1 || tmp[i].stage > 999) tmp[i].stage = 1;
                s_highscores[i] = tmp[i];
            }
        }
    }
    fclose(fp);
}

static void arcade_save_highscores(void) {
    char path[540];
    FILE* fp;
    uint32_t magic = ARCADE_HS_MAGIC;
    uint32_t ver   = ARCADE_HS_VERSION;
    uint32_t count = ARCADE_MAX_HIGHSCORES;

    arcade_get_hs_path(path, sizeof(path));
    fp = fopen(path, "wb");
    if (!fp) return;
    fwrite(&magic, sizeof(magic), 1, fp);
    fwrite(&ver, sizeof(ver), 1, fp);
    fwrite(&count, sizeof(count), 1, fp);
    fwrite(s_highscores, sizeof(ArcadeHighScoreEntry), ARCADE_MAX_HIGHSCORES, fp);
    fclose(fp);
}

static int arcade_find_hs_rank(int score) {
    arcade_load_highscores();
    if (score <= 0) return -1;
    for (int i = 0; i < ARCADE_MAX_HIGHSCORES; i++) {
        if (score > s_highscores[i].score) return i;
    }
    return -1;
}

static void arcade_insert_highscore(int rank, const char* initials, int score, int stage) {
    if (rank < 0 || rank >= ARCADE_MAX_HIGHSCORES) return;
    for (int i = ARCADE_MAX_HIGHSCORES - 1; i > rank; i--) {
        s_highscores[i] = s_highscores[i - 1];
    }
    s_highscores[rank].initials[0] = initials[0];
    s_highscores[rank].initials[1] = initials[1];
    s_highscores[rank].initials[2] = initials[2];
    s_highscores[rank].initials[3] = '\0';
    s_highscores[rank].score = score;
    s_highscores[rank].stage = (stage < 1) ? 1 : stage;
    arcade_save_highscores();
}

/* --------------------------------------------------------------------------
 * Coordinate Conversion & Matrix Helpers
 * -------------------------------------------------------------------------- */
static float arcade_tile_to_world_x(float tx) {
    return s_col_left_x + tx * s_col_step_x;
}

static float arcade_row_to_world_z(float row_f) {
    int r0 = (int)floorf(row_f);
    float frac = row_f - (float)r0;
    if (r0 < 0) return s_row_world_z[0];
    if (r0 >= ARCADE_ROWS - 1) return s_row_world_z[ARCADE_ROWS - 1];
    return s_row_world_z[r0] + (s_row_world_z[r0 + 1] - s_row_world_z[r0]) * frac;
}

static void arcade_make_yaw_mat(MR_MAT* mat, int yaw_90_steps, int tx, int ty, int tz) {
    /* 0 = North (+Z), 1 = East (+X), 2 = South (-Z), 3 = West (-X) */
    int s = yaw_90_steps & 3;
    memset(mat, 0, sizeof(*mat));
    if (s == 0) {
        mat->m[0][0] =  4096; mat->m[1][1] = 4096; mat->m[2][2] =  4096;
    } else if (s == 1) {
        mat->m[0][2] =  4096; mat->m[1][1] = 4096; mat->m[2][0] = -4096;
    } else if (s == 2) {
        mat->m[0][0] = -4096; mat->m[1][1] = 4096; mat->m[2][2] = -4096;
    } else {
        mat->m[0][2] = -4096; mat->m[1][1] = 4096; mat->m[2][0] =  4096;
    }
    mat->t[0] = tx;
    mat->t[1] = ty;
    mat->t[2] = tz;
}

/* --------------------------------------------------------------------------
 * PS1 3D Actor Pool (MR_OBJECT / MR_ANIM_ENV from Map_mof_ptrs)
 * -------------------------------------------------------------------------- */
static void arcade_destroy_actor(ArcadeActor* a) {
    if (!a || !a->active) return;
    if (a->api_item) {
        if (a->is_anim) {
            MRAnimEnvDestroyByDisplay((MR_ANIM_ENV*)a->api_item);
        } else {
            ((MR_OBJECT*)a->api_item)->ob_flags |= MR_OBJ_DESTROY_BY_DISPLAY;
        }
        a->api_item = NULL;
    }
    memset(a, 0, sizeof(*a));
}

static void arcade_clear_all_actors(void) {
    for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
        arcade_destroy_actor(&s_actors[i]);
    }
    s_interp_valid = 0;
    s_interp_applied = 0;
}

static void arcade_set_actor_visible(ArcadeActor* a, int visible) {
    MR_OBJECT* obj = NULL;
    if (!a || !a->active || !a->api_item) return;
    if (a->is_anim == 1) {
        MR_ANIM_ENV* env = (MR_ANIM_ENV*)a->api_item;
        if (env->ae_extra.ae_extra_env_single)
            obj = env->ae_extra.ae_extra_env_single->ae_object;
    } else if (a->is_anim == 2) {
        MR_ANIM_ENV* env = (MR_ANIM_ENV*)a->api_item;
        if (env->ae_extra.ae_extra_env_flipbook)
            obj = env->ae_extra.ae_extra_env_flipbook->ae_object;
    } else {
        obj = (MR_OBJECT*)a->api_item;
    }
    if (obj) {
        if (visible) obj->ob_flags &= ~MR_OBJ_NO_DISPLAY;
        else         obj->ob_flags |=  MR_OBJ_NO_DISPLAY;
    }
}

static void arcade_set_anim_action_safe(MR_ANIM_ENV* env, int action) {
    if (!env || (env->ae_flags & (MR_ANIM_ENV_IS_MULTIPLE | MR_ANIM_ENV_IS_FLIPBOOK))) return;
    MR_ANIM_ENV_SINGLE* es = env->ae_extra.ae_extra_env_single;
    if (!es || !es->ae_model || !es->ae_model->am_cel_set) return;
    if (action < 0 || action >= (int)es->ae_model->am_cel_set->ac_no_of_cels_structures) return;
    if (es->ae_action_number != action) {
        MRAnimEnvSingleSetAction(env, (MR_SHORT)action);
    }
}

static void arcade_set_actor_tint(ArcadeActor* a, int enable, int r, int g, int b, int ar, int ag, int ab) {
    MR_MESH_INST* mi = NULL;
    if (!a || !a->active || !a->api_insts[0]) return;
    if (a->is_anim == 1 || a->is_anim == 2) {
        MR_ANIM_ENV_INST* inst = (MR_ANIM_ENV_INST*)a->api_insts[0];
        if (inst->ae_mesh_insts) mi = inst->ae_mesh_insts[0];
    } else if (a->is_anim == 0) {
        mi = (MR_MESH_INST*)a->api_insts[0];
    }
    if (!mi) return;
    if (enable) {
        if (r < 0) r = 0; if (r > 255) r = 255;
        if (g < 0) g = 0; if (g > 255) g = 255;
        if (b < 0) b = 0; if (b > 255) b = 255;
        mi->mi_light_flags |= (MR_INST_USE_SCALED_COLOURS | MR_INST_USE_CUSTOM_AMBIENT);
        mi->mi_colour_scale.r = (MR_UBYTE)r;
        mi->mi_colour_scale.g = (MR_UBYTE)g;
        mi->mi_colour_scale.b = (MR_UBYTE)b;
        mi->mi_custom_ambient.r = (MR_UBYTE)ar;
        mi->mi_custom_ambient.g = (MR_UBYTE)ag;
        mi->mi_custom_ambient.b = (MR_UBYTE)ab;
    } else {
        mi->mi_light_flags &= ~(MR_INST_USE_SCALED_COLOURS | MR_INST_USE_CUSTOM_AMBIENT);
    }
}

static void arcade_set_env_visible(MR_ANIM_ENV* env, int visible) {
    if (!env || !env->ae_extra.ae_extra_env_single || !env->ae_extra.ae_extra_env_single->ae_object) return;
    MR_OBJECT* obj = env->ae_extra.ae_extra_env_single->ae_object;
    if (visible) obj->ob_flags &= ~MR_OBJ_NO_DISPLAY;
    else         obj->ob_flags |=  MR_OBJ_NO_DISPLAY;
}

static void arcade_apply_player_frog_color(void) {
    if (!s_p1_frog_env) return;
    int use_p2 = (s_num_players == 2 && s_active_player == 1 && s_p2_cyan_env != NULL);
    if (use_p2) {
        arcade_set_env_visible(s_p1_frog_env, 0);
        arcade_set_env_visible(s_p2_cyan_env, 1);
        Frogs[0].fr_api_item = s_p2_cyan_env;
    } else {
        arcade_set_env_visible(s_p1_frog_env, 1);
        if (s_p2_cyan_env) arcade_set_env_visible(s_p2_cyan_env, 0);
        Frogs[0].fr_api_item = s_p1_frog_env;
    }
}

static void arcade_update_actor_transform(ArcadeActor* a) {
    int wx = (int)arcade_tile_to_world_x(a->x);
    int wz = (a->kind == ACTOR_BONUS_FLY || a->kind == ACTOR_HOME_CROC)
                 ? (int)s_row_world_z[ARCADE_ROWS - 1]
                 : (int)arcade_row_to_world_z((float)a->row);
    int wy = (a->row >= 7 && a->row <= 11) ? (int)(s_river_y + a->y_ofs) : (int)(s_ground_y + a->y_ofs);
    int yaw = (a->dir >= 0) ? 1 : 3;
    if (a->kind == ACTOR_BONUS_FLY) {
        /* Hover cleanly in front of and slightly above the waiting Baby Frog */
        wx  = (int)s_bay_world_x[a->bay_idx];
        wz  = (int)s_row_world_z[ARCADE_ROWS - 1] - 88;
        wy  = (int)(s_ground_y - 52.0f + a->y_ofs);
        yaw = 0;
    } else if (a->kind == ACTOR_HOME_CROC) {
        wx  = (int)s_bay_world_x[a->bay_idx];
        wz  = (int)s_row_world_z[ARCADE_ROWS - 1] - 52;
        wy  = (int)(s_ground_y - 12.0f + a->y_ofs);
        yaw = 2; /* face south toward player */
    } else if (a->kind == ACTOR_LADY_FROG) {
        /* Stand cleanly on top of the large log */
        wy  = (int)(s_river_y - 70.0f + a->y_ofs);
        yaw = (a->dir >= 0) ? 1 : 3;
    } else if (a->kind == ACTOR_LOG_SNAKE) {
        /* Slither cleanly on top of the large log */
        wy  = (int)(s_river_y - 70.0f + a->y_ofs);
    } else if (a->kind == ACTOR_MEDIAN_SNAKE) {
        wy  = (int)(s_ground_y - 14.0f + a->y_ofs);
    } else if (a->kind == ACTOR_OTTER) {
        wy  = (int)(s_river_y - 12.0f + a->y_ofs);
    }
    arcade_make_yaw_mat(&a->lwtrans, yaw, wx, wy, wz);
}

static int arcade_spawn_actor(ArcadeActorKind kind, int mof_id, int row, float x, float vx, float width, int dir) {
    int slot = -1;
    MR_MOF* mof = NULL;
    for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
        if (!s_actors[i].active) { slot = i; break; }
    }
    if (slot < 0) return -1;

    /* Bounds & NULL guard across full Map_mof_ptrs[192] */
    if (mof_id >= 0 && mof_id < (PROJECT_MAX_THEME_MOFS + PROJECT_MAX_GEN_MOFS)) {
        mof = Map_mof_ptrs[mof_id];
    }
    if (!mof && mof_id == MOF_ORG_CAR_ORANGE) {
        if (Map_mof_ptrs[MOF_ORG_TRUCK_GREEN])      mof = Map_mof_ptrs[MOF_ORG_TRUCK_GREEN];
        else if (Map_mof_ptrs[MOF_ORG_TRUCK_RED])   mof = Map_mof_ptrs[MOF_ORG_TRUCK_RED];
        else if (Map_mof_ptrs[MOF_ORG_CAR_PURPLE])  mof = Map_mof_ptrs[MOF_ORG_CAR_PURPLE];
    }
    if (!mof && kind == ACTOR_BONUS_FLY) {
        if (Map_mof_ptrs[MOF_ORG_GOLD_FROG]) mof = Map_mof_ptrs[MOF_ORG_GOLD_FROG];
        else if (Map_mof_ptrs[MOF_ORG_BABYFROG]) mof = Map_mof_ptrs[MOF_ORG_BABYFROG];
    }

    ArcadeActor* a = &s_actors[slot];
    memset(a, 0, sizeof(*a));
    a->active     = 1;
    a->kind       = kind;
    a->row        = row;
    a->parent_idx = -1;
    a->x          = x;
    a->vx         = vx;
    a->width      = width;
    a->dir        = dir;
    a->mof_id     = mof_id;
    arcade_update_actor_transform(a);
    a->prev_lwtrans = a->lwtrans;
    a->curr_lwtrans = a->lwtrans;

    if (kind == ACTOR_BONUS_FLY) {
        /* Real native 1997 PS1 3D sprite Bonus Fly (im_fly_200 / im_fly_200a) */
        a->api_item = MRCreate3DSprite((MR_FRAME*)&a->lwtrans, MR_OBJ_STATIC, s_arcade_fly_animlist);
        if (a->api_item) {
            MR_OBJECT* sp = (MR_OBJECT*)a->api_item;
            if (sp->ob_extra.ob_extra_sp_core) {
                sp->ob_extra.ob_extra_sp_core->sc_flags |= MR_SPF_NO_3D_ROTATION;
                sp->ob_extra.ob_extra_sp_core->sc_ot_offset = -16;
            }
            sp->ob_flags &= ~MR_OBJ_ACCEPT_LIGHTS_MASK;
            GameAddObjectToViewportsStoreInstances(sp, (MR_MESH_INST**)a->api_insts);
            a->is_anim = 0;
        }
        return slot;
    }

    if (mof) {
        if (mof->mm_flags & MR_MOF_ANIMATED) {
            a->api_item = MRAnimEnvSingleCreateWhole((MR_ANIM_HEADER*)mof, 0, MR_OBJ_STATIC, (MR_FRAME*)&a->lwtrans);
            if (a->api_item) {
                MRAnimEnvSingleSetAction((MR_ANIM_ENV*)a->api_item, 0);
                MRAnimEnvSingleSetCel((MR_ANIM_ENV*)a->api_item, 0);
                GameAddAnimEnvToViewportsStoreInstances((MR_ANIM_ENV*)a->api_item, (MR_ANIM_ENV_INST**)a->api_insts);
                a->is_anim = 1;
            }
        } else if (mof->mm_flags & MR_MOF_FLIPBOOK) {
            a->api_item = MRAnimEnvFlipbookCreateWhole(mof, MR_OBJ_STATIC, (MR_FRAME*)&a->lwtrans);
            if (a->api_item) {
                MRAnimEnvFlipbookSetAction((MR_ANIM_ENV*)a->api_item, 0);
                MRAnimEnvFlipbookSetCel((MR_ANIM_ENV*)a->api_item, 0);
                GameAddAnimEnvToViewportsStoreInstances((MR_ANIM_ENV*)a->api_item, (MR_ANIM_ENV_INST**)a->api_insts);
                a->is_anim = 2;
            }
        } else {
            a->api_item = MRCreateMesh(mof, (MR_FRAME*)&a->lwtrans, MR_OBJ_STATIC, NULL);
            if (a->api_item) {
                GameAddObjectToViewportsStoreInstances((MR_OBJECT*)a->api_item, (MR_MESH_INST**)a->api_insts);
                a->is_anim = 0;
            }
        }
    }
    return slot;
}

/* --------------------------------------------------------------------------
 * Native PS1 HUD & Baby Frog Checkpoint Synchronization
 * -------------------------------------------------------------------------- */
static void arcade_sync_hud_and_bays(void) {
    ArcadePlayerState* pl = &s_players[s_active_player];

    Sel_mode = SEL_MODE_ARCADE;
    Frogs[0].fr_score = (MR_ULONG)pl->score;
    Frogs[0].fr_lives = (MR_LONG)pl->lives;
    Game_map_timer    = (MR_LONG)((s_frog_timer_ticks + 1) / 2); /* 60Hz ticks -> 30Hz PS1 HUD ticks */
    if (Game_map_timer < 0) Game_map_timer = 0;

    if (Frogs[0].fr_hud_script) {
        (Frogs[0].fr_hud_script + HUD_ITEM_SCORE - 1)->hi_flags |= HUD_ITEM_REBUILD;
        (Frogs[0].fr_hud_script + HUD_ITEM_LIVES - 1)->hi_flags |= HUD_ITEM_REBUILD;
    }

    Checkpoints = 0;
    for (int b = 0; b < 5; b++) {
        int cp = s_bay_cp_id[b];
        int rescued = (pl->bays_mask & (1 << b)) ? 1 : 0;
        if (cp < 0 || cp >= GEN_MAX_CHECKPOINTS) continue;

        Checkpoint_data[cp].cp_flags &= ~GEN_CHECKPOINT_NO_HUD_UPDATE;
        Checkpoint_data[cp].cp_frog_collected_id = rescued ? 0 : -1;
        if (rescued) Checkpoints |= (1 << cp);

        /* Show waiting Baby Frog in unrescued bays; hide once rescued */
        if (Checkpoint_data[cp].cp_entity && Checkpoint_data[cp].cp_entity->en_live_entity) {
            LIVE_ENTITY* le = Checkpoint_data[cp].cp_entity->en_live_entity;
            if (le->le_api_item0) {
                MR_OBJECT* obj = NULL;
                if (le->le_flags & LIVE_ENTITY_ANIMATED) {
                    MR_ANIM_ENV* env = (MR_ANIM_ENV*)le->le_api_item0;
                    if (le->le_flags & LIVE_ENTITY_FLIPBOOK) {
                        if (env->ae_extra.ae_extra_env_flipbook)
                            obj = env->ae_extra.ae_extra_env_flipbook->ae_object;
                    } else if (env->ae_extra.ae_extra_env_single) {
                        obj = env->ae_extra.ae_extra_env_single->ae_object;
                    }
                } else {
                    obj = (MR_OBJECT*)le->le_api_item0;
                }
                if (obj) {
                    if (rescued) obj->ob_flags |=  MR_OBJ_NO_DISPLAY;
                    else         obj->ob_flags &= ~MR_OBJ_NO_DISPLAY;
                }
            }
        }
    }
}

static void arcade_add_score(int pts) {
    ArcadePlayerState* pl = &s_players[s_active_player];
    if (pts <= 0) return;
    pl->score += pts;
    if (!pl->bonus_life_awarded && pl->score >= ARCADE_EXTRA_LIFE_SCORE) {
        pl->bonus_life_awarded = 1;
        if (pl->lives < FROG_MAX_LIVES) pl->lives++;
        MRSNDPlaySound(SFX_GEN_EXTRA_LIFE, NULL, 0, 0);
        snprintf(s_bonus_popup_text, sizeof(s_bonus_popup_text), "1-UP! EXTRA FROG!");
        s_bonus_popup_timer = 110;
    }
    arcade_sync_hud_and_bays();
}

/* --------------------------------------------------------------------------
 * Player Frog Helpers
 * -------------------------------------------------------------------------- */
static float arcade_row_surface_y(float row_f) {
    /* Exact 1997 PS1 surface heights (-Y is UP): logs are thicker than turtles */
    if (row_f >= 6.5f && row_f <= 11.5f) {
        int r = (int)floorf(row_f + 0.5f);
        if (r == 7 || r == 10) {
            /* Turtle rows: ride turtle surface + follow diving turtle downward */
            return s_river_y - 46.0f + (s_frog_hopping ? 0.0f : s_frog_ride_y_ofs);
        }
        /* Log & crocodile rows: stand cleanly ON TOP of the 3D log cylinder */
        return s_river_y - 70.0f;
    }
    return s_ground_y;
}

static void arcade_sync_frog_transform(void) {
    if (!Frogs[0].fr_lwtrans) return;
    float row_f = s_frog_hopping
        ? (s_frog_hop_srow + (s_frog_hop_erow - s_frog_hop_srow) * ((float)s_frog_hop_tick / (float)ARCADE_HOP_TICKS))
        : (float)s_frog_row;
    float arc_y = 0.0f;
    float base_y = arcade_row_surface_y(row_f);
    if (s_frog_hopping) {
        float t = (float)s_frog_hop_tick / (float)ARCADE_HOP_TICKS;
        float sy = arcade_row_surface_y(s_frog_hop_srow);
        float ey = arcade_row_surface_y(s_frog_hop_erow);
        base_y = sy + (ey - sy) * t;
        arc_y  = -sinf(t * 3.14159265f) * 96.0f; /* crisp 1997 PS1 parabolic hop arc */
    }
    int wx = (int)arcade_tile_to_world_x(s_frog_x);
    int wz = (int)arcade_row_to_world_z(row_f);
    int wy = (int)(base_y + arc_y);

    arcade_make_yaw_mat(Frogs[0].fr_lwtrans, s_frog_dir, wx, wy, wz);
    Frogs[0].fr_pos.vx = wx << 16;
    Frogs[0].fr_pos.vy = wy << 16;
    Frogs[0].fr_pos.vz = wz << 16;
    if (Frogs[0].fr_api_item) {
        Win32InterpRefreshAnimLWTransforms((MR_ANIM_ENV*)Frogs[0].fr_api_item);
    }
}

static void arcade_respawn_frog(void) {
    s_frog_x           = 7.0f;
    s_frog_row         = 0;
    s_frog_dir         = FROG_DIRECTION_N;
    s_frog_hopping     = 0;
    s_frog_hop_tick    = 0;
    s_frog_hop_vx      = 0.0f;
    s_frog_ride_vx     = 0.0f;
    s_frog_has_lady    = 0;
    s_buffered_dir     = -1;
    s_frog_ride_y_ofs  = 0.0f;
    s_frog_on_turtle   = 0;
    s_frog_timer_ticks = ARCADE_TIMER_HALFS * 30;
    s_players[s_active_player].furthest_row = 0;

    Frogs[0].fr_mode  = FROG_MODE_STATIONARY;
    Frogs[0].fr_flags = FROG_ACTIVE;
    /* Clear FROG_ANIM_DO_NOT_OVERRIDE set by death animations (e.g. SQUISHED) so PANT applies! */
    Frogs[0].fr_anim_info.fi_flags = 0;
    FROG_ANIM_CLEAR_QUEUE(&Frogs[0].fr_anim_info);
    arcade_apply_player_frog_color();
    FrogRequestAnimation(&Frogs[0], FROG_ANIMATION_PANT, 0, 0);
    arcade_sync_frog_transform();
    arcade_sync_hud_and_bays();
    Win32InterpInvalidate();
    FroggerWin32_ResetInterpolation();
}

/* --------------------------------------------------------------------------
 * Stage Building (Exact 1981 Frogger Waves)
 * -------------------------------------------------------------------------- */
static void arcade_build_stage_actors(int stage_num) {
    int idx = stage_num - 1;
    if (idx < 0) idx = 0;
    if (idx > 4) idx = 4;
    const ArcadeStageParams* p = &s_stage_table[idx];

    arcade_clear_all_actors();

    /* Road Lanes (Rows 1..5) */
    static const int   road_mof[6]   = { 0, MOF_ORG_BULLDOZER, MOF_ORG_CAR_ORANGE, MOF_ORG_CAR_PURPLE, MOF_ORG_CAR_BLUE, MOF_ORG_LORRY };
    static const float road_w[6]     = { 0.0f, 1.05f, 1.05f, 1.05f, 1.05f, 2.05f };
    for (int r = 1; r <= 5; r++) {
        int n = p->count[r];
        float vx = p->speed[r];
        int dir = (vx >= 0.0f) ? 1 : -1;
        float spacing = ARCADE_WRAP_SPAN / (float)(n > 0 ? n : 1);
        for (int i = 0; i < n; i++) {
            float x = ARCADE_WRAP_MIN + spacing * (float)i + (float)(r * 1.1f);
            while (x >= ARCADE_WRAP_MAX) x -= ARCADE_WRAP_SPAN;
            arcade_spawn_actor(ACTOR_CAR, road_mof[r], r, x, vx, road_w[r], dir);
        }
    }

    /* Median Snake (Row 6, Stage 2+) */
    if (p->enable_snakes) {
        arcade_spawn_actor(ACTOR_MEDIAN_SNAKE, MOF_ORG_SNAKE, 6, 1.0f, 0.030f + 0.004f * (float)idx, 1.4f, 1);
    }

    /* River Row 7: 3-Turtle groups (left), 1 diving group */
    {
        int n = p->count[7];
        float vx = p->speed[7];
        float spacing = ARCADE_WRAP_SPAN / (float)(n > 0 ? n : 1);
        for (int i = 0; i < n; i++) {
            float x = ARCADE_WRAP_MIN + spacing * (float)i;
            int id = arcade_spawn_actor(ACTOR_TURTLE, MOF_ORG_TURTLE3, 7, x, vx, 2.95f, -1);
            if (id >= 0 && i == 0) {
                s_actors[id].diving = 1;
                s_actors[id].dive_phase = 0;
            }
        }
    }

    /* River Row 8: Small Logs (right, 3 tiles) */
    {
        int n = p->count[8];
        float vx = p->speed[8];
        float spacing = ARCADE_WRAP_SPAN / (float)(n > 0 ? n : 1);
        for (int i = 0; i < n; i++) {
            float x = ARCADE_WRAP_MIN + spacing * (float)i + 1.5f;
            while (x >= ARCADE_WRAP_MAX) x -= ARCADE_WRAP_SPAN;
            arcade_spawn_actor(ACTOR_LOG, MOF_ORG_LOG_SMALL, 8, x, vx, 2.95f, 1);
        }
    }

    /* River Row 9: Large Logs (left, 5.5 tiles) + Lady Frog + Log Snake (Stage 2+) */
    {
        int n = p->count[9];
        float vx = p->speed[9];
        float spacing = ARCADE_WRAP_SPAN / (float)(n > 0 ? n : 1);
        int first_log = -1;
        int second_log = -1;
        for (int i = 0; i < n; i++) {
            float x = ARCADE_WRAP_MIN + spacing * (float)i;
            int id = arcade_spawn_actor(ACTOR_LOG, MOF_ORG_LOG_LARGE, 9, x, vx, 5.4f, -1);
            if (i == 0) first_log = id;
            if (i == 1) second_log = id;
        }
        /* Lady Frog rides on log 0 */
        if (first_log >= 0) {
            int lf = arcade_spawn_actor(ACTOR_LADY_FROG, MOF_ORG_BABYFROG, 9, s_actors[first_log].x, vx, 0.9f, 1);
            if (lf >= 0) {
                s_actors[lf].parent_idx = first_log;
                s_actors[lf].timer = 0;
            }
        }
        /* Log Snake patrols on log 1 (Stage 2+) */
        if (p->enable_snakes && second_log >= 0) {
            int ls = arcade_spawn_actor(ACTOR_LOG_SNAKE, MOF_ORG_SNAKE, 9, s_actors[second_log].x, vx, 1.3f, 1);
            if (ls >= 0) {
                s_actors[ls].parent_idx = second_log;
                s_actors[ls].timer = 0;
            }
        }
    }

    /* River Row 10: 2-Turtle groups (right), 1 diving group */
    {
        int n = p->count[10];
        float vx = p->speed[10];
        float spacing = ARCADE_WRAP_SPAN / (float)(n > 0 ? n : 1);
        for (int i = 0; i < n; i++) {
            float x = ARCADE_WRAP_MIN + spacing * (float)i + 0.8f;
            while (x >= ARCADE_WRAP_MAX) x -= ARCADE_WRAP_SPAN;
            int id = arcade_spawn_actor(ACTOR_TURTLE, MOF_ORG_TURTLE2, 10, x, vx, 2.05f, 1);
            if (id >= 0 && i == 0) {
                s_actors[id].diving = 1;
                s_actors[id].dive_phase = 120;
            }
        }
    }

    /* River Row 11: Medium Logs (left, 4 tiles) + River Croc (Stage 2+) + Otter (Stage 2+) */
    {
        int n = p->count[11];
        float vx = p->speed[11];
        float spacing = ARCADE_WRAP_SPAN / (float)(n > 0 ? n : 1);
        int otter_target = -1;
        for (int i = 0; i < n; i++) {
            float x = ARCADE_WRAP_MIN + spacing * (float)i;
            if (p->enable_crocs && i == 0) {
                int c = arcade_spawn_actor(ACTOR_CROC, MOF_ORG_CROCODILE, 11, x, vx, 3.6f, -1);
                if (c >= 0) s_actors[c].timer = 0;
            } else {
                int lg = arcade_spawn_actor(ACTOR_LOG, MOF_ORG_LOG_MEDIUM, 11, x, vx, 3.85f, -1);
                if (otter_target < 0) otter_target = lg;
            }
        }
        if (p->enable_otter && otter_target >= 0) {
            float ox = s_actors[otter_target].x + 2.4f;
            int ot = arcade_spawn_actor(ACTOR_OTTER, MOF_ORG_BEAVER, 11, ox, vx * 1.15f, 0.9f, -1);
            if (ot >= 0) {
                s_actors[ot].parent_idx = otter_target;
                s_actors[ot].timer = 0;
            }
        }
    }

    s_fly_cooldown = 180;
    s_home_croc_cd = 260;
    Win32InterpInvalidate();
    FroggerWin32_ResetInterpolation();
}

/* --------------------------------------------------------------------------
 * ORG1 Coordinate Auto-Calibration & Retail Entity Suppression
 * -------------------------------------------------------------------------- */
static void arcade_calibrate_org1(void) {
    int i, j;
    int cp_ids[5] = { 0, 1, 2, 3, 4 };
    float cp_x[5];
    float cp_z_sum = 0.0f;
    int cp_found = 0;

    for (i = 0; i < 5; i++) {
        if (Checkpoint_data[i].cp_entity) {
            cp_x[i] = (float)Checkpoint_data[i].cp_position.vx;
            cp_z_sum += (float)Checkpoint_data[i].cp_position.vz;
            cp_found++;
        } else {
            cp_x[i] = (float)(-1280 + i * 640);
        }
    }

    /* Sort the 5 home bays left-to-right by world X */
    for (i = 0; i < 5; i++) {
        for (j = i + 1; j < 5; j++) {
            if (cp_x[j] < cp_x[i]) {
                float tx = cp_x[i]; cp_x[i] = cp_x[j]; cp_x[j] = tx;
                int tid = cp_ids[i]; cp_ids[i] = cp_ids[j]; cp_ids[j] = tid;
            }
        }
    }
    for (i = 0; i < 5; i++) {
        s_bay_cp_id[i]   = cp_ids[i];
        s_bay_world_x[i] = cp_x[i];
    }

    float start_z = (Map_general_header)
        ? (float)(Grid_base_z + Map_general_header->gh_start_z * Grid_zlen + (Grid_zlen >> 1))
        : (float)(Grid_base_z + (Grid_zlen >> 1));
    float home_z = (cp_found > 0) ? (cp_z_sum / (float)cp_found) : (start_z + 12.0f * (float)Grid_zlen);

    for (i = 0; i < ARCADE_ROWS; i++) {
        float t = (float)i / (float)(ARCADE_ROWS - 1);
        s_row_world_z[i] = start_z + (home_z - start_z) * t;
    }

    /* Map 14 arcade columns cleanly across the 5 sorted home bays */
    float span_bays = s_bay_world_x[4] - s_bay_world_x[0];
    if (span_bays > 512.0f) {
        /* 5 bays span 12 tiles (centers at cols 1, 4, 7, 10, 13 -> span = 12 tiles) */
        s_col_step_x = span_bays / 12.0f;
        s_col_left_x = s_bay_world_x[0] - 1.0f * s_col_step_x;
        for (i = 0; i < 5; i++) {
            s_bay_tile_x[i] = (s_bay_world_x[i] - s_col_left_x) / s_col_step_x;
        }
    } else {
        s_col_step_x = (Grid_xlen > 0) ? (float)Grid_xlen : 256.0f;
        s_col_left_x = -7.0f * s_col_step_x;
    }

    s_ground_y = (Frogs[0].fr_lwtrans) ? (float)Frogs[0].fr_lwtrans->t[1] : 0.0f;
    s_river_y  = s_ground_y + 36.0f;

    s_board_cx = (int)(s_col_left_x + 7.0f * s_col_step_x);
    s_board_cz = (int)((start_z + home_z) * 0.5f);
    s_board_hx = (int)(7.2f * s_col_step_x);
    s_board_hz = (int)(fabsf(home_z - start_z) * 0.56f);
    if (s_board_hx < 1280) s_board_hx = 1280;
    if (s_board_hz < 1280) s_board_hz = 1280;
    s_cal_valid = 1;

    printf("[FroggerArcade] Calibrated ORG1: start_z=%.1f home_z=%.1f col_step=%.1f bays=[%.0f,%.0f,%.0f,%.0f,%.0f]\n",
           start_z, home_z, s_col_step_x,
           s_bay_world_x[0], s_bay_world_x[1], s_bay_world_x[2], s_bay_world_x[3], s_bay_world_x[4]);
}

static void arcade_suppress_retail_org1_entities(void) {
    /* Kill all retail ORG1 path runners & non-checkpoint live entities so only
     * the 5 Baby Frog checkpoints and ORG1 stage geometry remain. */
    KillAllPathRunners();

    if (Map_entity_ptrs && Map_entity_header) {
        MR_ULONG n = Map_entity_header->eh_numentities;
        for (MR_ULONG i = 0; i < n; i++) {
            ENTITY* ent = Map_entity_ptrs[i];
            if (!ent) continue;
            FORM_BOOK* fb = ENTITY_GET_FORM_BOOK(ent);
            if (fb && (fb->fb_entity_type == ENTITY_TYPE_CHECKPOINT ||
                       fb->fb_entity_type == ENTITY_TYPE_MULTIPOINT)) {
                /* Keep the 5 Baby Frog home-bay checkpoints alive */
                continue;
            }
            if (ent->en_live_entity) {
                KillLiveEntity(ent->en_live_entity);
            }
            ent->en_flags |= (ENTITY_HIDDEN | ENTITY_NO_DISPLAY | ENTITY_NO_MOVEMENT | ENTITY_NO_COLLISION);
        }
    }
}

/* --------------------------------------------------------------------------
 * Game Flow Transitions
 * -------------------------------------------------------------------------- */
static void arcade_set_pause_allowed(int allowed) {
    if (allowed) Game_flags &= ~GAME_FLAG_NO_PAUSE_ALLOWED;
    else         Game_flags |=  GAME_FLAG_NO_PAUSE_ALLOWED;
}

static void arcade_begin_run(int num_players) {
    s_num_players   = (num_players == 2) ? 2 : 1;
    s_active_player = 0;
    for (int p = 0; p < 2; p++) {
        s_players[p].score              = 0;
        s_players[p].lives              = ARCADE_START_LIVES;
        s_players[p].stage              = 1;
        s_players[p].bays_mask          = 0;
        s_players[p].bonus_life_awarded = 0;
        s_players[p].furthest_row       = 0;
    }
    s_bonus_popup_timer = 0;
    arcade_build_stage_actors(1);
    arcade_respawn_frog();
    s_state       = ARCADE_STATE_STAGE_INTRO;
    s_state_timer = 75; /* 1.25s READY banner */
    arcade_set_pause_allowed(1);
    MRSNDPlaySound(SFX_GEN_FROG_CROAK, NULL, 0, 0);
}

static void arcade_trigger_death(ArcadeDeathKind kind) {
    s_last_death    = kind;
    s_frog_hopping  = 0;
    s_frog_has_lady = 0;
    s_state         = ARCADE_STATE_FROG_DYING;
    s_state_timer   = 75; /* 1.25s death animation */

    if (kind == DEATH_SQUISHED) {
        MRSNDPlaySound(SFX_GEN_FROG_SPLAT, NULL, 0, 0);
        FrogRequestAnimation(&Frogs[0], FROG_ANIMATION_SQUISHED, 0, 0);
    } else if (kind == DEATH_DROWN) {
        MRSNDPlaySound(SFX_GEN_FROG_SPLASH1, NULL, 0, 0);
        FrogRequestAnimation(&Frogs[0], FROG_ANIMATION_DROWN, 0, 0);
    } else if (kind == DEATH_BITTEN) {
        MRSNDPlaySound(SFX_ORG_FROG_CROC_MUNCH, NULL, 0, 0);
        FrogRequestAnimation(&Frogs[0], FROG_ANIMATION_BITTEN, 0, 0);
    } else {
        MRSNDPlaySound(SFX_MUSIC_TIMEOUT, NULL, 0, 0);
        FrogRequestAnimation(&Frogs[0], FROG_ANIMATION_TIMEOUT, 0, 0);
    }
}

static void arcade_advance_after_death(void) {
    ArcadePlayerState* pl = &s_players[s_active_player];
    if (pl->lives > 0) pl->lives--;
    arcade_sync_hud_and_bays();

    /* Check 2P Alternating turn swap */
    if (s_num_players == 2) {
        int other = 1 - s_active_player;
        if (s_players[other].lives > 0) {
            s_active_player = other;
            arcade_build_stage_actors(s_players[s_active_player].stage);
            arcade_respawn_frog();
            s_state       = ARCADE_STATE_STAGE_INTRO;
            s_state_timer = 85;
            return;
        }
    }

    if (pl->lives > 0) {
        arcade_respawn_frog();
        s_state = ARCADE_STATE_PLAYING;
        return;
    }

    /* Game Over for all players */
    s_state       = ARCADE_STATE_GAME_OVER;
    s_state_timer = 120;
    arcade_set_pause_allowed(0);
    MRSNDPlaySound(SFX_MUSIC_TIMEOUT, NULL, 0, 0);
}

static void arcade_enter_hiscore_or_view(void) {
    int best_p = 0;
    if (s_num_players == 2 && s_players[1].score > s_players[0].score) best_p = 1;
    int best_score = s_players[best_p].score;
    int rank = arcade_find_hs_rank(best_score);

    if (rank >= 0) {
        s_entry_rank       = rank;
        s_entry_score      = best_score;
        s_entry_stage      = s_players[best_p].stage;
        s_entry_player_idx = best_p;
        s_entry_cursor     = 0;
        memcpy(s_entry_chars, "AAA", 4);
        const Uint8* ks = SDL_GetKeyboardState(NULL);
        if (ks) memcpy(s_prev_keys, ks, sizeof(s_prev_keys));
        s_state = ARCADE_STATE_HISCORE_ENTRY;
    } else {
        s_hiscore_return_to = 1;
        s_hiscore_menu_sel  = 0;
        s_state = ARCADE_STATE_HISCORE_VIEW;
    }
    arcade_set_pause_allowed(0);
}

/* --------------------------------------------------------------------------
 * 60 Hz Arcade Simulation Tick
 * -------------------------------------------------------------------------- */
static void arcade_step_actors_60hz(void) {
    ArcadePlayerState* pl = &s_players[s_active_player];
    int st_idx = pl->stage - 1;
    if (st_idx < 0) st_idx = 0;
    if (st_idx > 4) st_idx = 4;
    const ArcadeStageParams* p = &s_stage_table[st_idx];

    int has_fly = 0, has_home_croc = 0;

    for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
        ArcadeActor* a = &s_actors[i];
        if (!a->active) continue;

        if (a->kind == ACTOR_CAR || a->kind == ACTOR_LOG || a->kind == ACTOR_TURTLE || a->kind == ACTOR_CROC) {
            a->x += a->vx;
            if (a->vx > 0.0f && a->x >= ARCADE_WRAP_MAX) a->x -= ARCADE_WRAP_SPAN;
            if (a->vx < 0.0f && a->x <  ARCADE_WRAP_MIN) a->x += ARCADE_WRAP_SPAN;

            if (a->kind == ACTOR_TURTLE && a->diving) {
                /* Smooth 1997 PS1 campaign sinking turtle cycle:
                 * surface (teal shell tint) -> smooth dive (0 -> +128) -> submerged -> smooth rise (+128 -> 0).
                 * Turtles stay visible underwater with deep blue-green tint (never pop invisible). */
                a->dive_phase = (a->dive_phase + 1) % p->dive_period;
                int dive_dur = 48;
                int rise_dur = 48;
                int sub_dur  = p->submerge_ticks;
                int dive_start = p->dive_period - (dive_dur + sub_dur + rise_dur);
                if (dive_start < 40) dive_start = 40;
                int sub_start  = dive_start + dive_dur;
                int rise_start = sub_start + sub_dur;

                if (a->dive_phase >= rise_start) {
                    float t = (float)(a->dive_phase - rise_start) / (float)rise_dur;
                    a->y_ofs = (1.0f - t) * 128.0f;
                    a->submerged = (a->y_ofs >= 96.0f) ? 1 : 0;
                    if (a->is_anim == 1 && a->api_item)
                        arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item, ACTION_TURTLE_SWIMMING);
                } else if (a->dive_phase >= sub_start) {
                    a->y_ofs = 128.0f;
                    a->submerged = 1;
                    if (a->is_anim == 1 && a->api_item)
                        arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item, ACTION_TURTLE_DIVING);
                } else if (a->dive_phase >= dive_start) {
                    float t = (float)(a->dive_phase - dive_start) / (float)dive_dur;
                    a->y_ofs = t * 128.0f;
                    a->submerged = (a->y_ofs >= 96.0f) ? 1 : 0;
                    if (a->is_anim == 1 && a->api_item)
                        arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item, ACTION_TURTLE_DIVING);
                } else {
                    a->y_ofs = 0.0f;
                    a->submerged = 0;
                    if (a->is_anim == 1 && a->api_item)
                        arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item, ACTION_TURTLE_SWIMMING);
                }

                /* Surface teal/blue-green tint transitioning smoothly to deep underwater blue (ent_sub.c style) */
                {
                    float d = a->y_ofs / 128.0f;
                    int cr = (int)(0x58 - d * 0x48);
                    int cg = (int)(0x98 - d * 0x58);
                    int cb = (int)(0xB8 + d * 0x28);
                    int ar = (int)(0x20 + d * 0x20);
                    int ag = (int)(0x58 - d * 0x18);
                    int ab = (int)(0x78 + d * 0x48);
                    arcade_set_actor_tint(a, 1, cr, cg, cb, ar, ag, ab);
                }
                arcade_set_actor_visible(a, 1);
            } else if (a->kind == ACTOR_CROC) {
                a->timer = (a->timer + 1) % 180;
                a->mouth_open = (a->timer >= 110) ? 1 : 0;
                if (a->is_anim == 1 && a->api_item) {
                    arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item,
                        a->mouth_open ? ORG_ACTION_CROCODILE_SNAPPING : ORG_ACTION_CROCODILE_SWIMMING);
                }
            }
        } else if (a->kind == ACTOR_MEDIAN_SNAKE) {
            a->x += a->vx;
            if (a->x > 13.0f) { a->x = 13.0f; a->vx = -fabsf(a->vx); a->dir = -1; }
            if (a->x <  1.0f) { a->x =  1.0f; a->vx =  fabsf(a->vx); a->dir =  1; }
            if (a->is_anim == 1 && a->api_item)
                arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item, ORG_C_ACTION_SNAKE_SLITHERING);
        } else if (a->kind == ACTOR_LOG_SNAKE && a->parent_idx >= 0 && s_actors[a->parent_idx].active) {
            ArcadeActor* lg = &s_actors[a->parent_idx];
            a->timer = (a->timer + 1) % 240;
            float phase = (a->timer < 120) ? ((float)a->timer / 120.0f) : ((float)(240 - a->timer) / 120.0f);
            a->dir = (a->timer < 120) ? 1 : -1;
            a->x = lg->x + (phase - 0.5f) * (lg->width - 1.4f);
            if (a->is_anim == 1 && a->api_item)
                arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item, ORG_C_ACTION_SNAKE_SLITHERING);
        } else if (a->kind == ACTOR_LADY_FROG) {
            if (a->collected) {
                arcade_set_actor_visible(a, 0);
                continue;
            }
            if (a->parent_idx >= 0 && s_actors[a->parent_idx].active) {
                ArcadeActor* lg = &s_actors[a->parent_idx];
                a->timer = (a->timer + 1) % 240;
                /* Sit calmly on log, then hop smoothly across log every 2 seconds */
                float hop_ofs = -1.0f;
                a->y_ofs = 0.0f;
                int hopping = 0;
                if (a->timer < 105) {
                    hop_ofs = -1.0f; a->dir = 1;
                } else if (a->timer < 120) {
                    float t = (float)(a->timer - 105) / 15.0f;
                    hop_ofs = -1.0f + 2.0f * t;
                    a->y_ofs = -sinf(t * 3.14159265f) * 44.0f;
                    a->dir = 1; hopping = 1;
                } else if (a->timer < 225) {
                    hop_ofs = +1.0f; a->dir = -1;
                } else {
                    float t = (float)(a->timer - 225) / 15.0f;
                    hop_ofs = +1.0f - 2.0f * t;
                    a->y_ofs = -sinf(t * 3.14159265f) * 44.0f;
                    a->dir = -1; hopping = 1;
                }
                a->x = lg->x + hop_ofs;
                /* Hold idle cel 0 when sitting still so Lady Frog doesn't animate frantically */
                if (!hopping && a->api_item) {
                    if (a->is_anim == 2)      MRAnimEnvFlipbookSetCel((MR_ANIM_ENV*)a->api_item, 0);
                    else if (a->is_anim == 1) MRAnimEnvSingleSetCel((MR_ANIM_ENV*)a->api_item, 0);
                }
            }
        } else if (a->kind == ACTOR_OTTER) {
            a->x += a->vx;
            if (a->vx < 0.0f && a->x < ARCADE_WRAP_MIN) a->x += ARCADE_WRAP_SPAN;
            a->timer = (a->timer + 1) % 120;
            a->y_ofs = (a->timer < 20) ? 28.0f : 0.0f;
            if (a->is_anim == 1 && a->api_item)
                arcade_set_anim_action_safe((MR_ANIM_ENV*)a->api_item, ORG_ACTION_BEAVER_SWIM);
        } else if (a->kind == ACTOR_BONUS_FLY) {
            has_fly = 1;
            a->timer--;
            a->y_ofs = sinf((float)s_arcade_frame * 0.14f) * 8.0f;
            if (a->timer <= 0 || (pl->bays_mask & (1 << a->bay_idx))) {
                arcade_destroy_actor(a);
                continue;
            }
        } else if (a->kind == ACTOR_HOME_CROC) {
            has_home_croc = 1;
            a->timer--;
            if (a->timer > 180) {
                float t = (float)(220 - a->timer) / 40.0f;
                a->y_ofs = (1.0f - t) * 70.0f; /* smoothly emerging */
            } else if (a->timer > 30) {
                a->y_ofs = 0.0f;  /* fully popped out (lethal) */
            } else {
                float t = (float)(30 - a->timer) / 30.0f;
                a->y_ofs = t * 70.0f; /* smoothly retreating */
            }
            if (a->timer <= 0 || (pl->bays_mask & (1 << a->bay_idx))) {
                arcade_destroy_actor(a);
                continue;
            }
        }

        arcade_update_actor_transform(a);
    }

    /* Spawn Bonus Fly in a random open bay */
    if (!has_fly) {
        s_fly_cooldown--;
        if (s_fly_cooldown <= 0) {
            int open_bays[5], open_cnt = 0;
            for (int b = 0; b < 5; b++) {
                if (!(pl->bays_mask & (1 << b))) open_bays[open_cnt++] = b;
            }
            if (open_cnt > 0) {
                int bay = open_bays[rand() % open_cnt];
                int f = arcade_spawn_actor(ACTOR_BONUS_FLY, MOF_ORG_GOLD_FROG, 12, s_bay_tile_x[bay], 0.0f, 0.8f, 1);
                if (f >= 0) {
                    s_actors[f].bay_idx = bay;
                    s_actors[f].timer = 270; /* 4.5s */
                    arcade_update_actor_transform(&s_actors[f]);
                    s_actors[f].prev_lwtrans = s_actors[f].lwtrans;
                    s_actors[f].curr_lwtrans = s_actors[f].lwtrans;
                }
            }
            s_fly_cooldown = 360 + (rand() % 180);
        }
    }

    /* Spawn Home-Bay Croc Head on Stage 2+ */
    if (p->enable_crocs && !has_home_croc) {
        s_home_croc_cd--;
        if (s_home_croc_cd <= 0) {
            int open_bays[5], open_cnt = 0;
            for (int b = 0; b < 5; b++) {
                if (!(pl->bays_mask & (1 << b))) open_bays[open_cnt++] = b;
            }
            if (open_cnt > 0) {
                int bay = open_bays[rand() % open_cnt];
                int c = arcade_spawn_actor(ACTOR_HOME_CROC, MOF_ORG_CROCHEAD, 12, s_bay_tile_x[bay], 0.0f, 0.9f, 1);
                if (c >= 0) {
                    s_actors[c].bay_idx = bay;
                    s_actors[c].timer = 220;
                    arcade_update_actor_transform(&s_actors[c]);
                    s_actors[c].prev_lwtrans = s_actors[c].lwtrans;
                    s_actors[c].curr_lwtrans = s_actors[c].lwtrans;
                }
            }
            s_home_croc_cd = 320 + (rand() % 200);
        }
    }
}

static void arcade_check_home_bay_landing(void) {
    ArcadePlayerState* pl = &s_players[s_active_player];
    int hit_bay = -1;
    for (int b = 0; b < 5; b++) {
        if (fabsf(s_frog_x - s_bay_tile_x[b]) <= 0.72f) {
            hit_bay = b;
            break;
        }
    }

    /* Bush / divider or already-rescued bay -> lethal! */
    if (hit_bay < 0 || (pl->bays_mask & (1 << hit_bay))) {
        arcade_trigger_death(DEATH_DROWN);
        return;
    }

    /* Check Home-Bay Crocodile Head hazard & Bonus Fly */
    int caught_fly = 0;
    for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
        ArcadeActor* a = &s_actors[i];
        if (!a->active || a->bay_idx != hit_bay) continue;
        if (a->kind == ACTOR_HOME_CROC && a->timer > 30 && a->timer <= 180) {
            arcade_trigger_death(DEATH_BITTEN);
            return;
        }
        if (a->kind == ACTOR_BONUS_FLY) {
            caught_fly = 1;
            arcade_destroy_actor(a);
        }
    }

    /* Rescue Baby Frog in this home bay! */
    pl->bays_mask |= (1 << hit_bay);
    s_frog_x = s_bay_tile_x[hit_bay];
    s_frog_row = 12;

    int half_secs_left = s_frog_timer_ticks / 30;
    if (half_secs_left < 0) half_secs_left = 0;
    int bonus = 50 + half_secs_left * 10;
    if (caught_fly) {
        bonus += 200;
        MRSNDPlaySound(SFX_GEN_FROG_FLY_GULP, NULL, 0, 0);
    }
    if (s_frog_has_lady) {
        bonus += 200;
        s_frog_has_lady = 0;
    }

    arcade_add_score(bonus);
    arcade_sync_frog_transform();
    FrogRequestAnimation(&Frogs[0], FROG_ANIMATION_COMPLETE, 0, 0);

    if (pl->bays_mask == 0x1F) {
        /* All 5 Baby Frogs rescued! Stage Clear +1000 */
        arcade_add_score(1000);
        MRSNDPlaySound(SFX_MUSIC_LEVEL_COMPLETE, NULL, 0, 0);
        snprintf(s_bonus_popup_text, sizeof(s_bonus_popup_text), "STAGE %d CLEAR! +1000", pl->stage);
        s_bonus_popup_timer = 115;
        s_state       = ARCADE_STATE_STAGE_CLEAR;
        s_state_timer = 115;
    } else {
        MRSNDPlaySound(SFX_MUSIC_TARGET_COMPLETE, NULL, 0, 0);
        if (caught_fly)
            snprintf(s_bonus_popup_text, sizeof(s_bonus_popup_text), "FLY BONUS! +%d", bonus);
        else
            snprintf(s_bonus_popup_text, sizeof(s_bonus_popup_text), "BABY FROG SAVED! +%d", bonus);
        s_bonus_popup_timer = 65;
        s_state       = ARCADE_STATE_BAY_RESCUE;
        s_state_timer = 50;
    }
}

static void arcade_step_playing_60hz(void) {
    ArcadePlayerState* pl = &s_players[s_active_player];

    /* 30-second frog timer */
    s_frog_timer_ticks--;
    if (s_frog_timer_ticks <= 0) {
        s_frog_timer_ticks = 0;
        arcade_sync_hud_and_bays();
        arcade_trigger_death(DEATH_TIMEOUT);
        return;
    }
    Game_map_timer = (MR_LONG)((s_frog_timer_ticks + 1) / 2);

    /* Advance ongoing hop */
    int just_carried_vx = 0;
    if (s_frog_hopping) {
        s_frog_hop_tick++;
        if (s_frog_hop_vx != 0.0f) {
            s_frog_hop_sx += s_frog_hop_vx;
            s_frog_hop_ex += s_frog_hop_vx;
        }
        float t = (float)s_frog_hop_tick / (float)ARCADE_HOP_TICKS;
        s_frog_x = s_frog_hop_sx + (s_frog_hop_ex - s_frog_hop_sx) * t;
        if (s_frog_hop_tick >= ARCADE_HOP_TICKS) {
            s_frog_hopping = 0;
            just_carried_vx = (s_frog_hop_vx != 0.0f);
            s_frog_hop_vx = 0.0f;
            s_frog_x = s_frog_hop_ex;
            s_frog_row = (int)s_frog_hop_erow;
            if (s_frog_row > pl->furthest_row && s_frog_row < 12) {
                pl->furthest_row = s_frog_row;
                arcade_add_score(10);
            }
            if (s_frog_row == 12) {
                arcade_check_home_bay_landing();
                return;
            }
        }
    }

    /* Check collisions & river riding when stationary */
    if (!s_frog_hopping) {
        if (s_frog_row <= 6) {
            s_frog_ride_vx = 0.0f;
        }
        if (s_frog_row >= 1 && s_frog_row <= 5) {
            /* Road collision */
            for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
                ArcadeActor* a = &s_actors[i];
                if (!a->active || a->kind != ACTOR_CAR || a->row != s_frog_row) continue;
                if (fabsf(s_frog_x - a->x) < (a->width * 0.5f + 0.32f)) {
                    arcade_trigger_death(DEATH_SQUISHED);
                    return;
                }
            }
        } else if (s_frog_row == 6) {
            /* Median snake collision */
            for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
                ArcadeActor* a = &s_actors[i];
                if (!a->active || a->kind != ACTOR_MEDIAN_SNAKE) continue;
                if (fabsf(s_frog_x - a->x) < 0.72f) {
                    MRSNDPlaySound(SFX_ORG_SNAKE_HISS, NULL, 0, 0);
                    arcade_trigger_death(DEATH_BITTEN);
                    return;
                }
            }
        } else if (s_frog_row >= 7 && s_frog_row <= 11) {
            /* River riding: must stand on a log, surfaced turtle, or croc body */
            int on_platform = 0;
            float plat_vx = 0.0f;
            for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
                ArcadeActor* a = &s_actors[i];
                if (!a->active || a->row != s_frog_row) continue;

                if (a->kind == ACTOR_LOG) {
                    if (fabsf(s_frog_x - a->x) <= (a->width * 0.5f + 0.12f)) {
                        on_platform = 1;
                        plat_vx = a->vx;
                    }
                } else if (a->kind == ACTOR_TURTLE) {
                    if (!a->submerged && fabsf(s_frog_x - a->x) <= (a->width * 0.5f + 0.10f)) {
                        on_platform = 1;
                        plat_vx = a->vx;
                        s_frog_ride_y_ofs = a->y_ofs;
                        s_frog_on_turtle  = 1;
                    }
                } else if (a->kind == ACTOR_CROC) {
                    if (fabsf(s_frog_x - a->x) <= (a->width * 0.5f + 0.10f)) {
                        /* Head is on the leading edge (left when dir == -1) */
                        float head_x = a->x + (float)a->dir * (a->width * 0.35f);
                        if (a->mouth_open && fabsf(s_frog_x - head_x) < 0.65f) {
                            arcade_trigger_death(DEATH_BITTEN);
                            return;
                        }
                        on_platform = 1;
                        plat_vx = a->vx;
                    }
                } else if (a->kind == ACTOR_LOG_SNAKE) {
                    if (fabsf(s_frog_x - a->x) < 0.62f) {
                        MRSNDPlaySound(SFX_ORG_SNAKE_HISS, NULL, 0, 0);
                        arcade_trigger_death(DEATH_BITTEN);
                        return;
                    }
                } else if (a->kind == ACTOR_OTTER) {
                    if (fabsf(s_frog_x - a->x) < 0.62f) {
                        arcade_trigger_death(DEATH_BITTEN);
                        return;
                    }
                } else if (a->kind == ACTOR_LADY_FROG && !a->collected) {
                    if (fabsf(s_frog_x - a->x) < 0.70f) {
                        a->collected = 1;
                        s_frog_has_lady = 1;
                        MRSNDPlaySound(SFX_GEN_BABY_FROG, NULL, 0, 0);
                        snprintf(s_bonus_popup_text, sizeof(s_bonus_popup_text), "LADY FROG! +200 AT HOME");
                        s_bonus_popup_timer = 75;
                    }
                }
            }

            if (!on_platform) {
                s_frog_ride_vx = 0.0f;
                arcade_trigger_death(DEATH_DROWN);
                return;
            }
            s_frog_ride_vx = plat_vx;
            if (!just_carried_vx) {
                s_frog_x += plat_vx;
            }
            {
                float wx = arcade_tile_to_world_x(s_frog_x);
                float void_margin = s_col_step_x * 0.90f; /* completely surrounded by black void */
                float left_void  = (Grid_xnum > 0 && Grid_xlen > 0)
                                   ? ((float)Grid_base_x - void_margin)
                                   : arcade_tile_to_world_x(-2.4f);
                float right_void = (Grid_xnum > 0 && Grid_xlen > 0)
                                   ? ((float)(Grid_base_x + Grid_xnum * Grid_xlen) + void_margin)
                                   : arcade_tile_to_world_x(ARCADE_COLS + 2.4f);
                if (wx < left_void || wx > right_void) {
                    arcade_trigger_death(DEATH_DROWN);
                    return;
                }
            }
        }
    }

    arcade_sync_frog_transform();
}

static void arcade_try_start_hop(int dir) {
    int dr = 0;
    float dx = 0.0f;
    if      (dir == FROG_DIRECTION_N) dr =  1;
    else if (dir == FROG_DIRECTION_S) dr = -1;
    else if (dir == FROG_DIRECTION_W) dx = -1.0f;
    else if (dir == FROG_DIRECTION_E) dx =  1.0f;
    else return;

    int next_row = s_frog_row + dr;
    float next_x = s_frog_x + dx;
    if (next_row < 0 || next_row >= ARCADE_ROWS) return;

    if (next_row <= 6) {
        /* Land rows (curb, road, median): snap cleanly to discrete 1..13 column grid */
        float base_col = floorf(s_frog_x + 0.5f);
        next_x = base_col + dx;
        if (dx != 0.0f && (next_x < 1.0f || next_x > (ARCADE_COLS - 1.0f))) return;
        if (next_x < 1.0f) next_x = 1.0f;
        if (next_x > (ARCADE_COLS - 1.0f)) next_x = ARCADE_COLS - 1.0f;
    } else {
        if (dx != 0.0f && (next_x < 0.25f || next_x > (ARCADE_COLS - 0.25f))) return;
        if (dr != 0) {
            if (next_x < 0.35f) next_x = 0.35f;
            if (next_x > (ARCADE_COLS - 0.35f)) next_x = ARCADE_COLS - 0.35f;
        }
    }

    s_frog_dir        = dir;
    s_frog_hopping    = 1;
    s_frog_hop_tick   = 0;
    s_frog_hop_sx     = s_frog_x;
    s_frog_hop_ex     = next_x;
    /* Carry platform velocity when hopping left/right along the same moving river row
     * so Frogger stays locked to the turtle/log slots with zero relative drift. */
    s_frog_hop_vx     = (dr == 0 && s_frog_row >= 7 && s_frog_row <= 11) ? s_frog_ride_vx : 0.0f;
    s_frog_hop_srow   = (float)s_frog_row;
    s_frog_hop_erow   = (float)next_row;
    s_frog_ride_y_ofs = 0.0f;
    s_frog_on_turtle  = 0;
    MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
    FrogRequestAnimation(&Frogs[0], FROG_ANIMATION_HOP, 0, 0);
}

static void arcade_poll_frog_input(void) {
    if (s_state != ARCADE_STATE_PLAYING) return;

    int port = (s_num_players == 2 && s_active_player == 1) ? 1 : 0;
    int up    = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_UP)    || (port == 1 && MR_CHECK_PAD_HELD(Frog_input_ports[1], FR_UP));
    int down  = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_DOWN)  || (port == 1 && MR_CHECK_PAD_HELD(Frog_input_ports[1], FR_DOWN));
    int left  = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_LEFT)  || (port == 1 && MR_CHECK_PAD_HELD(Frog_input_ports[1], FR_LEFT));
    int right = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_RIGHT) || (port == 1 && MR_CHECK_PAD_HELD(Frog_input_ports[1], FR_RIGHT));

    int trig_u = up    && !s_frog_prev_up;
    int trig_d = down  && !s_frog_prev_down;
    int trig_l = left  && !s_frog_prev_left;
    int trig_r = right && !s_frog_prev_right;
    s_frog_prev_up = up; s_frog_prev_down = down; s_frog_prev_left = left; s_frog_prev_right = right;

    int req_dir = -1;
    if      (trig_u) req_dir = FROG_DIRECTION_N;
    else if (trig_d) req_dir = FROG_DIRECTION_S;
    else if (trig_l) req_dir = FROG_DIRECTION_W;
    else if (trig_r) req_dir = FROG_DIRECTION_E;

    if (s_frog_hopping) {
        if (req_dir >= 0) s_buffered_dir = req_dir;
        return;
    }

    if (req_dir < 0 && s_buffered_dir >= 0) {
        req_dir = s_buffered_dir;
    }
    s_buffered_dir = -1;
    if (req_dir >= 0) {
        arcade_try_start_hop(req_dir);
    }
}

/* --------------------------------------------------------------------------
 * UI Input Handling (Title Prompt, High Score Entry, High Score View)
 * -------------------------------------------------------------------------- */
static void arcade_poll_menu_input(void) {
    int up      = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_UP);
    int down    = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_DOWN);
    int left    = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_LEFT);
    int right   = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_RIGHT);
    int confirm = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_GO);
    int back    = MR_CHECK_PAD_HELD(Frog_input_ports[0], FR_TONGUE);

    const Uint8* ks = PsyX_IsWindowFocused() ? SDL_GetKeyboardState(NULL) : NULL;
    if (ks) {
        if (ks[SDL_SCANCODE_ESCAPE]) back = 1;
        if (ks[SDL_SCANCODE_RETURN] && !(ks[SDL_SCANCODE_LALT] || ks[SDL_SCANCODE_RALT])) confirm = 1;
    }

    int tu = up      && !s_ui_prev_up;
    int td = down    && !s_ui_prev_down;
    int tl = left    && !s_ui_prev_left;
    int tr = right   && !s_ui_prev_right;
    int tc = confirm && !s_ui_prev_confirm;
    int tb = back    && !s_ui_prev_back;

    s_ui_prev_up = up; s_ui_prev_down = down; s_ui_prev_left = left;
    s_ui_prev_right = right; s_ui_prev_confirm = confirm; s_ui_prev_back = back;

    if (s_state == ARCADE_STATE_TITLE_PROMPT) {
        if (tu) { s_title_sel = (s_title_sel + 3) % 4; MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0); }
        if (td) { s_title_sel = (s_title_sel + 1) % 4; MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0); }

        int lclick = UI_MouseLeftClicked();
        for (int i = 0; i < 4; i++) {
            if (UI_MouseHit(310.0f, 224.0f + (float)i * 46.0f, 340.0f, 38.0f)) {
                if ((UI_MouseMoved() || lclick) && s_title_sel != i) {
                    s_title_sel = i;
                    MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
                }
                if (lclick) { UI_MouseConsumeClick(); tc = 1; }
            }
        }

        if (tb) {
            s_exit_requested = 1;
            return;
        }
        if (tc) {
            if (s_title_sel == 0)      arcade_begin_run(1);
            else if (s_title_sel == 1) arcade_begin_run(2);
            else if (s_title_sel == 2) {
                arcade_load_highscores();
                s_hiscore_return_to = 0;
                s_state = ARCADE_STATE_HISCORE_VIEW;
                MRSNDPlaySound(SFX_GEN_FROG_CROAK, NULL, 0, 0);
            } else {
                s_exit_requested = 1;
            }
        }
    } else if (s_state == ARCADE_STATE_HISCORE_ENTRY) {
        /* Keyboard A-Z + Backspace + Enter (guarded by PsyX_IsWindowFocused + Alt+Enter check) */
        if (ks) {
            for (int sc = SDL_SCANCODE_A; sc <= SDL_SCANCODE_Z; sc++) {
                if (ks[sc] && !s_prev_keys[sc]) {
                    s_entry_chars[s_entry_cursor] = (char)('A' + (sc - SDL_SCANCODE_A));
                    if (s_entry_cursor < 2) s_entry_cursor++;
                    MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
                }
            }
            if (ks[SDL_SCANCODE_BACKSPACE] && !s_prev_keys[SDL_SCANCODE_BACKSPACE]) {
                if (s_entry_cursor > 0) s_entry_cursor--;
                MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
            }
            memcpy(s_prev_keys, ks, sizeof(s_prev_keys));
        }

        if (tu) {
            s_entry_chars[s_entry_cursor] = (s_entry_chars[s_entry_cursor] == 'Z') ? 'A' : (char)(s_entry_chars[s_entry_cursor] + 1);
            MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
        }
        if (td) {
            s_entry_chars[s_entry_cursor] = (s_entry_chars[s_entry_cursor] == 'A') ? 'Z' : (char)(s_entry_chars[s_entry_cursor] - 1);
            MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
        }
        if (tl && s_entry_cursor > 0) { s_entry_cursor--; MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0); }
        if (tr && s_entry_cursor < 2) { s_entry_cursor++; MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0); }

        if (tc) {
            arcade_insert_highscore(s_entry_rank, s_entry_chars, s_entry_score, s_entry_stage);
            MRSNDPlaySound(SFX_MUSIC_TARGET_COMPLETE, NULL, 0, 0);
            s_hiscore_return_to = 1;
            s_hiscore_menu_sel  = 0;
            s_state = ARCADE_STATE_HISCORE_VIEW;
        }
    } else if (s_state == ARCADE_STATE_HISCORE_VIEW) {
        if (s_hiscore_return_to == 0) {
            if (tc || tb || UI_MouseLeftClicked()) {
                UI_MouseConsumeClick();
                s_state = ARCADE_STATE_TITLE_PROMPT;
                MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
            }
        } else {
            if (tl || tr || tu || td) {
                s_hiscore_menu_sel = 1 - s_hiscore_menu_sel;
                MRSNDPlaySound(SFX_GEN_FROG_HOP, NULL, 0, 0);
            }
            int lclick = UI_MouseLeftClicked();
            if (UI_MouseHit(250.0f, 444.0f, 210.0f, 38.0f)) {
                s_hiscore_menu_sel = 0;
                if (lclick) { UI_MouseConsumeClick(); tc = 1; }
            } else if (UI_MouseHit(500.0f, 444.0f, 210.0f, 38.0f)) {
                s_hiscore_menu_sel = 1;
                if (lclick) { UI_MouseConsumeClick(); tc = 1; }
            }
            if (tb) {
                s_exit_requested = 1;
            } else if (tc) {
                if (s_hiscore_menu_sel == 0) arcade_begin_run(s_num_players);
                else s_exit_requested = 1;
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * Public API Implementation
 * -------------------------------------------------------------------------- */
void FroggerArcade_RequestStart(void) {
    arcade_load_highscores();
    s_arcade_active  = 1;
    s_exit_requested = 0;
    s_title_sel      = 0;
    s_state          = ARCADE_STATE_TITLE_PROMPT;
}

void FroggerArcade_ShutdownSession(void) {
    s_arcade_active  = 0;
    s_exit_requested = 0;
    s_state          = ARCADE_STATE_INACTIVE;
    s_cal_valid      = 0;
}

int FroggerArcade_IsActive(void) {
    return s_arcade_active;
}

int FroggerArcade_ConsumeExitRequest(void) {
    if (!s_exit_requested) return 0;
    s_exit_requested = 0;
    return 1;
}

void FroggerArcade_SetBootFlag(int enabled) {
    s_boot_arcade_flag = enabled ? 1 : 0;
}

int FroggerArcade_HasBootFlag(void) {
    return s_boot_arcade_flag;
}

void FroggerArcade_SetBootStage(int stage) {
    s_boot_arcade_stage = (stage >= 1 && stage <= 99) ? stage : 1;
}

int FroggerArcade_GetActivePlayerIndex(void) {
    return s_active_player;
}

void FroggerArcade_OnMapLoaded(void) {
    if (!s_arcade_active) return;
    arcade_load_highscores();
    arcade_calibrate_org1();
    arcade_suppress_retail_org1_entities();

    s_tick_accum   = 0.0;
    s_arcade_frame = 0;
    s_num_players  = 1;
    s_active_player = 0;
    int start_stage = (s_boot_arcade_flag && s_boot_arcade_stage > 1) ? s_boot_arcade_stage : 1;
    for (int p = 0; p < 2; p++) {
        s_players[p].score = 0;
        s_players[p].lives = ARCADE_START_LIVES;
        s_players[p].stage = start_stage;
        s_players[p].bays_mask = 0;
        s_players[p].bonus_life_awarded = 0;
        s_players[p].furthest_row = 0;
    }

    /* Save Player 1's Classic Green frog env and create Player 2's Cyan MP4 frog env sharing fr_lwtrans */
    s_p1_frog_env = (MR_ANIM_ENV*)Frogs[0].fr_api_item;
    s_p2_cyan_env = NULL;
    memset(s_p2_cyan_insts, 0, sizeof(s_p2_cyan_insts));
    if (s_p1_frog_env && Frogs[0].fr_lwtrans) {
        MR_ANIM_HEADER* cyan_hdr = (MR_ANIM_HEADER*)FrogCustom_CreateCyanFrogAnimHeader();
        if (cyan_hdr) {
            s_p2_cyan_env = MRAnimEnvSingleCreateWhole(cyan_hdr, 0, MR_OBJ_STATIC, (MR_FRAME*)Frogs[0].fr_lwtrans);
            if (s_p2_cyan_env) {
                MRAnimEnvSingleCreateLWTransforms(s_p2_cyan_env);
                MRAnimEnvSingleSetPartFlags(s_p2_cyan_env, THROAT, MR_ANIM_PART_TRANSFORM_PART_SPACE);
                MRAnimEnvSingleSetImportedTransform(s_p2_cyan_env, THROAT, &Frogs[0].fr_croak_scale_matrix);
                s_p2_cyan_env->ae_special_flags |= MR_ANIM_ENV_DISPLAY_LIMITED_PARTS;
                MRAnimEnvSingleClearPartFlags(s_p2_cyan_env, THROAT, MR_ANIM_PART_DISPLAY);
                MRAnimEnvSingleSetAction(s_p2_cyan_env, 0);
                MRAnimEnvSingleSetCel(s_p2_cyan_env, 0);
                GameAddAnimEnvToViewportsStoreInstances(s_p2_cyan_env, (MR_ANIM_ENV_INST**)s_p2_cyan_insts);
                arcade_set_env_visible(s_p2_cyan_env, 0);
            }
        }
    }

    arcade_build_stage_actors(start_stage);
    arcade_respawn_frog();

    /* Boot-arcade CLI flag starts directly in Stage 1 for automated QA / Visual Scout */
    if (s_boot_arcade_flag) {
        s_boot_arcade_flag = 0;
        s_state       = ARCADE_STATE_PLAYING;
        s_state_timer = 0;
        arcade_set_pause_allowed(1);
    } else {
        s_state       = ARCADE_STATE_TITLE_PROMPT;
        s_state_timer = 0;
        arcade_set_pause_allowed(0);
    }
    s_ui_prev_confirm = 1; /* debounce the Main Menu confirm press */

    /* Create native PS1 top-centered HI SCORE text areas + subtractive dark backdrop matching 1 UP */
    if (Game_viewporth && Game_font_infos[GAME_FONT_STANDARD]) {
        int hw = 72;
        int hx = (Game_display_width - hw) >> 1;
        int hy = (Frogs[0].fr_hud_script) ? (int)Frogs[0].fr_hud_script[0].hi_y : 12;
        s_hi_label_ta  = MRAllocateTextArea(NULL, Game_font_infos[GAME_FONT_STANDARD], Game_viewporth, 20, hx, hy,     hw, 8);
        s_hi_digits_ta = MRAllocateTextArea(NULL, Game_font_infos[GAME_FONT_STANDARD], Game_viewporth, 20, hx, hy + 8, hw, 8);
        if (s_hi_label_ta && s_hi_digits_ta) {
            MRBuildText(s_hi_label_ta, s_hi_label_ptrs, MR_FONT_COLOUR_WHITE);
            s_hi_label_ta->ta_display  = FALSE;
            s_hi_digits_ta->ta_display = FALSE;
            for (int j = 0; j < 2; j++) {
                setPolyF4(&s_hi_bg_f[j]);
                setRGB0(&s_hi_bg_f[j], 0x40, 0x40, 0x40);
                setSemiTrans(&s_hi_bg_f[j], 1);
                s_hi_bg_f[j].x0 = (short)(hx - 5);
                s_hi_bg_f[j].y0 = (short)(hy - 5);
                s_hi_bg_f[j].x1 = (short)(hx + hw + 5);
                s_hi_bg_f[j].y1 = s_hi_bg_f[j].y0;
                s_hi_bg_f[j].x2 = s_hi_bg_f[j].x0;
                s_hi_bg_f[j].y2 = (short)(hy + 16 + 5);
                s_hi_bg_f[j].x3 = s_hi_bg_f[j].x1;
                s_hi_bg_f[j].y3 = s_hi_bg_f[j].y2;
                SetupABRChangeFT3(&s_hi_bg_ft[j], 2);
            }
            s_hi_last_shown = -1;
            s_hi_hud_ready  = 1;
        }
    }

    arcade_sync_hud_and_bays();
}

void FroggerArcade_OnMapUnload(void) {
    if (s_p1_frog_env) {
        arcade_set_env_visible(s_p1_frog_env, 1);
        Frogs[0].fr_api_item = s_p1_frog_env;
        s_p1_frog_env = NULL;
    }
    if (s_p2_cyan_env) {
        MRAnimEnvDestroyByDisplay(s_p2_cyan_env);
        s_p2_cyan_env = NULL;
    }
    memset(s_p2_cyan_insts, 0, sizeof(s_p2_cyan_insts));
    FrogCustom_DestroyCyanFrogAnimHeader();
    if (s_hi_label_ta)  { MRFreeTextArea(s_hi_label_ta);  s_hi_label_ta  = NULL; }
    if (s_hi_digits_ta) { MRFreeTextArea(s_hi_digits_ta); s_hi_digits_ta = NULL; }
    s_hi_hud_ready  = 0;
    s_hi_last_shown = -1;
    arcade_clear_all_actors();
    s_cal_valid = 0;
}

void FroggerArcade_UpdateNativeHud(void) {
    if (!s_hi_hud_ready || !s_hi_label_ta || !s_hi_digits_ta || !Game_viewporth) return;
    int show = (s_arcade_active && Game_running &&
                (s_state == ARCADE_STATE_PLAYING || s_state == ARCADE_STATE_STAGE_INTRO ||
                 s_state == ARCADE_STATE_BAY_RESCUE || s_state == ARCADE_STATE_FROG_DYING ||
                 s_state == ARCADE_STATE_STAGE_CLEAR));
    s_hi_label_ta->ta_display  = show ? TRUE : FALSE;
    s_hi_digits_ta->ta_display = show ? TRUE : FALSE;
    if (!show) return;

    int cur_score = s_players[s_active_player].score;
    int hi = s_highscores[0].score;
    if (cur_score > hi) hi = cur_score;
    if (hi != s_hi_last_shown) {
        s_hi_last_shown    = hi;
        s_hi_digits_val[0] = (MR_ULONG)hi;
        MRBuildText(s_hi_digits_ta, s_hi_digits_ptrs, MR_FONT_COLOUR_WHITE);
    }
    addPrim(Game_viewporth->vp_work_ot + Game_viewporth->vp_ot_size - 1, &s_hi_bg_f[MRFrame_index]);
    addPrim(Game_viewporth->vp_work_ot + Game_viewporth->vp_ot_size - 1, &s_hi_bg_ft[MRFrame_index]);
}

void FroggerArcade_RestartGame(void) {
    if (!s_arcade_active) return;
    arcade_begin_run(s_num_players);
}

void FroggerArcade_Tick(void) {
    if (!s_arcade_active) return;

    double hz = (g_frogger_cfg.logic_hz == 25) ? 25.0 : 30.0;
    s_tick_accum += 60.0 / hz;

    /* Menu / Prompt states still animate the live 3D ORG1 stage in the background! */
    if (s_state == ARCADE_STATE_TITLE_PROMPT ||
        s_state == ARCADE_STATE_HISCORE_ENTRY ||
        s_state == ARCADE_STATE_HISCORE_VIEW) {
        arcade_set_pause_allowed(0);
        arcade_poll_menu_input();
        while (s_tick_accum >= 1.0) {
            s_tick_accum -= 1.0;
            s_arcade_frame++;
            arcade_step_actors_60hz();
        }
        arcade_sync_frog_transform();
        return;
    }

    arcade_poll_frog_input();

    while (s_tick_accum >= 1.0) {
        s_tick_accum -= 1.0;
        s_arcade_frame++;

        if (s_bonus_popup_timer > 0) s_bonus_popup_timer--;

        arcade_step_actors_60hz();

        if (s_state == ARCADE_STATE_STAGE_INTRO) {
            s_state_timer--;
            if (s_state_timer <= 0) {
                s_state = ARCADE_STATE_PLAYING;
            }
            arcade_sync_frog_transform();
        } else if (s_state == ARCADE_STATE_PLAYING) {
            arcade_step_playing_60hz();
        } else if (s_state == ARCADE_STATE_BAY_RESCUE) {
            s_state_timer--;
            if (s_state_timer <= 0) {
                arcade_respawn_frog();
                s_state = ARCADE_STATE_PLAYING;
            }
        } else if (s_state == ARCADE_STATE_FROG_DYING) {
            s_state_timer--;
            if (s_state_timer <= 0) {
                arcade_advance_after_death();
            }
        } else if (s_state == ARCADE_STATE_STAGE_CLEAR) {
            s_state_timer--;
            if (s_state_timer <= 0) {
                ArcadePlayerState* pl = &s_players[s_active_player];
                pl->stage++;
                pl->bays_mask = 0;
                arcade_build_stage_actors(pl->stage);
                arcade_respawn_frog();
                s_state       = ARCADE_STATE_STAGE_INTRO;
                s_state_timer = 75;
            }
        } else if (s_state == ARCADE_STATE_GAME_OVER) {
            s_state_timer--;
            if (s_state_timer <= 0) {
                arcade_enter_hiscore_or_view();
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * 60/144 FPS Interpolation Hooks (Arcade Actors Only; Win32Interp handles Frogs[0])
 * -------------------------------------------------------------------------- */
void FroggerArcade_InterpInvalidate(void) {
    s_interp_valid   = 0;
    s_interp_applied = 0;
}

void FroggerArcade_InterpCapture(int is_first) {
    if (!s_arcade_active) return;
    for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
        ArcadeActor* a = &s_actors[i];
        if (!a->active) continue;
        if (is_first || !s_interp_valid) {
            a->prev_lwtrans = a->lwtrans;
            a->curr_lwtrans = a->lwtrans;
        } else {
            a->prev_lwtrans = a->curr_lwtrans;
            a->curr_lwtrans = a->lwtrans;
        }
    }
    s_interp_valid = 1;
}

void FroggerArcade_InterpApply(double alpha) {
    if (!s_arcade_active || !s_interp_valid) return;
    if (alpha < 0.0) alpha = 0.0;
    if (alpha > 1.0) alpha = 1.0;

    for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
        ArcadeActor* a = &s_actors[i];
        if (!a->active || !a->api_item) continue;
        a->saved_lwtrans = a->lwtrans;

        int dx = a->curr_lwtrans.t[0] - a->prev_lwtrans.t[0];
        int dy = a->curr_lwtrans.t[1] - a->prev_lwtrans.t[1];
        int dz = a->curr_lwtrans.t[2] - a->prev_lwtrans.t[2];
        /* Clamp wrap-around teleports cleanly so vehicles/logs never streak across screen */
        if (abs(dx) > 1024 || abs(dy) > 1024 || abs(dz) > 1024) {
            a->lwtrans = a->curr_lwtrans;
        } else {
            a->lwtrans = a->curr_lwtrans;
            a->lwtrans.t[0] = a->prev_lwtrans.t[0] + (int)((double)dx * alpha);
            a->lwtrans.t[1] = a->prev_lwtrans.t[1] + (int)((double)dy * alpha);
            a->lwtrans.t[2] = a->prev_lwtrans.t[2] + (int)((double)dz * alpha);
        }
        if (a->is_anim == 1) {
            Win32InterpRefreshAnimLWTransforms((MR_ANIM_ENV*)a->api_item);
        }
    }
    s_interp_applied = 1;
}

void FroggerArcade_InterpRestore(void) {
    if (!s_interp_applied) return;
    for (int i = 0; i < ARCADE_MAX_ACTORS; i++) {
        ArcadeActor* a = &s_actors[i];
        if (!a->active || !a->api_item) continue;
        a->lwtrans = a->saved_lwtrans;
        if (a->is_anim == 1) {
            Win32InterpRefreshAnimLWTransforms((MR_ANIM_ENV*)a->api_item);
        }
    }
    s_interp_applied = 0;
}

int FroggerArcade_GetCameraBounds(int* out_cx, int* out_cz, int* out_hx, int* out_hz) {
    if (!s_arcade_active || !s_cal_valid) return 0;
    if (out_cx) *out_cx = s_board_cx;
    if (out_cz) *out_cz = s_board_cz;
    if (out_hx) *out_hx = s_board_hx;
    if (out_hz) *out_hz = s_board_hz;
    return 1;
}

/* --------------------------------------------------------------------------
 * UI Overlay Rendering (Called strictly inside UI_RenderFrame() GL scope)
 * -------------------------------------------------------------------------- */
int FroggerArcade_WantsOverlayDraw(void) {
    if (!s_arcade_active || !Game_running) return 0;
    if (s_state == ARCADE_STATE_TITLE_PROMPT ||
        s_state == ARCADE_STATE_STAGE_INTRO ||
        s_state == ARCADE_STATE_GAME_OVER ||
        s_state == ARCADE_STATE_HISCORE_ENTRY ||
        s_state == ARCADE_STATE_HISCORE_VIEW ||
        s_bonus_popup_timer > 0)
        return 1;
    return 0;
}

int FroggerArcade_WantsMouseCursor(void) {
    if (!s_arcade_active || !Game_running) return 0;
    return (s_state == ARCADE_STATE_TITLE_PROMPT ||
            s_state == ARCADE_STATE_HISCORE_ENTRY ||
            s_state == ARCADE_STATE_HISCORE_VIEW) ? 1 : 0;
}

int FroggerArcade_IsTextEntryActive(void) {
    return (s_arcade_active && Game_running && s_state == ARCADE_STATE_HISCORE_ENTRY) ? 1 : 0;
}

void FroggerArcade_DrawOverlay(void) {
    if (!s_arcade_active || !Game_running) return;

    arcade_load_highscores();

    if (s_bonus_popup_timer > 0 && s_state != ARCADE_STATE_TITLE_PROMPT) {
        UI_DrawPanel(300.0f, 52.0f, 360.0f, 34.0f, UI_RGBA(12, 34, 18, 220), UI_RGBA(255, 225, 80, 230));
        UI_DrawTextCentered(480.0f, 61.0f, 1.6f, UI_RGBA(255, 240, 110, 255), s_bonus_popup_text);
    }

    if (s_state == ARCADE_STATE_STAGE_INTRO) {
        char msg[48];
        int is_p2 = (s_num_players == 2 && s_active_player == 1);
        uint32_t border_col = is_p2 ? UI_RGBA(70, 210, 255, 245) : UI_RGBA(95, 235, 115, 245);
        uint32_t title_col  = is_p2 ? UI_RGBA(110, 230, 255, 255) : UI_RGBA(115, 255, 125, 255);
        if (s_num_players == 2)
            snprintf(msg, sizeof(msg), "%s READY - STAGE %d", is_p2 ? "2 UP" : "1 UP", s_players[s_active_player].stage);
        else
            snprintf(msg, sizeof(msg), "1 UP - STAGE %d READY!", s_players[0].stage);
        UI_DrawPanel(255.0f, 224.0f, 450.0f, 74.0f, UI_RGBA(8, 22, 14, 225), border_col);
        UI_DrawTextCentered(480.0f, 244.0f, 2.0f, title_col, msg);
        UI_DrawTextCentered(480.0f, 274.0f, 1.15f, UI_RGBA(190, 235, 200, 230), "RESCUE ALL 5 BABY FROGS!");
    } else if (s_state == ARCADE_STATE_GAME_OVER) {
        UI_DrawPanel(285.0f, 220.0f, 390.0f, 84.0f, UI_RGBA(28, 8, 8, 235), UI_RGBA(245, 95, 85, 245));
        UI_DrawTextCentered(480.0f, 242.0f, 2.5f, UI_RGBA(255, 120, 100, 255), "GAME OVER");
        char sub[48];
        snprintf(sub, sizeof(sub), "FINAL SCORE: %d", s_players[s_active_player].score);
        UI_DrawTextCentered(480.0f, 276.0f, 1.35f, UI_RGBA(255, 235, 190, 245), sub);
    } else if (s_state == ARCADE_STATE_TITLE_PROMPT) {
        static const char* items[4] = {
            "1 PLAYER ARCADE",
            "2 PLAYERS (ALTERNATING)",
            "HIGH SCORES",
            "BACK TO MAIN MENU"
        };
        UI_DrawPanel(235.0f, 82.0f, 490.0f, 360.0f, UI_RGBA(8, 22, 16, 228), UI_RGBA(95, 225, 130, 240));
        UI_DrawTextCentered(480.0f, 106.0f, 2.5f, UI_RGBA(120, 255, 135, 255), "FROGGER ARCADE");
        UI_DrawTextCentered(480.0f, 146.0f, 1.25f, UI_RGBA(225, 245, 185, 235), "1981 CLASSIC RULESET IN 3D");

        char hi[48];
        snprintf(hi, sizeof(hi), "HI-SCORE: %06d (%s)", s_highscores[0].score, s_highscores[0].initials);
        UI_DrawTextCentered(480.0f, 178.0f, 1.35f, UI_RGBA(255, 225, 90, 255), hi);

        for (int i = 0; i < 4; i++) {
            float y = 224.0f + (float)i * 46.0f;
            int sel = (s_title_sel == i);
            UI_DrawPanel(310.0f, y, 340.0f, 38.0f,
                         sel ? UI_RGBA(32, 92, 48, 240) : UI_RGBA(14, 34, 24, 210),
                         sel ? UI_RGBA(255, 235, 95, 255) : UI_RGBA(70, 145, 95, 175));
            UI_DrawTextCentered(480.0f, y + 11.0f, 1.45f,
                                sel ? UI_RGBA(255, 250, 140, 255) : UI_RGBA(210, 235, 215, 230),
                                items[i]);
        }
        UI_DrawHintBar("4-WAY HOP: ARROWS/WASD/D-PAD   |   CONFIRM: ENTER/A   |   BACK: ESC");
    } else if (s_state == ARCADE_STATE_HISCORE_ENTRY) {
        UI_DrawPanel(240.0f, 110.0f, 480.0f, 300.0f, UI_RGBA(8, 22, 16, 238), UI_RGBA(255, 225, 90, 245));
        UI_DrawTextCentered(480.0f, 134.0f, 2.2f, UI_RGBA(255, 235, 100, 255), "NEW HIGH SCORE!");

        char sc[64];
        snprintf(sc, sizeof(sc), "PLAYER %d   SCORE %06d   STAGE %d",
                 s_entry_player_idx + 1, s_entry_score, s_entry_stage);
        UI_DrawTextCentered(480.0f, 178.0f, 1.35f, UI_RGBA(200, 245, 210, 245), sc);
        UI_DrawTextCentered(480.0f, 212.0f, 1.30f, UI_RGBA(225, 235, 225, 220), "ENTER YOUR INITIALS:");

        for (int c = 0; c < 3; c++) {
            float bx = 372.0f + (float)c * 78.0f;
            int active = (s_entry_cursor == c);
            char letter[2] = { s_entry_chars[c], '\0' };
            UI_DrawPanel(bx, 248.0f, 60.0f, 66.0f,
                         active ? UI_RGBA(35, 95, 50, 245) : UI_RGBA(16, 36, 26, 220),
                         active ? UI_RGBA(255, 235, 95, 255) : UI_RGBA(85, 155, 105, 190));
            UI_DrawTextCentered(bx + 30.0f, 264.0f, 2.6f,
                                active ? UI_RGBA(255, 245, 120, 255) : UI_RGBA(225, 240, 225, 235),
                                letter);
        }
        UI_DrawTextCentered(480.0f, 348.0f, 1.25f, UI_RGBA(185, 230, 195, 230), "TYPE A-Z OR UP/DOWN   |   ENTER TO SAVE");
    } else if (s_state == ARCADE_STATE_HISCORE_VIEW) {
        UI_DrawPanel(220.0f, 44.0f, 520.0f, 452.0f, UI_RGBA(8, 22, 16, 236), UI_RGBA(95, 225, 130, 240));
        UI_DrawTextCentered(480.0f, 62.0f, 2.15f, UI_RGBA(255, 235, 100, 255), "ARCADE HIGH SCORES");

        UI_DrawText(260.0f, 106.0f, 1.2f, UI_RGBA(140, 215, 160, 220), "RANK");
        UI_DrawText(340.0f, 106.0f, 1.2f, UI_RGBA(140, 215, 160, 220), "NAME");
        UI_DrawText(455.0f, 106.0f, 1.2f, UI_RGBA(140, 215, 160, 220), "STAGE");
        UI_DrawTextRight(695.0f, 106.0f, 1.2f, UI_RGBA(140, 215, 160, 220), "SCORE");

        for (int i = 0; i < ARCADE_MAX_HIGHSCORES; i++) {
            float y = 132.0f + (float)i * 29.0f;
            uint32_t col = (i == 0) ? UI_RGBA(255, 235, 100, 255)
                         : (i < 3)  ? UI_RGBA(170, 255, 185, 245)
                                    : UI_RGBA(215, 230, 220, 225);
            char rank_s[8], st_s[12], sc_s[16];
            snprintf(rank_s, sizeof(rank_s), "%2d.", i + 1);
            snprintf(st_s,   sizeof(st_s),   "%2d", s_highscores[i].stage);
            snprintf(sc_s,   sizeof(sc_s),   "%06d", s_highscores[i].score);
            UI_DrawText(265.0f, y, 1.25f, col, rank_s);
            UI_DrawText(345.0f, y, 1.25f, col, s_highscores[i].initials);
            UI_DrawText(470.0f, y, 1.25f, col, st_s);
            UI_DrawTextRight(695.0f, y, 1.25f, col, sc_s);
        }

        if (s_hiscore_return_to == 0) {
            UI_DrawTextCentered(480.0f, 452.0f, 1.3f, UI_RGBA(255, 240, 120, 245), "PRESS ENTER / ESC / CLICK TO RETURN");
        } else {
            int p0 = (s_hiscore_menu_sel == 0);
            UI_DrawPanel(250.0f, 444.0f, 210.0f, 38.0f,
                         p0 ? UI_RGBA(32, 92, 48, 245) : UI_RGBA(14, 34, 24, 215),
                         p0 ? UI_RGBA(255, 235, 95, 255) : UI_RGBA(70, 145, 95, 175));
            UI_DrawTextCentered(355.0f, 455.0f, 1.35f,
                                p0 ? UI_RGBA(255, 250, 140, 255) : UI_RGBA(210, 235, 215, 230), "PLAY AGAIN");

            UI_DrawPanel(500.0f, 444.0f, 210.0f, 38.0f,
                         !p0 ? UI_RGBA(32, 92, 48, 245) : UI_RGBA(14, 34, 24, 215),
                         !p0 ? UI_RGBA(255, 235, 95, 255) : UI_RGBA(70, 145, 95, 175));
            UI_DrawTextCentered(605.0f, 455.0f, 1.35f,
                                !p0 ? UI_RGBA(255, 250, 140, 255) : UI_RGBA(210, 235, 215, 230), "MAIN MENU");
        }
    }
}
